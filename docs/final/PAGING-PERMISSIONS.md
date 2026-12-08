# Comment la MMU décide d’un accès

Pour une adresse à deux niveaux, U/S doit autoriser le mode utilisateur au niveau du répertoire et de la table. RW détermine les écritures. Avec CR0.WP=1, une écriture du noyau dans une page RO faute aussi. Les bits logiciels de propriété décident qui peut modifier un mapping. Le processeur applique ensuite les droits inscrits dans les tables.

```text
accès -> PDE présente ? -> PTE présente ? -> U/S et R/W -> accès ou #PF
                                                           CR2 = VA
```

La suite globale balaie le répertoire et l’identity map entière. Les PDE dynamiques kernel et identity restent superviseur en production. La sonde VMM historique élève temporairement U/S sur la seule PDE dynamique kernel pour isoler le refus par la PTE cible. Son code et sa pile sont dans deux pages UMM. La suite Ring 3 utilise également des frames UMM dédiées et compare EIP, CS, CR2 et le code d’erreur à chaque instruction attendue.

Exemple à expliquer à la soutenance : 0x07 signifie page présente, écriture, CPL utilisateur ; 0x06 signifie écriture utilisateur dans une page absente. INVLPG retire la traduction de l’adresse concernée du TLB local après mutation. En non-PAE sans NX, RO interdit l’écriture et laisse possible la lecture d’instructions. Les pages de code kernel de l’identity map restent RW superviseur. L’isolation vise le Ring 3, pas les bugs arbitraires de Ring 0.

## Lecture du code

Source dans [vmm.c](../../src/memory/vmm/vmm.c).

### `vmm_seal_user_page()`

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
