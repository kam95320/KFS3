#include "kernel/panic/panic.h"
#include "heap.h"
#include "memory/paging/paging.h"
#include "memory/pmm/pmm.h"
#include "memory/vmm/vmm.h"

#include <stdint.h>
#include <stddef.h>
#include "drivers/vga/vga.h"
#define HEAP_ALIGNMENT 8u

typedef struct heap_block
{
    uint32_t size;
    uint32_t free;
    struct heap_block *next;
} heap_block_t;

#define HEAP_HEADER_SIZE \
    ((sizeof(heap_block_t) + HEAP_ALIGNMENT - 1u) \
     & ~(HEAP_ALIGNMENT - 1u))

static uint32_t heap_frames[(HEAP_END - HEAP_START) / PAGE_SIZE];
static uint32_t heap_mapped_end;
static int heap_ready;
static heap_block_t *heap_first;
static int heap_grow(uint32_t count);


#ifdef KBRK_FATAL_TEST
extern void heap_test_fatal(const char *message) __attribute__((noreturn));
#endif

static void __attribute__((noreturn)) heap_halt(const char *message)
{
    vga_put_text_color(message, 0u, VGA_LIGHT_RED);

#ifdef KBRK_FATAL_TEST
    heap_test_fatal(message);
#endif
    kernel_panic(message);
}

static uint32_t *heap_owned_frame(uint32_t virt)
{
    return &heap_frames[(virt - HEAP_START) / PAGE_SIZE];
}

static void heap_check_mapping(uint32_t virt)
{
    uint32_t phys;

    if (vmm_get_physical(virt, &phys) != 0 ||
        phys != *heap_owned_frame(virt) || !frame_is_allocated(phys))
        heap_halt("HEAP: inconsistent mapping");
}

static int heap_map_page(uint32_t virt)
{
    uint32_t *owned = heap_owned_frame(virt);
    uint32_t phys;

    if (*owned != 0u)
        heap_halt("HEAP: stale frame ownership");

    phys = frame_alloc();
    if (phys == 0u)
        return -1;

    if (vmm_map_page(virt, phys, PAGE_WRITABLE) != 0)
    {
        if (frame_free(phys) != 0)
            heap_halt("HEAP: unmapped frame release failed");
        return -1;
    }

    *owned = phys;
    heap_check_mapping(virt);
    return 0;
}

static void heap_release_page(uint32_t virt)
{
    uint32_t *owned = heap_owned_frame(virt);

    heap_check_mapping(virt);
    if (vmm_unmap_page(virt) != 0)
        heap_halt("HEAP: unmap failed");
    uint32_t phys = *owned;
    *owned = 0u;
    if (frame_free(phys) != 0)
        heap_halt("HEAP: frame release failed");
}

int heap_init(void)
{
    if (heap_ready || heap_map_page(HEAP_START) != 0)
        return -1;

    /* Initialiser un grand bloc libre. */
    heap_first = (heap_block_t *)(uintptr_t)HEAP_START;

    heap_first->size = PAGE_SIZE - HEAP_HEADER_SIZE;
    heap_first->free = 1u;
    heap_first->next = NULL;

    heap_ready = 1;
    heap_mapped_end = HEAP_START + PAGE_SIZE;

    return 0;
}

int heap_is_ready(void)
{
    return heap_ready;
}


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



static void heap_coalesce(void)
{
    heap_block_t *block;

    block = heap_first;

    while (block != NULL && block->next != NULL)
    {
        heap_block_t *next;
        uintptr_t expected_next;

        check_block(block);
        next = block->next;
        check_block(next);

        expected_next =
            (uintptr_t)block +
            HEAP_HEADER_SIZE +
            block->size;

        if (block->free &&
            next->free &&
            (uintptr_t)next == expected_next)
        {
            block->size +=
                HEAP_HEADER_SIZE + next->size;

            block->next = next->next;

            /*
             * Ne pas avancer :
             * un troisieme bloc pourrait
             * egalement etre libre.
             */
        }
        else
        {
            block = block->next;
        }
    }
}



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

static void heap_unmap_pages(uint32_t begin, uint32_t end)
{
    while (end > begin)
    {
        end -= PAGE_SIZE;
        heap_release_page(end);
    }
}

