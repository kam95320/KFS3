#include "heap.h"
#include "paging.h"
#include "pmm.h"
#include "vmm.h"

#include <stdint.h>
#include <stddef.h>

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

static uint32_t heap_frame;
static uint32_t heap_mapped_end;
static int heap_ready;
static heap_block_t *heap_first;

static int heap_grow(void);


int heap_init(void)
{
    uint32_t phys;
    uint32_t mapped;

    if (heap_ready)
        return -1;
    
    
    if (vmm_get_physical(HEAP_START, &mapped) == 0)
        return -1;

    phys = frame_alloc();

    if (phys == 0u)
        return -1;

    if (vmm_map_page(HEAP_START, phys,
                     PAGE_WRITABLE) != 0)
    {
        frame_free(phys);
        return -1;
    }

    if (vmm_get_physical(HEAP_START, &mapped) != 0 ||
        mapped != phys)
    {
        vmm_unmap_page(HEAP_START);
        frame_free(phys);
        return -1;
    }

    heap_frame = phys;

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
        block = heap_first;

        /* Rechercher un bloc libre suffisamment grand. */
        while (block != NULL)
        {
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
        if (heap_grow() != 0)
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

        next = block->next;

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


/*
 * Agrandit le heap d'une page de 4 Kio.
 *
 * Retourne 0 en cas de succes,
 * -1 en cas d'echec.
 */
static int heap_grow(void)
{
    heap_block_t *last;
    heap_block_t *new_block;
    uint32_t phys;
    uint32_t virt;

    if (!heap_ready)
        return -1;

    /* Limite superieure exclusive du heap. */
    if (heap_mapped_end >= HEAP_END)
        return -1;

    virt = heap_mapped_end;

    /* Obtenir une nouvelle frame physique. */
    phys = frame_alloc();

    if (phys == 0u)
        return -1;

    /* Creer le mapping virtuel. */
    if (vmm_map_page(virt, phys, PAGE_WRITABLE) != 0)
    {
        frame_free(phys);
        return -1;
    }

    /* Rechercher le dernier bloc. */
    last = heap_first;

    while (last->next != NULL)
        last = last->next;

    if (last->free)
    {
        /*
         * Le dernier bloc est libre.
         * L'etendre sur la nouvelle page.
         */
        last->size += PAGE_SIZE;
    }
    else
    {
        /*
         * Le dernier bloc est occupe.
         * Creer un bloc libre dans
         * la nouvelle page.
         */
        new_block = (heap_block_t *)(uintptr_t)virt;

        new_block->size =
            PAGE_SIZE - HEAP_HEADER_SIZE;

        new_block->free = 1u;
        new_block->next = NULL;

        last->next = new_block;
    }

    heap_mapped_end += PAGE_SIZE;

    return 0;
}





