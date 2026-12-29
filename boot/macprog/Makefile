# Mac programs on AmigaOS: make -C boot/macprog (after boot/'s own needs: m68k-elf-gcc, python3). Output: $(O)/OpenMacProgram, MacProgramNames, NoMacProgram
B      = ..
O     ?= out
OS31SRC ?= /Volumes/osport/resources/os/src/amigaos/amiga-os-src-3.1
CC     = m68k-elf-gcc
CF     = -mcpu=68040 -O2 -ffreestanding -fno-builtin -fno-tree-loop-distribute-patterns -fno-delete-null-pointer-checks -nostdlib -Wall \
         -Wno-array-bounds -fno-auto-inc-dec -fomit-frame-pointer $(CDEF) -I$(OS31SRC)/v40/include -Wno-int-conversion -Wno-pointer-sign
PARTS  = low drivers main settings setpart find disk drives requester documents kept saves screen windows menus video changes clock input adb scsi shell extensions extlist image gate rom map trap copy remove charset
OBJ    = $(PARTS:%=$(O)/%.o) $(O)/embed.o
# the opener: a Mac application, its resource fork inside the program; linked at two addresses, which shows that it runs at any
OPCF   = -mcpu=68040 -fno-delete-null-pointer-checks -Wno-array-bounds -mpcrel -msoft-float -Os -ffreestanding -fno-builtin -fno-tree-loop-distribute-patterns -fno-auto-inc-dec -fomit-frame-pointer -nostdlib -Wall \
         -Wno-multichar -Wno-pointer-sign
all: $(O)/MacProgramCheck $(O)/OpenMacProgram $(O)/MacProgramNames $(O)/MacintoshCompatibility $(O)/MacintoshCompatibility.info $(O)/NoMacProgram
# hook.c alone: names of Mac programs in the Shell
$(O)/MacProgramNames: $(O)/hook.o $(B)/bench/hwprobe/hwprobe.ld $(B)/p96/elf2hunk.py
	m68k-elf-ld -q -T $(B)/bench/hwprobe/hwprobe.ld -o $(O)/hook.elf $(O)/hook.o
	python3 -I $(B)/net/chkautoinc.py $(O)/hook.elf
	python3 -I $(B)/p96/elf2hunk.py $(O)/hook.elf $@
# missing.c alone: C:OpenMacProgram where the support is not installed
$(O)/NoMacProgram: $(O)/missing.o $(B)/bench/hwprobe/hwprobe.ld $(B)/p96/elf2hunk.py
	m68k-elf-ld -q -T $(B)/bench/hwprobe/hwprobe.ld -o $(O)/missing.elf $(O)/missing.o
	python3 -I $(B)/net/chkautoinc.py $(O)/missing.elf
	python3 -I $(B)/p96/elf2hunk.py $(O)/missing.elf $@
$(O)/hook.o $(O)/copy.o $(O)/remove.o: macbin.h
$(O)/charset.o: $(B)/macfs/charset.c Makefile
	@mkdir -p $(O)
	$(CC) $(CF) -I$(B)/macfs/libc -I$(B)/macfs -c $< -o $@
$(O)/%.o: %.c macprog.h settings.h journal.h journalw.h extlist.h settings.h Makefile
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
$(O)/shell.o: opener/opener.h
$(O)/opener.rsrc: opener/opener.c opener/glue.S opener/opener.h opener/opener.ld opener/mkopener.py test/mkapp.py Makefile
	@mkdir -p $(O)
	$(CC) $(OPCF) -c opener/opener.c -o $(O)/op_c.o
	$(CC) $(OPCF) -c opener/glue.S -o $(O)/op_s.o
	for a in 0 0x12340; do m68k-elf-ld -q -T opener/opener.ld --section-start=.text=$$a -o $(O)/opener_$$a.elf $(O)/op_s.o $(O)/op_c.o || exit 1; \
	  m68k-elf-objcopy -O binary $(O)/opener_$$a.elf $(O)/opener_$$a.bin || exit 1; done
	cmp $(O)/opener_0.bin $(O)/opener_0x12340.bin
	python3 -I opener/mkopener.py $(O)/opener_0.bin $@
$(O)/embed.o: opener/embed.S $(O)/opener.rsrc $(O)/NoMacProgram
	$(CC) $(CF) -I$(O) -c $< -o $@
$(O)/OpenMacProgram: $(OBJ) $(O)/hfsformat.o $(B)/bench/hwprobe/hwprobe.ld $(B)/p96/elf2hunk.py
	m68k-elf-ld -q -T $(B)/bench/hwprobe/hwprobe.ld -o $(O)/macprog.elf $(OBJ) $(O)/hfsformat.o $$($(CC) -mcpu=68040 -print-libgcc-file-name)
	python3 -I $(B)/net/chkautoinc.py $(O)/macprog.elf
	python3 -I $(B)/p96/elf2hunk.py $(O)/macprog.elf $@
# the processor's part alone, with test code in the Mac's place (test/check.c): no Mac OS and no volume needed
CKOBJ  = $(O)/low.o $(O)/map.o $(O)/trap.o $(O)/check.o $(O)/check_low.o
$(O)/check.o: test/check.c macprog.h Makefile
	@mkdir -p $(O)
	$(CC) $(CF) -c $< -o $@
$(O)/check_low.o: test/check_low.S Makefile
	@mkdir -p $(O)
	$(CC) $(CF) -c $< -o $@
$(O)/MacProgramCheck: $(CKOBJ) $(B)/bench/hwprobe/hwprobe.ld $(B)/p96/elf2hunk.py
	m68k-elf-ld -q -T $(B)/bench/hwprobe/hwprobe.ld -o $(O)/check.elf $(CKOBJ) $$($(CC) -mcpu=68040 -print-libgcc-file-name)
	python3 -I $(B)/net/chkautoinc.py $(O)/check.elf
	python3 -I $(B)/p96/elf2hunk.py $(O)/check.elf $@
# the preferences program (../amiga/macprefs.c), with the search of find.c and what is known of the kept files. make SHOWALL=1: every setting on its pages, for the layout
PO     = $(O)/macprefs.o $(O)/pf_find.o $(O)/settings.o $(O)/kept.o $(O)/charset.o $(if $(wildcard extlist.c),$(O)/extlist.o)
$(O)/macprefs.o: $(B)/amiga/macprefs.c macprog.h settings.h find.h macbin.h $(wildcard extlist.h) Makefile
	@mkdir -p $(O)
	$(CC) $(CF) $(if $(SHOWALL),-DSHOWALL) -c $< -o $@
$(O)/pf_find.o: find.c macprog.h settings.h find.h Makefile
	@mkdir -p $(O)
	$(CC) $(CF) -DPREFS -c $< -o $@
$(O)/MacintoshCompatibility: $(PO) $(B)/bench/hwprobe/hwprobe.ld $(B)/p96/elf2hunk.py
	m68k-elf-ld -q -T $(B)/bench/hwprobe/hwprobe.ld -o $(O)/macprefs.elf $(PO) $$($(CC) -mcpu=68040 -print-libgcc-file-name)
	python3 -I $(B)/net/chkautoinc.py $(O)/macprefs.elf
	python3 -I $(B)/p96/elf2hunk.py $(O)/macprefs.elf $@
$(O)/MacintoshCompatibility.info: $(B)/amiga/macprefs_icon.py
	@mkdir -p $(O)
	python3 -I $< $@
