# F — Trame d’exception matérielle et ABI C

## Objectif et problème

Une trame x86 dépend de deux conditions. Certaines exceptions empilent
un code d’erreur, et un changement de privilège ajoute l’ancien SS:ESP.
Le code C a besoin d’un préfixe stable et doit savoir si la queue existe.

## Construction de la trame

Dans `src/tests/ring3/ring3_entry.asm`, le stub injecte un zéro uniquement
si le CPU n’a pas empilé de code, puis pousse le numéro du vecteur.
`ring3_common` sauvegarde DS, ES, FS, GS, puis PUSHAD. Il recharge
les sélecteurs kernel, exécute CLD, aligne la pile et appelle
`ring3_dispatch(frame)`. Le pointeur est conservé avant l’alignement.
Dans `ring3_test.c`, les assertions de compilation imposent les offsets.
Le dispatcher examine le RPL de CS avant d’interpréter l’extension
`user_trap_frame`. Seuls les 16 bits bas des sélecteurs sont utilisés.
`pusha_esp` est l’ESP établi avant PUSHAD et désigne le premier
sélecteur sauvegardé. CR2 se lit dans le registre de contrôle, pas dans
la pile.

```text
offsets depuis frame, adresses croissantes
 0..28  EDI ESI EBP ESP-PUSHAD EBX EDX ECX EAX
32..44  GS FS ES DS
48..64  vecteur erreur EIP CS EFLAGS
68..72  ancien ESP ancien SS   (uniquement si CPL change)
```

## Erreurs, expérience et limites

Le C vérifie les segments actifs kernel et les segments utilisateur
capturés, l’IF/DF/IOPL, CS, CR0, CR3 et la position de la trame sous
ESP0. Une discordance termine le test. T12 prouve le format avec erreur
matérielle et changement de privilège. T20 prouve le format #UD sans
erreur matérielle et sans passage CPL3→CPL0. Le [rapport](VALIDATION.md)
conserve la trame GDB réelle.

En soutenance, distinguer l’ESP utilisateur, l’ESP mémorisé par PUSHAD,
le pointeur C de la trame et ESP0. Expliquer pourquoi CLD précède
l’appel C et pourquoi le pseudo-code d’erreur zéro n’implique pas que
toutes les exceptions sans rapport avec la pagination soient identiques.

## Code exact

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

static void check_kernel_context(void)
{
    uint16_t cs, ss, ds, es, fs, gs;
    uint32_t flags;

    __asm__ volatile ("mov %%cs,%0; mov %%ss,%1; mov %%ds,%2; mov %%es,%3;"
                      "mov %%fs,%4; mov %%gs,%5"
                      : "=rm"(cs), "=rm"(ss), "=rm"(ds), "=rm"(es), "=rm"(fs), "=rm"(gs));
    __asm__ volatile ("pushfl; popl %0" : "=r"(flags));
    TEST_REQUIRE(cs == 0x08u && ss == 0x18u);
    TEST_REQUIRE(ds == 0x10u && es == 0x10u && fs == 0x10u && gs == 0x10u);
    TEST_REQUIRE((flags & 0x3600u) == 0u); /* IOPL, DF and IF */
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
