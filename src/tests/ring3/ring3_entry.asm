BITS 32

section .text
extern ring3_dispatch
global ring3_enter, ring3_signal

; C caller supplies the user EIP and the user ESP.
ring3_enter:
    mov eax, [esp + 4]
    mov edx, [esp + 8]
    pushfd
    push ds
    push es
    push fs
    push gs
    pushad
    mov [kernel_esp], esp
    cli
    cld
    push dword 0x33
    push edx
    push dword 0x02       ; Reserved bit 1. IF, DF and IOPL clear.
    push dword 0x23
    push eax
    mov cx, 0x2b
    mov ds, cx
    mov es, cx
    mov fs, cx
    mov gs, cx
    iretd

%define EXCEPTION_COMMON ring3_common
%include "src/arch/i386/interrupts/stubs.inc"
ring3_signal:
    push dword 0
    push dword 0x30
ring3_common:
    save_exception_context
    call ring3_dispatch
    ; A returning dispatcher accepted the software test signal only.
    mov esp, [kernel_esp]
    mov dword [kernel_esp], 0
    popad
    pop gs
    pop fs
    pop es
    pop ds
    popfd
    ret

section .rodata
global ring3_vectors
ring3_vectors:
%assign vector 0
%rep 32
    dd vector_%+vector
    %assign vector vector + 1
%endrep

section .bss
align 4
kernel_esp: resd 1

section .note.GNU-stack noalloc noexec nowrite progbits
