# KFS3 6.4.6 — Permissions mémoire matérielles en Ring 3

## 1. Audit et décision

Le démarrage i386 installe déjà des descripteurs plats de code, données et
pile au DPL 3. `paging_enable()` positionne CR0.PG et CR0.WP. Le noyau n’a
pas de TSS ou d’IDT de production pour exécuter des tâches utilisateur.
Les sondes historiques VMM possédaient déjà leur propre IDT, une TSS 32 bits
et une pile kernel dédiée. Leur petit programme s’exécutait dans une page
d’identity mapping temporairement ouverte au Ring 3. La préparation de
l’IDT et de la TSS a été extraite et partagée, en conservant le chemin
historique de ces sondes. Le nouvel invité n’ouvre aucune page de cette
zone au Ring 3 et vérifie cet invariant.

L’UMM allouait déjà des pages RO ou RW avec identité physique et propriété
contrôlées, sans opération de transition. Le test doit copier ses
instructions et écrire les données initiales sous WP actif. Le module
ajoute une opération UMM à sens unique qui retire RW. La mise en place
n’utilise aucune nouvelle allocation PMM pour changer les permissions.
Le heap et `linker.ld` supportent déjà ces allocations et les sections
statiques des invités de test.

## 2. Fichiers modifiés et créés

| État | Fichier | Rôle |
| --- | --- | --- |
| Modifié | `Makefile` | Ajoute `test-ring3` à `test`, construit un ELF et 11 ISO différant par la sélection GRUB du scénario, limite la taille et conserve les options freestanding. |
| Modifié | `src/kernel/kernel.c` | Route l’image `RING3_TEST` vers `ring3_test_run(boot_info)` après la pagination et signale les échecs de démarrage. |
| Modifié | `src/memory/user/user_memory.c`, `src/memory/user/user_memory.h` | Ajoute `user_page_seal()`, sa garde privée par VA, et la vérification d’absence de garde résiduelle pendant les autres transactions. |
| Modifié | `src/memory/vmm/vmm.c`, `src/memory/vmm/vmm.h` | Ajoute `vmm_seal_user_page()` pour retirer RW d’un PTE utilisateur présent et autorisé. |
| Modifié | `src/tests/vmm/vmm_test_runner.c` | Utilise la préparation IDT/TSS commune en gardant les sondes historiques et leurs critères. |
| Créé | `src/tests/common/privilege_probe.c`, `src/tests/common/privilege_probe.h` | Prépare les portes, l’IDTR, la TSS, la GDT temporaire et expose les bornes nécessaires aux vérifications. |
| Créé | `src/tests/ring3/ring3_user.asm` | Bloc d’instructions utilisateur relogeable, sans relocation ELF. |
| Créé | `src/tests/ring3/ring3_entry.asm` | Entrée IRETD, stubs d’exceptions, collecte du contexte et retour du signal logiciel au kernel. |
| Créé | `src/tests/ring3/ring3_test.c` | Prépare les pages et exécute, valide et nettoie chaque scénario invité. |
| Modifié | `tests/qemu_guest.py` | Étend la vérification de protocole et de trace QEMU aux diagnostics et aux exceptions #GP. |
| Créé | `tests/check_ring3.py` | Lance les invités à 3 Mio et 10 Mio et vérifie valeurs, exceptions, codes de sortie et absence de relocations utilisateur. |
| Créé | `REPORT-6.4.6.md`, `KFS3-6.4.6.patch` | Rapport avec code exact en annexe et diff depuis l’état local validé 6.4.5.8. |

L’audit a aussi couvert l’amorçage, la GDT, le PMM, la préparation des
tables de pages, le script de lien, les tests UMM et le rapport 6.4.5.8.

## 3. Plan d’adressage et chargement

| VA | Usage | Permissions au moment d’IRETD |
| --- | --- | --- |
| `0x00800000` | Code utilisateur | Utilisateur RO, exécutable avec la pagination i386 |
| `0x00801000` | Données initialisées à `0x11223344` | Utilisateur RW |
| `0x00802000` | Données initialisées à `0x55667788` | Utilisateur RO |
| `0x00803000` | Guard page | Absente |
| `0x00804000` | Pile | Utilisateur RW |
| `0x00805000` | Sommet initial, juste après la pile | Absente pour l’exécution principale. T11 l’alloue, la lit puis la libère avant l’accès fautif. |
| `0x00400000` | Page témoin kernel obtenue du PMM | Présente, superviseur RW, remplie avec `0x89abcdef` |

`prepare_pages()` obtient quatre frames via l’UMM, initialise le heap,
garde un bloc témoin de 128 octets et conserve les bases physiques des
quatre pages utilisateur dans `frames[]`. La page kernel de test est
une allocation distincte. La suite compare son contenu sur 4096 octets,
les 512 octets du code utilisateur, les données RO et le bloc heap.

Le NASM utilisateur a 16 emplacements de 32 octets. Les 15 premiers
correspondent à T01–T15, le dernier sert à amorcer la traduction de T11.
`slot_end` insère `INT 0x30` et le remplissage `0xcc`. L’assembleur
rejette un emplacement qui dépasse sa limite. Le noyau contrôle que la
taille totale vaut 512 octets et tient dans une page. Les opérandes
absolus désignent les VA du tableau ci-dessus. La source des 512 octets
est en `.rodata.ring3_user` dans l’image kernel. Le noyau copie les octets
dans la frame UMM puis exécute leur copie. `readelf -rW` indique zéro
relocation sur l’objet utilisateur et le lanceur vérifie l’absence de
sections REL et RELA. Les relocations du trampoline kernel sont
indépendantes du bloc copié.

### Retrait définitif de RW pendant la vie du mapping

1. `user_page_seal(virt)` valide l’alignement et la plage puis sauvegarde
   IF et masque les IRQ. Une page absente ou déjà RO renvoie `-1`. Une
   divergence entre propriétaire, PMM et PTE suit le chemin fatal UMM.
2. `user_seal_target` autorise temporairement une seule VA.
   `user_can_seal(virt, phys)` exige cette VA et le couple VA/PA possédé
   par l’UMM. La garde vaut zéro après l’appel réussi.
3. `vmm_seal_user_page(virt, phys)` vérifie la plage, l’alignement,
   l’allocation de la frame et la garde. Le PTE doit être présent, user,
   RW et pointer vers la même PA. Le VMM efface RW dans ce PTE et
   exécute `invlpg` sur la VA. Le PDE, PAGE_USER, la PA et les bits
   matériels Accessed/Dirty restent dans leurs états courants.
4. L’UMM révoque la garde, actualise le bit RW de sa case, revalide le
   mapping et rétablit IF. La frame reste la propriété de la même page.
   La libération continue à utiliser `user_page_free()`.

Le test utilise les écritures kernel sur les pages encore RW, puis
appelle cette transition pour le code et les données RO. Il contrôle
les refus de scellement direct par le VMM, de la plage kernel, d’une VA
absente ou non alignée, et d’une seconde transition de la même page.
CR0.WP reste actif pendant la copie, l’exécution et le traitement des
exceptions.

## 4. TSS, IDT et IRETD

