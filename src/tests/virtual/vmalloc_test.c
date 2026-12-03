#include "memory/virtual/vmalloc.h"
#include "memory/heap/heap.h"
#include "memory/paging/paging.h"
#include "memory/pmm/pmm.h"
#include "memory/vmm/vmm.h"

static uint32_t reserved_frames[PMM_FRAME_COUNT];

static void out(uint16_t port, uint8_t value)
{
    __asm__ volatile ("outb %0, %1" :: "a"(value), "Nd"(port));
}

static void report(const char *message)
{
    while (*message)
        out(0xe9, (uint8_t)*message++);
}

static void finish(uint8_t status) __attribute__((noreturn));

static void finish(uint8_t status)
{
    out(0xf4, status);
    for (;;)
        __asm__ volatile ("cli; hlt" ::: "memory");
}

void vmalloc_test_boot_failure(void)
{
    report("VMALLOC BOOT FAIL\n");
    finish(0x11);
}

#define CHECK(name, condition)                         \
    do {                                               \
        report(name " START\n");                       \
        if (!(condition)) {                            \
            report(name " FAIL\n");                    \
            finish(0x11);                              \
        }                                              \
        report(name " PASS\n");                        \
    } while (0)

static uint32_t *pte(uint32_t virt)
{
    return &paging_vmm_table()[(virt >> 12) & (PAGE_ENTRIES - 1u)];
}

static int empty_range(uint32_t start, uint32_t count)
{
    for (uint32_t i = 0u; i < count; ++i)
    {
        uint32_t virt = start + i * PAGE_SIZE;
        void *ptr = (void *)(uintptr_t)virt;

        if (*pte(virt) != 0u || vsize(ptr) != 0u || vfree(ptr) == 0)
            return 0;
    }
    return 1;
}

static int allocate_and_release(uint32_t start, size_t size)
{
    uint32_t before = pmm_free_count();
    void *ptr = vmalloc(size);
    uint32_t count = (size + PAGE_SIZE - 1u) / PAGE_SIZE;

    return (uintptr_t)ptr == start && vsize(ptr) == size
        && pmm_free_count() == before - count && vfree(ptr) == 0
        && empty_range(start, count) && pmm_free_count() == before;
}

static int mapping_failure(void)
{
    uint32_t *entry = pte(VMALLOC_START + 2u * PAGE_SIZE);
    uint32_t before = pmm_free_count();
    void *result;

    if (!empty_range(VMALLOC_START, 3u) || before < 3u)
        return 0;

    /* VMM rejects a nonzero entry even when PAGE_PRESENT is clear. */
    *entry = PAGE_WRITABLE;
    result = vmalloc(3u * PAGE_SIZE);
    if (result != NULL || *entry != PAGE_WRITABLE
        || !empty_range(VMALLOC_START, 2u) || pmm_free_count() != before)
        return 0;
    *entry = 0u;
    return empty_range(VMALLOC_START, 3u)
        && allocate_and_release(VMALLOC_START, 3u * PAGE_SIZE);
}

static int virtual_exhaustion(void)
{
    uint32_t before = pmm_free_count();
    uint32_t end_entry = *pte(VMALLOC_END);
    uint32_t pages = (VMALLOC_END - VMALLOC_START) / PAGE_SIZE;
    uint32_t virt;

    if (before <= pages)
        return 0;

    for (virt = VMALLOC_START; virt < VMALLOC_END; virt += PAGE_SIZE)
        if ((uintptr_t)vmalloc(PAGE_SIZE) != virt)
            return 0;

    if (pmm_free_count() != before - pages
        || vmalloc(PAGE_SIZE) != NULL
        || pmm_free_count() != before - pages
        || *pte(VMALLOC_END) != end_entry)
        return 0;

    for (virt = VMALLOC_START; virt < VMALLOC_END; virt += PAGE_SIZE)
        if (vfree((void *)(uintptr_t)virt) != 0)
            return 0;

    return pmm_free_count() == before && empty_range(VMALLOC_START, pages)
        && allocate_and_release(VMALLOC_START, VMALLOC_END - VMALLOC_START)
        && *pte(VMALLOC_END) == end_entry;
}

