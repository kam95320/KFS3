# KFS3 — Mémoire i386

Pour suivre une allocation jusqu’au matériel, ouvrir successivement les chapitres PMM, VMM, UMM et permissions. Pour reproduire les observations, commencer par le guide de test. L’état de certification de l’édition 2.1 est indiqué dans la matrice.

| Lecture | Question traitée |
|---|---|
| [Architecture](ARCHITECTURE.md) | Dans quel ordre les services deviennent-ils disponibles ? |
| [Carte mémoire](MEMORY-LAYOUT.md) | Quelles adresses sont virtuelles, physiques ou réservées ? |
| [PMM](PMM.md) | Comment réserver une frame ou un intervalle physiquement contigu ? |
| [VMM](VMM.md) | Qui crée une traduction, qui possède la frame ? |
| [Heap](HEAP.md) | Comment retrouver la capacité d’un bloc et fusionner les voisins ? |
| [Allocations virtuelles](VIRTUAL-ALLOCATIONS.md) | Comment annuler un mapping multipage incomplet ? |
| [Breaks](MEMORY-BREAK.md) | Quand une réduction rend-elle des frames ? |
| [UMM](UMM.md) | Comment exposer une page vierge au Ring 3 ? |
| [Permissions](PAGING-PERMISSIONS.md) | Que fait la MMU pour chaque accès ? |
| [IDT et exceptions](IDT-EXCEPTIONS.md) | Comment lire la pile matérielle ? |
| [Panic](KERNEL-PANIC.md) | Comment imprimer la cause même avec un heap inutilisable ? |
| [Robustesse](ROBUSTNESS.md) | Quels invariants observer pendant une séquence mixte ? |
| [Tests](TESTING.md) | Comment reproduire et interpréter les suites ? |
| [Conformité](SUBJECT-COMPLIANCE.md) | Quelle édition du texte est disponible et que demande-t-elle ? |
| [Soutenance](DEFENSE.md) | Que démontrer et comment répondre aux questions ? |
| [Validation finale](VALIDATION.md) | Quelles exécutions, mesures et limites sont attestées ? |