`probe_load_tss()` copie les sept descripteurs existants, ajoute une
TSS de 104 octets, charge la nouvelle GDT puis exécute `ltr 0x38`.
Le descripteur est initialement de type `0x89` et passe à `0x8B` dans
la GDT. L’offset de la bitmap I/O vaut 104, au-delà de la limite 103.
Avec IOPL=0, le contexte utilisateur n’a aucun accès I/O via cette TSS.
`SS0=0x18` et `ESP0` désigne le haut de `fault_stack`, une zone de 4096
octets alignée sur 16 et réservée dans la BSS du test. Le test lit GDTR
et TR et contrôle le descripteur, son état occupé et les champs de la
TSS. Le processeur utilise cette TSS pour changer de pile sur le
franchissement de privilège.

`probe_set_gate(vector, entry, attributes)` encode l’adresse de
destination et le sélecteur kernel `0x08` dans chaque porte. Les
vecteurs 0–31 sont des portes d’interruption 32 bits présentes DPL 0
(`0x8e00`). La porte de signal `0x30`, DPL 3 (`0xee00`), est le seul
signal logiciel accessible au programme. `probe_load_idt()` fournit à
`lidt` la base et la taille de l’IDT.

`ring3_enter(ip, sp)` mémorise la pile d’appel kernel, désactive les
interruptions masquables, exécute `cld`, puis empile dans l’ordre
`SS=0x33`, `ESP=sp`, `EFLAGS=0x2`, `CS=0x23`, `EIP=ip`.
Les sélecteurs ont RPL 3 et les descripteurs associés DPL 3. DS, ES, FS
et GS reçoivent explicitement `0x2b` avant IRETD. L’EFLAGS initial a
IOPL=0, IF=0 et DF=0. T01 lit CS depuis le code copié et renvoie sa
valeur dans EAX, puis le gestionnaire compare aussi le CS de la trame
matérielle à `0x23`.

### Chemin d’une exception et retour

1. Au Ring 3, le processeur vérifie la segmentation et les permissions
   combinées du PDE et du PTE. Une violation de pagination met l’adresse
   linéaire dans CR2 et sélectionne le vecteur 14. CLI et la lecture de
   CR3 au Ring 3 déclenchent ici #GP(0), vecteur 13.
2. La porte d’interruption conduit au Ring 0. Le CPU charge SS0:ESP0
   depuis la TSS et empile les anciens SS, ESP, EFLAGS, CS et EIP.
   Pour une #PF ou une #GP, il empile aussi le code d’erreur. Le bit
   présent du code #PF vaut 1 pour une violation de droits, le bit
   écriture vaut 1 pour une écriture et le bit utilisateur vaut 1 pour
   un accès CPL3.
3. Les stubs complètent la trame avec le numéro de vecteur et, si
   nécessaire, un zéro synthétique à la place du code d’erreur.
   `ring3_common` sauvegarde les registres généraux, recharge les
   segments kernel, aligne la pile et transmet un pointeur vers
   `struct trap_frame` à `ring3_dispatch()`.
4. Le C relève CR0, CR2, CR3, CS et SS kernel, puis les champs empilés.
   Il exige une origine CPL3, vérifie le contexte et compare le vecteur,
   l’EIP exact et le code d’erreur. Pour #PF, CR2 doit correspondre à
   l’adresse exacte. Les validateurs Python comparent aussi le
   protocole et comptent les #PF et #GP dans la trace QEMU.
5. Pour `INT 0x30`, l’EIP empilé désigne l’instruction suivante.
   L’assembleur revient à l’appelant kernel après un signal autorisé,
   en restaurant sa pile enregistrée. Sur violation prévue, le
   gestionnaire contrôle et nettoie les allocations depuis la pile
   TSS, puis termine QEMU. Une exception inattendue échoue sans
   changer l’EIP ni essayer de réparer la faute.

## 5. Rôle des fonctions et variables de test

| Fonctions | Paramètres et état |
| --- | --- |
| `selected_case()`, `entry_ip()`, `marker()`, `hex_field()` | Lit le dernier argument du chargeur Multiboot `ring3=NN`, calcule l’offset d’un emplacement et diffuse les valeurs et étapes au port de test. |
| `physical()`, `unmapped()` | Interrogent le VMM pour une VA présente ou absente. |
| `prepare_pages()`, `seal()` | Comptabilisent le PMM après l’initialisation heap dans `initial_free`, construisent les pages de test, copient le bloc et valident la transition sur la même PA. |
| `check_idle_page()`, `check_contents()`, `check_live_pages()` | Croisent les gardes UMM, le contenu des témoins, le compte PMM, les PTE/PDE, les propriétaires et l’absence d’alias dynamique. `directory` mémorise CR3. |
| `check_tss()` | Vérifie la TSS, la GDT, les sélecteurs et les droits des descripteurs. |
| `prime_released_page()` | Lit la page témoin à CPL3, valide la valeur rapportée dans EAX, puis la libère. `freed_frame` permet de vérifier ensuite que le PMM l’a restituée. |
| `ring3_dispatch()` | Reçoit `trap_frame`, compare avec `case_number` et la table `faults[]`, contrôle le résultat d’EAX et journalise le contexte. |
| `cleanup()`, `ring3_test_run()` | Valident et restituent les pages et le bloc heap, orchestrent l’invité normal ou celui d’une violation. |
| `probe_tss_stack()`, `probe_tss_base()`, `probe_restore_gdt()` | Donnent les adresses utilisées par les contrôles Ring 3 ou restaurent GDTR sur le chemin VMM historique. |
| `trap()`, `protocol()`, `check()` | Définissent et vérifient les lignes et exceptions attendues. Chaque violation a un invité indépendant. Le script distingue sortie normale 33, exception attendue 37, échec invité 35, protocole incomplet, exception inattendue, double/triple faute, reset et délai dépassé. Une erreur de compilation interrompt la recette avant le lancement. |

Le scénario T11 passe par deux transitions CPL0/CPL3 dans le même invité.
La première lit réellement la page qui va être libérée. Le VMM efface
le PTE et exécute `invlpg` pendant la libération. Le second accès lit la
même VA, dont le VMM confirme l’absence. Le CR3 relevé aux deux
transitions est identique et aucune instruction de rechargement de CR3
n’intervient sur ce chemin. Le second accès produit une #PF non présente
CPL3. Le test observe le résultat architectural de l’invalidation, dont
les mécanismes internes de cache restent propres au processeur ou à QEMU.

## 6. Résultats matériels observés

Les valeurs communes aux deux tailles de RAM sont `CR0=0x80010011`,
`CR3=0x0010c000`, `CS=0x0023` et `SS=0x0033` dans le contexte sauvegardé,
`CS=0x0008` et `SS=0x0018` au gestionnaire. TR vaut `0x0038`. La TSS se
trouve à `0x001144c0`, ESP0 vaut `0x00115530` et la trame normalisée
commence à `0x001154f4`. ESP utilisateur vaut `0x00805000` sauf dans T12,
où il vaut `0x00804000`. EFLAGS sauvegardé vaut `0x46` pour T01 après
le XOR et `0x02` pour les autres événements. Le signal de préparation
de T11 a aussi été observé à `EIP=0x008001e7`.

