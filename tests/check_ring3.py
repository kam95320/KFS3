"""Validate the Ring 3 guest protocol and the hardware exception trace."""
from pathlib import Path
import re
import subprocess
import sys

from qemu_guest import check


CODE = 0x00800000
STACK = 0x00804000
TOP = 0x00805000
HEX = "[0-9a-f]{8}"
TSS = re.compile(rf"TSS tr=00000038 base={HEX} esp0={HEX} ss0=00000018")
CASE = {
    6: (14, 7, 0x00802000),
    7: (14, 5, 0x00400000),
    8: (14, 7, 0x00400000),
    9: (14, 4, TOP),
    10: (14, 6, TOP),
    11: (14, 4, TOP),
    12: (14, 6, STACK - 4),
    13: (14, 7, CODE),
    14: (13, 0, None),
    15: (13, 0, None),
    17: (13, 0x72, None),
    18: (13, 0x6a, None),
}


def trap(number, vector, error, address, offset=0):
    ip = CODE + (number - 1) * 32 + offset
    cr2 = f"{address:08x}" if address is not None else HEX
    sp = STACK if number == 12 else TOP
    return re.compile(
        rf"TRAP vector={vector:08x} error={error:08x} cr2={cr2}"
        rf" eip={ip:08x} cs=00000023 flags={HEX} esp={sp:08x} ss=00000033"
        rf" cr0={HEX} cr3={HEX} kcs=00000008 kss=00000018 frame={HEX}"
        r" ds=0000002b es=0000002b fs=0000002b gs=0000002b"
    )


def protocol(number):
    if number == 0:
        expected = ["PARTIAL ROLLBACK PASS", TSS]
        for case, offset in enumerate((7, 7, 17, 7, 8), 1):
            expected.extend((f"T{case:02} START", trap(case, 0x30, 0, None, offset),
                             f"T{case:02} PASS"))
        return [*expected, "CLEANUP PASS"]

    expected = [TSS, f"T{number:02} START"]
    if number == 19:
        return [*expected, "UMM FATAL: invalid owned mapping"]
    if number == 20:
        context = re.compile(
            rf"TRAP vector=00000006 error=00000000 cr2={HEX} eip={HEX}"
            rf" cs=00000008 flags={HEX} cr0={HEX} cr3={HEX} kcs=00000008"
            rf" kss=00000018 frame={HEX} ds=00000010 es=00000010 fs=00000010 gs=00000010"
        )
        return [*expected, context, "UNEXPECTED RING0 EXCEPTION"]
    if number == 11:
        expected += [trap(16, 0x30, 0, None, 7), "T11 PRIME AND RELEASE PASS"]
    return [*expected, trap(number, *CASE[number]),
            "CLEANUP PASS", f"T{number:02} EXPECTED EXCEPTION"]


if __name__ == "__main__":
    build = Path(sys.argv[1])
    blob = build / "tests/ring3/ring3_user.o"
    sections = subprocess.check_output(["readelf", "-SW", blob], text=True)
    if re.search(r"\bRELA?\b", sections):
        sys.exit("Le programme utilisateur contient des relocations")
    results = []
    for memory in ("3M", "10M"):
        for number in (0, *CASE, 19, 20):
            label = f"T{number:02}" if number else "T01–T05"
            results.append(check(build / f"{number:02}.iso", f"RING3 {label}", memory,
                                 protocol(number), faults=int(6 <= number <= 13),
                                 exit_code={0: 33, 20: 35}.get(number, 37),
                                 gp_faults=int(number in (14, 15, 17, 18)),
                                 ud_faults=int(number == 20)))
    sys.exit(any(results))
