"""Run the heap regressions and stress tests at both RAM sizes."""
import sys

from qemu_guest import check, stages


def protocol(saturation):
    return [
        "REGRESSIONS PASS",
        *stages(["FRAGMENTATION", "MAPPING FAILURE", "PHYSICAL EXHAUSTION"]),
        "SATURATION START", f"{saturation} PASS",
        *stages(["RECOVERY"]), "HEAP PASS",
    ]


if __name__ == "__main__":
    results = [
        check(sys.argv[1], "HEAP", "10M", protocol("VIRTUAL EXHAUSTION")),
        check(sys.argv[1], "HEAP", "3M", protocol("PHYSICAL LIMIT")),
    ]
    sys.exit(any(results))
