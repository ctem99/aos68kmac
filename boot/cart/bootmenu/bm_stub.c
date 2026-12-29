/* aos68kmac: resident stub of the Early Startup Control (RomTag "bootmenu", bm_tag.S). At cold
 * start it reads the mouse button (CIA-A PRA /FIR0, bit 6, Amiga Hardware Reference Manual appendix F;
 * the extension answers it from the Mac button) and looks for the RomTag the menu leaves for the start
 * after its ColdReboot (bootmenu.c InstallKickTag). With neither, nothing more happens: no menu code is
 * loaded. Otherwise it reads the menu module from the payload partition through macscsi.device (no DOS:
 * mkimage.py records the module's blocks in the module table, bm_calls.h), relocates it into allocated
 * memory (one HUNK_CODE with HUNK_RELOC32; dos/doshunks.h) and calls its entry with the call table
 * below. A disk without the module boots on, with a log line. */
#include <exec/types.h>
#include <exec/memory.h>
#include <exec/io.h>
#include <exec/resident.h>
#include <exec/execbase.h>
#include "bm_lvo.h"
#include "bm_calls.h"
#include "../floppy/fdf.h"
#include "../diag.h"
#include "../../caps.h"
#include "../../autocfg.h"
#include "../../drives.h"
#include "../../cd32/akiko.h"
#include "../../chunky/chunky.h"
#include "../events.h"

#define HWINFO   ((volatile ULONG *)0x00F7F000)
#define HW_MAGIC 0x414F5348
#define HWX      ((volatile ULONG *)(0x00F7F000 + HWX_OFF))
#define SysBase  (*(struct ExecBase **)4)

#ifdef RELEASE
#define puts_(s) ((void)(s))
#define dec_(v) ((void)(v))
static inline void logf_(const char *f, ...) { (void)f; }
#else
extern void puts_(const char *s);
extern void dec_(ULONG v);
extern void logf_(const char *f, ...);        /* vecs.c */
#endif
extern int chip_set;
extern unsigned int cpu_attn_real;           /* m68k.c */
extern volatile UBYTE joy_on;
extern void *pad_fn;                       /* adb.c */
extern int adb_from_amiga(UBYTE raw);
extern struct mem_info mem_info;
extern int  fd_menu_info(int u, char *name, int len);
extern void fd_menu_eject(int u);
extern void fd_menu_protect(int u, int wp);
extern int  fd_load_scsi(int u, int id, int wp);
extern unsigned int fd_scsi_images(void);
extern int  fd_insert_from(int u, int (*fill)(UBYTE *buf, void *arg), void (*name)(const UBYTE *buf, void *arg, char *out),
                           void *arg, int wp, int src, int srcid);
extern void fd_set_place(int u, const unsigned int *place);
extern ULONG lvo_call(ULONG base, LONG lvo, ULONG *regs);         /* cart.S */
extern volatile ULONG ticks_c, frames_c, adb_sr_c;               /* vecs.c, adb.c */
#ifndef RELEASE
extern volatile ULONG blog_pos;                                   /* vecs.c, link.ld: the RAM log */
extern UBYTE blog_buf[];
#endif
extern struct dx_tab dx_tab;                                      /* vecs.c */
extern int vecs_ram_addr(ULONG a);
extern int scsi_diag(int id, const UBYTE *cdb, int clen, UBYTE *buf, ULONG len, UBYTE *st);
extern int  scsi_file_unit(int id, const unsigned int *runs, unsigned int nruns, unsigned int blocks, int wprot);   /* scsi.c */
extern UBYTE diag_area[];                    /* cart.S */
extern void goaway(void);                    /* cart.S */
extern UWORD vecs_t2(void);
extern int scsi_cd(void);                               /* scsi.c: 0 no CD-ROM drive, 1 empty, 2 with a disc */
extern int scsi_tick(const UBYTE *cdb, int clen, UBYTE *buf, ULONG len, ULONG *act, UBYTE *st, int force);   /* scsi.c */
extern int scsi_raw(int id, int write, ULONG lba, ULONG n, UBYTE *buf, int force);
extern void aline_wb(ULONG a, ULONG d, ULONG size, ULONG sr);   /* chip.c */
extern volatile ULONG *pte_ak, *void_tr;
extern ULONG void_old, scratch_phys;
extern int tracing;
extern UWORD trace_ipl;
extern void cia_live(void);                              /* vecs.c */
extern UWORD intreq;
extern int vbr_virtual(int on, ULONG pc);                /* vbr.c */
extern UBYTE vbr_virt0;
extern volatile unsigned int *vbr_amiga;
extern int (*ak_acc)(ULONG *r, ULONG frame);
extern unsigned int *ak_hook[5];                         /* cart.S */
extern void chip_live(int set);                           /* vecs.c */
extern struct ak_ops *ak;
extern struct sg_ops *sg;
extern const struct ch_ops *co;                          /* vecs.c: the chips' module */
extern const struct ch_cart ch_cart;
extern const struct dc_cart dc_cart;                      /* scsi.c, with */
extern void *dc_rw;                                       /* the disk cache's module */
extern unsigned int mb_take(unsigned int id, unsigned int lo, unsigned int hi, unsigned int *bm);   /* chip.c */
extern unsigned int pix24(unsigned int c);                /* vecs.c */
extern void row_move(unsigned int d, unsigned int s, unsigned int n), clut_set(const unsigned int *rgb);
extern int clut_own;
extern const struct sv_ent *sv_tabs[6];                   /* sav.c, up to sav_req */
extern void own_add(ULONG lo, ULONG size), own_del(ULONG lo);
extern unsigned int own[];
extern UBYTE own_n;
extern volatile UBYTE sav_req;
extern void sav_c2p(void), sav_follow(void);              /* vecs.c */
extern UBYTE cart_data[];                                 /* link.ld */
extern unsigned int chip_mask, istack[];                  /* vecs.c, vbr.c */
extern UBYTE chip_ntsc;                                   /* chip.c, from here on */
extern void custom_write(unsigned int off, UWORD v);
extern struct mb_set *mb_set;
extern struct mb_reg mb_xr;
extern volatile UBYTE in_render;                          /* vecs.c, as t2_last */
extern volatile UWORD t2_last;
extern unsigned int rec_key(char *k, unsigned int anchor, unsigned int task, unsigned int args);   /* vbr.c */
extern int spr_cqn;                                       /* sprite.c */
extern void spr_late(void);
extern void blit_all(void);
extern void crash_super(void (*fn)(void));                /* crash.c */
static ULONG *load(int index, ULONG *size, const char **why);

