BITS 32

section .text
extern vmm_test_page_fault
global vmm_test_fault_entry, vmm_test_user_done
global vmm_test_read, vmm_test_write, vmm_test_enter_user
global vmm_test_read_ip, vmm_test_write_ip, vmm_test_user_ip
global vmm_test_read_resume, vmm_test_write_resume

vmm_test_fault_entry:
    pushad
    mov eax, cr2
    push eax
    push dword [esp + 36]  ; CPU error code
    push dword [esp + 44]  ; CPU saved EIP
    call vmm_test_page_fault
    add esp, 12
    test byte [esp + 40], 3 ; CPU saved CS
    jnz vmm_test_user_done
    mov [esp + 36], eax
    popad
    add esp, 4
    iretd

vmm_test_read:
    mov eax, [esp + 4]
vmm_test_read_ip:
    mov eax, [eax]
vmm_test_read_resume:
    ret

vmm_test_write:
    mov eax, [esp + 4]
vmm_test_write_ip:
    mov dword [eax], 0
vmm_test_write_resume:
    ret

vmm_test_enter_user:
    mov eax, [esp + 4]
    mov [kernel_esp], esp
    mov ecx, [esp + 8]
    mov edx, [esp + 12]
    push dword 0x33
    push edx
    push dword 2           ; IF stays clear
    push dword 0x23
    push ecx
    mov dx, 0x2b
    mov ds, dx
    mov es, dx
    mov fs, dx
    mov gs, dx
    iretd

vmm_test_user_done:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov esp, [kernel_esp]
    ret

; Copy only these position-independent instructions into an owned user page.
section .rodata
global vmm_test_user_end
vmm_test_user_ip:
    mov eax, [eax]
    int 0x30
vmm_test_user_end:

section .bss
align 4
kernel_esp: resd 1

section .note.GNU-stack noalloc noexec nowrite progbits
