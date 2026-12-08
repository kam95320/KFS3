# Rapport de validation finale

Les onze suites ont réussi sur la dernière reconstruction propre. Les 137 marqueurs historiques correspondent exactement, en valeur et en ordre, à la référence antérieure à l’UMM. L’audit ultérieur du PDF officiel 2.1 figure dans la [matrice finale](SUBJECT-COMPLIANCE.md). Les preuves individuelles sont dans [le journal de la campagne](../../deliverables/validation/test.log).

## État initial et corrections

Le dépôt contenait déjà un PMM, deux tables de mapping dynamique, un heap, les deux breaks et un UMM avec scratch et scellement. Le module Ring 3 possédait sa TSS, son retour IRETD et des pilotes d’exceptions dans les invités spécialisés. La voie normale ne possédait pas de dispatch d’exceptions utilisable après démarrage. Plusieurs composants arrêtaient localement la machine. Le heap étendait son break une page à la fois pour une grosse demande et pouvait conserver une croissance partielle malgré un retour NULL.

| Module | Correction et décision | Expérience finale |
|---|---|---|
| 6.4.7 | Balayage des PDE et PTE, contrôles d’alias intercomposants. Remplacement de l’ancienne sonde VMM qui exposait une page de code identity-mappée par deux pages UMM. | GLOBAL PERMISSIONS, VMM T09 et Ring 3 sur les deux tailles |
| 6.5 | Validation des en-têtes heap, croissance transactionnelle, vérification des frontières vmalloc, protection des mappings et de la propriété lors de frame_free, réservation des données Multiboot nécessaires. Groupes de frames physiques avec taille exacte. | PHYSICAL RUN et MIXED ALLOCATORS à 3/10 Mio, échec injecté à la deuxième page de croissance, suites historiques préservées |
| 7 | IDT permanente et normalisation NASM partagée avec Ring 3. Panic VGA centralisé, réentrée vers CLI/HLT, conservation des diagnostics historiques de test. | Douze arrêts observés, dont deux sur l’ELF normal |
| 8 | Démonstration sélectionnée par option Multiboot sur l’ELF normal, audit ELF et cartes, reconstruction indépendante, cours et matrice. | Deux démonstrations, deux boots normaux via GRUB, GDB Ring 0/Ring 3. L’audit documentaire 2.1 figure dans la matrice finale. |

La première campagne a rencontré un timeout de l’ISO UMM à 3 Mio. La compilation de cette variante avec -Os a permis d’exécuter le protocole. La migration de la sonde VMM vers deux pages UMM a ensuite déclenché l’ancien contrôle qui attendait trois initialisations scratch. L’oracle en exige désormais exactement cinq pour couvrir également le code et la pile temporaires. Les deux erreurs ont disparu sur reconstruction propre.

## Campagne de non-régression

| Suite ou scénario | 3 Mio | 10 Mio | Observation |
|---|---|---|---|
| check, GRUB et KFS2 | PASS (exécution supplémentaire) | PASS | GDTR=0x800, limite 0x37, sept descripteurs, cinq couples de pile |
| test-pmm | PASS | PASS | Allocation, refus et épuisement/récupération |
| test-vmm | PASS | PASS | T01–T10, traduction et trois fautes attendues |
| test-heap | PASS | PASS | Limite physique atteinte à 3 Mio, limite virtuelle à 10 Mio |
| test-vmalloc | PASS | PASS | Bornes, taille, restitution, fragmentation et rollback |
| test-vbrk / test-kbrk | PASS | PASS | Croissance, diminution, conflits, restitution, invité fatal isolé |
| test-user | PASS | PASS | Suite fonctionnelle et cinq invités fatals par configuration |
| UMM, frame au-delà de 4 Mio | NON EXÉCUTÉ | PASS | Une machine à 3 Mio ne possède aucune telle frame |
| UMM, 1024 pages utilisateur occupées | NON EXÉCUTÉ | PASS | Les frames physiques libres à 3 Mio sont moins nombreuses que les 1024 pages de la fenêtre |
| test-ring3 | PASS | PASS | Quinze scénarios demandés, refus INT 13/14, corruption de propriété et exception inattendue |
| test-panic | PASS | PASS | Diagnostic explicite, #PF absence, #PF RO, #GP sélecteur, #UD et incohérence UMM |
| test-robust | PASS | PASS | Trois groupes par RAM, 512 cycles mixtes par invité |

La saturation naturelle du heap à sa borne virtuelle nécessite plus de RAM à 3 Mio. L’autre branche est exercée à 10 Mio. Le test d’épuisement physique provoqué s’exécute dans les deux configurations. Aucun échec sur la campagne finale. Les journaux individuels donnent chaque marqueur et les codes d’erreur. Le fichier historical.log contient les 137 correspondances, y compris le contrôle de démarrage.

### Les instructions Ring 3

