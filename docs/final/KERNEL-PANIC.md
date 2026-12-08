# Diagnostiquer avant de stopper le noyau

Une faute imprévue sans politique de reprise aboutit au diagnostic VGA en mémoire basse. La voie de panic masque IF, marque l’arrêt en cours puis imprime la cause. Une seconde entrée rejoint directement la boucle CLI/HLT. Le code se passe de heap, de frame supplémentaire et de scratch. Après HLT, une reprise exceptionnelle de l’exécution revient dans la boucle.

```text
#PF -> CR2 + cadre -> VGA -> stop_cpu
invariant critique -> raison -> VGA -> stop_cpu
appel invalide -> retour 0 / NULL / −1 selon API
```

Le bit 0 de l’erreur indique une violation de protection, le bit 1 une écriture, le bit 2 l’accès utilisateur et le bit 3 une violation de bit réservé. EIP, CS et EFLAGS viennent du cadre matériel. CR2 n’identifie l’adresse en cause que pour #PF. Pour le diagnostic UMM, les lignes suivantes conservent VA, PA, PDE et PTE. Les anciennes sorties debug-exit sont propres aux pilotes spécialisés. La vérification de panic examine l’ELF normal et cinq causes isolées, au moyen du moniteur QEMU et de la mémoire VGA. Un timeout seul échoue.

La sortie dépend de la disponibilité de la pile, du code et du tampon VGA identity-mappé. Le noyau ne possède aucun mécanisme de réparation de ces trois ressources lors d’une défaillance catastrophique.

## Lecture du code

Source dans [panic.c](../../src/kernel/panic/panic.c).

### `stop_cpu()`

```c
static __attribute__((noreturn)) void stop_cpu(void)
{
    for (;;)
        __asm__ volatile ("cli; hlt" ::: "memory");
}
```

### `begin_panic()`

```c
static void begin_panic(const char *reason)
{
    __asm__ volatile ("cli" ::: "memory");
    if (panicking)
        stop_cpu();
    panicking = 1u;
    vga_put_text_color("KERNEL PANIC", 0u, VGA_LIGHT_RED);
    vga_put_text_color(reason, 80u, VGA_LIGHT_RED);
}
```

### `kernel_panic()`

```c
void kernel_panic(const char *reason)
{
    begin_panic(reason);
    stop_cpu();
}
```

### `exception_panic()`

```c
void __attribute__((noreturn)) exception_panic(const struct trap_frame *f)
{
    uint32_t cr2;
    __asm__ volatile ("mov %%cr2,%0" : "=r"(cr2));
    begin_panic(f->vector == 14u ? "Page fault" :
                f->vector == 13u ? "General protection" :
                f->vector == 6u ? "Invalid opcode" : "Processor exception");
    vga_print_hex_color("VECTOR ", f->vector, 2u, VGA_LIGHT_RED);
    vga_print_hex_color("ERROR ", f->error, 3u, VGA_LIGHT_RED);
    vga_print_hex_color("EIP ", f->eip, 4u, VGA_LIGHT_RED);
    vga_print_hex_color("CS ", f->cs & 0xffffu, 5u, VGA_LIGHT_RED);
    vga_print_hex_color("EFLAGS ", f->eflags, 6u, VGA_LIGHT_RED);
    if (f->vector == 14u)
    {
        vga_print_hex_color("CR2 ", cr2, 7u, VGA_LIGHT_RED);
        vga_put_text_color(f->error & 1u ? "protection" : "absent", 640u, VGA_LIGHT_RED);
        vga_put_text_color(f->error & 2u ? "write" : "read", 655u, VGA_LIGHT_RED);
        vga_put_text_color(f->error & 4u ? "user" : "supervisor", 663u, VGA_LIGHT_RED);
        if (f->error & 8u)
            vga_put_text_color("reserved bit", 680u, VGA_LIGHT_RED);
    }
    if ((f->cs & 3u) == 3u)
    {
        const struct user_trap_frame *user = (const struct user_trap_frame *)f;
        vga_print_hex_color("USER ESP ", user->esp, 9u, VGA_LIGHT_RED);
        vga_print_hex_color("USER SS ", user->ss & 0xffffu, 10u, VGA_LIGHT_RED);
    }
    stop_cpu();
}
```
