"""Run UMM guest and isolated corruption cases at both supported RAM sizes."""
from pathlib import Path
import sys

from qemu_guest import check, stages


COMMON = [
    "RW", "ZERO 4096", "OFFSET", "RO", "INDEPENDENT", "DIRTY REUSE", "MMU",
    "SCRATCH CLEANUP", "BOUNDS", "ALIGNMENT", "FLAGS", "DIRECT USER MAP",
    "DOUBLE ALLOC", "NEW ALIASES", "DIRECT FRAME FREE", "DIRECT USER UNMAP",
    "DIRECT USER REMAP", "DIRECT SCRATCH", "DOUBLE FREE", "PREEXISTING ALIAS", "MAPPING ROLLBACK",
]
FATAL = {
    "unowned": ("UNOWNED", "unowned user mapping"),
    "missing": ("MISSING", "invalid owned mapping"),
    "permissions": ("PERMISSIONS", "invalid owned mapping"),
    "wrong-frame": ("WRONG FRAME", "invalid owned mapping"),
    "alias": ("CORRUPT ALIAS", "invalid owned mapping"),
}


def protocol(memory):
    high = stages(["HIGH FRAME"]) if memory == "10M" else ["HIGH FRAME NON EXECUTE"]
    virtual = (stages(["VIRTUAL EXHAUSTION"]) if memory == "10M"
               else ["VIRTUAL EXHAUSTION NON EXECUTE"])
    return [
        *stages(COMMON), *high, *stages(["PHYSICAL EXHAUSTION"]), *virtual,
        *stages(["REPEATED CYCLES", "INTERRUPT STATE", "HEAP INTEGRITY"]),
    ]


if __name__ == "__main__":
    build = Path(sys.argv[1])
    results = []
    for memory in ("3M", "10M"):
        results.append(check(build / "user/kfs2.iso", "USER", memory,
                             protocol(memory), faults=3))
        for case, (marker, reason) in FATAL.items():
            results.append(check(build / f"user-{case}/kfs2.iso",
                                 f"USER FATAL {case}", memory,
                                 [f"{marker} START", f"UMM FATAL: {reason}"], exit_code=37))
    sys.exit(any(results))
