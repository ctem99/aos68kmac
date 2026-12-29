# Mac programs on AmigaOS: make -C boot/macprog (after boot/'s own needs: m68k-elf-gcc, python3). Output: out/OpenMacProgram
B      = ..
O      = out
OS31SRC ?= /Volumes/osport/resources/os/src/amigaos/amiga-os-src-3.1
CC     = m68k-elf-gcc
CF     = -mcpu=68040 -O2 -ffreestanding -fno-builtin -fno-tree-loop-distribute-patterns -fno-delete-null-pointer-checks -nostdlib -Wall \
         -Wno-array-bounds -fno-auto-inc-dec -fomit-frame-pointer $(CDEF) -I$(OS31SRC)/v40/include -Wno-int-conversion -Wno-pointer-sign
PARTS  = low drivers main find disk documents saves screen video clock input adb scsi shell image gate rom map trap
OBJ    = $(PARTS:%=$(O)/%.o)
all: $(O)/OpenMacProgram
$(O)/%.o: %.c macprog.h journal.h journalw.h Makefile
	@mkdir -p $(O)
	$(CC) $(CF) -c $< -o $@
$(O)/%.o: %.S Makefile
	@mkdir -p $(O)
	$(CC) $(CF) -c $< -o $@
# the maker of the volume Documents: libhfs's hfs_format and what it needs of the library and of macfs/libc.c, in one object
LHFS   = block btree data file hfs low medium mend node record volume version
LF     = -mcpu=68040 -Os -ffunction-sections -fdata-sections -ffreestanding -fno-builtin -fno-tree-loop-distribute-patterns -fno-auto-inc-dec \
         -fno-delete-null-pointer-checks -fomit-frame-pointer -nostdlib -w -I$(B)/macfs/libc -I$(B)/macfs -I$(B)/macfs/libhfs
$(O)/lh_%.o: $(B)/macfs/libhfs/%.c Makefile
	@mkdir -p $(O)
	$(CC) $(LF) -c $< -o $@
$(O)/lh_libc.o: $(B)/macfs/libc.c Makefile
	@mkdir -p $(O)
	$(CC) $(LF) -Dmemcpy=lib_memcpy -c $< -o $@
$(O)/hfsformat.o: $(LHFS:%=$(O)/lh_%.o) $(O)/lh_libc.o
	m68k-elf-ld -r --gc-sections -u hfs_format -e hfs_format -o $@ $^
$(O)/OpenMacProgram: $(OBJ) $(O)/hfsformat.o $(B)/bench/hwprobe/hwprobe.ld $(B)/p96/elf2hunk.py
	m68k-elf-ld -q -T $(B)/bench/hwprobe/hwprobe.ld -o $(O)/macprog.elf $(OBJ) $(O)/hfsformat.o $$($(CC) -mcpu=68040 -print-libgcc-file-name)
	python3 -I $(B)/net/chkautoinc.py $(O)/macprog.elf
	python3 -I $(B)/p96/elf2hunk.py $(O)/macprog.elf $@
