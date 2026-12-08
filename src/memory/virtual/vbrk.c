#include "kernel/panic/panic.h"
#include "vmalloc.h"
#include "memory/paging/paging.h"
#include "memory/pmm/pmm.h"
#include "memory/vmm/vmm.h"
#include "drivers/vga/vga.h"

static uint32_t virtual_break = VBRK_START;

static uint32_t owned_frames[(VBRK_END - VBRK_START) / PAGE_SIZE];
static uint32_t virtual_mapped_end = VBRK_START;


static void vbrk_halt(const char *message)
{
    vga_put_text_color(message, 0u, VGA_LIGHT_RED);

    kernel_panic(message);
}


static uint32_t align_up(uint32_t address)
{
    return (address + PAGE_SIZE - 1u)
           & ~(PAGE_SIZE - 1u);
}


static uint32_t *owned_frame(uint32_t virt)
{
    return &owned_frames[(virt - VBRK_START) / PAGE_SIZE];
}

static void check_mapping(uint32_t virt)
{
    uint32_t phys;

    if (vmm_get_physical(virt, &phys) != 0 ||
        phys != *owned_frame(virt) || !frame_is_allocated(phys))
        vbrk_halt("VBRK: inconsistent mapping");
}

static void release_page(uint32_t virt)
{
    check_mapping(virt);
    if (vmm_unmap_page(virt) != 0)
        vbrk_halt("VBRK: unmap failed");
    uint32_t phys = *owned_frame(virt);
    *owned_frame(virt) = 0u;
    if (frame_free(phys) != 0)
        vbrk_halt("VBRK: frame release failed");
}

static int vbrk_grow(uint32_t new_break)
{
    uint32_t target = align_up(new_break);
    uint32_t virt = virtual_mapped_end;

    while (virt < target)
    {
        uint32_t phys = frame_alloc();

        if (phys == 0u)
            goto rollback;

        if (vmm_map_page(virt, phys, PAGE_WRITABLE) != 0)
        {
            if (frame_free(phys) != 0)
                vbrk_halt("VBRK: unmapped frame release failed");
            goto rollback;
        }

        *owned_frame(virt) = phys;
        virt += PAGE_SIZE;
    }

    virtual_mapped_end = target;
    return 0;

rollback:
    while (virt > virtual_mapped_end)
    {
        virt -= PAGE_SIZE;
        release_page(virt);
    }

    return -1;
}

static void vbrk_shrink(uint32_t new_break)
{
    uint32_t target = align_up(new_break);
    uint32_t virt;

    /* Verifier toute la plage avant de modifier les mappings. */
    for (virt = target; virt < virtual_mapped_end; virt += PAGE_SIZE)
        check_mapping(virt);

    while (virt > target)
    {
        virt -= PAGE_SIZE;
        release_page(virt);
    }

    virtual_mapped_end = target;
}

void *vbrk(int32_t increment)
{
    uint32_t old_break;
    uint32_t new_break;
    uint32_t decrease;

    old_break = virtual_break;

    if (increment == 0)
        return (void *)(uintptr_t)old_break;

    if (increment > 0)
    {
        if ((uint32_t)increment >
            VBRK_END - old_break)
            return (void *)-1;

        new_break = old_break + (uint32_t)increment;

        if (vbrk_grow(new_break) != 0)
            return (void *)-1;
    }
    else
    {
        decrease = 0u - (uint32_t)increment;

        if (decrease > old_break - VBRK_START)
            return (void *)-1;

        new_break = old_break - decrease;

        vbrk_shrink(new_break);
    }

    virtual_break = new_break;

    return (void *)(uintptr_t)old_break;
}

int vbrk_owns_frame(uint32_t phys)
{
    for (unsigned i = 0u; i < (VBRK_END - VBRK_START) / PAGE_SIZE; ++i)
        if (phys != 0u && owned_frames[i] == phys)
            return 1;
    return 0;
}
