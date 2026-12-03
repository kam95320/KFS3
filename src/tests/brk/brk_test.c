#include "memory/heap/heap.h"
#include "tests/common/kernel_test_output.h"
#include "memory/paging/paging.h"
#include "memory/pmm/pmm.h"
#include "memory/virtual/vmalloc.h"
#include "memory/vmm/vmm.h"

#define BRK_ERROR ((void *)-1)
#define AT(address) ((void *)(uintptr_t)(address))

static uint32_t reserved[PMM_FRAME_COUNT];

static int unmapped(uint32_t address)
{
    uint32_t phys;

    return vmm_get_physical(address, &phys) != 0;
}

static void test_rollback(void *(*adjust)(int32_t), uint32_t next)
{
    uint32_t before = pmm_free_count();
    uint32_t foreign = frame_alloc();
    uint32_t translated;
    uint32_t count = 0u;

    TEST_START("MAPPING ROLLBACK");
    TEST_REQUIRE(foreign != 0u);
    TEST_REQUIRE(vmm_map_page(next + 2u * PAGE_SIZE, foreign, PAGE_WRITABLE) == 0);
    volatile uint32_t *marker = AT(next + 2u * PAGE_SIZE);
    *marker = 0xabc123u;
    TEST_REQUIRE(adjust(3u * PAGE_SIZE) == BRK_ERROR);
    TEST_REQUIRE(adjust(0) == AT(next) && pmm_free_count() == before - 1u);
    TEST_REQUIRE(unmapped(next) && unmapped(next + PAGE_SIZE));
    TEST_REQUIRE(vmm_get_physical(next + 2u * PAGE_SIZE, &translated) == 0 &&
                 translated == foreign && frame_is_allocated(foreign));
    TEST_REQUIRE(*marker == 0xabc123u);
    TEST_REQUIRE(vmm_unmap_page(next + 2u * PAGE_SIZE) == 0 && frame_free(foreign) == 0);
    TEST_REQUIRE(pmm_free_count() == before);
    TEST_PASS("MAPPING ROLLBACK");

    TEST_START("PHYSICAL ROLLBACK");
    TEST_REQUIRE(before > 2u && before <= PMM_FRAME_COUNT);
    while (pmm_free_count() > 2u)
    {
        reserved[count] = frame_alloc();
        TEST_REQUIRE(reserved[count++] != 0u);
    }
    TEST_REQUIRE(adjust(3u * PAGE_SIZE) == BRK_ERROR);
    TEST_REQUIRE(adjust(0) == AT(next) && pmm_free_count() == 2u);
    TEST_REQUIRE(unmapped(next) && unmapped(next + PAGE_SIZE) &&
                 unmapped(next + 2u * PAGE_SIZE));

    TEST_START("PHYSICAL EXHAUSTION");
    reserved[count++] = frame_alloc();
    reserved[count++] = frame_alloc();
    TEST_REQUIRE(reserved[count - 2u] != 0u && reserved[count - 1u] != 0u);
    TEST_REQUIRE(frame_alloc() == 0u && adjust(PAGE_SIZE) == BRK_ERROR);
    TEST_REQUIRE(adjust(0) == AT(next) && unmapped(next) && pmm_free_count() == 0u);
    while (count != 0u)
        TEST_REQUIRE(frame_free(reserved[--count]) == 0);
    TEST_REQUIRE(pmm_free_count() == before);
    TEST_PASS("PHYSICAL EXHAUSTION");
    TEST_PASS("PHYSICAL ROLLBACK");
}

