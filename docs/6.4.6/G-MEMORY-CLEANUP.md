# G — Nettoyage et restitution des frames

## Objectif et problème

La mémoire utilisateur peut être rendue quand le noyau est sur une
pile superviseur valide et qu’aucun chemin ne reprendra ce contexte.
Les refus récupérables pendant la préparation peuvent survenir après
plusieurs allocations.

## Fonctions, état et algorithme

`prepare_pages` dans `ring3_test.c` alloue un bloc heap, une frame
témoin kernel et quatre pages utilisateur. `kernel_frame` peut être
non nulle avant que `kernel_mapped` devienne vrai. `frames[]` contient
les PA uniquement après succès de l’UMM. `initial_free` est lu après
l’initialisation heap, avant les allocations du scénario.
`release_pages` accepte les états partiels et libère en ordre inverse
les pages enregistrées. Elle retire le témoin virtuel avant de rendre
sa frame et restitue le bloc heap. `cleanup` ajoute les contrôles
d’intégrité complets pour le chemin normal. `verify_partial_rollback`
injecte un PTE logiciel non présent à RO. Le VMM refuse de l’écraser
après deux allocations utilisateur et le mapping témoin. L’UMM
restitue la frame de sa tentative, puis le rollback rend les ressources
déjà installées en préservant le PTE tiers jusqu’à son retrait par le
test.

```text
utilisateur abandonné --> pile kernel valide
    --> PTE effacé + INVLPG --> propriété UMM effacée --> frame_free
    --> garde scratch vide + compte PMM initial
```

## Erreurs, expérience et limites

Sur les scénarios autorisés, le trampoline reprend la pile d’appel
kernel avant le nettoyage. Sur les violations prévues, le dispatcher
est sur la pile TSS et termine l’invité à la fin du nettoyage. Le test
mesure les gardes à zéro, les traductions absentes, les frames
restituées et la réutilisation du bloc heap. T19 et T20 s’arrêtent sur
les chemins fatals isolés. Le [rapport](VALIDATION.md) précise leur
périmètre et les compteurs observés.

En soutenance, expliquer pourquoi libérer d’abord la PA laisserait
une traduction dangereuse, et pourquoi une corruption fatale ne se
traite pas avec un rollback fondé sur les métadonnées suspectes.
L’initialisation permanente du heap reste en place dans chaque invité.

## Code exact

### `src/tests/ring3/ring3_test.c`

```c
static int prepare_pages(void)
{
    uintptr_t length = (uintptr_t)ring3_user_end - (uintptr_t)ring3_user_start;

    TEST_REQUIRE(length == CODE_SIZE && length <= PAGE_SIZE);
    heap_block = kmalloc(128u);
    if (heap_block == 0)
        return -1;
    for (unsigned i = 0u; i < 128u; ++i)
        heap_block[i] = 0x5au;

    kernel_frame = frame_alloc();
    if (!kernel_frame || vmm_map_page(KPAGE, kernel_frame, PAGE_WRITABLE) != 0)
        return -1;
    kernel_mapped = 1;
    for (unsigned i = 0u; i < PAGE_SIZE; i += sizeof(uint32_t))
        WORD(KPAGE + i) = CANARY;
    TEST_REQUIRE(user_page_seal(KPAGE) != 0 && user_page_seal(GUARD) != 0);
    TEST_REQUIRE(user_page_seal(CODE + 1u) != 0 && user_page_seal(USER_END) != 0);
    TEST_REQUIRE(vmm_seal_user_page(KPAGE, kernel_frame) != 0);
    TEST_REQUIRE((paging_vmm_table()[0] & FLAGS) == (PAGE_PRESENT | PAGE_WRITABLE));

    for (unsigned i = 0u; i < sizeof(pages) / sizeof(pages[0]); ++i)
    {
        if (user_page_alloc(pages[i], USER_RW) != 0)
            return -1;
        frames[i] = physical(pages[i]);
    }
    for (unsigned i = 0u; i < length; ++i)
        *(volatile uint8_t *)(uintptr_t)(CODE + i) = ring3_user_start[i];
    WORD(RW) = RW_VALUE;
    WORD(RO) = RO_VALUE;
    seal(CODE, frames[0]);
    seal(RO, frames[2]);
    check_live_pages();
    return 0;
}

static void release_pages(void)
{
    for (unsigned i = sizeof(pages) / sizeof(pages[0]); i != 0u; --i)
    {
        unsigned index = i - 1u;
        uint32_t phys = frames[index];

        if (phys == 0u)
            continue;
        TEST_REQUIRE(user_page_free(pages[index]) == 0 && unmapped(pages[index]));
        TEST_REQUIRE(!frame_is_allocated(phys) && !user_owns_frame(phys));
        check_idle_page(pages[index], phys);
        frames[index] = 0u;
    }
    if (kernel_mapped)
    {
        TEST_REQUIRE(vmm_unmap_page(KPAGE) == 0 && unmapped(KPAGE));
        kernel_mapped = 0;
    }
    if (kernel_frame != 0u)
    {
        TEST_REQUIRE(frame_free(kernel_frame) == 0 && !frame_is_allocated(kernel_frame));
        kernel_frame = 0u;
    }
    if (heap_block != 0)
    {
        TEST_REQUIRE(kfree(heap_block) == 0 && kmalloc(128u) == heap_block &&
                     kfree(heap_block) == 0);
        heap_block = 0;
    }
    TEST_REQUIRE(unmapped(SCRATCH_PAGE) && !user_can_unmap_scratch());
    TEST_REQUIRE(paging_vmm_table()[PAGE_ENTRIES - 1u] == 0u);
    TEST_REQUIRE(pmm_free_count() == initial_free);
}

static void verify_partial_rollback(void)
{
    uint32_t *entry = &paging_user_table()[(RO - USER_START) / PAGE_SIZE];

    TEST_REQUIRE(*entry == 0u);
    *entry = 0x200u; /* Occupied software PTE. No physical mapping. */
    TEST_REQUIRE(prepare_pages() == -1);
    TEST_REQUIRE(frames[0] != 0u && frames[1] != 0u && frames[2] == 0u &&
                 frames[3] == 0u && *entry == 0x200u);
    TEST_REQUIRE(pmm_free_count() == initial_free - 3u && unmapped(RO));
    release_pages();
    TEST_REQUIRE(*entry == 0x200u && unmapped(CODE) && unmapped(RW) && unmapped(KPAGE));
    *entry = 0u;
    test_report("PARTIAL ROLLBACK PASS\n");
}

static void cleanup(void)
{
    check_live_pages();
    release_pages();
    test_report("CLEANUP PASS\n");
}

static void prime_released_page(void)
{
    TEST_REQUIRE(user_page_alloc(STACK_TOP, USER_RW) == 0);
    freed_frame = physical(STACK_TOP);
    WORD(STACK_TOP) = CANARY;
    case_number = 16u;
    run_user(entry_ip(case_number), STACK_TOP);
    TEST_REQUIRE(user_page_free(STACK_TOP) == 0 && unmapped(STACK_TOP));
    TEST_REQUIRE(!frame_is_allocated(freed_frame) && !user_owns_frame(freed_frame));
    check_idle_page(STACK_TOP, freed_frame);
    test_report("T11 PRIME AND RELEASE PASS\n");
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
```

### `src/memory/user/user_memory.c`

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

### `src/memory/vmm/vmm.c`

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