La capture QEMU brute de T12 à 3 Mio montre `CPL=3`, DS, ES, FS et GS
à `0x002b`, avec DPL 3, `IP=0023:00800160`, `SP=0033:00804000`,
`CR2=0x00803ffc` et une #PF d’erreur 6. Le descripteur de pile
utilisateur est plat. C’est le PTE absent de la guard page qui arrête
le `PUSH`. Le TSS caché observé dans la trace a la base
`0x001144c0` et limite `0x67`. Le bit occupé est vérifié dans la GDT
par l’invité. GDB n’a pas été nécessaire puisque la trame matérielle,
les registres et la trace QEMU fournissent les valeurs demandées.

| Cas | Opération | Vecteur, erreur | CR2 observé | EIP sauvegardé | 3 Mio | 10 Mio |
| --- | --- | --- | --- | --- | --- | --- |
| T01 | Exécution du code copié, EAX=0x23 | 0x30, 0 | 0 | 0x00800007 | PASS | PASS |
| T02 | Lecture RW, EAX=0x11223344 | 0x30, 0 | 0 | 0x00800027 | PASS | PASS |
| T03 | Écriture et relecture RW, valeur 0x12345678 | 0x30, 0 | 0 | 0x00800051 | PASS | PASS |
| T04 | Lecture RO, EAX=0x55667788 | 0x30, 0 | 0 | 0x00800067 | PASS | PASS |
| T05 | PUSH/POP, EAX et mot en pile 0x12345678 | 0x30, 0 | 0 | 0x00800088 | PASS | PASS |
| T06 | Écriture vers données utilisateur RO | #PF 0x0e, 0x07 | 0x00802000 | 0x008000a0 | PASS | PASS |
| T07 | Lecture d’une page kernel présente | #PF 0x0e, 0x05 | 0x00400000 | 0x008000c0 | PASS | PASS |
| T08 | Écriture d’une page kernel présente | #PF 0x0e, 0x07 | 0x00400000 | 0x008000e0 | PASS | PASS |
| T09 | Lecture d’une page absente | #PF 0x0e, 0x04 | 0x00805000 | 0x00800100 | PASS | PASS |
| T10 | Écriture d’une page absente | #PF 0x0e, 0x06 | 0x00805000 | 0x00800120 | PASS | PASS |
| T11 | Lecture après libération d’une page lue à CPL3 | #PF 0x0e, 0x04 | 0x00805000 | 0x00800140 | PASS | PASS |
| T12 | PUSH depuis ESP=0x00804000 | #PF 0x0e, 0x06 | 0x00803ffc | 0x00800160 | PASS | PASS |
| T13 | Écriture dans la page de code utilisateur | #PF 0x0e, 0x07 | 0x00800000 | 0x00800180 | PASS | PASS |
| T14 | CLI depuis le Ring 3 | #GP 0x0d, 0 | 0 | 0x008001a0 | PASS | PASS |
| T15 | MOV EAX, CR3 depuis le Ring 3 | #GP 0x0d, 0 | 0 | 0x008001c0 | PASS | PASS |

CR2 vaut zéro dans les cas de signal et de #GP observés. CR2 est un
critère de validation seulement pour #PF. Pour chaque configuration,
T01–T05 partagent un invité en sortie 33. Les dix invités de violation
sortent en 37, avec exactement une exception du type attendu et le
message `CLEANUP PASS` avant la sortie. Cela comprend la restitution
des frames utilisateur et du témoin kernel, le compteur PMM ramené à
son niveau après initialisation heap, la réutilisation et libération
du bloc témoin et l’absence de traduction scratch résiduelle. Les
invités terminés pour une exception prévue ont effectué ce nettoyage
au Ring 0 avant leur arrêt.

## 7. Non-régression, taille et limites

| Commande | Résultat |
| --- | --- |
| `make clean`, `make` | PASS |
| `make check` | PASS. Image Multiboot, aucun symbole indéfini, démarrage et trace QEMU conformes. |
| `make test-vmm` | PASS. Les 10 scénarios VMM et les trois fautes attendues sont conservés. |
| `make test-user` | PASS. Les invités fonctionnels et de corruption UMM sont conservés. |
| `make test-ring3` | PASS. Les 15 scénarios ont été observés à chaque taille, dans 22 invités au total. |
| `make test` | PASS. 9 suites, avec les mêmes 137 marqueurs de référence historiques. |
| `git diff --check` | FAIL dans le journal QEMU local préexistant `build/checks/monitor.txt` à cause des CR terminaux. PASS sur les sources, tests et rapports et avec `core.whitespace=cr-at-eol` sur l’arbre. |

L’ELF de production mesure **38 292 octets** et l’ISO **5 312 512
octets**. L’ELF Ring 3 mesure **36 680 octets** et chaque ISO de la suite
**5 310 464 octets**. Les deux formats restent largement sous 10 000 000
octets. La garde UMM ajoute un scalaire de 4 octets absorbé dans les
alignements de la BSS de production. `__kernel_end` reste à
`0x0011b000` dans l’image de production. Les objets de test et la
pile TSS sont liés dans les images prévues pour les tests. Le retrait
du code inutilisé par la liaison de l’invité Ring 3 préserve le
démarrage à 3 Mio.

L’architecture conserve un répertoire de pages, un seul CPU et un
contexte de test exécuté avec IF=0. La porte logicielle est réservée à
cette suite. La pagination i386 de ce noyau ne fournit pas NX. Le code
utilisateur est RO et la pile/données RW, et ce module ne mesure pas
l’interdiction d’exécution sur les données. Le garde UMM protège les
mutations via ses API et le VMM dans le modèle de noyau de confiance.
Le test s’exécute sous QEMU et vérifie le comportement architectural
visible par l’invité. Aucun commit ni push.

Le [diff final](KFS3-6.4.6.patch) part de l’état local 6.4.5.8 et
contient le code, la construction, les tests et ce rapport. Les fichiers
générés de `build/` ont été préservés. Le patch lui-même en est exclu.

## Annexe — Code exact

<details>
<summary>src/memory/user/user_memory.c</summary>

