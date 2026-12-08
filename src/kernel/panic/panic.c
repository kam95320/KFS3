#include "panic.h"
#include "arch/i386/interrupts/interrupts.h"
#include "drivers/vga/vga.h"

static volatile unsigned panicking;

static __attribute__((noreturn)) void stop_cpu(void)
{
    for (;;)
        __asm__ volatile ("cli; hlt" ::: "memory");
}

static void begin_panic(const char *reason)
{
    __asm__ volatile ("cli" ::: "memory");
    if (panicking)
        stop_cpu();
    panicking = 1u;
    vga_put_text_color("KERNEL PANIC", 0u, VGA_LIGHT_RED);
    vga_put_text_color(reason, 80u, VGA_LIGHT_RED);
}

void kernel_panic(const char *reason)
{
    begin_panic(reason);
    stop_cpu();
}

void __attribute__((noreturn)) exception_panic(const struct trap_frame *f)
{
    uint32_t cr2;
    __asm__ volatile ("mov %%cr2,%0" : "=r"(cr2));
    begin_panic(f->vector == 14u ? "Page fault" :
                f->vector == 13u ? "General protection" :
                f->vector == 6u ? "Invalid opcode" : "Processor exception");
    vga_print_hex_color("VECTOR ", f->vector, 2u, VGA_LIGHT_RED);
    vga_print_hex_color("ERROR ", f->error, 3u, VGA_LIGHT_RED);
    vga_print_hex_color("EIP ", f->eip, 4u, VGA_LIGHT_RED);
    vga_print_hex_color("CS ", f->cs & 0xffffu, 5u, VGA_LIGHT_RED);
    vga_print_hex_color("EFLAGS ", f->eflags, 6u, VGA_LIGHT_RED);
    if (f->vector == 14u)
    {
        vga_print_hex_color("CR2 ", cr2, 7u, VGA_LIGHT_RED);
        vga_put_text_color(f->error & 1u ? "protection" : "absent", 640u, VGA_LIGHT_RED);
        vga_put_text_color(f->error & 2u ? "write" : "read", 655u, VGA_LIGHT_RED);
        vga_put_text_color(f->error & 4u ? "user" : "supervisor", 663u, VGA_LIGHT_RED);
        if (f->error & 8u)
            vga_put_text_color("reserved bit", 680u, VGA_LIGHT_RED);
    }
    if ((f->cs & 3u) == 3u)
    {
        const struct user_trap_frame *user = (const struct user_trap_frame *)f;
        vga_print_hex_color("USER ESP ", user->esp, 9u, VGA_LIGHT_RED);
        vga_print_hex_color("USER SS ", user->ss & 0xffffu, 10u, VGA_LIGHT_RED);
    }
    stop_cpu();
}
