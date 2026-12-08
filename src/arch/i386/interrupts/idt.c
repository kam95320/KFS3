#include "interrupts.h"
#include "kernel/panic/panic.h"

struct table_register {
    uint16_t limit;
    uint32_t base;
} __attribute__((packed));

struct idt_gate {
    uint16_t low;
    uint16_t selector;
    uint16_t attributes;
    uint16_t high;
} __attribute__((packed));

static struct idt_gate idt[0x31];
void idt_set_gate(unsigned vector, void (*entry)(void), uint16_t attributes)
{
    uintptr_t address = (uintptr_t)entry;

    if (vector >= sizeof(idt) / sizeof(idt[0]))
        kernel_panic("IDT: vector out of range");
    idt[vector] = (struct idt_gate){address & 0xffffu, 0x08u,
                                   attributes, address >> 16};
}

void idt_load(void)
{
    const struct table_register idtr = {sizeof(idt) - 1u, (uintptr_t)idt};

    __asm__ volatile ("lidt %0" :: "m"(idtr) : "memory");
}

extern void (*const exception_vectors[32])(void);

void exceptions_init(void)
{
    for (unsigned i = 0; i < 32u; ++i)
        idt_set_gate(i, exception_vectors[i], 0x8e00u);
    idt_load();
}
