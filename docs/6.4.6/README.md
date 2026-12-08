# KFS3 — Cours 6.4.6.B à 6.4.6.H

Le fil conducteur est un programme de quelques instructions exécuté en
Ring 3 avec une pile et des pages allouées par l’UMM. Le noyau du projet
est i386, en mode protégé, avec pagination à deux niveaux. Le code de
préparation et les handlers étudiés ici sont liés dans les invités de
test. La construction normale conserve les services UMM/VMM, dont la
transition d’une page utilisateur RW vers RO.

| Cours | Question à savoir expliquer |
| --- | --- |
| [B — IDT](B-IDT.md) | Pourquoi le CPU peut-il livrer une #PF au noyau alors que `INT 14` depuis CPL3 est interdit ? |
| [C — IRETD](C-IRETD.md) | Quelle pile est consommée dans chaque sens du franchissement de privilège ? |
| [D — Programme utilisateur](D-USER-NASM.md) | Comment déplacer les instructions tout en conservant des opérandes mémoire déterministes ? |
| [E — Permissions](E-PERMISSIONS.md) | Comment retirer RW à une page déjà présente sans changer sa frame ? |
| [F — Contexte d’exception](F-EXCEPTION-CONTEXT.md) | Quels mots sont empilés par le CPU et lesquels par le stub ? |
| [G — Nettoyage](G-MEMORY-CLEANUP.md) | À quel moment les frames de code, de données et de pile peuvent-elles être rendues ? |
| [H — QEMU](H-QEMU-TESTS.md) | Quelles preuves distinguent une exception attendue d’un crash de l’invité ? |
| [Rapport de validation](VALIDATION.md) | Résultats à 3 Mio et 10 Mio, captures GDB, inventaire et limites. |

Lecture suggérée pour la soutenance. Dessiner d’abord le trajet
allocation → IRETD → exception → retour kernel. Refaire ensuite les
transitions de pile avec les valeurs du rapport. En dernier, expliquer
les cas T11, T12 et T17 sans lire le code.

```text
PMM -- frame --> UMM -- autorisation --> VMM --> PDE / PTE
                   |                       |
                   | code, données, pile  +--> invlpg
                   v
CPL0 -- IRETD --> CPL3 -- INT 30h ou exception --> IDT / TSS --> CPL0
                                                                    |
                                               vérification / libération
```
