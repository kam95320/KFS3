# KFS3 — État après les modules 6.4.7 à 8

Le dernier passage propre a réussi les 11 suites et préservé les 137 scénarios historiques. Les deux nouvelles suites valident les permissions et la restitution en charge mixte, ainsi que l’arrêt réel du noyau après diagnostic. L’ELF mesure 43 960 octets et l’ISO 5 318 656 octets. La [matrice du sujet officiel 2.1](docs/final/SUBJECT-COMPLIANCE.md) valide le rendu préparé et identifie l’écart avec le commit local.

Le [rapport final détaillé](docs/final/VALIDATION.md) rassemble l’audit initial, les corrections, l’inventaire par fonction, les 15 scénarios Ring 3, les résultats et les limites. La [matrice](docs/final/SUBJECT-COMPLIANCE.md) précise la provenance du texte consulté. Le [journal de la dernière campagne](deliverables/validation/test.log) et le [diff de la mission](deliverables/KFS3-final.patch) accompagnent les cours dans l’[archive](deliverables/KFS3-final.zip).

## Rapports historiques

# KFS3 — Mémoire utilisateur

## Module 6.4.5.8 — User Memory Manager

### 1. Audit et décision d’architecture

L’arbre de départ contenait déjà un UMM local, une troisième table de pages,
la réservation virtuelle de la scratch page et l’activation de CR0.WP.
L’UMM était absent du Makefile. Le VMM appelait `user_owns_mapping()`
sans prototype, contrôlait l’autorisation de démappage de la scratch
dans la fonction de mapping et laissait `frame_free()` restituer une
frame UMM. La vérification UMM comparait l’adresse physique de la
traduction sans contrôler les permissions effectives. Les arrêts fatals
restaient silencieux et T04 utilisait encore l’ancienne borne du VMM.
L’arbre contenait aussi des fichiers générés modifiés ou absents sous
`build/`.

L’UMM conserve une case statique par page utilisateur. Les 12 bits bas,
libres dans une base physique alignée, suffisent à mémoriser les permissions
demandées dans la même case. Les autorisations temporaires sont des
scalaires privés. Le PMM reste propriétaire des bitmaps, et le VMM de
l’écriture des entrées matérielles. Les contrôles croisés sont effectués
pendant les appels, avec des métadonnées UMM initialement nulles dans
`.bss`. `pmm_init()`, `paging_prepare()`, puis `paging_enable()` suivent
l’ordre historique. L’UMM est utilisable après activation de la pagination,
indépendamment du heap.

### 2. Inventaire exhaustif du diff par rapport à HEAD

| Fichier | Changement |
| --- | --- |
| `Makefile` | Ajout de l’UMM freestanding, des modes de test fonctionnel et fatal, et de `test-user` dans `test`. |
| `src/arch/i386/boot.asm` | Préservation du changement local dans `paging_enable()`, qui active simultanément PG et WP. |
| `src/kernel/kernel.c` | `kernel_halt()` publie l’échec du démarrage dans les invités UMM. `kernel_main()` appelle leur point d’entrée après activation de la pagination. |
| `src/memory/heap/heap.h` | Borne locale `HEAP_END == SCRATCH_PAGE` conservée et dépendance de header explicite. |
| `src/memory/paging/paging.c` | Conservation de la table locale utilisateur. `paging_prepare()` l’initialise et valide PDE[2]. `paging_user_table()` la rend accessible. |
| `src/memory/paging/paging.h` | Déclaration de la table utilisateur. La scratch est la dernière page du VMM kernel et `USER_START == VMM_END`. |
| `src/memory/pmm/pmm.c` | `frame_is_allocated()` consulte les deux bitmaps. `frame_free()` vérifie la propriété UMM avant mutation. |
| `src/memory/user/user_memory.c`, `src/memory/user/user_memory.h` | Fichiers déjà présents localement et nouveaux dans le diff Git. Finalisation de la transaction et déclaration de ses gardes pour le VMM et le PMM. |
| `src/memory/vmm/vmm.c`, `src/memory/vmm/vmm.h` | Routage vers les tables kernel et utilisateur, contrôles des mappings et de la scratch, recherche d’alias. |
| `src/tests/vmm/vmm_test_runner.c` | T04, vérification de WP dès le démarrage, réutilisation des sondes matérielles pour l’UMM. |
| `src/tests/user/user_test.c` | Nouveau. Scénarios fonctionnels, vérifications durant la fenêtre scratch et contrôle d’IF. |
| `src/tests/user/user_fatal_test.c` | Nouveau. Injection d’une corruption par image de test. |
| `tests/check_user.py` | Nouveau. Vérification du protocole invité, des exceptions et des codes de sortie QEMU. |
| `REPORT.md` | Ce rapport, suivi du rapport historique. |
| `KFS3-6.4.5.8.patch` | Nouveau. Diff textuel complet des sources, tests et rapport depuis HEAD. |

