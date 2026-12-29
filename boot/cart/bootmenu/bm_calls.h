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
struct fdf_parts;
struct sv_ent;
struct mb_set;
struct mb_reg;
struct ch_cart;
struct dc_cart;
#define BMC_MAGIC   0x424D4354              /* 'BMCT' */
#define BMC_VERSION 15                      /* 6: the load of a file picked in the module; 7: file_unit,
                                             * diag_area, mod_load (the drives module); 8: goaway;
                                             * 9: what Akiko takes; 10: what Chunky takes;
                                             * 11: what the save states take;
                                             * 12: what the chips' module takes;
                                             * 13: the save states' way through a long stretch, a program's key;
                                             * 14: the save states' end of a blit;
                                             * 15: what the disk cache takes */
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
	int  *chip_set;                         /* chip.c: chip set presented, 0 OCS, 1 ECS, 2 AGA, 3 CD32, 4 Chunky */
	volatile unsigned char *joy_on;         /* adb.c: joystick layer on */
	int  (*adb_from_amiga)(unsigned char raw);
	void *mem_info;                         /* vecs.c struct mem_info: the Memory Options figures */
	int  (*diag_run)(unsigned char *res);   /* up to version 4 (Hardware Diagnostic); since 5 every part "not present" */
	int  (*fd_menu_info)(int u, char *name, int len);      /* floppy/trackdisk.c: Floppy Options */
	void (*fd_menu_eject)(int u);
	void (*fd_menu_protect)(int u, int wp);
	int  (*fd_load_scsi)(int u, int id, int wp);
	unsigned int (*fd_scsi_images)(void);
	int  (*fdf_search)(const char *path, int sub, int (*test)(const char *name, int n, unsigned int size),
	                   struct fdfile *list, int max, void (*progress)(int found));  /* up to version 4 (floppy/fdf.h); */
	int  (*fdf_stopped)(void);                                                    /* since 5 no files */
	const char *(*fdf_volume)(const struct fdfile *f);
	int  (*fdf_load)(int u, const struct fdfile *f, int wp);                       /* up to version 5; since 6 not loaded */
	/* version 2 */
	volatile unsigned int *caps;            /* capability table, CAPS_ADDR (caps.h) */
	/* version 3 */
	unsigned int chip_default;              /* the chip set of this cartridge build: 0 OCS, 2 AGA */
	/* version 4 */
	const unsigned int *cpu_attn;           /* m68k.c: exec's AttnFlags as it found them (the CPU equipped) */
	/* version 5: the Hardware Diagnostic (cart/diagrun.c) and the file search (floppy/adfsearch.c) are
	 * built into the module; what they take from the extension (bm_cart.h gives them its names) */
	unsigned int (*lvo_call)(unsigned int base, int lvo, unsigned int *regs);   /* cart.S: d0 d1 a0 a1 a2 a3 */
	volatile unsigned int *ticks_c, *frames_c;                  /* vecs.c: VIA1 ticks, frames */
	volatile unsigned int *adb_sr_c;                            /* adb.c: shift register interrupts */
	volatile unsigned int *blog_pos;                            /* vecs.c RAM log, link.ld blog_buf; */
	unsigned char *blog_buf;                                    /* 0 in a release build (no log) */
	const void *dx_tab;                                         /* vecs.c: struct dx_tab (diag.h) */
	int  (*vecs_ram_addr)(unsigned int a);                      /* vecs.c: a is RAM */
	int  (*scsi_diag)(int id, const unsigned char *cdb, int clen, unsigned char *buf, unsigned int len,
	                  unsigned char *st);                       /* scsi.c: one command, straight or by the device */
	struct fdf_parts *fdf_parts;                                /* floppy/adffile.c: the partitions found (fdf.h) */
	int  (*fdf_rd)(int id, unsigned int blk, unsigned char *buf, unsigned int n);
	int  (*fdf_ffs_part)(void);
	int  (*fdf_hfs_part)(void);
	unsigned int (*fdf_hfs_sector)(const unsigned int *ext, unsigned int off, unsigned int *left);
	void (*fdf_done)(void);
	/* version 6: the load of a picked file into a drive (floppy/adfsearch.c fdf_load) is the module's */
	int  (*fd_insert_from)(int u, int (*fill)(unsigned char *buf, void *arg),
	                       void (*name)(const unsigned char *buf, void *arg, char *out), void *arg, int wp, int src, int srcid);
	void (*fd_set_place)(int u, const unsigned int *place);
	/* version 7: the drives module (drives/drives.c); it walks an image file's blocks itself */
	int  (*file_unit)(int id, const unsigned int *runs, unsigned int nruns, unsigned int blocks, int wprot);
	                                        /* scsi.c scsi_file_unit: a macscsi.device unit on a file's blocks */
	void *diag_area;                        /* cart.S: the DiagArea whose BootPoint starts dos.library (boot nodes) */
	unsigned int *(*mod_load)(int index, unsigned int *size, const char **why);
	                                        /* bm_stub.c: module index of the module table, relocated into
	                                         * allocated memory of *size bytes; 0 and *why when not loaded */
	/* version 8: the Kickstart file module (kickfile/kickfile.c) */
	void (*goaway)(void);                   /* cart.S: the end of ColdReboot, entered in supervisor mode */
	/* version 9: the Akiko module (cd32/akiko.c), resident; its entry returns its struct ak_ops */
	unsigned short (*t2)(void);             /* vecs.c: VIA1 timer 2, 783360 Hz, counting down */
	int  (*scsi_tick)(const unsigned char *cdb, int clen, unsigned char *buf, unsigned int len, unsigned int *act,
	                  unsigned char *st, int force);          /* scsi.c: a command to the first CD-ROM drive at a tick */
	int  (*scsi_raw)(int id, int write, unsigned int lba, unsigned int n, unsigned char *buf, int force);
	const unsigned char *(*fdf_state)(const unsigned char *name, unsigned int *loc);      /* floppy/adffile.c */
	void (*wb)(unsigned int a, unsigned int d, unsigned int size, unsigned int sr);       /* chip.c aline_wb */
	int  (**ak_acc)(unsigned int *r, unsigned int frame);                                 /* chip.c, from here on: */
	unsigned int **ak_hook;                        /* cart.S: where acc_fault is changed to call it */
	volatile unsigned int **ak_pte, **void_tr;     /* the descriptor of Akiko's page; the one the traced instruction uses, */
	unsigned int *void_old, *scratch_phys;         /* what trace_c puts back into it; the scratch page */
	int  *tracing;                                 /* as chip.c trace_one sets them */
	unsigned short *trace_ipl;
	void (*cia_live)(void);                        /* vecs.c: the CIAs counted up to now, where no tick comes */
	volatile unsigned int **vbr_amiga;             /* vbr.c: the vector table that programs see, 0 or their own */
	unsigned short *intreq;                        /* vecs.c: the Amiga's INTREQ */
	int  (*vbr_virtual)(int on, unsigned int pc);  /* vbr.c: page 0 is the vector table of the program that runs */
	unsigned char *vbr_virt0;                      /* it is */
	/* version 10: the Chunky module (chunky/chunky.c), resident; its entry returns its struct sg_ops */
	unsigned int (*mb_take)(unsigned int id, unsigned int lo, unsigned int hi, unsigned int *bm);   /* chip.c */
	unsigned int (*pix24)(unsigned int rgb);       /* vecs.c, from here on */
	void (*row_move)(unsigned int d, unsigned int s, unsigned int n);
	void (*clut_set)(const unsigned int *rgb);
	int  *clut_own;                                /* 8-bit video whose CLUT the cartridge loads */
	/* version 11: the save states' module (savestate/savestate.c), resident; its entry returns its struct sav_ops.
	 * Names as in vecs.h, where the comment says no other */
	const unsigned char *cart_data;                /* link.ld: the end of the cartridge's code and constants */
	unsigned int  *own;                            /* sav.c: exec memory of the cartridge's own: start, end; */
	unsigned char *own_n;                          /* how many */
	void (*own_add)(unsigned int lo, unsigned int size);
	void (*own_del)(unsigned int lo);
	const struct sv_ent **sv_tabs;                 /* sav.c: the tables of the chips' state, 6 (5 before version 13) */
	volatile unsigned char *sav_req;
	void (*sav_c2p)(void);
	void (*sav_follow)(void);
	unsigned int  *chip_mask;
	unsigned char *chip_ntsc;
	void (*custom_write)(unsigned int off, unsigned short v);
	int  *spr_cqn;
	void (*spr_late)(void);
	const unsigned int *istack;
	struct mb_set **mb_set;
	struct mb_reg *mb_xr;
	/* version 12: the chips' module (chips/chips.c), resident; its entry returns its struct ch_ops. What it takes beside
	 * the above stands in a table of its own (chips/chips.h), which grows without this one */
	const struct ch_cart *ch_cart;
	/* version 13: the save states: vecs.c in_render (1: ticks nest and dispatch nothing), VIA1 timer 2 at the last tick;
	 * vbr.c rec_key: a program's key, RC_KEY bytes (diag.h); 1 found */
	volatile unsigned char *in_render;
	volatile unsigned short *t2_last;
	unsigned int (*rec_key)(char *k, unsigned int anchor, unsigned int task, unsigned int args);
	/* version 14: the save states: chip.c, a blit that runs is finished */
	void (*blit_all)(void);
	/* version 15: the disk cache (diskcache/diskcache.c), resident; its entry returns its dc_rw_t. What it takes beside the above
	 * stands in a table of its own (diskcache/diskcache.h) */
	const struct dc_cart *dc_cart;
};

