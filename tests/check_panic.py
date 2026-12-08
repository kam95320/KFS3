"""Observe VGA diagnostics and the halted CPU through QMP, without debug-exit."""
import json
from pathlib import Path
import re
import select
import subprocess
import sys
import tempfile
import time


def reply(proc):
    while True:
        if not select.select([proc.stdout], [], [], 5)[0]:
            raise RuntimeError("QMP timeout")
        line = proc.stdout.readline()
        if not line:
            raise RuntimeError("QEMU exited early")
        msg = json.loads(line)
        if "error" in msg:
            raise RuntimeError(msg["error"])
        if "event" not in msg:
            return msg


def command(proc, name, args=None):
    req = {"execute": name}
    if args:
        req["arguments"] = args
    proc.stdin.write(json.dumps(req).encode() + b"\n")
    proc.stdin.flush()
    return reply(proc)["return"]


def run(elf, ram, option, expected, vector, error, address, directory):
    symbols = subprocess.check_output(["nm", "-S", str(elf)], text=True)
    loc, length = re.search(r"^(\w+) (\w+) t stop_cpu$", symbols, re.M).groups()
    start = int(loc, 16)
    trace = directory / "trace"
    proc = subprocess.Popen(["qemu-system-i386", "-m", ram, "-kernel", str(elf),
                             "-append", option, "-display", "none", "-serial", "none",
                             "-qmp", "stdio", "-no-shutdown", "-no-reboot",
                             "-d", "int,cpu_reset", "-D", str(trace)],
                            stdin=subprocess.PIPE, stdout=subprocess.PIPE, bufsize=0)
    try:
        reply(proc)
        command(proc, "qmp_capabilities")
        deadline = time.monotonic() + 8
        while time.monotonic() < deadline:
            regs = command(proc, "human-monitor-command", {"command-line": "info registers"})
            ip = int(re.search(r"EIP=(\w+)", regs)[1], 16)
            if "HLT=1" in regs and start <= ip < start + int(length, 16):
                break
            time.sleep(.05)
        else:
            raise RuntimeError(f"panic HLT missing, last EIP={ip:08x}")
        assert not int(re.search(r"EFL=(\w+)", regs)[1], 16) & 0x200
        data = directory / "vga"
        command(proc, "pmemsave", {"val": 0xb8000, "size": 4000, "filename": str(data)})
        screen = data.read_bytes()[::2].decode("latin1")
        assert screen.startswith("KERNEL PANIC") and screen[80:].startswith(expected), screen[:160]
        events = re.findall(r"v=([\da-f]{2}) e=([\da-f]+) i=0 cpl=0", trace.read_text())
        assert [(int(v, 16), int(e, 16)) for v,e in events] == (
            [] if vector is None else [(vector, error)]), events
        if vector is not None:
            for field in (f"VECTOR {vector:08X}", f"ERROR {error:08X}", "CS 00000008", "EIP ", "EFLAGS "):
                assert field in screen, field
        if address is not None:
            assert f"CR2 {address:08X}" in screen and "supervisor" in screen
            assert ("protection" if error & 1 else "absent") in screen
            assert ("write" if error & 2 else "read") in screen
        assert "Triple fault" not in trace.read_text() and trace.read_text().count("CPU Reset") <= 2
        print(f"{ram} {option} PASS -- {expected}, EIP={ip:08x}, IF=0 HLT=1", flush=True)
    finally:
        proc.terminate()
        proc.wait(timeout=5)


if __name__ == "__main__":
    build = Path(sys.argv[1])
    cases = [("kfs-panic", "demonstration", None, None, None),
             ("absent", "Page fault", 14, 0, 0x800000),
             ("readonly", "Page fault", 14, 3, 0x800000),
             ("selector", "General protection", 13, 0x78, None),
             ("opcode", "Invalid opcode", 6, 0, None),
             ("ownership", "invalid owned mapping", None, None, None)]
    with tempfile.TemporaryDirectory() as tmp:
        for ram in ("3M", "10M"):
            for option, *expected in cases:
                elf = build / ("kernel.elf" if option == "kfs-panic" else "panic/kernel.elf")
                run(elf, ram, option, *expected, Path(tmp))
