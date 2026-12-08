import sys
from qemu_guest import check, stages

expected = stages(["GLOBAL PERMISSIONS", "PHYSICAL RUN", "MIXED ALLOCATORS"])
sys.exit(any([check(sys.argv[1], "ROBUST", ram, expected) for ram in ("3M", "10M")]))
