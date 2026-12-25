# aos68kmac networking over the Mac's own Ethernet port and the BlueSCSI DaynaPORT (Wi-Fi):
#   ../out/net/macether.device, daynaport.device   SANA-II drivers (DEVS:Networks; sana2.c, device.S), linked like
#                                 p96/Mac.card (one hunk + RELOC32)
#   ../out/net/macppp.device      SANA-II driver for PPP and SLIP on serial.device (the same way)
#   ../out/net/MacPPP             the program that makes its connection (pppcmd.c; the scripts ppp-up, ppp-down)
#   ../out/net/dhcpc, httpget     AmiTCP tools (position independent, one code hunk each, as bench/)
#   ../out/net/ethtest, netecho   test programs
# Installed with install.py (AmiTCP/IP 3.0b2 comes from its Aminet archive).
CC      = m68k-elf-gcc
LD      = m68k-elf-ld
OBJCOPY = m68k-elf-objcopy
# -fno-auto-inc-dec: m68k-elf-gcc 16.2 -O2 emits "move.b (a0)+,0(a0,a5.l)" for byte-copy loops and computes
# the destination as if a0 were not yet incremented; the CPU evaluates the source operand (with the increment)
# before the destination (qemu target/m68k get_areg() returns the pending write-back), so every byte lands one
# too far. chkautoinc.py rejects any such instruction in the output (run by chkops.py, which also checks opcodes).
CFLAGS  = -mcpu=68040 -O2 -ffreestanding -fno-builtin -fno-tree-loop-distribute-patterns -fno-auto-inc-dec -fno-delete-null-pointer-checks -nostdlib -Wall -Wno-array-bounds -fomit-frame-pointer
PIC     = -mpcrel
O       = ../out/net

all: $(O)/macether.device $(O)/daynaport.device $(O)/macppp.device $(O)/MacPPP $(O)/dhcpc $(O)/httpget $(O)/ethtest $(O)/netecho

$(O)/rt.o: CF =
$(O)/rt.o: rt.S $(O)/rt.o.cmd
	mkdir -p $(O)
	$(CCMD) $(DEP) -c rt.S -o $@
$(O)/daynaport.device: NAME = dayna
$(O)/macether.device: NAME = macether
$(O)/macppp.device: NAME = macppp
$(O)/%s.o: %.S device.S $(O)/%s.o.cmd
	$(CCMD) $(DEP) -c $< -o $@
$(O)/%c.o: %.c $(O)/%c.o.cmd
	$(CCMD) $(DEP) -c $< -o $@

$(O)/daynaport.device: $(O)/daynas.o $(O)/daynac.o
$(O)/macether.device: $(O)/macethers.o $(O)/macetherc.o
$(O)/macppp.device: $(O)/macppps.o $(O)/macpppc.o
$(O)/daynaport.device $(O)/macether.device $(O)/macppp.device: $(O)/rt.o ../p96/card.ld ../p96/elf2hunk.py
	$(LD) -q -T ../p96/card.ld -o $(O)/$(NAME).elf $(O)/$(NAME)s.o $(O)/$(NAME)c.o $(O)/rt.o $$($(CC) -mcpu=68040 -print-libgcc-file-name)
	python3 -I chkops.py $(O)/$(NAME).elf
	python3 -I ../p96/elf2hunk.py $(O)/$(NAME).elf $@

# position independent: any absolute (R_68K_32) relocation would be wrong after mkhunk
$(O)/dhcpc $(O)/httpget $(O)/ethtest $(O)/netecho $(O)/pppcmd: CF = $(PIC)
$(O)/%: %.c $(O)/%.cmd $(O)/rt.o ../bench/mkhunk.py ../stage2.ld
	$(CCMD) $(DEP) -c $< -o $(O)/$*.o
	! m68k-elf-objdump -r $(O)/$*.o | grep -q 'R_68K_32 '
	$(LD) --defsym BASE=0 -T ../stage2.ld -o $(O)/$*.elf $(O)/$*.o $(O)/rt.o
	python3 -I chkops.py $(O)/$*.elf
	$(OBJCOPY) -O binary $(O)/$*.elf $(O)/$*.bin
	python3 -I ../bench/mkhunk.py $(O)/$*.bin $@
# built under its source's name: MacPPP.elf and macppp.elf are one file where case does not count
$(O)/MacPPP: $(O)/pppcmd
	cp $< $@

clean:
	rm -rf $(O)

# build dependencies (../deps.mk): each compile's flag record and the headers it read
include ../deps.mk
-include $(wildcard $(O)/*.d)