#ifdef VBRK_TEST
void brk_test_run(void)
{
    uint32_t before = pmm_free_count();
    uint32_t phys[4];
    volatile uint8_t *data = AT(VBRK_START);
    const int32_t capacity = VBRK_END - VBRK_START;

    TEST_START("INITIAL BREAK");
    TEST_REQUIRE(vbrk(0) == AT(VBRK_START) && unmapped(VBRK_START));
    TEST_PASS("INITIAL BREAK");

    TEST_START("SUBPAGE GROWTH");
    TEST_REQUIRE(vbrk(17) == AT(VBRK_START) && vbrk(0) == AT(VBRK_START + 17u));
    TEST_REQUIRE(pmm_free_count() == before - 1u);
    TEST_REQUIRE(vbrk(19) == AT(VBRK_START + 17u) &&
                 vbrk(0) == AT(VBRK_START + 36u) && pmm_free_count() == before - 1u);
    TEST_PASS("SUBPAGE GROWTH");

    TEST_START("PAGE GROWTH");
    TEST_REQUIRE(vbrk(PAGE_SIZE) == AT(VBRK_START + 36u));
    TEST_REQUIRE(vbrk(0) == AT(VBRK_START + PAGE_SIZE + 36u) &&
                 pmm_free_count() == before - 2u);
    TEST_PASS("PAGE GROWTH");

    TEST_START("MULTIPAGE ACCESS");
    TEST_REQUIRE(vbrk(2u * PAGE_SIZE) == AT(VBRK_START + PAGE_SIZE + 36u));
    TEST_REQUIRE(vbrk(0) == AT(VBRK_START + 3u * PAGE_SIZE + 36u) &&
                 pmm_free_count() == before - 4u);
    for (uint32_t i = 0; i < 4u; ++i)
    {
        TEST_REQUIRE(vmm_get_physical(VBRK_START + i * PAGE_SIZE, &phys[i]) == 0 &&
                     frame_is_allocated(phys[i]));
        data[i * PAGE_SIZE] = (uint8_t)(i + 11u);
    }
    for (uint32_t i = 0; i < 4u; ++i)
        TEST_REQUIRE(data[i * PAGE_SIZE] == i + 11u);
    TEST_PASS("MULTIPAGE ACCESS");

    TEST_START("SUBPAGE SHRINK");
    TEST_REQUIRE(vbrk(-35) == AT(VBRK_START + 3u * PAGE_SIZE + 36u));
    TEST_REQUIRE(vbrk(0) == AT(VBRK_START + 3u * PAGE_SIZE + 1u) &&
                 pmm_free_count() == before - 4u && data[3u * PAGE_SIZE] == 14u);
    TEST_PASS("SUBPAGE SHRINK");

    TEST_START("MULTIPAGE SHRINK");
    TEST_REQUIRE(vbrk(-(int32_t)(3u * PAGE_SIZE)) == AT(VBRK_START + 3u * PAGE_SIZE + 1u));
    TEST_REQUIRE(vbrk(0) == AT(VBRK_START + 1u) &&
                 pmm_free_count() == before - 1u && data[0] == 11u);
    for (uint32_t i = 1; i < 4u; ++i)
        TEST_REQUIRE(unmapped(VBRK_START + i * PAGE_SIZE) && !frame_is_allocated(phys[i]));
    TEST_REQUIRE(vbrk(-1) == AT(VBRK_START + 1u) && vbrk(0) == AT(VBRK_START));
    TEST_REQUIRE(unmapped(VBRK_START) && !frame_is_allocated(phys[0]) &&
                 pmm_free_count() == before);
    TEST_PASS("MULTIPAGE SHRINK");

    TEST_START("BOUNDS");
    TEST_REQUIRE(vbrk(-1) == BRK_ERROR && vbrk(INT32_MIN) == BRK_ERROR &&
                 vbrk(INT32_MAX) == BRK_ERROR && vbrk(capacity + 1) == BRK_ERROR);
    TEST_REQUIRE(vbrk(0) == AT(VBRK_START) && pmm_free_count() == before);
    TEST_REQUIRE(vbrk(capacity) == AT(VBRK_START) && vbrk(0) == AT(VBRK_END));
    TEST_REQUIRE(vbrk(1) == BRK_ERROR && vbrk(0) == AT(VBRK_END) && unmapped(VBRK_END));
    TEST_REQUIRE(pmm_free_count() == before - (uint32_t)capacity / PAGE_SIZE);
    TEST_REQUIRE(vbrk(-capacity) == AT(VBRK_END) && vbrk(0) == AT(VBRK_START) &&
                 pmm_free_count() == before);
    TEST_PASS("BOUNDS");

    TEST_START("ROLLBACK PRESERVATION");
    TEST_REQUIRE(vbrk(PAGE_SIZE) == AT(VBRK_START));
    data[0] = 0x7bu;
    test_rollback(vbrk, VBRK_START + PAGE_SIZE);
    TEST_REQUIRE(data[0] == 0x7bu && vbrk(PAGE_SIZE) == AT(VBRK_START + PAGE_SIZE));
    TEST_REQUIRE(vbrk(-(int32_t)(2u * PAGE_SIZE)) == AT(VBRK_START + 2u * PAGE_SIZE));
    TEST_REQUIRE(vbrk(0) == AT(VBRK_START) && pmm_free_count() == before);
    for (uint32_t addr = VBRK_START; addr < VBRK_END; addr += PAGE_SIZE)
        TEST_REQUIRE(unmapped(addr));
    TEST_PASS("ROLLBACK PRESERVATION");
    test_exit(0x10);
}
#else
#define FIRST_BREAK (HEAP_START + PAGE_SIZE)
#define SNAPSHOT_PAGES 5u