```c
int user_can_seal(uint32_t virt, uint32_t phys)
{
    return user_seal_target == virt && user_owns_mapping(virt, phys);
}

int user_page_seal(uint32_t virt)
{
    uint32_t irq_flags;
    uint32_t index;
    uint32_t phys;
    int result = -1;

    if (!valid_user_page(virt))
        return -1;

    irq_flags = user_irq_save();
    index = user_page_index(virt);
    phys = user_owned_frame(virt);
    if (user_frames[index] == 0u)
    {
        uint32_t entry = paging_user_table()[index];

        if (entry & PAGE_PRESENT)
            user_memory_halt("unowned user mapping", virt, entry & FRAME_MASK);
        goto done;
    }
    if (!user_check_mapping(virt))
        user_memory_halt("invalid owned mapping", virt, phys);
    if (scratch_phys != 0u || user_map_target != 0u || user_unmap_target != 0u ||
        user_seal_target != 0u || paging_vmm_table()[PAGE_ENTRIES - 1u] != 0u)
        user_memory_halt("stale authorization or scratch", virt, phys);
    if (!(user_frames[index] & PAGE_WRITABLE))
        goto done;

    user_seal_target = virt;
    if (vmm_seal_user_page(virt, phys) != 0)
        user_memory_halt("seal user mapping", virt, phys);
    user_seal_target = 0u;
    user_frames[index] &= ~PAGE_WRITABLE;
    if (!user_check_mapping(virt))
        user_memory_halt("invalid sealed mapping", virt, phys);
    result = 0;

done:
    user_irq_restore(irq_flags);
    return result;
}

int user_page_alloc(uint32_t virt, uint32_t flags)
{
    uint32_t irq_flags;
    uint32_t index;
    uint32_t phys;
    uint32_t entry;
    uint32_t alias;
    int mapped;
    int result = -1;

    if (!valid_user_page(virt) || !valid_user_flags(flags))
        return -1;

    irq_flags = user_irq_save();
    index = user_page_index(virt);
    entry = paging_user_table()[index];
    if (user_frames[index] != 0u)
    {
        if (!user_check_mapping(virt))
            user_memory_halt("invalid owned mapping", virt, user_owned_frame(virt));
        goto done;
    }
    if (entry & PAGE_PRESENT)
        user_memory_halt("unowned user mapping", virt, entry & FRAME_MASK);
    if (scratch_phys != 0u || user_map_target != 0u || user_unmap_target != 0u ||
        user_seal_target != 0u || paging_vmm_table()[PAGE_ENTRIES - 1u] != 0u)
        user_memory_halt("stale authorization or scratch", virt, scratch_phys);

    phys = frame_alloc();
    if (phys == 0u)
        goto done;
    if (user_owns_frame(phys))
        user_memory_halt("PMM returned owned frame", virt, phys);

    /* A historical kernel mapping may reference even a free PMM frame. */
    alias = vmm_find_dynamic_alias(phys, 0u);
    if (alias >= USER_START)
        user_memory_halt("user alias to free frame", alias, phys);
    if (alias != 0u)
    {
        if (frame_free(phys) != 0)
            user_memory_halt("aliased candidate rollback", virt, phys);
        goto done;
    }

    user_zero_frame(phys);
    user_frames[index] = phys | flags;
    user_map_target = virt;
    mapped = vmm_map_page(virt, phys, flags);
    user_map_target = 0u;
    if (mapped != 0)
    {
        if (vmm_find_dynamic_alias(phys, 0u))
            user_memory_halt("mapped frame after failure", virt, phys);
        user_frames[index] = 0u;
        if (frame_free(phys) != 0)
            user_memory_halt("mapping rollback", virt, phys);
        goto done;
    }

    if (!user_check_mapping(virt))
        user_memory_halt("invalid new mapping", virt, phys);
    result = 0;

done:
    user_irq_restore(irq_flags);
    return result;
}

int user_page_free(uint32_t virt)
{
    uint32_t irq_flags;
    uint32_t phys;
    uint32_t index;

    if (!valid_user_page(virt))
        return -1;

    irq_flags = user_irq_save();
    index = user_page_index(virt);
    phys = user_owned_frame(virt);
    if (user_frames[index] == 0u)
    {
        uint32_t entry = paging_user_table()[index];

        if (entry & PAGE_PRESENT)
            user_memory_halt("unowned user mapping", virt, entry & FRAME_MASK);
        user_irq_restore(irq_flags);
        return -1;
    }

    if (!user_check_mapping(virt))
        user_memory_halt("invalid owned mapping", virt, phys);
    if (scratch_phys != 0u || user_map_target != 0u || user_unmap_target != 0u ||
        user_seal_target != 0u || paging_vmm_table()[PAGE_ENTRIES - 1u] != 0u)
        user_memory_halt("stale authorization or scratch", virt, phys);

    user_unmap_target = virt;
    if (vmm_unmap_page(virt) != 0 || paging_user_table()[index] != 0u)
        user_memory_halt("user unmap", virt, phys);
    user_unmap_target = 0u;

    user_frames[index] = 0u;
    if (frame_free(phys) != 0)
        user_memory_halt("frame release", virt, phys);

    user_irq_restore(irq_flags);
    return 0;
}
```

</details>

<details>
<summary>src/memory/vmm/vmm.c</summary>

```c
int vmm_seal_user_page(uint32_t virt, uint32_t phys)
{
    uint32_t *entry;
    uint32_t required = PAGE_PRESENT | PAGE_USER | PAGE_WRITABLE;

    if (virt < USER_START || virt >= USER_END || !valid_virtual_page(virt) ||
        !frame_is_allocated(phys) || !user_can_seal(virt, phys))
        return -1;

    entry = &paging_user_table()[(virt >> 12) & (PAGE_ENTRIES - 1u)];
    if ((*entry & (0xfffff000u | required)) != (phys | required))
        return -1;

    *entry &= ~PAGE_WRITABLE;
    __asm__ volatile ("invlpg (%0)" :: "r"((uintptr_t)virt) : "memory");
    return 0;
}
```

</details>

<details>
<summary>src/kernel/kernel.c</summary>

```c
static void __attribute__((noreturn)) kernel_halt(void)
{
#ifdef VMM_TEST
    vmm_test_boot_failure();
#elif defined(HEAP_TEST)
    heap_test_report("KERNEL TEST FAIL\n");
    heap_test_port(0xf4, 0x11);
#elif defined(VMALLOC_TEST)
    vmalloc_test_boot_failure();
#elif defined(PMM_TEST) || defined(VBRK_TEST) || defined(KBRK_TEST) || defined(KBRK_FATAL_TEST) || \
    defined(USER_TEST) || defined(USER_FATAL_TEST) || defined(RING3_TEST)
    test_report("KERNEL TEST FAIL\n");
    test_exit(0x11);
#endif
    for (;;)
        __asm__ volatile ("cli; hlt" ::: "memory");
}

void kernel_main(unsigned int magic, unsigned int boot_info)
{
    uint32_t first;
    uint32_t second;
    uint32_t before;

    if (magic != MULTIBOOT_BOOTLOADER_MAGIC)
        kernel_halt();

    /* Initialiser la gestion physique avant la pagination. */
    if (pmm_init(magic, boot_info) != 0)
        kernel_halt();

#ifdef PMM_TEST
    TEST_START("ALLOCATION");
#endif
    /* Test d'allocation de deux frames. */
    before = pmm_free_count();

    first = frame_alloc();
    second = frame_alloc();

    if (!first || !second || first == second)
        kernel_halt();

    if (pmm_free_count() != before - 2u)
        kernel_halt();

    /* Tester la liberation et la reutilisation. */
    if (frame_free(first) != 0)
        kernel_halt();

    if (frame_alloc() != first)
        kernel_halt();

    /* Tester la protection contre une double liberation. */
    if (frame_free(first) != 0)
        kernel_halt();

    if (frame_free(first) == 0)
        kernel_halt();

    if (frame_free(second) != 0)
        kernel_halt();

    if (pmm_free_count() != before)
        kernel_halt();

#ifdef PMM_TEST
    TEST_PASS("ALLOCATION");
    TEST_START("RELEASE GUARDS");
#endif

    /* AJOUT 1 : refuser de liberer une frame reservee au noyau. */
    if (frame_free(0x00108000u) == 0)
        kernel_halt();

    /* AJOUT 2 : refuser une adresse non alignee sur 4 Kio. */
    if (frame_free(0x0010B001u) == 0)
            kernel_halt();

    /* AJOUT 3 : verifier que le compteur reste inchange. */
    if (pmm_free_count() != before)
            kernel_halt();

#ifdef PMM_TEST
    TEST_PASS("RELEASE GUARDS");
#endif

    /* CODE EXISTANT : conserver ici. */
    if (paging_prepare() != 0)
            kernel_halt();
#ifndef VMM_TEST
#ifdef PMM_TEST
    TEST_START("EXHAUSTION");
#endif
    /* Tester l'epuisement et la restitution des frames. */
    if (pmm_test_exhaustion() != 0)
        kernel_halt();

#endif
#ifdef PMM_TEST
    TEST_PASS("EXHAUSTION");
    test_exit(0x10);
#endif
    paging_enable(paging_directory_phys());
    gdt_test();
    stack_dump();

#if defined(VBRK_TEST) || defined(KBRK_TEST) || defined(KBRK_FATAL_TEST)
    brk_test_run();
#elif defined(VMM_TEST)
    vmm_test_run();
#elif defined(USER_TEST) || defined(USER_FATAL_TEST)
    user_test_run();
#elif defined(RING3_TEST)
    ring3_test_run(boot_info);
#else
    if (vmm_test_basic() != 0)
        kernel_halt();

    if (vmm_test_duplicate() != 0)
        kernel_halt();

    /* Module 5 : initialisation du heap. */
    before = pmm_free_count();

    if (heap_init() != 0)
        kernel_halt();

    /* Une frame physique supplementaire utilisee. */
    if (pmm_free_count() != before - 1u)
        kernel_halt();

    if (heap_test_initial_page() != 0)
        kernel_halt();

    if (heap_test_alloc() != 0)
            kernel_halt();

    if (heap_test_free() != 0)
            kernel_halt();

    if (heap_test_size_coalesce() != 0)
            kernel_halt();

    if (heap_test_grow() != 0)
            kernel_halt();

#ifdef HEAP_TEST
    heap_test_report("REGRESSIONS PASS\n");
#endif
#ifdef VMALLOC_TEST
    vmalloc_test_run();
#else
    if (heap_test_stress() != 0)
        kernel_halt();
#endif

#ifdef HEAP_TEST
    heap_test_report("HEAP PASS\n");
    heap_test_port(0xf4, 0x10);
#endif
#endif
}
```

