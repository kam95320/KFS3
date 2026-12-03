#ifndef KERNEL_TEST_OUTPUT_H
#define KERNEL_TEST_OUTPUT_H

#include <stdint.h>

static inline void test_write(uint16_t port, uint8_t value)
{
    __asm__ volatile ("outb %0, %1" :: "a"(value), "Nd"(port));
}

static inline void test_report(const char *message)
{
    while (*message)
        test_write(0xe9, (uint8_t)*message++);
}

static inline __attribute__((noreturn)) void test_exit(uint8_t status)
{
    test_write(0xf4, status);
    for (;;)
        __asm__ volatile ("cli; hlt" ::: "memory");
}

#define TEST_START(name) test_report(name " START\n")
#define TEST_PASS(name) test_report(name " PASS\n")
#define TEST_REQUIRE(condition) do {                     \
    if (!(condition))                                    \
    {                                                    \
        test_report("FAIL: " #condition "\n");            \
        test_exit(0x11);                                 \
    }                                                    \
} while (0)

#endif
