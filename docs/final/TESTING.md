# Reproduire les mesures

Il faut GCC avec cible 32 bits, binutils, NASM, GRUB i386, xorriso, QEMU i386 et Python 3. GDB sert aux relevés indépendants. Exécuter depuis la racine du dépôt.

```sh
make clean
make
make check
make test-pmm
make test-vmm
make test-heap
make test-vmalloc
make test-vbrk
make test-kbrk
make test-user
make test-ring3
make test-panic
make test-robust
make test
git diff --check
```

`make clean` supprime build et build-lab. Le Makefile place chaque variante dans un répertoire distinct. Les sources C émettent les dépendances des headers par -MMD -MP. Les deux objets NASM qui incluent stubs.inc en dépendent explicitement. L’ELF garde ses symboles pour GDB. Les invités spécialisés éliminent les sections inutilisées et la variante fonctionnelle UMM est compilée avec -Os pour démarrer depuis GRUB à 3 Mio.

| Cible | Oracle |
|---|---|
| check | Compatibilité Multiboot, absence de symboles non résolus, taille, GDTR, contenu VGA, pile et EIP arrêté |
| test-pmm / test-vmm | Compteurs, refus, traductions, instructions fautives précises |
| test-heap / test-vmalloc | Réutilisation, sentinelles, tailles, fragmentation et épuisement |
| test-vbrk / test-kbrk | Bornes, transitions partielles, rollback et incohérence fatale de propriété |
| test-user | Protocole complet et trois #PF attendues, plus cinq invités de corruption par taille |
| test-ring3 | Relevé du cadre, de la TSS et des vecteurs pour chaque instruction, 30 invités |
| test-panic | Lecture VGA par QMP, trace CPU, EIP compris dans stop_cpu, IF=0, HLT=1 |
| test-robust | Balayage des permissions, allocation physique contiguë et 512 cycles mixtes par taille |

Les tests à debug-exit attendent le statut hôte (valeur invitée × 2) + 1. Ainsi 33 indique le retour normal, 37 une exception ou incohérence **attendue par le scénario**, et 35 un rejet ou une exception inattendue délibérément testée en T20. Le lanceur croise les marqueurs avec les traces. Le panic permanent ne parle pas ce protocole. Le pilote termine le processus hôte seulement après avoir observé le CPU arrêté dans le noyau.

Pour le contrôle ELF utiliser `readelf -hSlW`, `nm -u`, `objdump -h` et `size`. Les fichiers .gdb de l’archive ciblent les symboles et adresses du binaire testé. Une modification du code peut déplacer une instruction. Retrouver IRETD avec `objdump -d build/ring3/kernel.elf` avant de réutiliser un point d’arrêt absolu. Les journaux du dernier passage et les étapes non exécutées figurent au [rapport](VALIDATION.md).
