"""Validate the output, exit status and page-fault trace of an i386 test guest."""
from pathlib import Path
import re
import subprocess
import sys
import tempfile


def stages(names):
    return [f"{name} {status}" for name in names for status in ("START", "PASS")]


def page_faults(trace):
    return len(re.findall(r"\bv=0e\b", trace.read_text()))


def check(iso, suite, memory, expected, faults=0, exit_code=33, *, gp_faults=None, ud_faults=0):
    print(f"{suite} — QEMU {memory}", flush=True)
    output = b""
    errors = []
    with tempfile.TemporaryDirectory() as directory:
        trace = Path(directory) / "exceptions.log"
        command = [
            "qemu-system-i386", "-m", memory, "-cdrom", iso, "-display", "none",
            "-serial", "none", "-monitor", "none", "-no-reboot", "-no-shutdown",
            "-debugcon", "stdio", "-device", "isa-debug-exit,iobase=0xf4,iosize=4",
            "-d", "int,cpu_reset" if gp_faults is not None else "int", "-D", str(trace),
        ]
        try:
            run = subprocess.run(command, capture_output=True, timeout=30, check=False)
            output = run.stdout
            if run.stderr:
                print(run.stderr.decode(errors="replace"), file=sys.stderr, end="")
            if gp_faults is not None:
                print(f"QEMU exit={run.returncode}", flush=True)
            if run.returncode != exit_code:
                errors.append(f"arrêt de QEMU avec le code {run.returncode}, attendu {exit_code}")
        except subprocess.TimeoutExpired as exc:
            output = exc.stdout or b""
            errors.append("délai QEMU de 30 secondes dépassé")
        except OSError as exc:
            errors.append(str(exc))

        if not trace.exists():
            errors.append("trace des exceptions manquante")
        else:
            trace_text = trace.read_text()
            if gp_faults is None:
                observed = page_faults(trace)
            else:
                # A rejected INT is traced as a software attempt (i=1)
                # followed by the hardware exception that is actually delivered.
                observed = len(re.findall(r"\bv=0e e=[0-9a-f]+ i=0\b", trace_text))
            if observed != faults:
                errors.append(f"{observed} fautes de page, attendu {faults}")
            if gp_faults is not None:
                observed_gp = len(re.findall(r"\bv=0d e=[0-9a-f]+ i=0\b", trace_text))
                observed_ud = len(re.findall(r"\bv=06 e=[0-9a-f]+ i=0\b", trace_text))
                if observed_ud != ud_faults:
                    errors.append(f"{observed_ud} exceptions #UD, attendu {ud_faults}")
                if observed_gp != gp_faults:
                    errors.append(f"{observed_gp} exceptions #GP, attendu {gp_faults}")
                if re.search(r"triple fault|\bv=08\b", trace_text, re.IGNORECASE):
                    errors.append("double ou triple fault dans la trace QEMU")
                if trace_text.count("CPU Reset") > 2:
                    errors.append("redémarrage inattendu dans la trace QEMU")

    decoded = output.decode("ascii", errors="replace")
    print(decoded, end="", flush=True)
    lines = decoded.split("\n")
    if (lines.pop() != "" or len(lines) != len(expected) or
            any(line != rule if isinstance(rule, str) else not rule.fullmatch(line)
                for line, rule in zip(lines, expected))):
        errors.append("protocole invité incomplet ou inattendu")
    if gp_faults is not None and "UNEXPECTED EXCEPTION OR SIGNAL" in decoded:
        errors.append("exception ou signal inattendu signalé par l'invité")
    for error in errors:
        print(f"{suite} {memory} — {error}", file=sys.stderr)
    return int(bool(errors))
