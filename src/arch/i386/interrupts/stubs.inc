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