</details>

<details>
<summary>src/tests/vmm/vmm_test_runner.c</summary>

```c
static void install_fault_handler(void)
{
    probe_set_gate(14, vmm_test_fault_entry, 0x8e00u);
    probe_set_gate(0x30, vmm_test_user_done, 0xee00u);
    probe_load_idt();
}

static int test_user_restriction(uint32_t virt, uint32_t user_readable)
{
    uint32_t *directory = active_directory();
    uint32_t *identity = (uint32_t *)(uintptr_t)(directory[0] & 0xfffff000u);
    uintptr_t code = (uintptr_t)vmm_test_user_ip;
    uint32_t *entry;
    uint32_t saved;
    uint32_t saved_identity = directory[0];
    uint32_t saved_vmm = directory[1];
    int valid;

    if (code >= VMM_START || code % PAGE_SIZE != 0)
        return 0;
    entry = &identity[code / PAGE_SIZE];
    saved = *entry;
    probe_load_tss();
    directory[0] |= PAGE_USER;
    *entry = (saved | PAGE_USER) & ~PAGE_WRITABLE;
    /* Permit CPL 3 at the PDE so the target PTE alone denies the read. */
    directory[1] |= PAGE_USER;
    __asm__ volatile ("invlpg (%0); invlpg (%1)" :: "r"(code), "r"(virt) : "memory");
    /* Positive control: CPL 3 can read the dedicated user page. */
    arm_fault(vmm_test_user_ip, 0);
    vmm_test_enter_user(user_readable ? user_readable : code);
    valid = fault_count == 0;
    arm_fault(vmm_test_user_ip, 0);
    vmm_test_enter_user(virt);
    if (!check_fault(virt, PF_PRESENT | PF_USER))
        valid = 0;

    *entry = saved;
    directory[0] = saved_identity;
    directory[1] = saved_vmm;
    __asm__ volatile ("invlpg (%0); invlpg (%1)" :: "r"(code), "r"(virt) : "memory");
    probe_restore_gdt();
    return valid;
}
```

</details>

<details>
<summary>src/tests/common/privilege_probe.c</summary>

```c
#include "privilege_probe.h"

struct table_register {
    uint16_t limit;
    uint32_t base;
} __attribute__((packed));

struct idt_gate {
    uint16_t low;
    uint16_t selector;
    uint16_t attributes;
    uint16_t high;
} __attribute__((packed));

static struct idt_gate idt[0x31];
static uint64_t test_gdt[8];
static uint32_t tss[26];
static uint32_t fault_stack[1024] __attribute__((aligned(16)));
static struct table_register original_gdt;

void probe_set_gate(unsigned vector, void (*entry)(void), uint16_t attributes)
{
    uintptr_t address = (uintptr_t)entry;

    idt[vector] = (struct idt_gate){address & 0xffffu, 0x08u,
                                   attributes, address >> 16};
}

void probe_load_idt(void)
{
    const struct table_register idtr = {sizeof(idt) - 1u, (uintptr_t)idt};

    __asm__ volatile ("lidt %0" :: "m"(idtr) : "memory");
}

void probe_load_tss(void)
{
    uint32_t base = (uintptr_t)tss;
    struct table_register gdtr = {sizeof(test_gdt) - 1u, (uintptr_t)test_gdt};
    const volatile uint64_t *current;
    unsigned i;

    __asm__ volatile ("sgdt %0" : "=m"(original_gdt));
    current = (const volatile uint64_t *)(uintptr_t)original_gdt.base;
    for (i = 0; i < 7; ++i)
        test_gdt[i] = current[i];

    tss[1] = (uintptr_t)(fault_stack + 1024);
    tss[2] = 0x18u;
    tss[25] = (uint32_t)sizeof(tss) << 16;
    test_gdt[7] = (sizeof(tss) - 1u) | ((uint64_t)(base & 0xffffffu) << 16) |
                  ((uint64_t)0x89u << 40) | ((uint64_t)(base >> 24) << 56);
    __asm__ volatile ("lgdt %0; ltr %%ax" :: "m"(gdtr), "a"(0x38u) : "memory");
}

void probe_restore_gdt(void)
{
    __asm__ volatile ("lgdt %0" :: "m"(original_gdt) : "memory");
}

uint32_t probe_tss_stack(void)
{
    return (uintptr_t)(fault_stack + 1024);
}

uint32_t probe_tss_base(void)
{
    return (uintptr_t)tss;
}
```

</details>

<details>
<summary>src/tests/ring3/ring3_entry.asm</summary>