static const char title[] = "Amiga Early Startup Control";    /* bootmenu.c MSG_MAIN_TITLE */

/* one exec I/O request on a device opened for it; 0 = done */
static int dev_io(const char *name, ULONG unit, int cmd, void *buf, ULONG len, ULONG off)
{
struct MsgPort  *mp;
struct IOStdReq *io;
int              err = -1;

	if ((mp = CreateMsgPort())) {
		if ((io = (struct IOStdReq *)CreateIORequest(mp, sizeof(struct IOStdReq)))) {
			if (!OpenDevice((STRPTR)name, unit, (struct IORequest *)io, 0)) {
				io->io_Command = cmd;
				io->io_Data    = buf;
				io->io_Length  = len;
				io->io_Offset  = off;
				err = DoIO((struct IORequest *)io);
				CloseDevice((struct IORequest *)io);
			}
			DeleteIORequest((struct IORequest *)io);
		}
		DeleteMsgPort(mp);
	}
	return err;
}

static int disk_io(int write, unsigned int lba, unsigned int n, void *buf)
{
	if (HWINFO[0] != HW_MAGIC || HWINFO[1] < 3)
		return -1;
	return dev_io("macscsi.device", HWINFO[16], write ? CMD_WRITE : CMD_READ, buf, n * 512, lba * 512);
}

/* the entries of a module older than version 5 whose code is the module's now (bm_calls.h): no
 * Hardware Diagnostic (every part "not present", diagrun.c's result codes 1-5) and no files found */
static int diag_none(UBYTE *res)
{
int i;

	for (i = 0; i < 9; i++)
		res[i] = 0;
	return -1;
}
static int none(void) { return 0; }
static int no_load(void) { return -1; }           /* fdf_load up to version 5 */
static const char *vol_none(const struct fdfile *f) { return ""; }

