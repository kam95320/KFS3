#include "demo.h"
#include "drivers/vga/vga.h"
#include "kernel/panic/panic.h"
#include "memory/heap/heap.h"
#include "memory/pmm/pmm.h"
#include "memory/user/user_memory.h"
#include "memory/virtual/vmalloc.h"
#include "memory/vmm/vmm.h"

int boot_option(unsigned boot_info, const char *option)
{
    const unsigned *mbi = (const unsigned *)(uintptr_t)boot_info;
    if (boot_info > VMM_START - 20u || !(mbi[0] & 4u) ||
        !mbi[4] || mbi[4] > VMM_START - 256u)
        return 0;
    const char *line = (const char *)(uintptr_t)mbi[4];
    unsigned start = 0;
    for (unsigned i = 0; i < 256u; ++i)
    {
        if (line[i] != ' ' && line[i] != 0)
            continue;
        unsigned n = 0;
        while (start + n < i && option[n] && option[n] == line[start + n])
            ++n;
        if (!option[n] && start + n == i)
            return 1;
        if (!line[i])
            break;
        start = i + 1u;
    }
    return 0;
}

void memory_demo(void)
{
    uint32_t cr0, pa, free_before;
    if (heap_init())
        kernel_panic("demo heap init");
    free_before = pmm_free_count();
    uint32_t frame = phys_alloc(5000u);
    void *block = kmalloc(64), *area = vmalloc(5000);
    if (phys_size(frame) != 5000u || !block || !area || user_page_alloc(USER_START, PAGE_USER) ||
        vmm_get_physical(USER_START, &pa))
        kernel_panic("demo allocation");
    __asm__ volatile ("mov %%cr0,%0" : "=r"(cr0));
    vga_clear();
    vga_put_text_color("KFS3 MEMORY", 0, VGA_WHITE);
    vga_print_hex_color("CR0 ", cr0, 1, VGA_WHITE);
    vga_print_hex_color("PMM free before ", free_before, 2, VGA_WHITE);
    vga_print_hex_color("physical frame ", frame, 3, VGA_WHITE);
    vga_print_hex_color("ksize ", ksize(block), 4, VGA_WHITE);
    vga_print_hex_color("vmalloc VA ", (uintptr_t)area, 5, VGA_WHITE);
    vga_print_hex_color("vsize ", vsize(area), 6, VGA_WHITE);
    vga_print_hex_color("user RO frame ", pa, 7, VGA_WHITE);
    if (user_page_free(USER_START) || vfree(area) || kfree(block) || phys_free(frame) ||
        kbrk(PAGE_SIZE) == (void *)-1 || kbrk(-(int)PAGE_SIZE) == (void *)-1 ||
        vbrk(PAGE_SIZE) == (void *)-1 || vbrk(-(int)PAGE_SIZE) == (void *)-1 ||
        vmalloc(0) || pmm_free_count() != free_before)
        kernel_panic("demo restitution");
    vga_put_text_color("Breaks restored, zero size rejected, frames returned", 640, VGA_WHITE);
}
