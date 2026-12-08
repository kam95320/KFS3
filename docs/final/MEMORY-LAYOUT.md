# Lire la carte des adresses

Les intervalles virtuels ci-dessous ont une borne supérieure exclue. Les constantes vivent dans `memory/paging/paging.h`, `memory/virtual/vmalloc.h` et `memory/heap/heap.h` sous `src/`.

```text
00000000 ┌ identity superviseur RW (4 Mio)
00000800 │ GDT               000B8000 VGA
00100000 │ ELF, pile et BSS
00400000 ├ vmalloc (256 pages)
00500000 ├ vbrk    (256 pages)
00600000 ├ heap    (511 pages)
007FF000 ├ scratch (1 page)
00800000 ├ UMM     (1024 pages)
00C00000 └ fin des plages dynamiques
```

Dans la carte physique, les adresses disponibles proviennent de la mmap Multiboot, intersectée avec [1 Mio, 10 Mio[. La machine à 3 Mio peut utiliser une adresse **virtuelle** à 8 Mio en y mappant une frame accessible. L’identity map décrit la traduction sur 4 Mio même si une partie de cet intervalle ne correspond pas à de la RAM. La présence d’une PTE ne suffit donc jamais à déterminer la RAM allouable.

Le début de la table et le numéro de frame sont des adresses physiques. Les bits 31..22, 21..12, 11..0 de l’adresse linéaire sélectionnent respectivement PDE, PTE et déplacement. Les pages de la BSS contenant les tables sont couvertes par la réservation de l’image. `GLOBAL PERMISSIONS` balaie les 1024 entrées de chaque région à l’initialisation. Le rapport donne les adresses liées mesurées pour cet ELF.

## Lecture du code

Source dans [paging.c](../../src/memory/paging/paging.c).

### `paging_prepare()`

```c
int paging_prepare(void)
{
    uint32_t i;

    for (i = 0; i < PAGE_ENTRIES; ++i)
    {
        page_directory[i] = 0;
        first_page_table[i] = 0;
        second_page_table[i] = 0;
        user_page_table[i] = 0;
    }

    /* Identity mapping des 4 premiers Mio. */
    for (i = 0; i < PAGE_ENTRIES; ++i)
    {
        first_page_table[i] =
            (i * PAGE_SIZE) |
            PAGE_PRESENT |
            PAGE_WRITABLE;
    }

    /* Identity mapping kernel. */
    page_directory[0] =
        (uint32_t)(uintptr_t)first_page_table |
        PAGE_PRESENT |
        PAGE_WRITABLE;

    /* Memoire dynamique kernel. */
    page_directory[1] =
        (uint32_t)(uintptr_t)second_page_table |
        PAGE_PRESENT |
        PAGE_WRITABLE;

    /* Espace utilisateur. */
    page_directory[2] =
        (uint32_t)(uintptr_t)user_page_table |
        PAGE_PRESENT |
        PAGE_WRITABLE |
        PAGE_USER;

    /* Verification des alignements. */
    if (((uintptr_t)page_directory & 0xFFFu) != 0)
        return -1;

    if (((uintptr_t)first_page_table & 0xFFFu) != 0)
        return -1;

    if (((uintptr_t)second_page_table & 0xFFFu) != 0)
        return -1;

    if (((uintptr_t)user_page_table & 0xFFFu) != 0)
        return -1;

    /* Verification des PDE. */
    if (page_directory[0] !=
        ((uint32_t)(uintptr_t)first_page_table | 3u))
        return -1;

    if (page_directory[1] !=
        ((uint32_t)(uintptr_t)second_page_table | 3u))
        return -1;

    if (page_directory[2] !=
        ((uint32_t)(uintptr_t)user_page_table | 7u))
        return -1;

    /* Verification de l'identity mapping. */
    if (first_page_table[0] != 0x00000003u)
        return -1;

    if (first_page_table[184] != 0x000B8003u)
        return -1;

    if (first_page_table[256] != 0x00100003u)
        return -1;

    if (first_page_table[1023] != 0x003FF003u)
        return -1;

    if (second_page_table[0] != 0u)
        return -1;

    /* L'espace utilisateur doit etre vide. */
    for (i = 0; i < PAGE_ENTRIES; ++i)
    {
        if (user_page_table[i] != 0u)
            return -1;
    }

    return 0;
}
```
