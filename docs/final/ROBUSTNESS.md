# Étudier la conservation des ressources

Une frame physique peut être réservée, libre ou prêtée. Une PTE présente ajoute une référence qui interdit la restitution au pool. Pour vérifier le chemin d’erreur, relever le compteur et les traductions avant de lancer une opération et les comparer après son retour. Un compteur seul ne détecte pas un remplacement de frame étrangère de même coût.

```text
512 cycles × 2 RAM
  kmalloc A / vmalloc B / kmalloc C + kbrk + vbrk + UMM
  remplir B et poser trois sentinelles -> libérer/réutiliser A
  relire B et les voisins -> rendre toutes les ressources -> recompter
```

Le générateur démarre à 42 et utilise une arithmétique uint32_t. Les demandes varient de 1 à 700 octets pour A et de 1 à 12 000 pour B. Une collision supplémentaire au deuxième mapping d’une croissance kmalloc vérifie le retour à l’ancien break. Le contrôle physique teste les entrées invalides et le refus de libérer une frame qui appartient à un groupe encore mappé. Le balayage global contrôle PG, WP et CR3 avant toute allocation. Les tests de fragmentation plus longue et d’épuisement restent dans les suites spécialisées.

Un passage à deux cœurs demanderait une synchronisation inter-CPU et une invalidation TLB distante. Les 512 cycles sont reproductibles et finis. Ils ne constituent pas une preuve générale de correction pour toutes les séquences.

## Lecture du code

Source dans [robust.c](../../src/tests/final/robust.c).

### `check_layout()`

```c
static void check_layout(void)
{
    uint32_t cr0, cr3;
    __asm__ volatile ("mov %%cr0,%0; mov %%cr3,%1" : "=r"(cr0),"=r"(cr3));
    TEST_REQUIRE((cr0 & 0x80010000u) == 0x80010000u && cr3 == paging_directory_phys());
    uint32_t *dir = (void *)(uintptr_t)cr3;
    TEST_REQUIRE(cr3 % PAGE_SIZE == 0 && !frame_is_allocated(cr3));
    for (unsigned i = 0; i < PAGE_ENTRIES; ++i)
    {
        TEST_REQUIRE(i < 3 ? (dir[i] & 7u) == (i == 2 ? 7u : 3u) : dir[i] == 0);
        if (i < 3)
            TEST_REQUIRE(frame_free(dir[i] & 0xfffff000u) != 0);
        uint32_t *identity = (void *)(uintptr_t)(dir[0] & 0xfffff000u);
        TEST_REQUIRE((identity[i] & ~0x60u) == (i * PAGE_SIZE | 3u));
        TEST_REQUIRE(!paging_vmm_table()[i] && !paging_user_table()[i]);
    }
    TEST_REQUIRE(VMALLOC_END == VBRK_START && VBRK_END == HEAP_START &&
                 HEAP_END == SCRATCH_PAGE && SCRATCH_PAGE + PAGE_SIZE == USER_START);
}
```

### `robustness_run()`

