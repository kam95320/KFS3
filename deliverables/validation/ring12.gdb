set pagination off
set confirm off
target remote | qemu-system-i386 -m 3M -cdrom build/ring3/12.iso -display none -serial none -monitor none -no-reboot -no-shutdown -debugcon file:/tmp/kfs-final-logs/t12.guest -device isa-debug-exit,iobase=0xf4,iosize=4 -S -gdb stdio
hbreak *0x10689c
continue
echo BEFORE IRETD (at instruction)\n
info registers cs ss ds es fs gs eip esp eflags cr0 cr2 cr3
x/5wx &tss
x/5wx $esp
delete breakpoints
hbreak *0x00800160
continue
echo USER BEFORE PUSH\n
info registers cs ss ds es fs gs eip esp eflags cr0 cr2 cr3
delete breakpoints
hbreak *ring3_dispatch
continue
echo HANDLER AT ENTRY\n
info registers cs ss ds es fs gs eip esp eflags cr0 cr2 cr3
x/19wx *(unsigned int*)($esp+4)
monitor info registers
detach
