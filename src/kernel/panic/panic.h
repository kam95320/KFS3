#ifndef KERNEL_PANIC_H
#define KERNEL_PANIC_H
void kernel_panic(const char *reason) __attribute__((noreturn));
#endif
