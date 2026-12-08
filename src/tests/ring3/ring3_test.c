#include "arch/i386/interrupts/interrupts.h"
#include <stddef.h>
#include "memory/heap/heap.h"
#include "memory/paging/paging.h"
#include "memory/pmm/pmm.h"
#include "memory/user/user_memory.h"
#include "memory/vmm/vmm.h"
#include "tests/common/kernel_test_output.h"
#include "tests/common/privilege_probe.h"

#define CODE       USER_START
#define RW         (CODE + PAGE_SIZE)
#define RO         (RW + PAGE_SIZE)
#define GUARD      (RO + PAGE_SIZE)
#define STACK      (GUARD + PAGE_SIZE)
#define STACK_TOP  (STACK + PAGE_SIZE)
#define KPAGE      VMM_START
#define FLAGS      (PAGE_PRESENT | PAGE_USER | PAGE_WRITABLE)
#define USER_RW    (PAGE_USER | PAGE_WRITABLE)
#define RW_VALUE   0x11223344u
#define RO_VALUE   0x55667788u
#define VALUE      0x12345678u
#define CANARY     0x89abcdefu
#define WORD(va)   (*(volatile uint32_t *)(uintptr_t)(va))
#define CR0_PG_WP  0x80010000u
#define CODE_SIZE  (18u * 32u)

struct fault_case
{
    uint32_t address, error, vector;
};

static const struct fault_case faults[] = {
    {RO, 7u, 14u}, {KPAGE, 5u, 14u}, {KPAGE, 7u, 14u},
    {STACK_TOP, 4u, 14u}, {STACK_TOP, 6u, 14u}, {STACK_TOP, 4u, 14u},
    {STACK - 4u, 6u, 14u}, {CODE, 7u, 14u}, {0u, 0u, 13u}, {0u, 0u, 13u}
};

static const uint32_t pages[] = {CODE, RW, RO, STACK};
static uint32_t frames[4];
static uint32_t initial_free, kernel_frame, directory, freed_frame, case_number;
static uint8_t *heap_block;
static int kernel_mapped;

extern const uint8_t ring3_user_start[], ring3_user_end[];
extern void (*const ring3_vectors[32])(void);
extern void ring3_signal(void);
extern void ring3_enter(uint32_t ip, uint32_t sp);

static uint32_t physical(uint32_t virt)
{
    uint32_t phys = 0u;

    TEST_REQUIRE(vmm_get_physical(virt, &phys) == 0);
    return phys;
}

static int unmapped(uint32_t virt)
{
    uint32_t phys;

    return vmm_get_physical(virt, &phys) != 0;
}

static void hex_field(const char *label, uint32_t value)
{
    const char digits[] = "0123456789abcdef";

    test_report(label);
    for (unsigned shift = 32u; shift != 0u; shift -= 4u)
        test_write(0xe9u, digits[(value >> (shift - 4u)) & 15u]);
}

static void marker(unsigned number, const char *status)
{
    test_write(0xe9u, 'T');
    test_write(0xe9u, '0' + number / 10u);
    test_write(0xe9u, '0' + number % 10u);
    test_report(status);
}

static uint32_t entry_ip(unsigned number)
{
    return CODE + (number - 1u) * 32u;
}

static unsigned selected_case(uint32_t boot_info)
{
    const volatile uint32_t *info = (const volatile uint32_t *)(uintptr_t)boot_info;
    const char *command;
    unsigned length = 0u;
    unsigned number;

    TEST_REQUIRE(boot_info <= VMM_START - 20u && (info[0] & (1u << 2)));
    TEST_REQUIRE(info[4] != 0u && info[4] <= VMM_START - 128u);
    command = (const char *)(uintptr_t)info[4];
    while (length < 128u && command[length] != '\0')
        ++length;
    TEST_REQUIRE(length >= 8u && length < 128u);
    command += length - 8u;
    TEST_REQUIRE(command[0] == 'r' && command[1] == 'i' && command[2] == 'n' &&
                 command[3] == 'g' && command[4] == '3' && command[5] == '=');
    TEST_REQUIRE(command[6] >= '0' && command[6] <= '2' &&
                 command[7] >= '0' && command[7] <= '9');
    number = (command[6] - '0') * 10u + command[7] - '0';
    TEST_REQUIRE(number == 0u || (number >= 6u && number <= 20u && number != 16u));
    return number;
}

static void check_idle_page(uint32_t virt, uint32_t phys)
{
    TEST_REQUIRE(!user_can_map(virt, phys) && !user_can_seal(virt, phys) &&
                 !user_can_unmap(virt) && !user_can_map_scratch(phys));
}

