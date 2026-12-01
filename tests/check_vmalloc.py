"""Require every vmalloc scenario to pass in the dedicated i386 guest."""
from pathlib import Path
import re
import subprocess
import sys
import tempfile


SCENARIOS = (
    "HEAP SETUP", "FULL PAGE", "PMM COUNT", "SMALL ALLOCATION", "ALIGNMENT",
    "BOUNDS", "PAGE TABLE", "SUCCESSIVE ALLOCATIONS", "PAGE ACCESS", "CLEANUP",
    "ZERO SIZE", "OVERSIZE", "MULTIPAGE", "NONCONTIGUOUS FRAMES",
    "INVALID POINTERS", "FRAGMENTATION", "MAPPING FAILURE", "VIRTUAL EXHAUSTION",
    "PHYSICAL EXHAUSTION", "HEAP INTEGRITY",
)


def main(iso):
    expected = ["VMALLOC BEGIN"]
    for scenario in SCENARIOS:
        expected.extend((f"{scenario} START", f"{scenario} PASS"))
    expected.append("VMALLOC END")

    errors = []
    output = b""
    with tempfile.TemporaryDirectory() as directory:
        trace = Path(directory) / "exceptions.log"
        command = [
            "qemu-system-i386", "-m", "10M", "-cdrom", iso, "-display", "none",
            "-serial", "none", "-monitor", "none", "-no-reboot",
            "-debugcon", "stdio", "-device", "isa-debug-exit,iobase=0xf4,iosize=4",
            "-d", "int", "-D", str(trace),
        ]
        try:
            run = subprocess.run(command, capture_output=True, timeout=30, check=False)
            output = run.stdout
            if run.stderr:
                print(run.stderr.decode("ascii", errors="replace"), file=sys.stderr, end="")
            if run.returncode != 33:
                errors.append(f"arrêt anormal de QEMU (code {run.returncode}, attendu 33)")
        except subprocess.TimeoutExpired as exc:
            output = exc.stdout or b""
            errors.append("QEMU bloqué ou délai de 30 secondes dépassé")
        except OSError as exc:
            errors.append(str(exc))

        if not trace.exists():
            errors.append("trace des exceptions QEMU manquante")
        elif re.search(r"\bv=0e\b", trace.read_text()):
            errors.append("faute de page inattendue")

    output = output.decode("ascii", errors="replace")
    print(output, end="", flush=True)
    lines = output.splitlines()
    if lines != expected:
        errors.append("protocole vmalloc incomplet ou invalide")
    for error in errors:
        print(f"VMALLOC FAIL: {error}", file=sys.stderr)
    if errors:
        for scenario in SCENARIOS:
            if f"{scenario} PASS" in lines:
                continue
            status = "FAIL" if f"{scenario} START" in lines else "NON EXÉCUTÉ"
            print(f"{scenario} {status}", file=sys.stderr)
    return int(bool(errors))


if __name__ == "__main__":
    sys.exit(main(sys.argv[1]))
