# Créer et retirer une traduction

Le VMM choisit une table à partir de `virt`, exige une base alignée et valide les bits demandés. Une PTE occupée interdit le remplacement. Une entrée présente contient la base physique et les droits. `vmm_get_physical` accepte aussi une adresse intérieure et recompose l’offset. `vmm_unmap_page` annule la PTE et exécute INVLPG avant de rendre la main au propriétaire.

```text
VA -> région -> table[(VA >> 12) & 1023] -> frame | (VA & 4095)
```

Les fonctions rendent 0 pour un succès et −1 en cas de refus. Le VMM n’acquiert aucune frame. Son API superviseur accepte historiquement des mappings directs de mémoire physique, y compris hors pool PMM. Son API utilisateur consulte les autorisations de l’UMM. Les propriétaires du heap, de vmalloc et du break virtuel interdisent les alias de leurs frames. Un appelant Ring 0 qui modifie directement les tables reste dans la base de confiance. La suite VMM teste les déplacements extrêmes, une faute après retrait, les permissions et la conservation du compteur.

## Lecture du code

Source dans [vmm.c](../../src/memory/vmm/vmm.c).

### `vmm_map_page()`

```c
int vmm_map_page(uint32_t virt,
                 uint32_t phys,
                 uint32_t flags)
{
    uint32_t *table;
    uint32_t index;

    if (!valid_virtual_page(virt))
        return -1;

    if (phys % PAGE_SIZE != 0u)
        return -1;

    if (!valid_page_flags(virt, flags))
        return -1;

    if (virt == SCRATCH_PAGE)
    {
        if (flags != PAGE_WRITABLE || !user_can_map_scratch(phys) ||
            !frame_is_allocated(phys))
            return -1;
    }
    else if (!valid_frame_mapping(virt, phys))
        return -1;

    table = vmm_select_table(virt);

    index = (virt >> 12) & 0x3FFu;

    if (table[index] != 0u)
        return -1;

    table[index] = phys | flags | PAGE_PRESENT;

    __asm__ volatile (
        "invlpg (%0)"
        :
        : "r"((uintptr_t)virt)
        : "memory"
    );

    return 0;
}
```

### `vmm_unmap_page()`

```c
int vmm_unmap_page(uint32_t virt)
{
    uint32_t *table;
    uint32_t index;

    if (!valid_virtual_page(virt))
        return -1;

    if (virt == SCRATCH_PAGE && !user_can_unmap_scratch())
        return -1;

    if (virt >= USER_START && virt < USER_END && !user_can_unmap(virt))
        return -1;

    table = vmm_select_table(virt);

    index = (virt >> 12) & 0x3FFu;

    if (!(table[index] & PAGE_PRESENT))
        return -1;

    table[index] = 0u;

    __asm__ volatile (
        "invlpg (%0)"
        :
        : "r"((uintptr_t)virt)
        : "memory"
    );

    return 0;
}
```

### `vmm_get_physical()`

```c
int vmm_get_physical(uint32_t virt,
                     uint32_t *phys)
{
    uint32_t *table;
    uint32_t index;
    uint32_t offset;
    uint32_t entry;

    if (phys == 0)
        return -1;

    table = vmm_select_table(virt);

    if (table == 0)
        return -1;

    index = (virt >> 12) & 0x3FFu;
    offset = virt & 0xFFFu;

    entry = table[index];

    if (!(entry & PAGE_PRESENT))
        return -1;

    *phys = (entry & 0xFFFFF000u) | offset;

    return 0;
}
```

### `vmm_find_dynamic_alias()`

```c
uint32_t vmm_find_dynamic_alias(uint32_t phys, uint32_t except)
{
    const uint32_t *tables[] = {paging_user_table(), paging_vmm_table()};
    const uint32_t bases[] = {USER_START, VMM_START};
    for (unsigned t = 0; t < 2; ++t)
        for (unsigned i = 0; i < PAGE_ENTRIES; ++i)
        {
            uint32_t entry = tables[t][i];
            uint32_t va = bases[t] + i * PAGE_SIZE;
            if ((entry & (0xfffff000u | PAGE_PRESENT)) == (phys | PAGE_PRESENT) &&
                va != except)
                return va;
        }
    return 0u;
}
```
