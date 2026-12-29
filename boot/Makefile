# aos68kmac real-Mac boot image (BlueSCSI). See README.md.
CC      = m68k-elf-gcc
LD      = m68k-elf-ld
OBJCOPY = m68k-elf-objcopy
# -fno-delete-null-pointer-checks: address 0 is memory here (vectors, page 0). Without it -O2 drops a null
# test that follows a dereference and puts a trap (TRAP #7) on a path that reads through a null pointer
# (-fisolate-erroneous-paths-dereference needs -fdelete-null-pointer-checks).
# -Werror=sequence-point: a variable changed and read in one expression without a sequence point (C11 6.5p2: undefined)
# fails the build; -Wall only warned of P7's "m[3 + i] = id[i++]" (cart/vecs.c ires_check), which dropped the ')'
CFLAGS  = -mcpu=68040 -O2 -ffreestanding -fno-builtin -fno-tree-loop-distribute-patterns -fno-delete-null-pointer-checks \
          -nostdlib -Wall -Wno-array-bounds -Werror=sequence-point
# driver partition: our driver (macdrv/macdrv.S); DRIVER=$(DONOR) builds the image with the A/UX 3.1 driver
DONOR   = /Volumes/osport/resources/os/hddump/appleaux/AUX31/AUX31.img
DRIVER  ?= $(O)/macdrv.bin
PY      = python3 -I
# net/chkops.py: every compiled binary is checked, in its functions only (ELF symbol table), for the
# m68k-elf-gcc 16.2 -O2 auto-increment miscompile ("move.b (a0)+,0(a0,a5.l)", net/chkautoinc.py) and for
# MOVE16, TAS, CAS, CAS2, ILLEGAL and gcc's TRAP #7; --fpu (the cartridge) also for FPU instructions;
# --allow function:RULE for a test program's deliberate instruction
CHKBIN  = $(PY) net/chkops.py
# make RELEASE=1: no diagnostic log text in stage 2, the cartridge and Mac.card (-DRELEASE), neutral
# RomTag and partition names, no RAM log (cart/bootlog.c); output in out/release/, checked by "make scan"
RELEASE ?=
RELFLAGS = $(if $(filter 1,$(RELEASE)),-DRELEASE)
# release builds scan what they produce (scan.py, "Trace scan" below); a hit fails the build
SCAN     = $(if $(filter 1,$(RELEASE)),$(PY) scan.py,@true)
CFLAGS += $(RELFLAGS)
# make KEYLOG=1 O=out/keylog: test build that logs every ADB key and mouse-button change (cart/adb.c)
CFLAGS += $(if $(filter 1,$(KEYLOG)),-DKEYLOG)
# make BLITCHECK=1 O=out/blitcheck: test build that runs every blit a fast path takes also through the general loop
# and compares the two (cart/chip.c blit_check; test blitcheck)
CFLAGS += $(if $(filter 1,$(BLITCHECK)),-DBLITCHECK)
# make RNDLAPS=1: test build whose renderer clocks its line loop's parts as well (cart/diag.h D_RND_LPARTS; HWProbe SPEED
# prints them; about 1.8 us a lap in qemu, three to ten a line; run as docs/diagnostics.md "Speed set" says, then make)
RNDLAPS ?=
CFLAGS += $(if $(filter 1,$(RNDLAPS)),-DRNDLAPS)
# make RNDCHECK=1: test build whose renderer draws every 8th frame that left rows as they were whole again and compares
# (cart/vecs.c rnd_check)
RNDCHECK ?=
CFLAGS += $(if $(filter 1,$(RNDCHECK)),-DRNDCHECK)
# Output directory and chip set. "make" = $(O)/ with the AGA chip set presented (Alice/Lisa ids,
# -DCHIPSET_AGA); "make ocs" = the same sources with the OCS chip set: a separate BlueSCSI image,
# out/ocs/HD00_512.hda (and out/ocs/vecs.elf).
O       ?= $(if $(filter 1,$(RELEASE)),out/release,out)
CHIPSET ?= aga
CHIPFLAGS = $(if $(filter ocs,$(CHIPSET)),,-DCHIPSET_AGA)
OUT     = $(O)/HD00_512.hda
# single-disk image: boot pieces + the Workbench partition (like an A/UX install disk)
AMIGA_PART ?= $(HOME)/Documents/WinUAE/HDF/WB31-CLEAN.hdf
SINGLE  = $(O)/HD0_512-single.hda

all: $(OUT) $(O)/vecs.elf
	$(SCAN) $(O)/macdrv.bin $(O)/stage2.bin $(O)/cart.bin $(O)/bootmenu.mod $(O)/drives.mod $(O)/kickfile.mod $(O)/akiko.mod $(O)/chunky.mod $(O)/savestate.mod $(O)/chips.mod $(O)/pad.mod $(O)/diskcache.mod $(FOLDERFS) $(MACFS) $(HWT) $(OUT)

ocs:
	$(MAKE) O=out/ocs CHIPSET=ocs all
.PHONY: ocs

# The compiled parts: what an image and the Amiga volume take from this build, none of it made from a ROM, so they
# build with no ROM file present and are the same whatever ROM is selected. mkimage.py makes an
# image from them and the ROM (and the AROS extension image), its only ROM input: what the image takes from the ROM
# (the cartridge's ROM data, the fonts of stage 2's gate and of the hardware test) it makes at image time.
# "make RELEASE=1 parts": the shipped parts (docs/release.md), in out/release, scanned. What the image tool takes of them stands in hosttool.py PARTS:
# a part made here and missing there reaches no image.
PARTS = $(O)/macdrv.bin $(O)/stage1.bin $(O)/stage2.bin $(O)/cart.bin $(O)/bootmenu.mod $(O)/hwtest/hwtest.img \
        $(O)/drives.mod $(O)/kickfile.mod $(O)/akiko.mod $(O)/chunky.mod $(O)/savestate.mod $(O)/chips.mod $(O)/pad.mod $(O)/diskcache.mod $(O)/folderfs/FolderFileSystem $(O)/ShutDown $(O)/Floppy $(O)/LoadRecords
parts: $(PARTS)
	$(MAKE) -C p96 O=$(abspath $(O))/p96 RELEASE=$(RELEASE)
	$(MAKE) -C macfs O=$(abspath $(O))/macfs RELEASE=$(RELEASE)
	$(SCAN) $(PARTS) $(O)/p96/Mac.card $(O)/macfs/MacFileSystem $(O)/macfs/MacFileSystem.hfsplus $(O)/macfs/MacFileSystem.hfspluswrite $(O)/macfs/MacFileSystem.iso
.PHONY: parts

$(O):
	mkdir -p $(O)

# Mac disk driver of the driver partition (docs/loader.md "Disk driver"): position independent, entered at 0;
# the ROM of every 68k Mac enters it, so it is assembled for the 68000
$(O)/macdrv.bin: CF = $(M68000)
$(O)/macdrv.bin: macdrv/macdrv.S $(O)/macdrv.bin.cmd | $(O)
	$(CCMD) $(DEP) -c macdrv/macdrv.S -o $(O)/macdrv.o
	$(LD) -Ttext=0 -o $(O)/macdrv.elf $(O)/macdrv.o
	$(OBJCOPY) -O binary $(O)/macdrv.elf $@

$(O)/stage1.bin: stage1.S $(O)/stage1.bin.cmd | $(O)
	$(CCMD) $(DEP) -c stage1.S -o $(O)/stage1.o
	$(LD) -Ttext=0 -o $(O)/stage1.elf $(O)/stage1.o
	$(OBJCOPY) -O binary $(O)/stage1.elf $@
	test $$(wc -c < $@) -eq 1024

# make S2FLAGS=-DHWINFO48=0x0101 O=out/s48: test build, the loader hands over a serial configuration
# word (HWINFO[48], layout in cart/devices/serial.c) whatever the saved settings say;
# make S2FLAGS=-DRAMCAP=0x01400000 O=out/r20: the loader hands over that many bytes of RAM (stage2.c)
# make S2FLAGS=-DVRAMCAP=0x7F000 O=out/vram512: the video RAM cut to that many bytes from the video
# sResource's minor base, a 512 KB DAFB (stage2.c vm_scan; test vram512)
S2FLAGS ?=
# -Os: its code reaches its data with 16-bit PC offsets (stage2.ld)
$(O)/stage2.o: CF = -Os $(CHIPFLAGS) $(S2FLAGS) -mpcrel
$(O)/stage2.o: stage2.c $(O)/stage2.o.cmd | $(O)
	$(CCMD) $(DEP) -c stage2.c -o $@
# further displays (s2video.c, boards.h); -Os because its code lies between stage2.o's code and data (stage2.ld)
$(O)/s2video.o: CF = -Os $(S2FLAGS) -mpcrel
$(O)/s2video.o: s2video.c $(O)/s2video.o.cmd | $(O)
	$(CCMD) $(DEP) -c s2video.c -o $@
# the countdown's picture (s2boing.c, boing.h)
$(O)/s2boing.o: CF = -Os -fno-merge-constants $(S2FLAGS) -mpcrel
$(O)/s2boing.o: s2boing.c $(O)/s2boing.o.cmd | $(O)
	$(CCMD) $(DEP) -c s2boing.c -o $@
# ADB game pads (s2pad.c, pad/pad.h)
# make S2FLAGS=-DPADSIM=3 O=out/s2pad: test build, of two ADB devices with original address 3 the one at 3 counts as a
# pad of that type (pad/pad.h) without being asked (qemu: -device adb-mouse)
$(O)/s2pad.o: CF = -Os -fno-merge-constants $(S2FLAGS) -mpcrel
$(O)/s2pad.o: s2pad.c $(O)/s2pad.o.cmd | $(O)
	$(CCMD) $(DEP) -c s2pad.c -o $@
# boot settings (bootcfg.c, bootcfg.h): the settings block of the boot disk -> HWINFO
$(O)/bootcfg.o: CF = -mpcrel
$(O)/bootcfg.o: bootcfg.c $(O)/bootcfg.o.cmd | $(O)
	$(CCMD) $(DEP) -c bootcfg.c -o $@
$(O)/stage2s.o: stage2.S $(O)/stage2s.o.cmd | $(O)
	$(CCMD) $(DEP) -c stage2.S -o $@
# 68000 code of the loader: everything that runs before the machine is known to be supported (gate.c,
# the machine gate; s2prof.c, the Mac profile, which also runs on machines that are not supported;
# divmul.c, their 32-bit multiply and divide). -mcpu=68000 after CFLAGS' -mcpu=68040: the last one counts.
# -fno-merge-constants: their strings stay in their own .rodata next to their code (stage2.ld); as
# mergeable strings the linker gave stage2.o's equal strings their copies, which lie more than 32 KB
# from stage2.o's code (16-bit PC offsets, -mpcrel).
M68000  = -mcpu=68000 -fno-merge-constants
# The ROM: your Kickstart as cart/ks.rom (512 KB, plain); without it the AROS ROM that wrapper.py aros keeps (AROSROM; aros.py), whose
# aros-rom.bin goes to $F80000 and its extension image aros-ext.bin to $E00000 (KSEXT; stage 2 maps it, memmap.h
# MMX_ROMX). topaz.font may lie in the extension image (mkimage.py --ext). Only mkimage.py reads it (the images and
# the -kernel bench's vecs.elf): no compiled part is made from a ROM ("make parts").
AROSROM  = $(or $(AOSMAC_AROS),../wrapper/AROS)/Ready
KSROM   ?= $(if $(wildcard cart/ks.rom),cart/ks.rom,$(AROSROM)/aros-rom.bin)
KSEXT   ?= $(if $(filter %/aros-rom.bin,$(KSROM)),$(dir $(KSROM))aros-ext.bin)
$(AROSROM)/aros-rom.bin $(AROSROM)/aros-ext.bin:
	@echo 'No ROM: a Kickstart as boot/cart/ks.rom, or the AROS ROM by "python3 wrapper/wrapper.py aros --download"' >&2; exit 1