static void expect_rejected(int32_t increment)
{
    const volatile uint8_t *heap = AT(HEAP_START);
    uint32_t phys[SNAPSHOT_PAGES];
    uint32_t end = (uintptr_t)kbrk(0);
    uint32_t original_free = pmm_free_count();
    uint32_t length = end - HEAP_START;
    uint8_t *bytes = vmalloc(length);
    uint32_t before = pmm_free_count();
    uint32_t actual;

    TEST_REQUIRE(bytes != NULL && length <= SNAPSHOT_PAGES * PAGE_SIZE && unmapped(end));
    for (uint32_t i = 0; i < length / PAGE_SIZE; ++i)
        TEST_REQUIRE(vmm_get_physical(HEAP_START + i * PAGE_SIZE, &phys[i]) == 0 &&
                     frame_is_allocated(phys[i]));
    for (uint32_t i = 0; i < length; ++i)
        bytes[i] = heap[i];

    TEST_REQUIRE(kbrk(increment) == BRK_ERROR);
    TEST_REQUIRE(kbrk(0) == AT(end) && pmm_free_count() == before && unmapped(end));
    for (uint32_t i = 0; i < length / PAGE_SIZE; ++i)
        TEST_REQUIRE(vmm_get_physical(HEAP_START + i * PAGE_SIZE, &actual) == 0 &&
                     actual == phys[i] && frame_is_allocated(actual));
    for (uint32_t i = 0; i < length; ++i)
        TEST_REQUIRE(heap[i] == bytes[i]);
    TEST_REQUIRE(vfree(bytes) == 0 && pmm_free_count() == original_free);
}

static void shrink_to(uint32_t target)
{
    uint32_t frames[(HEAP_END - HEAP_START) / PAGE_SIZE];
    uint32_t end = (uintptr_t)kbrk(0);
    uint32_t pages = (end - target) / PAGE_SIZE;
    uint32_t before = pmm_free_count();
    uint32_t retained;
    uint32_t phys;

    TEST_REQUIRE(vmm_get_physical(target - PAGE_SIZE, &retained) == 0 &&
                 frame_is_allocated(retained));
    for (uint32_t i = 0; i < pages; ++i)
        TEST_REQUIRE(vmm_get_physical(target + i * PAGE_SIZE, &frames[i]) == 0 &&
                     frame_is_allocated(frames[i]));
    TEST_REQUIRE(kbrk(-(int32_t)(end - target)) == AT(end));
    TEST_REQUIRE(kbrk(0) == AT(target) && pmm_free_count() == before + pages);
    TEST_REQUIRE(vmm_get_physical(target - PAGE_SIZE, &phys) == 0 &&
                 phys == retained && frame_is_allocated(phys));
    for (uint32_t i = 0; i < pages; ++i)
        TEST_REQUIRE(unmapped(target + i * PAGE_SIZE) && !frame_is_allocated(frames[i]));
}