static int physical_exhaustion(void)
{
    uint32_t before = pmm_free_count();
    uint32_t count;
    if (before < 3u || before > PMM_FRAME_COUNT || *pte(VMALLOC_START) != 0u)
        return 0;

    for (count = 0; count < before; ++count)
    {
        reserved_frames[count] = frame_alloc();
        if (reserved_frames[count] == 0u)
            return 0;
    }

    if (pmm_free_count() != 0u || vmalloc(PAGE_SIZE) != NULL
        || pmm_free_count() != 0u || *pte(VMALLOC_START) != 0u)
        return 0;

    for (uint32_t i = 0u; i < 2u; ++i)
        if (frame_free(reserved_frames[--count]) != 0)
            return 0;

    if (pmm_free_count() != 2u || vmalloc(3u * PAGE_SIZE) != NULL
        || pmm_free_count() != 2u || !empty_range(VMALLOC_START, 3u)
        || !allocate_and_release(VMALLOC_START, 2u * PAGE_SIZE))
        return 0;

    while (count != 0u)
        if (frame_free(reserved_frames[--count]) != 0)
            return 0;

    return pmm_free_count() == before;
}

static int multipage(void)
{
    static const size_t sizes[] = {1u, 1500u, 4096u, 4097u, 8192u, 10000u};
    enum { BLOCKS = sizeof(sizes) / sizeof(sizes[0]) };
    volatile uint8_t *blocks[BLOCKS];
    uint32_t start = VMALLOC_START;
    uint32_t before = pmm_free_count();
    uint32_t physical[(VMALLOC_END - VMALLOC_START) / PAGE_SIZE];
    uint32_t used = 0u;

    for (uint32_t i = 0u; i < BLOCKS; ++i)
    {
        blocks[i] = vmalloc(sizes[i]);
        if ((uintptr_t)blocks[i] != start || vsize((const void *)blocks[i]) != sizes[i])
            return 0;

        for (size_t offset = 0u; offset < sizes[i]; offset += PAGE_SIZE)
        {
            uint32_t phys;
            size_t last = offset + PAGE_SIZE - 1u;

            if (last >= sizes[i])
                last = sizes[i] - 1u;
            if (vmm_get_physical(start, &phys) != 0
                || (*pte(start) & (PAGE_PRESENT | PAGE_WRITABLE))
                    != (PAGE_PRESENT | PAGE_WRITABLE))
                return 0;
            for (uint32_t j = 0u; j < used; ++j)
                if (physical[j] == phys)
                    return 0;
            physical[used++] = phys;
            blocks[i][offset] = (uint8_t)(i + 1u);
            blocks[i][last] = (uint8_t)(i + 1u);
            start += PAGE_SIZE;
        }
    }

    if (pmm_free_count() != before - used)
        return 0;

    /* Garder les blocs precedents actifs pendant les liberations. */
    for (uint32_t i = BLOCKS; i-- != 0u;)
    {
        uint32_t count = (sizes[i] + PAGE_SIZE - 1u) / PAGE_SIZE;

        for (size_t offset = 0u; offset < sizes[i]; offset += PAGE_SIZE)
            if (blocks[i][offset] != i + 1u)
                return 0;
        for (size_t offset = PAGE_SIZE - 1u; offset < sizes[i]; offset += PAGE_SIZE)
            if (blocks[i][offset] != i + 1u)
                return 0;
        if (blocks[i][sizes[i] - 1u] != i + 1u
            || vfree((void *)blocks[i]) != 0
            || !empty_range((uintptr_t)blocks[i], count))
            return 0;
        for (uint32_t j = used - count; j < used; ++j)
            if (frame_is_allocated(physical[j]))
                return 0;
        used -= count;
        if (pmm_free_count() != before - used)
            return 0;
    }
    return 1;
}

