# H — Validation automatisée

## Objectif et problème

Un démarrage ou un code de sortie QEMU isolé ne prouve pas qu’une
permission a été vérifiée. Le lanceur doit croiser l’événement attendu,
son contexte, le protocole invité et les événements de la trace.

## Fonctions et fonctionnement

Dans `Makefile`, `test-ring3` construit un ELF et des ISO isolées
avec l’argument GRUB `ring3=NN`. `selected_case` le lit dans la
structure Multiboot. T01–T05 partagent un invité. Les violations
s’exécutent séparément. `trap` dans `tests/check_ring3.py` calcule l’EIP
et construit la ligne attendue à partir du cas, vecteur, erreur, CR2
et de la forme de la trame. `protocol` exige aussi les étapes START,
le nettoyage ou le diagnostic fatal approprié.
`check` dans `tests/qemu_guest.py` exécute le processus, compare le
code hôte, compte les exceptions de la trace et traite les résultats
incomplets, doubles/triples fautes, resets et timeouts.

```text
make -> ISO + argument -> QEMU
                           |-> debugcon : contexte, nettoyage
                           |-> trace : #PF / #GP / #UD / reset
                           +-> statut hôte : 33 / 37 / 35
                           |
                        protocole exact -> PASS ou FAIL
```

`33` correspond au succès normal, `37` aux violations et à la
corruption UMM prévues, `35` à un rejet invité. Dans T20 seulement,
le rejet `35` est le comportement testé et doit être accompagné de
la #UD Ring 0 attendue. Une erreur de compilation empêche le
lancement. Une fuite fait échouer les assertions du compteur et
supprime le marqueur de nettoyage attendu.

## Expérience et limites

Le [rapport](VALIDATION.md) donne les résultats par cas, RAM et
statut. Les vérifications du lanceur sont complétées par GDB sur le
franchissement de privilège et la trame de T12.

En soutenance, expliquer pourquoi l’oracle compare le vecteur, le
code, CR2 et EIP ensemble. Les tests observent l’architecture x86
émulée par QEMU. Ils ne mesurent pas la structure interne d’un TLB
matériel.

## Code exact

### `tests/check_ring3.py`

```python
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
```

### `tests/qemu_guest.py`

```python
"""Validate the output, exit status and page-fault trace of an i386 test guest."""
from pathlib import Path
import re
import subprocess
import sys
import tempfile


def stages(names):
    return [f"{name} {status}" for name in names for status in ("START", "PASS")]


def page_faults(trace):
    return len(re.findall(r"\bv=0e\b", trace.read_text()))


def check(iso, suite, memory, expected, faults=0, exit_code=33, *, gp_faults=None, ud_faults=0):
    print(f"{suite} — QEMU {memory}", flush=True)
    output = b""
    errors = []
    with tempfile.TemporaryDirectory() as directory:
        trace = Path(directory) / "exceptions.log"
        command = [
            "qemu-system-i386", "-m", memory, "-cdrom", iso, "-display", "none",
            "-serial", "none", "-monitor", "none", "-no-reboot", "-no-shutdown",
            "-debugcon", "stdio", "-device", "isa-debug-exit,iobase=0xf4,iosize=4",
            "-d", "int,cpu_reset" if gp_faults is not None else "int", "-D", str(trace),
        ]
        try:
            run = subprocess.run(command, capture_output=True, timeout=30, check=False)
            output = run.stdout
            if run.stderr:
                print(run.stderr.decode(errors="replace"), file=sys.stderr, end="")
            if gp_faults is not None:
                print(f"QEMU exit={run.returncode}", flush=True)
            if run.returncode != exit_code:
                errors.append(f"arrêt de QEMU avec le code {run.returncode}, attendu {exit_code}")
        except subprocess.TimeoutExpired as exc:
            output = exc.stdout or b""
            errors.append("délai QEMU de 30 secondes dépassé")
        except OSError as exc:
            errors.append(str(exc))

        if not trace.exists():
            errors.append("trace des exceptions manquante")
        else:
            trace_text = trace.read_text()
            if gp_faults is None:
                observed = page_faults(trace)
            else:
                # A rejected INT is traced as a software attempt (i=1)
                # followed by the hardware exception that is actually delivered.
                observed = len(re.findall(r"\bv=0e e=[0-9a-f]+ i=0\b", trace_text))
            if observed != faults:
                errors.append(f"{observed} fautes de page, attendu {faults}")
            if gp_faults is not None:
                observed_gp = len(re.findall(r"\bv=0d e=[0-9a-f]+ i=0\b", trace_text))
                observed_ud = len(re.findall(r"\bv=06 e=[0-9a-f]+ i=0\b", trace_text))
                if observed_ud != ud_faults:
                    errors.append(f"{observed_ud} exceptions #UD, attendu {ud_faults}")
                if observed_gp != gp_faults:
                    errors.append(f"{observed_gp} exceptions #GP, attendu {gp_faults}")
                if re.search(r"triple fault|\bv=08\b", trace_text, re.IGNORECASE):
                    errors.append("double ou triple fault dans la trace QEMU")
                if trace_text.count("CPU Reset") > 2:
                    errors.append("redémarrage inattendu dans la trace QEMU")

    decoded = output.decode("ascii", errors="replace")
    print(decoded, end="", flush=True)
    lines = decoded.split("\n")
    if (lines.pop() != "" or len(lines) != len(expected) or
            any(line != rule if isinstance(rule, str) else not rule.fullmatch(line)
                for line, rule in zip(lines, expected))):
        errors.append("protocole invité incomplet ou inattendu")
    if gp_faults is not None and "UNEXPECTED EXCEPTION OR SIGNAL" in decoded:
        errors.append("exception ou signal inattendu signalé par l'invité")
    for error in errors:
        print(f"{suite} {memory} — {error}", file=sys.stderr)
    return int(bool(errors))
```

### `Makefile`

```makefile
RING3_CASES = 00 06 07 08 09 10 11 12 13 14 15 17 18 19 20
RING3_IMAGES = $(RING3_CASES:%=$(BUILD)/ring3/%.iso)

test-ring3:
	$(MAKE) BUILD=$(BUILD)/ring3 SUITE=ring3 VMM_TEST=0 HEAP_TEST=0 VMALLOC_TEST=0 $(BUILD)/ring3/kernel.elf
	$(MAKE) $(RING3_IMAGES)
	PYTHONDONTWRITEBYTECODE=1 python3 tests/check_ring3.py $(BUILD)/ring3

$(BUILD)/ring3/%.iso: $(BUILD)/ring3/kernel.elf boot/grub/grub.cfg Makefile
	mkdir -p $(BUILD)/ring3/iso-$*/boot/grub
	cp $< $(BUILD)/ring3/iso-$*/boot/kernel.elf
	sed 's|multiboot /boot/kernel.elf|& ring3=$*|' boot/grub/grub.cfg > $(BUILD)/ring3/iso-$*/boot/grub/grub.cfg
	grub-mkrescue -o $@ $(BUILD)/ring3/iso-$*
	test "$$(wc -c < $@)" -lt 10000000
```
