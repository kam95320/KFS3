# B — IDT et portes d’interruption

## Objectif et problème

En mode protégé, le CPU utilise IDTR pour localiser les portes qui
décrivent où livrer chaque vecteur. L’invité doit pouvoir observer #PF et
#GP sur une pile superviseur et accepter un unique signal logiciel de
réussite au CPL3.

## Organisation et fonctions

`src/tests/common/privilege_probe.c` construit l’IDT commune aux sondes
VMM, UMM et Ring 3. Une porte de huit octets contient l’offset du handler
en deux moitiés, le sélecteur `0x08` et les attributs. `probe_set_gate`
reçoit le vecteur, l’adresse d’entrée NASM et les attributs DPL/type/P.
`probe_load_idt` charge un pseudo-descripteur de six octets. Sa limite
est le dernier octet valide de l’IDT.

`ring3_test_run` installe les portes 0–31 en `0x8e00` et la seule porte
logicielle accessible en `0xee00`, pour le vecteur `0x30`. Le bit P
rend la porte présente, le type E sélectionne une interruption 32 bits
et le DPL règle l’accès via INT. La livraison par le CPU d’une exception
#PF ou #GP utilise sa porte DPL0. `ring3_dispatch` identifie les vecteurs
et valide le contexte avant d’autoriser le retour au test.

```text
IDTR = [limite:16][base:32]
base + 8*vecteur --> [offset bas][CS][attributs][offset haut]
INT 14 à CPL3 --> contrôle DPL --> #GP(0x72) --> porte 13
accès mémoire interdit à CPL3 --> #PF --> porte 14
INT 30h à CPL3 --> DPL3 --> signal de test
```

## Erreurs, expérience et limites

T17 et T18 observent une #GP avec EIP sur l’INT et codes respectifs
`0x72 = (14 << 3) | 2` et `0x6a = (13 << 3) | 2`. Le bit 1 signale
que l’index du code d’erreur désigne l’IDT. Aucun handler cible n’est
entré par l’INT interdit. T20 provoque #UD depuis le noyau et observe
un rejet explicite, sans tenter un retour sur un contexte utilisateur.
Ces preuves se lisent avec le [rapport](VALIDATION.md).

Le handler est un dispositif d’invité avec IF masqué. En soutenance,
distinguer le DPL de la porte, le DPL du descripteur de code cible et le
CPL dans CS. Expliquer pourquoi le DPL de la porte n’empêche pas une
exception matérielle et pourquoi la porte `0x30` n’offre aucun service
d’appel système.

## Code exact

### `src/tests/common/privilege_probe.c`

```c
void probe_set_gate(unsigned vector, void (*entry)(void), uint16_t attributes)
{
    uintptr_t address = (uintptr_t)entry;

    idt[vector] = (struct idt_gate){address & 0xffffu, 0x08u,
                                   attributes, address >> 16};
}

void probe_load_idt(void)
{
    const struct table_register idtr = {sizeof(idt) - 1u, (uintptr_t)idt};

    __asm__ volatile ("lidt %0" :: "m"(idtr) : "memory");
}
```

### `src/tests/ring3/ring3_entry.asm`

```nasm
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

%macro vector_stub 1
ring3_vector_%1:
    %if %1 != 8 && %1 != 10 && %1 != 11 && %1 != 12 && %1 != 13 && %1 != 14 && %1 != 17 && %1 != 21 && %1 != 29 && %1 != 30
        push dword 0
    %endif
    push dword %1
    jmp ring3_common
%endmacro

%assign vector 0
%rep 32
    vector_stub vector
    %assign vector vector + 1
%endrep

ring3_signal:
    push dword 0
    push dword 0x30
ring3_common:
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
    dd ring3_vector_%+vector
    %assign vector vector + 1
%endrep

section .bss
align 4
kernel_esp: resd 1

section .note.GNU-stack noalloc noexec nowrite progbits
```

### `src/tests/ring3/ring3_test.c`

