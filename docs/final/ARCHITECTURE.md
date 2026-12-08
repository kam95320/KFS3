# Du chargeur à la première allocation

GRUB charge les segments ELF aux adresses physiques du script `linker.ld`. Il passe la signature Multiboot dans EAX et l’adresse du bloc d’information dans EBX. Dans `src/arch/i386/boot.asm`, le point d’entrée masque les IRQ, efface DF, installe une pile de 16 Kio et copie les sept descripteurs de la GDT à 0x800. Le saut lointain recharge CS. Le noyau exécute ensuite cette chaîne sur un seul CPU.

```text
_start -> kernel_main -> exceptions_init -> pmm_init
                       -> paging_prepare -> paging_enable
                       -> GDT / pile -> allocateurs ou démonstration
```

Les tables statiques résident dans la BSS initialisée à zéro par le chargeur. Aucune allocation ne précède la construction de la carte physique. Les fonctions de recherche d’alias peuvent donc examiner les deux tables dynamiques, initialement vides, avant l’activation de PG. Le premier Mio et l’intégralité de l’image, BSS comprise, restent réservés.

Le binaire normal contient les autocontrôles hérités de KFS2 et des premiers modules mémoire. Les variantes spécialisées ajoutent un pilote de test à la compilation. Seules les variantes de privilèges installent une TSS et une porte logicielle DPL3. Les commandes de démonstration sélectionnent deux chemins du même ELF normal par la ligne Multiboot. Une panne d’initialisation prend le chemin de panic. Les extraits GDB dans le rapport montrent le retour sur la pile du noyau et la valeur effective de CR0.

## Lecture du code

Source dans [demo.c](../../src/kernel/demo.c).

### `boot_option()`

```c
int boot_option(unsigned boot_info, const char *option)
{
    const unsigned *mbi = (const unsigned *)(uintptr_t)boot_info;
    if (boot_info > VMM_START - 20u || !(mbi[0] & 4u) ||
        !mbi[4] || mbi[4] > VMM_START - 256u)
        return 0;
    const char *line = (const char *)(uintptr_t)mbi[4];
    unsigned start = 0;
    for (unsigned i = 0; i < 256u; ++i)
    {
        if (line[i] != ' ' && line[i] != 0)
            continue;
        unsigned n = 0;
        while (start + n < i && option[n] && option[n] == line[start + n])
            ++n;
        if (!option[n] && start + n == i)
            return 1;
        if (!line[i])
            break;
        start = i + 1u;
    }
    return 0;
}
```

### `memory_demo()`

```c
void memory_demo(void)
{
    uint32_t cr0, pa, free_before;
    if (heap_init())
        kernel_panic("demo heap init");
    free_before = pmm_free_count();
    uint32_t frame = phys_alloc(5000u);
    void *block = kmalloc(64), *area = vmalloc(5000);
    if (phys_size(frame) != 5000u || !block || !area || user_page_alloc(USER_START, PAGE_USER) ||
        vmm_get_physical(USER_START, &pa))
        kernel_panic("demo allocation");
    __asm__ volatile ("mov %%cr0,%0" : "=r"(cr0));
    vga_clear();
    vga_put_text_color("KFS3 MEMORY", 0, VGA_WHITE);
    vga_print_hex_color("CR0 ", cr0, 1, VGA_WHITE);
    vga_print_hex_color("PMM free before ", free_before, 2, VGA_WHITE);
    vga_print_hex_color("physical frame ", frame, 3, VGA_WHITE);
    vga_print_hex_color("ksize ", ksize(block), 4, VGA_WHITE);
    vga_print_hex_color("vmalloc VA ", (uintptr_t)area, 5, VGA_WHITE);
    vga_print_hex_color("vsize ", vsize(area), 6, VGA_WHITE);
    vga_print_hex_color("user RO frame ", pa, 7, VGA_WHITE);
    if (user_page_free(USER_START) || vfree(area) || kfree(block) || phys_free(frame) ||
        kbrk(PAGE_SIZE) == (void *)-1 || kbrk(-(int)PAGE_SIZE) == (void *)-1 ||
        vbrk(PAGE_SIZE) == (void *)-1 || vbrk(-(int)PAGE_SIZE) == (void *)-1 ||
        vmalloc(0) || pmm_free_count() != free_before)
        kernel_panic("demo restitution");
    vga_put_text_color("Breaks restored, zero size rejected, frames returned", 640, VGA_WHITE);
}
```
