/* Call table between the resident stub of the Early Startup Control (bm_stub.c, in the Kickstart
 * extension) and the menu module it loads from the boot disk (bootmenu.c): everything the module takes
 * from the extension goes through it, so the two are built and linked separately. The stub passes its
 * address to the module's entry (bm_main). Plain C types: both sides include it.
 *
 * version: the table's layout; a module needs at least the version it was built for (BMC_VERSION)
 * and reads no entry past size. An entry is only added at the end, and BMC_VERSION counts up with it. */
#ifndef BM_CALLS_H
#define BM_CALLS_H
struct fdfile;
#define BMC_MAGIC   0x424D4354              /* 'BMCT' */
#define BMC_VERSION 5                       /* 5: fdf_blocks, file_unit, diag_area, mod_load (the drives module) */
struct bm_calls {
	unsigned int   magic;
	unsigned short version, size;
	volatile unsigned int *hwinfo;          /* the handoff page, $F7F000 (bootcfg.h) */
	const char    *title;                   /* the RomTag name the menu leaves for the next start (in
	                                         * the extension, so it outlasts the module across ColdReboot) */
	int  (*disk_io)(int write, unsigned int lba, unsigned int n, void *buf);
	                                        /* n blocks of the boot disk (macscsi.device unit HWINFO[16]):
	                                         * the settings block (HWINFO[23]) and the blocks next to it; 0 = done */
	void (*puts)(const char *s);            /* debug console (0 in a release build) */
	void (*dec)(unsigned int v);
	int  *chip_set;                         /* chip.c: chip set presented, 0 OCS, 1 ECS, 2 AGA */
	volatile unsigned char *joy_on;         /* adb.c: joystick layer on */
	int  (*adb_from_amiga)(unsigned char raw);
	void *mem_info;                         /* vecs.c struct mem_info: the Memory Options figures */
	int  (*diag_run)(unsigned char *res);   /* diagrun.c: Hardware Diagnostic */
	int  (*fd_menu_info)(int u, char *name, int len);      /* floppy/trackdisk.c: Floppy Options */
	void (*fd_menu_eject)(int u);
	void (*fd_menu_protect)(int u, int wp);
	int  (*fd_load_scsi)(int u, int id, int wp);
	unsigned int (*fd_scsi_images)(void);
	int  (*fdf_search)(const char *path, int sub, int (*test)(const char *name, int n, unsigned int size),
	                   struct fdfile *list, int max, void (*progress)(int found));  /* floppy/fdf.h */
	int  (*fdf_stopped)(void);
	const char *(*fdf_volume)(const struct fdfile *f);
	int  (*fdf_load)(int u, const struct fdfile *f, int wp);
	/* version 2 */
	volatile unsigned int *caps;            /* capability table, CAPS_ADDR (caps.h) */
	/* version 3 */
	unsigned int chip_default;              /* the chip set of this cartridge build: 0 OCS, 2 AGA */
	/* version 4 */
	const unsigned int *cpu_attn;           /* m68k.c: exec's AttnFlags as it found them (the CPU equipped) */
	/* version 5 */
	int  (*fdf_blocks)(const struct fdfile *f, int (*fn)(unsigned int i, unsigned int blk, void *arg), void *arg,
	                   int *unit, unsigned int *start);                             /* floppy/fdf.h */
	int  (*file_unit)(int id, const unsigned int *runs, unsigned int nruns, unsigned int blocks, int wprot);
	                                        /* scsi.c scsi_file_unit: a macscsi.device unit on a file's blocks */
	void *diag_area;                        /* cart.S: the DiagArea whose BootPoint starts dos.library (boot nodes) */
	unsigned int *(*mod_load)(int index, unsigned int *size, const char **why);
	                                        /* bm_stub.c: module index of the module table, relocated into
	                                         * allocated memory of *size bytes; 0 and *why when not loaded */
};

/* the modules on the boot disk (mkimage.py): each an AmigaDOS load file of one HUNK_CODE with
 * HUNK_RELOC32 (p96/elf2hunk.py), its entry at the start; the module table block two blocks before
 * the settings block (HWINFO[23] - 2) says where: longs [0] 'BMOD', [1] version 1, then four longs per
 * module from [2 + 4 * index]: first block (absolute LBA), block count, bytes, ~(sum of the file's longs,
 * zero-padded to a block); [BMOD_DRV] the number of drives record blocks reserved (drives.h; 0 on an
 * image without them), [127] ~(sum of [0..126]). A module that is not on the disk has four zero longs. */
#define BMOD_MAGIC  0x424D4F44              /* 'BMOD' */
#define BMOD_TABLE  2                       /* blocks before the settings block */
enum { BMOD_MENU, BMOD_DRIVES, BMOD_FOLDER, BMOD_MACFS, BMOD_N = 4 };   /* module indices: the Early Startup
                                             * Control, the drives module (drives/drives.c), the folder
                                             * filesystem (folderfs/), the filesystem handler for Mac volumes (macfs/) */
#define BMOD_DRV    18                      /* table long: drives record blocks (9: the settings' and 8 profiles') */
#endif