```c
void ring3_test_run(uint32_t boot_info)
{
    unsigned selected = selected_case(boot_info);

    __asm__ volatile ("mov %%cr3,%0" : "=r"(directory));
    TEST_REQUIRE(directory == paging_directory_phys());
    TEST_REQUIRE(heap_init() == 0);
    initial_free = pmm_free_count();
    if (selected == 0u)
        verify_partial_rollback();
    if (prepare_pages() != 0)
    {
        release_pages();
        test_report("SETUP FAILED AFTER ROLLBACK\n");
        test_exit(0x11);
    }
    for (unsigned i = 0u; i < 32u; ++i)
        probe_set_gate(i, ring3_vectors[i], 0x8e00u);
    probe_set_gate(0x30u, ring3_signal, 0xee00u);
    probe_load_idt();
    probe_load_tss();
    check_tss();

    if (selected != 0u)
    {
        marker(selected, " START\n");
        if (selected == 19u)
        {
            paging_user_table()[(RW - USER_START) / PAGE_SIZE] = 0u;
            user_page_seal(RW);
            TEST_REQUIRE(0 && "seal accepted corrupt ownership");
        }
        if (selected == 20u)
            __asm__ volatile ("ud2");
        if (selected == 11u)
            prime_released_page();
        case_number = selected;
        run_user(entry_ip(case_number), selected == 12u ? STACK : STACK_TOP);
        TEST_REQUIRE(0 && "fault scenario returned normally");
    }

    for (case_number = 1u; case_number <= 5u; ++case_number)
    {
        marker(case_number, " START\n");
        run_user(entry_ip(case_number), STACK_TOP);
        marker(case_number, " PASS\n");
    }
    cleanup();
    test_exit(0x10);
}

void ring3_dispatch(const struct trap_frame *frame)
{
    static const uint32_t signal_offsets[] = {7u, 7u, 17u, 7u, 8u};
    static const uint32_t signal_values[] = {0x23u, RW_VALUE, VALUE, RO_VALUE, VALUE};
    const uint32_t entry = entry_ip(case_number);
    uint32_t cr0, cr2, cr3;
    uint16_t cs, ss;
    const struct user_trap_frame *user = (const struct user_trap_frame *)frame;

    __asm__ volatile ("mov %%cr0,%0; mov %%cr2,%1; mov %%cr3,%2"
                      : "=r"(cr0), "=r"(cr2), "=r"(cr3));
    __asm__ volatile ("mov %%cs,%0; mov %%ss,%1" : "=r"(cs), "=r"(ss));
    hex_field("TRAP vector=", frame->vector);
    hex_field(" error=", frame->error);
    hex_field(" cr2=", cr2);
    hex_field(" eip=", frame->eip);
    hex_field(" cs=", frame->cs & 0xffffu);
    hex_field(" flags=", frame->eflags);
    if ((frame->cs & 3u) == 3u)
    {
        hex_field(" esp=", user->esp);
        hex_field(" ss=", user->ss & 0xffffu);
    }
    hex_field(" cr0=", cr0);
    hex_field(" cr3=", cr3);
    hex_field(" kcs=", cs);
    hex_field(" kss=", ss);
    hex_field(" frame=", (uintptr_t)frame);
    hex_field(" ds=", frame->ds & 0xffffu);
    hex_field(" es=", frame->es & 0xffffu);
    hex_field(" fs=", frame->fs & 0xffffu);
    hex_field(" gs=", frame->gs & 0xffffu);
    test_report("\n");

    check_kernel_context();
    TEST_REQUIRE(frame->pusha_esp == (uintptr_t)&frame->gs);
    if ((frame->cs & 3u) == 0u)
    {
        test_report("UNEXPECTED RING0 EXCEPTION\n");
        test_exit(0x11);
    }
    TEST_REQUIRE((frame->ds & 0xffffu) == 0x2bu && (frame->es & 0xffffu) == 0x2bu &&
                 (frame->fs & 0xffffu) == 0x2bu && (frame->gs & 0xffffu) == 0x2bu);
    TEST_REQUIRE((frame->cs & 0xffffu) == 0x23u && (user->ss & 0xffffu) == 0x33u);
    TEST_REQUIRE((frame->eflags & ~(0x10000u | 0x8d5u)) == 2u);
    TEST_REQUIRE(user->esp == (case_number == 12u ? STACK : STACK_TOP));
    TEST_REQUIRE(cr3 == directory && (cr0 & CR0_PG_WP) == CR0_PG_WP);
    TEST_REQUIRE((uintptr_t)frame + sizeof(*user) == probe_tss_stack());

    if (frame->vector == 0x30u && (case_number <= 5u || case_number == 16u))
    {
        TEST_REQUIRE(frame->error == 0u);
        if (case_number == 16u)
        {
            TEST_REQUIRE(frame->eip == entry + 7u && frame->eax == CANARY);
            return;
        }
        TEST_REQUIRE(frame->eip == entry + signal_offsets[case_number - 1u]);
        TEST_REQUIRE(frame->eax == signal_values[case_number - 1u]);
        if (case_number == 3u)
            TEST_REQUIRE(WORD(RW) == VALUE);
        if (case_number == 5u)
            TEST_REQUIRE(WORD(STACK_TOP - 4u) == VALUE);
        return;
    }

    if (case_number >= 6u && case_number <= 15u)
    {
        const struct fault_case *expected = &faults[case_number - 6u];

        if (frame->vector == expected->vector && frame->error == expected->error &&
            frame->eip == entry && (frame->vector != 14u || cr2 == expected->address))
        {
            TEST_REQUIRE(WORD(RW) == RW_VALUE);
            if (case_number == 11u)
                TEST_REQUIRE(!frame_is_allocated(freed_frame) && !user_owns_frame(freed_frame));
            cleanup();
            marker(case_number, " EXPECTED EXCEPTION\n");
            test_exit(0x12);
        }
    }

    if ((case_number == 17u || case_number == 18u) && frame->vector == 13u &&
        frame->error == ((case_number == 17u ? 14u : 13u) << 3 | 2u) &&
        frame->eip == entry)
    {
        cleanup();
        marker(case_number, " EXPECTED EXCEPTION\n");
        test_exit(0x12);
    }

    test_report("UNEXPECTED EXCEPTION OR SIGNAL\n");
    test_exit(0x11);
}
```
