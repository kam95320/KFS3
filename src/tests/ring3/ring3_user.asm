BITS 32

; Position-independent instruction stream. Absolute operands refer only
; to the guest test layout, never to the link address of this section.
section .rodata.ring3_user align=1
global ring3_user_start, ring3_user_end

%define CODE  0x00800000
%define RW    0x00801000
%define RO    0x00802000
%define EXTRA 0x00805000
%define KPAGE 0x00400000
%define VALUE 0x12345678

; Each entry occupies exactly 32 bytes. NASM rejects an oversized entry.
%macro slot_end 1
    int 0x30
    times %1 * 32 - ($ - ring3_user_start) db 0xcc
%endmacro

ring3_user_start:
    xor eax, eax
    mov ax, cs
    slot_end 1

    mov eax, [RW]
    slot_end 2

    mov dword [RW], VALUE
    mov eax, [RW]
    slot_end 3

    mov eax, [RO]
    slot_end 4

    push dword VALUE
    pop eax
    slot_end 5

    mov dword [RO], VALUE
    slot_end 6

    mov eax, [KPAGE]
    slot_end 7

    mov dword [KPAGE], VALUE
    slot_end 8

    mov eax, [EXTRA]
    slot_end 9

    mov dword [EXTRA], VALUE
    slot_end 10

    mov eax, [EXTRA]
    slot_end 11

    push dword VALUE
    slot_end 12

    mov byte [CODE], 0x90
    slot_end 13

    cli
    slot_end 14

    mov eax, cr3
    slot_end 15

    mov eax, [EXTRA]       ; Prime the TLB at CPL3 for T11.
    slot_end 16
    int 14                ; DPL0 #PF gate must reject software INT.
    slot_end 17

    int 13                ; DPL0 #GP gate must reject software INT.
    slot_end 18
ring3_user_end:

section .note.GNU-stack noalloc noexec nowrite progbits
