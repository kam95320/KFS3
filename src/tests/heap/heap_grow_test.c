
#include "memory/heap/heap.h"
#include "memory/pmm/pmm.h"
#include "memory/vmm/vmm.h"
#include "memory/paging/paging.h"

#include <stdint.h>

int heap_test_grow(void)
{
    volatile uint8_t *ptr;
    uint32_t before;
    uint32_t after;
    uint32_t phys;
    uint32_t i;

    if (!heap_is_ready())
        return -1;

    before = pmm_free_count();

    /* Allocation plus grande qu'une page. */
    ptr = (volatile uint8_t *)kmalloc(5000u);

    if (ptr == NULL)
        return -1;

    if (ksize((const void *)ptr) < 5000u)
        return -1;

    /* Verifier les mappings des deux pages. */
    if (vmm_get_physical(HEAP_START, &phys) != 0)
        return -1;

    if (vmm_get_physical(HEAP_START + PAGE_SIZE,
                         &phys) != 0)
        return -1;

    /* Verifier l'integrite des 5000 octets. */
    for (i = 0; i < 5000u; ++i)
        ptr[i] = (uint8_t)(i & 0xFFu);

    for (i = 0; i < 5000u; ++i)
    {
        if (ptr[i] != (uint8_t)(i & 0xFFu))
            return -1;
    }

    after = pmm_free_count();

    /* Une ou plusieurs frames ont ete ajoutees. */
    if (after >= before)
        return -1;

    /* Liberer le bloc. */
    if (kfree((void *)ptr) != 0)
        return -1;

    /* Le bloc libere n'est plus une allocation. */
    if (ksize((const void *)ptr) != 0u)
        return -1;

    /* Les frames restent reservees au heap. */
    if (pmm_free_count() != after)
        return -1;

    return 0;
}
