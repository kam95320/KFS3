
#include "memory/heap/heap.h"
#include "memory/pmm/pmm.h"

#include <stdint.h>

int heap_test_free(void)
{
    volatile uint8_t *a;
    volatile uint8_t *b;
    volatile uint8_t *c;
    volatile uint8_t *d;
    uint32_t before;
    uint32_t i;

    if (!heap_is_ready())
        return -1;

    before = pmm_free_count();

    a = (volatile uint8_t *)kmalloc(120);
    b = (volatile uint8_t *)kmalloc(160);
    c = (volatile uint8_t *)kmalloc(80);

    if (!a || !b || !c)
        return -1;

    /* Ecrire dans les blocs voisins. */
    for (i = 0; i < 120u; ++i)
        a[i] = 0xAAu;

    for (i = 0; i < 80u; ++i)
        c[i] = 0xCCu;

    /* Liberer le bloc central. */
    if (kfree((void *)b) != 0)
        return -1;

    /* Refuser une double liberation. */
    if (kfree((void *)b) == 0)
        return -1;

    /* Refuser un pointeur interieur au bloc. */
    if (kfree((void *)(a + 1)) == 0)
        return -1;

    /* Refuser un pointeur hors du heap. */
    if (kfree((void *)(uintptr_t)0x00300000u) == 0)
        return -1;

    /* Reutiliser le bloc libere. */
    d = (volatile uint8_t *)kmalloc(96);

    if (!d || d != b)
        return -1;

    for (i = 0; i < 96u; ++i)
        d[i] = 0xDDu;

    /* Verifier que les blocs voisins
       n'ont pas ete modifies. */
    for (i = 0; i < 120u; ++i)
        if (a[i] != 0xAAu)
            return -1;

    for (i = 0; i < 80u; ++i)
        if (c[i] != 0xCCu)
            return -1;

    /* Liberer les allocations du test. */
    if (kfree((void *)a) != 0)
        return -1;

    if (kfree((void *)c) != 0)
        return -1;

    if (kfree((void *)d) != 0)
        return -1;

    /* Aucune nouvelle frame physique. */
    if (pmm_free_count() != before)
        return -1;

    return 0;
}
