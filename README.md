# KFS3

Noyau x86 32 bits freestanding, démarré par GRUB sous QEMU i386.

## Démonstration et validation

`make demo` lance les allocations et la restitution sur le noyau normal. `make demo-panic` affiche le diagnostic VGA et arrête le même binaire. Les onze suites de `make test` ont réussi sous QEMU. Le [rendu vérifié pour le sujet 2.1](deliverables/KFS3-rendu-2.1.zip) contient les sources et l’image amorçable.

- [Cours sur la mémoire i386](docs/final/README.md)
- [Rapport, scénarios, relevés et mesures](docs/final/VALIDATION.md)
- [Matrice de conformité](docs/final/SUBJECT-COMPLIANCE.md)
- [Guide de soutenance](docs/final/DEFENSE.md)
- [Archive de transmission](deliverables/KFS3-final.zip)

## Organisation des sources

| Dossier | Responsabilité |
|---|---|
| `src/kernel/` | Point d’entrée C et ordre d’initialisation du noyau |
| `src/arch/i386/` | Entrée Multiboot, GDT et pile i386 |
| `src/memory/paging/` | Préparation et accès aux tables de pages |
| `src/memory/pmm/` | Allocation et suivi des frames physiques |
| `src/memory/vmm/` | Mapping et traduction des adresses virtuelles |
| `src/memory/heap/` | Allocation et extension du heap noyau |
| `src/memory/virtual/` | Allocations virtuelles et gestion du break virtuel |
| `src/drivers/vga/` | Affichage texte VGA |
| `src/memory/user/` | Propriété, initialisation et droits des pages utilisateur |
| `src/arch/i386/interrupts/`, `src/kernel/panic/` | IDT permanente et diagnostic fatal |
| `src/tests/` | Tests invités, répartis entre `pmm/`, `vmm/`, `heap/`, `virtual/`, `brk/` et le support `common/` |
| `tests/` | Scripts Python qui pilotent QEMU et vérifient les résultats |

## Compilation et tests

- `make` construit `build/kfs2.iso` et `make run` la démarre sous QEMU.
- `make check` vérifie le binaire Multiboot et le démarrage de l’ISO normale.
- `make test` exécute le contrôle de démarrage et toutes les suites mémoire.
- Les suites s’exécutent aussi individuellement avec `make test-pmm`, `make test-vmm`, `make test-heap`, `make test-vmalloc`, `make test-vbrk` et `make test-kbrk`. Les autres cibles spécialisées sont `make test-user`, `make test-ring3`, `make test-panic` et `make test-robust`.
- `make clean` supprime les artefacts compilés.

Les objets et fichiers de dépendances reprennent les chemins relatifs à `src/`. Par exemple, `src/memory/pmm/pmm.c` produit `build/memory/pmm/pmm.o` et `build/memory/pmm/pmm.d`. Chaque suite possède son propre répertoire `build/<suite>/`.
