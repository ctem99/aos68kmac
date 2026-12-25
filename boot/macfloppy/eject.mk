# EjectFloppy (ejectfloppy.c): the command that puts the disk out of the floppy drive, for C: and Tools/; apart from
# the device's Makefile. make -C macfloppy -f eject.mk; output: ../out/macfloppy/EjectFloppy
CC      = m68k-elf-gcc
LD      = m68k-elf-ld
OBJCOPY = m68k-elf-objcopy
CFLAGS  = -mcpu=68020 -O2 -ffreestanding -fno-builtin -fno-tree-loop-distribute-patterns -fno-delete-null-pointer-checks -nostdlib -Wall -Wno-array-bounds
O      ?= ../out/macfloppy

eject: $(O)/EjectFloppy
.PHONY: eject

$(O)/EjectFloppy: CF = -mpcrel -fomit-frame-pointer
$(O)/EjectFloppy: ejectfloppy.c ../bench/mkhunk.py ../stage2.ld $(O)/EjectFloppy.cmd
	mkdir -p $(O)
	$(CCMD) $(DEP) -c ejectfloppy.c -o $(O)/ejectfloppy.o
	$(LD) --defsym BASE=0 -T ../stage2.ld -o $(O)/ejectfloppy.elf $(O)/ejectfloppy.o
	python3 -I ../net/chkops.py $(O)/ejectfloppy.elf
	$(OBJCOPY) -O binary $(O)/ejectfloppy.elf $(O)/ejectfloppy.bin
	python3 -I ../bench/mkhunk.py $(O)/ejectfloppy.bin $@

# build dependencies (../deps.mk): the compile's flag record and the headers it read
include ../deps.mk
-include $(wildcard $(O)/*.d)
