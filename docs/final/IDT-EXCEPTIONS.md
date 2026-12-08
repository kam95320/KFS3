# De la porte IDT au cadre C

Une porte mesure huit octets. Les deux moitiés de l’adresse désignent un stub dans le segment de code 0x08. IDTR contient la base linéaire et la limite en octets moins un. La table permanente couvre les vecteurs 0 à 31 par des interrupt gates 32 bits présentes de DPL0. La porte 0x30 reste vide dans le noyau normal. Le DPL est contrôlé pour INT logiciel. La CPU peut livrer une véritable faute de Ring 3 à la porte DPL0. Une interrupt gate masque IF pendant le traitement.

```text
CPU -> [SS ESP utilisateur si changement de CPL][EFLAGS CS EIP][erreur éventuelle]
stub -> erreur synthétique si nécessaire, vecteur
     -> DS ES FS GS, PUSHAD -> DS/ES/FS/GS noyau, CLD -> appel C
```

Le cadre C commence par EDI, comporte le vecteur à +48, le code à +52, EIP à +56, CS à +60 et EFLAGS à +64. Les deux champs suivants existent uniquement en cas de changement de privilège. Sur cette configuration, 8, 10, 11, 12, 13, 14 et 17 fournissent un code matériel. Les extensions modernes de virtualisation et de contrôle de flux ne sont pas activées. Les emplacements réservés disposent d’un stub défensif avec code synthétique. Le noyau n’invoque pas par INT logiciel une porte qui attend un code matériel.

La TSS des invités Ring 3 fournit SS0 et ESP0. Le noyau normal demeure au CPL0. Il installe son IDT avant le PMM et garde les IRQ masquées. Une pile invalide ou une défaillance de la livraison d’une double faute peut encore conduire à un triple fault, faute de pile de secours indépendante.

## Lecture du code

Source dans [idt.c](../../src/arch/i386/interrupts/idt.c).

### `idt_set_gate()`

```c
void idt_set_gate(unsigned vector, void (*entry)(void), uint16_t attributes)
{
    uintptr_t address = (uintptr_t)entry;

    if (vector >= sizeof(idt) / sizeof(idt[0]))
        kernel_panic("IDT: vector out of range");
    idt[vector] = (struct idt_gate){address & 0xffffu, 0x08u,
                                   attributes, address >> 16};
}
```

### `idt_load()`

```c
void idt_load(void)
{
    const struct table_register idtr = {sizeof(idt) - 1u, (uintptr_t)idt};

    __asm__ volatile ("lidt %0" :: "m"(idtr) : "memory");
}
```

### `exceptions_init()`

```c
void exceptions_init(void)
{
    for (unsigned i = 0; i < 32u; ++i)
        idt_set_gate(i, exception_vectors[i], 0x8e00u);
    idt_load();
}
```

### `src/arch/i386/interrupts/stubs.inc`

```nasm
; i386 legacy paging, no CET, AMD-VC or security exception facility enabled.
%macro vector_stub 1
vector_%1:
    %if %1 != 8 && %1 != 10 && %1 != 11 && %1 != 12 && %1 != 13 && %1 != 14 && %1 != 17
        push dword 0
    %endif
    push dword %1
    jmp EXCEPTION_COMMON
%endmacro

%assign vector 0
%rep 32
    vector_stub vector
    %assign vector vector + 1
%endrep

%macro save_exception_context 0
    push ds
    push es
    push fs
    push gs
    pushad
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    cld
    mov eax, esp
    and esp, -16
    sub esp, 12
    push eax
%endmacro
```

### `src/arch/i386/interrupts/entry.asm`

```nasm
BITS 32
section .text
extern exception_panic
%define EXCEPTION_COMMON exception_entry
%include "src/arch/i386/interrupts/stubs.inc"
exception_entry:
    save_exception_context
    call exception_panic
section .rodata
global exception_vectors
exception_vectors:
%assign i 0
%rep 32
    dd vector_%+i
    %assign i i+1
%endrep
section .note.GNU-stack noalloc noexec nowrite progbits
```

### `src/arch/i386/interrupts/interrupts.h`

```c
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
```
