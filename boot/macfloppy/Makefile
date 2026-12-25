# macfloppy.device: the floppy drive of a Mac with a SWIM2 controller as a trackdisk-like exec device, a file for DEVS:.
# Output: ../out/macfloppy/
CC     = m68k-elf-gcc
LD     = m68k-elf-ld
CFLAGS = -mcpu=68020 -O2 -ffreestanding -fno-builtin -fno-tree-loop-distribute-patterns -fno-delete-null-pointer-checks -fomit-frame-pointer -nostdlib -Wall -Wno-array-bounds -fno-auto-inc-dec
O     ?= ../out/macfloppy
H2E    = python3 -I ../p96/elf2hunk.py
OBJS   = $(O)/device.o $(O)/macfloppy.o $(O)/swim2.o $(O)/gcr.o

all: $(O)/macfloppy.device

$(O):
	mkdir -p $(O)

$(O)/%.o: %.S $(O)/%.o.cmd | $(O)
	$(CCMD) $(DEP) -c $< -o $@
$(O)/%.o: %.c $(O)/%.o.cmd | $(O)
	$(CCMD) $(DEP) -c $< -o $@

$(O)/macfloppy.device: $(OBJS) macfloppy.ld
	$(LD) -q -T macfloppy.ld -o $(O)/macfloppy.elf $(OBJS) $$($(CC) -mcpu=68020 -print-libgcc-file-name)
	python3 -I ../net/chkops.py $(O)/macfloppy.elf
	$(H2E) $(O)/macfloppy.elf $@

# build dependencies (../deps.mk): each compile's flag record and the headers it read
include ../deps.mk
-include $(wildcard $(O)/*.d)