`heap.c`, `pmm.h` et `linker.ld` ont été examinés. Le header PMM retrouve
sa version HEAD après retrait de l’inclusion locale de l’UMM. Le tableau
`heap_frames[]`, les validations de taille et les calculs de croissance et
de rétraction dépendent déjà de `HEAP_END`. Le script de lien inclut les
tables et métadonnées dans la zone réservée par le PMM jusqu’à
`__kernel_end`. Les fichiers préexistants de `build/` ont été préservés
pendant les essais.

### 3. Adresses, données et permissions

| Objet | Rôle |
| --- | --- |
| `[0x00000000, 0x00400000)` | Identity mapping d’amorçage, superviseur RW. |
| `[0x00400000, 0x00800000)` | Table dynamique kernel. `VMM_END` vaut toujours `0x00800000`. |
| `[0x00600000, 0x007FF000)` | Heap, 511 pages virtuelles et 511 cases de suivi. |
| `0x007FF000` | PTE 1023 de la table kernel. Présente uniquement pendant l’effacement, superviseur RW. |
| `[0x00800000, 0x00C00000)` | Table utilisateur, 1024 pages, avec PDE utilisateur RW. Chaque PTE sélectionne RO ou RW. |
| `user_frames[1024]` | Zéro signifie emplacement libre. Une case occupée contient la base physique et `PAGE_USER`, avec `PAGE_WRITABLE` pour RW. |
| `scratch_phys` | Base physique protégée pendant son initialisation et autorisée sur la scratch. Zéro en dehors de cette fenêtre. |
| `user_map_target` | VA autorisée au mapping pendant `user_page_alloc()`. Zéro hors transaction. |
| `user_unmap_target` | Adresse virtuelle autorisée au démappage pendant `user_page_free()`. Zéro hors transaction. |
| `used_bitmap`, `allocated_bitmap`, `free_frames` | Libre `(0,0)`, réservé `(1,0)`, alloué `(1,1)`. Le compteur mesure les bits libres. La propriété UMM affine l’état alloué. |

Le processeur combine les permissions du PDE et du PTE. WP impose les
permissions RO aux écritures superviseur. La scratch est dans PDE[1],
sans droit utilisateur aux deux niveaux. Le PMM peut transmettre une
frame au-dessus de 4 Mio à la scratch, puisque le VMM écrit sa base
physique dans un PTE et que le processeur effectue la traduction.
L’identity mapping conserve l’accès superviseur aux frames basses et
reste hors du contrôle d’alias dynamiques.

### 4. Fonctions et responsabilités

