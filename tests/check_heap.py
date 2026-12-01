"""Boot the heap test image and require every stage to pass."""
from pathlib import Path
import re
import subprocess
import sys
import tempfile


EXPECTED = """REGRESSIONS PASS
FRAGMENTATION START
FRAGMENTATION PASS
MAPPING FAILURE START
MAPPING FAILURE PASS
PHYSICAL EXHAUSTION START
PHYSICAL EXHAUSTION PASS
SATURATION START
{saturation} PASS
RECOVERY START
RECOVERY PASS
HEAP PASS
"""


def check(iso, memory, saturation):
    print(f"QEMU {memory}", flush=True)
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
        except subprocess.TimeoutExpired as exc:
            print((exc.stdout or b"").decode("ascii", errors="replace"), end="")
            if trace.exists() and re.search(r"\bv=0e\b", trace.read_text()):
                print("FAIL: unexpected page fault", file=sys.stderr)
            print("FAIL: QEMU timeout", file=sys.stderr)
            return 1
        except OSError as exc:
            print(f"FAIL: {exc}", file=sys.stderr)
            return 1

        output = run.stdout.decode("ascii", errors="replace")
        print(output, end="", flush=True)
        if run.stderr:
            print(run.stderr.decode("ascii", errors="replace"), file=sys.stderr, end="")
        if trace.exists() and re.search(r"\bv=0e\b", trace.read_text()):
            print("FAIL: unexpected page fault", file=sys.stderr)
            return 1
        if run.returncode != 33 or output != EXPECTED.format(saturation=saturation):
            print(f"FAIL: incomplete heap protocol (QEMU exit {run.returncode})", file=sys.stderr)
            return 1
        return 0


if __name__ == "__main__":
    results = [
        check(sys.argv[1], "10M", "VIRTUAL EXHAUSTION"),
        check(sys.argv[1], "3M", "PHYSICAL LIMIT"),
    ]
    sys.exit(any(results))
