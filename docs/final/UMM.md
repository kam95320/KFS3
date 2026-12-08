# Donner une page vierge au Ring 3

Un emplacement de `user_frames` décrit chaque page de la fenêtre utilisateur. Il contient à la fois la base de la frame et les permissions attendues. Les comparaisons de PTE tolèrent les bits Accessed et Dirty ajoutés par la MMU. La protection de la transaction sauvegarde IF et le rétablit ensuite sur ce noyau mono-CPU.

```text
PMM -> scratch RW superviseur -> 4096 octets à zéro -> retrait scratch
    -> propriété UMM -> mapping utilisateur -> éventuel scellement RO
    -> retrait et INVLPG -> effacement propriété -> PMM
```

La scratch page autorise l’effacement d’une frame haute sans l’adresser en identity mapping. `scratch_phys` protège cette frame pendant l’initialisation. Pour charger un programme, le noyau alloue RW, copie les instructions puis enlève RW sur la même PTE. Une adresse illégale, un doublon ou l’épuisement rendent −1. Une page présente sans propriétaire, une frame étrangère ou une divergence de droits exige un diagnostic et un arrêt.

Les tests vérifient les 4096 octets, la réutilisation sale, le nettoyage et la révocation des autorisations, les variantes de corruption et la conservation du heap. Le contrôle d’une frame supérieure à 4 Mio et la saturation simultanée des 1024 pages utilisateur nécessitent l’invité à 10 Mio.

## Lecture du code

Source dans [user_memory.c](../../src/memory/user/user_memory.c).

### `user_zero_frame()`

```c
static void user_zero_frame(uint32_t phys)
{
    volatile uint8_t *ptr = (volatile uint8_t *)(uintptr_t)SCRATCH_PAGE;

    scratch_phys = phys;
    if (vmm_map_page(SCRATCH_PAGE, phys, PAGE_WRITABLE) != 0 ||
        !user_check_entry(SCRATCH_PAGE, paging_vmm_table(),
                          phys | PAGE_PRESENT | PAGE_WRITABLE))
        user_memory_halt("scratch map", SCRATCH_PAGE, phys);

#ifdef USER_TEST
    user_test_scratch_active(phys);
#endif
    for (uint32_t i = 0; i < PAGE_SIZE; ++i)
        ptr[i] = 0u;

    if (vmm_unmap_page(SCRATCH_PAGE) != 0 ||
        !user_check_entry(SCRATCH_PAGE, paging_vmm_table(), 0u))
        user_memory_halt("scratch unmap", SCRATCH_PAGE, phys);
    scratch_phys = 0u;
}
```

### `user_page_alloc()`

```c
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

    phys = frame_first_free();
    if (phys == 0u)
        goto done;
    if (user_owns_frame(phys))
        user_memory_halt("PMM returned owned frame", virt, phys);

    /* A historical kernel mapping may reference even a free PMM frame. */
    alias = vmm_find_dynamic_alias(phys, 0u);
    if (alias >= USER_START)
        user_memory_halt("user alias to free frame", alias, phys);
    if (alias != 0u)
        goto done;
    if (frame_alloc() != phys)
        user_memory_halt("PMM candidate changed", virt, phys);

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
```

### `user_page_free()`

```c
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

### `user_page_seal()`

```c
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
```