| Fonction | Rôle et invariant |
| --- | --- |
| `valid_user_page()` | Vérifie la plage semi-ouverte et l’alignement sur 4096 octets. |
| `valid_user_flags()` | Accepte exactement USER ou USER+RW. Le VMM ajoute PRESENT. |
| `user_page_index()` | Convertit une adresse déjà validée en indice 0–1023. |
| `user_owned_frame()` | Lit la case validée et masque les bits de permission pour obtenir la base physique. |
| `user_check_entry()` | Compare CR3, le PDE et le PTE attendus. Masque Accessed dans le PDE, Accessed et Dirty dans le PTE, que le processeur peut modifier. |
| `user_check_mapping()` | Croise case UMM, allocation PMM, base et droits matériels, puis exclut les autres mappings dynamiques. |
| `user_owns_frame()` | Protège la frame en cours d’effacement puis les frames présentes dans les cases UMM. Sert au PMM et à la politique des alias kernel. |
| `user_owns_mapping()` | Vérifie précisément le couple page utilisateur et frame enregistré. |
| `user_can_map()` | Exige le couple possédé et une autorisation de création en cours sur la VA. |
| `user_can_unmap()` | Exige simultanément l’adresse autorisée par la transaction et une case possédée. |
| `user_can_map_scratch()` | Autorise uniquement la base physique non nulle de la transaction en cours. |
| `user_can_unmap_scratch()` | Autorise le démappage de la scratch pendant la transaction d’initialisation. |
| `user_zero_frame()` | Armer la garde, mapper en superviseur RW, vérifier, écrire 4096 octets par accès volatil, retirer le PTE, vérifier sa disparition et révoquer la garde. |
| `user_irq_save()`, `user_irq_restore()` | Sauvegardent EFLAGS, masquent les IRQ pendant la transaction et rétablissent l’IF initial au retour normal. |
| `user_memory_halt()` | Écrit le motif, la VA, la PA et les entrées PDE/PTE brutes sur VGA puis arrête le noyau. Les images fatales diffusent aussi le motif et terminent QEMU avec leur code dédié. |
| `user_page_alloc()`, `user_page_free()` | Pilotent les cycles détaillés ci-dessous, avec retour `0` ou erreur récupérable `-1`. |
| `frame_is_allocated()`, `frame_free()` | Valident plage, alignement, initialisation et deux bits. La libération autorisée efface les deux bits puis incrémente une fois le compteur. Un refus intervient avant mutation. |
| `vmm_select_table()`, `valid_virtual_page()` | Sélectionnent la table des 4–8 Mio ou celle des 8–12 Mio, puis contrôlent l’alignement pour les mutations. |
| `valid_page_flags()`, `valid_frame_mapping()` | Imposent des droits compatibles avec la plage. Une page user exige une frame allouée par le PMM et le couple autorisé par l’UMM. Une page kernel ordinaire refuse une frame UMM. |
| `vmm_map_page()` | Vérifie plage, alignements et politique, puis écrit un PTE seulement si la case est entièrement vide. La scratch exige en plus les droits RW et l’autorisation temporaire. |
| `vmm_unmap_page()` | Vérifie les autorisations, efface le PTE présent et invalide le TLB avec `invlpg`. La frame reste allouée jusqu’à la libération explicite. `invlpg` est également utilisé à la pose du PTE. |
| `vmm_get_physical()` | Combine la base du PTE présent et l’offset dans la page. |
| `vmm_find_dynamic_alias()` | Examine les PTE présents dans les deux tables dynamiques, utilisateur d’abord. Renvoie la première VA correspondante hors de l’éventuelle VA exclue, ou zéro. |

### 5. Cycle d’allocation

1. Valider VA et droits, sauvegarder IF, puis indexer la case. Une case UMM
   déjà cohérente produit un refus récupérable. Une case possédée dont le
   PTE a divergé, un PTE présent orphelin ou une scratch résiduelle
   déclenchent un arrêt diagnostiqué.
2. Prendre une frame au PMM par son premier emplacement libre. Faute de
   frame, sortir sans mutation UMM. Une propriété UMM déjà enregistrée
   sur cette frame signale une incohérence PMM. Chercher ensuite les
   alias préexistants avant tout effacement. Un alias kernel historique
   rend ce candidat indisponible pour cet appel et le compteur est
   restauré. Un alias utilisateur vers la frame annoncée libre est fatal.
3. Protéger la frame par `scratch_phys`. Installer la scratch,
   vérifier le PTE/PDE, écrire toute la page à zéro, retirer le PTE et
   invalider sa traduction. Révoquer `scratch_phys` après vérification.
   Un échec scratch inattendu est fatal et garde la frame protégée.
4. Enregistrer la base et les permissions, autoriser cette seule VA et
   demander le mapping utilisateur. Révoquer aussitôt cette autorisation.
   En cas de refus, s’assurer qu’aucun mapping dynamique
   ne référence la frame, annuler la propriété, rendre la frame et
   restaurer IF. Le test provoque ce trajet avec une entrée logicielle
   non présente mais non nulle, préservée par le VMM.
5. Contrôler à nouveau PMM, PTE/PDE et alias avant de rendre la page
   utilisable à l’appelant et de restaurer IF.

### 6. Cycle de libération

1. Valider la VA et masquer les interruptions. Une case vide sans mapping
   présent produit un refus. Un mapping orphelin, absent, vers une autre
   frame, avec des droits inattendus ou avec un alias dynamique déclenche
   l’arrêt avant la restitution physique.
2. Autoriser le démappage de cette seule VA. Le VMM efface le PTE et
   invalide le TLB. Vérifier la case matérielle vide puis révoquer
   l’autorisation. Un échec avant cette vérification conserve la frame.
3. Effacer la case UMM puis rendre la frame au PMM et restaurer IF.
   Un refus PMM à cette étape est fatal. L’effacement des données est
   effectué à chaque nouvelle attribution UMM.