static void test_shrink(size_t header, uint32_t initial_free)
{
    volatile uint8_t *first;
    volatile uint8_t *neighbor;
    void *hole;

    TEST_START("SHRINK TO FIRST PAGE");
    shrink_to(FIRST_BREAK);
    TEST_REQUIRE(pmm_free_count() == initial_free - 1u);
    expect_rejected(-(int32_t)PAGE_SIZE);
    TEST_PASS("SHRINK TO FIRST PAGE");

    TEST_START("PARTIAL SHRINK");
    TEST_REQUIRE(kbrk(3u * PAGE_SIZE) == AT(FIRST_BREAK));
    first = kmalloc(64u);
    TEST_REQUIRE(first != NULL);
    first[63] = 0x73u;
    shrink_to(FIRST_BREAK + 2u * PAGE_SIZE);
    TEST_REQUIRE(ksize((const void *)first) == 64u && first[63] == 0x73u);
    size_t tail_size = 3u * PAGE_SIZE - 2u * header - 64u;
    void *tail = kmalloc(tail_size);
    TEST_REQUIRE((uintptr_t)tail == HEAP_START + 2u * header + 64u &&
                 ksize(tail) == tail_size && kbrk(0) == AT(HEAP_START + 3u * PAGE_SIZE));
    TEST_REQUIRE(kfree(tail) == 0 && kfree((void *)first) == 0);
    shrink_to(FIRST_BREAK);
    TEST_PASS("PARTIAL SHRINK");

    TEST_START("REMOVE FREE TAIL");
    first = kmalloc(PAGE_SIZE - header);
    TEST_REQUIRE(first != NULL);
    first[PAGE_SIZE - header - 1u] = 0x81u;
    TEST_REQUIRE(kbrk(2u * PAGE_SIZE) == AT(FIRST_BREAK));
    shrink_to(FIRST_BREAK);
    TEST_REQUIRE(ksize((const void *)first) == PAGE_SIZE - header &&
                 first[PAGE_SIZE - header - 1u] == 0x81u);
    TEST_REQUIRE(kbrk(PAGE_SIZE) == AT(FIRST_BREAK));
    tail = kmalloc(PAGE_SIZE - header);
    TEST_REQUIRE((uintptr_t)tail == FIRST_BREAK + header && kbrk(0) == AT(FIRST_BREAK + PAGE_SIZE));
    TEST_REQUIRE(kfree(tail) == 0 && kfree((void *)first) == 0);
    shrink_to(FIRST_BREAK);
    TEST_PASS("REMOVE FREE TAIL");

    TEST_START("TRUNCATED HEADER");
    TEST_REQUIRE(kbrk(PAGE_SIZE) == AT(FIRST_BREAK));
    /* Le dernier en-tete commence huit octets avant le break cible. */
    size_t first_size = PAGE_SIZE - header - 8u;
    first = kmalloc(first_size);
    TEST_REQUIRE((uintptr_t)first == HEAP_START + header &&
                 ksize((const void *)first) == first_size);
    first[first_size - 1u] = 0x92u;
    expect_rejected(-(int32_t)PAGE_SIZE);
    TEST_REQUIRE(kfree((void *)first) == 0);
    shrink_to(FIRST_BREAK);
    TEST_PASS("TRUNCATED HEADER");

    TEST_START("UNUSABLE FREE BLOCK");
    TEST_REQUIRE(kbrk(PAGE_SIZE) == AT(FIRST_BREAK));
    /* Le break cible arrive juste apres l'en-tete du bloc libre. */
    first_size = PAGE_SIZE - 2u * header;
    first = kmalloc(first_size);
    TEST_REQUIRE((uintptr_t)first == HEAP_START + header &&
                 ksize((const void *)first) == first_size);
    first[first_size - 1u] = 0xa2u;
    expect_rejected(-(int32_t)PAGE_SIZE);
    TEST_REQUIRE(kfree((void *)first) == 0);
    /* Un en-tete et huit octets utiles constituent en revanche un bloc valide. */
    first = kmalloc(first_size - 8u);
    TEST_REQUIRE(first != NULL);
    shrink_to(FIRST_BREAK);
    tail = kmalloc(8u);
    TEST_REQUIRE((uintptr_t)tail == FIRST_BREAK - 8u &&
                 ksize(tail) == 8u && kbrk(0) == AT(FIRST_BREAK));
    TEST_REQUIRE(kfree(tail) == 0 && kfree((void *)first) == 0);
    TEST_PASS("UNUSABLE FREE BLOCK");

    TEST_START("FRAGMENTED SHRINK");
    TEST_REQUIRE(kbrk(2u * PAGE_SIZE) == AT(FIRST_BREAK));
    first = kmalloc(72u);
    hole = kmalloc(96u);
    neighbor = kmalloc(120u);
    TEST_REQUIRE(first != NULL && hole != NULL && neighbor != NULL);
    first[71] = 0xb1u;
    neighbor[119] = 0xb2u;
    TEST_REQUIRE(kfree(hole) == 0);
    shrink_to(FIRST_BREAK);
    TEST_REQUIRE(ksize((const void *)first) == 72u &&
                 ksize((const void *)neighbor) == 120u &&
                 first[71] == 0xb1u && neighbor[119] == 0xb2u);
    TEST_REQUIRE(kmalloc(96u) == hole && kfree(hole) == 0);
    TEST_REQUIRE(kfree((void *)neighbor) == 0 && kfree((void *)first) == 0);
    tail = kmalloc(PAGE_SIZE - header);
    TEST_REQUIRE((uintptr_t)tail == HEAP_START + header && kbrk(0) == AT(FIRST_BREAK));
    TEST_REQUIRE(kfree(tail) == 0);
    TEST_PASS("FRAGMENTED SHRINK");

    TEST_START("REPEATED SHRINK");
    for (uint32_t i = 0; i < 16u; ++i)
    {
        TEST_REQUIRE(kbrk(3u * PAGE_SIZE) == AT(FIRST_BREAK));
        tail = kmalloc(3u * PAGE_SIZE);
        TEST_REQUIRE(tail != NULL && kfree(tail) == 0);
        shrink_to(FIRST_BREAK);
        TEST_REQUIRE(pmm_free_count() == initial_free - 1u);
    }
    TEST_PASS("REPEATED SHRINK");

    TEST_START("ROLLBACK AFTER SHRINK");
    test_rollback(kbrk, FIRST_BREAK);
    TEST_REQUIRE(pmm_free_count() == initial_free - 1u);
    TEST_REQUIRE(kbrk(PAGE_SIZE) == AT(FIRST_BREAK));
    shrink_to(FIRST_BREAK);
    TEST_REQUIRE(pmm_free_count() == initial_free - 1u);
    TEST_PASS("ROLLBACK AFTER SHRINK");
}

