# Rapport final — KFS3 6.4.6.B à 6.4.6.H

## Audit de l’état local et synthèse

Le point de départ est l’arbre local déjà validé pour T01–T15. Il
contenait la préparation IDT/TSS partagée, le trampoline IRETD, le
programme copié dans une frame UMM, le passage RW→RO, la collecte des
champs matériels et le nettoyage du chemin nominal. Les écarts
portaient sur la preuve du DPL des portes par INT, la collecte explicite
des quatre segments préalables au handler, l’ABI de la trame, la
restauration du contexte kernel et les chemins de préparation partielle.

| Module | Déjà implémenté | Vérifié | Corrigé | Complété | Validé expérimentalement |
| --- | --- | --- | --- | --- | --- |
| B — IDT | IDTR et portes partagées | Bits P, type et DPL ; #PF, #GP et signal | Comptage distinct de la tentative INT et de l’exception livrée | INT 14 et INT 13 rejetés ; #UD Ring 0 identifié | Oui, QEMU 3/10 Mio |
| C — IRETD | Entrée CPL3 par la TSS de test | CS, SS, ESP0, TR, IF/DF/IOPL | Restauration explicite des segments et d’EFLAGS kernel | Vérification kernel avant/après le retour normal | Oui, QEMU et GDB |
| D — NASM | Bloc copié et pile utilisateur | VA, taille, relocations, opérations T01–T15 | — | Deux emplacements de preuve DPL ; bloc total de 576 octets | Oui, QEMU 3/10 Mio et readelf |
| E — Permissions | Transition UMM/VMM, INVLPG et WP | PA et propriété conservées, refus hors plage et sans garde | — | Cas fatal isolé avec PTE manquant d’une page possédée | Oui, T04, T06, T13, T19 |
| F — Contexte | EIP/CS/EFLAGS/ESP/SS, CR2 et GPR | Concordance de la pile, privilège et code d’erreur | Queue utilisateur conditionnelle, offsets vérifiés statiquement | Sauvegarde des segments d’origine ; preuve d’une trame courte CPL0 | Oui, QEMU et GDB |
| G — Nettoyage | Retour normal et exception prévue | PMM, heap, ownership, scratch, retour sur pile valide | Préparation et libération tolèrent les états partiels récupérables | Refus VMM provoqué à RO après deux pages utilisateur | Oui, QEMU 3/10 Mio |
| H — QEMU | T01–T15 intégrés à `make test` | Trace, protocole, statuts et non-régression | Compte des exceptions matérielles en filtrant `i=0` | T17–T20, contrôle de rollback et capture GDB | Oui, 9 suites |

L’IDT et la TSS communes restent celles des invités de test. La
pagination passe par les mêmes APIs UMM/VMM, avec CR0.WP actif.
T16 reste l’emplacement interne qui amorce T11 et n’est pas une
nouvelle entrée de la matrice. T19 et T20 sont des contrôles négatifs
isolés. Ils vérifient le diagnostic et l’arrêt. Le nettoyage de leurs
ressources n’a pas été exécuté. Les autres violations attendues terminent
après nettoyage sur la pile du noyau.

## Matrice observée sous QEMU

Toutes les valeurs CR2 sont qualifiées pour #PF. Pour #GP et #UD, CR2
n’est pas un critère, et valait zéro dans les invités observés.