```nasm
BITS 32

section .text
extern ring3_dispatch
global ring3_enter, ring3_signal

; C caller supplies the user EIP and the user ESP.
ring3_enter:
    mov eax, [esp + 4]
    mov edx, [esp + 8]
    pushad
    mov [kernel_esp], esp
    cli
    cld
    push dword 0x33
    push edx
    push dword 0x02       ; Reserved bit 1. IF, DF and IOPL clear.
    push dword 0x23
    push eax
    mov cx, 0x2b
    mov ds, cx
    mov es, cx
    mov fs, cx
    mov gs, cx
    iretd

%macro vector_stub 1
ring3_vector_%1:
    %if %1 != 8 && %1 != 10 && %1 != 11 && %1 != 12 && %1 != 13 && %1 != 14 && %1 != 17 && %1 != 21 && %1 != 29 && %1 != 30
        push dword 0
    %endif
    push dword %1
    jmp ring3_common
%endmacro

%assign vector 0
%rep 32
    vector_stub vector
    %assign vector vector + 1
%endrep

ring3_signal:
    push dword 0
    push dword 0x30
ring3_common:
    pushad
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    cld
    mov eax, esp
    and esp, -16
    sub esp, 12
    push eax
    call ring3_dispatch
    ; A returning dispatcher accepted the software test signal only.
    mov esp, [kernel_esp]
    popad
    ret

section .rodata
global ring3_vectors
ring3_vectors:
%assign vector 0
%rep 32
    dd ring3_vector_%+vector
    %assign vector vector + 1
%endrep

section .bss
align 4
kernel_esp: resd 1

section .note.GNU-stack noalloc noexec nowrite progbits
```

</details>

<details>
<summary>src/tests/ring3/ring3_user.asm</summary>

```nasm
BITS 32

; Position-independent instruction stream. Absolute operands refer only
; to the guest test layout, never to the link address of this section.
section .rodata.ring3_user align=1
global ring3_user_start, ring3_user_end

%define CODE  0x00800000
%define RW    0x00801000
%define RO    0x00802000
%define EXTRA 0x00805000
%define KPAGE 0x00400000
%define VALUE 0x12345678

; Each entry occupies exactly 32 bytes. NASM rejects an oversized entry.
%macro slot_end 1
    int 0x30
    times %1 * 32 - ($ - ring3_user_start) db 0xcc
%endmacro

ring3_user_start:
    xor eax, eax
    mov ax, cs
    slot_end 1

    mov eax, [RW]
    slot_end 2

    mov dword [RW], VALUE
    mov eax, [RW]
    slot_end 3

    mov eax, [RO]
    slot_end 4

    push dword VALUE
    pop eax
    slot_end 5

    mov dword [RO], VALUE
    slot_end 6

    mov eax, [KPAGE]
    slot_end 7

    mov dword [KPAGE], VALUE
    slot_end 8

    mov eax, [EXTRA]
    slot_end 9

    mov dword [EXTRA], VALUE
    slot_end 10

    mov eax, [EXTRA]
    slot_end 11

    push dword VALUE
    slot_end 12

    mov byte [CODE], 0x90
    slot_end 13

    cli
    slot_end 14

    mov eax, cr3
    slot_end 15

    mov eax, [EXTRA]       ; Prime the TLB at CPL3 for T11.
    slot_end 16
ring3_user_end:

section .note.GNU-stack noalloc noexec nowrite progbits
```

</details>

<details>
<summary>src/tests/ring3/ring3_test.c</summary>

