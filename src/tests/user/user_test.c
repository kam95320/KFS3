#include "memory/heap/heap.h"
#include "memory/paging/paging.h"
#include "memory/pmm/pmm.h"
#include "memory/user/user_memory.h"
#include "memory/vmm/vmm.h"
#include "tests/common/kernel_test_output.h"

#define USER_RW (PAGE_USER | PAGE_WRITABLE)
#define USER_PAGES ((USER_END - USER_START) / PAGE_SIZE)
#define PTE_FLAGS (PAGE_PRESENT | PAGE_USER | PAGE_WRITABLE)
#define AT(virt) ((volatile uint8_t *)(uintptr_t)(virt))

extern int user_test_mmu(uint32_t ro);

static uint32_t held_frames[PMM_FRAME_COUNT];
static uint32_t scratch_checks;

static uint32_t physical(uint32_t virt)
{
    uint32_t phys;

    TEST_REQUIRE(vmm_get_physical(virt, &phys) == 0);
    return phys;
}

static int unmapped(uint32_t virt)
{
    uint32_t phys;

    return vmm_get_physical(virt, &phys) != 0;
}

static void fill(uint32_t virt, uint8_t value)
{
    for (uint32_t i = 0u; i < PAGE_SIZE; ++i)
        AT(virt)[i] = value;
}

static void verify_contents(uint32_t virt, uint8_t value)
{
    for (uint32_t i = 0u; i < PAGE_SIZE; ++i)
        TEST_REQUIRE(AT(virt)[i] == value);
}

static uint32_t interrupt_flag(void)
{
    uint32_t flags;

    __asm__ volatile ("pushfl; popl %0" : "=r"(flags) :: "memory");
    return flags & 0x200u;
}