static const struct bm_calls calls = {
	BMC_MAGIC, BMC_VERSION, sizeof(struct bm_calls),
	(volatile unsigned int *)0x00F7F000, title, disk_io,
#ifdef RELEASE
	0, 0,
#else
	puts_, (void (*)(unsigned int))dec_,
#endif
	&chip_set, &joy_on, (int (*)(unsigned char))adb_from_amiga, &mem_info, (int (*)(unsigned char *))diag_none,
	fd_menu_info, fd_menu_eject, fd_menu_protect, fd_load_scsi, fd_scsi_images,
	(void *)none, none, vol_none, (int (*)(int, const struct fdfile *, int))no_load,
	(volatile unsigned int *)CAPS_ADDR,
#ifdef CHIPSET_AGA
	2,
#else
	0,
#endif
	&cpu_attn_real,
	(unsigned int (*)(unsigned int, int, unsigned int *))lvo_call, &ticks_c, &frames_c, &adb_sr_c,
#ifdef RELEASE
	0, 0,
#else
	&blog_pos, blog_buf,
#endif
	&dx_tab, (int (*)(unsigned int))vecs_ram_addr, scsi_diag,
	&fdf_parts, fdf_rd, fdf_ffs_part, fdf_hfs_part, fdf_hfs_sector, fdf_done,
	fd_insert_from, fd_set_place,
	scsi_file_unit, diag_area, (unsigned int *(*)(int, unsigned int *, const char **))load,
	goaway,
	vecs_t2, scsi_tick, scsi_raw, fdf_state, aline_wb,
	&ak_acc, ak_hook, &pte_ak, &void_tr, &void_old, &scratch_phys, &tracing, &trace_ipl,
	cia_live, &vbr_amiga, &intreq, vbr_virtual, &vbr_virt0,
	mb_take, pix24, row_move, clut_set, &clut_own,
	cart_data, own, &own_n, (void (*)(unsigned int, unsigned int))own_add, (void (*)(unsigned int))own_del, sv_tabs, &sav_req,
	sav_c2p, sav_follow, &chip_mask, &chip_ntsc, custom_write, &spr_cqn, spr_late, istack, &mb_set, &mb_xr,
	&ch_cart,
	&in_render, &t2_last, rec_key,
	blit_all,
	&dc_cart,
};

static ULONG sum(const ULONG *l, ULONG n)
{
ULONG s = 0;

	while (n--)
		s += *l++;
	return s;
}

static const char modname[BMOD_N][12] = { "menu", "drives", "folder", "macfs", "kick", "akiko", "chunky", "save", "chips", "pad", "disk cache" };
/* module index of the module table (bm_calls.h), relocated into allocated memory, those from the save states' on in fast RAM
 * (chip RAM is the program's own while they run), and in the list of the port's own memory (sav.c own) until its FreeMem: its entry, or 0 and *why */
static ULONG *load(int index, ULONG *size, const char **why)
{
ULONG *t, *f = 0, *m = 0, lba, blocks, bytes, n, *p, *end, i;

	*why = "no module table on the boot disk";      /* nor a boot disk: qemu's -kernel */
	if (!HWINFO[23])
		return 0;
	if (!(t = AllocMem(512, MEMF_PUBLIC))) {
		*why = "no memory";
		return 0;
	}
	lba = HWINFO[23] - BMOD_TABLE;
	if (!disk_io(0, lba, 1, t) && t[0] == BMOD_MAGIC && t[1] == 1 && t[127] == ~sum(t, 127)) {
		ULONG *e = t + 4 * index, want = e[5];
		lba = e[2]; blocks = e[3]; bytes = e[4];
		*why = blocks ? "no memory" : "not on the boot disk";
		if (blocks && bytes <= blocks * 512 && (f = AllocMem(blocks * 512, MEMF_PUBLIC))) {
			*why = "read error";
			if (!disk_io(0, lba, blocks, f)) {
				*why = "checksum";
				if (~sum(f, blocks * 128) == want) {
					/* HUNK_HEADER, no names, one hunk; HUNK_CODE; HUNK_RELOC32 groups; HUNK_END */
					*why = "not a load file of one hunk";
					end = f + bytes / 4;
					n = f[7];
					if (f[0] == 0x3F3 && !f[1] && f[2] == 1 && !f[3] && !f[4] && f[6] == 0x3E9 &&
					    n <= (f[5] & 0x3FFFFFFF) && f + 8 + n < end) {
						*size = (f[5] & 0x3FFFFFFF) * 4;
						*why = "no memory";
						m = AllocMem(*size, index >= BMOD_SAVE ? MEMF_PUBLIC | MEMF_FAST | MEMF_CLEAR : MEMF_PUBLIC | MEMF_CLEAR);
						if (m) {
							own_add((ULONG)m, *size);     /* before its code is there */
							CopyMem(f + 8, m, n * 4);
							p = f + 8 + n;
							if (*p == 0x3EC)
								for (p++; p < end && *p; p += 2 + p[0])
									for (i = 0; i < p[0] && p + 2 + i < end; i++)
										if (p[2 + i] <= n * 4 - 4)
											*(ULONG *)((UBYTE *)m + p[2 + i]) += (ULONG)m;
							if (p >= end || (*p && *p != 0x3F2)) {
								*why = "not a load file of one hunk";
								own_del((ULONG)m);
								FreeMem(m, *size);
								m = 0;
							} else {
								logf_("[bootmenu] \016 module: \017 bytes from block \017\n", modname[index], bytes, lba);
								CacheClearU();
								ev_put(EVT_MODULE, index);
							}
						}
					}
				}
			}
			FreeMem(f, blocks * 512);
		}
	}
	FreeMem(t, 512);
	return m;
}