| Cas | Vecteur / erreur | CR2 si #PF | EIP sauvegardé (hex.) | Statut QEMU | 3 Mio | 10 Mio |
| --- | --- | --- | --- | ---: | --- | --- |
| T01 exécution CPL3 | 30 / 0 | — | 00800007 | 33 | PASS | PASS |
| T02 lecture RW | 30 / 0 | — | 00800027 | 33 | PASS | PASS |
| T03 écriture RW | 30 / 0 | — | 00800051 | 33 | PASS | PASS |
| T04 lecture RO | 30 / 0 | — | 00800067 | 33 | PASS | PASS |
| T05 PUSH/POP | 30 / 0 | — | 00800088 | 33 | PASS | PASS |
| T06 écriture RO | 0e / 07 | 00802000 | 008000a0 | 37 | PASS | PASS |
| T07 lecture kernel | 0e / 05 | 00400000 | 008000c0 | 37 | PASS | PASS |
| T08 écriture kernel | 0e / 07 | 00400000 | 008000e0 | 37 | PASS | PASS |
| T09 lecture absente | 0e / 04 | 00805000 | 00800100 | 37 | PASS | PASS |
| T10 écriture absente | 0e / 06 | 00805000 | 00800120 | 37 | PASS | PASS |
| T11 lecture après libération | 0e / 04 | 00805000 | 00800140 | 37 | PASS | PASS |
| T12 PUSH sur guard page | 0e / 06 | 00803ffc | 00800160 | 37 | PASS | PASS |
| T13 écriture du code | 0e / 07 | 00800000 | 00800180 | 37 | PASS | PASS |
| T14 CLI | 0d / 00 | — | 008001a0 | 37 | PASS | PASS |
| T15 MOV EAX, CR3 | 0d / 00 | — | 008001c0 | 37 | PASS | PASS |
| T17 INT 14 refusé | 0d / 72 | — | 00800200 | 37 | PASS | PASS |
| T18 INT 13 refusé | 0d / 6a | — | 00800220 | 37 | PASS | PASS |
| T19 PTE manquant avec propriétaire | fatal UMM, aucune exception CPU | — | — | 37 | PASS | PASS |
| T20 UD2 depuis CPL0 | 06 / 00 synthétique | — | 0010520e | 35 | PASS | PASS |
| Préparation partielle | refus VMM, sans exception | — | — | 33 avec T01 à T05 | PASS | PASS |

Deux invités sortent en 33, vingt-six en 37 et deux en 35. Vingt-six
invités ont publié `CLEANUP PASS`. Les deux rollbacks récupérables
publient `PARTIAL ROLLBACK PASS`, après restitution de la frame kernel
et des deux frames utilisateur installées. L’entrée logicielle
`0x200` reste intacte jusqu’à son retrait par le test. Le PMM revient
à son compteur de référence initial après initialisation du heap.
Pour T11, les deux franchissements rapportent le même CR3 et l’accès
à la VA libérée déclenche une faute de non-présence. Ce résultat valide
l’effet architectural de l’invalidation, sans mesurer la structure du
TLB. Lors de l’audit de trace T17, QEMU a émis successivement
`v=0e e=0000 i=1` et `v=0d e=0072 i=0`. Seul le second événement est
une exception matérielle livrée.

## Relevés GDB et QEMU

GDB a utilisé des points d’arrêt matériels avec QEMU à 3 Mio, en
transportant le protocole de débogage sur l’entrée/sortie standard.
Le point d’arrêt de T12 sur IRETD donne les cinq mots
`00800160 00000023 00000002 00804000 00000033`, dans l’ordre croissant
des adresses à partir de `0x0010bf24`.

| Point d’arrêt | CPL, CS, SS | EIP | ESP | DS/ES/FS/GS | CR2 |
| --- | --- | --- | --- | --- | --- |
| T12, instruction IRETD | 0, 0008, 0018 | 0010531c | 0010bf24 | 002b | 00000000 |
| T12, PUSH utilisateur | 3, 0023, 0033 | 00800160 | 00804000 | 002b | 00000000 |
| T12, entrée C après #PF | 0, 0008, 0018 | 00104948 | 001164cc | 0010 | 00803ffc |
| T01, retour de `ring3_enter` | 0, 0008, 0018 | 0010493d | 0010bf70 | 0010 | — |

CR0 vaut `0x80010011` à ces points, avec PG/WP actifs. CR3 vaut
`0x0010d000`. Le moniteur de QEMU expose TR `0x38`, TSS
`0x001154c0` limite `0x67`, ESP0 `0x00116530`, SS0 `0x18`,
IDTR base `0x001152e0` limite `0x187`. Le début de la trame suit
directement les 76 octets sous ESP0. À T12, cette trame vaut