KSEXTARG = $(if $(KSEXT),--ext $(KSEXT))
# the ROM chosen, rewritten only when the choice changes: what is made from the ROM follows a switch to an older file
KSSEL    = $(O)/rom.sel
$(KSSEL): FORCE | $(O)
	@c='$(KSROM) $(KSEXT)'; [ "$$(cat $@ 2>/dev/null)" = "$$c" ] || printf '%s\n' "$$c" > $@
# the message font (gate.c gate_font, Kickstart's topaz 8) is filled by mkimage.py at image time
$(O)/gate.o: CF = $(M68000) -Os -mpcrel
$(O)/gate.o: gate.c $(O)/gate.o.cmd | $(O)
	$(CCMD) $(DEP) -c gate.c -o $@
$(O)/divmul.o: CF = $(M68000) -O2 -mpcrel
$(O)/divmul.o: divmul.c $(O)/divmul.o.cmd | $(O)
	$(CCMD) $(DEP) -c divmul.c -o $@
# Mac profile (s2prof.c, report.h): level 1 of the machine reports
$(O)/s2prof.o: CF = $(M68000) -Os -mpcrel
$(O)/s2prof.o: s2prof.c $(O)/s2prof.o.cmd | $(O)
	$(CCMD) $(DEP) -c s2prof.c -o $@

# PIC check: link at 0 and at 0x10000; the binaries must be identical
S2OBJ = stage2s.o gate.o s2prof.o divmul.o stage2.o bootcfg.o s2video.o s2boing.o s2pad.o
$(O)/stage2.bin: $(O)/stage2.o $(O)/bootcfg.o $(O)/s2video.o $(O)/s2boing.o $(O)/s2pad.o $(O)/s2prof.o $(O)/stage2s.o $(O)/gate.o $(O)/divmul.o stage2.ld
	cd $(O) && $(LD) --defsym BASE=0 -T $(CURDIR)/stage2.ld -o stage2.elf $(S2OBJ) && \
	  $(LD) --defsym BASE=0x10000 -T $(CURDIR)/stage2.ld -o stage2b.elf $(S2OBJ)
	$(CHKBIN) $(O)/stage2.elf
	$(OBJCOPY) -O binary $(O)/stage2.elf $@
	$(OBJCOPY) -O binary $(O)/stage2b.elf $(O)/stage2b.bin
	cmp $@ $(O)/stage2b.bin
	m68k-elf-nm $(O)/stage2.elf | awk '/ _alloc_end$$/ {print "0x"$$1}' > $(O)/alloc.txt

# Mac-native replacements of Kickstart modules (cart/devices/)
DEVOBJ  = romdev.o battclock.o romtags.o audio.o serial.o parallel.o selftest.o bm_stub.o bm_tag.o bootlog.o
# make DEVFLAGS=-DDEV_SELFTEST: boot-time self test of the devices (cart/devices/selftest.c)
# make DEVFLAGS=-DFD_TRACE: every trackdisk.device command and disk DMA start on the console (cart/floppy/)
# make DEVFLAGS=-DDEV_SNDTEST: four boot beeps, one per sound chip set-up (selftest.c dev_sndtest)
DEVFLAGS ?=
# floppy drives without floppy hardware (cart/floppy/): trackdisk.device, drive lines, disk DMA, MFM
FDOBJ   = fd_drive.o fd_mfm.o fd_td.o fd_adf.o fd_tag.o
DEVOBJ += $(FDOBJ)
# Early Startup Control fork (cart/bootmenu/): the 3.1 source's headers (NDK v40 include, internal/)
OS31SRC ?= /Volumes/osport/resources/os/src/amigaos/amiga-os-src-3.1
BMFLAGS = -I$(OS31SRC)/v40/include -I$(OS31SRC)/v40_src/include -fomit-frame-pointer -Wno-int-conversion \
          -Wno-parentheses -Wno-pointer-sign -Wno-unused-variable -Wno-unused-function -Wno-incompatible-pointer-types \
          -Wno-return-type -Wno-implicit-function-declaration -Wno-missing-braces

# cart.bin: -Os for the code that runs once or seldom (crash records, the RomTag patch, the RTC, the
# ADF files, trackdisk.device's commands (the MFM coder is mfm.c), the menu module's loader), so the cartridge fits below $F4DC00 (cart/link.ld)
# cart.bin holds nothing of the ROM: what the cartridge takes from it (the Kickstart write sites of vecs.c patch_plain and
# ks_aline, where topaz 8 lies for the status overlay) is made by mkimage.py at image time (rom_data: kssites.py,
# fontgen.py), the same with any ROM
ROMDATA = kssites.py m68kdis.py fontgen.py cart/kshidden.h
# the cartridge's objects in link order; each one's flags after $(CFLAGS) in CF (deps.mk)
CARTOBJ = cart.o vecs.o chip.o sprite.o paula.o scsi.o adb.o vbr.o sav.o m68k.o crash.o $(DEVOBJ)
$(O)/vecs.o: CF = $(CHIPFLAGS)
$(O)/chip.o: CF = $(CHIPFLAGS)
$(O)/crash.o $(O)/romdev.o $(O)/battclock.o $(O)/fd_adf.o $(O)/sav.o $(O)/vbr.o $(O)/audio.o $(O)/serial.o: CF = -Os
$(O)/paula.o: CF = -Os -fno-tree-dominator-opts -fno-tree-scev-cprop
$(O)/romtags.o $(O)/selftest.o $(O)/fd_drive.o: CF = $(DEVFLAGS)
$(O)/fd_td.o: CF = $(DEVFLAGS) -Os
$(O)/bm_stub.o: CF = $(CHIPFLAGS) $(BMFLAGS) -Os
$(O)/bootlog.o: CF = -fomit-frame-pointer
# "simple" lays the blocks out without copies of their shared ends, which -O2 makes to save a jump: 1.8 KB less of scsi.c, whose
# time is the drive's (for the code of the traps, the ticks and the renderer it would cost 1 to 3 %)
$(O)/scsi.o: CF = -freorder-blocks-algorithm=simple
$(O)/%.o: cart/%.c $(O)/%.o.cmd | $(O)
	$(CCMD) $(DEP) -c $< -o $@
$(O)/%.o: cart/%.S $(O)/%.o.cmd | $(O)
	$(CCMD) $(DEP) -c $< -o $@
$(O)/%.o: cart/devices/%.c $(O)/%.o.cmd | $(O)
	$(CCMD) $(DEP) -c $< -o $@
$(O)/%.o: cart/devices/%.S $(O)/%.o.cmd | $(O)
	$(CCMD) $(DEP) -c $< -o $@
$(O)/%.o: cart/bootmenu/%.c $(O)/%.o.cmd | $(O)
	$(CCMD) $(DEP) -c $< -o $@
$(O)/%.o: cart/bootmenu/%.S $(O)/%.o.cmd | $(O)
	$(CCMD) $(DEP) -c $< -o $@
$(O)/fd_%.o: cart/floppy/%.c $(O)/fd_%.o.cmd | $(O)
	$(CCMD) $(DEP) -c $< -o $@
$(O)/fd_td.o: cart/floppy/trackdisk.c $(O)/fd_td.o.cmd | $(O)
	$(CCMD) $(DEP) -c $< -o $@
$(O)/fd_adf.o: cart/floppy/adffile.c $(O)/fd_adf.o.cmd | $(O)
	$(CCMD) $(DEP) -c $< -o $@
$(O)/fd_tag.o: cart/floppy/fd_tag.S $(O)/fd_tag.o.cmd | $(O)
	$(CCMD) $(DEP) -c $< -o $@
$(O)/cart.bin: $(addprefix $(O)/,$(CARTOBJ)) cart/link.ld
	cd $(O) && $(LD) $(if $(filter 1,$(RELEASE)),--defsym BLOG_RING=0) -T $(CURDIR)/cart/link.ld -o cart.elf $(CARTOBJ) $$($(CC) -mcpu=68040 -print-libgcc-file-name)
	$(CHKBIN) --fpu --allow m16_lines:MOVE16,m16_fill:MOVE16 $(O)/cart.elf
	$(OBJCOPY) -O binary -j .cart $(O)/cart.elf $@
	@echo "cartridge: $$(( 0x$$(m68k-elf-nm $(O)/cart.elf | awk '/ cart_room$$/ {print $$1}') )) bytes free before the pages at \$$BFF000 and vbr_tab reach \$$F4DC00 (cart/link.ld cart_room)"

# Early Startup Control module (cart/bootmenu/): an AmigaDOS load file of one hunk on the payload
# partition (mkimage.py --menu), loaded by the stub bm_stub.c only when the menu is wanted.
# -fno-auto-inc-dec: the m68k-elf-gcc 16.2 -O2 auto-increment miscompile (net/chkautoinc.py) showed up
# in EventLoop of the release build
$(O)/bootmenu.o: CF = $(BMFLAGS) -fno-auto-inc-dec
# cartridge sources that only the menu runs, built into the module (the extension keeps none of them;
# they reach it through the call table, cart/bootmenu/bm_cart.h): the Hardware Diagnostic and the file
# picker's search
BMCOBJ  = bm_diag.o bm_fdfs.o bm_rf.o
$(O)/bm_diag.o $(O)/bm_fdfs.o $(O)/bm_rf.o: CF = -Os
$(O)/bm_diag.o: cart/diagrun.c $(O)/bm_diag.o.cmd | $(O)
	$(CCMD) $(DEP) -c $< -o $@
$(O)/bm_fdfs.o: cart/floppy/adfsearch.c $(O)/bm_fdfs.o.cmd | $(O)
	$(CCMD) $(DEP) -c $< -o $@
# the one report file for testers: its maker (docs/diagnostics.md "Fault report") and the tables of what may be in it
$(O)/bm_rf.o: CF += -I$(O)
$(O)/bm_rf.o: reportfile.c $(O)/reportfile.inc $(O)/bm_rf.o.cmd | $(O)
	$(CCMD) $(DEP) -c $< -o $@
$(O)/reportfile.inc: reportfile.txt reportfile.py cart/events.h | $(O)
	$(PY) reportfile.py --tables $@
$(O)/bootmenu.mod: $(O)/bootmenu.o $(O)/bm_mod.o $(addprefix $(O)/,$(BMCOBJ)) cart/bootmenu/bm_mod.ld p96/elf2hunk.py
	$(LD) -q -T cart/bootmenu/bm_mod.ld -o $(O)/bootmenu.elf $(O)/bootmenu.o $(O)/bm_mod.o $(addprefix $(O)/,$(BMCOBJ)) $$($(CC) -mcpu=68040 -print-libgcc-file-name)
	$(CHKBIN) $(O)/bootmenu.elf
	$(PY) p96/elf2hunk.py $(O)/bootmenu.elf $@ > /dev/null

