# Du bloc de huit octets au heap multipage

Le heap conserve une liste ordonnée d’en-têtes `{size, free, next}`. Le premier mapping contient un bloc libre de 4080 octets. L’en-tête occupe 12 octets, arrondis à 16 pour un alignement des données sur 8. `size` est la capacité utilisable. Elle peut dépasser la demande à cause de l’arrondi ou d’un reliquat trop court pour créer un autre bloc.

```text
[en-tête A][charge A][en-tête B][charge B] ... break
          ^ adresse retournée
```

`kmalloc(n)` cherche le premier bloc libre assez grand. Il le scinde si le reliquat peut contenir un en-tête et au moins 8 octets. Si aucun bloc ne convient, il calcule toute la croissance nécessaire en tenant compte du bloc de fin. `heap_map_pages` annule les mappings déjà installés si la dernière page est indisponible. Les liens ne changent qu’après succès de la transaction. Un test force une collision à la deuxième page de cette croissance.

`check_block` vérifie bornes, taille et adresse exacte du successeur avant de suivre la liste. Une corruption détectée déclenche le panic. `kfree` accepte uniquement le début d’un bloc occupé et fusionne les blocs libres adjacents. La mémoire physique reste dans le heap jusqu’à une réduction explicite par kbrk. Les voisins vivants gardent leur contenu. Les frames d’un grand bloc peuvent être éloignées, l’adresse rendue est virtuelle. Voir PMM pour les groupes physiquement contigus.

La suite heap vérifie fragmentation, épuisement physique, limite virtuelle et réutilisation. Les tests de kbrk exercent les cas où retirer une page couperait un bloc ou un en-tête.

## Lecture du code

Source dans [heap.c](../../src/memory/heap/heap.c).

### `check_block()`

```c
static void check_block(const heap_block_t *block)
{
    uintptr_t base = (uintptr_t)block;
    if (base < HEAP_START || base % HEAP_ALIGNMENT ||
        base > heap_mapped_end - HEAP_HEADER_SIZE - HEAP_ALIGNMENT)
        heap_halt("HEAP: invalid block header");
    if (block->free > 1u || !block->size || block->size % HEAP_ALIGNMENT ||
        block->size > heap_mapped_end - base - HEAP_HEADER_SIZE)
        heap_halt("HEAP: invalid block metadata");
    uintptr_t end = base + HEAP_HEADER_SIZE + block->size;
    if ((uintptr_t)block->next != (end == heap_mapped_end ? 0u : end))
        heap_halt("HEAP: invalid block link");
}
```

### `kmalloc()`

```c
void *kmalloc(size_t size)
{
    heap_block_t *block;
    heap_block_t *new_block;
    uint32_t aligned;
    uint32_t remaining;

    if (!heap_ready || size == 0u)
        return NULL;

    /* Verifier la capacite maximale du heap. */
    if (size > (size_t)(HEAP_END - HEAP_START -
                        HEAP_HEADER_SIZE))
        return NULL;

    /* Arrondir la taille au multiple de 8 superieur. */
    aligned = ((uint32_t)size + 7u) & ~7u;

    for (;;)
    {
        uint32_t needed = aligned + HEAP_HEADER_SIZE;
        block = heap_first;

        /* Rechercher un bloc libre suffisamment grand. */
        while (block != NULL)
        {
            check_block(block);
            if (!block->next && block->free && block->size < aligned)
                needed = aligned - block->size;
            if (block->free && block->size >= aligned)
            {
                remaining = block->size - aligned;

                /* Decouper le bloc si possible. */
                if (remaining >=
                    HEAP_HEADER_SIZE + HEAP_ALIGNMENT)
                {
                    new_block = (heap_block_t *)
                        ((uintptr_t)block +
                         HEAP_HEADER_SIZE + aligned);

                    new_block->size =
                        remaining - HEAP_HEADER_SIZE;

                    new_block->free = 1u;
                    new_block->next = block->next;

                    block->next = new_block;
                    block->size = aligned;
                }

                block->free = 0u;

                return (void *)
                    ((uintptr_t)block + HEAP_HEADER_SIZE);
            }

            block = block->next;
        }

        /*
         * Aucun bloc disponible.
         * Demander une nouvelle page au heap.
         */
        if (heap_grow((needed + PAGE_SIZE - 1u) / PAGE_SIZE) != 0)
            return NULL;
    }
}
```

### `kfree()`

```c
int kfree(void *ptr)
{
    heap_block_t *block;
    uintptr_t address;

    if (!heap_ready || ptr == NULL)
        return -1;

    address = (uintptr_t)ptr;

    /* Ne jamais accepter un pointeur hors du heap. */
    if (address < HEAP_START + HEAP_HEADER_SIZE ||
        address >= heap_mapped_end)
        return -1;

    block = heap_first;

    while (block != NULL)
    {
        uintptr_t data_address;

        check_block(block);
        data_address =
            (uintptr_t)block + HEAP_HEADER_SIZE;

        /* Le pointeur doit correspondre
           exactement au debut d'un bloc. */
        if (data_address == address)
        {
            /* Refuser une double liberation. */
            if (block->free)
                return -1;

            block->free = 1u;

            heap_coalesce();

            return 0;
        }

        block = block->next;
    }

    return -1;
}
```

### `ksize()`

```c
size_t ksize(const void *ptr)
{
    heap_block_t *block;

    if (!heap_ready || ptr == NULL)
        return 0u;

    block = heap_first;

    while (block != NULL)
    {
        uintptr_t data_address;

        check_block(block);
        data_address =
            (uintptr_t)block + HEAP_HEADER_SIZE;

        if (data_address == (uintptr_t)ptr)
        {
            if (block->free)
                return 0u;

            return (size_t)block->size;
        }

        block = block->next;
    }

    return 0u;
}
```