/* the modules on the boot disk (mkimage.py): each an AmigaDOS load file of one HUNK_CODE with
 * HUNK_RELOC32 (p96/elf2hunk.py), its entry at the start; the module table block two blocks before
 * the settings block (HWINFO[23] - 2) says where: longs [0] 'BMOD', [1] version 1, then four longs per
 * module from [2 + 4 * index]: first block (absolute LBA), block count, bytes, ~(sum of the file's longs,
 * zero-padded to a block); [BMOD_DRV] the number of drives record blocks reserved (drives.h; 0 on an
 * image without them), [BMOD_PAY] the blocks of the payload in front of the menu module, [127] ~(sum of [0..126]). A module that is not on the disk has four zero longs. */
#define BMOD_MAGIC  0x424D4F44              /* 'BMOD' */
#define BMOD_TABLE  2                       /* blocks before the settings block */
enum { BMOD_MENU, BMOD_DRIVES, BMOD_FOLDER, BMOD_MACFS, BMOD_KICK, BMOD_AKIKO, BMOD_CHUNKY, BMOD_SAVE, BMOD_CHIPS, BMOD_PAD, BMOD_DCACHE, BMOD_N };   /* module indices: the Early Startup
                                             * Control, the drives module (drives/drives.c), the folder
                                             * filesystem (folderfs/), the filesystem handler for Mac volumes (macfs/),
                                             * the Kickstart file module (kickfile/), the CD32's Akiko (cd32/akiko.c),
                                             * the chunky plane (chunky/chunky.c), the save states (savestate/savestate.c),
                                             * the custom chips' parts outside the cartridge (chips/chips.c), an ADB game pad (pad/pad.c) */
#define BMOD_PAY    119                     /* table long: payload blocks before the menu module (the built-in Kickstart) */
#define BMOD_DRV    120                     /* table long: drives record blocks (9: the settings' and 8 profiles') */
#endif
