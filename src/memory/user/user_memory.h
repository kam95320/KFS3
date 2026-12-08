#ifndef USER_MEMORY_H
#define USER_MEMORY_H

#include <stdint.h>

int user_page_alloc(uint32_t virt, uint32_t flags);
int user_page_free(uint32_t virt);
/* Irreversibly remove write permission for the lifetime of this allocation. */
int user_page_seal(uint32_t virt);
/* Guards used by the PMM and VMM. */
int user_owns_mapping(uint32_t virt, uint32_t phys);
int user_owns_frame(uint32_t phys);
int user_can_map(uint32_t virt, uint32_t phys);
int user_can_seal(uint32_t virt, uint32_t phys);
int user_can_unmap(uint32_t virt);
int user_can_map_scratch(uint32_t phys);
int user_can_unmap_scratch(void);
#endif
