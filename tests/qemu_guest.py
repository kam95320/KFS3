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


def check(iso, suite, memory, expected, faults=0, exit_code=33):
    print(f"{suite} — QEMU {memory}", flush=True)
    output = b""
    errors = []
    with tempfile.TemporaryDirectory() as directory:
        trace = Path(directory) / "exceptions.log"
        command = [
            "qemu-system-i386", "-m", memory, "-cdrom", iso, "-display", "none",
            "-serial", "none", "-monitor", "none", "-no-reboot", "-no-shutdown",
            "-debugcon", "stdio", "-device", "isa-debug-exit,iobase=0xf4,iosize=4",
            "-d", "int", "-D", str(trace),
        ]
        try:
            run = subprocess.run(command, capture_output=True, timeout=30, check=False)
            output = run.stdout
            if run.stderr:
                print(run.stderr.decode(errors="replace"), file=sys.stderr, end="")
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
            observed = page_faults(trace)
            if observed != faults:
                errors.append(f"{observed} fautes de page, attendu {faults}")

    decoded = output.decode("ascii", errors="replace")
    print(decoded, end="", flush=True)
    if decoded != "\n".join(expected) + "\n":
        errors.append("protocole invité incomplet ou inattendu")
    for error in errors:
        print(f"{suite} {memory} — {error}", file=sys.stderr)
    return int(bool(errors))