```c
#include "memory/heap/heap.h"
#include "memory/paging/paging.h"
#include "memory/pmm/pmm.h"
#include "memory/user/user_memory.h"
#include "memory/vmm/vmm.h"
#include "tests/common/kernel_test_output.h"
#include "tests/common/privilege_probe.h"

#define CODE       USER_START
#define RW         (CODE + PAGE_SIZE)
#define RO         (RW + PAGE_SIZE)
#define GUARD      (RO + PAGE_SIZE)
#define STACK      (GUARD + PAGE_SIZE)
#define STACK_TOP  (STACK + PAGE_SIZE)
#define KPAGE      VMM_START
#define FLAGS      (PAGE_PRESENT | PAGE_USER | PAGE_WRITABLE)
#define USER_RW    (PAGE_USER | PAGE_WRITABLE)
#define RW_VALUE   0x11223344u
#define RO_VALUE   0x55667788u
#define VALUE      0x12345678u
#define CANARY     0x89abcdefu
#define WORD(va)   (*(volatile uint32_t *)(uintptr_t)(va))
#define CR0_PG_WP  0x80010000u

struct trap_frame
{
    uint32_t edi, esi, ebp, pusha_esp, ebx, edx, ecx, eax;
    uint32_t vector, error, eip, cs, eflags, esp, ss;
};

struct fault_case
{
    uint32_t address, error, vector;
};

static const struct fault_case faults[] = {
    {RO, 7u, 14u}, {KPAGE, 5u, 14u}, {KPAGE, 7u, 14u},
    {STACK_TOP, 4u, 14u}, {STACK_TOP, 6u, 14u}, {STACK_TOP, 4u, 14u},
    {STACK - 4u, 6u, 14u}, {CODE, 7u, 14u}, {0u, 0u, 13u}, {0u, 0u, 13u}
};

static const uint32_t pages[] = {CODE, RW, RO, STACK};
static uint32_t frames[4];
static uint32_t initial_free, kernel_frame, directory, freed_frame, case_number;
static uint8_t *heap_block;

extern const uint8_t ring3_user_start[], ring3_user_end[];
extern void (*const ring3_vectors[32])(void);
extern void ring3_signal(void);
extern void ring3_enter(uint32_t ip, uint32_t sp);

static uint32_t physical(uint32_t virt)
{
    uint32_t phys = 0u;

    TEST_REQUIRE(vmm_get_physical(virt, &phys) == 0);
    return phys;
}

static int unmapped(uint32_t virt)
{
    uint32_t phys;

    return vmm_get_physical(virt, &phys) != 0;
}

static void hex_field(const char *label, uint32_t value)
{
    const char digits[] = "0123456789abcdef";

    test_report(label);
    for (unsigned shift = 32u; shift != 0u; shift -= 4u)
        test_write(0xe9u, digits[(value >> (shift - 4u)) & 15u]);
}

static void marker(unsigned number, const char *status)
{
    test_write(0xe9u, 'T');
    test_write(0xe9u, '0' + number / 10u);
    test_write(0xe9u, '0' + number % 10u);
    test_report(status);
}

static uint32_t entry_ip(unsigned number)
{
    return CODE + (number - 1u) * 32u;
}

static unsigned selected_case(uint32_t boot_info)
{
    const volatile uint32_t *info = (const volatile uint32_t *)(uintptr_t)boot_info;
    const char *command;
    unsigned length = 0u;
    unsigned number;

    TEST_REQUIRE(boot_info <= VMM_START - 20u && (info[0] & (1u << 2)));
    TEST_REQUIRE(info[4] != 0u && info[4] <= VMM_START - 128u);
    command = (const char *)(uintptr_t)info[4];
    while (length < 128u && command[length] != '\0')
        ++length;
    TEST_REQUIRE(length >= 8u && length < 128u);
    command += length - 8u;
    TEST_REQUIRE(command[0] == 'r' && command[1] == 'i' && command[2] == 'n' &&
                 command[3] == 'g' && command[4] == '3' && command[5] == '=');
    TEST_REQUIRE(command[6] >= '0' && command[6] <= '1' &&
                 command[7] >= '0' && command[7] <= '9');
    number = (command[6] - '0') * 10u + command[7] - '0';
    TEST_REQUIRE(number == 0u || (number >= 6u && number <= 15u));
    return number;
}

static void check_idle_page(uint32_t virt, uint32_t phys)
{
    TEST_REQUIRE(!user_can_map(virt, phys) && !user_can_seal(virt, phys) &&
                 !user_can_unmap(virt) && !user_can_map_scratch(phys));
}

static void check_contents(void)
{
    TEST_REQUIRE(ksize(heap_block) >= 128u);
    for (unsigned i = 0u; i < 128u; ++i)
        TEST_REQUIRE(heap_block[i] == 0x5au);
    for (unsigned i = 0u; i < PAGE_SIZE; i += sizeof(uint32_t))
        TEST_REQUIRE(WORD(KPAGE + i) == CANARY);
    TEST_REQUIRE(WORD(RO) == RO_VALUE);
    for (unsigned i = 0u; i < 16u * 32u; ++i)
        TEST_REQUIRE(*(const uint8_t *)(uintptr_t)(CODE + i) == ring3_user_start[i]);
}

static void check_live_pages(void)
{
    uint32_t *pde = (uint32_t *)(uintptr_t)directory;
    uint32_t *identity = (uint32_t *)(uintptr_t)(pde[0] & ~(PAGE_SIZE - 1u));

    TEST_REQUIRE((pde[0] & PAGE_USER) == 0u && (pde[1] & FLAGS) ==
                 (PAGE_PRESENT | PAGE_WRITABLE) && (pde[2] & FLAGS) == FLAGS);
    for (unsigned i = 0u; i < PAGE_ENTRIES; ++i)
        TEST_REQUIRE((identity[i] & PAGE_USER) == 0u);
    for (unsigned i = 0u; i < sizeof(pages) / sizeof(pages[0]); ++i)
    {
        uint32_t flags = PAGE_PRESENT | PAGE_USER;

        if (pages[i] == RW || pages[i] == STACK)
            flags |= PAGE_WRITABLE;
        TEST_REQUIRE((paging_user_table()[(pages[i] - USER_START) / PAGE_SIZE] & FLAGS) == flags);
        TEST_REQUIRE(physical(pages[i]) == frames[i] && frame_is_allocated(frames[i]));
        TEST_REQUIRE(user_owns_mapping(pages[i], frames[i]));
        TEST_REQUIRE(vmm_find_dynamic_alias(frames[i], pages[i]) == 0u);
        check_idle_page(pages[i], frames[i]);
    }
    TEST_REQUIRE(unmapped(SCRATCH_PAGE) && !user_can_unmap_scratch());
    TEST_REQUIRE(paging_vmm_table()[PAGE_ENTRIES - 1u] == 0u);
    TEST_REQUIRE(unmapped(GUARD) && unmapped(STACK_TOP));
    TEST_REQUIRE(physical(KPAGE) == kernel_frame && frame_is_allocated(kernel_frame));
    TEST_REQUIRE(pmm_free_count() == initial_free - 5u);
    check_contents();
}

static void cleanup(void)
{
    check_live_pages();
    for (unsigned i = 0u; i < sizeof(pages) / sizeof(pages[0]); ++i)
    {
        TEST_REQUIRE(user_page_free(pages[i]) == 0 && unmapped(pages[i]));
        TEST_REQUIRE(!frame_is_allocated(frames[i]) && !user_owns_frame(frames[i]));
        check_idle_page(pages[i], frames[i]);
    }
    TEST_REQUIRE(vmm_unmap_page(KPAGE) == 0 && frame_free(kernel_frame) == 0);
    TEST_REQUIRE(unmapped(KPAGE) && !frame_is_allocated(kernel_frame));
    TEST_REQUIRE(unmapped(SCRATCH_PAGE) && !user_can_unmap_scratch());
    TEST_REQUIRE(kfree(heap_block) == 0 && kmalloc(128u) == heap_block &&
                 kfree(heap_block) == 0);
    TEST_REQUIRE(pmm_free_count() == initial_free);
    test_report("CLEANUP PASS\n");
}

static void seal(uint32_t virt, uint32_t phys)
{
    TEST_REQUIRE(vmm_seal_user_page(virt, phys) != 0);
    TEST_REQUIRE(user_page_seal(virt) == 0 && physical(virt) == phys);
    TEST_REQUIRE(user_page_seal(virt) != 0 && !user_can_seal(virt, phys));
}

static void prepare_pages(void)
{
    uintptr_t length = (uintptr_t)ring3_user_end - (uintptr_t)ring3_user_start;

    TEST_REQUIRE(length == 16u * 32u && length <= PAGE_SIZE);
    TEST_REQUIRE(heap_init() == 0);
    heap_block = kmalloc(128u);
    TEST_REQUIRE(heap_block != 0);
    for (unsigned i = 0u; i < 128u; ++i)
        heap_block[i] = 0x5au;

    initial_free = pmm_free_count();
    kernel_frame = frame_alloc();
    TEST_REQUIRE(kernel_frame && vmm_map_page(KPAGE, kernel_frame, PAGE_WRITABLE) == 0);
    for (unsigned i = 0u; i < PAGE_SIZE; i += sizeof(uint32_t))
        WORD(KPAGE + i) = CANARY;
    TEST_REQUIRE(user_page_seal(KPAGE) != 0 && user_page_seal(GUARD) != 0);
    TEST_REQUIRE(user_page_seal(CODE + 1u) != 0 && user_page_seal(USER_END) != 0);
    TEST_REQUIRE(vmm_seal_user_page(KPAGE, kernel_frame) != 0);
    TEST_REQUIRE((paging_vmm_table()[0] & FLAGS) == (PAGE_PRESENT | PAGE_WRITABLE));

    for (unsigned i = 0u; i < sizeof(pages) / sizeof(pages[0]); ++i)
    {
        TEST_REQUIRE(user_page_alloc(pages[i], USER_RW) == 0);
        frames[i] = physical(pages[i]);
    }
    for (unsigned i = 0u; i < length; ++i)
        *(volatile uint8_t *)(uintptr_t)(CODE + i) = ring3_user_start[i];
    WORD(RW) = RW_VALUE;
    WORD(RO) = RO_VALUE;
    seal(CODE, frames[0]);
    seal(RO, frames[2]);
    check_live_pages();
}

static void check_tss(void)
{
    struct {
        uint16_t limit;
        uint32_t base;
    } __attribute__((packed)) gdtr;
    uint32_t base = probe_tss_base();
    const uint32_t *tss = (const uint32_t *)(uintptr_t)base;
    uint32_t *descriptor;
    uint16_t tr;

    __asm__ volatile ("sgdt %0; str %1" : "=m"(gdtr), "=r"(tr));
    TEST_REQUIRE(gdtr.limit == 63u && tr == 0x38u);
    descriptor = (uint32_t *)(uintptr_t)(gdtr.base + tr);
    TEST_REQUIRE(descriptor[0] == ((base & 0xffffu) << 16 | 103u));
    TEST_REQUIRE(descriptor[1] == ((base & 0xff000000u) | 0x8b00u | ((base >> 16) & 0xffu)));
    TEST_REQUIRE(tss[1] == probe_tss_stack() && tss[2] == 0x18u &&
                 tss[25] == (104u << 16));
    /* Present, DPL3, code/data, writable stack, flat 32-bit descriptors. */
    TEST_REQUIRE((descriptor[-5] & 0x00ffff00u) == 0x00cffa00u);
    TEST_REQUIRE((descriptor[-3] & 0x00fffe00u) == 0x00cff200u);
    TEST_REQUIRE((descriptor[-1] & 0x00fffe00u) == 0x00cff200u);
    hex_field("TSS tr=", tr);
    hex_field(" base=", base);
    hex_field(" esp0=", tss[1]);
    hex_field(" ss0=", tss[2]);
    test_report("\n");
}

void ring3_dispatch(const struct trap_frame *frame)
{
    static const uint32_t signal_offsets[] = {7u, 7u, 17u, 7u, 8u};
    static const uint32_t signal_values[] = {0x23u, RW_VALUE, VALUE, RO_VALUE, VALUE};
    const uint32_t entry = entry_ip(case_number);
    uint32_t cr0, cr2, cr3;
    uint16_t cs, ss;

    __asm__ volatile ("mov %%cr0,%0; mov %%cr2,%1; mov %%cr3,%2"
                      : "=r"(cr0), "=r"(cr2), "=r"(cr3));
    __asm__ volatile ("mov %%cs,%0; mov %%ss,%1" : "=r"(cs), "=r"(ss));
    hex_field("TRAP vector=", frame->vector);
    hex_field(" error=", frame->error);
    hex_field(" cr2=", cr2);
    hex_field(" eip=", frame->eip);
    hex_field(" cs=", frame->cs & 0xffffu);
    hex_field(" flags=", frame->eflags);
    if ((frame->cs & 3u) == 3u)
    {
        hex_field(" esp=", frame->esp);
        hex_field(" ss=", frame->ss & 0xffffu);
    }
    hex_field(" cr0=", cr0);
    hex_field(" cr3=", cr3);
    hex_field(" kcs=", cs);
    hex_field(" kss=", ss);
    hex_field(" frame=", (uintptr_t)frame);
    test_report("\n");

    TEST_REQUIRE((frame->cs & 0xffffu) == 0x23u && (frame->ss & 0xffffu) == 0x33u);
    TEST_REQUIRE((frame->eflags & ~(0x10000u | 0x8d5u)) == 2u);
    TEST_REQUIRE(frame->esp == (case_number == 12u ? STACK : STACK_TOP));
    TEST_REQUIRE(cr3 == directory && (cr0 & CR0_PG_WP) == CR0_PG_WP);
    TEST_REQUIRE(cs == 0x08u && ss == 0x18u);
    TEST_REQUIRE((uintptr_t)frame + sizeof(*frame) == probe_tss_stack());

    if (frame->vector == 0x30u && (case_number <= 5u || case_number == 16u))
    {
        TEST_REQUIRE(frame->error == 0u);
        if (case_number == 16u)
        {
            TEST_REQUIRE(frame->eip == entry + 7u && frame->eax == CANARY);
            return;
        }
        TEST_REQUIRE(frame->eip == entry + signal_offsets[case_number - 1u]);
        TEST_REQUIRE(frame->eax == signal_values[case_number - 1u]);
        if (case_number == 3u)
            TEST_REQUIRE(WORD(RW) == VALUE);
        if (case_number == 5u)
            TEST_REQUIRE(WORD(STACK_TOP - 4u) == VALUE);
        return;
    }

    if (case_number >= 6u && case_number <= 15u)
    {
        const struct fault_case *expected = &faults[case_number - 6u];

        if (frame->vector == expected->vector && frame->error == expected->error &&
            frame->eip == entry && (frame->vector != 14u || cr2 == expected->address))
        {
            TEST_REQUIRE(WORD(RW) == RW_VALUE);
            if (case_number == 11u)
                TEST_REQUIRE(!frame_is_allocated(freed_frame) && !user_owns_frame(freed_frame));
            cleanup();
            marker(case_number, " EXPECTED EXCEPTION\n");
            test_exit(0x12);
        }
    }

    test_report("UNEXPECTED EXCEPTION OR SIGNAL\n");
    test_exit(0x11);
}

static void prime_released_page(void)
{
    TEST_REQUIRE(user_page_alloc(STACK_TOP, USER_RW) == 0);
    freed_frame = physical(STACK_TOP);
    WORD(STACK_TOP) = CANARY;
    case_number = 16u;
    ring3_enter(entry_ip(case_number), STACK_TOP);
    TEST_REQUIRE(user_page_free(STACK_TOP) == 0 && unmapped(STACK_TOP));
    TEST_REQUIRE(!frame_is_allocated(freed_frame) && !user_owns_frame(freed_frame));
    check_idle_page(STACK_TOP, freed_frame);
    test_report("T11 PRIME AND RELEASE PASS\n");
}

void ring3_test_run(uint32_t boot_info)
{
    unsigned selected = selected_case(boot_info);

    __asm__ volatile ("mov %%cr3,%0" : "=r"(directory));
    TEST_REQUIRE(directory == paging_directory_phys());
    prepare_pages();
    for (unsigned i = 0u; i < 32u; ++i)
        probe_set_gate(i, ring3_vectors[i], 0x8e00u);
    probe_set_gate(0x30u, ring3_signal, 0xee00u);
    probe_load_idt();
    probe_load_tss();
    check_tss();

    if (selected != 0u)
    {
        marker(selected, " START\n");
        if (selected == 11u)
            prime_released_page();
        case_number = selected;
        ring3_enter(entry_ip(case_number), selected == 12u ? STACK : STACK_TOP);
        TEST_REQUIRE(0 && "fault scenario returned normally");
    }

    for (case_number = 1u; case_number <= 5u; ++case_number)
    {
        marker(case_number, " START\n");
        ring3_enter(entry_ip(case_number), STACK_TOP);
        marker(case_number, " PASS\n");
    }
    cleanup();
    test_exit(0x10);
}
```

