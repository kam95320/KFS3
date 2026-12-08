# Deux politiques de break

Les deux fonctions reçoivent un incrément signé. Le succès rend l’ancienne borne exclusive, zéro interroge la borne et l’erreur rend `(void *)-1`. Une soustraction en entier non signé permet de traiter INT32_MIN. La capacité est testée avant l’addition.

```text
vbrk     |<-- octets utilisés -->| marge | page suivante
kbrk     |<------- pages du heap ------->|
```

Le break virtuel avance à l’octet, mais `virtual_mapped_end` reste aligné sur 4096. Une réduction à l’intérieur de la dernière page la conserve. Une extension acquiert seulement les pages franchies. Le heap expose un break aligné qui conserve toujours sa première page. Une réduction exige une queue entièrement libre et un en-tête restant utilisable. Les deux gestionnaires vérifient chaque mapping avant restitution. Les suites testent aussi collision, épuisement au milieu d’une extension et compteurs après rollback. Ces contrats sont ceux de ce noyau pédagogique.

## Lecture du code

Source dans [vbrk.c](../../src/memory/virtual/vbrk.c).

### `vbrk()`

```c
void *vbrk(int32_t increment)
{
    uint32_t old_break;
    uint32_t new_break;
    uint32_t decrease;

    old_break = virtual_break;

    if (increment == 0)
        return (void *)(uintptr_t)old_break;

    if (increment > 0)
    {
        if ((uint32_t)increment >
            VBRK_END - old_break)
            return (void *)-1;

        new_break = old_break + (uint32_t)increment;

        if (vbrk_grow(new_break) != 0)
            return (void *)-1;
    }
    else
    {
        decrease = 0u - (uint32_t)increment;

        if (decrease > old_break - VBRK_START)
            return (void *)-1;

        new_break = old_break - decrease;

        vbrk_shrink(new_break);
    }

    virtual_break = new_break;

    return (void *)(uintptr_t)old_break;
}
```

### `kbrk()`

```c
void *kbrk(int32_t increment)
{
    uint32_t old_break;
    uint32_t count;
    uint32_t decrease;

    if (!heap_ready)
        return (void *)-1;

    old_break = heap_mapped_end;

    if (increment == 0)
        return (void *)(uintptr_t)old_break;

    if (increment % (int32_t)PAGE_SIZE != 0)
        return (void *)-1;

    if (increment > 0)
    {
        count = (uint32_t)increment / PAGE_SIZE;

        if (heap_grow(count) != 0)
            return (void *)-1;
    }
    else
    {
        decrease = 0u - (uint32_t)increment;
        count = decrease / PAGE_SIZE;

        if (heap_shrink(count) != 0)
            return (void *)-1;
    }

    return (void *)(uintptr_t)old_break;
}
```
