#include "vmm.h"
#include "memory/paging/paging.h"
#include "memory/user/user_memory.h"
#include "memory/pmm/pmm.h"
#include <stdint.h>
#include "memory/virtual/vmalloc.h"
#include "memory/heap/heap.h"

static uint32_t *vmm_select_table(uint32_t virt)
{
    if (virt >= VMM_START && virt < VMM_END)
        return paging_vmm_table();

    if (virt >= USER_START && virt < USER_END)
        return paging_user_table();

    return 0;
}

/*
 * Verifie qu'une adresse appartient a la
 * zone reservee au VMM et est alignee.
 */
static int valid_virtual_page(uint32_t virt)
{
    if (vmm_select_table(virt) == 0)
        return 0;

    if (virt % PAGE_SIZE != 0u)
        return 0;

    return 1;
}

static int valid_page_flags(uint32_t virt, uint32_t flags)
{
    if (flags & ~(PAGE_WRITABLE | PAGE_USER))
        return 0;

    if (virt >= VMM_START && virt < VMM_END)
        return (flags & PAGE_USER) == 0u;

    if (virt >= USER_START && virt < USER_END)
        return (flags & PAGE_USER) != 0u;

    return 0;
}

static int valid_frame_mapping(uint32_t virt, uint32_t phys)
{
    if (virt >= USER_START && virt < USER_END)
    {
        if (!frame_is_allocated(phys))
            return 0;

        return user_can_map(virt, phys);
    }

    if (user_owns_frame(phys) || heap_owns_frame(phys) ||
        vmalloc_owns_frame(phys) || vbrk_owns_frame(phys))
        return 0;

    return 1;
}
/*
 * Cree un mapping virtuel vers une frame
 * physique deja connue.
 *
 * Ne prend pas possession de la frame.
 */
int vmm_map_page(uint32_t virt,
                 uint32_t phys,
                 uint32_t flags)
{
    uint32_t *table;
    uint32_t index;

    if (!valid_virtual_page(virt))
        return -1;

    if (phys % PAGE_SIZE != 0u)
        return -1;

    if (!valid_page_flags(virt, flags))
        return -1;

    if (virt == SCRATCH_PAGE)
    {
        if (flags != PAGE_WRITABLE || !user_can_map_scratch(phys) ||
            !frame_is_allocated(phys))
            return -1;
    }
    else if (!valid_frame_mapping(virt, phys))
        return -1;

    table = vmm_select_table(virt);

    index = (virt >> 12) & 0x3FFu;

    if (table[index] != 0u)
        return -1;

    table[index] = phys | flags | PAGE_PRESENT;

    __asm__ volatile (
        "invlpg (%0)"
        :
        : "r"((uintptr_t)virt)
        : "memory"
    );

    return 0;
}

/*
 * Supprime un mapping sans liberer
 * la frame physique correspondante.
 */
int vmm_unmap_page(uint32_t virt)
{
    uint32_t *table;
    uint32_t index;

    if (!valid_virtual_page(virt))
        return -1;

    if (virt == SCRATCH_PAGE && !user_can_unmap_scratch())
        return -1;

    if (virt >= USER_START && virt < USER_END && !user_can_unmap(virt))
        return -1;

    table = vmm_select_table(virt);

    index = (virt >> 12) & 0x3FFu;

    if (!(table[index] & PAGE_PRESENT))
        return -1;

    table[index] = 0u;

    __asm__ volatile (
        "invlpg (%0)"
        :
        : "r"((uintptr_t)virt)
        : "memory"
    );

    return 0;
}
/* Only UMM may remove RW from the existing user PTE in place. */
int vmm_seal_user_page(uint32_t virt, uint32_t phys)
{
    uint32_t *entry;
    uint32_t required = PAGE_PRESENT | PAGE_USER | PAGE_WRITABLE;

    if (virt < USER_START || virt >= USER_END || !valid_virtual_page(virt) ||
        !frame_is_allocated(phys) || !user_can_seal(virt, phys))
        return -1;

    entry = &paging_user_table()[(virt >> 12) & (PAGE_ENTRIES - 1u)];
    if ((*entry & (0xfffff000u | required)) != (phys | required))
        return -1;

    *entry &= ~PAGE_WRITABLE;
    __asm__ volatile ("invlpg (%0)" :: "r"((uintptr_t)virt) : "memory");
    return 0;
}

/*
 * Retrouve l'adresse physique correspondant
 * a une adresse virtuelle.
 *
 * Accepte aussi un offset dans la page.
 */
int vmm_get_physical(uint32_t virt,
                     uint32_t *phys)
{
    uint32_t *table;
    uint32_t index;
    uint32_t offset;
    uint32_t entry;

    if (phys == 0)
        return -1;

    table = vmm_select_table(virt);

    if (table == 0)
        return -1;

    index = (virt >> 12) & 0x3FFu;
    offset = virt & 0xFFFu;

    entry = table[index];

    if (!(entry & PAGE_PRESENT))
        return -1;

    *phys = (entry & 0xFFFFF000u) | offset;

    return 0;
}


/* Check only dynamic tables. The boot identity mapping is supervisor-only. */
uint32_t vmm_find_dynamic_alias(uint32_t phys, uint32_t except)
{
    const uint32_t *tables[] = {paging_user_table(), paging_vmm_table()};
    const uint32_t bases[] = {USER_START, VMM_START};
    for (unsigned t = 0; t < 2; ++t)
        for (unsigned i = 0; i < PAGE_ENTRIES; ++i)
        {
            uint32_t entry = tables[t][i];
            uint32_t va = bases[t] + i * PAGE_SIZE;
            if ((entry & (0xfffff000u | PAGE_PRESENT)) == (phys | PAGE_PRESENT) &&
                va != except)
                return va;
        }
    return 0u;
}
