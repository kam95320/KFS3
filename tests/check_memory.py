"""Run the PMM, vbrk or kbrk cases at both supported RAM sizes."""
import sys

from qemu_guest import check, stages


ROLLBACK = [
    *stages(["MAPPING ROLLBACK"]),
    "PHYSICAL ROLLBACK START",
    *stages(["PHYSICAL EXHAUSTION"]),
    "PHYSICAL ROLLBACK PASS",
]

PROTOCOL = {
    "pmm": stages(["ALLOCATION", "RELEASE GUARDS", "EXHAUSTION"]),
    "vbrk": [
        *stages(["INITIAL BREAK", "SUBPAGE GROWTH", "PAGE GROWTH", "MULTIPAGE ACCESS",
                 "SUBPAGE SHRINK", "MULTIPAGE SHRINK", "BOUNDS"]),
        "ROLLBACK PRESERVATION START", *ROLLBACK, "ROLLBACK PRESERVATION PASS",
    ],
    "kbrk": [
        *stages(["BEFORE INIT", "INITIAL BREAK", "FREE TAIL", "OCCUPIED TAIL",
                 "INVALID INCREMENTS"]),
        *stages(["OCCUPIED SHRINK"]),
        "ROLLBACK PRESERVATION START", *ROLLBACK, "ROLLBACK PRESERVATION PASS",
        *stages(["HEAP END", "SHRINK TO FIRST PAGE", "PARTIAL SHRINK", "REMOVE FREE TAIL",
                 "TRUNCATED HEADER", "UNUSABLE FREE BLOCK", "FRAGMENTED SHRINK",
                 "REPEATED SHRINK"]),
        "ROLLBACK AFTER SHRINK START", *ROLLBACK, "ROLLBACK AFTER SHRINK PASS",
    ],
}


if __name__ == "__main__":
    suite, iso, *fatal_image = sys.argv[1:]
    memories = ("10M", "3M")
    results = [check(iso, suite.upper(), memory, PROTOCOL[suite]) for memory in memories]
    if suite == "kbrk":
        fatal_protocol = [
            "FOREIGN HEAP FRAME START",
            "EXPECTED HEAP FATAL: inconsistent mapping",
            "FOREIGN HEAP FRAME PASS",
        ]
        for memory in memories:
            results.append(check(fatal_image[0], "KBRK FATAL", memory, fatal_protocol, exit_code=37))
    sys.exit(any(results))