Le démarrage commence par `cli` et le noyau actuel n’installe ni gestion
d’IRQ de production ni démarrage de CPU secondaire. La transaction masque
tout de même les interruptions masquables durant les transitions et
préserve IF. Le test active IF avec les deux PIC masqués, vérifie IF dans
la scratch et au retour d’un succès d’allocation, d’un refus et d’une
libération. Cette protection repose sur l’exécution mono-CPU et sur
l’absence d’appel mémoire depuis un NMI.

### 7. Suite permanente et scénarios QEMU

`user_test_run()` initialise le heap, conserve un bloc témoin et lance les
fonctions ci-dessous. `physical()` et `unmapped()` interrogent la traduction.
`fill()` et `verify_contents()` écrivent ou contrôlent chaque octet.
`user_test_scratch_active()` observe le PTE et tente la libération PMM et
les alias pendant l’autorisation. `scratch_clear()` vérifie l’effacement
du PTE et les gardes après la transaction. `interrupt_flag()` lit EFLAGS et
`port_read()` sauvegarde les masques restaurés par `test_interrupt_state()`.

| Fonction | Scénarios |
| --- | --- |
| `test_pages()` | RW, RO, 4096 octets à zéro, offsets, indépendance de deux pages et réutilisation d’une frame salie. Lance `user_test_mmu()`. |
| `test_guards()` | Bornes, alignements, bits interdits, doubles opérations, accès directs PMM/VMM, refus d’un remapping direct même avec le bon couple propriétaire et frame, alias nouveaux et scratch. |
| `test_rollback()` | Alias kernel préexistant vers une frame libre, vérification des octets inchangés, puis échec réel de création du PTE après effacement et vérification des compteurs. |
| `test_high_frame()` | Retient les frames basses et salit une frame au-dessus de 4 Mio via le VMM. Vérifie que l’UMM récupère cette frame précise en RO et lit 4096 zéros. |
| `test_exhaustion()` | Force l’échec physique et la récupération après libération. Remplit aussi naturellement les pages disponibles jusqu’à la limite physique ou virtuelle. |
| `test_cycles()`, `test_interrupt_state()` | 32 cycles avec salissure et contrôle du compteur. Contrôle séparé de l’IF du noyau et de celui de l’appelant. |
| `test_limits()` | T04 emploie USER_END et conserve les autres bornes. Vérifie séparément le dernier PTE kernel ordinaire, la scratch et la politique à USER_START. |
| `test_permissions()`, `test_user_restriction()`, `user_test_mmu()` | WP actif au boot. Réutilisent IDT et TSS de test pour une lecture CPL3 réussie sur la page UMM RO, une lecture CPL3 refusée sur un PTE kernel, une écriture CPL0 refusée sur la page RO et une lecture CPL0 de la scratch retirée qui déclenche une faute de page. |
| `user_test_run()` de l’image fatale | Injecte une corruption unique puis appelle l’UMM. Chaque image doit émettre le diagnostic et s’arrêter à l’endroit attendu. |
| `protocol()` et entrée de `check_user.py` | Vérifient l’ordre et le contenu du protocole, le nombre de fautes et le code de sortie QEMU. Lancement indépendant pour les deux tailles de RAM et chaque corruption. |

| # | Scénario | 3 Mio | 10 Mio |
| ---: | --- | --- | --- |
| 1 | Allocation RW et lecture/écriture | PASS | PASS |
| 2 | Allocation RO et faute matérielle à l’écriture | PASS | PASS |
| 3 | Traduction avec offset, y compris le dernier octet | PASS | PASS |
| 4 | Effacement des 4096 octets | PASS | PASS |
| 5 | Même frame après salissure | PASS | PASS |
| 6 | Frame sale au-dessus de 4 Mio | NON EXÉCUTÉ | PASS |
| 7 | Pages simultanées indépendantes | PASS | PASS |
| 8 | Adresses hors plage | PASS | PASS |
| 9 | Adresses non alignées | PASS | PASS |
| 10 | Flags incorrects | PASS | PASS |
| 11 | Double allocation | PASS | PASS |
| 12 | Double libération | PASS | PASS |
| 13 | Mapping user direct, frame libre, réservée ou allouée hors UMM | PASS | PASS |
| 14 | Alias kernel/user nouveaux et alias kernel préexistant | PASS | PASS |
| 15 | Libération PMM directe, y compris pendant la scratch | PASS | PASS |
| 16 | Démappage direct d’une page utilisateur | PASS | PASS |
| 17 | Usage direct de la scratch | PASS | PASS |
| 18 | Épuisement physique et récupération | PASS | PASS |
| 19 | Épuisement virtuel avec frames physiques libres | NON EXÉCUTÉ | PASS |
| 20 | Rollback après refus réel du VMM | PASS | PASS |
| 21 | Compteurs PMM conservés après refus | PASS | PASS |
| 22 | Scratch absente dans la table et inaccessible à la MMU | PASS | PASS |
| 23 | Autorisations temporaires révoquées, IF restauré | PASS | PASS |
| 24 | Intégrité du heap et réutilisation du bloc témoin | PASS | PASS |
| 25 | Cycles répétés | PASS | PASS |
| 26a | PTE présent sans propriétaire | PASS | PASS |
| 26b | PTE manquant pour une case possédée | PASS | PASS |
| 26c | Droits du PTE corrompus | PASS | PASS |
| 26d | PTE redirigé vers une autre frame | PASS | PASS |
| 26e | Alias kernel ajouté par corruption directe d’un PTE | PASS | PASS |

