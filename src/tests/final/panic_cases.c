#include "kernel/demo.h"
#include "kernel/panic/panic.h"
#include "memory/paging/paging.h"
#include "memory/user/user_memory.h"

void panic_case(unsigned mbi)
{
    if (boot_option(mbi, "absent"))
        (void)*(volatile uint32_t *)USER_START;
    if (boot_option(mbi, "readonly"))
    {
        if (user_page_alloc(USER_START, PAGE_USER))
            kernel_panic("fixture failed");
        *(volatile uint32_t *)USER_START = 1u;
    }
    if (boot_option(mbi, "opcode"))
        __asm__ volatile ("ud2");
    if (boot_option(mbi, "selector"))
        __asm__ volatile ("mov %0,%%ds" :: "r"((uint16_t)0x78u));
    if (boot_option(mbi, "ownership"))
    {
        if (user_page_alloc(USER_START, PAGE_USER))
            kernel_panic("fixture failed");
        paging_user_table()[0] = 0;
        user_page_free(USER_START);
    }
    kernel_panic("unexpected test return");
}