```text
001164e4   00000000 00000000 0010bf88 00116504
001164f4   00804000 00804000 0000002b 00800160
00116504   0000002b 0000002b 0000002b 0000002b
00116514   0000000e 00000006 00800160 00000023
00116524   00000002 00804000 00000033
```

Sous QEMU, le contexte de T20 confirme CS `0x8`, les quatre segments
capturés à `0x10` et une ligne de trame sans ESP ni SS utilisateur.

## Commandes et tailles

| Commande | Résultat |
| --- | --- |
| `make clean`, `make` | PASS |
| `make check` | PASS |
| `make test-pmm`, `make test-vmm`, `make test-heap` | PASS |
| `make test-vmalloc`, `make test-vbrk`, `make test-kbrk` | PASS |
| `make test-user`, `make test-ring3` | PASS |
| `make test` | PASS, 9 suites, 137 marqueurs historiques identiques |
| `git diff --check` | FAIL global sur les CR préexistants de `build/checks/monitor.txt`. PASS avec `core.whitespace=cr-at-eol` ou sur le périmètre des sources. |

Le noyau normal mesure 38 292 octets et son ISO 5 312 512 octets.
L’ELF Ring 3 mesure 41 644 octets et ses ISO 5 316 608 octets.
Les tailles restent sous 10 000 000 octets. Les constructions et
démarrages de la matrice à 3 Mio ont été exécutés. Le dossier local
`build/` préexistant a été mis de côté pendant les commandes puis
restauré. Aucun commit ni push.

## Inventaire du diff et limites

| Fichier | Fonctions, symboles ou modifications |
| --- | --- |
| `Makefile` | Étend la liste d’ISO `RING3_CASES` pour T17–T20. |
| `src/memory/user/user_memory.c` | `user_memory_halt` diffuse le diagnostic via le canal de test aussi dans l’image Ring 3. |
| `src/tests/ring3/ring3_entry.asm` | `ring3_enter` sauvegarde segments et drapeaux puis `ring3_common` capture les segments d’origine et restaure le contexte du noyau sur retour. |
| `src/tests/ring3/ring3_user.asm` | Ajoute les deux instructions INT dans les emplacements 17 et 18. |
| `src/tests/ring3/ring3_test.c` | Modifie `selected_case`, `check_contents`, `cleanup`, `prepare_pages`, `ring3_dispatch`, `prime_released_page` et `ring3_test_run`. Ajoute `release_pages`, `verify_partial_rollback`, `check_kernel_context`, `run_user` et la structure `user_trap_frame`. |
| `tests/check_ring3.py` | Étend `trap`, `protocol` et le lancement des cas. |
| `tests/qemu_guest.py` | Étend `check` pour compter #UD et discriminer les tentatives logicielles des exceptions livrées en Ring 3. |
| `docs/6.4.6/` | Neuf fichiers pédagogiques dont ce rapport, avec les extraits exacts du code. |
| `KFS3-6.4.6-B-H.patch`, `KFS3-6.4.6-B-H-cours.zip` | Diff complet depuis l’état local 6.4.6 de départ et archive de transmission des cours et du rapport. |

L’exécution est mono-CPU, interruptible seulement selon le dispositif
de test, sans retour vers un contexte utilisateur après exception.
Les chemins fatals isolés s’arrêtent sur place. La pagination i386 de
l’exercice ne fournit pas NX. Le mécanisme ne protège pas contre une
corruption arbitraire du noyau. Les sondes historiques VMM conservent
leur méthode propre. Les nouveaux invités contrôlent que leur
identity mapping reste entièrement superviseur.

Le [diff final](../../KFS3-6.4.6-B-H.patch) comprend le code et les neuf
fichiers Markdown. Il exclut les artefacts générés de construction
et les deux fichiers de livraison qui se référenceraient eux-mêmes.
