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
