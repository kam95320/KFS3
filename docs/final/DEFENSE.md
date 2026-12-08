# Préparer une soutenance de KFS3

## Démonstration sur le même binaire normal

1. Faire `make`, puis `make check`. Montrer `grub-file --is-x86-multiboot build/kernel.elf` et le test de la GDT à 0x800.
2. Démarrer `make demo`. Lire PG et WP sur la deuxième ligne VGA, puis le compteur PMM. Expliquer pourquoi le nombre affiché dépend de la RAM invitée.
3. Montrer la base physique, le bloc heap de 64 octets et la plage virtuelle de 5000 octets. Expliquer comment `phys_free`, `kfree` et `vfree` retrouvent des métadonnées différentes. La ligne finale exige la restitution du compteur, les deux breaks et le refus d’une taille nulle.
4. Redémarrer avec `make demo-panic`. Le diagnostic VGA précède l’arrêt. Fermer QEMU pour terminer. `make test-panic` contrôle également l’instruction d’arrêt, IF et la trace.
5. Pour une violation CPU, choisir T12 dans `make test-ring3`. Reconstituer la pile IRETD et expliquer l’adresse 0x803FFC.

## Questions à défendre

| Question | Réponse à développer au tableau |
|---|---|
| Pourquoi conserver la segmentation avec la pagination ? | La base linéaire des segments plats vaut zéro. CS porte encore le CPL et les descripteurs de la GDT définissent type, DPL et limites. |
| Que charge LGDT ? | La base et la limite de la table. Le noyau recharge ensuite CS par saut lointain, puis ses sélecteurs de données et de pile. |
| Quel chemin prend une adresse linéaire ? | CR3 donne la base physique du répertoire. Deux indices de dix bits sélectionnent PDE et PTE. Les douze bits restants donnent le déplacement. |
| Comment prouver les permissions ? | Lire les bits U/S et R/W aux deux niveaux, puis exécuter l’instruction avec le CPL prévu. Examiner CS, EIP, CR2 et le code d’erreur. |
| Quels bits de CR0 importent ? | PE pour le mode protégé, PG pour la traduction et WP pour faire respecter RO aux écritures supervisées. |
| Pourquoi INVLPG ? | La CPU peut réutiliser une ancienne traduction ou permission du TLB après l’écriture en mémoire de la PTE. |
| Quand CR2 est-il significatif ? | Après une faute de page. Pour #GP et #UD il peut encore contenir une ancienne adresse. |
| Comment le PMM connaît-il la RAM ? | Il parcourt la mmap Multiboot, intersecte avec la limite gérée, réserve aussi les zones partiellement occupées et l’image liée. |
| Quelles fragmentations distinguer ? | De petites plages physiques séparées peuvent empêcher un groupe contigu. Des trous virtuels peuvent empêcher vmalloc de trouver son intervalle. Un heap peut conserver des blocs libres non adjacents. |
| Un kmalloc multipage peut-il servir à du DMA contigu ? | Son contrat garantit l’accès virtuel. Pour une suite de frames voisines, demander phys_alloc et utiliser sa base physique. |
| Quelles tailles retourne-t-on ? | ksize donne la capacité utilisable arrondie du bloc. vsize et phys_size enregistrent le nombre d’octets demandé. |
| À quoi sert la scratch page ? | Mapper temporairement une frame, effacer ses 4096 octets via une adresse superviseur connue, puis retirer le mapping avant de publier les droits utilisateur. |
| Que représente une propriété ? | Un engagement du gestionnaire à rendre exactement la frame qu’il a acquise. Une PTE et un bit PMM seuls ne disent pas quel composant gère son cycle de vie. |
| Que fait IRETD ? | Vers le Ring 3, consomme EIP, CS, EFLAGS, ESP et SS. DS, ES, FS et GS sont préparés explicitement. Les tests utilisent IOPL=0. |
| Pourquoi une TSS sans scheduler ? | Lors d’une faute de CPL3 vers CPL0, la CPU y lit SS0 et ESP0 pour empiler le contexte sur une pile de confiance. |
| Que protège le DPL d’une porte IDT ? | L’accès par INT logiciel. La livraison d’une faute processeur suit le vecteur matériel. Seule la porte de signal des tests est accessible à CPL3. |
| Pourquoi certains stubs empilent-ils zéro ? | Ils normalisent les exceptions sans code matériel. Le C trouve toujours le vecteur et le code aux mêmes offsets. Un cadre de Ring 0 s’arrête à EFLAGS. |
| Comment distinguer manque de mémoire et corruption ? | Un manque de place peut laisser toutes les ressources dans leur état initial. Rendre une page dont le propriétaire ne correspond plus à la PTE risquerait de détruire une allocation vivante. |
| À quoi reconnaît-on un rollback correct ? | Borne, mappings, propriétaires et compteur reviennent à leur valeur précédente. Les octets sentinelles des allocations voisines restent intacts. |
| Que peut encore corrompre un mauvais pointeur kernel ? | Les structures RW superviseur restent accessibles depuis le Ring 0. Le contrôle des invariants et le panic limitent les conséquences d’incohérences détectées. |
| Comment prouver un panic ? | Observer le diagnostic attendu, le vecteur et son code si applicable, puis le CPU à HLT dans stop_cpu avec IF=0 et sans boucle de reset. |
