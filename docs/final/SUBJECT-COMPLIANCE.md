# Conformité au sujet KFS_3 — Memory, version 2.1

**Verdict. Les huit exigences du chapitre V sont CONFORMES pour le rendu préparé.** Le contenu du chapitre VII est présent et reproductible après extraction. Le commit local `ba7e79a` est **NON CONFORME** comme rendu final. La remise effective sur le dépôt d’évaluation est **NON VÉRIFIÉE**.

Référence primaire fournie par l’utilisateur : [en.subject.pdf](../../en.subject.pdf), 42 Staff, version imprimée **2.1**, 13 pages PDF lues, illustrations comprises. Les numéros ci-dessous suivent la pagination imprimée. SHA-256 : `dcf0e9b227d905ab6fb1684abe0953675c562346b87e5f40f1227a07e11b567d`.

## Chapitre V, partie obligatoire, p. 10

| Nº | Exigence, dans l’ordre du sujet | Verdict | Preuve |
|---|---|---|---|
| 1 | Activer la pagination | CONFORME | Sur l’ISO du rendu à 3 et 10 Mio, QEMU lit CR0=0x80010011 (PG et WP actifs) et CR3=0x0010E000. Le processeur atteint la fin du démarrage avec la pagination active. |
| 2 | Gérer pagination et droits par des structures mémoire | CONFORME | Répertoire et tables de 1024 entrées dans `paging.c`. Le VMM installe et retire les PTE et invalide le TLB. GLOBAL PERMISSIONS vérifie les entrées. VMM T09 et Ring 3 T06/T13 provoquent effectivement les refus d’écriture attendus. |
| 3 | Définir les espaces kernel et utilisateur | CONFORME | Identity map superviseur [0, 4 Mio[, fenêtre dynamique kernel [4, 8 Mio[, utilisateur [8, 12 Mio[. Depuis CPL3, T07/T08 reçoivent #PF à 0x00400000 avec les erreurs 5 et 7. |
| 4 | Créer et retrouver des pages mémoire | CONFORME | `frame_alloc` acquiert une frame, `user_page_alloc` crée une page et `vmm_get_physical` retrouve sa traduction avec déplacement. VMM T05 et UMM OFFSET passent aux deux tailles de RAM. |
| 5 | Allouer, libérer et retrouver la taille d’une allocation | CONFORME | Les suites heap et vmalloc exercent les trois opérations, les pointeurs invalides et la double libération. Les contrats de taille figurent ci-dessous. |
| 6 | Fournir ces opérations en mémoire physique et virtuelle | CONFORME | `phys_alloc/phys_size/phys_free` prennent ou rendent une base **physique** et suivent le groupe de frames. PHYSICAL RUN vérifie deux frames adjacentes, la taille et la restitution. `vmalloc/vsize/vfree` gèrent un intervalle **virtuel**. Le heap kernel a le contrat distinct vérifié ci-dessous. |
| 7 | Afficher un diagnostic et arrêter le noyau lors d’un panic | CONFORME | IDT permanente, dispatch vers `exception_panic`, diagnostic VGA puis CLI/HLT. Douze cas à 3/10 Mio, dont deux avec l’ELF normal. Le pilote lit VGA et observe EIP dans `stop_cpu`, IF=0 et HLT=1. |
| 8 | Limiter le travail rendu à 10 MB | CONFORME (rendu préparé) | Somme des **69 fichiers décompressés**, image incluse : **5 522 784 octets**. Marge de **4 477 216 octets** sous le seuil décimal. Le détail des autres périmètres figure plus bas. |

La note de fin du chapitre V distingue une erreur permettant de poursuivre et une situation exigeant l’arrêt. **CONFORME.** Un pointeur invalide, une taille nulle ou une croissance impossible rendent une valeur d’échec. Les tests de rollback vérifient ensuite les compteurs, les mappings et la poursuite des allocations. Une contradiction de propriété ou une exception irrécupérable produit un diagnostic et arrête le noyau. Les tests de panic contrôlent l’arrêt par observation du CPU.

## Chapitre III, objectifs, p. 7

Le sujet appelle les deux familles des *helpers* et introduit les noms par « like ». Il impose les opérations dans les deux domaines au chapitre V. Il ne spécifie ni prototype, ni contiguïté multipage de `kmalloc`, ni restitution immédiate de chaque frame par `kfree`, ni unité du break. Les verdicts suivants portent sur ce texte et sur le contrat effectivement implémenté.

| Fonction | Verdict | Argument, effet et preuve |
|---|---|---|
| `kmalloc(n)` | CONFORME | Le heap superviseur acquiert des frames PMM à la croissance. Il renvoie une **adresse virtuelle kernel**, alignée sur 8, pour au moins n octets contigus virtuellement. Sonde : 5000 octets à VA 0x00600010 sur deux frames séparées. La contiguïté physique n’est pas garantie. |
| `kfree(p)` | CONFORME | Libère le bloc désigné par sa base virtuelle et fusionne les blocs libres. Les frames restent la propriété du heap jusqu’à réduction du break. La sonde a constaté que la deuxième frame restait allouée et qu’une seconde libération du bloc rendait −1. |
| `ksize(p)` | CONFORME | Rend la **capacité utilisable** d’un bloc occupé, susceptible d’inclure l’arrondi ou un petit reliquat. La sonde a lu 5000, puis 0 après libération. La suite heap contrôle les cas de fusion et de réutilisation. |
| `kbrk(delta)` | CONFORME | Incrément signé multiple de 4096, retour de l’ancienne borne **virtuelle**. L’extension acquiert des frames ; la réduction d’une queue libre les démappe puis les restitue au PMM. Une réduction d’une page a rendu 0x00602000 et replacé le break à 0x00601000. |
| `vmalloc(n)` | CONFORME | Réserve une plage virtuelle continue, mappe une frame par page et annule une extension incomplète. Les suites vmalloc et de robustesse contrôlent l’accès multipage et les allocations voisines. |
| `vfree(p)` | CONFORME | Valide la tête et les frames de toute la plage avant de démapper et de restituer les frames. La suite vmalloc contrôle les doubles libérations et les compteurs. |
| `vsize(p)` | CONFORME | Rend la **taille demandée** uniquement à la tête d’une allocation vivante. La démonstration a relevé 5000 pour deux pages réservées. Les adresses invalides donnent 0. |
| `vbrk(delta)` | CONFORME | Déplacement signé à l’octet, retour de l’ancienne borne, mapping aux frontières de pages. Tests de croissance sous-page, multipage, réduction, épuisement et rollback à 3/10 Mio. |

**Expérience de fragmentation physique.** Une sonde isolée a réservé la frame 0x00120000 entre les deux acquisitions du heap. Le noyau a servi `kmalloc(5000)` avec les frames 0x0011F000 et 0x00121000. Les deux extrémités du bloc ont conservé leurs valeurs. Après `kfree`, `ksize` a rendu zéro. Après réduction par `kbrk` et restitution de la frame intercalée, le compteur a retrouvé 448 à 3 Mio et 2240 à 10 Mio. Pour un appelant qui a besoin d’une base et d’une continuité physiques, l’API dédiée est `phys_alloc`. Le code du noyau rendu reste identique octet pour octet à celui de la campagne précédente. [Relevé de la sonde](../../deliverables/validation/physique-2.1.log)

## Chapitres IV et VII

| Référence | Verdict | Vérification |
|---|---|---|
| IV.1 et IV.2, p. 8–9, langage, outils et Makefile | CONFORME | C99 freestanding, NASM, GCC, QEMU et Makefile fourni. Le sujet laisse le choix de l’émulateur et du langage. |
| IV.2.2, p. 9, compilation autonome | CONFORME | `-fno-builtin -fno-stack-protector -nostdlib -nodefaultlibs`. Les options d’exceptions C++ et de RTTI de l’exemple ne s’appliquent pas au C/NASM. Liaison directe des objets, aucune bibliothèque hôte, `nm -u` vide et aucune section dynamique. |
| IV.3, p. 9, script de liaison propre | CONFORME | `ld -m elf_i386 -T linker.ld`. Le script définit l’entrée, les sections et les bornes. Premier LOAD à 0x00100000, entrée à 0x00101179. |
| IV.4, p. 9, architecture i386 (x86) | CONFORME | Compilation `-m32 -march=i386`, NASM ELF32, machine ELF Intel 80386, Multiboot reconnu, démarrage QEMU x86 32 bits. Le test utilise un CPU émulé disposant de WP et d’INVLPG. |
| VII, p. 12, contenu du rendu | CONFORME (arbre préparé) | Après extraction, l’archive contient Makefile, linker.ld, boot/, src/, tests/ et une seule image hybride GRUB/El Torito sous images/kfs3.iso. Reconstruction depuis l’archive et comparaison binaire avec le noyau extrait de cette ISO réussies. |
| VII, capacité du commit local HEAD à servir de rendu intégral | NON CONFORME | `git ls-tree -lr HEAD` totalise 27 154 808 octets, dont 21 733 555 dans build/. Des sources actuelles, dont l’UMM et le panic, restent hors de ce commit. L’ancienne images/kfs2.iso contient un ELF différent. |
| VII, dépôt effectivement remis aux évaluateurs | NON VÉRIFIÉ | Aucun commit ni push demandé ou effectué. Le ZIP transporte l’arborescence à placer à la racine du dépôt de rendu. |

Le chapitre II explique les mécanismes et leurs usages possibles. IV.5 recommande de la documentation et IV.6 laisse le choix de la base de départ. Le chapitre VI est facultatif.

## Mesure de la limite et de la mémoire

Le sujet applique la limite au « work » et ne définit pas la méthode de comptage. Le contrôle utilise **10 000 000 octets** et additionne les tailles logiques de tous les fichiers destinés à la remise, avant compression. L’ISO est comptée une seule fois. [Rendu prêt à extraire](../../deliverables/KFS3-rendu-2.1.zip)

| Périmètre | Octets | Sens |
|---|---:|---|
| Sources, tests, configuration GRUB, Makefile, linker.ld et deux fichiers de configuration Git | 204 128 | Tous les fichiers du rendu hors ISO |
| ISO normale | 5 318 656 | Image amorcée à 3 et 10 Mio |
| Rendu décompressé, image incluse | **5 522 784** | Périmètre évalué pour V.8 |
| ZIP de transport | 2 155 134 | Taille de transfert |
| ELF dans l’ISO | 43 960 | Déjà inclus dans l’image |
| Empreinte de l’image noyau en RAM | 122 880 | [0x100000, 0x11E000[, BSS et alignements inclus. `size` donne text=25 389, data=8, bss=85 728. Les besoins dynamiques s’ajoutent à cette réservation. |
| RAM invitée et libre après initialisation du heap dans la démonstration | 3 145 728 / 1 835 008 ; 10 485 760 / 9 175 040 | 448 ou 2240 frames libres. Le reste comprend notamment la mémoire basse et les régions réservées. Le plafond physique du PMM est de 10 Mio. |
| Fichiers présents dans l’arbre de travail avant cet audit, hors .git | 14 235 381 | Inclut le PDF fourni, les captures, les archives et les anciens artefacts. Cet ensemble pris en bloc dépasse le seuil. |

## Validation de l’audit

`make test` relancé dans une copie propre des sources du rendu : **11 suites réussies, 0 échec, 137 marqueurs historiques identiques**. Les 15 scénarios Ring 3 passent aux deux tailles. Les deux exclusions UMM à 3 Mio concernent une frame au-dessus de 4 Mio et la saturation simultanée des 1024 pages utilisateur ; ces deux cas passent à 10 Mio. L’ELF reconstruit après extraction du ZIP a la même empreinte que celui embarqué dans l’image livrée : `d2a522ef00d2bd2d232288899b7a56b6d18da3d2504a153926d01f51509ac57f`. [Journal de cette campagne](../../deliverables/validation/test-2.1.log)
