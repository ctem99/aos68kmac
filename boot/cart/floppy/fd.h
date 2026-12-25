/* Floppy drives DF0:-DF3: without floppy hardware (cart/floppy/). The disks are ADF images in RAM;
 * three users share the drive model of drive.c:
 *  - trackdisk.c: trackdisk.device (replaces Kickstart's module), sector I/O straight on the image;
 *  - drive.c: the drive lines on the CIAs (CIA-B PRB outputs, CIA-A PRA inputs) and Paula's disk
 *    DMA with real AmigaDOS MFM tracks generated from the image (mfm.c), for programs that drive
 *    the hardware themselves (trackloaders, disk.resource users);
 *  - the handoff record FDINFO, which keeps the inserted disks across a ColdReboot.
 * Geometry: 80 cylinders, 2 heads, 11 sectors of 512 bytes (3.5" DD, DRT_AMIGA, devices/trackdisk.h). */
#include "../devices/devs.h"          /* vecs.h, exec structures, the device framework */

#define FD_UNITS      4
#define FD_CYLS       80
#define FD_MAXCYL     83               /* the head stops here (drives step a few cylinders past 79) */
#define FD_TRACKS     (2 * FD_CYLS)
#define FD_SECS       11
#define FD_ADF_SIZE   (FD_TRACKS * FD_SECS * 512)    /* 901120 */
#define FD_TRACK_SIZE (FD_SECS * 512)
/* a drive's buffer: the image, and behind it where its file lies on the Mac's HFS partition (FD_SRC_HFS): a long for
 * each extent in the file's order, its first allocation block << 16 | its number of blocks, and a long of 0. At most
 * FD_ADF_SIZE / 512 extents, of one 512-byte block each, and the end: 7044 bytes */
#define FD_BUF_SIZE   (FD_ADF_SIZE + 7168)
/* the buffer of an extended image (fdrive.ext, its size in units of 32 KB; chips/chips.c "the floppy disk's tracks"): the
 * file as it is, from the next 512 bytes on the list as above, at the end the track under the head and the file's length */
#define FD_EXT_WORK   20016                         /* bytes: a track of at most 20000 and what follows its end */
#define FD_EXT_MAX    (4u << 20)                    /* the longest file */
#define FD_EXT_OF(len) (((len) + ((len) >> 7) + 512 + 8 + FD_EXT_WORK + 4 + 0x7FFF) >> 15)
#define FD_BUF_OF(ext) ((ext) ? (u32)(ext) << 15 : (u32)FD_BUF_SIZE)
#define FD_EXT_LEN(b, ext) (((u32 *)((b) + ((u32)(ext) << 15)))[-1])
#define FD_LEN(b, ext) ((ext) ? FD_EXT_LEN(b, ext) : (u32)FD_ADF_SIZE)
#define FD_LIST(b, len) ((u32 *)((b) + (((len) + 511) & ~511u)))
/* one revolution: 200 ms (300 rpm) at 2 us per MFM cell = 100000 cells = 6250 words
 * (trackdisk internal.i TD_NOMTRACK); one MFM sector is 544 words (1088 bytes) */
#define FD_TRACK_WORDS 6250
#define FD_SEC_WORDS   544
#define FD_GAP_WORDS   (FD_TRACK_WORDS - FD_SECS * FD_SEC_WORDS)   /* 266 */
#define FD_NAME_LEN    112
#define TDERR_NotSpecified 20           /* devices/trackdisk.h */

/* source of a disk (FDINFO flags bits 8-11): a file through DOS (C:Floppy), a SCSI disk of 1760
 * blocks, a file in the Floppies drawer of the boot partition (adffile.c: FFS, or the Mac's HFS) */
enum { FD_SRC_NONE, FD_SRC_FILE, FD_SRC_SCSI, FD_SRC_FFS, FD_SRC_HFS };

struct fdrive {
	u8  present;                 /* drive connected: disk.resource reads its ID, strap mounts DFn: */
	u8  inserted;
	u8  wprot;
	u8  motor;                   /* spindle on (latched at the falling edge of /SELn); from here to chng in the save states */
	u8  cyl, side;               /* head position */
	u8  chng;                    /* /CHNG latch: 1 = active (disk removed, not stepped since insertion) */
	u8  modified;                /* image written since insertion */
	u8  kept;                    /* image buffer kept across a ColdReboot: not exec memory */
	u8  src, srcid;
	u8  mfm_dirty;               /* mfm[] written by DMA and not yet decoded (dev_lock was held) */
	s16 mfm_track;               /* track held in mfm[], -1 = none */
	u8  ext;                     /* an extended image, whose tracks are the chips' module's work: FD_BUF_OF; 0: 880 KB */
	u8  words;                   /* ext: the track held has its syncs at whole words */
	u32 bits;                    /* ext: the length of the track held (behind the image, not in mfm[]) */
	u8  *adf;                    /* FD_BUF_SIZE bytes, 0 = no buffer */
	u16 *mfm;                    /* FD_TRACK_WORDS words: the track under the head */
	u32 counter;                 /* change counter (TD_CHANGENUM) */
	u32 place[3];                /* [0] FD_SRC_FFS: file header block; FD_SRC_HFS: the sum of the list behind the image */
	char name[FD_NAME_LEN];
};
extern struct fdrive fd[FD_UNITS];
/* the disk hardware's state (drive.c): in the save states up to dirty_m */
struct fdhw {
	u32 rot_fx;                  /* the place under the head: words, 16.16 */
	u32 rest;                    /* the way the disk has to make up for after a stop at a sync (spin) */
	u32 ptr, left;               /* the DMA: next address, words to go */
	u16 dsklen_prev;
	u8  sel_mask;                /* drives selected now (bit n = DFn) */
	u8  prb_n;                   /* CIA-B's port B as last written, inverted */
	u8  side_line;               /* 1 = upper head */
	u8  hold;                    /* the disk stands behind a sync for one more tick */
	u8  idx;                     /* 0x10: the index passed since the last tick */
	u8  polled;                  /* ticks the disk still waits for the program after a transfer or a read of DSKBYTR */
	u8  settle;                  /* ticks since a step in which no sync is looked for: no track encoded that a seek only passes */
	u8  on, write, waitsync;     /* on: 1 running, 3 and 2 the ticks before its first word */
	u8  lost;                    /* no sync on this track: the disk turns on in real time (spin) */
	u8  late;                    /* ticks its end waited for the program (fd_tick) */
	u8  dirty_m;                 /* units with mfm_dirty set: fd_tick looks at none while it is 0 */
};
extern struct fdhw fd_hw;
extern u8 fd_spare_kept, fd_spare_ext;   /* fd_spare is a kept buffer; its size as fdrive.ext */
extern u8 *fd_spare;              /* a kept buffer no drive uses */

