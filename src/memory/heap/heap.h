#ifndef HEAP_H
#define HEAP_H

#include "memory/paging/paging.h"
#include <stdint.h>
#include <stddef.h>

#define HEAP_START 0x00600000u
#define HEAP_END SCRATCH_PAGE

int heap_init(void);
int heap_is_ready(void);
void *kmalloc(size_t size);
size_t ksize(const void *ptr);
int kfree(void *ptr);
void *kbrk(int32_t increment);
int heap_test_free(void);
int heap_test_grow(void);
int heap_owns_frame(uint32_t phys);
#endif
