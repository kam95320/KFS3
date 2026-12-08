set pagination off
set confirm off
target remote | qemu-system-i386 -m 3M -cdrom build/ring3/00.iso -display none -serial none -monitor none -no-reboot -no-shutdown -debugcon file:/tmp/kfs-final-logs/t01.guest -device isa-debug-exit,iobase=0xf4,iosize=4 -S -gdb stdio
hbreak *ring3_enter
continue
set $ret = *(unsigned int*)$esp
delete breakpoints
hbreak *$ret
continue
echo RETURN FROM FIRST RING3 SIGNAL\n
info registers cs ss ds es fs gs eip esp eflags cr0 cr3
detach
