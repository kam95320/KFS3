#include "memory/heap/heap.h"
#include "memory/paging/paging.h"
#include "memory/pmm/pmm.h"
#include "memory/vmm/vmm.h"
#include "tests/common/kernel_test_output.h"

#define PAGES 3u

static const volatile uint8_t *const first_page = (const void *)(uintptr_t)HEAP_START;
static uint8_t saved_page[PAGE_SIZE];
static uint32_t owned[PAGES];
static uint32_t foreign;
static uint32_t free_before;
static int armed;

void heap_test_fatal(const char *message)
{
    static const char expected[] = "HEAP: inconsistent mapping";
    uint32_t phys;

    TEST_REQUIRE(armed);
    for (size_t i = 0; i < sizeof(expected); ++i)
        TEST_REQUIRE(message[i] == expected[i]);
    TEST_REQUIRE((uintptr_t)kbrk(0) == HEAP_START + PAGES * PAGE_SIZE &&
                 pmm_free_count() == free_before && frame_is_allocated(foreign));
    for (uint32_t i = 0; i < PAGES; ++i)
    {
        TEST_REQUIRE(frame_is_allocated(owned[i]));
        TEST_REQUIRE(vmm_get_physical(HEAP_START + i * PAGE_SIZE, &phys) == 0 &&
                     phys == (i == 1u ? foreign : owned[i]));
    }
    for (uint32_t i = 0; i < PAGE_SIZE; ++i)
        TEST_REQUIRE(first_page[i] == saved_page[i]);

    test_report("EXPECTED HEAP FATAL: inconsistent mapping\n");
    TEST_PASS("FOREIGN HEAP FRAME");
    test_exit(0x12);
}

void brk_test_run(void)
{
    TEST_START("FOREIGN HEAP FRAME");
    TEST_REQUIRE(heap_init() == 0);
    TEST_REQUIRE((uintptr_t)kbrk((PAGES - 1u) * PAGE_SIZE) == HEAP_START + PAGE_SIZE);
    for (uint32_t i = 0; i < PAGES; ++i)
        TEST_REQUIRE(vmm_get_physical(HEAP_START + i * PAGE_SIZE, &owned[i]) == 0);
    for (uint32_t i = 0; i < PAGE_SIZE; ++i)
        saved_page[i] = first_page[i];

    foreign = frame_alloc();
    TEST_REQUIRE(foreign != 0u);
    TEST_REQUIRE(vmm_unmap_page(HEAP_START + PAGE_SIZE) == 0 &&
                 vmm_map_page(HEAP_START + PAGE_SIZE, foreign, PAGE_WRITABLE) == 0);
    free_before = pmm_free_count();
    armed = 1;
    kbrk(-(int32_t)((PAGES - 1u) * PAGE_SIZE));
    TEST_REQUIRE(0 && "foreign mapping did not halt the heap");
}
