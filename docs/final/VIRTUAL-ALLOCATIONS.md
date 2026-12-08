# Allouer une plage virtuelle continue

`pages[i]` contient une frame et, pour le premier élément d’une allocation, la taille exacte demandée. `vmalloc(n)` rejette zéro et les valeurs au-delà du Mio disponible avant l’arrondi en pages. La recherche d’un intervalle tient compte des PTE étrangères déjà occupées. Chaque frame acquise est mappée avec le droit d’écriture superviseur. Si une étape échoue, les pages préparées sont retirées dans l’ordre inverse.

```text
VA page A   VA page A+1   VA page A+2
    |             |              |
  frame 17      frame 54       frame 19    (exemple)
```

Un appel à `vsize(ptr)` sur la tête restitue la taille demandée. Les adresses intérieures ou absentes donnent zéro. `vfree(ptr)` prévalide la taille, les limites et la propriété de toute la plage avant de retirer une seule traduction. Une erreur de l’appelant rend −1. Une contradiction entre PTE et propriété est fatale. Le contrôle de fin protège aussi une allocation voisine contre une taille corrompue. La suite vmalloc teste notamment les tailles limites, la saturation du domaine et les retours arrière.

## Lecture du code

Source dans [vmalloc.c](../../src/memory/virtual/vmalloc.c).

### `vmalloc()`

```c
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
```

### `vsize()`

```c
size_t vsize(const void *ptr)
{
    uintptr_t address = (uintptr_t)ptr;

    if (address < VMALLOC_START || address >= VMALLOC_END ||
        address % PAGE_SIZE != 0u)
        return 0u;

    return pages[(address - VMALLOC_START) / PAGE_SIZE].size;
}
```

### `vfree()`

```c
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
```
