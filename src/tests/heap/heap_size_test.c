
#include "memory/heap/heap.h"
#include "memory/pmm/pmm.h"

#include <stdint.h>
#include <stddef.h>

int heap_test_size_coalesce(void)
{
    uint8_t *a;
    uint8_t *b;
    uint8_t *c;
    uint8_t *d;
    uint8_t *p;
    uint32_t before;
    uint32_t i;

    if (!heap_is_ready())
        return -1;

    before = pmm_free_count();

    /* Test 1 : verifier ksize. */
    p = (uint8_t *)kmalloc(100);

    if (p == NULL)
        return -1;

    if (ksize(p) != 104u)
        return -1;

    if (ksize(p + 1) != 0u)
        return -1;

    if (ksize(NULL) != 0u)
        return -1;

    if (kfree(p) != 0)
        return -1;

    if (ksize(p) != 0u)
        return -1;

    /* Test 2 : preparer trois blocs. */
    a = (uint8_t *)kmalloc(120);
    b = (uint8_t *)kmalloc(160);
    c = (uint8_t *)kmalloc(80);

    if (!a || !b || !c)
        return -1;

    /* Proteger les donnees du bloc voisin. */
    for (i = 0; i < 80u; ++i)
        c[i] = 0xCCu;

    /* Liberer deux blocs consecutifs. */
    if (kfree(a) != 0)
        return -1;

    if (kfree(b) != 0)
        return -1;

    /*
     * Sans fusion, aucun des deux blocs
     * n'est assez grand pour 256 octets.
     *
     * Avec fusion, 120 + 16 + 160 = 296.
     */
    d = (uint8_t *)kmalloc(256);

    if (d == NULL)
        return -1;

    /* La nouvelle allocation reutilise
       le debut du premier bloc. */
    if (d != a)
        return -1;

    if (ksize(d) < 256u)
        return -1;

    for (i = 0; i < 256u; ++i)
        d[i] = 0xDDu;

    /* Le bloc C doit etre intact. */
    for (i = 0; i < 80u; ++i)
    {
        if (c[i] != 0xCCu)
            return -1;
    }

    if (kfree(d) != 0)
        return -1;

    if (kfree(c) != 0)
        return -1;

    /* Aucune nouvelle frame physique. */
    if (pmm_free_count() != before)
        return -1;

    return 0;
}
