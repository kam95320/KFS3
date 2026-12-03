"""Run the ten VMM cases, including three intentional protection faults."""
import sys

from qemu_guest import check, stages


if __name__ == "__main__":
    cases = [f"T{number:02}" for number in range(1, 11)]
    protocol = ["VMM BEGIN", *stages(cases), "VMM END"]
    sys.exit(check(sys.argv[1], "VMM", "10M", protocol, faults=3))