# Drives module (drives/, docs/drives.md): disk image files as macscsi.device units before DOS; a load
# file of one hunk on the payload partition (mkimage.py --drives), loaded by the stub (bm_stub.c dv_stub_init)
$(O)/drives.o: CF = $(BMFLAGS) -fno-auto-inc-dec
$(O)/drives.o: drives/drives.c $(O)/drives.o.cmd | $(O)
	$(CCMD) $(DEP) -c $< -o $@
$(O)/drives.mod: $(O)/drives.o $(O)/bm_mod.o cart/bootmenu/bm_mod.ld p96/elf2hunk.py
	$(LD) -q -T cart/bootmenu/bm_mod.ld -o $(O)/drives.elf $(O)/drives.o $(O)/bm_mod.o $$($(CC) -mcpu=68040 -print-libgcc-file-name)
	$(CHKBIN) $(O)/drives.elf
	$(PY) p96/elf2hunk.py $(O)/drives.elf $@ > /dev/null

# Kickstart file module (kickfile/, docs/bootmenu.md "Kickstart files"): a Kickstart from a file in place of the built-in
# one; a load file of one hunk on the payload partition (mkimage.py --kick)
$(O)/kickfile.o: CF = $(BMFLAGS) -fno-auto-inc-dec
$(O)/kickfile.o: kickfile/kickfile.c $(O)/kickfile.o.cmd | $(O)
	$(CCMD) $(DEP) -c $< -o $@
$(O)/kickfile.mod: $(O)/kickfile.o $(O)/bm_mod.o cart/bootmenu/bm_mod.ld p96/elf2hunk.py
	$(LD) -q -T cart/bootmenu/bm_mod.ld -o $(O)/kickfile.elf $(O)/kickfile.o $(O)/bm_mod.o $$($(CC) -mcpu=68040 -print-libgcc-file-name)
	$(CHKBIN) $(O)/kickfile.elf
	$(PY) p96/elf2hunk.py $(O)/kickfile.elf $@ > /dev/null

# Akiko module (cd32/akiko.c, docs/cartridge.md "Chip set CD32"): the CD32's Akiko, loaded where the Mac has a CD-ROM drive; a load
# file of one hunk on the payload partition (mkimage.py --akiko). ak_mod.o: out/akiko.o is an older build's object
# make AKLOG=<n> O=out/aklog: the first n accesses to its CD registers on the console
AKLOG ?=
$(O)/ak_mod.o: CF = -fno-auto-inc-dec -fomit-frame-pointer $(if $(AKLOG),-DAKLOG=$(AKLOG))
$(O)/ak_mod.o: cd32/akiko.c $(O)/ak_mod.o.cmd | $(O)
	$(CCMD) $(DEP) -c $< -o $@
$(O)/akiko.mod: $(O)/ak_mod.o cart/bootmenu/bm_mod.ld p96/elf2hunk.py
	$(LD) -q -T cart/bootmenu/bm_mod.ld -o $(O)/akiko.elf $(O)/ak_mod.o $$($(CC) -mcpu=68040 -print-libgcc-file-name)
	$(CHKBIN) $(O)/akiko.elf
	$(PY) p96/elf2hunk.py --bss $(O)/akiko.elf $@ > /dev/null

# Chunky module (chunky/chunky.c, docs/cartridge.md "Chip set Chunky"): the chunky plane, loaded only for that chip set; a load
# file like Akiko's (mkimage.py --chunky)
$(O)/chunky_mod.o: CF = -fno-auto-inc-dec -fomit-frame-pointer
$(O)/chunky_mod.o: chunky/chunky.c $(O)/chunky_mod.o.cmd | $(O)
	$(CCMD) $(DEP) -c $< -o $@
$(O)/chunky.mod: $(O)/chunky_mod.o cart/bootmenu/bm_mod.ld p96/elf2hunk.py
	$(LD) -q -T cart/bootmenu/bm_mod.ld -o $(O)/chunky.elf $(O)/chunky_mod.o $$($(CC) -mcpu=68040 -print-libgcc-file-name)
	$(CHKBIN) $(O)/chunky.elf
	$(PY) p96/elf2hunk.py $(O)/chunky.elf $@ > /dev/null

# Game pad's module (pad/pad.c, docs/devices.md "Game pads (ADB)"): loaded only when stage 2 found an ADB game pad; a load
# file like Akiko's (mkimage.py --pad)
$(O)/pd_mod.o: CF = -Os -fno-auto-inc-dec -fomit-frame-pointer
$(O)/pd_mod.o: pad/pad.c $(O)/pd_mod.o.cmd | $(O)
	$(CCMD) $(DEP) -c $< -o $@
$(O)/pad.mod: $(O)/pd_mod.o cart/bootmenu/bm_mod.ld p96/elf2hunk.py
	$(LD) -q -T cart/bootmenu/bm_mod.ld -o $(O)/pad.elf $(O)/pd_mod.o $$($(CC) -mcpu=68040 -print-libgcc-file-name)
	$(CHKBIN) $(O)/pad.elf
	$(PY) p96/elf2hunk.py --bss $(O)/pad.elf $@ > /dev/null

# Disk cache's module (diskcache/diskcache.c, docs/devices.md "Disk cache"): loaded at every cold start; a load file like Akiko's
# (mkimage.py --diskcache)
$(O)/dc_mod.o: CF = -fno-auto-inc-dec -fomit-frame-pointer
$(O)/dc_mod.o: diskcache/diskcache.c $(O)/dc_mod.o.cmd | $(O)
	$(CCMD) $(DEP) -c $< -o $@
$(O)/diskcache.mod: $(O)/dc_mod.o cart/bootmenu/bm_mod.ld p96/elf2hunk.py
	$(LD) -q -T cart/bootmenu/bm_mod.ld -o $(O)/diskcache.elf $(O)/dc_mod.o $$($(CC) -mcpu=68040 -print-libgcc-file-name)
	$(CHKBIN) $(O)/diskcache.elf
	$(PY) p96/elf2hunk.py --bss $(O)/diskcache.elf $@ > /dev/null

# Save states' module (savestate/savestate.c, docs/cartridge.md "Save states"): loaded at the first start of WHDLoad; a load
# file like Akiko's (mkimage.py --save). FPU instructions only in the two functions that save and load the FPU
$(O)/sv_mod.o: CF = -Os -fno-auto-inc-dec -fomit-frame-pointer
$(O)/sv_mod.o: savestate/savestate.c $(O)/sv_mod.o.cmd | $(O)
	$(CCMD) $(DEP) -c $< -o $@
$(O)/savestate.mod: $(O)/sv_mod.o cart/bootmenu/bm_mod.ld p96/elf2hunk.py
	$(LD) -q -T cart/bootmenu/bm_mod.ld -o $(O)/savestate.elf $(O)/sv_mod.o $$($(CC) -mcpu=68040 -print-libgcc-file-name)
	$(CHKBIN) --fpu --allow m16_lines:MOVE16,sav_fpu:FPU,sav_fpl:FPU $(O)/savestate.elf
	$(PY) p96/elf2hunk.py --bss $(O)/savestate.elf $@ > /dev/null

# Chips' module (chips/chips.c, docs/cartridge.md "The chips' module"): loaded at every cold start; a load file like Akiko's
# (mkimage.py --chips)
$(O)/ch_mod.o: CF = -fno-auto-inc-dec -fomit-frame-pointer
$(O)/ch_mod.o: chips/chips.c $(O)/ch_mod.o.cmd | $(O)
	$(CCMD) $(DEP) -c $< -o $@
$(O)/chips.mod: $(O)/ch_mod.o cart/bootmenu/bm_mod.ld p96/elf2hunk.py
	$(LD) -q -T cart/bootmenu/bm_mod.ld -o $(O)/chips.elf $(O)/ch_mod.o $$($(CC) -mcpu=68040 -print-libgcc-file-name)
	$(CHKBIN) $(O)/chips.elf
	$(PY) p96/elf2hunk.py --bss $(O)/chips.elf $@ > /dev/null

# qemu -kernel bench ELF of the same cartridge (no Mac ROM boot; bootinfo path); no payload, so the ROM data that
# mkimage.py puts in the payload's cartridge are linked in (mkimage.py --romdata, cart/link_kernel.ld ks_data)
$(O)/vecs.elf: $(O)/cart.bin cart/link_kernel.ld $(KSROM) $(KSEXT) $(KSSEL) mkimage.py $(ROMDATA)
	cp $(KSROM) $(O)/ks.rom
	$(PY) mkimage.py --romdata $(KSROM) $(O)/romdata.bin $(KSEXTARG)
	cd $(O) && $(OBJCOPY) -I binary -O elf32-m68k -B m68k ks.rom ks.o && \
	  $(OBJCOPY) -I binary -O elf32-m68k -B m68k romdata.bin romdata.o && \
	  $(LD) $(if $(filter 1,$(RELEASE)),--defsym BLOG_RING=0) -T $(CURDIR)/cart/link_kernel.ld -o vecs.elf $(CARTOBJ) romdata.o ks.o $$($(CC) -mcpu=68040 -print-libgcc-file-name)