À 3 Mio, la RAM physique de l’invité s’arrête avant 4 Mio. Le scénario 6
épuise effectivement les frames disponibles en cherchant une candidate
au-delà de cette adresse. Pour le scénario 19, même le plafond théorique
au-dessus du premier Mio est de 512 frames à 3 Mio, avant les réservations
du noyau et du firmware. La table utilisateur contient 1024 cases. Le test
remplit les cases jusqu’à la dernière frame disponible et observe
l’échec physique avec au moins une VA libre. À 10 Mio, il remplit les
1024 cases et vérifie qu’il reste des frames.

Les trois fautes attendues par invité fonctionnel sont contrôlées avec
CR2 et le code d’erreur dans l’invité, puis comptées par l’hôte. Les cinq
invités de corruption par taille mémoire sortent avec le code hôte 37
et sans faute de page. Aucun débogage GDB. Le moniteur QEMU a servi au
contrôle du démarrage et au diagnostic d’un premier échec avant
l’entrée du noyau dans l’image fonctionnelle 3 Mio. Le retrait du
code inaccessible à la liaison de cette seule image de test a permis
son démarrage. Le même symptôme a été observé pour l’invité kbrk à
3 Mio après ajout de l’UMM. La même option y conserve tous les scénarios
historiques et permet le démarrage. Les images fonctionnelles et fatales sont
construites dans des répertoires distincts.

### 8. Non-régression et consommation

La référence `ba7e79a` a été reconstruite et exécutée dans une copie
indépendante. Le décompte inclut le contrôle de démarrage et le bloc de
régressions heap pour chaque taille de RAM. Le marqueur final `HEAP PASS`
résume chaque invité heap.

| Commande | Référence | Module 6.4.5.8 |
| --- | --- | --- |
| `make clean`, `make` | Construction de référence | PASS |
| `make check` | 1 | PASS, 1 |
| `make test-pmm` | 6 | PASS, 6 |
| `make test-vmm` | 10 | PASS, 10 |
| `make test-heap` | 12 | PASS, 12 |
| `make test-vmalloc` | 40 | PASS, 40 |
| `make test-vbrk` | 22 | PASS, 22 |
| `make test-kbrk` | 46, dont 2 invités fatals | PASS, 46 |
| `make test-user` | Nouvelle suite | PASS, 2 invités fonctionnels et 10 invités fatals |
| `make test` | 7 suites, 137 scénarios historiques | PASS, 8 suites et 137 marqueurs historiques correspondants |
| `git diff --check` | CR en fin de ligne dans le journal QEMU local préexistant | FAIL global sur `build/checks/monitor.txt`. PASS pour les sources, les tests et le rapport. |

Le moniteur du test de démarrage à 10 Mio a relevé `CR0=0x80010011`
(PG et WP actifs) et `CR2=0`. Aucun symbole indéfini à la liaison et
l’en-tête ELF est reconnu comme Multiboot.

| Mesure de l’image de production | Référence | Module 6.4.5.8 | Différence |
| --- | ---: | ---: | ---: |
| ELF | 33 116 o | 38 160 o | +5 044 o |
| ISO | 5 308 416 o | 5 312 512 o | +4 096 o |
| `.bss` | 67 264 o | 75 488 o | +8 224 o |
| `__kernel_end` | `0x00118000` | `0x0011B000` | +12 288 o, soit 3 frames réservées |