static void check_contents(void)
{
    TEST_REQUIRE(ksize(heap_block) >= 128u);
    for (unsigned i = 0u; i < 128u; ++i)
        TEST_REQUIRE(heap_block[i] == 0x5au);
    for (unsigned i = 0u; i < PAGE_SIZE; i += sizeof(uint32_t))
        TEST_REQUIRE(WORD(KPAGE + i) == CANARY);
    TEST_REQUIRE(WORD(RO) == RO_VALUE);
    for (unsigned i = 0u; i < CODE_SIZE; ++i)
        TEST_REQUIRE(*(const uint8_t *)(uintptr_t)(CODE + i) == ring3_user_start[i]);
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

/* No user continuation is reachable when this function runs. */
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

static void cleanup(void)
{
    check_live_pages();
    release_pages();
    test_report("CLEANUP PASS\n");
}

static void seal(uint32_t virt, uint32_t phys)
{
    TEST_REQUIRE(vmm_seal_user_page(virt, phys) != 0);
    TEST_REQUIRE(user_page_seal(virt) == 0 && physical(virt) == phys);
    TEST_REQUIRE(user_page_seal(virt) != 0 && !user_can_seal(virt, phys));
}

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

static void check_tss(void)
{
    struct {
        uint16_t limit;
        uint32_t base;
    } __attribute__((packed)) gdtr;
    uint32_t base = probe_tss_base();
    const uint32_t *tss = (const uint32_t *)(uintptr_t)base;
    uint32_t *descriptor;
    uint16_t tr;

    __asm__ volatile ("sgdt %0; str %1" : "=m"(gdtr), "=r"(tr));
    TEST_REQUIRE(gdtr.limit == 63u && tr == 0x38u);
    descriptor = (uint32_t *)(uintptr_t)(gdtr.base + tr);
    TEST_REQUIRE(descriptor[0] == ((base & 0xffffu) << 16 | 103u));
    TEST_REQUIRE(descriptor[1] == ((base & 0xff000000u) | 0x8b00u | ((base >> 16) & 0xffu)));
    TEST_REQUIRE(tss[1] == probe_tss_stack() && tss[2] == 0x18u &&
                 tss[25] == (104u << 16));
    /* Present, DPL3, code/data, writable stack, flat 32-bit descriptors. */
    TEST_REQUIRE((descriptor[-5] & 0x00ffff00u) == 0x00cffa00u);
    TEST_REQUIRE((descriptor[-3] & 0x00fffe00u) == 0x00cff200u);
    TEST_REQUIRE((descriptor[-1] & 0x00fffe00u) == 0x00cff200u);
    hex_field("TSS tr=", tr);
    hex_field(" base=", base);
    hex_field(" esp0=", tss[1]);
    hex_field(" ss0=", tss[2]);
    test_report("\n");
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

static void check_kernel_context(void)
{
    uint16_t cs, ss, ds, es, fs, gs;
    uint32_t flags;

    __asm__ volatile ("mov %%cs,%0; mov %%ss,%1; mov %%ds,%2; mov %%es,%3;"
                      "mov %%fs,%4; mov %%gs,%5"
                      : "=rm"(cs), "=rm"(ss), "=rm"(ds), "=rm"(es), "=rm"(fs), "=rm"(gs));
    __asm__ volatile ("pushfl; popl %0" : "=r"(flags));
    TEST_REQUIRE(cs == 0x08u && ss == 0x18u);
    TEST_REQUIRE(ds == 0x10u && es == 0x10u && fs == 0x10u && gs == 0x10u);
    TEST_REQUIRE((flags & 0x3600u) == 0u); /* IOPL, DF and IF */
}

static void run_user(uint32_t ip, uint32_t sp)
{
    check_kernel_context();
    ring3_enter(ip, sp);
    check_kernel_context();
}

void ring3_dispatch(const struct trap_frame *frame)
{
    static const uint32_t signal_offsets[] = {7u, 7u, 17u, 7u, 8u};
    static const uint32_t signal_values[] = {0x23u, RW_VALUE, VALUE, RO_VALUE, VALUE};
    const uint32_t entry = entry_ip(case_number);
    uint32_t cr0, cr2, cr3;
    uint16_t cs, ss;
    const struct user_trap_frame *user = (const struct user_trap_frame *)frame;

    __asm__ volatile ("mov %%cr0,%0; mov %%cr2,%1; mov %%cr3,%2"
                      : "=r"(cr0), "=r"(cr2), "=r"(cr3));
    __asm__ volatile ("mov %%cs,%0; mov %%ss,%1" : "=r"(cs), "=r"(ss));
    hex_field("TRAP vector=", frame->vector);
    hex_field(" error=", frame->error);
    hex_field(" cr2=", cr2);
    hex_field(" eip=", frame->eip);
    hex_field(" cs=", frame->cs & 0xffffu);
    hex_field(" flags=", frame->eflags);
    if ((frame->cs & 3u) == 3u)
    {
        hex_field(" esp=", user->esp);
        hex_field(" ss=", user->ss & 0xffffu);
    }
    hex_field(" cr0=", cr0);
    hex_field(" cr3=", cr3);
    hex_field(" kcs=", cs);
    hex_field(" kss=", ss);
    hex_field(" frame=", (uintptr_t)frame);
    hex_field(" ds=", frame->ds & 0xffffu);
    hex_field(" es=", frame->es & 0xffffu);
    hex_field(" fs=", frame->fs & 0xffffu);
    hex_field(" gs=", frame->gs & 0xffffu);
    test_report("\n");

    check_kernel_context();
    TEST_REQUIRE(frame->pusha_esp == (uintptr_t)&frame->gs);
    if ((frame->cs & 3u) == 0u)
    {
        test_report("UNEXPECTED RING0 EXCEPTION\n");
        test_exit(0x11);
    }
    TEST_REQUIRE((frame->ds & 0xffffu) == 0x2bu && (frame->es & 0xffffu) == 0x2bu &&
                 (frame->fs & 0xffffu) == 0x2bu && (frame->gs & 0xffffu) == 0x2bu);
    TEST_REQUIRE((frame->cs & 0xffffu) == 0x23u && (user->ss & 0xffffu) == 0x33u);
    TEST_REQUIRE((frame->eflags & ~(0x10000u | 0x8d5u)) == 2u);
    TEST_REQUIRE(user->esp == (case_number == 12u ? STACK : STACK_TOP));
    TEST_REQUIRE(cr3 == directory && (cr0 & CR0_PG_WP) == CR0_PG_WP);
    TEST_REQUIRE((uintptr_t)frame + sizeof(*user) == probe_tss_stack());

    if (frame->vector == 0x30u && (case_number <= 5u || case_number == 16u))
    {
        TEST_REQUIRE(frame->error == 0u);
        if (case_number == 16u)
        {
            TEST_REQUIRE(frame->eip == entry + 7u && frame->eax == CANARY);
            return;
        }
        TEST_REQUIRE(frame->eip == entry + signal_offsets[case_number - 1u]);
        TEST_REQUIRE(frame->eax == signal_values[case_number - 1u]);
        if (case_number == 3u)
            TEST_REQUIRE(WORD(RW) == VALUE);
        if (case_number == 5u)
            TEST_REQUIRE(WORD(STACK_TOP - 4u) == VALUE);
        return;
    }

    if (case_number >= 6u && case_number <= 15u)
    {
        const struct fault_case *expected = &faults[case_number - 6u];

        if (frame->vector == expected->vector && frame->error == expected->error &&
            frame->eip == entry && (frame->vector != 14u || cr2 == expected->address))
        {
            TEST_REQUIRE(WORD(RW) == RW_VALUE);
            if (case_number == 11u)
                TEST_REQUIRE(!frame_is_allocated(freed_frame) && !user_owns_frame(freed_frame));
            cleanup();
            marker(case_number, " EXPECTED EXCEPTION\n");
            test_exit(0x12);
        }
    }

    if ((case_number == 17u || case_number == 18u) && frame->vector == 13u &&
        frame->error == ((case_number == 17u ? 14u : 13u) << 3 | 2u) &&
        frame->eip == entry)
    {
        cleanup();
        marker(case_number, " EXPECTED EXCEPTION\n");
        test_exit(0x12);
    }

    test_report("UNEXPECTED EXCEPTION OR SIGNAL\n");
    test_exit(0x11);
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

void ring3_test_run(uint32_t boot_info)
{
    unsigned selected = selected_case(boot_info);

    __asm__ volatile ("mov %%cr3,%0" : "=r"(directory));
    TEST_REQUIRE(directory == paging_directory_phys());
    TEST_REQUIRE(heap_init() == 0);
    initial_free = pmm_free_count();
    if (selected == 0u)
        verify_partial_rollback();
    if (prepare_pages() != 0)
    {
        release_pages();
        test_report("SETUP FAILED AFTER ROLLBACK\n");
        test_exit(0x11);
    }
    for (unsigned i = 0u; i < 32u; ++i)
        idt_set_gate(i, ring3_vectors[i], 0x8e00u);
    idt_set_gate(0x30u, ring3_signal, 0xee00u);
    idt_load();
    probe_load_tss();
    check_tss();

    if (selected != 0u)
    {
        marker(selected, " START\n");
        if (selected == 19u)
        {
            paging_user_table()[(RW - USER_START) / PAGE_SIZE] = 0u;
            user_page_seal(RW);
            TEST_REQUIRE(0 && "seal accepted corrupt ownership");
        }
        if (selected == 20u)
            __asm__ volatile ("ud2");
        if (selected == 11u)
            prime_released_page();
        case_number = selected;
        run_user(entry_ip(case_number), selected == 12u ? STACK : STACK_TOP);
        TEST_REQUIRE(0 && "fault scenario returned normally");
    }

    for (case_number = 1u; case_number <= 5u; ++case_number)
    {
        marker(case_number, " START\n");
        run_user(entry_ip(case_number), STACK_TOP);
        marker(case_number, " PASS\n");
    }
    cleanup();
    test_exit(0x10);
}