| ID | Accès | Vecteur, code et adresse significative | 3 Mio | 10 Mio |
|---|---|---|---|---|
| T01 | Exécution | INT 0x30, CS=0x23 | PASS | PASS |
| T02 | Lecture RW | Signal, valeur contrôlée | PASS | PASS |
| T03 | Écriture RW | Signal et contenu vérifié | PASS | PASS |
| T04 | Lecture RO | Signal et contenu vérifié | PASS | PASS |
| T05 | PUSH/POP | Signal, valeur et ESP vérifiés | PASS | PASS |
| T06 | Écriture RO | #PF 7, 0x802000 | PASS | PASS |
| T07 | Lecture kernel | #PF 5, 0x400000 | PASS | PASS |
| T08 | Écriture kernel | #PF 7, 0x400000 | PASS | PASS |
| T09 | Lecture absente | #PF 4, 0x805000 | PASS | PASS |
| T10 | Écriture absente | #PF 6, 0x805000 | PASS | PASS |
| T11 | Lecture après libération | #PF 4, 0x805000, traduction préalablement utilisée | PASS | PASS |
| T12 | PUSH dans la garde | #PF 6, 0x803FFC | PASS | PASS |
| T13 | Écriture dans le code | #PF 7, 0x800000 | PASS | PASS |
| T14 | CLI | #GP 0 | PASS | PASS |
| T15 | Lecture de CR3 | #GP 0 | PASS | PASS |

Pour l’ensemble de la suite Ring 3, 2 invités sont sortis avec 33, 26 avec 37 et 2 avec 35. Les deux derniers correspondent au scénario T20 qui doit détecter une exception imprévue. Le pilote de panic observe le noyau arrêté puis ferme lui-même QEMU. Aucun délai expiré ne compte comme preuve de panic.

## Mesures et observations indépendantes

