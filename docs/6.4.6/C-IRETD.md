# C — Changement de privilège par IRETD

## Objectif et problème

Le noyau doit effectuer la transition x86 vers une VA et une pile
utilisateur définies, puis retrouver un contexte d’appel kernel fiable
quand un accès autorisé a signalé sa réussite.

## Fonctions et algorithme

`probe_load_tss` dans `src/tests/common/privilege_probe.c` copie la GDT
de départ, renseigne le descripteur TSS et exécute LTR. La TSS de test
contient 104 octets. `tss[1]` et `tss[2]` portent ESP0 et SS0. La base
de la bitmap I/O est 104, au-delà de la limite 103. La pile TSS
`fault_stack` réserve 4096 octets en BSS, alignés sur 16. `check_tss`
dans `ring3_test.c` contrôle GDTR, TR, les descripteurs et ces champs.

`run_user(ip, sp)` vérifie le contexte kernel avant l’appel et à son
retour. `ring3_enter` sauvegarde EFLAGS, les segments et les registres
généraux sur la pile du noyau, dont le sommet est conservé dans
`kernel_esp`. Il construit la trame suivante, initialise DS/ES/FS/GS
à `0x2b` et exécute IRETD. L’EFLAGS utilisateur initial `0x2` laisse
IF, DF et IOPL à zéro. CS `0x23` et SS `0x33` ont RPL et DPL 3.

```text
ESP au moment de IRETD
 +0  EIP = ip
 +4  CS  = 0x23
 +8  EFLAGS = 0x2
+12  ESP = sp
+16  SS  = 0x33
```

Le retour de privilège via une porte utilise la pile de TSS. Lors d’un
signal autorisé, le dispatcher rend la main au trampoline, qui reprend
la pile d’appel kernel, révoque `kernel_esp` et restaure le contexte.
L’exception attendue suit le chemin terminal et ne reprend jamais le
programme. Voir les [détails de la trame](F-EXCEPTION-CONTEXT.md).

## Erreurs, expérience et limites

QEMU valide CS sauvegardé `0x23`, SS `0x33`, l’ESP demandé et les
segments `0x2b`. GDB observe les CPL successifs via CS et montre les
cinq mots consommés. Le [rapport](VALIDATION.md) contient les valeurs.
Un retour avec des segments, un IF ou un DF incohérents échoue.

En soutenance, expliquer pourquoi IRETD restaure CS et SS dans ce
franchissement et pourquoi le code charge les quatre autres segments.
La TSS sert ici au changement de pile, avec une seule continuation
kernel et sans changement de tâche.

## Code exact

### `src/tests/common/privilege_probe.c`

```c
void probe_load_tss(void)
{
    uint32_t base = (uintptr_t)tss;
    struct table_register gdtr = {sizeof(test_gdt) - 1u, (uintptr_t)test_gdt};
    const volatile uint64_t *current;
    unsigned i;

    __asm__ volatile ("sgdt %0" : "=m"(original_gdt));
    current = (const volatile uint64_t *)(uintptr_t)original_gdt.base;
    for (i = 0; i < 7; ++i)
        test_gdt[i] = current[i];

    tss[1] = (uintptr_t)(fault_stack + 1024);
    tss[2] = 0x18u;
    tss[25] = (uint32_t)sizeof(tss) << 16;
    test_gdt[7] = (sizeof(tss) - 1u) | ((uint64_t)(base & 0xffffffu) << 16) |
                  ((uint64_t)0x89u << 40) | ((uint64_t)(base >> 24) << 56);
    __asm__ volatile ("lgdt %0; ltr %%ax" :: "m"(gdtr), "a"(0x38u) : "memory");
}

uint32_t probe_tss_stack(void)
{
    return (uintptr_t)(fault_stack + 1024);
}

uint32_t probe_tss_base(void)
{
    return (uintptr_t)tss;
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
static void check_tss(void)
{
    struct {
        uint16_t limit;
        uint32_t base;
    } __attribute__((packed)) gdtr;
    uint32_t base = probe_tss_base();
    const uint32_t *tss = (const uint32_t *)(uintptr_t)base;
    uint32_t *descriptor;
    uint16_t tr;

    __asm__ volatile ("sgdt %0; str %1" : "=m"(gdtr), "=r"(tr));
    TEST_REQUIRE(gdtr.limit == 63u && tr == 0x38u);
    descriptor = (uint32_t *)(uintptr_t)(gdtr.base + tr);
    TEST_REQUIRE(descriptor[0] == ((base & 0xffffu) << 16 | 103u));
    TEST_REQUIRE(descriptor[1] == ((base & 0xff000000u) | 0x8b00u | ((base >> 16) & 0xffu)));
    TEST_REQUIRE(tss[1] == probe_tss_stack() && tss[2] == 0x18u &&
                 tss[25] == (104u << 16));
    /* Present, DPL3, code/data, writable stack, flat 32-bit descriptors. */
    TEST_REQUIRE((descriptor[-5] & 0x00ffff00u) == 0x00cffa00u);
    TEST_REQUIRE((descriptor[-3] & 0x00fffe00u) == 0x00cff200u);
    TEST_REQUIRE((descriptor[-1] & 0x00fffe00u) == 0x00cff200u);
    hex_field("TSS tr=", tr);
    hex_field(" base=", base);
    hex_field(" esp0=", tss[1]);
    hex_field(" ss0=", tss[2]);
    test_report("\n");
}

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

static void run_user(uint32_t ip, uint32_t sp)
{
    check_kernel_context();
    ring3_enter(ip, sp);
    check_kernel_context();
}
```
