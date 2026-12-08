#ifndef I386_INTERRUPTS_H
#define I386_INTERRUPTS_H
#include <stdint.h>
#include <stddef.h>
struct trap_frame
{
    uint32_t edi, esi, ebp, pusha_esp, ebx, edx, ecx, eax;
    uint32_t gs, fs, es, ds;
    uint32_t vector, error, eip, cs, eflags;
};

struct user_trap_frame
{
    struct trap_frame common;
    uint32_t esp, ss;
};

#define CHECK_OFFSET(member, offset) \
    typedef char trap_offset_##member[(offsetof(struct trap_frame, member) == (offset)) ? 1 : -1]
CHECK_OFFSET(edi, 0u);
CHECK_OFFSET(pusha_esp, 12u);
CHECK_OFFSET(eax, 28u);
CHECK_OFFSET(gs, 32u);
CHECK_OFFSET(ds, 44u);
CHECK_OFFSET(vector, 48u);
CHECK_OFFSET(error, 52u);
CHECK_OFFSET(eip, 56u);
CHECK_OFFSET(cs, 60u);
CHECK_OFFSET(eflags, 64u);
typedef char user_trap_size[(sizeof(struct user_trap_frame) == 76u) ? 1 : -1];
typedef char user_trap_esp[(offsetof(struct user_trap_frame, esp) == 68u) ? 1 : -1];
typedef char user_trap_ss[(offsetof(struct user_trap_frame, ss) == 72u) ? 1 : -1];

void idt_set_gate(unsigned vector, void (*entry)(void), uint16_t attributes);
void idt_load(void);
void exceptions_init(void);
#endif
