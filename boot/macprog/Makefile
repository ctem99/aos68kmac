# Mac programs on AmigaOS: make -C boot/macprog (after boot/'s own needs: m68k-elf-gcc, python3). Output: out/OpenMacProgram
B      = ..
O      = out
OS31SRC ?= /Volumes/osport/resources/os/src/amigaos/amiga-os-src-3.1
CC     = m68k-elf-gcc
CF     = -mcpu=68040 -O2 -ffreestanding -fno-builtin -fno-tree-loop-distribute-patterns -fno-delete-null-pointer-checks -nostdlib -Wall \
         -Wno-array-bounds -fno-auto-inc-dec -fomit-frame-pointer $(CDEF) -I$(OS31SRC)/v40/include -Wno-int-conversion -Wno-pointer-sign
OBJ    = $(O)/low.o $(O)/host.o $(O)/trap.o $(O)/map.o $(O)/rom.o $(O)/gate.o
all: $(O)/OpenMacProgram $(O)/MacProgramNames
# hook.c alone: names of Mac programs in the Shell
$(O)/MacProgramNames: $(O)/hook.o $(B)/bench/hwprobe/hwprobe.ld $(B)/p96/elf2hunk.py
	m68k-elf-ld -q -T $(B)/bench/hwprobe/hwprobe.ld -o $(O)/hook.elf $(O)/hook.o
	python3 -I $(B)/net/chkautoinc.py $(O)/hook.elf
	python3 -I $(B)/p96/elf2hunk.py $(O)/hook.elf $@
$(O)/hook.o $(O)/copy.o: macbin.h
$(O)/%.o: %.c macprog.h Makefile
	@mkdir -p $(O)
	$(CC) $(CF) -c $< -o $@
$(O)/%.o: %.S Makefile
	@mkdir -p $(O)
	$(CC) $(CF) -c $< -o $@
$(O)/OpenMacProgram: $(OBJ) $(B)/bench/hwprobe/hwprobe.ld $(B)/p96/elf2hunk.py
	m68k-elf-ld -q -T $(B)/bench/hwprobe/hwprobe.ld -o $(O)/macprog.elf $(OBJ) $$($(CC) -mcpu=68040 -print-libgcc-file-name)
	python3 -I $(B)/net/chkautoinc.py $(O)/macprog.elf
	python3 -I $(B)/p96/elf2hunk.py $(O)/macprog.elf $@
