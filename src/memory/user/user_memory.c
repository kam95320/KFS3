#include "kernel/panic/panic.h"
#include "user_memory.h"
#include "drivers/vga/vga.h"
#include "memory/paging/paging.h"
#include "memory/pmm/pmm.h"
#include "memory/vmm/vmm.h"

#if defined(USER_FATAL_TEST) || defined(RING3_TEST)
#include "tests/common/kernel_test_output.h"
#endif

#ifdef USER_TEST
extern void user_test_scratch_active(uint32_t phys);
#endif

#define USER_PAGE_COUNT ((USER_END - USER_START) / PAGE_SIZE)
#define FRAME_MASK      (~(PAGE_SIZE - 1u))
#define PAGE_ACCESSED   0x020u
#define PAGE_DIRTY      0x040u
#define EFLAGS_IF       0x200u

/* A nonzero slot stores the physical base and the requested PTE permissions. */
static uint32_t user_frames[USER_PAGE_COUNT];
static uint32_t user_map_target;
static uint32_t user_unmap_target;
static uint32_t user_seal_target;
static uint32_t scratch_phys;

static void __attribute__((noreturn)) user_memory_halt(const char *reason,
                                                       uint32_t virt,
                                                       uint32_t phys)
{
    const uint32_t *directory = (const uint32_t *)(uintptr_t)paging_directory_phys();
    const uint32_t *table = virt >= USER_START ? paging_user_table() : paging_vmm_table();

    vga_put_text_color("UMM FATAL", 0u, VGA_LIGHT_RED);
    vga_put_text_color(reason, 80u, VGA_LIGHT_RED);
    vga_print_hex_color("VA ", virt, 2u, VGA_LIGHT_RED);
    vga_print_hex_color("PA ", phys, 3u, VGA_LIGHT_RED);
    vga_print_hex_color("PDE ", directory[virt >> 22], 4u, VGA_LIGHT_RED);
    vga_print_hex_color("PTE ", table[(virt >> 12) & (PAGE_ENTRIES - 1u)],
                        5u, VGA_LIGHT_RED);
#if defined(USER_FATAL_TEST) || defined(RING3_TEST)
    test_report("UMM FATAL: ");
    test_report(reason);
    test_report("\n");
    test_exit(0x12);
#endif
    kernel_panic(reason);
}

/* One CPU. Keep the whole ownership transaction indivisible to IRQ handlers. */
static uint32_t user_irq_save(void)
{
    uint32_t flags;

    __asm__ volatile ("pushfl; cli; popl %0" : "=r"(flags) :: "memory");
    return flags;
}

static void user_irq_restore(uint32_t flags)
{
    if (flags & EFLAGS_IF)
        __asm__ volatile ("sti" ::: "memory");
    else
        __asm__ volatile ("" ::: "memory");
}

static int valid_user_page(uint32_t virt)
{
    return virt >= USER_START && virt < USER_END && virt % PAGE_SIZE == 0u;
}

static int valid_user_flags(uint32_t flags)
{
    return flags == PAGE_USER || flags == (PAGE_USER | PAGE_WRITABLE);
}

static uint32_t user_page_index(uint32_t virt)
{
    return (virt - USER_START) / PAGE_SIZE;
}

static uint32_t user_owned_frame(uint32_t virt)
{
    if (!valid_user_page(virt))
        return 0u;

    return user_frames[user_page_index(virt)] & FRAME_MASK;
}

static int user_check_entry(uint32_t virt, const uint32_t *table, uint32_t entry)
{
    const uint32_t *directory = (const uint32_t *)(uintptr_t)paging_directory_phys();
    uint32_t pde = (uint32_t)(uintptr_t)table | PAGE_PRESENT | PAGE_WRITABLE |
                   (entry & PAGE_USER);
    uint32_t cr3;
    uint32_t index = (virt >> 12) & (PAGE_ENTRIES - 1u);

    __asm__ volatile ("mov %%cr3, %0" : "=r"(cr3));
    return cr3 == paging_directory_phys() &&
           (directory[virt >> 22] & ~PAGE_ACCESSED) == pde &&
           (table[index] & ~(PAGE_ACCESSED | PAGE_DIRTY)) == entry;
}

static int user_check_mapping(uint32_t virt)
{
    uint32_t phys = user_owned_frame(virt);

    return phys != 0u && frame_is_allocated(phys) &&
           user_check_entry(virt, paging_user_table(),
                            user_frames[user_page_index(virt)] | PAGE_PRESENT) &&
           !vmm_find_dynamic_alias(phys, virt);
}

int user_owns_frame(uint32_t phys)
{
    if (phys == 0u || phys % PAGE_SIZE != 0u)
        return 0;

    if (scratch_phys == phys)
        return 1;

    for (uint32_t i = 0; i < USER_PAGE_COUNT; ++i)
    {
        if ((user_frames[i] & FRAME_MASK) == phys)
            return 1;
    }
    return 0;
}

int user_owns_mapping(uint32_t virt, uint32_t phys)
{
    return phys != 0u && user_owned_frame(virt) == phys;
}

int user_can_map(uint32_t virt, uint32_t phys)
{
    return user_map_target == virt && user_owns_mapping(virt, phys);
}

int user_can_seal(uint32_t virt, uint32_t phys)
{
    return user_seal_target == virt && user_owns_mapping(virt, phys);
}

int user_can_unmap(uint32_t virt)
{
    return user_unmap_target == virt && user_owned_frame(virt) != 0u;
}

int user_can_map_scratch(uint32_t phys)
{
    return phys != 0u && scratch_phys == phys;
}

int user_can_unmap_scratch(void)
{
    return scratch_phys != 0u;
}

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
