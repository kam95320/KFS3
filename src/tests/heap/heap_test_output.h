#ifndef HEAP_TEST_OUTPUT_H
#define HEAP_TEST_OUTPUT_H

#include <stdint.h>

#ifdef HEAP_TEST
static inline void heap_test_port(uint16_t port, uint8_t value)
{
    __asm__ volatile ("outb %0, %1" :: "a"(value), "Nd"(port));
}
#endif

static inline void heap_test_report(const char *message)
{
#ifdef HEAP_TEST
    while (*message)
        heap_test_port(0xe9, (uint8_t)*message++);
#else
    (void)message;
#endif
}

#endif
