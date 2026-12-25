# AHI's driver for the Mac's sound chip: macsound.audio (DEVS:AHI) and its mode file MACSOUND (DEVS:AudioModes).
# Output: ../out/ahi/
CC     = m68k-elf-gcc
LD     = m68k-elf-ld
CFLAGS = -mcpu=68020 -O2 -ffreestanding -fno-builtin -fno-tree-loop-distribute-patterns -fno-delete-null-pointer-checks -fomit-frame-pointer -nostdlib -Wall -Wno-array-bounds -fno-auto-inc-dec
O     ?= ../out/ahi
H2E    = python3 -I ../p96/elf2hunk.py

all: $(O)/macsound.audio $(O)/MACSOUND

$(O):
	mkdir -p $(O)

$(O)/ahi.o: ahi.S $(O)/ahi.o.cmd | $(O)
	$(CCMD) $(DEP) -c $< -o $@
$(O)/driver.o: driver.c $(O)/driver.o.cmd | $(O)
	$(CCMD) $(DEP) -c $< -o $@

$(O)/macsound.audio: $(O)/ahi.o $(O)/driver.o ../cd32/cd32.ld
	$(LD) -q -T ../cd32/cd32.ld -o $(O)/macsound.elf $(O)/ahi.o $(O)/driver.o $$($(CC) -mcpu=68020 -print-libgcc-file-name)
	python3 -I ../net/chkops.py $(O)/macsound.elf
	$(H2E) $(O)/macsound.elf $@

$(O)/MACSOUND: modes.py | $(O)
	python3 -I modes.py $@

# build dependencies (../deps.mk): each compile's flag record and the headers it read
include ../deps.mk
-include $(wildcard $(O)/*.d)
