
#include "memory/heap/heap.h"
#include "memory/pmm/pmm.h"

#include <stdint.h>

int heap_test_alloc(void)
{
    volatile uint8_t *a;
    volatile uint8_t *b;
    volatile uint8_t *c;
    uint32_t before;
    uint32_t i;

    if (!heap_is_ready())
        return -1;

    before = pmm_free_count();

    a = (volatile uint8_t *)kmalloc(100);
    b = (volatile uint8_t *)kmalloc(200);
    c = (volatile uint8_t *)kmalloc(500);

    if (!a || !b || !c)
        return -1;

    /* Verifier l'alignement. */
    if (((uintptr_t)a & 7u) ||
        ((uintptr_t)b & 7u) ||
        ((uintptr_t)c & 7u))
        return -1;

    /* Verifier que les blocs ne se chevauchent pas. */
    if ((uintptr_t)a + 100u > (uintptr_t)b)
        return -1;

    if ((uintptr_t)b + 200u > (uintptr_t)c)
        return -1;

    /* Remplir les trois allocations. */
    for (i = 0; i < 100u; ++i)
        a[i] = 0xAAu;

    for (i = 0; i < 200u; ++i)
        b[i] = 0xBBu;

    for (i = 0; i < 500u; ++i)
        c[i] = 0xCCu;

    /* Verifier l'integrite des donnees. */
    for (i = 0; i < 100u; ++i)
        if (a[i] != 0xAAu)
            return -1;

    for (i = 0; i < 200u; ++i)
        if (b[i] != 0xBBu)
            return -1;

    for (i = 0; i < 500u; ++i)
        if (c[i] != 0xCCu)
            return -1;

    if (kmalloc(0u) != NULL)
        return -1;

    /* Refuser une allocation superieure
        a la capacite maximale du heap. */
    if (kmalloc(HEAP_END - HEAP_START) != NULL)
            return -1; 
    
    /* Le PMM ne doit pas avoir alloue de frame. */
    if (pmm_free_count() != before)
        return -1;

    return 0;
}
