"""Require every vmalloc scenario to pass in the dedicated i386 guest."""
import sys

from qemu_guest import check, stages


SCENARIOS = (
    "HEAP SETUP", "FULL PAGE", "PMM COUNT", "SMALL ALLOCATION", "ALIGNMENT",
    "BOUNDS", "PAGE TABLE", "SUCCESSIVE ALLOCATIONS", "PAGE ACCESS", "CLEANUP",
    "ZERO SIZE", "OVERSIZE", "MULTIPAGE", "NONCONTIGUOUS FRAMES",
    "INVALID POINTERS", "FRAGMENTATION", "MAPPING FAILURE", "VIRTUAL EXHAUSTION",
    "PHYSICAL EXHAUSTION", "HEAP INTEGRITY",
)


if __name__ == "__main__":
    protocol = ["VMALLOC BEGIN", *stages(SCENARIOS), "VMALLOC END"]
    results = [check(sys.argv[1], "VMALLOC", memory, protocol) for memory in ("10M", "3M")]
    sys.exit(any(results))
