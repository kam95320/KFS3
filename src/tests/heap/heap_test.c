#include "memory/heap/heap.h"
#include "memory/paging/paging.h"
#include "memory/vmm/vmm.h"

#include <stdint.h>

int heap_test_initial_page(void)
{
    volatile uint32_t *first;
    volatile uint32_t *last;
    uint32_t phys;
    uint32_t old_first;
    uint32_t old_last;

    if (!heap_is_ready())
        return -1;

    if (vmm_get_physical(HEAP_START, &phys) != 0)
        return -1;

    if (phys % PAGE_SIZE != 0u)
        return -1;

    first = (volatile uint32_t *)(uintptr_t)HEAP_START;
    last = (volatile uint32_t *)(uintptr_t)
        (HEAP_START + PAGE_SIZE - sizeof(uint32_t));

    old_first = *first;
    old_last = *last;

    *first = 0x12345678u;
    *last = 0xABCDEF01u;

    if (*first != 0x12345678u ||
        *last != 0xABCDEF01u)
    {
        *first = old_first;
        *last = old_last;
        return -1;
    }

    *first = old_first;
    *last = old_last;

    return 0;
}