# Declaration ROMs of a test display card for qemu's nubus-macfb (../../docs/bench.md "A second display").
# Output: ../../out/nubusrom.rom (8 and 32 bits), ../../out/nubusrom-mdc8.rom (8 bits, the hardware id of a card
# whose registers are other ones: what looks at the id must take the generic way)
CC     = m68k-elf-gcc
CFLAGS = -mcpu=68040 -nostdlib -Wall
PY     = python3 -I
O     ?= ../../out
W      = $(O)/nubusrom

all: $(O)/nubusrom.rom $(O)/nubusrom-mdc8.rom

$(W)/decl1.o: CF = -DNMODES=1
$(W)/decl2.o: CF = -DNMODES=2
$(W)/decl1.o $(W)/decl2.o: $(W)/%.o: declrom.S $(W)/%.o.cmd
	$(CCMD) $(DEP) -c declrom.S -o $@

$(O)/nubusrom.rom: $(W)/decl2.o mkrom.py
	$(PY) mkrom.py $< $@ 0x7777 2
$(O)/nubusrom-mdc8.rom: $(W)/decl1.o mkrom.py
	$(PY) mkrom.py $< $@ 25 1

# build dependencies (../../deps.mk): each compile's flag record
include ../../deps.mk
-include $(wildcard $(W)/*.d)
