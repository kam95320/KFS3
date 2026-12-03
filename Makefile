CC = gcc
LD = ld
NASM = nasm
BUILD = build
KERNEL = $(BUILD)/kernel.elf
ISO = $(BUILD)/kfs2.iso
CPPFLAGS += -Isrc
CFLAGS = -m32 -march=i386 -std=c99 -Wall -Wextra -Werror \
	-ffreestanding -fno-stack-protector -fno-builtin \
	-nostdlib -nodefaultlibs -fno-pie -fno-pic \
	-fno-asynchronous-unwind-tables -fno-unwind-tables -MMD -MP
SOURCES = src/kernel/kernel.c src/drivers/vga/vga.c \
          src/arch/i386/gdt.c src/arch/i386/stack.c \
          src/memory/paging/paging.c src/memory/pmm/pmm.c src/tests/pmm/pmm_test.c \
          src/memory/vmm/vmm.c src/tests/vmm/vmm_test.c \
          src/memory/heap/heap.c src/tests/heap/heap_test.c src/tests/heap/heap_alloc_test.c \
          src/tests/heap/heap_free_test.c src/tests/heap/heap_size_test.c \
          src/tests/heap/heap_grow_test.c src/tests/heap/heap_stress_test.c \
          src/memory/virtual/vmalloc.c src/memory/virtual/vbrk.c

OBJECTS = $(BUILD)/arch/i386/boot.o $(SOURCES:src/%.c=$(BUILD)/%.o)

ifeq ($(VMM_TEST),1)
CFLAGS += -DVMM_TEST
SOURCES += src/tests/vmm/vmm_test_runner.c
OBJECTS += $(BUILD)/tests/vmm/vmm_test_fault.o
endif

ifeq ($(HEAP_TEST),1)
CFLAGS += -DHEAP_TEST
endif

ifeq ($(VMALLOC_TEST),1)
CFLAGS += -DVMALLOC_TEST
SOURCES += src/tests/virtual/vmalloc_test.c
endif

SUITE_FLAG_pmm = -DPMM_TEST
SUITE_FLAG_vbrk = -DVBRK_TEST
SUITE_FLAG_kbrk = -DKBRK_TEST
SUITE_FLAG_kbrk-fatal = -DKBRK_FATAL_TEST
CFLAGS += $(SUITE_FLAG_$(SUITE))

ifneq ($(filter vbrk kbrk,$(SUITE)),)
SOURCES += src/tests/brk/brk_test.c
endif

ifeq ($(SUITE),kbrk-fatal)
SOURCES += src/tests/brk/brk_fatal_test.c
endif

TEST_TARGETS = check test-pmm test-vmm test-heap test-vmalloc test-vbrk test-kbrk

.PHONY: all clean fclean re run test $(TEST_TARGETS)
.NOTPARALLEL:

all: $(ISO)

$(BUILD)/%.o: src/%.asm
	mkdir -p $(@D)
	$(NASM) -f elf32 $< -o $@

$(BUILD)/%.o: src/%.c Makefile
	mkdir -p $(@D)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(KERNEL): $(OBJECTS) linker.ld
	$(LD) -m elf_i386 -T linker.ld -o $@ $(OBJECTS)
	test "$$(wc -c < $@)" -lt 10000000

$(ISO): $(KERNEL) boot/grub/grub.cfg
	mkdir -p $(BUILD)/iso/boot/grub
	cp $(KERNEL) $(BUILD)/iso/boot/kernel.elf
	cp boot/grub/grub.cfg $(BUILD)/iso/boot/grub/grub.cfg
	grub-mkrescue -o $@ $(BUILD)/iso

check: all
	grub-file --is-x86-multiboot $(KERNEL)
	test -z "$$(nm -u $(KERNEL))"
	test "$$(wc -c < $(ISO))" -lt 10000000
	PYTHONDONTWRITEBYTECODE=1 python3 tests/check_boot.py $(abspath $(ISO)) $(abspath $(KERNEL)) $(abspath $(BUILD)/checks)

# Every guest gets its own object files and ISO, even with make -j.
test-pmm test-vmm test-heap test-vmalloc test-vbrk: test-%:
	$(MAKE) BUILD=$(BUILD)/$* SUITE=$* VMM_TEST=$(if $(filter vmm,$*),1,0) \
		HEAP_TEST=$(if $(filter heap,$*),1,0) VMALLOC_TEST=$(if $(filter vmalloc,$*),1,0) all
	PYTHONDONTWRITEBYTECODE=1 python3 $(if $(filter pmm vbrk,$*),tests/check_memory.py $*,tests/check_$*.py) $(BUILD)/$*/kfs2.iso

test-kbrk:
	$(MAKE) BUILD=$(BUILD)/kbrk SUITE=kbrk VMM_TEST=0 HEAP_TEST=0 VMALLOC_TEST=0 all
	$(MAKE) BUILD=$(BUILD)/kbrk-fatal SUITE=kbrk-fatal VMM_TEST=0 HEAP_TEST=0 VMALLOC_TEST=0 all
	PYTHONDONTWRITEBYTECODE=1 python3 tests/check_memory.py kbrk $(BUILD)/kbrk/kfs2.iso $(BUILD)/kbrk-fatal/kfs2.iso

test:
	+@failed=0; passed=0; \
	for suite in $(TEST_TARGETS); do \
		if $(MAKE) "$$suite"; then \
			printf '%s : PASS\n' "$$suite"; passed=$$((passed + 1)); \
		else \
			printf '%s : FAIL\n' "$$suite"; failed=$$((failed + 1)); \
		fi; \
	done; \
	printf '\nSuites réussies : %d | Suites échouées : %d\n' "$$passed" "$$failed"; \
	test "$$failed" -eq 0

clean:
	rm -rf $(BUILD) build-lab

fclean: clean
	rm -f kernel.elf kfs1.iso

re: fclean
	$(MAKE) all

run: all
	qemu-system-i386 -cdrom $(ISO)

-include $(OBJECTS:.o=.d)