Les métadonnées ajoutent 4096 octets pour la table matérielle,
4096 pour la table de propriété et 12 pour les trois autorisations.
`heap_frames[]` contient une case de moins, soit 4 octets économisés.
Les alignements expliquent l’écart entre les tailles des symboles et
l’emprise physique réservée par le PMM. La scratch prend une page
virtuelle hors heap et ne réserve aucune frame physique supplémentaire
au repos. Le noyau et l’ISO restent sous la limite de 10 000 000 octets.
Les essais à 3 Mio ont démarré et vérifié la pression mémoire, la
récupération et l’intégrité du heap avec les nouvelles métadonnées.

### 9. Limites et diff

Ce module gère un seul répertoire de pages sur un seul CPU. Les scans de
propriété et d’alias sont bornés par les tables statiques. La recherche
d’alias repose sur les deux tables dynamiques du noyau et sur les API
VMM qui les modifient. Une corruption arbitraire du noyau reste hors de
ces garanties. La protection des transitions repose sur IF et exclut
la réentrance NMI. La mémoire reste accessible au superviseur via
l’identity mapping sous 4 Mio. Ce module fournit une API d’allocation à
une VA choisie, sans sélection automatique d’une autre VA.

Un alias kernel préexistant sur la première frame PMM libre entraîne un
refus récupérable. Tant que le propriétaire de cet alias le conserve,
les tentatives UMM peuvent donc rencontrer la même frame et échouer,
même si d’autres frames sont libres. Ce choix conserve l’ordre
d’allocation PMM et évite de retirer un mapping kernel étranger.

Le [diff final](KFS3-6.4.5.8.patch) part de `ba7e79a` et inclut les
changements locaux retenus, les nouveaux fichiers et ce rapport.
Les fichiers générés de `build/` et le fichier de patch lui-même en
sont exclus. Aucun commit ni push.

---

# Refactorisation KFS2

## Organisation actuelle de KFS3

Les chemins des sources actives sont documentés dans [README.md](README.md).
Le noyau est dans `src/kernel/`, le démarrage, la GDT et la pile dans
`src/arch/i386/`, et le pilote VGA dans `src/drivers/vga/`. La mémoire
est répartie entre `src/memory/paging/`, `src/memory/pmm/`,
`src/memory/vmm/`, `src/memory/heap/` et `src/memory/virtual/`.
Les tests invités sont dans `src/tests/` et les scripts hôtes dans `tests/`.
Les fichiers `.o` et `.d` reproduisent cette organisation sous `build/`
ou sous le répertoire de la suite.

La validation de la réorganisation a donné les mêmes résultats sous QEMU i386
avant et après le déplacement, avec sept suites et 111 scénarios réussis.
Les sept binaires ELF comparés après retrait des symboles sont identiques.
Une modification temporaire de `src/memory/pmm/pmm.h` a recompilé les douze
objets dépendants de la construction normale, puis relancé la liaison.

Les sections suivantes décrivent la refactorisation historique de KFS2.
Les arbres anciens et les références d’archive y datent de cette étape.
`Makefile.avant-build-lab` conserve les chemins de la construction historique.

## Retour arriere

Le repertoire .git present est vide : aucun depot Git exploitable. Avant les
modifications, copie de src/, boot/, Makefile, Makefile.avant-build-lab,
linker.ld, kernel.elf et kfs1.iso dans /tmp/kfs2-before.
La copie durable des sources initiales se trouve dans archive/kfs3/.
Aucun commit ni push.

## Arborescence

Avant (hors repertoires proteges vides) :

```text
.gitignore
Makefile
Makefile.avant-build-lab
linker.ld
boot/grub/grub.cfg
src/{boot.asm,kernel.c}
build/                         # genere
build-lab/{boot.o,kernel.o,iso/} # genere
kernel.elf                     # genere
kfs1.iso                       # genere
```

Apres :

```text
.gitignore
Makefile
Makefile.avant-build-lab        # ancienne reference conservee
linker.ld                      # inchange
REPORT.md
boot/grub/grub.cfg
src/{boot.asm,kernel.c,vga.c,vga.h,gdt.c,gdt.h,stack.c,stack.h}
archive/kfs3/{README.md,Makefile,linker.ld,src/,boot/}
tests/check_boot.py
build/{boot.o,kernel.o,vga.o,gdt.o,stack.o,*.d,kernel.elf,kfs2.iso,iso/,checks*/}
```

## Classement exhaustif et mouvements

