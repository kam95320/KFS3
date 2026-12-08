#ifndef PRIVILEGE_PROBE_H
#define PRIVILEGE_PROBE_H

#include <stdint.h>

#include "arch/i386/interrupts/interrupts.h"
void probe_load_tss(void);
void probe_restore_gdt(void);
uint32_t probe_tss_stack(void);
uint32_t probe_tss_base(void);

#endif