</details>

<details>
<summary>tests/qemu_guest.py</summary>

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


def check(iso, suite, memory, expected, faults=0, exit_code=33, *, gp_faults=None):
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
            observed = page_faults(trace)
            if observed != faults:
                errors.append(f"{observed} fautes de page, attendu {faults}")
            if gp_faults is not None:
                trace_text = trace.read_text()
                observed_gp = len(re.findall(r"\bv=0d\b", trace_text))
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

</details>

<details>
<summary>tests/check_ring3.py</summary>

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
}


def trap(number, vector, error, address, offset=0):
    ip = CODE + (number - 1) * 32 + offset
    cr2 = f"{address:08x}" if address is not None else HEX
    sp = STACK if number == 12 else TOP
    return re.compile(
        rf"TRAP vector={vector:08x} error={error:08x} cr2={cr2}"
        rf" eip={ip:08x} cs=00000023 flags={HEX} esp={sp:08x} ss=00000033"
        rf" cr0={HEX} cr3={HEX} kcs=00000008 kss=00000018 frame={HEX}"
    )


def protocol(number):
    if number == 0:
        expected = [TSS]
        for case, offset in enumerate((7, 7, 17, 7, 8), 1):
            expected.extend((f"T{case:02} START", trap(case, 0x30, 0, None, offset),
                             f"T{case:02} PASS"))
        return [*expected, "CLEANUP PASS"]

    expected = [TSS, f"T{number:02} START"]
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
        for number in (0, *CASE):
            label = f"T{number:02}" if number else "T01–T05"
            results.append(check(build / f"{number:02}.iso", f"RING3 {label}", memory,
                                 protocol(number), faults=int(6 <= number <= 13),
                                 exit_code=37 if number else 33,
                                 gp_faults=int(number >= 14)))
    sys.exit(any(results))
```

</details>
