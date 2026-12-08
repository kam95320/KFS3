#include "kernel/panic/panic.h"
#include "vmalloc.h"
#include "memory/paging/paging.h"
#include "memory/pmm/pmm.h"
#include "drivers/vga/vga.h"
#include "memory/vmm/vmm.h"

#define VMALLOC_CAPACITY (VMALLOC_END - VMALLOC_START)
#define VMALLOC_PAGE_COUNT (VMALLOC_CAPACITY / PAGE_SIZE)

typedef struct vmalloc_page
{
    uint32_t phys;
    size_t size; /* Taille demandee, uniquement sur la premiere page. */
} vmalloc_page_t;

static vmalloc_page_t pages[VMALLOC_PAGE_COUNT];

static void vmalloc_halt(const char *message) __attribute__((noreturn));

static void vmalloc_halt(const char *message)
{
    vga_put_text_color(message, 0u, VGA_LIGHT_RED);
    kernel_panic(message);
}

static uint32_t page_address(uint32_t index)
{
    return VMALLOC_START + index * PAGE_SIZE;
}

static uint32_t pages_for_size(size_t size)
{
    return (size + PAGE_SIZE - 1u) / PAGE_SIZE;
}

static uint32_t find_free_pages(uint32_t count)
{
    uint32_t consecutive = 0u;
    uint32_t phys;

    for (uint32_t i = 0u; i < VMALLOC_PAGE_COUNT; ++i)
    {
        if (pages[i].phys != 0u ||
            vmm_get_physical(page_address(i), &phys) == 0)
            consecutive = 0u;
        else if (++consecutive == count)
            return i + 1u - count;
    }
    return VMALLOC_PAGE_COUNT;
}

static void release_page(uint32_t index)
{
    if (vmm_unmap_page(page_address(index)) != 0)
        vmalloc_halt("VMALLOC: unmap failed");
    uint32_t phys = pages[index].phys;
    pages[index].phys = 0u;
    if (frame_free(phys) != 0)
        vmalloc_halt("VMALLOC: frame release failed");
}

void *vmalloc(size_t size)
{
    uint32_t start;
    uint32_t count;
    uint32_t mapped = 0u;

    if (size == 0u || size > VMALLOC_CAPACITY)
        return NULL;

    count = pages_for_size(size);
    start = find_free_pages(count);
    if (start == VMALLOC_PAGE_COUNT)
        return NULL;

    while (mapped < count)
    {
        uint32_t index = start + mapped;
        uint32_t phys = frame_alloc();

        if (phys == 0u)
            break;
        if (vmm_map_page(page_address(index), phys, PAGE_WRITABLE) != 0)
        {
            if (frame_free(phys) != 0)
                vmalloc_halt("VMALLOC: unmapped frame release failed");
            break;
        }
        pages[index].phys = phys;
        ++mapped;
    }
    if (mapped != count)
    {
        while (mapped != 0u)
            release_page(start + --mapped);
        return NULL;
    }

    pages[start].size = size;
    return (void *)(uintptr_t)page_address(start);
}

size_t vsize(const void *ptr)
{
    uintptr_t address = (uintptr_t)ptr;

    if (address < VMALLOC_START || address >= VMALLOC_END ||
        address % PAGE_SIZE != 0u)
        return 0u;

    return pages[(address - VMALLOC_START) / PAGE_SIZE].size;
}

int vfree(void *ptr)
{
    size_t size = vsize(ptr);
    uint32_t start;
    uint32_t end;

    if (size == 0u)
        return -1;

    start = ((uintptr_t)ptr - VMALLOC_START) / PAGE_SIZE;
    if (size > (VMALLOC_PAGE_COUNT - start) * PAGE_SIZE)
        vmalloc_halt("VMALLOC: invalid size");
    end = start + pages_for_size(size);
    if (end < VMALLOC_PAGE_COUNT && pages[end].phys && !pages[end].size)
        vmalloc_halt("VMALLOC: truncated allocation");

    /* Verifier toute la plage avant de modifier les mappings. */
    for (uint32_t i = start; i < end; ++i)
    {
        uint32_t phys;

        if (vmm_get_physical(page_address(i), &phys) != 0 ||
            phys != pages[i].phys || !frame_is_allocated(phys) ||
            (i != start && pages[i].size))
            vmalloc_halt("VMALLOC: inconsistent allocation");
    }

    for (uint32_t i = start; i < end; ++i)
        release_page(i);

    pages[start].size = 0u;
    return 0;
}

int vmalloc_owns_frame(uint32_t phys)
{
    for (unsigned i = 0u; i < VMALLOC_PAGE_COUNT; ++i)
        if (phys != 0u && pages[i].phys == phys)
            return 1;
    return 0;
}