| Grandeur | Résultat et interprétation |
|---|---|
| ELF normal | 43 960 octets, i386 ELF32 EXEC, entrée 0x101179, Multiboot reconnu, aucun symbole externe non résolu |
| ISO normale | 5 318 656 octets. L’ISO transporte GRUB et le noyau |
| text/data/BSS selon size | 25 389 / 8 / 85 728 octets. BSS occupe de la RAM au chargement |
| Image physique liée | [0x100000, 0x11E000[, soit 122 880 octets réservés incluant alignements |
| Variation depuis les sources initiales recompilées | BSS 75 488 → 85 728 octets, image réservée 110 592 → 122 880, soit trois frames supplémentaires |
| Démonstration à 3 Mio | 448 frames libres après initialisation du heap et après restitution, soit 1 835 008 octets libres dans le pool |
| Démonstration à 10 Mio | 2240 frames libres aux mêmes points, soit 9 175 040 octets libres |
| Limite PMM | 2560 frames possibles à 4096 octets, soit 10 Mio physiques, avec des trous et réservations |
| Structures dans l’ELF normal | Répertoire 0x10E000, tables 0x10F000, 0x110000 et 0x111000, pile initiale de 16 Kio |
| Reproductibilité | SHA-256 ELF identique sur deux répertoires de compilation. Les ISO produites à deux instants diffèrent en empreinte. Les deux entrées de mesure figurent dans repro.log |
| Dépendances | Après mise à jour réelle du mtime de user_memory.h dans la copie indépendante, les objets consommateurs ont été recompilés et l’ELF relié à l’identique |

En démonstration GDB a lu CR0=0x80010011 et CR3=0x10E000. L’écran indiquait une base physique 0x120000, ksize=64, une VA vmalloc 0x400000, vsize=5000 et une page utilisateur RO. La libération a restitué le compteur initial de chaque machine.

Sur T12, juste avant IRETD, GDB a lu CS=8, SS=0x18 et ESP=0x10DF24. Le cadre préparé contenait 0x800160, 0x23, 2, 0x804000, 0x33. La TSS indiquait ESP0=0x11B790 et SS0=0x18. Avant le PUSH, CS=0x23, SS=0x33. À l’entrée C, ESP=0x11B72C, CS=8, CR2=0x803FFC. Pour T01, le retour observé a rétabli SS=0x18 et ESP=0x10DF70. Sur une faute de lecture Ring 0, GDB a lu un cadre de 17 mots terminé par vecteur 14, erreur 0, EIP=0x106339, CS=8, EFLAGS=2. L’ELF spécialisé possède son propre plan de liaison.

Les douze contrôles de panic ont observé EIP=0x101257 dans stop_cpu, IF=0 et HLT=1. Les #PF noyau visaient 0x800000 avec codes 0 et 3. Le sélecteur invalide a produit #GP 0x78 et l’opcode invalide #UD avec code synthétique zéro.

## Dépôt, diff et commandes

La dernière séquence est reproduite dans [TESTING.md](TESTING.md). Chaque commande Make a rendu 0. Les contrôles supplémentaires ont utilisé readelf, nm, objdump, size, grub-file, GDB, SHA-256 et cmp. Les journaux git-status.txt, git-diff-stat.txt et git-diff-check.txt capturent les vérifications de l’arbre. Git suit déjà 168 entrées sous build dans HEAD. Les nouvelles générations sont ignorées ; l’attribut de texte et le producteur du transcript monitor.txt imposent des fins de ligne LF et retirent les blancs terminaux. Les autres captures historiques initiales sont conservées. Pour une future remise, une désindexation explicite de build avec conservation des fichiers locaux peut être décidée séparément.

L’archive contient les sources compilables, les 17 chapitres, le rapport, les journaux et le patch de la mission. L’ISO normale issue de la dernière campagne reste accessible dans build/kfs2.iso. Le patch de mission se rapporte à l’arbre local initial contenant le travail UMM et Ring 3. Les objets, ELF et ISO sont reproductibles par compilation et n’entrent pas dans ce patch. Le fichier supplémentaire des différences sources depuis HEAD permet de reconstruire aussi le travail local antérieur.

## Inventaire du code de la mission

Le tableau compare l’arbre final à la copie locale prise avant les modifications. Les entêtes, macros, structures et recettes Make sont aussi reproduits dans le diff exact.

| Fichier | Fonctions, points d’entrée ou changement |
|---|---|
| `src/arch/i386/interrupts/entry.asm` | exception_entry, exception_vectors et stubs |
| `src/arch/i386/interrupts/idt.c` | idt_set_gate, idt_load, exceptions_init |
| `src/arch/i386/interrupts/interrupts.h` | Déclarations, constantes, structures ou protocole du lanceur |
| `src/arch/i386/interrupts/stubs.inc` | vector_stub, save_exception_context |
| `src/kernel/demo.c` | boot_option, memory_demo |
| `src/kernel/demo.h` | Déclarations, constantes, structures ou protocole du lanceur |
| `src/kernel/kernel.c` | kernel_halt, kernel_main |
| `src/kernel/panic/panic.c` | stop_cpu, exception_panic, begin_panic, kernel_panic |
| `src/kernel/panic/panic.h` | Déclarations, constantes, structures ou protocole du lanceur |
| `src/memory/heap/heap.c` | heap_halt, heap_release_page, check_block, kmalloc, heap_coalesce, kfree, ksize, heap_find_last, heap_owns_frame |
| `src/memory/heap/heap.h` | Déclarations, constantes, structures ou protocole du lanceur |
| `src/memory/pmm/pmm.c` | pmm_init, frame_first_free, frame_alloc, frame_free, phys_alloc, phys_size, phys_free |
| `src/memory/pmm/pmm.h` | Déclarations, constantes, structures ou protocole du lanceur |
| `src/memory/user/user_memory.c` | user_memory_halt, user_page_alloc |
| `src/memory/virtual/vbrk.c` | vbrk_halt, release_page, vbrk_owns_frame |
| `src/memory/virtual/vmalloc.c` | vmalloc_halt, release_page, vfree, vmalloc_owns_frame |
| `src/memory/virtual/vmalloc.h` | Déclarations, constantes, structures ou protocole du lanceur |
| `src/memory/vmm/vmm.c` | valid_frame_mapping, vmm_find_dynamic_alias |
| `src/tests/common/privilege_probe.c` | probe_set_gate (retirée/déplacée), probe_load_idt (retirée/déplacée) |
| `src/tests/common/privilege_probe.h` | Déclarations, constantes, structures ou protocole du lanceur |
| `src/tests/final/panic_cases.c` | panic_case |
| `src/tests/final/robust.c` | check_layout, robustness_run |
| `src/tests/ring3/ring3_entry.asm` | ring3_common, réutilisation des stubs et du prologue NASM |
| `src/tests/ring3/ring3_test.c` | ring3_test_run, cadre C partagé dans interrupts.h |
| `src/tests/user/user_test.c` | test_pages |
| `src/tests/vmm/vmm_test_fault.asm` | vmm_test_enter_user, vmm_test_user_done, vmm_test_user_end |
| `src/tests/vmm/vmm_test_runner.c` | install_fault_handler, test_user_restriction |
| `tests/check_boot.py` | nettoyage du transcript en fin de capture |
| `tests/check_panic.py` | reply, command, run |
| `tests/check_robust.py` | Déclarations, constantes, structures ou protocole du lanceur |

Les autres fichiers de la mission sont Makefile, README.md, REPORT.md, .gitignore, .gitattributes et build/checks/monitor.txt. Les 17 fichiers pédagogiques créés sont énumérés dans l’[index](README.md). Le manifeste de livraison liste également chaque journal et chaque copie source de l’archive.

## Limites

QEMU i386 mono-CPU, pagination non-PAE sans NX, espace d’adressage unique. Le balayage linéaire des tables et des propriétaires est adapté au plafond de 10 Mio. Le panic dépend d’une pile utilisable et du VGA. Aucune mesure sur matériel physique. Les mesures du rendu transmis et le verdict sur la version 2.1 figurent dans la [matrice](SUBJECT-COMPLIANCE.md).