static uint8_t port_read(uint16_t port)
{
    uint8_t value;

    __asm__ volatile ("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

static void test_interrupt_state(void)
{
    uint8_t master = port_read(0x21u);
    uint8_t slave = port_read(0xa1u);
    uint32_t before = pmm_free_count();
    int allocated;
    int duplicate;
    int released;
    uint32_t after_alloc;
    uint32_t after_duplicate;
    uint32_t after_free;

    TEST_START("INTERRUPT STATE");
    TEST_REQUIRE(!interrupt_flag());

    /* The test guest has no IRQ handlers. Mask both PICs while IF is set. */
    test_write(0x21u, 0xffu);
    test_write(0xa1u, 0xffu);
    __asm__ volatile ("sti" ::: "memory");
    allocated = user_page_alloc(USER_START, USER_RW);
    after_alloc = interrupt_flag();
    duplicate = user_page_alloc(USER_START, USER_RW);
    after_duplicate = interrupt_flag();
    released = user_page_free(USER_START);
    after_free = interrupt_flag();
    __asm__ volatile ("cli" ::: "memory");
    test_write(0xa1u, slave);
    test_write(0x21u, master);

    TEST_REQUIRE(allocated == 0 && duplicate != 0 && released == 0);
    TEST_REQUIRE(after_alloc && after_duplicate && after_free && !interrupt_flag());
    TEST_REQUIRE(pmm_free_count() == before);
    TEST_PASS("INTERRUPT STATE");
}

/* Invoked only in the functional test image, during the actual authorization. */
void user_test_scratch_active(uint32_t phys)
{
    uint32_t before = pmm_free_count();

    TEST_REQUIRE(!interrupt_flag());
    TEST_REQUIRE(user_can_map_scratch(phys) && user_can_unmap_scratch());
    TEST_REQUIRE(!user_can_map_scratch(phys + PAGE_SIZE));
    TEST_REQUIRE((paging_vmm_table()[PAGE_ENTRIES - 1u] & PTE_FLAGS) ==
                 (PAGE_PRESENT | PAGE_WRITABLE));
    TEST_REQUIRE(physical(SCRATCH_PAGE) == phys);
    TEST_REQUIRE(frame_free(phys) != 0 && pmm_free_count() == before);
    TEST_REQUIRE(vmm_map_page(VMM_START, phys, PAGE_WRITABLE) != 0);
    TEST_REQUIRE(vmm_map_page(USER_START, phys, USER_RW) != 0);
    ++scratch_checks;
}

static void scratch_clear(uint32_t phys)
{
    TEST_REQUIRE(unmapped(SCRATCH_PAGE) &&
                 paging_vmm_table()[PAGE_ENTRIES - 1u] == 0u);
    TEST_REQUIRE(!user_can_map_scratch(phys) && !user_can_unmap_scratch());
    TEST_REQUIRE(!user_can_map(USER_START, phys) && !user_can_unmap(USER_START));
}

static void test_pages(void)
{
    uint32_t rw = USER_START;
    uint32_t ro = USER_END - PAGE_SIZE;
    uint32_t phys;
    uint32_t before = pmm_free_count();
    uint32_t scratch_before = scratch_checks;

    TEST_START("RW");
    TEST_REQUIRE(user_page_alloc(rw, USER_RW) == 0);
    phys = physical(rw);
    TEST_REQUIRE((paging_user_table()[0] & PTE_FLAGS) == (PAGE_PRESENT | USER_RW));
    TEST_REQUIRE(user_owns_mapping(rw, phys) && pmm_free_count() == before - 1u);
    TEST_PASS("RW");

    TEST_START("ZERO 4096");
    verify_contents(rw, 0u);
    fill(rw, 0xa5u);
    verify_contents(rw, 0xa5u);
    TEST_PASS("ZERO 4096");

    TEST_START("OFFSET");
    TEST_REQUIRE(physical(rw + 123u) == phys + 123u);
    TEST_REQUIRE(physical(rw + PAGE_SIZE - 1u) == phys + PAGE_SIZE - 1u);
    TEST_PASS("OFFSET");

    TEST_START("RO");
    TEST_REQUIRE(user_page_alloc(ro, PAGE_USER) == 0);
    TEST_REQUIRE((paging_user_table()[USER_PAGES - 1u] & PTE_FLAGS) ==
                 (PAGE_PRESENT | PAGE_USER));
    verify_contents(ro, 0u);
    TEST_PASS("RO");

    TEST_START("INDEPENDENT");
    TEST_REQUIRE(physical(ro) != phys && pmm_free_count() == before - 2u);
    verify_contents(rw, 0xa5u);
    verify_contents(ro, 0u);
    TEST_REQUIRE(user_page_free(rw) == 0 && unmapped(rw));
    verify_contents(ro, 0u);
    TEST_PASS("INDEPENDENT");

    TEST_START("DIRTY REUSE");
    TEST_REQUIRE(user_page_alloc(rw, USER_RW) == 0 && physical(rw) == phys);
    verify_contents(rw, 0u);
    TEST_PASS("DIRTY REUSE");

    TEST_START("MMU");
    TEST_REQUIRE(user_test_mmu(ro));
    TEST_PASS("MMU");

    TEST_START("SCRATCH CLEANUP");
    TEST_REQUIRE(scratch_checks == scratch_before + 5u);
    scratch_clear(phys);
    TEST_REQUIRE(user_page_free(rw) == 0 && user_page_free(ro) == 0);
    scratch_clear(phys);
    TEST_REQUIRE(pmm_free_count() == before);
    TEST_PASS("SCRATCH CLEANUP");
}

static void test_guards(void)
{
    uint32_t virt = USER_START;
    uint32_t before = pmm_free_count();
    uint32_t candidate = frame_alloc();
    uint32_t phys;
    uint32_t saved;

    TEST_REQUIRE(candidate && frame_free(candidate) == 0);
    TEST_START("BOUNDS");
    TEST_REQUIRE(user_page_alloc(USER_START - PAGE_SIZE, USER_RW) != 0);
    TEST_REQUIRE(user_page_alloc(USER_END, USER_RW) != 0);
    TEST_REQUIRE(user_page_free(USER_START - PAGE_SIZE) != 0 && user_page_free(USER_END) != 0);
    TEST_PASS("BOUNDS");

    TEST_START("ALIGNMENT");
    TEST_REQUIRE(user_page_alloc(virt + 1u, USER_RW) != 0 && user_page_free(virt + 1u) != 0);
    TEST_PASS("ALIGNMENT");

    TEST_START("FLAGS");
    TEST_REQUIRE(user_page_alloc(virt, 0u) != 0);
    TEST_REQUIRE(user_page_alloc(virt, PAGE_WRITABLE) != 0);
    TEST_REQUIRE(user_page_alloc(virt, PAGE_USER | PAGE_PRESENT) != 0);
    TEST_REQUIRE(user_page_alloc(virt, PAGE_USER | 0x200u) != 0 && unmapped(virt));
    TEST_PASS("FLAGS");

    TEST_START("DIRECT USER MAP");
    TEST_REQUIRE(vmm_map_page(virt, candidate, USER_RW) != 0);
    TEST_REQUIRE(vmm_map_page(virt, 0x00100000u, USER_RW) != 0);
    TEST_REQUIRE(frame_alloc() == candidate);
    TEST_REQUIRE(vmm_map_page(virt, candidate, USER_RW) != 0 && unmapped(virt));
    TEST_REQUIRE(frame_free(candidate) == 0);
    TEST_PASS("DIRECT USER MAP");

    TEST_REQUIRE(pmm_free_count() == before && user_page_alloc(virt, USER_RW) == 0);
    phys = physical(virt);
    TEST_START("DOUBLE ALLOC");
    TEST_REQUIRE(user_page_alloc(virt, PAGE_USER) != 0 && physical(virt) == phys);
    TEST_PASS("DOUBLE ALLOC");

    TEST_START("NEW ALIASES");
    TEST_REQUIRE(vmm_map_page(VMM_START, phys, PAGE_WRITABLE) != 0);
    TEST_REQUIRE(vmm_map_page(virt + PAGE_SIZE, phys, USER_RW) != 0);
    TEST_REQUIRE(unmapped(VMM_START) && unmapped(virt + PAGE_SIZE));
    TEST_PASS("NEW ALIASES");

    TEST_START("DIRECT FRAME FREE");
    TEST_REQUIRE(frame_free(phys) != 0 && frame_is_allocated(phys));
    TEST_PASS("DIRECT FRAME FREE");

    TEST_START("DIRECT USER UNMAP");
    TEST_REQUIRE(vmm_unmap_page(virt) != 0 && physical(virt) == phys);
    TEST_PASS("DIRECT USER UNMAP");

    TEST_START("DIRECT USER REMAP");
    saved = paging_user_table()[0];
    paging_user_table()[0] = 0u;
    TEST_REQUIRE(vmm_map_page(virt, phys, USER_RW) != 0 && unmapped(virt));
    paging_user_table()[0] = saved;
    TEST_PASS("DIRECT USER REMAP");

    TEST_START("DIRECT SCRATCH");
    TEST_REQUIRE(vmm_map_page(SCRATCH_PAGE, phys, PAGE_WRITABLE) != 0);
    TEST_REQUIRE(vmm_map_page(SCRATCH_PAGE, phys, PAGE_USER) != 0);
    TEST_REQUIRE(vmm_unmap_page(SCRATCH_PAGE) != 0);
    candidate = frame_alloc();
    TEST_REQUIRE(candidate != 0u && frame_is_allocated(candidate));
    TEST_REQUIRE(vmm_map_page(SCRATCH_PAGE, candidate, PAGE_WRITABLE) != 0);
    TEST_REQUIRE(frame_free(candidate) == 0);
    scratch_clear(phys);
    TEST_PASS("DIRECT SCRATCH");

    TEST_START("DOUBLE FREE");
    TEST_REQUIRE(pmm_free_count() == before - 1u);
    TEST_REQUIRE(user_page_free(virt) == 0 && user_page_free(virt) != 0);
    TEST_REQUIRE(unmapped(virt) && !frame_is_allocated(phys) && pmm_free_count() == before);
    scratch_clear(phys);
    TEST_PASS("DOUBLE FREE");
}

static void test_rollback(void)
{
    uint32_t before = pmm_free_count();
    uint32_t candidate = frame_alloc();
    uint32_t *table = paging_user_table();
    uint32_t scratch_before = scratch_checks;

    TEST_START("PREEXISTING ALIAS");
    TEST_REQUIRE(candidate && frame_free(candidate) == 0);
    TEST_REQUIRE(vmm_map_page(VMM_START, candidate, PAGE_WRITABLE) == 0);
    fill(VMM_START, 0x76u);
    TEST_REQUIRE(user_page_alloc(USER_START, USER_RW) != 0 && unmapped(USER_START));
    TEST_REQUIRE(physical(VMM_START) == candidate && pmm_free_count() == before);
    TEST_REQUIRE(scratch_checks == scratch_before);
    verify_contents(VMM_START, 0x76u);
    TEST_REQUIRE(vmm_unmap_page(VMM_START) == 0);
    TEST_PASS("PREEXISTING ALIAS");

    TEST_START("MAPPING ROLLBACK");
    /* An occupied software PTE is non-present. VMM rejects overwriting it. */
    table[0] = 0x200u;
    TEST_REQUIRE(user_page_alloc(USER_START, USER_RW) != 0);
    TEST_REQUIRE(scratch_checks == scratch_before + 1u);
    TEST_REQUIRE(table[0] == 0x200u && unmapped(USER_START) && !user_owns_frame(candidate));
    TEST_REQUIRE(!frame_is_allocated(candidate) && pmm_free_count() == before);
    scratch_clear(candidate);
    table[0] = 0u;
    TEST_REQUIRE(user_page_alloc(USER_START, USER_RW) == 0 &&
                 physical(USER_START) == candidate);
    TEST_REQUIRE(user_page_free(USER_START) == 0 && pmm_free_count() == before);
    TEST_PASS("MAPPING ROLLBACK");
}

static void test_high_frame(void)
{
    uint32_t before = pmm_free_count();
    uint32_t count = 0u;
    uint32_t phys;

    while ((phys = frame_alloc()) != 0u && phys <= VMM_START)
        held_frames[count++] = phys;

    if (phys == 0u)
    {
        TEST_REQUIRE(before == count);
        test_report("HIGH FRAME NON EXECUTE\n");
    }
    else
    {
        TEST_START("HIGH FRAME");
        TEST_REQUIRE(vmm_map_page(VMM_START, phys, PAGE_WRITABLE) == 0);
        fill(VMM_START, 0xe7u);
        TEST_REQUIRE(vmm_unmap_page(VMM_START) == 0 && frame_free(phys) == 0);
        TEST_REQUIRE(user_page_alloc(USER_START, PAGE_USER) == 0 && physical(USER_START) == phys);
        verify_contents(USER_START, 0u);
        scratch_clear(phys);
        TEST_REQUIRE(user_page_free(USER_START) == 0);
        TEST_PASS("HIGH FRAME");
    }
    while (count != 0u)
        TEST_REQUIRE(frame_free(held_frames[--count]) == 0);
    TEST_REQUIRE(pmm_free_count() == before);
}

static void test_exhaustion(void)
{
    uint32_t before = pmm_free_count();
    uint32_t held = 0u;
    uint32_t used = 0u;
    uint32_t next;

    TEST_START("PHYSICAL EXHAUSTION");
    while (pmm_free_count() > 2u)
    {
        held_frames[held] = frame_alloc();
        TEST_REQUIRE(held_frames[held++] != 0u);
    }
    for (uint32_t virt = USER_START; virt < USER_START + 2u * PAGE_SIZE; virt += PAGE_SIZE)
        TEST_REQUIRE(user_page_alloc(virt, USER_RW) == 0);
    next = USER_START + 2u * PAGE_SIZE;
    TEST_REQUIRE(frame_alloc() == 0u && user_page_alloc(next, USER_RW) != 0);
    TEST_REQUIRE(unmapped(next) && pmm_free_count() == 0u);
    TEST_REQUIRE(user_page_free(USER_START) == 0 && user_page_alloc(next, PAGE_USER) == 0);
    TEST_REQUIRE(user_page_free(next) == 0 && user_page_free(USER_START + PAGE_SIZE) == 0);
    while (held != 0u)
        TEST_REQUIRE(frame_free(held_frames[--held]) == 0);
    TEST_REQUIRE(pmm_free_count() == before);
    TEST_PASS("PHYSICAL EXHAUSTION");

    if (before >= USER_PAGES)
        TEST_START("VIRTUAL EXHAUSTION");
    while (used < USER_PAGES && used < before)
    {
        TEST_REQUIRE(user_page_alloc(USER_START + used * PAGE_SIZE, USER_RW) == 0);
        ++used;
    }
    if (used == USER_PAGES)
    {
        TEST_REQUIRE(pmm_free_count() == before - USER_PAGES && pmm_free_count() > 0u);
        TEST_REQUIRE(user_page_alloc(USER_END, USER_RW) != 0);
        TEST_REQUIRE(user_page_alloc(USER_END - PAGE_SIZE, USER_RW) != 0);
        TEST_REQUIRE(user_page_free(USER_END - PAGE_SIZE) == 0);
        TEST_REQUIRE(user_page_alloc(USER_END - PAGE_SIZE, PAGE_USER) == 0);
        TEST_PASS("VIRTUAL EXHAUSTION");
    }
    else
    {
        next = USER_START + used * PAGE_SIZE;
        TEST_REQUIRE(pmm_free_count() == 0u && unmapped(next) && user_page_alloc(next, USER_RW) != 0);
        test_report("VIRTUAL EXHAUSTION NON EXECUTE\n");
    }
    while (used != 0u)
        TEST_REQUIRE(user_page_free(USER_START + --used * PAGE_SIZE) == 0);
    TEST_REQUIRE(pmm_free_count() == before);
}

static void test_cycles(void)
{
    uint32_t before = pmm_free_count();
    uint32_t phys;

    TEST_START("REPEATED CYCLES");
    for (uint32_t i = 0u; i < 32u; ++i)
    {
        uint32_t virt = USER_START + i * PAGE_SIZE;

        TEST_REQUIRE(user_page_alloc(virt, USER_RW) == 0);
        phys = physical(virt);
        verify_contents(virt, 0u);
        fill(virt, 0x42u);
        TEST_REQUIRE(user_page_free(virt) == 0 && unmapped(virt));
        scratch_clear(phys);
        TEST_REQUIRE(pmm_free_count() == before);
    }
    TEST_PASS("REPEATED CYCLES");
}

void user_test_run(void)
{
    uint8_t *block;
    uint32_t before;

    TEST_REQUIRE(heap_init() == 0);
    block = kmalloc(128u);
    TEST_REQUIRE(block && ksize(block) >= 128u);
    for (uint32_t i = 0u; i < 128u; ++i)
        block[i] = (uint8_t)(i ^ 0xaau);
    before = pmm_free_count();

    test_pages();
    test_guards();
    test_rollback();
    test_high_frame();
    test_exhaustion();
    test_cycles();
    test_interrupt_state();

    TEST_START("HEAP INTEGRITY");
    for (uint32_t i = 0u; i < 128u; ++i)
        TEST_REQUIRE(block[i] == (uint8_t)(i ^ 0xaau));
    TEST_REQUIRE(HEAP_END == SCRATCH_PAGE && VMM_END == 0x00800000u);
    TEST_REQUIRE(pmm_free_count() == before && ksize(block) >= 128u && kfree(block) == 0);
    TEST_REQUIRE(kmalloc(128u) == block && kfree(block) == 0);
    scratch_clear(0u);
    TEST_PASS("HEAP INTEGRITY");
    test_exit(0x10);
}