```c
void robustness_run(void)
{
    uint32_t seed = 42u;
    TEST_START("GLOBAL PERMISSIONS");
    check_layout();
    TEST_PASS("GLOBAL PERMISSIONS");
    TEST_START("PHYSICAL RUN");
    uint32_t initial = pmm_free_count();
    uint32_t run = phys_alloc(PAGE_SIZE + 31u);
    TEST_REQUIRE(run && !(run % PAGE_SIZE) && phys_size(run) == PAGE_SIZE + 31u);
    TEST_REQUIRE(frame_is_allocated(run + PAGE_SIZE) && initial - pmm_free_count() == 2u);
    TEST_REQUIRE(!phys_size(run + PAGE_SIZE) && phys_free(run + 1u) != 0 &&
                 frame_free(run) != 0 && frame_free(run + PAGE_SIZE) != 0);
    TEST_REQUIRE(vmm_map_page(VMM_START, run + PAGE_SIZE, PAGE_WRITABLE) == 0);
    TEST_REQUIRE(phys_free(run) != 0 && phys_size(run) == PAGE_SIZE + 31u);
    TEST_REQUIRE(vmm_unmap_page(VMM_START) == 0 && phys_free(run) == 0);
    TEST_REQUIRE(phys_free(run) != 0 && !phys_alloc(0u) && !phys_alloc(UINT32_MAX) &&
                 !phys_alloc(PMM_PHYS_LIMIT) && initial == pmm_free_count());
    TEST_PASS("PHYSICAL RUN");
    TEST_START("MIXED ALLOCATORS");
    TEST_REQUIRE(heap_init() == 0);
    uint32_t before = pmm_free_count();
    /* Fail on the second growth page and verify rollback of the first. */
    uint32_t collision = frame_alloc();
    uint32_t initial_break = (uintptr_t)kbrk(0);
    uint32_t mapping;
    TEST_REQUIRE(collision && vmm_map_page(initial_break + PAGE_SIZE, collision, PAGE_WRITABLE) == 0);
    TEST_REQUIRE(!kmalloc(3u * PAGE_SIZE) && (uintptr_t)kbrk(0) == initial_break &&
                 pmm_free_count() == before - 1u && vmm_get_physical(initial_break, &mapping) != 0);
    TEST_REQUIRE(vmm_get_physical(initial_break + PAGE_SIZE, &mapping) == 0 && mapping == collision);
    TEST_REQUIRE(vmm_unmap_page(initial_break + PAGE_SIZE) == 0 && frame_free(collision) == 0);
    for (unsigned cycle = 0; cycle < 512; ++cycle)
    {
        seed = seed * 1664525u + 1013904223u;
        unsigned n = 1u + ((seed >> 8) % 700u);
        unsigned size = 1u + (seed % 12000u);
        uint8_t *a = kmalloc(n), *b = vmalloc(size);
        uint8_t *other = kmalloc(n + 11u);
        uint32_t pa, ignored;
        TEST_REQUIRE(a && b && other && ksize(a) >= n && vsize(b) == size);
        TEST_REQUIRE(!((uintptr_t)a % 8u) && !((uintptr_t)b % PAGE_SIZE));
        TEST_REQUIRE(vbrk(37) == (void *)VBRK_START && kbrk(PAGE_SIZE) != (void *)-1);
        TEST_REQUIRE(user_page_alloc(USER_START, PAGE_USER | PAGE_WRITABLE) == 0);
        TEST_REQUIRE(vmm_get_physical(USER_START, &pa) == 0 && user_owns_frame(pa));
        for (unsigned i = 0; i < size; ++i)
            b[i] = (uint8_t)(seed + i);
        other[n] = 0x51;
        *(volatile uint8_t *)USER_START = 0xab;
        *(volatile uint8_t *)VBRK_START = 0x72;
        TEST_REQUIRE(kfree(a) == 0 && kmalloc(n) == a);
        for (unsigned i = 0; i < size; ++i)
            TEST_REQUIRE(b[i] == (uint8_t)(seed + i));
        TEST_REQUIRE(other[n] == 0x51 && *(volatile uint8_t *)USER_START == 0xab &&
                     *(volatile uint8_t *)VBRK_START == 0x72);
        TEST_REQUIRE(vmm_get_physical((uintptr_t)b, &pa) == 0 && frame_free(pa) != 0);
        TEST_REQUIRE(vfree(b) == 0 && kfree(other) == 0 && kfree(a) == 0);
        TEST_REQUIRE(user_page_free(USER_START) == 0 && vbrk(-37) != (void *)-1 &&
                     kbrk(-(int)PAGE_SIZE) != (void *)-1 && pmm_free_count() == before);
        TEST_REQUIRE(vmm_get_physical(USER_START,&ignored) != 0 &&
                     vmm_get_physical((uintptr_t)b,&ignored) != 0 &&
                     vmm_get_physical(VBRK_START,&ignored) != 0 &&
                     vmm_get_physical(SCRATCH_PAGE,&ignored) != 0 && !user_can_unmap_scratch());
    }
    TEST_PASS("MIXED ALLOCATORS");
    test_exit(0x10);
}
```
