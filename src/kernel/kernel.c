#include <stdint.h>
#include "arch/i386/gdt.h"
#include "arch/i386/stack.h"
#include "memory/paging/paging.h"
#include "memory/pmm/pmm.h"
#include "memory/vmm/vmm.h"
#include "memory/heap/heap.h"

extern int heap_test_initial_page(void);
extern int pmm_test_exhaustion(void);
extern int heap_test_alloc(void);
extern int heap_test_free(void);
extern int heap_test_size_coalesce(void);
extern int heap_test_stress(void);
#ifdef VMM_TEST
extern void vmm_test_run(void) __attribute__((noreturn));
extern void vmm_test_boot_failure(void);
#endif

#ifdef HEAP_TEST
#include "tests/heap/heap_test_output.h"
#endif

#ifdef VMALLOC_TEST
extern void vmalloc_test_run(void) __attribute__((noreturn));
extern void vmalloc_test_boot_failure(void) __attribute__((noreturn));
#endif

#if defined(PMM_TEST) || defined(VBRK_TEST) || defined(KBRK_TEST) || defined(KBRK_FATAL_TEST)
#include "tests/common/kernel_test_output.h"
#endif

#if defined(VBRK_TEST) || defined(KBRK_TEST) || defined(KBRK_FATAL_TEST)
extern void brk_test_run(void) __attribute__((noreturn));
#endif

#define MULTIBOOT_BOOTLOADER_MAGIC 0x2BADB002u

extern void paging_enable(uint32_t directory_phys);

static void __attribute__((noreturn)) kernel_halt(void)
{
#ifdef VMM_TEST
    vmm_test_boot_failure();
#elif defined(HEAP_TEST)
    heap_test_report("KERNEL TEST FAIL\n");
    heap_test_port(0xf4, 0x11);
#elif defined(VMALLOC_TEST)
    vmalloc_test_boot_failure();
#elif defined(PMM_TEST) || defined(VBRK_TEST) || defined(KBRK_TEST) || defined(KBRK_FATAL_TEST)
    test_report("KERNEL TEST FAIL\n");
    test_exit(0x11);
#endif
    for (;;)
        __asm__ volatile ("cli; hlt" ::: "memory");
}

void kernel_main(unsigned int magic, unsigned int boot_info)
{
    uint32_t first;
    uint32_t second;
    uint32_t before;

    if (magic != MULTIBOOT_BOOTLOADER_MAGIC)
        kernel_halt();

    /* Initialiser la gestion physique avant la pagination. */
    if (pmm_init(magic, boot_info) != 0)
        kernel_halt();

#ifdef PMM_TEST
    TEST_START("ALLOCATION");
#endif
    /* Test d'allocation de deux frames. */
    before = pmm_free_count();

    first = frame_alloc();
    second = frame_alloc();

    if (!first || !second || first == second)
        kernel_halt();

    if (pmm_free_count() != before - 2u)
        kernel_halt();

    /* Tester la liberation et la reutilisation. */
    if (frame_free(first) != 0)
        kernel_halt();

    if (frame_alloc() != first)
        kernel_halt();

    /* Tester la protection contre une double liberation. */
    if (frame_free(first) != 0)
        kernel_halt();

    if (frame_free(first) == 0)
        kernel_halt();

    if (frame_free(second) != 0)
        kernel_halt();

    if (pmm_free_count() != before)
        kernel_halt();

#ifdef PMM_TEST
    TEST_PASS("ALLOCATION");
    TEST_START("RELEASE GUARDS");
#endif

    /* AJOUT 1 : refuser de liberer une frame reservee au noyau. */
    if (frame_free(0x00108000u) == 0)
        kernel_halt();

    /* AJOUT 2 : refuser une adresse non alignee sur 4 Kio. */
    if (frame_free(0x0010B001u) == 0)
            kernel_halt();

    /* AJOUT 3 : verifier que le compteur reste inchange. */
    if (pmm_free_count() != before)
            kernel_halt();

#ifdef PMM_TEST
    TEST_PASS("RELEASE GUARDS");
#endif

    /* CODE EXISTANT : conserver ici. */
    if (paging_prepare() != 0)
            kernel_halt();
#ifndef VMM_TEST
#ifdef PMM_TEST
    TEST_START("EXHAUSTION");
#endif
    /* Tester l'epuisement et la restitution des frames. */
    if (pmm_test_exhaustion() != 0)
        kernel_halt();

#endif
#ifdef PMM_TEST
    TEST_PASS("EXHAUSTION");
    test_exit(0x10);
#endif
    paging_enable(paging_directory_phys());
    gdt_test();
    stack_dump();

#if defined(VBRK_TEST) || defined(KBRK_TEST) || defined(KBRK_FATAL_TEST)
    brk_test_run();
#elif defined(VMM_TEST)
    vmm_test_run();
#else
    if (vmm_test_basic() != 0)
        kernel_halt();

    if (vmm_test_duplicate() != 0)
        kernel_halt();

    /* Module 5 : initialisation du heap. */
    before = pmm_free_count();

    if (heap_init() != 0)
        kernel_halt();

    /* Une frame physique supplementaire utilisee. */
    if (pmm_free_count() != before - 1u)
        kernel_halt();

    if (heap_test_initial_page() != 0)
        kernel_halt();

    if (heap_test_alloc() != 0)
            kernel_halt();

    if (heap_test_free() != 0)
            kernel_halt();

    if (heap_test_size_coalesce() != 0)
            kernel_halt();

    if (heap_test_grow() != 0)
            kernel_halt();

#ifdef HEAP_TEST
    heap_test_report("REGRESSIONS PASS\n");
#endif
#ifdef VMALLOC_TEST
    vmalloc_test_run();
#else
    if (heap_test_stress() != 0)
        kernel_halt();
#endif

#ifdef HEAP_TEST
    heap_test_report("HEAP PASS\n");
    heap_test_port(0xf4, 0x10);
#endif
#endif
}