# hardware test (hwtest/, docs/diagnostics.md "Hardware test"): linked at 0, relocated and started by stage 2 when D
# or F is held at the Mac startup; placed after the payload in the AOS31_Payload partition (mkimage.py); its font
# (hwtest/out.c ht_font, Kickstart's topaz 8) is filled by mkimage.py at image time
HWT_SRC = $(wildcard hwtest/*.c) hwtest/hwtest.S
HWT_OBJ = $(patsubst hwtest/%,$(O)/hwtest/%.o,$(HWT_SRC))
HWT     = $(O)/hwtest/hwtest.img
# make HTFLAGS=-DHT_ONLY=0x3FFF O=out/htq: test build of the hardware test with a subset of its part-2 tests
# (hwtest/main.c run_test: bit 14 = RAM)
HTFLAGS ?=
$(O)/hwtest/%.c.o: CF = $(HTFLAGS) -Os -fno-auto-inc-dec
$(O)/hwtest/%.c.o: hwtest/%.c $(O)/hwtest/%.c.o.cmd
	@mkdir -p $(O)/hwtest
	$(CCMD) $(DEP) -c $< -o $@
$(O)/hwtest/%.S.o: hwtest/%.S $(O)/hwtest/%.S.o.cmd
	@mkdir -p $(O)/hwtest
	$(CCMD) $(DEP) -c $< -o $@
$(HWT): $(HWT_OBJ) hwtest/hwtest.ld hwtest/mkimg.py
	$(LD) -q -T hwtest/hwtest.ld -o $(O)/hwtest/hwtest.elf $(HWT_OBJ) $$($(CC) -mcpu=68040 -print-libgcc-file-name)
	$(CHKBIN) --allow t_cpu:CAS $(O)/hwtest/hwtest.elf
	$(PY) hwtest/mkimg.py $(O)/hwtest/hwtest.elf $@

# Folder filesystem (folderfs/, docs/drives.md "Folder disks"): a drawer as a volume of its own;
# $(O)/folderfs/FolderFileSystem, one hunk with RELOC32: L:FolderFileSystem of a mount entry
# (folderfs/install.py) and module 2 of the boot disk (mkimage.py --folder) for a system folder
FOLDERFS = $(O)/folderfs/FolderFileSystem
folderfs: $(FOLDERFS)
$(O)/folderfs/start.o: CF =
$(O)/folderfs/handler.o: CF = -fno-auto-inc-dec -fomit-frame-pointer -I$(OS31SRC)/v40/include -Wno-int-conversion -Wno-pointer-sign \
  -Wno-incompatible-pointer-types
$(O)/folderfs/%.o: folderfs/%.c $(O)/folderfs/%.o.cmd
	@mkdir -p $(O)/folderfs
	$(CCMD) $(DEP) -c $< -o $@
$(O)/folderfs/%.o: folderfs/%.S $(O)/folderfs/%.o.cmd
	@mkdir -p $(O)/folderfs
	$(CCMD) $(DEP) -c $< -o $@
$(FOLDERFS): $(O)/folderfs/start.o $(O)/folderfs/handler.o folderfs/folderfs.ld p96/elf2hunk.py
	$(LD) -q -T folderfs/folderfs.ld -o $(O)/folderfs/folderfs.elf $(O)/folderfs/start.o $(O)/folderfs/handler.o $$($(CC) -mcpu=68040 -print-libgcc-file-name)
	$(CHKBIN) $(O)/folderfs/folderfs.elf
	$(PY) p96/elf2hunk.py $(O)/folderfs/folderfs.elf $@ > /dev/null
.PHONY: folderfs

# The shared folder of a BlueSCSI as a volume (toolboxfs/, docs/cd-hfs.md "BlueSCSI shared folder"):
# $(O)/toolboxfs/ToolboxFileSystem, one hunk with RELOC32 (install: toolboxfs/install.py <hdf>), with the entry, the
# library calls and the C library of the filesystem handler (macfs/)
TOOLBOXFS = $(O)/toolboxfs/ToolboxFileSystem
TBFSOBJ = $(patsubst %,$(O)/toolboxfs/%.o,handler card start libc charset)
toolboxfs: $(TOOLBOXFS)
	$(SCAN) $(TOOLBOXFS)
$(TBFSOBJ): CF = -Os -fno-auto-inc-dec -fno-builtin -fno-tree-loop-distribute-patterns -fomit-frame-pointer -ffunction-sections -fdata-sections \
  -Wno-array-bounds -Imacfs/libc -Imacfs -I$(OS31SRC)/v40/include -Wno-int-conversion -Wno-pointer-sign -Wno-incompatible-pointer-types \
  $(if $(filter 1,$(RELEASE)),-DRELEASE)
$(O)/toolboxfs/%.o: toolboxfs/%.c $(O)/toolboxfs/%.o.cmd
	@mkdir -p $(O)/toolboxfs
	$(CCMD) $(DEP) -c $< -o $@
$(O)/toolboxfs/%.o: macfs/%.c $(O)/toolboxfs/%.o.cmd
	@mkdir -p $(O)/toolboxfs
	$(CCMD) $(DEP) -c $< -o $@
$(O)/toolboxfs/%.o: macfs/%.S $(O)/toolboxfs/%.o.cmd
	@mkdir -p $(O)/toolboxfs
	$(CCMD) $(DEP) -c $< -o $@
$(TOOLBOXFS): $(TBFSOBJ) macfs/macfs.ld p96/elf2hunk.py
	$(LD) -q --gc-sections -e _start -T macfs/macfs.ld -o $(O)/toolboxfs/toolboxfs.elf $(TBFSOBJ) $$($(CC) -mcpu=68040 -print-libgcc-file-name)
	$(CHKBIN) $(O)/toolboxfs/toolboxfs.elf
	$(PY) p96/elf2hunk.py $(O)/toolboxfs/toolboxfs.elf $@ > /dev/null
.PHONY: toolboxfs

# The Mac's own floppy drive (macfloppy/, docs/floppy.md "The Mac's floppy drive"): $(O)/macfloppy/macfloppy.device and EjectFloppy
# (install: macfloppy/install.py <hdf>)
all cdparts release: macfloppy
macfloppy:
	$(MAKE) -C macfloppy O=$(abspath $(O))/macfloppy
	$(MAKE) -C macfloppy -f eject.mk O=$(abspath $(O))/macfloppy
	$(SCAN) $(O)/macfloppy/macfloppy.device $(O)/macfloppy/EjectFloppy
.PHONY: macfloppy

# Filesystem handler for Mac volumes as module 3 of the boot disk (mkimage.py --macfs; drives/drives.c MacNode:
# a system folder on the Mac's HFS partition, docs/drives.md "System folders"; CdDisc: a CD32 disc that starts, docs/cd-hfs.md)
MACFS = $(O)/macfs/MacFileSystem.boot
$(MACFS): $(shell find macfs -type f -not -path 'macfs/host/*') cd32/cdd.S cd32/cdd.c cd32/cdda.h cd32/freeanim.S p96/elf2hunk.py net/chkops.py deps.mk | $(O)
	$(MAKE) -C macfs O=$(abspath $(O))/macfs RELEASE=$(RELEASE)

MODS = --menu $(O)/bootmenu.mod --drives $(O)/drives.mod --folder $(FOLDERFS) --macfs $(MACFS) --kick $(O)/kickfile.mod --akiko $(O)/akiko.mod --chunky $(O)/chunky.mod --save $(O)/savestate.mod --chips $(O)/chips.mod --pad $(O)/pad.mod --diskcache $(O)/diskcache.mod
IMGDEPS = $(O)/stage1.bin $(O)/stage2.bin $(O)/cart.bin $(O)/bootmenu.mod $(O)/drives.mod $(O)/kickfile.mod $(O)/akiko.mod $(O)/chunky.mod $(O)/savestate.mod $(O)/chips.mod $(O)/pad.mod $(O)/diskcache.mod $(FOLDERFS) $(MACFS) $(DRIVER) \
          $(KSROM) $(KSEXT) $(KSSEL) mkimage.py hfswrite.py $(ROMDATA) $(HWT)
$(OUT): $(IMGDEPS)
	$(PY) mkimage.py $(DRIVER) $(O)/stage1.bin $(O)/stage2.bin $(O)/cart.bin $(KSROM) $$(cat $(O)/alloc.txt) $@ $(MODS) --hwtest $(HWT) $(KSEXTARG)
# the boot disk with an Apple_HFS partition of N MB (4 to 1000) in place of 24 (below 24: no slot files for save
# states): make out/HD00_512-hfs16.hda
$(O)/HD00_512-hfs%.hda: $(IMGDEPS)
	$(PY) mkimage.py $(DRIVER) $(O)/stage1.bin $(O)/stage2.bin $(O)/cart.bin $(KSROM) $$(cat $(O)/alloc.txt) $@ $(MODS) --hwtest $(HWT) $(KSEXTARG) --hfs-mb $*

single: $(SINGLE)
	$(SCAN) $(SINGLE)
$(SINGLE): $(IMGDEPS)
	$(PY) mkimage.py $(DRIVER) $(O)/stage1.bin $(O)/stage2.bin $(O)/cart.bin $(KSROM) $$(cat $(O)/alloc.txt) $@ "$(AMIGA_PART)" $(MODS) --hwtest $(HWT) $(KSEXTARG)

# Install CD (mkcd.py, docs/install.md "Install CD"): the boot pieces of this build and the volume images of CD_ARGS, each as
# --hdf <volume image> ["<name>"]; $(O)/Install.iso, with RELEASE=1 the trace scan up to the first system.
VENVPY   ?= /Volumes/osport/common/venv$(if $(filter arm64,$(shell uname -m)),-arm64)/bin/python
CD_ARGS  ?=
cd: all cdparts
	$(VENVPY) -I mkcd.py --build $(O) --out $(O)/Install.iso --replace $(CD_ARGS) $(if $(filter 1,$(RELEASE)),--scan)
.PHONY: cd

# the compiled parts of the install CD, made from no ROM: "make RELEASE=1 cdparts", which mkcd.py --make-parts runs
cdparts: parts toolboxfs installer extras macchipset net cd32 hwprobe macmidi macserial ahi
.PHONY: cdparts

# Picasso96 board driver for the Mac framebuffer: $(O)/p96/Mac.card (install: p96/install.py <hdf>)
p96:
	$(MAKE) -C p96 O=$(abspath $(O))/p96 RELEASE=$(RELEASE)
	$(SCAN) $(O)/p96/Mac.card
.PHONY: p96

# monitor/macchipset.c: the chip set's monitor driver with modes of the Mac displays' sizes (DEVS:Monitors/MacChipset;
# docs/cartridge.md "The Mac display's own monitor driver"); NDK v40 headers, one HUNK_CODE with RELOC32
# (p96/elf2hunk.py); install: monitor/install.py <hdf>
macchipset: $(O)/MacChipset
$(O)/MacChipset: CF = $(BMFLAGS) -fno-auto-inc-dec
$(O)/MacChipset: monitor/macchipset.c monitor/macchipset.h p96/macmodes.h cart/diag.h bench/hwprobe/hwprobe.ld p96/elf2hunk.py $(O)/MacChipset.cmd | $(O)
	$(CCMD) $(DEP) -c monitor/macchipset.c -o $(O)/macchipset.o
	$(LD) -q -T bench/hwprobe/hwprobe.ld -o $(O)/macchipset.elf $(O)/macchipset.o $$($(CC) -mcpu=68040 -print-libgcc-file-name)
	$(CHKBIN) $(O)/macchipset.elf
	$(PY) p96/elf2hunk.py $(O)/macchipset.elf $@ > /dev/null
	$(SCAN) $@
.PHONY: macchipset

# Trace scan (scan.py, word list scan_words.txt, allowlist scan_allow.txt): the release
# binaries and images, raw bytes; exit 1 with context lines on a hit. "make RELEASE=1 release" builds
# and scans; SCAN_EXTRA = more files to scan (e.g. a single image built with AMIGA_PART).
release: all p96 macfs toolboxfs
	$(MAKE) scan
scan:
	$(PY) scan.py $(O)/macdrv.bin $(O)/stage2.bin $(O)/cart.bin $(O)/bootmenu.mod $(O)/drives.mod $(O)/kickfile.mod $(O)/akiko.mod $(O)/chunky.mod $(O)/savestate.mod $(O)/chips.mod $(O)/pad.mod $(O)/diskcache.mod $(O)/folderfs/FolderFileSystem $(O)/hwtest/hwtest.img $(O)/HD00_512.hda $(O)/p96/Mac.card \
	  $(wildcard $(O)/macfs/MacFileSystem $(O)/macfs/MacFileSystem.boot $(O)/macfs/MacFileSystem.hfsplus $(O)/macfs/MacFileSystem.hfspluswrite $(O)/macfs/MacFileSystem.iso $(O)/toolboxfs/ToolboxFileSystem $(O)/macfloppy/macfloppy.device $(O)/macfloppy/EjectFloppy) $(wildcard $(O)/HD0_512-single.hda) $(wildcard $(O)/Install) $(SCAN_EXTRA)
.PHONY: release scan

# networking over the Ethernet port and the BlueSCSI DaynaPORT (Wi-Fi): $(O)/net/macether.device, daynaport.device, dhcpc, httpget
# (install with AmiTCP/IP 3.0b2: net/install.py <hdf> --id <SCSI ID>)
net:
	$(MAKE) -C net O=$(abspath $(O))/net
.PHONY: net

# bench/agatest: AGA register test (an AmigaDOS load file: copy it to a test disk, run it from a
# CLI or S:User-Startup); position-independent code in one hunk, no relocations
agatest: out/agatest
out/agatest: CF = -mpcrel -fomit-frame-pointer
out/agatest: bench/agatest.c bench/mkhunk.py stage2.ld out/agatest.cmd | out
	$(CCMD) $(DEP) -c bench/agatest.c -o out/agatest.o
	$(LD) --defsym BASE=0 -T stage2.ld -o out/agatest.elf out/agatest.o
	$(CHKBIN) out/agatest.elf
	$(OBJCOPY) -O binary out/agatest.elf out/agatest.bin
	$(PY) bench/mkhunk.py out/agatest.bin $@
.PHONY: agatest

# bench/sprtest: sprite test (all 8 sprites, DMA and manual mode, attached pairs, priorities, dual
# playfield, collisions, AGA colour banks); expected pixels in bench/check_sprtest.py
sprtest: out/sprtest
out/sprtest: CF = -mpcrel -fomit-frame-pointer
out/sprtest: bench/sprtest.c bench/mkhunk.py stage2.ld out/sprtest.cmd | out
	$(CCMD) $(DEP) -c bench/sprtest.c -o out/sprtest.o
	$(LD) --defsym BASE=0 -T stage2.ld -o out/sprtest.elf out/sprtest.o
	$(CHKBIN) out/sprtest.elf
	$(OBJCOPY) -O binary out/sprtest.elf out/sprtest.bin
	$(PY) bench/mkhunk.py out/sprtest.bin $@
.PHONY: sprtest

# bench/uaecon: the console of the bench programs in WinUAE, for comparing with it
uaecon: out/uaecon
out/uaecon: CF = -mpcrel -fomit-frame-pointer -fno-auto-inc-dec
out/uaecon: bench/uaecon.c bench/mkhunk.py stage2.ld out/uaecon.cmd | out
	$(CCMD) $(DEP) -c bench/uaecon.c -o out/uaecon.o
	$(LD) --defsym BASE=0 -T stage2.ld -o out/uaecon.elf out/uaecon.o
	$(CHKBIN) out/uaecon.elf
	$(OBJCOPY) -O binary out/uaecon.elf out/uaecon.bin
	$(PY) bench/mkhunk.py out/uaecon.bin $@
.PHONY: uaecon

# bench/shrtest: super-hires test (ECS Denise colour registers, sprites, border, plane limits; AGA 8
# planes and 35 ns sprites); expected pixels in bench/check_shrtest.py
shrtest: out/shrtest
out/shrtest: CF = -mpcrel -fomit-frame-pointer
out/shrtest: bench/shrtest.c bench/mkhunk.py stage2.ld out/shrtest.cmd | out
	$(CCMD) $(DEP) -c bench/shrtest.c -o out/shrtest.o
	$(LD) --defsym BASE=0 -T stage2.ld -o out/shrtest.elf out/shrtest.o
	$(CHKBIN) out/shrtest.elf
	$(OBJCOPY) -O binary out/shrtest.elf out/shrtest.bin
	$(PY) bench/mkhunk.py out/shrtest.bin $@
.PHONY: shrtest

# bench/shrgfx: a super-hires screen through intuition and graphics.library (SetRGB4 pens) on the ECS chip set;
# NDK v40 headers for the structures, one HUNK_CODE with RELOC32 (p96/elf2hunk.py)
shrgfx: out/shrgfx
out/shrgfx: CF = $(BMFLAGS) -fno-auto-inc-dec
out/shrgfx: bench/shrgfx.c bench/hwprobe/hwprobe.ld p96/elf2hunk.py out/shrgfx.cmd | out
	$(CCMD) $(DEP) -c bench/shrgfx.c -o out/shrgfx.o
	$(LD) -q -T bench/hwprobe/hwprobe.ld -o out/shrgfx.elf out/shrgfx.o $$($(CC) -mcpu=68040 -print-libgcc-file-name)
	$(CHKBIN) out/shrgfx.elf
	$(PY) p96/elf2hunk.py out/shrgfx.elf $@ > /dev/null
.PHONY: shrgfx

# bench/hwprobe: hardware probe and monitor (docs/diagnostics.md "Hardware probe"); several C files linked at 0,
# one HUNK_CODE with RELOC32 (p96/elf2hunk.py). -fno-auto-inc-dec: m68k-elf-gcc 16.2 -O2 miscompiles
# "move.b (a0)+,0(a0,a5.l)" byte copies (net/chkautoinc.py checks the output).
HWP_SRC = $(wildcard bench/hwprobe/*.c) bench/hwprobe/rt.S
HWP_OBJ = $(patsubst bench/hwprobe/%,out/hwp/%.o,$(HWP_SRC)) out/hwp/reportfile.o
hwprobe: out/hwp/HWProbe
out/hwp/%.c.o: CF = -fno-auto-inc-dec -fomit-frame-pointer
out/hwp/%.c.o: bench/hwprobe/%.c out/hwp/%.c.o.cmd
	@mkdir -p out/hwp
	$(CCMD) $(DEP) -c $< -o $@
out/hwp/%.S.o: bench/hwprobe/%.S out/hwp/%.S.o.cmd
	@mkdir -p out/hwp
	$(CCMD) $(DEP) -c $< -o $@
out/hwp/reportfile.o: CF = -fno-auto-inc-dec -fomit-frame-pointer -Iout
out/hwp/reportfile.o: reportfile.c out/reportfile.inc out/hwp/reportfile.o.cmd
	@mkdir -p out/hwp
	$(CCMD) $(DEP) -c $< -o $@
out/hwp/HWProbe: $(HWP_OBJ) bench/hwprobe/hwprobe.ld p96/elf2hunk.py
	$(LD) -q -T bench/hwprobe/hwprobe.ld -o out/hwp/hwprobe.elf $(HWP_OBJ) $$($(CC) -mcpu=68040 -print-libgcc-file-name)
	$(CHKBIN) --allow fm_do:MOVE16,fm_do:TAS,m16_line:MOVE16,m16_run:MOVE16 out/hwp/hwprobe.elf
	$(PY) p96/elf2hunk.py out/hwp/hwprobe.elf $@
.PHONY: hwprobe

# bench/sertest: serial.device test program, remote-controlled by bench/sertest_host.py over unit 0
# (same one-hunk build as agatest)
sertest: out/sertest
out/sertest: CF = -mpcrel -fomit-frame-pointer
out/sertest: bench/sertest.c bench/mkhunk.py stage2.ld out/sertest.cmd | out
	$(CCMD) $(DEP) -c bench/sertest.c -o out/sertest.o
	$(LD) --defsym BASE=0 -T stage2.ld -o out/sertest.elf out/sertest.o
	$(CHKBIN) out/sertest.elf
	$(OBJCOPY) -O binary out/sertest.elf out/sertest.bin
	$(PY) bench/mkhunk.py out/sertest.bin $@
.PHONY: sertest

# bench/serlink: the serial link over Wi-Fi (serial.device unit 0 and Paula's serial port as UDP through the
# DaynaPORT) against bench/serlink_peer.py (test seriallink; same one-hunk build)
serlink: out/serlink
out/serlink: CF = -mpcrel -fomit-frame-pointer
out/serlink: bench/serlink.c bench/mkhunk.py stage2.ld out/serlink.cmd | out
	$(CCMD) $(DEP) -c bench/serlink.c -o out/serlink.o
	$(LD) --defsym BASE=0 -T stage2.ld -o out/serlink.elf out/serlink.o
	$(CHKBIN) out/serlink.elf
	$(OBJCOPY) -O binary out/serlink.elf out/serlink.bin
	$(PY) bench/mkhunk.py out/serlink.bin $@
.PHONY: serlink

# bench/paulaser: Paula's serial port on the SCC (SERPER, SERDAT, SERDATR, TBE and RBF interrupts,
# UARTBRK), remote-controlled by bench/paulaser_host.py over the modem port (same one-hunk build)
paulaser: out/paulaser
out/paulaser: CF = -mpcrel -fomit-frame-pointer
out/paulaser: bench/paulaser.c bench/mkhunk.py stage2.ld out/paulaser.cmd | out
	$(CCMD) $(DEP) -c bench/paulaser.c -o out/paulaser.o
	$(LD) --defsym BASE=0 -T stage2.ld -o out/paulaser.elf out/paulaser.o
	$(CHKBIN) out/paulaser.elf
	$(OBJCOPY) -O binary out/paulaser.elf out/paulaser.bin
	$(PY) bench/mkhunk.py out/paulaser.bin $@
.PHONY: paulaser

# bench/camdtest: the CAMD driver amiga/macmidi.c through camd.library, against bench/camdtest_host.py
camdtest: out/camdtest
out/camdtest: CF = -mpcrel -fomit-frame-pointer
out/camdtest: bench/camdtest.c bench/mkhunk.py stage2.ld out/camdtest.cmd | out
	$(CCMD) $(DEP) -c bench/camdtest.c -o out/camdtest.o
	$(LD) --defsym BASE=0 -T stage2.ld -o out/camdtest.elf out/camdtest.o
	$(CHKBIN) out/camdtest.elf
	$(OBJCOPY) -O binary out/camdtest.elf out/camdtest.bin
	$(PY) bench/mkhunk.py out/camdtest.bin $@
.PHONY: camdtest

# bench/clocktest: system time (timer.device GetSysTime) on the console every 2 s, for a drift
# measurement against the host clock; run it from S:User-Startup ("Run >NIL: clocktest")
clocktest: out/clocktest
out/clocktest: CF = -mpcrel -fomit-frame-pointer
out/clocktest: bench/clocktest.c bench/mkhunk.py stage2.ld out/clocktest.cmd | out
	$(CCMD) $(DEP) -c bench/clocktest.c -o out/clocktest.o
	$(LD) --defsym BASE=0 -T stage2.ld -o out/clocktest.elf out/clocktest.o
	$(CHKBIN) out/clocktest.elf
	$(OBJCOPY) -O binary out/clocktest.elf out/clocktest.bin
	$(PY) bench/mkhunk.py out/clocktest.bin $@
.PHONY: clocktest

# bench/joytest: game pad layer test (ReadJoyPort(1), JOY1DAT, CIA-A PRA, POTINP to the serial
# console); copy it to a test disk and run it from S:User-Startup ("Run >NIL: joytest")
joytest: out/joytest
out/joytest: CF = -mpcrel -fomit-frame-pointer
out/joytest: bench/joytest.c bench/mkhunk.py stage2.ld out/joytest.cmd | out
	$(CCMD) $(DEP) -c bench/joytest.c -o out/joytest.o
	$(LD) --defsym BASE=0 -T stage2.ld -o out/joytest.elf out/joytest.o
	$(CHKBIN) out/joytest.elf
	$(OBJCOPY) -O binary out/joytest.elf out/joytest.bin
	$(PY) bench/mkhunk.py out/joytest.bin $@
.PHONY: joytest

# bench/audtest: audio.device test tone
audtest: out/audtest
out/audtest: CF = -mpcrel -fomit-frame-pointer
out/audtest: bench/audtest.c bench/mkhunk.py stage2.ld out/audtest.cmd | out
	$(CCMD) $(DEP) -c bench/audtest.c -o out/audtest.o
	$(LD) --defsym BASE=0 -T stage2.ld -o out/audtest.elf out/audtest.o
	$(CHKBIN) out/audtest.elf
	$(OBJCOPY) -O binary out/audtest.elf out/audtest.bin
	$(PY) bench/mkhunk.py out/audtest.bin $@
.PHONY: audtest

# CD32 parts (cd32/): freeanim.library and cd.device for macscsi.device CD-ROM drives, out/cd32/;
# bench/cdtest checks cd.device (install: python3 -I cd32/install.py <hdf>)
cd32: out/cdtest
	$(MAKE) -C cd32 O=$(abspath $(O))/cd32
out/cdtest: CF = -mpcrel -fomit-frame-pointer -fno-auto-inc-dec
out/cdtest: bench/cdtest.c bench/mkhunk.py stage2.ld out/cdtest.cmd | out
	$(CCMD) $(DEP) -c bench/cdtest.c -o out/cdtest.o
	$(LD) --defsym BASE=0 -T stage2.ld -o out/cdtest.elf out/cdtest.o
	$(CHKBIN) out/cdtest.elf
	$(OBJCOPY) -O binary out/cdtest.elf out/cdtest.bin
	$(PY) bench/mkhunk.py out/cdtest.bin $@
.PHONY: cd32

# AHI driver for the Mac's sound chip (ahi/, docs/ahi.md): macsound.audio and its mode file MACSOUND, out/ahi/;
# bench/ahitest: a tone through it
ahi:
	$(MAKE) -C ahi O=$(abspath $(O))/ahi
	$(SCAN) $(O)/ahi/macsound.audio
.PHONY: ahi
ahitest: out/ahitest
out/ahitest: CF = -mpcrel -fomit-frame-pointer -fno-auto-inc-dec
out/ahitest: bench/ahitest.c bench/mkhunk.py stage2.ld out/ahitest.cmd | out
	$(CCMD) $(DEP) -c bench/ahitest.c -o out/ahitest.o
	$(LD) --defsym BASE=0 -T stage2.ld -o out/ahitest.elf out/ahitest.o
	$(CHKBIN) out/ahitest.elf
	$(OBJCOPY) -O binary out/ahitest.elf out/ahitest.bin
	$(PY) bench/mkhunk.py out/ahitest.bin $@
.PHONY: ahitest

# amiga/shutdown.c: the ShutDown command (flush and inhibit every disk filesystem, switch the Mac off
# through VIA2; same one-hunk build as agatest), in $(O) as the other parts. amiga/install.py <hdf> puts it on a
# Workbench volume.
shutdown: $(O)/ShutDown
$(O)/ShutDown: CF = -mpcrel -fomit-frame-pointer
$(O)/ShutDown: amiga/shutdown.c bench/mkhunk.py stage2.ld $(O)/ShutDown.cmd | $(O)
	$(CCMD) $(DEP) -c amiga/shutdown.c -o $(O)/shutdown.o
	$(LD) --defsym BASE=0 -T stage2.ld -o $(O)/shutdown.elf $(O)/shutdown.o
	$(CHKBIN) $(O)/shutdown.elf
	$(OBJCOPY) -O binary $(O)/shutdown.elf $(O)/shutdown.bin
	$(PY) bench/mkhunk.py $(O)/shutdown.bin $@
.PHONY: shutdown

# amiga/macmidi.c: CAMD driver for MIDI interfaces on the Mac serial ports (DEVS:Midi/macmidi; one hunk
# with RELOC32, amiga/macmidi.ld, p96/elf2hunk.py); amiga/midi_install.py <hdf> installs it with camd.library
macmidi: out/macmidi
out/macmidi: CF = -fno-auto-inc-dec -fomit-frame-pointer
out/macmidi: amiga/macmidi.c amiga/macmidi.ld p96/elf2hunk.py out/macmidi.cmd | out
	$(CCMD) $(DEP) -c amiga/macmidi.c -o out/macmidi.o
	$(LD) -q -T amiga/macmidi.ld -o out/macmidi.elf out/macmidi.o $$($(CC) -mcpu=68040 -print-libgcc-file-name)
	$(CHKBIN) out/macmidi.elf
	$(PY) p96/elf2hunk.py out/macmidi.elf $@ > /dev/null
.PHONY: macmidi

# amiga/floppy.c: the Floppy command (disk images into the floppy drives DF0:-DF3:, cart/floppy/);
# amiga/install.py <hdf> puts it on a Workbench volume
floppy: $(O)/Floppy
$(O)/Floppy: CF = -mpcrel -fomit-frame-pointer
$(O)/Floppy: amiga/floppy.c bench/mkhunk.py stage2.ld $(O)/Floppy.cmd | $(O)
	$(CCMD) $(DEP) -c amiga/floppy.c -o $(O)/floppy.o
	$(LD) --defsym BASE=0 -T stage2.ld -o $(O)/floppy.elf $(O)/floppy.o
	$(CHKBIN) $(O)/floppy.elf
	$(OBJCOPY) -O binary $(O)/floppy.elf $(O)/floppy.bin
	$(PY) bench/mkhunk.py $(O)/floppy.bin $@
.PHONY: floppy

# amiga/sysfolder.c: the SystemFolder command (the system folder by assigns when the folder filesystem is
# not there; docs/drives.md "System folders"); amiga/sysfolder_install.py <hdf> puts it on a volume
sysfolder: out/SystemFolder
out/SystemFolder: CF = -mpcrel -fomit-frame-pointer
out/SystemFolder: amiga/sysfolder.c bench/mkhunk.py stage2.ld out/SystemFolder.cmd | out
	$(CCMD) $(DEP) -c amiga/sysfolder.c -o out/sysfolder.o
	$(LD) --defsym BASE=0 -T stage2.ld -o out/sysfolder.elf out/sysfolder.o
	$(CHKBIN) out/sysfolder.elf
	$(OBJCOPY) -O binary out/sysfolder.elf out/sysfolder.bin
	$(PY) bench/mkhunk.py out/sysfolder.bin $@
.PHONY: sysfolder

# amiga/loadrecords.c: the LoadRecords command (ENV:Records into the extension's program records table, cart/diag.h
# D_RECORDS; docs/bootmenu.md "Program records"); NDK v40 headers for the structures, one HUNK_CODE with RELOC32
# (p96/elf2hunk.py); amiga/install.py <hdf> puts it on a Workbench volume with its S:Startup-Sequence line
loadrecords: $(O)/LoadRecords
$(O)/LoadRecords: CF = $(BMFLAGS) -fno-auto-inc-dec
$(O)/LoadRecords: amiga/loadrecords.c amiga/records.h cart/diag.h bench/hwprobe/hwprobe.ld p96/elf2hunk.py $(O)/LoadRecords.cmd | $(O)
	$(CCMD) $(DEP) -c amiga/loadrecords.c -o $(O)/loadrecords.o
	$(LD) -q -T bench/hwprobe/hwprobe.ld -o $(O)/loadrecords.elf $(O)/loadrecords.o $$($(CC) -mcpu=68040 -print-libgcc-file-name)
	$(CHKBIN) $(O)/loadrecords.elf
	$(PY) p96/elf2hunk.py $(O)/loadrecords.elf $@ > /dev/null
.PHONY: loadrecords

# bench/fdhw/: floppy hardware test disks (out/fdhw/fdhw.adf, fdhw2.adf, blank.adf)
fdhw: out/fdhw/fdhw.adf
out/fdhw/fdhw.o: CF = -mpcrel -fomit-frame-pointer
out/fdhw/%.o: bench/fdhw/%.S out/fdhw/%.o.cmd
	@mkdir -p out/fdhw
	$(CCMD) $(DEP) -c $< -o $@
out/fdhw/%.o: bench/fdhw/%.c out/fdhw/%.o.cmd
	@mkdir -p out/fdhw
	$(CCMD) $(DEP) -c $< -o $@
out/fdhw/fdhw.adf: out/fdhw/bb.o out/fdhw/fdhw.o bench/fdhw/mkadf.py stage2.ld
	$(LD) -Ttext=0 -o out/fdhw/bb.elf out/fdhw/bb.o
	$(OBJCOPY) -O binary out/fdhw/bb.elf out/fdhw/bb.bin
	$(LD) --defsym BASE=0 -T stage2.ld -o out/fdhw/fdhw.elf out/fdhw/fdhw.o
	$(CHKBIN) out/fdhw/fdhw.elf
	$(OBJCOPY) -O binary out/fdhw/fdhw.elf out/fdhw/fdhw.bin
	$(PY) bench/fdhw/mkadf.py out/fdhw/bb.bin out/fdhw/fdhw.bin out/fdhw
.PHONY: fdhw

# bench/fdtest: trackdisk.device test on disk images (cart/floppy/), run from S:User-Startup
fdtest: out/fdtest
out/fdtest: CF = -mpcrel -fomit-frame-pointer
out/fdtest: bench/fdtest.c bench/mkhunk.py stage2.ld out/fdtest.cmd | out
	$(CCMD) $(DEP) -c bench/fdtest.c -o out/fdtest.o
	$(LD) --defsym BASE=0 -T stage2.ld -o out/fdtest.elf out/fdtest.o
	$(CHKBIN) out/fdtest.elf
	$(OBJCOPY) -O binary out/fdtest.elf out/fdtest.bin
	$(PY) bench/mkhunk.py out/fdtest.bin $@
.PHONY: fdtest

# bench/cputest: private vector table and 68000 compatibility test (cart/vbr.c, cart/m68k.c); run it
# from S:User-Startup, it reports on the serial console
cputest: out/cputest
out/cputest: CF = -mpcrel -fomit-frame-pointer
out/cputest: bench/cputest.c bench/mkhunk.py stage2.ld out/cputest.cmd | out
	$(CCMD) $(DEP) -c bench/cputest.c -o out/cputest.o
	$(LD) --defsym BASE=0 -T stage2.ld -o out/cputest.elf out/cputest.o
	$(CHKBIN) out/cputest.elf
	$(OBJCOPY) -O binary out/cputest.elf out/cputest.bin
	$(PY) bench/mkhunk.py out/cputest.bin $@
.PHONY: cputest

# bench/p96ptr: the pointer on an RTG Workbench (run it from S:User-Startup)
p96ptr: out/p96ptr
out/p96ptr: CF = -mpcrel -fomit-frame-pointer
out/p96ptr: bench/p96ptr.c bench/mkhunk.py stage2.ld out/p96ptr.cmd | out
	$(CCMD) $(DEP) -c bench/p96ptr.c -o out/p96ptr.o
	$(LD) --defsym BASE=0 -T stage2.ld -o out/p96ptr.elf out/p96ptr.o
	$(CHKBIN) out/p96ptr.elf
	$(OBJCOPY) -O binary out/p96ptr.elf out/p96ptr.bin
	$(PY) bench/mkhunk.py out/p96ptr.bin $@
.PHONY: p96ptr
# bench/p96swap: Picasso96 screens beyond the board memory (run it from S:User-Startup)
p96swap: out/p96swap
out/p96swap: CF = -mpcrel -fomit-frame-pointer
out/p96swap: bench/p96swap.c bench/mkhunk.py stage2.ld out/p96swap.cmd | out
	$(CCMD) $(DEP) -c bench/p96swap.c -o out/p96swap.o
	$(LD) --defsym BASE=0 -T stage2.ld -o out/p96swap.elf out/p96swap.o
	$(CHKBIN) out/p96swap.elf
	$(OBJCOPY) -O binary out/p96swap.elf out/p96swap.bin
	$(PY) bench/mkhunk.py out/p96swap.bin $@
.PHONY: p96swap
# amiga/installer.c: the installer of the install CD (Install, mkcd.py); NDK v40 headers for the structures,
# one HUNK_CODE with RELOC32 (p96/elf2hunk.py)
installer: $(O)/Install
# with machfs.c for its Mac volumes: the port's libhfs and what that needs of the filesystem handler (macfs/), compiled here
# for the installer (out/inst_*.o)
INSTHFS = $(patsubst %,$(O)/inst_lh_%.o,block btree data file hfs low medium mend node record volume version)
INSTOBJ = $(O)/inst_machfs.o $(O)/inst_libc.o $(O)/inst_charset.o $(INSTHFS)
INSTFL  = -Imacfs/libc -Imacfs -Imacfs/libhfs -fdata-sections -ffunction-sections -fno-auto-inc-dec -Os
$(O)/inst_machfs.o $(O)/inst_libc.o $(O)/inst_charset.o: CF = $(INSTFL)
$(INSTHFS): CF = $(INSTFL) -w
$(O)/inst_machfs.o: amiga/machfs.c $(O)/inst_machfs.o.cmd | $(O)
	$(CCMD) $(DEP) -c $< -o $@
$(O)/inst_lh_%.o: macfs/libhfs/%.c $(O)/inst_lh_%.o.cmd | $(O)
	$(CCMD) $(DEP) -c $< -o $@
$(O)/inst_%.o: macfs/%.c $(O)/inst_%.o.cmd | $(O)
	$(CCMD) $(DEP) -c $< -o $@
$(O)/Install: CF = $(BMFLAGS) -fno-auto-inc-dec
$(O)/Install: amiga/installer.c $(INSTOBJ) macfs/macfs.ld p96/elf2hunk.py $(O)/Install.cmd | $(O)
	$(CCMD) $(DEP) -c amiga/installer.c -o $(O)/installer.o
	$(LD) -q --gc-sections -e _start -T macfs/macfs.ld -o $(O)/installer.elf $(O)/installer.o $(INSTOBJ) $$($(CC) -mcpu=68040 -print-libgcc-file-name)
	$(CHKBIN) $(O)/installer.elf
	$(PY) p96/elf2hunk.py $(O)/installer.elf $@ > /dev/null
	$(SCAN) $@
.PHONY: installer

# amiga/extras.c: the command that puts the extras of the install CD on a system (InstallExtras; extras.py fills their
# drawers, docs/install.md "Extras"), built as Install is
extras: $(O)/InstallExtras
$(O)/InstallExtras: CF = $(BMFLAGS) -fno-auto-inc-dec
$(O)/InstallExtras: amiga/extras.c bench/hwprobe/hwprobe.ld p96/elf2hunk.py $(O)/InstallExtras.cmd | $(O)
	$(CCMD) $(DEP) -c amiga/extras.c -o $(O)/extras.o
	$(LD) -q -T bench/hwprobe/hwprobe.ld -o $(O)/extras.elf $(O)/extras.o $$($(CC) -mcpu=68040 -print-libgcc-file-name)
	$(CHKBIN) $(O)/extras.elf
	$(PY) p96/elf2hunk.py $(O)/extras.elf $@ > /dev/null
	$(SCAN) $@
.PHONY: extras

# amiga/macserial.c: the MacSerial command (serial.device follows the Serial preferences; the port of a serial
# printer), built as InstallExtras is. The part it leaves in memory is copied: its section may hold no relocation
# but PC-relative ones; amiga/serial_install.py <hdf> puts it on a volume with the mount entry SER1:
macserial: $(O)/MacSerial
$(O)/MacSerial: CF = $(BMFLAGS) -fno-auto-inc-dec -fno-jump-tables -fno-toplevel-reorder
$(O)/MacSerial: amiga/macserial.c bench/hwprobe/hwprobe.ld p96/elf2hunk.py $(O)/MacSerial.cmd | $(O)
	$(CCMD) $(DEP) -c amiga/macserial.c -o $(O)/macserial.o
	! m68k-elf-objdump -r -j .text.res $(O)/macserial.o | grep -E 'R_68K_(32|16|8|GOT|PLT)'
	$(LD) -q -T bench/hwprobe/hwprobe.ld -o $(O)/macserial.elf $(O)/macserial.o $$($(CC) -mcpu=68040 -print-libgcc-file-name)
	$(CHKBIN) $(O)/macserial.elf
	$(PY) p96/elf2hunk.py $(O)/macserial.elf $@ > /dev/null
	$(SCAN) $@
.PHONY: macserial

# Filesystem handler for Mac and CD volumes (macfs/, docs/cd-hfs.md "Filesystem handler"): out/macfs/MacFileSystem with
# its back ends MacFileSystem.hfsplus, MacFileSystem.hfspluswrite (an extra) and MacFileSystem.iso;
# install: python3 -I cdfs/install.py <hdf>. bench/fstest: its test program (random operations, tree
# checksums, read timing through dos.library); "make -C macfs host": the host test tool out/macfs/host-<arch>/fstool
macfs: out/fstest
	$(MAKE) -C macfs O=$(abspath $(O))/macfs RELEASE=$(RELEASE)
	$(SCAN) $(O)/macfs/MacFileSystem $(O)/macfs/MacFileSystem.hfsplus $(O)/macfs/MacFileSystem.hfspluswrite $(O)/macfs/MacFileSystem.iso
out/fstest: CF = -fno-auto-inc-dec -fomit-frame-pointer
out/fstest: bench/fstest.c bench/hwprobe/hwprobe.ld p96/elf2hunk.py out/fstest.cmd | out
	$(CCMD) $(DEP) -c bench/fstest.c -o out/fstest.o
	$(LD) -q -T bench/hwprobe/hwprobe.ld -o out/fstest.elf out/fstest.o $$($(CC) -mcpu=68040 -print-libgcc-file-name)
	$(CHKBIN) out/fstest.elf
	$(PY) p96/elf2hunk.py out/fstest.elf $@ > /dev/null
macfs-host:
	$(MAKE) -C macfs O=$(abspath out)/macfs host
.PHONY: macfs macfs-host

# bench/reboot: ColdReboot test (reboots once per qemu session; run it from S:User-Startup)
reboot: out/reboot
out/reboot: CF = -mpcrel -fomit-frame-pointer
out/reboot: bench/reboot.c bench/mkhunk.py stage2.ld out/reboot.cmd | out
	$(CCMD) $(DEP) -c bench/reboot.c -o out/reboot.o
	$(LD) --defsym BASE=0 -T stage2.ld -o out/reboot.elf out/reboot.o
	$(CHKBIN) out/reboot.elf
	$(OBJCOPY) -O binary out/reboot.elf out/reboot.bin
	$(PY) bench/mkhunk.py out/reboot.bin $@
.PHONY: reboot

# bench/blitpat: the blitter's copy and D-only shapes (fast paths of cart/chip.c and the blits beside them) against a model of
# the general loop; run by test blitcheck
blitpat: out/blitpat
out/blitpat: CF = -mpcrel -fomit-frame-pointer
out/blitpat: bench/blitpat.c bench/mkhunk.py stage2.ld out/blitpat.cmd | out
	$(CCMD) $(DEP) -c bench/blitpat.c -o out/blitpat.o
	$(LD) --defsym BASE=0 -T stage2.ld -o out/blitpat.elf out/blitpat.o
	$(CHKBIN) out/blitpat.elf
	$(OBJCOPY) -O binary out/blitpat.elf out/blitpat.bin
	$(PY) bench/mkhunk.py out/blitpat.bin $@
.PHONY: blitpat

# bench/wintest: a frame of two display windows (a DIWHIGH bar, then a view) for the renderer's
# vertical scaling; run it from S:User-Startup (one-hunk build as agatest)
wintest: out/wintest
out/wintest: CF = -mpcrel -fomit-frame-pointer
out/wintest: bench/wintest.c bench/mkhunk.py stage2.ld out/wintest.cmd | out
	$(CCMD) $(DEP) -c bench/wintest.c -o out/wintest.o
	$(LD) --defsym BASE=0 -T stage2.ld -o out/wintest.elf out/wintest.o
	$(CHKBIN) out/wintest.elf
	$(OBJCOPY) -O binary out/wintest.elf out/wintest.bin
	$(PY) bench/mkhunk.py out/wintest.bin $@
.PHONY: wintest

# bench/dmahigh: blits and a Paula sample above 4 MB of chip RAM (the DMA pointers' 23 bits with 8 MB)
dmahigh: out/dmahigh
out/dmahigh: CF = -mpcrel -fomit-frame-pointer
out/dmahigh: bench/dmahigh.c bench/mkhunk.py stage2.ld out/dmahigh.cmd | out
	$(CCMD) $(DEP) -c bench/dmahigh.c -o out/dmahigh.o
	$(LD) --defsym BASE=0 -T stage2.ld -o out/dmahigh.elf out/dmahigh.o
	$(CHKBIN) out/dmahigh.elf
	$(OBJCOPY) -O binary out/dmahigh.elf out/dmahigh.bin
	$(PY) bench/mkhunk.py out/dmahigh.bin $@
.PHONY: dmahigh

# bench/rectest: the cells of the program records at a program's start under the OS (cart/vbr.c rec_cmd_start); NDK
# v40 headers for the structures, one HUNK_CODE with RELOC32 (p96/elf2hunk.py); installed under several names by the
# records test
rectest: out/rectest
out/rectest: CF = $(BMFLAGS) -fno-auto-inc-dec
out/rectest: bench/rectest.c cart/diag.h bench/hwprobe/hwprobe.ld p96/elf2hunk.py out/rectest.cmd | out
	$(CCMD) $(DEP) -c bench/rectest.c -o out/rectest.o
	$(LD) -q -T bench/hwprobe/hwprobe.ld -o out/rectest.elf out/rectest.o $$($(CC) -mcpu=68040 -print-libgcc-file-name)
	$(CHKBIN) out/rectest.elf
	$(PY) p96/elf2hunk.py out/rectest.elf $@ > /dev/null
.PHONY: rectest

# bench/dispauto: Display Updates Automatic (cart/vecs.c render_cur) on a hires HAM8 screen, heavy and light frames;
dispauto: out/dispauto
out/dispauto: CF = $(BMFLAGS) -fno-auto-inc-dec
out/dispauto: bench/dispauto.c cart/diag.h bench/hwprobe/hwprobe.ld p96/elf2hunk.py out/dispauto.cmd | out
	$(CCMD) $(DEP) -c bench/dispauto.c -o out/dispauto.o
	$(LD) -q -T bench/hwprobe/hwprobe.ld -o out/dispauto.elf out/dispauto.o $$($(CC) -mcpu=68040 -print-libgcc-file-name)
	$(CHKBIN) out/dispauto.elf
	$(PY) p96/elf2hunk.py out/dispauto.elf $@ > /dev/null
.PHONY: dispauto

# bench/montest: the Mac display's monitor driver (monitor/macchipset.c): its entry in the display database, a screen of
# its size, the VERTB rate
montest: out/montest
out/montest: CF = $(BMFLAGS) -fno-auto-inc-dec
out/montest: bench/montest.c monitor/macchipset.h p96/macmodes.h bench/hwprobe/hwprobe.ld p96/elf2hunk.py out/montest.cmd | out
	$(CCMD) $(DEP) -c bench/montest.c -o out/montest.o
	$(LD) -q -T bench/hwprobe/hwprobe.ld -o out/montest.elf out/montest.o $$($(CC) -mcpu=68040 -print-libgcc-file-name)
	$(CHKBIN) out/montest.elf
	$(PY) p96/elf2hunk.py out/montest.elf $@ > /dev/null
.PHONY: montest

# bench/vbrtest: the rerouted MOVEC to VBR (cart/vbr.c); installed as C:WHDLoad on a test volume
vbrtest: out/vbrtest
out/vbrtest: CF = -mpcrel -fomit-frame-pointer
out/vbrtest: bench/vbrtest.c bench/mkhunk.py stage2.ld out/vbrtest.cmd | out
	$(CCMD) $(DEP) -c bench/vbrtest.c -o out/vbrtest.o
	$(LD) --defsym BASE=0 -T stage2.ld -o out/vbrtest.elf out/vbrtest.o
	$(CHKBIN) out/vbrtest.elf
	$(OBJCOPY) -O binary out/vbrtest.elf out/vbrtest.bin
	$(PY) bench/mkhunk.py out/vbrtest.bin $@
.PHONY: vbrtest

# bench/regtest: register semantics of the chip register audit: JOYTEST, VPOSW, CLXCON2, CIA INMODE
regtest: out/regtest
out/regtest: CF = -mpcrel -fomit-frame-pointer
out/regtest: bench/regtest.c bench/mkhunk.py stage2.ld out/regtest.cmd | out
	$(CCMD) $(DEP) -c bench/regtest.c -o out/regtest.o
	$(LD) --defsym BASE=0 -T stage2.ld -o out/regtest.elf out/regtest.o
	$(CHKBIN) out/regtest.elf
	$(OBJCOPY) -O binary out/regtest.elf out/regtest.bin
	$(PY) bench/mkhunk.py out/regtest.bin $@
.PHONY: regtest

# bench/akitest: Akiko of the chip set CD32 (cd32/akiko.c): registers, chunky to planar, NVRAM, rings, sectors
akitest: out/akitest
out/akitest: CF = -mpcrel -fomit-frame-pointer
out/akitest: bench/akitest.c cart/diag.h bench/mkhunk.py stage2.ld out/akitest.cmd | out
	$(CCMD) $(DEP) -c bench/akitest.c -o out/akitest.o
	$(LD) --defsym BASE=0 -T stage2.ld -o out/akitest.elf out/akitest.o
	$(CHKBIN) out/akitest.elf
	$(OBJCOPY) -O binary out/akitest.elf out/akitest.bin
	$(PY) bench/mkhunk.py out/akitest.bin $@
.PHONY: akitest

# bench/chunkytest: the chunky plane of the chip set Chunky (chunky/chunky.c): formats, resolutions, modulo, colours
chunkytest: out/chunkytest
out/chunkytest: CF = -mpcrel -fomit-frame-pointer
out/chunkytest: bench/chunkytest.c bench/mkhunk.py stage2.ld out/chunkytest.cmd | out
	$(CCMD) $(DEP) -c bench/chunkytest.c -o out/chunkytest.o
	$(LD) --defsym BASE=0 -T stage2.ld -o out/chunkytest.elf out/chunkytest.o
	$(CHKBIN) out/chunkytest.elf
	$(OBJCOPY) -O binary out/chunkytest.elf out/chunkytest.bin
	$(PY) bench/mkhunk.py out/chunkytest.bin $@
.PHONY: chunkytest

# bench/ntsctest: the Agnus presented (VPOSR id, graphics' and exec's PAL/NTSC, the E-clock, VERTB, a timer.device delay,
# a program record's Agnus at the takeover)
ntsctest: out/ntsctest
out/ntsctest: CF = -mpcrel -fomit-frame-pointer
out/ntsctest: bench/ntsctest.c cart/diag.h bench/mkhunk.py stage2.ld out/ntsctest.cmd | out
	$(CCMD) $(DEP) -c bench/ntsctest.c -o out/ntsctest.o
	$(LD) --defsym BASE=0 -T stage2.ld -o out/ntsctest.elf out/ntsctest.o
	$(CHKBIN) out/ntsctest.elf
	$(OBJCOPY) -O binary out/ntsctest.elf out/ntsctest.bin
	$(PY) bench/mkhunk.py out/ntsctest.bin $@
.PHONY: ntsctest

# bench/beamtest: the programmable beam (cart/vecs.c beam_set): BEAMCON0, HTOTAL, VTOTAL
beamtest: out/beamtest
out/beamtest: CF = -mpcrel -fomit-frame-pointer
out/beamtest: bench/beamtest.c bench/mkhunk.py stage2.ld out/beamtest.cmd | out
	$(CCMD) $(DEP) -c bench/beamtest.c -o out/beamtest.o
	$(LD) --defsym BASE=0 -T stage2.ld -o out/beamtest.elf out/beamtest.o
	$(CHKBIN) out/beamtest.elf
	$(OBJCOPY) -O binary out/beamtest.elf out/beamtest.bin
	$(PY) bench/mkhunk.py out/beamtest.bin $@
.PHONY: beamtest
# bench/eclocktest: timer.device's E-clock called back to back against CIA-A TOD and the VIA1 ticks
eclocktest: out/eclocktest
out/eclocktest: CF = -mpcrel -fomit-frame-pointer
out/eclocktest: bench/eclocktest.c bench/mkhunk.py stage2.ld out/eclocktest.cmd | out
	$(CCMD) $(DEP) -c bench/eclocktest.c -o out/eclocktest.o
	$(LD) --defsym BASE=0 -T stage2.ld -o out/eclocktest.elf out/eclocktest.o
	$(CHKBIN) out/eclocktest.elf
	$(OBJCOPY) -O binary out/eclocktest.elf out/eclocktest.bin
	$(PY) bench/mkhunk.py out/eclocktest.bin $@
.PHONY: eclocktest

# bench/adbtest: an ADB interrupt lost on purpose, then typed lines
adbtest: out/adbtest
out/adbtest: CF = -mpcrel -fomit-frame-pointer
out/adbtest: bench/adbtest.c bench/mkhunk.py stage2.ld out/adbtest.cmd | out
	$(CCMD) $(DEP) -c bench/adbtest.c -o out/adbtest.o
	$(LD) --defsym BASE=0 -T stage2.ld -o out/adbtest.elf out/adbtest.o
	$(CHKBIN) out/adbtest.elf
	$(OBJCOPY) -O binary out/adbtest.elf out/adbtest.bin
	$(PY) bench/mkhunk.py out/adbtest.bin $@
.PHONY: adbtest
# bench/copdma: copper moves to the blitter and to Paula's audio registers (cart/vecs.c ci_apply)
copdma: out/copdma
out/copdma: CF = -mpcrel -fomit-frame-pointer
out/copdma: bench/copdma.c bench/mkhunk.py stage2.ld out/copdma.cmd | out
	$(CCMD) $(DEP) -c bench/copdma.c -o out/copdma.o
	$(LD) --defsym BASE=0 -T stage2.ld -o out/copdma.elf out/copdma.o
	$(CHKBIN) out/copdma.elf
	$(OBJCOPY) -O binary out/copdma.elf out/copdma.bin
	$(PY) bench/mkhunk.py out/copdma.bin $@
.PHONY: copdma

# bench/traptest: an instruction that traps twice in the write trap (cart/chip.c trace_one) on VBR 0;
# run it from S:User-Startup (one-hunk build as crashtest)
traptest: out/traptest
out/traptest: CF = -mpcrel -fomit-frame-pointer
out/traptest: bench/traptest.c bench/mkhunk.py stage2.ld out/traptest.cmd | out
	$(CCMD) $(DEP) -c bench/traptest.c -o out/traptest.o
	$(LD) --defsym BASE=0 -T stage2.ld -o out/traptest.elf out/traptest.o
	$(CHKBIN) --allow p1a:MOVE16,p1a:TAS out/traptest.elf
	$(OBJCOPY) -O binary out/traptest.elf out/traptest.bin
	$(PY) bench/mkhunk.py out/traptest.bin $@
.PHONY: traptest

# bench/crashtest: deliberate crashes for the crash report (cart/crash.c); run it from S:User-Startup
# ("Run >NIL: crashtest"); the three steps in the source header (same one-hunk build as agatest)
crashtest: out/crashtest
out/crashtest: CF = -mpcrel -fomit-frame-pointer
out/crashtest: bench/crashtest.c bench/mkhunk.py stage2.ld out/crashtest.cmd | out
	$(CCMD) $(DEP) -c bench/crashtest.c -o out/crashtest.o
	$(LD) --defsym BASE=0 -T stage2.ld -o out/crashtest.elf out/crashtest.o
	$(CHKBIN) --allow child_illegal:ILLEGAL out/crashtest.elf
	$(OBJCOPY) -O binary out/crashtest.elf out/crashtest.bin
	$(PY) bench/mkhunk.py out/crashtest.bin $@
.PHONY: crashtest

# bench/paulatest: Paula audio test (direct DMA, manual AUDxDAT, attach, with audio.device); run it
# from S:User-Startup with a WAV capture (qemu -audiodev wav); segments in the source header
paulatest: out/paulatest
out/paulatest: CF = -mpcrel -fomit-frame-pointer
out/paulatest: bench/paulatest.c bench/mkhunk.py stage2.ld out/paulatest.cmd | out
	$(CCMD) $(DEP) -c bench/paulatest.c -o out/paulatest.o
	$(LD) --defsym BASE=0 -T stage2.ld -o out/paulatest.elf out/paulatest.o
	$(CHKBIN) out/paulatest.elf
	$(OBJCOPY) -O binary out/paulatest.elf out/paulatest.bin
	$(PY) bench/mkhunk.py out/paulatest.bin $@
.PHONY: paulatest

clean:
	rm -rf out

# build dependencies (deps.mk): each compile's flag record and the headers it read
include deps.mk
-include $(sort $(wildcard $(O)/*.d $(O)/hwtest/*.d $(O)/folderfs/*.d $(O)/toolboxfs/*.d out/*.d out/hwp/*.d out/fdhw/*.d))

# Macintosh Software Support (macprog/, docs/macintosh-software.md): $(O)/macprog/OpenMacProgram, MacProgramNames, the preferences program
# MacintoshCompatibility with its icon, and NoMacProgram, which stands in the first one's place where the support is not installed (install: macprog/install.py <hdf>)
macprog:
	$(MAKE) -C macprog O=$(abspath $(O))/macprog
	$(SCAN) $(O)/macprog/OpenMacProgram $(O)/macprog/MacProgramNames $(O)/macprog/NoMacProgram $(O)/macprog/MacintoshCompatibility
all parts: macprog
.PHONY: macprog
