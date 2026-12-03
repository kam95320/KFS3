#include "memory/heap/heap.h"
#include "heap_test_output.h"
#include "memory/paging/paging.h"
#include "memory/pmm/pmm.h"
#include "memory/vmm/vmm.h"

#define STRESS_BLOCK_SIZE 1024u
#define STRESS_MAX_ALLOCATIONS ((HEAP_END - HEAP_START) / STRESS_BLOCK_SIZE)

/* Ne pas utiliser le heap pour stocker les ressources des tests. */
static uint8_t *allocations[STRESS_MAX_ALLOCATIONS];
static uint32_t reserved_frames[PMM_FRAME_COUNT];

#define REQUIRE(condition, message) do { \
    if (!(condition)) { \
        heap_test_report(__func__); \
        heap_test_report(": " message " FAIL\n"); \
        return -1; \
    } \
} while (0)

static uint32_t mapped_end(void)
{
    uint32_t end = HEAP_START;
    uint32_t phys;

    while (end < HEAP_END && vmm_get_physical(end, &phys) == 0)
        end += PAGE_SIZE;
    return end;
}

static void fill(uint8_t *ptr, size_t size, uint32_t seed)
{
    for (size_t i = 0; i < size; ++i)
        ptr[i] = (uint8_t)((seed >> (8u * (i % 4u))) ^ i);
}

static int intact(const uint8_t *ptr, size_t size, uint32_t seed)
{
    for (size_t i = 0; i < size; ++i)
        if (ptr[i] != (uint8_t)((seed >> (8u * (i % 4u))) ^ i))
            return 0;
    return 1;
}

static int test_fragmentation(void)
{
    uint32_t before = pmm_free_count();
    uint8_t *a = kmalloc(256u);
    uint8_t *b = kmalloc(320u);
    uint8_t *c = kmalloc(257u);
    uint8_t *d;

    REQUIRE(a && b && c, "allocations");
    fill(a, 256u, 0xAAu);
    fill(c, 257u, 0xCCu);

    REQUIRE(kfree(b) == 0, "free middle");
    REQUIRE(kfree(b) != 0, "double free");
    REQUIRE(kfree(a + 8u) != 0, "aligned interior pointer");
    REQUIRE(kfree((void *)(uintptr_t)HEAP_END) != 0, "out of bounds");
    d = kmalloc(128u);
    REQUIRE(d == b, "reuse middle");
    fill(d, 128u, 0xDDu);
    REQUIRE(intact(a, 256u, 0xAAu) && intact(c, 257u, 0xCCu), "neighbors after reuse");

    REQUIRE(kfree(a) == 0 && kfree(c) == 0, "free neighbors");
    REQUIRE(intact(d, 128u, 0xDDu), "live block after neighboring frees");
    REQUIRE(kfree(d) == 0 && kfree(d) != 0, "free and reject merged pointer");
    REQUIRE(pmm_free_count() == before, "frame count");
    return 0;
}

static int test_mapping_failure(void)
{
    uint32_t end = mapped_end();
    uint32_t phys;
    uint32_t mapped;
    uint32_t before = pmm_free_count();
    int result;

    REQUIRE(end < HEAP_END && before >= 2u, "test setup");
    phys = frame_alloc();
    REQUIRE(phys != 0u, "reserve collision frame");
    if (vmm_map_page(end, phys, PAGE_WRITABLE) != 0)
    {
        frame_free(phys);
        REQUIRE(0, "install collision mapping");
    }

    result = kmalloc(end - HEAP_START) == NULL &&
        pmm_free_count() == before - 1u &&
        vmm_get_physical(end, &mapped) == 0 && mapped == phys;
    REQUIRE(vmm_unmap_page(end) == 0 && frame_free(phys) == 0, "remove collision mapping");
    REQUIRE(result, "failed growth must preserve mapping and release its frame");
    REQUIRE(pmm_free_count() == before, "frame count after collision");
    return 0;
}

