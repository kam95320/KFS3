# D — Programme utilisateur NASM

## Objectif et problème

Le programme doit s’exécuter depuis de la mémoire utilisateur réelle,
avec des instructions dont les effets sont prévisibles. Les octets de
l’image kernel servent de source à une copie vers une frame UMM.

## Programme, variables et adresses

`src/tests/ring3/ring3_user.asm` assemble 18 emplacements de 32 octets.
`slot_end` clôt une sonde par `int 0x30` puis complète avec `0xcc`. Un
emplacement trop long fait échouer NASM. `ring3_user_start/end` bornent
les 576 octets source, en rodata kernel. `prepare_pages` dans
`ring3_test.c` valide cette taille et copie les octets. Pour un numéro
`n`, `entry_ip` calcule `0x00800000 + (n-1)*32`. Les opérandes
absolus pointent vers des VA d’essai, indépendantes du lien des octets
source. Le lanceur vérifie l’absence de sections de relocation ELF.

```text
00800000 code RO             00801000 données RW
00802000 données RO          00803000 guard absente
00804000 pile RW             00805000 ESP initial, hors page pile
00400000 témoin superviseur, physiquement distinct
```

T05 réalise un PUSH suivi d’un POP et laisse une valeur témoin dans le
dernier mot de la pile. T12 positionne ESP à la base de cette pile,
puis PUSH cible `0x00803ffc`. L’emplacement 16 amorce le TLB pour T11.
Les emplacements 17 et 18 tentent des INT vers deux portes DPL0.

## Erreurs, expérience et limites

Une taille invalide, une relocation ou une valeur inattendue portée par
EAX fait échouer la suite. Les cas qui attendent une exception échouent
si l’instruction termine et atteint le signal de réussite. Le
[rapport](VALIDATION.md) donne les EIP de reprise ou de faute. La
pagination utilisée n’a pas NX et la page de code RO reste exécutable.

En soutenance, distinguer l’adresse de stockage du blob dans le noyau,
la VA d’exécution et les VA référencées par les instructions. Expliquer
la différence entre EIP empilé pour INT et EIP empilé pour une faute.

## Code exact

### `src/tests/ring3/ring3_user.asm`

```nasm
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
```

### `src/tests/ring3/ring3_test.c`

```c
static uint32_t entry_ip(unsigned number)
{
    return CODE + (number - 1u) * 32u;
}

static int prepare_pages(void)
{
    uintptr_t length = (uintptr_t)ring3_user_end - (uintptr_t)ring3_user_start;

    TEST_REQUIRE(length == CODE_SIZE && length <= PAGE_SIZE);
    heap_block = kmalloc(128u);
    if (heap_block == 0)
        return -1;
    for (unsigned i = 0u; i < 128u; ++i)
        heap_block[i] = 0x5au;

    kernel_frame = frame_alloc();
    if (!kernel_frame || vmm_map_page(KPAGE, kernel_frame, PAGE_WRITABLE) != 0)
        return -1;
    kernel_mapped = 1;
    for (unsigned i = 0u; i < PAGE_SIZE; i += sizeof(uint32_t))
        WORD(KPAGE + i) = CANARY;
    TEST_REQUIRE(user_page_seal(KPAGE) != 0 && user_page_seal(GUARD) != 0);
    TEST_REQUIRE(user_page_seal(CODE + 1u) != 0 && user_page_seal(USER_END) != 0);
    TEST_REQUIRE(vmm_seal_user_page(KPAGE, kernel_frame) != 0);
    TEST_REQUIRE((paging_vmm_table()[0] & FLAGS) == (PAGE_PRESENT | PAGE_WRITABLE));

    for (unsigned i = 0u; i < sizeof(pages) / sizeof(pages[0]); ++i)
    {
        if (user_page_alloc(pages[i], USER_RW) != 0)
            return -1;
        frames[i] = physical(pages[i]);
    }
    for (unsigned i = 0u; i < length; ++i)
        *(volatile uint8_t *)(uintptr_t)(CODE + i) = ring3_user_start[i];
    WORD(RW) = RW_VALUE;
    WORD(RO) = RO_VALUE;
    seal(CODE, frames[0]);
    seal(RO, frames[2]);
    check_live_pages();
    return 0;
}
```