static int heap_map_pages(uint32_t count)
{
    uint32_t end = heap_mapped_end;

    for (uint32_t i = 0u; i < count; ++i)
    {
        if (heap_map_page(end) != 0)
        {
            heap_unmap_pages(heap_mapped_end, end);
            return -1;
        }
        end += PAGE_SIZE;
    }

    return 0;
}

/* Verifier les pages avant de lire les en-tetes qu'elles contiennent. */
static heap_block_t *heap_find_last(heap_block_t **previous)
{
    heap_block_t *block = heap_first;

    for (uint32_t virt = HEAP_START; virt < heap_mapped_end; virt += PAGE_SIZE)
        heap_check_mapping(virt);

    if (previous != NULL)
        *previous = NULL;

    for (;;)
    {
        check_block(block);
        if (!block->next)
            return block;

        if (previous != NULL)
            *previous = block;
        block = block->next;
    }
}

/*
 * Agrandit le heap de count pages.
 *
 * Retourne 0 en cas de succes,
 * -1 en cas d'echec.
 */

static int heap_grow(uint32_t count)
{
    heap_block_t *last;
    heap_block_t *new_block;
    uint32_t growth;

    if (!heap_ready || count == 0u)
        return -1;

    if (count > (HEAP_END - heap_mapped_end) / PAGE_SIZE)
        return -1;

    growth = count * PAGE_SIZE;

    last = heap_find_last(NULL);
    if (heap_map_pages(count) != 0)
        return -1;

    if (last->free)
    {
        last->size += growth;
    }
    else
    {
        new_block = (heap_block_t *)(uintptr_t)heap_mapped_end;

        new_block->size = growth - HEAP_HEADER_SIZE;
        new_block->free = 1u;
        new_block->next = NULL;

        last->next = new_block;
    }

    heap_mapped_end += growth;

    return 0;
}

static int heap_can_shrink(const heap_block_t *last, uint32_t target)
{
    uintptr_t block_start = (uintptr_t)last;

    if (!last->free || target < block_start)
        return 0;

    /* Supprimer le bloc entier ou conserver un en-tete et une charge utile. */
    return target == block_start ||
           target - block_start >= HEAP_HEADER_SIZE + HEAP_ALIGNMENT;
}

static int heap_shrink(uint32_t count)
{
    heap_block_t *last;
    heap_block_t *previous;
    uint32_t target;
    uint32_t reduction;

    if (!heap_ready || count == 0u)
        return -1;

    if (count > (heap_mapped_end - HEAP_START
                 - PAGE_SIZE) / PAGE_SIZE)
        return -1;

    reduction = count * PAGE_SIZE;
    target = heap_mapped_end - reduction;

    last = heap_find_last(&previous);

    if (!heap_can_shrink(last, target))
        return -1;

    if (target == (uintptr_t)last)
    {
        /* La premiere page est conservee, donc last a un predecesseur. */
        previous->next = NULL;
    }
    else
    {
        last->size = target - (uintptr_t)last
                     - HEAP_HEADER_SIZE;
    }

    heap_unmap_pages(target, heap_mapped_end);

    heap_mapped_end = target;

    return 0;
}

void *kbrk(int32_t increment)
{
    uint32_t old_break;
    uint32_t count;
    uint32_t decrease;

    if (!heap_ready)
        return (void *)-1;

    old_break = heap_mapped_end;

    if (increment == 0)
        return (void *)(uintptr_t)old_break;

    if (increment % (int32_t)PAGE_SIZE != 0)
        return (void *)-1;

    if (increment > 0)
    {
        count = (uint32_t)increment / PAGE_SIZE;

        if (heap_grow(count) != 0)
            return (void *)-1;
    }
    else
    {
        decrease = 0u - (uint32_t)increment;
        count = decrease / PAGE_SIZE;

        if (heap_shrink(count) != 0)
            return (void *)-1;
    }

    return (void *)(uintptr_t)old_break;
}

int heap_owns_frame(uint32_t phys)
{
    for (unsigned i = 0u; i < (HEAP_END - HEAP_START) / PAGE_SIZE; ++i)
        if (phys != 0u && heap_frames[i] == phys)
            return 1;
    return 0;
}