void brk_test_run(void)
{
    uint32_t before = pmm_free_count();
    uint32_t end = HEAP_START + PAGE_SIZE;
    volatile uint8_t *first;
    volatile uint8_t *second;
    size_t full_size;
    size_t added_size;
    size_t header;

    TEST_START("BEFORE INIT");
    TEST_REQUIRE(kbrk(0) == BRK_ERROR && kbrk(PAGE_SIZE) == BRK_ERROR &&
                 kbrk(-(int32_t)PAGE_SIZE) == BRK_ERROR);
    TEST_REQUIRE(!heap_is_ready() && unmapped(HEAP_START) && pmm_free_count() == before);
    TEST_PASS("BEFORE INIT");

    TEST_START("INITIAL BREAK");
    TEST_REQUIRE(heap_init() == 0 && kbrk(0) == AT(end));
    TEST_REQUIRE(pmm_free_count() == before - 1u && unmapped(end));
    TEST_PASS("INITIAL BREAK");

    TEST_START("FREE TAIL");
    TEST_REQUIRE(kbrk(PAGE_SIZE) == AT(end));
    end += PAGE_SIZE;
    TEST_REQUIRE(kbrk(0) == AT(end) && pmm_free_count() == before - 2u);
    first = kmalloc(1u);
    TEST_REQUIRE(first != NULL);
    header = (uintptr_t)first - HEAP_START;
    full_size = 2u * PAGE_SIZE - header;
    TEST_REQUIRE(kfree((void *)first) == 0);
    TEST_REQUIRE(kmalloc(full_size) == first && ksize((const void *)first) == full_size &&
                 kbrk(0) == AT(end) && pmm_free_count() == before - 2u);
    first[0] = 0x41u;
    first[full_size - 1u] = 0x42u;
    TEST_PASS("FREE TAIL");

    TEST_START("OCCUPIED TAIL");
    TEST_REQUIRE(kbrk(3u * PAGE_SIZE) == AT(end));
    TEST_REQUIRE(kbrk(0) == AT(end + 3u * PAGE_SIZE) && pmm_free_count() == before - 5u);
    added_size = 3u * PAGE_SIZE - header;
    second = kmalloc(added_size);
    TEST_REQUIRE((uintptr_t)second == end + header && ksize((const void *)second) == added_size);
    second[0] = 0x51u;
    second[added_size - 1u] = 0x52u;
    end += 3u * PAGE_SIZE;
    TEST_REQUIRE(kbrk(0) == AT(end) && first[0] == 0x41u && first[full_size - 1u] == 0x42u);
    TEST_PASS("OCCUPIED TAIL");

    TEST_START("INVALID INCREMENTS");
    expect_rejected(1);
    expect_rejected(PAGE_SIZE + 1u);
    expect_rejected(-1);
    expect_rejected(-(int32_t)(PAGE_SIZE + 1u));
    expect_rejected(INT32_MIN);
    expect_rejected(INT32_MAX);
    expect_rejected((int32_t)(HEAP_END - end + PAGE_SIZE));
    TEST_PASS("INVALID INCREMENTS");

    TEST_START("OCCUPIED SHRINK");
    expect_rejected(-(int32_t)PAGE_SIZE);
    TEST_REQUIRE(ksize((const void *)first) == full_size &&
                 ksize((const void *)second) == added_size);
    TEST_PASS("OCCUPIED SHRINK");

    TEST_START("ROLLBACK PRESERVATION");
    test_rollback(kbrk, end);
    TEST_REQUIRE(ksize((const void *)first) == full_size &&
                 ksize((const void *)second) == added_size &&
                 first[0] == 0x41u && first[full_size - 1u] == 0x42u &&
                 second[0] == 0x51u && second[added_size - 1u] == 0x52u);
    TEST_REQUIRE(kfree((void *)second) == 0 && ksize((const void *)second) == 0u);
    TEST_REQUIRE(kmalloc(added_size) == second && kbrk(0) == AT(end));
    TEST_REQUIRE(kfree((void *)second) == 0 && kfree((void *)first) == 0);
    TEST_REQUIRE(kbrk(PAGE_SIZE) == AT(end) && pmm_free_count() == before - 6u);
    end += PAGE_SIZE;
    TEST_REQUIRE(kmalloc(6u * PAGE_SIZE - header) == first && kbrk(0) == AT(end));
    TEST_REQUIRE(kfree((void *)first) == 0);
    TEST_PASS("ROLLBACK PRESERVATION");

    TEST_START("HEAP END");
    uint32_t available = pmm_free_count();
    uint32_t remaining = HEAP_END - end;
    if (available >= remaining / PAGE_SIZE)
    {
        TEST_REQUIRE(kbrk(remaining) == AT(end) && kbrk(0) == AT(HEAP_END));
        TEST_REQUIRE(kbrk(PAGE_SIZE) == BRK_ERROR && kbrk(0) == AT(HEAP_END));
        TEST_REQUIRE(pmm_free_count() == available - remaining / PAGE_SIZE);
        TEST_PASS("HEAP END");
    }
    else
    {
        TEST_REQUIRE(kbrk(remaining) == BRK_ERROR && kbrk(0) == AT(end) &&
                     pmm_free_count() == available && unmapped(end) && unmapped(HEAP_END - PAGE_SIZE));
        TEST_PASS("HEAP END");
    }
    test_shrink(header, before);
    test_exit(0x10);
}
#endif
