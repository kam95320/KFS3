
#include "vmalloc.h"
#include "paging.h"
#include "pmm.h"
#include "vmm.h"

void *vmalloc(size_t size)
{
    uint32_t virt;
    uint32_t phys;
    uint32_t mapped;

    if (size == 0u || size > PAGE_SIZE)
        return NULL;

    virt = VMALLOC_START;

    while (virt < VMALLOC_END)
    {
        if (vmm_get_physical(virt, &mapped) != 0)
        {
            phys = frame_alloc();

            if (phys == 0u)
                return NULL;

            if (vmm_map_page(virt, phys,
                             PAGE_WRITABLE) != 0)
            {
                frame_free(phys);
                return NULL;
            }

            return (void *)(uintptr_t)virt;
        }

        virt += PAGE_SIZE;
    }

    return NULL;
}
