
#ifndef VMALLOC_H
#define VMALLOC_H

#include <stddef.h>
#include <stdint.h>

#define VMALLOC_START 0x00400000u
#define VMALLOC_END   0x00500000u

#define VBRK_START    0x00500000u
#define VBRK_END      0x00600000u

void   *vmalloc(size_t size);
int     vfree(void *ptr);
size_t  vsize(const void *ptr);
void   *vbrk(int32_t increment);
int vmalloc_owns_frame(uint32_t phys);
int vbrk_owns_frame(uint32_t phys);
#endif