static int noncontiguous_frames(void)
{
    uint32_t before = pmm_free_count();
    uint32_t first = frame_alloc();
    uint32_t gap = frame_alloc();
    uint32_t last = frame_alloc();
    uint32_t phys;
    volatile uint8_t *ptr;

    if (first == 0u || gap == 0u || last == 0u
        || last - first <= PAGE_SIZE
        || frame_free(first) != 0 || frame_free(last) != 0)
        return 0;

    ptr = vmalloc(PAGE_SIZE + 1u);
    if ((uintptr_t)ptr != VMALLOC_START
        || vmm_get_physical(VMALLOC_START, &phys) != 0 || phys != first
        || vmm_get_physical(VMALLOC_START + PAGE_SIZE, &phys) != 0 || phys != last)
        return 0;
    ptr[PAGE_SIZE - 1u] = 0x5au;
    ptr[PAGE_SIZE] = 0xa5u;
    return ptr[PAGE_SIZE - 1u] == 0x5au && ptr[PAGE_SIZE] == 0xa5u
        && vfree((void *)ptr) == 0 && frame_is_allocated(gap)
        && !frame_is_allocated(first) && !frame_is_allocated(last)
        && frame_free(gap) == 0 && pmm_free_count() == before;
}

static int invalid_pointers(void)
{
    uint32_t before = pmm_free_count();
    uint32_t external = VMALLOC_START + 2u * PAGE_SIZE;
    uint32_t phys = frame_alloc();
    uint32_t mapped;
    void *block;
    const uintptr_t invalid[] = {
        0u, VMALLOC_START - PAGE_SIZE, VMALLOC_END, VMALLOC_START + 1u,
        VMALLOC_START + PAGE_SIZE, external
    };

    if (phys == 0u || vmm_map_page(external, phys, PAGE_WRITABLE) != 0)
        return 0;
    block = vmalloc(PAGE_SIZE + 1u);
    if ((uintptr_t)block != VMALLOC_START)
        return 0;
    for (uint32_t i = 0u; i < sizeof(invalid) / sizeof(invalid[0]); ++i)
    {
        void *ptr = (void *)invalid[i];

        if (vsize(ptr) != 0u || vfree(ptr) == 0)
            return 0;
    }
    return vsize(block) == PAGE_SIZE + 1u && pmm_free_count() == before - 3u
        && allocate_and_release(external + PAGE_SIZE, 1u)
        && vfree(block) == 0 && empty_range(VMALLOC_START, 2u)
        && vmm_get_physical(external, &mapped) == 0 && mapped == phys
        && vmm_unmap_page(external) == 0 && frame_free(phys) == 0
        && empty_range(external, 1u) && pmm_free_count() == before;
}

static int fragmentation(void)
{
    uint32_t before = pmm_free_count();

    for (uint32_t iteration = 0u; iteration < 4u; ++iteration)
    {
        void *first = vmalloc(1u);
        volatile uint8_t *middle = vmalloc(1500u);
        void *third = vmalloc(PAGE_SIZE);
        size_t tail_size = VMALLOC_END - VMALLOC_START - 3u * PAGE_SIZE;
        void *tail = vmalloc(tail_size);

        if ((uintptr_t)first != VMALLOC_START
            || (uintptr_t)middle != VMALLOC_START + PAGE_SIZE
            || (uintptr_t)third != VMALLOC_START + 2u * PAGE_SIZE
            || (uintptr_t)tail != VMALLOC_START + 3u * PAGE_SIZE)
            return 0;
        middle[1499] = 0x39u;
        if (vfree(third) != 0 || vfree(first) != 0
            || vmalloc(2u * PAGE_SIZE) != NULL
            || pmm_free_count() != before - tail_size / PAGE_SIZE - 1u
            || !allocate_and_release(VMALLOC_START, 1u)
            || middle[1499] != 0x39u || vsize((const void *)middle) != 1500u
            || vsize(tail) != tail_size || vfree((void *)middle) != 0
            || !allocate_and_release(VMALLOC_START, 3u * PAGE_SIZE)
            || vfree(tail) != 0 || pmm_free_count() != before)
            return 0;
    }
    return empty_range(VMALLOC_START, (VMALLOC_END - VMALLOC_START) / PAGE_SIZE);
}

