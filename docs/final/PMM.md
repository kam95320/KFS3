# Réserver, prêter et rendre la RAM

`pmm_init(magic, mbi_phys)` vérifie la signature, les limites de lecture de la mmap et les longueurs de ses entrées. Le premier passage libère les frames entièrement contenues dans la RAM utilisable. Le second réserve chaque frame qui touche une région indisponible. Il réserve ensuite mémoire basse, noyau et champs Multiboot utilisés, y compris les octets de commande consultés après pagination. Le GRUB livré ne charge aucun module additionnel.

```text
réservée   used=1 allocated=0
disponible used=0 allocated=0  -> frame_alloc -> used=1 allocated=1
                                      frame_free <- dernier mapping retiré
```

`free_frames` compte les bits libres. `frame_free(pa)` refuse une frame réservée, non alignée, un membre de groupe, une propriété logicielle ou un alias dynamique. Un mapping superviseur de bas niveau peut couvrir une adresse physique externe au pool. Le PMM saute une frame ainsi référencée. L’UMM conserve son refus historique si son premier candidat a déjà un alias.

`phys_alloc(bytes)` recherche un intervalle de frames consécutives. Il publie la réservation en une fois. `run_sizes[first]` vaut la taille demandée et les continuations valent UINT32_MAX. Ce tableau coûte 10 240 octets de BSS. `phys_size` accepte la base exacte. `phys_free` vérifie toutes les continuations et l’absence de traduction dynamique avant la première restitution. Le consommateur peut mapper temporairement une frame du groupe, puis doit la démapper. L’adresse de retour est physique, son accès au-delà de 4 Mio demande un mapping. Un échec par fragmentation reste possible avec suffisamment de frames libres au total.

La suite PMM épuise et reconstitue le pool. `PHYSICAL RUN` vérifie un groupe sur deux pages, la taille et la protection des membres, le refus de restitution sous mapping, puis les compteurs. Les contrôles et les balayages privilégient la simplicité pour 2560 frames maximum.

## Lecture du code

Source dans [pmm.c](../../src/memory/pmm/pmm.c).

### `frame_alloc()`

```c
uint32_t frame_alloc(void)
{
    uint32_t first = frame_first_free();
    if (!first)
        return 0u;
    for (unsigned i = first / PMM_PAGE_SIZE; i < PMM_FRAME_COUNT; ++i)
    {
        if (bit_get(used_bitmap, i) || vmm_find_dynamic_alias(i * PMM_PAGE_SIZE, 0u))
            continue;
        bit_set(used_bitmap, i);
        bit_set(allocated_bitmap, i);
        --free_frames;
        return i * PMM_PAGE_SIZE;
    }
    return 0u;
}
```

### `frame_free()`

```c
int frame_free(uint32_t phys_addr)
{
    uint32_t index;

    if (!frame_is_allocated(phys_addr) || run_sizes[phys_addr / PMM_PAGE_SIZE] ||
        user_owns_frame(phys_addr) ||
        heap_owns_frame(phys_addr) || vmalloc_owns_frame(phys_addr) ||
        vbrk_owns_frame(phys_addr) || vmm_find_dynamic_alias(phys_addr, 0u))
        return -1;

    index = phys_addr / PMM_PAGE_SIZE;
    bit_clear(allocated_bitmap, index);
    bit_clear(used_bitmap, index);
    ++free_frames;

    return 0;
}
```

### `phys_alloc()`

```c
uint32_t phys_alloc(uint32_t bytes)
{
    if (!initialized || !bytes || bytes > PMM_PHYS_LIMIT)
        return 0u;
    uint32_t needed = (bytes + PMM_PAGE_SIZE - 1u) / PMM_PAGE_SIZE;
    uint32_t consecutive = 0u;
    for (uint32_t i = 0u; i < PMM_FRAME_COUNT; ++i)
    {
        if (bit_get(used_bitmap, i) || vmm_find_dynamic_alias(i * PMM_PAGE_SIZE, 0u))
        {
            consecutive = 0u;
            continue;
        }
        if (++consecutive < needed)
            continue;
        uint32_t first = i + 1u - needed;
        for (uint32_t j = first; j <= i; ++j)
        {
            bit_set(used_bitmap, j);
            bit_set(allocated_bitmap, j);
            run_sizes[j] = j == first ? bytes : UINT32_MAX;
        }
        free_frames -= needed;
        return first * PMM_PAGE_SIZE;
    }
    return 0u;
}
```

### `phys_size()`

```c
uint32_t phys_size(uint32_t base)
{
    if (!frame_is_allocated(base))
        return 0u;
    uint32_t size = run_sizes[base / PMM_PAGE_SIZE];
    return size == UINT32_MAX ? 0u : size;
}
```

### `phys_free()`

```c
int phys_free(uint32_t base)
{
    uint32_t bytes = phys_size(base);
    if (!bytes)
        return -1;
    if (bytes > PMM_PHYS_LIMIT - base)
        kernel_panic("PMM: invalid physical allocation size");
    uint32_t first = base / PMM_PAGE_SIZE;
    uint32_t end = first + (bytes + PMM_PAGE_SIZE - 1u) / PMM_PAGE_SIZE;
    for (uint32_t i = first; i < end; ++i)
    {
        if (!frame_is_allocated(i * PMM_PAGE_SIZE) ||
            (i != first && run_sizes[i] != UINT32_MAX))
            kernel_panic("PMM: invalid physical allocation");
        if (vmm_find_dynamic_alias(i * PMM_PAGE_SIZE, 0u))
            return -1;
    }
    if (end < PMM_FRAME_COUNT && run_sizes[end] == UINT32_MAX)
        kernel_panic("PMM: truncated physical allocation");
    for (uint32_t i = first; i < end; ++i)
    {
        run_sizes[i] = 0u;
        bit_clear(allocated_bitmap, i);
        bit_clear(used_bitmap, i);
    }
    free_frames += end - first;
    return 0;
}
```