| Categorie | Fonctions / symboles de code initiaux | Destination |
|---|---|---|
| Obligatoire KFS2 | gdt_install ; stack_dump | `src/arch/i386/boot.asm` et `src/arch/i386/stack.c` |
| Demarrage et support obligatoire | _start ; vga_put_char_color, vga_put_text_color, vga_put_hex_color, vga_print_hex_color, vga_clear ; kernel_main | `src/arch/i386/boot.asm`, `src/drivers/vga/vga.c` et `src/kernel/kernel.c` |
| Diagnostic evaluation | gdt_test | `src/arch/i386/gdt.c` |
| Preparation KFS3 | paging_prepare, paging_enable ; alloc_page ; idt_set_gate, idt_prepare ; outb, pic_write, pic_prepare ; timer_handler, breakpoint_handler, page_fault_repair, page_fault_handler ; page_fault_entry, breakpoint_entry, timer_entry ; allocation_test ; heap_init, heap_split, kmalloc, heap_merge, kfree, heap_test | archive/kfs3/src/ : sources completes initiales |
| Experimental sans consommateur actuel | collecte mmap integree a kernel_main, memory_regions, memory_region_count | archive/kfs3/src/kernel.c |

Aucune fonction initiale n'est detruite definitivement. Les fonctions KFS3 et
leurs donnees sont retirees de la liaison KFS2. La collecte mmap n'avait aucun
lecteur : elle reste archivee. Aucun autre code n'a ete declare mort sur le seul
critere d'absence d'appel dans kernel_main.

References indirectes verifiees : _start est ENTRY dans linker.ld ; les stubs
page_fault_entry, breakpoint_entry et timer_entry appellent leurs gestionnaires
C externes et sont installes par adresse dans l'IDT. paging_enable est appele
depuis C. stack_bottom et stack_top sont definis en assembleur et references
par stack.c. Les labels reload_cs et halt sont internes a boot.asm.

## Responsabilites et dependances

boot.asm garde l'en-tete Multiboot, la GDT (nul + six segments), sa copie
physique a 0x800, LGDT, le saut lointain, les rechargements DS/ES/FS/GS/SS,
la reservation de 16 Kio et l'initialisation ESP. L'ABI cdecl et les deux
arguments Multiboot transmis a kernel_main restent identiques.

kernel_main appelle gdt_test, puis stack_dump et attend avec HLT, interruptions
desactivees depuis _start. gdt.c lit GDTR/CS/DS/SS et utilise vga.h.
stack.c utilise vga.h et les deux symboles assembleur de bornes. Le tampon
snapshot reste static ; le pilote VGA ne publie aucune variable globale et
son ecriture elementaire reste static. Les headers ne publient que les
interfaces et les couleurs utilisees. Aucun module additionnel de production.

L'ancien alias VGA 0x00400000 dependait de paging_prepare/paging_enable.
Sans pagination, vga.c utilise explicitement l'adresse physique 0xB8000.
IDT, PIC, exceptions de test, allocation, tas et mmap sortent du demarrage.
L'installation GDT precede toujours C ; le diagnostic GDT precede toujours
le stack dump. Comme avant, le stack dump efface le diagnostic GDT de l'ecran.

## Construction et fichiers modifies

Modifies a cette etape : Makefile, boot/grub/grub.cfg, `src/kernel/kernel.c`
et `src/arch/i386/boot.asm` (chemins actuels).
Ajoutes : six fichiers vga/gdt/stack, tests/check_boot.py, REPORT.md,
archive/kfs3/. linker.ld reste identique.

Le Makefile compile explicitement les quatre modules C et boot.asm, suit les
headers avec -MMD -MP, et lie exclusivement ces objets avec ld elf_i386.
Options freestanding, absence de runtime hote, -march=i386, -Wall -Wextra
-Werror. Tous les produits courants sont sous build/. all, run, clean, fclean,
re restent disponibles ; check ajoute les controles statiques et un boot QEMU.
L'ancien nom kfs1.iso devient build/kfs2.iso. GRUB demarre automatiquement
(timeout=0) et affiche le nom KFS2. Les limites de 10 000 000 octets sont
controlees pour ELF et ISO (plus strict que 10 Mio).

## Validation

Les resultats mesures sont completes ci-dessous. Le test QEMU est un test
externe : il lit les registres, la RAM physique VGA, les sept descripteurs et
la capture static. Il verifie les cinq adresses successives, les valeurs
capturees affichees et leur appartenance aux bornes de pile. Le bit accessed
des descripteurs est autorise a etre positionne par le CPU.

