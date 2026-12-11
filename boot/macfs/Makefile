# Filesystem handler for Mac and CD volumes (README.md "Filesystem handler"): ../out/macfs/MacFileSystem,
# one hunk with RELOC32 (macfs.ld, p96/elf2hunk.py). "make host": ../out/macfs/host-<arch>/fstool, the same volume layer
# and back ends on disk images of the host (tests).
CC      = m68k-elf-gcc
LD      = m68k-elf-ld
O      ?= ../out/macfs
OS31SRC ?= /Volumes/osport/resources/os/src/amigaos/amiga-os-src-3.1
# -fno-auto-inc-dec: the m68k-elf-gcc 16.2 -O2 auto-increment miscompile (net/chkautoinc.py);
# -ffunction-sections -fdata-sections with ld --gc-sections: functions and data nothing calls or reads are left out
CFLAGS  = -mcpu=68040 -O2 -ffunction-sections -fdata-sections -ffreestanding -fno-builtin -fno-tree-loop-distribute-patterns -fno-auto-inc-dec \
          -fno-delete-null-pointer-checks -fomit-frame-pointer -nostdlib -Wall -Wno-array-bounds -Ilibc -I. $(if $(filter 1,$(RELEASE)),-DRELEASE)
NDK     = -I$(OS31SRC)/v40/include -Wno-int-conversion -Wno-pointer-sign -Wno-incompatible-pointer-types
# the ported libraries are built as they come: their warnings are not this project's
LHFS    = block btree data file hfs low medium node record volume version
LHFSFL  = -Ilibhfs -w
HFSPFL  = -Ihfsplus -w '-D__KERNEL_RCSID(a,b)='
OBJ     = $(O)/start.o $(O)/handler.o $(O)/vfs.o $(O)/charset.o $(O)/be_hfs.o $(O)/be_hfsp.o $(O)/be_iso.o $(O)/libc.o \
          $(patsubst %,$(O)/lh_%.o,$(LHFS)) $(O)/hp_libhfs.o $(O)/hp_unicode.o
all: $(O)/MacFileSystem

$(O):
	mkdir -p $(O)

# -Os per object group where the read timings hold (bench/fstest READ and TREE under qemu -icount, 2026-12-11:
# docs/cd-hfs.md "Code size"), -O2 for the others: core (handler, volume layer, charset) and HFS (be_hfs,
# libhfs/) -Os; libc.c -O2 (its byte loops at -Os: ISO 9660 TREE +0.4 %, for 288 bytes); HFS+ (be_hfsp,
# hfsplus/) -O2 (-Os: HFS+ TREE +3.4 %); ISO 9660 (be_iso) -O2 (-Os: ISO 9660 TREE +0.2 %, for 2.2 KB)
OPT_CORE ?= -Os
OPT_HFS  ?= -Os
OPT_HFSP ?=
OPT_ISO  ?=
# each object's flags after $(CFLAGS) in CF (../deps.mk)
$(O)/handler.o: CF = $(NDK) $(OPT_CORE)
$(O)/vfs.o $(O)/charset.o: CF = $(OPT_CORE)
$(O)/libc.o: CF =
$(O)/be_hfs.o: CF = -Ilibhfs -Wno-unused-label $(OPT_HFS)
$(O)/be_hfsp.o: CF = '-D__KERNEL_RCSID(a,b)=' $(OPT_HFSP)
$(O)/be_iso.o: CF = $(OPT_ISO)
$(O)/lh_%.o: CF = $(LHFSFL) $(OPT_HFS)
$(O)/hp_%.o: CF = $(HFSPFL) $(OPT_HFSP)
$(O)/%.o: %.S $(O)/%.o.cmd | $(O)
	$(CCMD) $(DEP) -c $< -o $@
$(O)/%.o: %.c $(O)/%.o.cmd | $(O)
	$(CCMD) $(DEP) -c $< -o $@
$(O)/lh_%.o: libhfs/%.c $(O)/lh_%.o.cmd | $(O)
	$(CCMD) $(DEP) -c $< -o $@
$(O)/hp_%.o: hfsplus/%.c $(O)/hp_%.o.cmd | $(O)
	$(CCMD) $(DEP) -c $< -o $@

$(O)/MacFileSystem: $(OBJ) macfs.ld ../p96/elf2hunk.py
	$(LD) -q --gc-sections -e _start -T macfs.ld -o $(O)/macfs.elf $(OBJ) $$($(CC) -mcpu=68040 -print-libgcc-file-name)
	python3 -I ../net/chkops.py $(O)/macfs.elf
	python3 -I ../p96/elf2hunk.py $(O)/macfs.elf $@ > /dev/null

# host tool: cc of the host, its own C library; objects and fstool in host-<arch>, one per host architecture
# (records: the host cc's version, HOSTCF and the object's CF)
HOSTCF = -O2 -Wall -Wno-pointer-sign -I. -Ilibhfs
H = $(O)/host-$(shell uname -m)
HOSTOBJ = $(patsubst %,$(H)/lh_%.o,$(LHFS)) $(H)/hp_libhfs.o $(H)/hp_unicode.o $(patsubst %,$(H)/%.o,vfs charset be_hfs be_iso be_hfsp) \
          $(H)/fstool.o
HOSTVER := $(shell cc --version 2>/dev/null | head -1)
$(HOSTOBJ): CC = cc
$(HOSTOBJ): CFLAGS = $(HOSTCF)
$(HOSTOBJ): CCVER = $(HOSTVER)
$(H)/lh_%.o: CF = -w
$(H)/hp_%.o: CF = -w -Ihfsplus -DHAVE_OSBYTEORDER_H=1 '-D__KERNEL_RCSID(a,b)='
$(H)/be_hfsp.o: CF = -DHAVE_OSBYTEORDER_H=1 '-D__KERNEL_RCSID(a,b)='
$(H)/lh_%.o: libhfs/%.c $(H)/lh_%.o.cmd
	$(CCMD) $(DEP) -c $< -o $@
$(H)/hp_%.o: hfsplus/%.c $(H)/hp_%.o.cmd
	$(CCMD) $(DEP) -c $< -o $@
$(H)/%.o: %.c $(H)/%.o.cmd
	$(CCMD) $(DEP) -c $< -o $@
$(H)/fstool.o: host/fstool.c $(H)/fstool.o.cmd
	$(CCMD) $(DEP) -c $< -o $@
host: $(H)/fstool
$(H)/fstool: $(HOSTOBJ)
	cc -o $@ $(sort $(HOSTOBJ))
.PHONY: all host

clean:
	rm -rf $(O)

# build dependencies (../deps.mk): each compile's flag record and the headers it read
include ../deps.mk
-include $(wildcard $(O)/*.d $(H)/*.d)
