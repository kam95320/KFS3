#include "privilege_probe.h"

struct table_register {
    uint16_t limit;
    uint32_t base;
} __attribute__((packed));

static uint64_t test_gdt[8];
static uint32_t tss[26];
static uint32_t fault_stack[1024] __attribute__((aligned(16)));
static struct table_register original_gdt;

void probe_load_tss(void)
{
    uint32_t base = (uintptr_t)tss;
    struct table_register gdtr = {sizeof(test_gdt) - 1u, (uintptr_t)test_gdt};
    const volatile uint64_t *current;
    unsigned i;

    __asm__ volatile ("sgdt %0" : "=m"(original_gdt));
    current = (const volatile uint64_t *)(uintptr_t)original_gdt.base;
    for (i = 0; i < 7; ++i)
        test_gdt[i] = current[i];

    tss[1] = (uintptr_t)(fault_stack + 1024);
    tss[2] = 0x18u;
    tss[25] = (uint32_t)sizeof(tss) << 16;
    test_gdt[7] = (sizeof(tss) - 1u) | ((uint64_t)(base & 0xffffffu) << 16) |
                  ((uint64_t)0x89u << 40) | ((uint64_t)(base >> 24) << 56);
    __asm__ volatile ("lgdt %0; ltr %%ax" :: "m"(gdtr), "a"(0x38u) : "memory");
}

void probe_restore_gdt(void)
{
    __asm__ volatile ("lgdt %0" :: "m"(original_gdt) : "memory");
}

uint32_t probe_tss_stack(void)
{
    return (uintptr_t)(fault_stack + 1024);
}

uint32_t probe_tss_base(void)
{
    return (uintptr_t)tss;
}