static int test_exhaustion(int physical)
{
    uint32_t start_end = mapped_end();
    uint32_t before = pmm_free_count();
    uint32_t end;
    uint32_t remaining;
    uint32_t count = 0u;
    uint32_t phys;
    uintptr_t previous_end = HEAP_START;

    while (count < STRESS_MAX_ALLOCATIONS)
    {
        uint8_t *ptr = kmalloc(STRESS_BLOCK_SIZE);
        uintptr_t addr = (uintptr_t)ptr;
        size_t size;

        if (!ptr)
            break;

        size = ksize(ptr);
        REQUIRE(addr >= HEAP_START && addr < HEAP_END && addr % 8u == 0u &&
                size >= STRESS_BLOCK_SIZE && size <= HEAP_END - addr, "allocation metadata");
        /* First fit avec des demandes identiques parcourt le heap en ordre. */
        REQUIRE(addr >= previous_end, "overlapping or unordered allocations");
        previous_end = addr + size;
        fill(ptr, STRESS_BLOCK_SIZE, count);
        allocations[count++] = ptr;
    }

    REQUIRE(count > 0u && count < STRESS_MAX_ALLOCATIONS, "allocation count");
    end = mapped_end();
    remaining = pmm_free_count();
    REQUIRE(end > start_end && remaining <= before &&
            before - remaining == (end - start_end) / PAGE_SIZE, "frame accounting");

    if (physical)
    {
        REQUIRE(remaining == 0u && frame_alloc() == 0u,
                "physical limit");
        for (uint32_t page = end; page < HEAP_END; page += PAGE_SIZE)
            REQUIRE(vmm_get_physical(page, &phys) != 0, "mapping above physical limit");
    }
    else
    {
        REQUIRE(end == HEAP_END && remaining > 0u, "virtual limit with free frames");
    }

    REQUIRE(kmalloc(STRESS_BLOCK_SIZE) == NULL && pmm_free_count() == remaining &&
            mapped_end() == end, "retry after saturation");
    REQUIRE((uintptr_t)allocations[count - 1u] >= HEAP_START + PAGE_SIZE,
            "allocation beyond first page");
    REQUIRE(kfree(allocations[count - 1u] + 8u) != 0, "interior pointer beyond first page");

    for (uint32_t i = 0; i < count; ++i)
        REQUIRE(intact(allocations[i], STRESS_BLOCK_SIZE, i), "data after saturation");

    for (uint32_t i = 0; i < count; ++i)
    {
        REQUIRE(intact(allocations[i], STRESS_BLOCK_SIZE, i), "live data after earlier frees");
        REQUIRE(kfree(allocations[i]) == 0, "free after saturation");
        REQUIRE(ksize(allocations[i]) == 0u && kfree(allocations[i]) != 0, "freed block");
    }
    REQUIRE(pmm_free_count() == remaining, "free must retain mapped frames");
    return 0;
}

static int test_recovery(void)
{
    uint32_t before = pmm_free_count();
    uint32_t end = mapped_end();
    uint8_t *first = kmalloc(1u);
    size_t size;
    uint8_t *ptr;

    REQUIRE(first && (uintptr_t)first < HEAP_START + PAGE_SIZE, "first free block");
    size = end - (uintptr_t)first;
    REQUIRE(size > PAGE_SIZE && kfree(first) == 0, "recovery setup");

    /* Tout le segment mappe doit former un seul bloc libre. */
    ptr = kmalloc(size);
    REQUIRE(ptr == first && ksize(ptr) == size, "coalesce entire mapped heap");
    fill(ptr, size, 0x12345678u);
    REQUIRE(intact(ptr, size, 0x12345678u), "multi-page data");
    REQUIRE(kfree(ptr) == 0, "free coalesced allocation");
    REQUIRE(pmm_free_count() == before && mapped_end() == end, "recovery without growth");
    return 0;
}

static int test_physical_exhaustion(void)
{
    uint32_t before = pmm_free_count();
    uint32_t start_end = mapped_end();
    uint32_t count = 0u;
    int result;

    REQUIRE(before > 2u, "physical test setup");
    while (pmm_free_count() > 2u)
    {
        uint32_t phys = frame_alloc();

        if (!phys)
            break;
        reserved_frames[count++] = phys;
    }

    result = pmm_free_count() == 2u && test_exhaustion(1) == 0 &&
        test_recovery() == 0;
    while (count > 0u)
    {
        if (frame_free(reserved_frames[--count]) != 0)
            result = 0;
    }
    REQUIRE(result, "physical exhaustion or frame restoration");
    REQUIRE(mapped_end() == start_end + 2u * PAGE_SIZE &&
            pmm_free_count() == before - 2u, "reserved frame accounting");
    return 0;
}

int heap_test_stress(void)
{
    REQUIRE(heap_is_ready(), "heap initialization");
    heap_test_report("FRAGMENTATION START\n");
    if (test_fragmentation() != 0)
        return -1;
    heap_test_report("FRAGMENTATION PASS\n");

    heap_test_report("MAPPING FAILURE START\n");
    if (test_mapping_failure() != 0)
        return -1;
    heap_test_report("MAPPING FAILURE PASS\n");

    heap_test_report("PHYSICAL EXHAUSTION START\n");
    if (test_physical_exhaustion() != 0)
        return -1;
    heap_test_report("PHYSICAL EXHAUSTION PASS\n");

    heap_test_report("SATURATION START\n");
    /* Sur une machine pauvre en RAM, la limite physique peut arriver avant. */
    if (pmm_free_count() <= (HEAP_END - mapped_end()) / PAGE_SIZE)
    {
        if (test_exhaustion(1) != 0)
            return -1;
        heap_test_report("PHYSICAL LIMIT PASS\n");
    }
    else
    {
        if (test_exhaustion(0) != 0)
            return -1;
        heap_test_report("VIRTUAL EXHAUSTION PASS\n");
    }

    heap_test_report("RECOVERY START\n");
    if (test_recovery() != 0)
        return -1;
    heap_test_report("RECOVERY PASS\n");
    return 0;
}