La pile courante peut etre reutilisee par les appels VGA apres capture : comparer
les valeurs affichees a la RAM de la pile au repos serait incorrect. Ce test
compare donc au tampon capture. Il ne remplace pas un arret instruction par
instruction au moment de chaque lecture, ni une injection de tous les cas
invalides des precedents tests de robustesse (scripts non presents ici).

| Controle execute | Resultat |
|---|---|
| Reconstruction initiale dans /tmp/kfs2-before et boot de reference | Reussis |
| make re apres refactorisation | Reussi, aucun avertissement C/assembleur/liaison |
| Compilation stricte | -Wall -Wextra -Werror, quatre modules C |
| nm -u build/kernel.elf | Sortie vide : aucun symbole non resolu |
| grub-file --is-x86-multiboot | Code retour 0 |
| readelf -h -l | ELF32 Intel 80386, EXEC, pas de segment INTERP/DYNAMIC, GNU_STACK RW |
| En-tete Multiboot | Section chargeable a l'offset 0x1000, dans les 8192 premiers octets |
| QEMU via ISO GRUB | Trois demarrages independants reussis |
| GDTR et segments sur les trois boots | Base 0x800, limite 0x37, CS=0x08, DS=0x10, SS=0x18 |
| Sept descripteurs en RAM physique | Conformes au modele, avec bit accessed CPU autorise |
| Stack dump sur les trois boots | Cinq couples adresses/valeurs conformes a la capture ; adresses alignees dans la pile |
| Pagination retiree | CR0=0x00000011, CR3=0 dans la trace finale ; VGA physique operationnel |
| Taille ELF avant / apres | 15 100 / 13 704 octets |
| Taille ISO avant / apres | 5 289 984 / 5 287 936 octets ; inferieur a 10 MB |
| Integrite archive | cmp des deux sources avec la sauvegarde : identiques ; linker.ld inchange |

Exemple mesure apres (identique sur les trois boots) :

```text
STACK BOTTOM: 00103000
STACK TOP: 00107000
ESP SNAPSHOT: 00106FB0
ADDRESS       VALUE
00106FB0       0010204C
00106FB4       00000018
00106FB8       00106FB0
00106FBC       00000001
00106FC0       00107000
```

Reference reconstruite : memes bornes, ESP=0x00106F98 et valeurs
00000080, 00000000, 00106F98, 00000001, 00107000. Les adresses et valeurs
internes de pile ne sont pas des constantes contractuelles : simplification de
kernel_main, changement d'adresses des fonctions et retrait des appels KFS3
modifient normalement son contenu. Les cinq pas de quatre octets et les bornes
restent valides. L'affichage final garde la meme presentation.

Traces consultables : build/compilation.log, build/reference-before/,
build/checks/, build/checks-2/, build/checks-3/ (screen.txt, registers.txt,
vga.bin, snapshot.bin, gdt.bin, monitor.txt, qemu.log). Les traces brutes du
moniteur contiennent ses sequences d'edition de ligne. make check reproduit
les controles statiques et un boot ; relancer deux fois pour trois boots.

## Regressions et limites

Aucune regression observee sur les exigences KFS2 enumerees dans la demande.
Les tests KFS3 et la collecte mmap sont volontairement absents du noyau livre,
mais integralement conserves dans archive/kfs3/. Le diagnostic GDT est encore
efface par le stack dump, comme dans la reference ; les registres sont verifies
independamment par QEMU. Le choix timeout=0 rend le boot GRUB automatique.
Les noms/emplacements des artefacts changent intentionnellement ; utiliser
make run ou build/kfs2.iso.

Les anciens scripts/tests de robustesse mentionnes dans la demande ne sont pas
presents. Leur couverture complete n'est donc pas revendiquee. La logique du
stack dump et ses gardes sont conservees ; les tests executes ici couvrent les
boots normaux et la coherence du resultat capture/affiche. Validation sous
QEMU uniquement, sans execution sur machine physique. Le sujet officiel
n'etait pas fourni : la conclusion de conformite porte sur les exigences
explicitement enumerees par l'utilisateur.

Le resultat constitue un noyau KFS2 autonome, freestanding i386, demarrant via
GRUB, avec GDT a l'adresse physique imposee, pile reservee/initialisee et stack
dump securise conserve. Aucune fonctionnalite nouvelle du noyau n'a ete ajoutee.