/* mfm.c: AmigaDOS track format (trackdisk mfm.asm; HRM "Disk Subsystem") */
void mfm_encode_track(u16 *out, const u8 *data, int track);     /* FD_TRACK_WORDS words, index at word 0 */
void mfm_unformatted(u16 *out, int track);                       /* track beyond the image */
int  mfm_decode_track(const u16 *mfm, u8 *data, int track, u16 *found);   /* sectors decoded */
u32  mfm_find_sync(const u16 *mfm, u32 pos, u32 n, u16 sync);    /* of the n words from pos: words up to and with the first sync, 0 none */

/* drive.c */
void fd_model_init(int drives);                 /* resident init (trackdisk.c): drive table, MFM buffers */
void fd_insert(int u, u8 *adf, int wprot, int src, int srcid, const char *name, int kept);   /* wprot: bits 8-15 fdrive.ext */
void fd_flush(int u);                            /* a track written and not yet in the image goes there */
u8  *fd_eject(int u, int *kept);                 /* returns the image buffer (caller frees it unless kept) */
void fd_set_track(int u, int track);             /* trackdisk.c: the head follows its accesses */
void fd_invalidate(int u, int track);            /* image sectors of track changed: drop the cached MFM */
int  fd_raw(int u, int track, u16 *b, u32 words, int flags, int write);       /* TD_RAWREAD, TD_RAWWRITE: 0 or an io_Error */
u32  fd_rot_pos(void);
int  fd_keepable(u32 adf);                       /* the buffer can stay across a ColdReboot */                           /* rotation position in words */
void fd_handoff_write(int u);                    /* FDINFO record of unit u from fd[u] */
int  fd_handoff_valid(void);
u32  fd_handoff_flags(int u);
u8  *fd_handoff_buf(int u);
const char *fd_handoff_name(int u);
const u32 *fd_handoff_place(int u);
void fd_set_place(int u, const u32 *place);     /* where the disk's file lies (write-back) */
int  fd_drives_setting(void);                    /* HWINFO[17] bits 20-22: drives 1-4, 0 no setting */
/* hooks from vecs.c / chip.c (weak there) */
u8   fd_tick(u32 via_clocks, int nest);          /* VIA tick, IPL 6 (nest: the level it interrupted, 8 more in a render; -1: vecs.c cia_live): CIA-B ICR flags to raise (FLG) */
void fd_bytr(u32 fa);                           /* DSKBYTR read at fa: its value now (vecs.c vb_poll) */
void fd_dsklen(u16 v);                           /* DSKLEN write (custom_write, IPL 7) */
void fd_prb(u8 out);                             /* CIA-B PRB output lines after a PRB/DDRB write */
u8   fd_pra(void);                               /* CIA-A PRA bits 2-5 of the selected drives */
void fd_reserve(int (*mapped)(u32 lo, u32 hi), void (*res)(u32 lo, u32 hi));   /* add_fast_ram */
u32  fd_lamp(void);                             /* the status overlay: (unit + 1) << 8 | cylinder of a running motor */

/* trackdisk.c: macscsi.device from a task (bootmenu, resident init) */
struct scsireq { u8 port[34]; u16 pad; u8 io[48]; u8 geo[32]; int id; };
int  scsi_open(struct scsireq *r, int id);
void scsi_close(struct scsireq *r);
int  scsi_doio(struct scsireq *r, u16 cmd, u32 data, u32 len, u32 off);
int  fd_insert_from(int u, int (*fill)(u8 *buf, void *arg), void (*name)(const u8 *buf, void *arg, char *out),
                    void *arg, int wp, int src, int srcid);     /* wp: as fd_insert */
#include "fdf.h"                 /* adffile.c: files on the boot partitions before DOS */

/* trackdisk.c */
void fd_notify(int u);                           /* change interrupts of unit u (task context) */
extern volatile u32 fd_dma_c, fd_wdma_c, fd_steps_c;