void vmalloc_test_run(void)
{
    volatile uint8_t *heap = kmalloc(32u);
    volatile uint8_t *first;
    volatile uint8_t *second;
    uint32_t before;
    uint32_t first_virt;
    uint32_t second_virt;
    uint32_t first_phys;
    uint32_t second_phys;
    uint32_t tail_phys;
    uint32_t heap_phys;
    uint32_t current_heap_phys;
    size_t heap_size;

    report("VMALLOC BEGIN\n");
    CHECK("HEAP SETUP", heap != NULL
          && vmm_get_physical((uintptr_t)heap, &heap_phys) == 0);
    heap_size = ksize((const void *)heap);
    for (unsigned int i = 0; i < 32u; ++i)
        heap[i] = (uint8_t)(0x40u + i);
    before = pmm_free_count();

    CHECK("FULL PAGE", (first = vmalloc(PAGE_SIZE)) != NULL);
    first_virt = (uintptr_t)first;
    CHECK("PMM COUNT", before > 0u && pmm_free_count() == before - 1u);
    CHECK("SMALL ALLOCATION", (second = vmalloc(1u)) != NULL);
    second_virt = (uintptr_t)second;
    CHECK("ALIGNMENT", first_virt % PAGE_SIZE == 0u && second_virt % PAGE_SIZE == 0u);
    CHECK("BOUNDS", first_virt >= VMALLOC_START && first_virt <= VMALLOC_END - PAGE_SIZE
          && second_virt >= VMALLOC_START && second_virt <= VMALLOC_END - PAGE_SIZE);
    CHECK("PAGE TABLE", vmm_get_physical(first_virt, &first_phys) == 0
          && vmm_get_physical(second_virt, &second_phys) == 0
          && vmm_get_physical(first_virt + PAGE_SIZE - 1u, &tail_phys) == 0
          && tail_phys == first_phys + PAGE_SIZE - 1u
          && (*pte(first_virt) & ~(PAGE_SIZE - 1u)) == first_phys
          && (*pte(first_virt) & (PAGE_PRESENT | PAGE_WRITABLE))
             == (PAGE_PRESENT | PAGE_WRITABLE));
    CHECK("SUCCESSIVE ALLOCATIONS", first_virt != second_virt && first_phys != second_phys
          && before >= 2u && pmm_free_count() == before - 2u);
    report("PAGE ACCESS START\n");
    first[0] = 0xa5;
    first[PAGE_SIZE - 1u] = 0x5a;
    second[0] = 0x3c;
    if (first[0] != 0xa5 || first[PAGE_SIZE - 1u] != 0x5a || second[0] != 0x3c)
    {
        report("PAGE ACCESS FAIL\n");
        finish(0x11);
    }
    report("PAGE ACCESS PASS\n");

    CHECK("CLEANUP", vfree((void *)first) == 0 && vfree((void *)second) == 0
          && empty_range(first_virt, 2u)
          && pmm_free_count() == before);
    CHECK("ZERO SIZE", vmalloc(0u) == NULL && pmm_free_count() == before
          && *pte(VMALLOC_START) == 0u);
    CHECK("OVERSIZE", vmalloc(VMALLOC_END - VMALLOC_START + 1u) == NULL
          && vmalloc(SIZE_MAX) == NULL
          && pmm_free_count() == before && *pte(VMALLOC_START) == 0u);
    CHECK("MULTIPAGE", multipage());
    CHECK("NONCONTIGUOUS FRAMES", noncontiguous_frames());
    CHECK("INVALID POINTERS", invalid_pointers());
    CHECK("FRAGMENTATION", fragmentation());
    CHECK("MAPPING FAILURE", mapping_failure());
    CHECK("VIRTUAL EXHAUSTION", virtual_exhaustion());
    CHECK("PHYSICAL EXHAUSTION", physical_exhaustion());

    unsigned int intact = 1u;
    for (unsigned int i = 0; i < 32u; ++i)
        intact &= heap[i] == (uint8_t)(0x40u + i);
    CHECK("HEAP INTEGRITY", intact && heap_size >= 32u
          && ksize((const void *)heap) == heap_size
          && vmm_get_physical((uintptr_t)heap, &current_heap_phys) == 0
          && current_heap_phys == heap_phys && kfree((void *)heap) == 0
          && pmm_free_count() == before);
    report("VMALLOC END\n");
    finish(0x10);
}