static void __attribute__((noinline)) unloaded(int index, const char *why)
{
	ev_put(EVT_NOMODULE, index);
	logf_("[bootmenu] Not loaded: \016 module (\016)\n", modname[index], why);
}
/* module index loaded, called with the call table and freed; 0: the stub's RomTag goes on */
static ULONG run(int index)
{
ULONG       *m, size = 0;
const char  *why;

	if ((m = load(index, &size, &why))) {
		((ULONG (*)(const struct bm_calls *))m)(&calls);
		own_del((ULONG)m);
		FreeMem(m, size);
	} else
		unloaded(index, why);
	return 0;
}

/* module index loaded and kept: what its entry returns, or 0 */
static void *keep(int index)
{
ULONG       *m, size = 0;
const char  *why;

	if ((m = load(index, &size, &why)))
		return ((void *(*)(const struct bm_calls *))m)(&calls);
	unloaded(index, why);
	return 0;
}
/* sav.c sav_hold: the save states' module (savestate/savestate.c), in a task at WHDLoad's start */
const struct sav_ops *sav_load(void) { return keep(BMOD_SAVE); }

/* the chip sets CD32 (3) and Chunky (4): the module, Akiko (cd32/akiko.c) or the chunky plane (chunky/chunky.c), loaded and
 * kept, at a cold start (dv_stub_init) or at the start of a program whose record names it (vbr.c rec_cmd_start).
 * Without it the chip set is AGA. Akiko answers under AGA as well (vecs.c chip_live) */
static void cs_boot(void) { if (chip_set >= 2) chip_live(chip_set); }      /* AGA without the module */
void cs_load(int set)
{
void *ops;

	if (set == 3 ? ak != 0 : sg != 0)
		return;
	if ((ops = keep(BMOD_AKIKO + set - 3))) {
		if (set == 3)
			sv_tabs[3] = (ak = ops)->sv;
		else
			sv_tabs[4] = (sg = ops)->sv;
	}
	crash_super(cs_boot);
}

/* a number key 1-8 down now (keyboard.device KBD_READMATRIX, devices/keyboard.h: raw key k is bit
 * k & 7 of byte k >> 3; raw keys $01-$08 = 1-8): its number, else 0 */
static int matrix_key(void)
{
UBYTE mx[16];
int   i;

	if (!dev_io("keyboard.device", 0, 10, mx, 16, 0))      /* KBD_READMATRIX */
		for (i = 1; i <= 8; i++)
			if (mx[i >> 3] & (1 << (i & 7)))
				return i;
	return 0;
}

ULONG bm_stub_init(void)
{
int          held = !(*(volatile UBYTE *)0xBFE001 & (1 << 6)), key = 0;

	/* a number key: held at the Mac startup (stage 2 hands it over in HWX[5]) or down at this cold
	 * start; not the profile already in use (the start after the one that chose it) */
	if (HWX[0] == HWX_MAGIC) {
		if (!(key = (int)HWX[5]) && (key = matrix_key()) && HWX[4] == (ULONG)key)
			key = 0;
		HWX[5] = (ULONG)key;
	}
	if (!held && !key && !FindResident((STRPTR)title))
		return 0;
	return run(BMOD_MENU);
}

/* From the RomTag "trackdisk images" (floppy/fd_tag.S; after macscsi.device, before the strap): the drives module
 * (drives/drives.c) attaches the disk image files and the system folder of the drives record (drives.h) and has its
 * Kickstart file started (kickfile/). First the modules that are kept: the chip set's, a game pad's (pad/pad.c).
 * It is loaded at the first cold start after a Mac startup, when the record is still to be read from
 * the boot disk, and afterwards only while the record names something or a disc is in the CD-ROM drive.
 * Before it the chip set's module: Akiko's at an AGA start with a CD-ROM drive, too.
 * The chips' module (chips/chips.c) and the disk cache (diskcache/diskcache.c) are loaded here at every cold start and kept. */
ULONG dv_stub_init(void)
{
int cd = scsi_cd();

	if (!co)
		co = keep(BMOD_CHIPS);
	if (HWX[0] == HWX_MAGIC && !(HWX[7] & 0x200))           /* Memory Options, Disk Cache (memmap.h MM_NODC) */
		dc_rw = keep(BMOD_DCACHE);
	if (chip_set >= 3 || (cd && chip_set == 2))
		cs_load(chip_set == 2 ? 3 : chip_set);
	if (HWINFO[22] & 0xF00)                 /* stage 2 found a game pad (pad/pad.h) */
		pad_fn = keep(BMOD_PAD);
	if (HWINFO[0] != HW_MAGIC || !HWINFO[23] || (cd < 2 && drv_valid((const struct drv_rec *)DRV_ADDR) && !drv_used((const struct drv_rec *)DRV_ADDR)))
		return 0;
	return run(BMOD_DRIVES);
}
