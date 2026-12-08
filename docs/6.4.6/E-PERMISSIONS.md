# E — Retrait contrôlé de la permission RW

## Objectif et problème

Charger le code et initialiser les données en RW, puis publier ces
pages en RO tout en gardant CR0.WP actif. Le contrôle doit porter sur
la page déjà possédée et éviter toute traduction TLB résiduelle en RW.

## Fonctions et algorithme

`seal(virt, phys)` dans `src/tests/ring3/ring3_test.c` compare la PA
avant et après l’appel et vérifie les refus directs. Dans
`src/memory/user/user_memory.c`, `user_page_seal(virt)` valide plage et
alignement, masque les interruptions, lit l’index et retrouve `phys`.
Elle vérifie PMM, propriété et PTE, puis affecte temporairement la VA à
`user_seal_target`. `user_can_seal(virt, phys)` compare cette VA et le
couple enregistré. Dans `src/memory/vmm/vmm.c`, `vmm_seal_user_page`
contrôle la frame, la garde et les bits du PTE. Elle efface uniquement
RW et invalide cette VA. L’UMM révoque la garde, efface ensuite RW dans ses métadonnées,
revalide le mapping et restaure IF.

```text
avant : UMM[VA] = PA | USER | RW      PTE = PA | P | USER | RW
après : UMM[VA] = PA | USER           PTE = PA | P | USER
                                      |
                                      +-- INVLPG VA
```

## Erreurs, expérience et limites

Une VA non alignée, en dehors de la plage, absente ou déjà RO renvoie
une erreur récupérable. Une propriété qui diverge de son mapping déclenche
le chemin fatal UMM. T19 efface artificiellement le PTE d’une page
encore possédée et exige le diagnostic UMM. La page kernel témoin garde
ses droits. T06 et T13 déclenchent la #PF d’écriture sur une page RO et
T04 lit la donnée RO initialisée. Les résultats sont dans le
[rapport](VALIDATION.md).

En soutenance, relier les bits P, RW, U/S, CR0.WP et l’invalidation du
TLB. RO règle l’écriture. Cette configuration de pagination i386 ne
dispose pas d’un bit NX.

## Code exact

### `src/memory/user/user_memory.c`

```c
int user_can_seal(uint32_t virt, uint32_t phys)
{
    return user_seal_target == virt && user_owns_mapping(virt, phys);
}

int user_page_seal(uint32_t virt)
{
    uint32_t irq_flags;
    uint32_t index;
    uint32_t phys;
    int result = -1;

    if (!valid_user_page(virt))
        return -1;

    irq_flags = user_irq_save();
    index = user_page_index(virt);
    phys = user_owned_frame(virt);
    if (user_frames[index] == 0u)
    {
        uint32_t entry = paging_user_table()[index];

        if (entry & PAGE_PRESENT)
            user_memory_halt("unowned user mapping", virt, entry & FRAME_MASK);
        goto done;
    }
    if (!user_check_mapping(virt))
        user_memory_halt("invalid owned mapping", virt, phys);
    if (scratch_phys != 0u || user_map_target != 0u || user_unmap_target != 0u ||
        user_seal_target != 0u || paging_vmm_table()[PAGE_ENTRIES - 1u] != 0u)
        user_memory_halt("stale authorization or scratch", virt, phys);
    if (!(user_frames[index] & PAGE_WRITABLE))
        goto done;

    user_seal_target = virt;
    if (vmm_seal_user_page(virt, phys) != 0)
        user_memory_halt("seal user mapping", virt, phys);
    user_seal_target = 0u;
    user_frames[index] &= ~PAGE_WRITABLE;
    if (!user_check_mapping(virt))
        user_memory_halt("invalid sealed mapping", virt, phys);
    result = 0;

done:
    user_irq_restore(irq_flags);
    return result;
}
```

### `src/memory/vmm/vmm.c`

```c
int vmm_seal_user_page(uint32_t virt, uint32_t phys)
{
    uint32_t *entry;
    uint32_t required = PAGE_PRESENT | PAGE_USER | PAGE_WRITABLE;

    if (virt < USER_START || virt >= USER_END || !valid_virtual_page(virt) ||
        !frame_is_allocated(phys) || !user_can_seal(virt, phys))
        return -1;

    entry = &paging_user_table()[(virt >> 12) & (PAGE_ENTRIES - 1u)];
    if ((*entry & (0xfffff000u | required)) != (phys | required))
        return -1;

    *entry &= ~PAGE_WRITABLE;
    __asm__ volatile ("invlpg (%0)" :: "r"((uintptr_t)virt) : "memory");
    return 0;
}
```

### `src/tests/ring3/ring3_test.c`

```c
static void seal(uint32_t virt, uint32_t phys)
{
    TEST_REQUIRE(vmm_seal_user_page(virt, phys) != 0);
    TEST_REQUIRE(user_page_seal(virt) == 0 && physical(virt) == phys);
    TEST_REQUIRE(user_page_seal(virt) != 0 && !user_can_seal(virt, phys));
}
```
