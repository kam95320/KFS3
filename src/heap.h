#ifndef HEAP_H
#define HEAP_H

#include <stdint.h>
#include <stddef.h>

#define HEAP_START 0x00600000u
#define HEAP_END   0x00800000u

int heap_init(void);
int heap_is_ready(void);
void *kmalloc(size_t size);
size_t ksize(const void *ptr);
int kfree(void *ptr);
size_t ksize(const void *ptr);
int heap_test_free(void);
int heap_test_grow(void);
#endif