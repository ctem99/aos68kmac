/* Floppy drive model and the disk hardware a program sees (cart/floppy/fd.h).
 *
 * Lines (HRM "Disk Subsystem", 8520 port bits; WinUAE disk.cpp for the drive behaviour):
 *  CIA-B PRB (outputs): bit 7 /MTR, 6-3 /SEL3-/SEL0, 2 /SIDE, 1 DIR, 0 /STEP.
 *    The motor state is latched by a drive at the falling edge of its /SELn. A step pulse moves the
 *    heads of the selected drives one cylinder on its rising edge, outward (towards cylinder 0) with
 *    DIR = 1, and resets the /CHNG latch of a drive that holds a disk. /SIDE low = upper head (1).
 *  CIA-A PRA (inputs): bit 5 /RDY, 4 /TK0, 3 /WPRO, 2 /CHNG, active low, driven by the selected
 *    drives only (wired OR of the active levels). With the motor off, /RDY carries the drive ID one
 *    bit per selection (disk.resource readID); a 3.5" DD drive answers all ones (DRT_AMIGA), so /RDY
 *    is low for every bit. With the motor on, /RDY is low while a disk spins. /WPRO is low for a
 *    protected disk and with no disk; /CHNG is low from the removal of a disk until a step pulse
 *    with a disk in the drive.
 *  CIA-B ICR FLG: the index pulse of a selected drive with motor and disk, once a revolution
 *    (200 ms, 300 rpm).
 * Paula disk DMA (HRM "Disk Subsystem": DSKLEN, DSKSYNC, ADKCON, DSKBYTR):
 *  DSKLEN: bit 15 DMAEN, 14 WRITE, 13-0 length in words. DMA starts on the second consecutive write
 *    with DMAEN set; a write with DMAEN clear stops it. It runs while DMACON DMAEN and DSKEN are set.
 *    The first word comes no earlier than a whole tick after the start: a program that clears INTREQ
 *    behind its DSKLEN keeps the DSKBLK.
 *  ADKCON WORDSYNC (bit 10): a read starts after the next DSKSYNC word; the sync word itself is not
 *    stored. Every DSKSYNC word that passes while the motor runs raises INTREQ DSKSYN (bit 12), with
 *    or without DMA; the end of the block raises DSKBLK (bit 1; end_waits). DSKPT advances with the transfer.
 *    FAST, MSBSYNC and the precompensation bits have no effect on these tracks (always 2 us MFM cells).
 *  DSKBYTR: DSKBYT, DMAON, DISKWRITE, WORDEQUAL and the byte under the head, made at the read (fd_bytr).
 * Rotation: one position for all drives, advancing in real time (FD_TRACK_WORDS words per 200 ms).
 * A DMA transfer runs FD_BURST words per regular VIA tick (258 us), about 60 times the speed of a real
 * drive: a full track (7680 words) takes 4 ticks and the start. Trackloaders time out on CPU-speed loops tuned for
 * a 7 MHz 68000 (Laser Squad's boot block: 393216 polls of INTREQR, about 45 ms on a 68040, where a
 * real drive needs about 450 ms for the sync and the track), so real-time DMA would never finish
 * in time on this CPU. A sync search ends within the tick; on a track without the sync the disk turns
 * on in real time. The disk under the head moves on with the transfer, and the index comes when the
 * track wraps, in a transfer as in real time. The transfer is ahead of a drive's time, so the disk stands
 * for 4 ticks behind it: a loader that takes sector by sector finds the next one's sync, not the one after. Writes land in the track's MFM buffer; at the end of the block the track is decoded
 * (mfm.c), and every sector with a correct header and sum goes into the image. */
#include "fd.h"
#include "../../chips/chips.h"

#define FD_BURST 2048                   /* DMA words per VIA tick */
/* rotation in words, 16.16 fixed point: 6250 words per 156672 VIA clocks (783360 Hz x 0.2 s) */
#define ROT_PER_CLOCK 2615u             /* 6250 * 65536 / 156672 = 2614.6 */
#define ROT_END ((u32)FD_TRACK_WORDS << 16)

struct fdrive fd[FD_UNITS];
u8 *fd_spare;
u8 fd_spare_kept, fd_spare_ext;
volatile u32 fd_dma_c, fd_wdma_c, fd_steps_c;

struct fdhw fd_hw;
#define rot_fx      fd_hw.rot_fx
#define rest        fd_hw.rest
#define sel_mask    fd_hw.sel_mask
#define side_line   fd_hw.side_line
#define hold        fd_hw.hold
#define idx         fd_hw.idx
#define polled      fd_hw.polled
#define settle      fd_hw.settle
#define dsklen_prev fd_hw.dsklen_prev
#define dirty_m     fd_hw.dirty_m
#define dma         fd_hw

extern void pra_apply(void);            /* vecs.c: CIA-A PRA input bits from the pins */

/* ---------------- tracks ---------------- */
static int head_track(const struct fdrive *f) { return f->cyl * 2 + f->side; }

/* decode a written track into the image; 0 or, when it is not 11 standard sectors, an io_Error: what an 880 KB image cannot
 * hold is not kept under the head either, so a program that reads its track back sees that it was not written */
static SMALL int commit(struct fdrive *f)
{
	u16 found[FD_SECS];
	int t = f->mfm_track, n;
	if (f->ext) return co ? co->rt_commit(f) : TDERR_NotSpecified;
	f->mfm_dirty = 0;
	dirty_m &= (u8)~(1u << (f - fd));
	if (t < 0 || t >= FD_TRACKS || !f->inserted || !f->adf || f->wprot) return 0;
	n = mfm_decode_track(f->mfm, f->adf + t * FD_TRACK_SIZE, t, found);
	if (n && !f->modified) { f->modified = 1; fd_handoff_write((int)(f - fd)); }   /* kept as modified across a ColdReboot */
	if (n == FD_SECS) return 0;
	logf_("[fd] track \017: \017 of 11 sectors written, the rest refused\n", t, n);
	f->mfm_track = -1;
	return TDERR_NotSpecified;
}
void fd_flush(int u)
{
	if (!fd[u].mfm_dirty) return;
	dev_enter();
	commit(&fd[u]);
	dev_leave();
}

static SMALL u16 *track_of(struct fdrive *f)  /* the MFM of the track under the head */
{
	int t = head_track(f);
	if (!f->mfm) return 0;
	if (rot_fx >= ROT_END) rot_fx = 0;      /* from a longer track of another drive */
	if (f->mfm_track != t) {
		if (f->mfm_dirty) commit(f);
		if (t < FD_TRACKS && f->inserted && f->adf) mfm_encode_track(f->mfm, f->adf + t * FD_TRACK_SIZE, t);
		else mfm_unformatted(f->mfm, t);
		f->mfm_track = (s16)t;
	}
	return f->mfm;
}

void fd_invalidate(int u, int track)
{
	if (fd[u].mfm_track == track && !fd[u].mfm_dirty) fd[u].mfm_track = -1;
}

void fd_set_track(int u, int track)
{
	fd[u].cyl = (u8)(track >> 1);
	fd[u].side = (u8)(track & 1);
}

u32 fd_rot_pos(void) { return rot_fx >> 16; }

/* TD_RAWREAD / TD_RAWWRITE (trackdisk.c), task context. flags: IOTDF_INDEXSYNC (bit 4) starts at
 * the index, IOTDF_WORDSYNC (bit 5) after the next $4489 (devices/trackdisk.h), else where the
 * disk is. */
static u32 raw_start(const u16 *t, int flags)
{
	if (flags & 0x20) return (fd_rot_pos() + mfm_find_sync(t, fd_rot_pos(), FD_TRACK_WORDS, 0x4489)) % FD_TRACK_WORDS;
	if (flags & 0x10) return 0;
	return fd_rot_pos();
}
SMALL int fd_raw(int u, int track, u16 *b, u32 words, int flags, int write)      /* 0 or an io_Error */
{
	struct fdrive *f = &fd[u];
	u16 *t;
	u32 p;
	int e = 0;
	dev_enter();
	fd_set_track(u, track);
	if (f->ext) e = co ? co->rt_raw(f, b, words, flags, write) : TDERR_NotSpecified;
	else if ((t = track_of(f))) {
		p = raw_start(t, write ? flags & 0x10 : flags);
		while (words--) {
			if (write) t[p] = *b++; else *b++ = t[p];
			if (++p == FD_TRACK_WORDS) p = 0;
		}
		rot_fx = p << 16;
		if (write) e = commit(f);
	}
	dev_leave();
	return e;
}

/* the status overlay's floppy field (cart/vecs.c ovl_draw): (unit + 1) << 8 | cylinder of the first drive whose motor
 * runs, 0 for none */
u32 fd_lamp(void)
{
	int u;
	for (u = 0; u < FD_UNITS; u++) if (fd[u].present && fd[u].motor) return (u32)(u + 1) << 8 | fd[u].cyl;
	return 0;
}

/* ---------------- lines ---------------- */
u8 fd_pra(void)
{
	u8 v = 0x3C;
	int u;
	if (!sel_mask) return v;                             /* no drive selected: every line high */
	for (u = 0; u < FD_UNITS; u++) {
		struct fdrive *f = &fd[u];
		if (!f->present || !((sel_mask >> u) & 1)) continue;
		if (!f->motor || f->inserted) v &= (u8)~0x20;     /* /RDY: ID bit (DD: 1) or disk spinning */
		if (f->cyl == 0) v &= (u8)~0x10;                  /* /TK0 */
		if (!f->inserted || f->wprot) v &= (u8)~0x08;     /* /WPRO */
		if (f->chng) v &= (u8)~0x04;                      /* /CHNG */
	}
	return v;
}

void fd_prb(u8 out)
{
	u8 old = (u8)~fd_hw.prb_n, sel = (u8)((~out >> 3) & 15);
	int u;
	fd_hw.prb_n = (u8)~out;
	side_line = !(out & 0x04);
	for (u = 0; u < FD_UNITS; u++) {
		struct fdrive *f = &fd[u];
		if (!f->present || !((sel >> u) & 1)) continue;
		if (!((sel_mask >> u) & 1)) f->motor = !(out & 0x80);   /* falling edge of /SELn: motor latched */
		f->side = side_line;
		if (!(old & 1) && (out & 1)) {                         /* rising edge of /STEP */
			if (out & 0x02) { if (f->cyl) f->cyl--; }
			else if (f->cyl < FD_MAXCYL) f->cyl++;
			if (f->inserted) f->chng = 0;
			fd_steps_c++;
			settle = 8;
		}
	}
	sel_mask = sel;
	dma.lost = 0;                                          /* perhaps another track now */
	pra_apply();
}

/* ---------------- Paula: disk DMA, sync, DSKBYTR ---------------- */
#define DSKSYNC CR(0x07E)

/* the drive whose bits reach Paula: the first selected one with its motor on and a disk (one that can be read: an extended
 * image has no tracks without the chips' module), 0 for none */
static struct fdrive *head(void)
{
	struct fdrive *f = fd;
	u32 m = sel_mask;
	for (; m; m >>= 1, f++) if ((m & 1) && f->present && f->motor && f->inserted && (!f->ext || co)) return f;
	return 0;
}

void fd_dsklen(u16 v)
{
	u16 prev = dsklen_prev;
	dsklen_prev = v;
	if (!(v & 0x8000)) { dma.on = 0; return; }
	if (!(prev & 0x8000)) return;
	dma.write = (v >> 14) & 1;
	dma.left = v & 0x3FFF;
	dma.ptr = CRL(0x020) & chip_mask;
	dma.waitsync = !dma.write && (adkcon & 0x0400);
	dma.lost = dma.late = 0;
	dma.on = 3;
	if (dma.write) fd_wdma_c++; else fd_dma_c++;
#ifdef FD_TRACE
	puts_("[fd] dma "); hex(v, 4); puts_(" ptr "); hex(dma.ptr, 6); puts_(" sel "); hex(sel_mask, 2); puts_(" pos "); hex(fd_rot_pos(), 8);
	puts_(" adk "); hex(adkcon, 4); puts_("\n");
#endif
}

static void dma_run(struct fdrive *f)
{
	u16 *t = f ? track_of(f) : 0, sync = DSKSYNC, w;
	u32 p = fd_rot_pos(), ptr = dma.ptr, left = dma.left, n;
	if (dma.waitsync) {
		if (!t) return;                          /* no disk: never ends */
		if (p && t[p] == sync && t[p - 1] == sync) p--;   /* stands between two of them (spin): the first starts the read, for the next comes a sector later */
		n = mfm_find_sync(t, p, FD_TRACK_WORDS, sync);
		if (!n) { dma.lost = 1; return; }
		if ((p += n) >= FD_TRACK_WORDS) { p -= FD_TRACK_WORDS; idx = 0x10; }
		dma.waitsync = 0;
		intreq |= 0x1000;                        /* DSKSYN */
	}
	if (dma.write && f && f->wprot) t = 0;
	for (n = FD_BURST; n && left; n--, left--) {
		volatile u16 *m = (volatile u16 *)ptr;
		if (dma.write) { w = *m; if (t) t[p] = w; }
		else {
			*m = w = t ? t[p] : 0;
			if (w == sync) intreq |= 0x1000;
		}
		ptr = (ptr + 2) & chip_mask;
		if (++p == FD_TRACK_WORDS) { p = 0; idx = 0x10; }
	}
	rot_fx = p << 16;
	polled = 4;
	dma.left = left;
	CWL(0x020, dma.ptr = ptr);
	if (dma.write && t) { f->mfm_dirty = 1; dirty_m |= (u8)(1u << (f - fd)); }
	if (left) return;
	if (dma.write && t) commit(f);
	dma.on = 0;
	intreq |= 0x0002;                       /* DSKBLK */
	/* a loader runs the code it read: push the data cache, invalidate the instruction cache, as
	 * a real DMA write into memory leaves no stale cache line (tick context: supervisor) */
	__asm__ volatile("cpusha %%bc" ::: "memory");
}

/* The disk turns on by d, in real time. The words that pass are compared with DSKSYNC, DMA or not (HRM: DSKSYN "is
 * independent of the WORDSYNC enable"), except in a write. At a sync the disk stops behind it until the program had a tick
 * of its own (none in a nested tick, perhaps none before the next one) and makes up for it then: a program that starts its
 * DMA on DSKSYN gets the words behind the sync. */
__attribute__((optimize("Os"))) static void spin(struct fdrive *f, u32 d, int nest)
{
	u32 p = fd_rot_pos(), n;
	if (nest || hold) {
		rest += d;
		if (!nest) hold = 0;
		return;
	}
	rot_fx += d + rest;
	rest = 0;
	if (settle) settle--;
	else if (f && !dev_lock && (dma.lost || !(intreq & 0x1000)) && !(dma.on && dma.write) &&
	         (n = mfm_find_sync(track_of(f), p, (rot_fx >> 16) - p, DSKSYNC))) {
		n = (p + n) << 16;
		rest = rot_fx - n;
		rot_fx = n;
		hold = 1;
		intreq |= 0x1000;
		if (dma.lost) dma.lost = dma.waitsync = 0;
	}
	if (rot_fx >= ROT_END) { rot_fx %= ROT_END; idx = 0x10; }
}

/* The end of a transfer, 60 times as fast as a drive's, waits for a tick that interrupts the program itself: not amid a
 * render, nor (for 32 ticks, 8 ms, at most) in a handler of level 3 to 5 or when one of level 3 is about to start. Many a
 * VERTB handler ends with a move of INTREQR to INTREQ, which clears DSKBLK too: a loader that polls for it and starts
 * its next try at the same line of the frame lost it time after time (Aliex, with music in the handler). */
#define END_WAIT 32
static __attribute__((noinline, optimize("Os"))) int end_waits(int nest)
{
	if (nest < 0 || dma.left > FD_BURST) return 0;
	if (nest > 7) return 1;
	if (nest < 3 && !((intena & 0x4000) && (intreq & intena & 0x0070))) return 0;
	return dma.late < END_WAIT && ++dma.late;
}

/* nest: the level that the tick interrupted, 8 or more amid a render; -1: no tick, an access to a CIA register or,
 * at IPL 6 or 7, a custom-page read (vecs.c cia_live). These move the disk a tick's time at once, so only where no tick
 * came for as long, and the next tick, whose clocks count from the tick before, leaves out what they had. */
__attribute__((optimize("Os"))) u8 fd_tick(u32 via_clocks, int nest)
{
	static u32 due, had;                            /* clocks of the reads the disk has not moved by; all since the last tick */
	struct fdrive *f;
	const struct ch_ops *x;
	u32 d = due + via_clocks;
	u8 r;
	int u;
	if (nest < 0) {
		had += via_clocks;
		if (d < 250) { due = d; return 0; }          /* longer than from one regular tick to the next (vecs.c T1_PER) */
	} else {
		d = d > had ? d - had : 0;
		had = 0;
	}
	due = 0;
	f = sel_mask ? head() : 0;
	x = f && f->ext ? co : 0;
	if (dirty_m && !dev_lock && !(dma.on && dma.write)) for (u = 0; u < FD_UNITS; u++) if (fd[u].mfm_dirty) commit(&fd[u]);
	if (dma.on && !dma.lost && (dmacon & 0x0210) == 0x0210) {
		if (dma.on > 1) dma.on = nest > 7 ? 3 : dma.on - 1;
		if (dma.on == 1 && !dev_lock && !end_waits(nest)) { rest = 0; if (x) x->rt_dma(f); else dma_run(f); }
	} else if (polled) { if (nest <= 7) polled--; }
	else if (x) x->rt_spin(f, d, nest > 7);
	else spin(f, d * ROT_PER_CLOCK, nest > 7);
	r = f ? idx : 0;
	idx = 0;
	return r;
}

/* DSKBYTR read at fa (vecs.c vb_poll). A drive's next byte comes after 16 us, the time of one such read here: each read
 * that finds the last byte taken gets the next one, with DSKBYT, and the read after it the same without ("DSKBYT is cleared
 * when the DSKBYTR register is read"); a read of the low byte alone takes the byte announced. The disk turns with these
 * reads, not in real time. No bytes in write mode ("In read mode, data from the disk is placed into this register"); with
 * no disk they are 0. */
SMALL void fd_bytr(u32 fa)
{
	static u16 byt;
	static u8 st;
	struct fdrive *f;
	u16 v = 0;
	if (!(fa & 2)) return;                          /* SERDATR */
	if (st) st = 0;
	else if (!(dsklen_prev & 0x4000)) {
		st = !(fa & 1);
		v = 0x8000;
		byt = 0;
		if (dev_lock || !(f = head())) ;
		else if (f->ext) { if ((byt = co->rt_byte(f)) & 0x1000) ir_show(); }
		else {
			const u16 *t = track_of(f);
			u32 b = rot_fx >> 15;
			u16 w = t[b >> 1];
			byt = (b & 1) ? (u8)w : w >> 8;
			if (!dma.on) {
				if ((b & 1) && w == DSKSYNC) { byt |= 0x1000; intreq |= 0x1000; ir_show(); }
				if (++b == 2 * FD_TRACK_WORDS) { b = 0; idx = 0x10; }
				rot_fx = b << 15;
				rest = 0;
				polled = 4;
			}
		}
	}
	if (dma.on && (dmacon & 0x0210) == 0x0210) v |= 0x4000;
	CW(0x01A) = v | (dsklen_prev & 0x4000) >> 1 | byt;
}

/* ---------------- disks ---------------- */
COLD void fd_insert(int u, u8 *adf, int wprot, int src, int srcid, const char *name, int kept)
{
	struct fdrive *f = &fd[u];
	int i;
	dev_enter();
	ev_put(EVT_DISK, (u32)u << 8 | 1);
	f->adf = adf; f->inserted = 1; f->wprot = (u8)(wprot & 1); f->ext = (u8)(wprot >> 8); f->modified = 0;
	f->src = (u8)src; f->srcid = (u8)srcid; f->kept = (u8)(kept != 0);
	f->mfm_track = -1; f->mfm_dirty = 0; dirty_m &= (u8)~(1u << u);
	f->counter++;
	f->place[0] = f->place[1] = f->place[2] = 0;
	for (i = 0; i < FD_NAME_LEN - 1 && name && name[i]; i++) f->name[i] = name[i];
	f->name[i] = 0;
	dev_leave();
	fd_handoff_write(u);
	pra_apply();
}

COLD u8 *fd_eject(int u, int *kept)
{
	struct fdrive *f = &fd[u];
	u8 *b;
	dev_enter();
	b = f->adf;
	*kept = f->kept;
	f->adf = 0; f->inserted = 0; f->chng = 1; f->modified = 0; f->kept = 0; f->ext = 0;
	ev_put(EVT_DISK, (u32)u << 8);
	f->src = FD_SRC_NONE; f->name[0] = 0;
	f->mfm_track = -1; f->mfm_dirty = 0; dirty_m &= (u8)~(1u << u);
	f->counter++;
	dev_leave();
	fd_handoff_write(u);
	pra_apply();
	return b;
}

/* ---------------- FDINFO: the disks across a ColdReboot ----------------
 * In the handoff page ($F7F000-$F7FFFF: zeroed by the loader at every Mac startup, write-through,
 * kept by ColdReboot; chip.c mmu_enable), at $F7F400: [0] 'FDHO', [1] 1, then 32 longs per unit
 * from [4]: [0] flags (bit 0 disk inserted, bit 1 write protected, bit 2 the buffer at [1] is to be
 * kept, bit 3 modified, bits 8-11 source FD_SRC_*, bits 16-23 SCSI ID, bits 24-31 fdrive.ext), [1] image buffer,
 * [2] ~(flags + buffer + unit + 'FD'), [3] change counter, [4..28] name (100 bytes), [29..31] the
 * place of its file (fdrive.place). C:Floppy takes an extended image from here to save it.
 * A buffer is kept only in Mac RAM that exec gets from add_fast_ram alone (2 MB to $A00000, from
 * 16 MB up): exec rebuilds chip RAM and its $C00000 memory at every cold start, and add_fast_ram
 * (vecs.c) leaves kept buffers out (fd_reserve). A disk whose buffer is not kept comes back from
 * its SCSI source; one read from a file is lost. */
#define FDINFO ((volatile u32 *)0x00F7F400)
#define FDI_MAGIC 0x4644484F           /* 'FDHO' */
#define FDI(u) (FDINFO + 4 + (u) * 32)

/* RAM that only add_fast_ram gives to exec: fast RAM from the end of chip RAM (2 MB or more) to
 * $A00000 and from 16 MB up (memmap.h) */
int fd_keepable(u32 b)
{
	return b >= chip_mask + 2 && (b + FD_BUF_SIZE <= 0x00A00000 || b >= 0x01000000);
}
static u32 fdi_check(int u) { return ~(FDI(u)[0] + FDI(u)[1] + (u32)u + 0x46440000u); }

COLD void fd_handoff_write(int u)
{
	struct fdrive *f = &fd[u];
	volatile u32 *r = FDI(u);
	u32 fl = 0, i;
	if (FDINFO[0] != FDI_MAGIC) {
		for (i = 0; i < 4 + 32 * FD_UNITS; i++) FDINFO[i] = 0;
		FDINFO[0] = FDI_MAGIC; FDINFO[1] = 1;
	}
	if (f->inserted) {
		fl = 1 | (f->wprot ? 2 : 0) | (f->modified ? 8 : 0) | ((u32)f->src << 8) | ((u32)f->srcid << 16) | ((u32)f->ext << 24);
		if (fd_keepable((u32)f->adf)) fl |= 4;
	}
	r[0] = fl; r[1] = (u32)f->adf; r[3] = f->counter;
	for (i = 0; i < 25; i++) {
		const u8 *s = (const u8 *)f->name + 4 * i;
		r[4 + i] = ((u32)s[0] << 24) | ((u32)s[1] << 16) | ((u32)s[2] << 8) | (i == 24 ? 0 : s[3]);
	}
	for (i = 0; i < 3; i++) r[29 + i] = f->place[i];
	r[2] = fdi_check(u);
}

int fd_handoff_valid(void) { return FDINFO[0] == FDI_MAGIC && FDINFO[1] == 1; }
COLD u32 fd_handoff_flags(int u) { return fd_handoff_valid() && FDI(u)[2] == fdi_check(u) ? FDI(u)[0] : 0; }
u8 *fd_handoff_buf(int u) { return (u8 *)FDI(u)[1]; }
const char *fd_handoff_name(int u) { return (const char *)(FDI(u) + 4); }
const u32 *fd_handoff_place(int u) { return (const u32 *)(FDI(u) + 29); }
void fd_set_place(int u, const u32 *place)
{
	int i;
	for (i = 0; i < 3; i++) fd[u].place[i] = place[i];
	fd_handoff_write(u);
}

/* HWINFO[17] bits 20-22: number of drives, 1-4; 0 (no setting): as many as disks are given, at least 2 (bootcfg.h) */
#define HWINFO ((volatile u32 *)0x00F7F000)
int fd_drives_setting(void)
{
	u32 n = HWINFO[0] == 0x414F5348 && HWINFO[1] >= 3 ? (HWINFO[17] >> 20) & 7 : 0;
	return n <= FD_UNITS ? (int)n : 0;
}

/* vecs.c add_fast_ram, resident init at priority 90 (before disk.resource, 70): the drives present
 * (disk.resource reads their IDs at its init; without a setting 2, more where a ColdReboot kept a disk in
 * DF2: or DF3:, and at a cold start tdl_init adds them) and the kept image buffers left out of exec's
 * memory. A record whose buffer is not mapped RAM loses its buffer. */
COLD void fd_reserve(int (*mapped)(u32 lo, u32 hi), void (*res)(u32 lo, u32 hi))
{
	int u, n = fd_drives_setting();
	if (!n) for (n = u = 2; u < FD_UNITS; u++) if (fd_handoff_flags(u) & 1) n = u + 1;
	for (u = 0; u < FD_UNITS; u++) { fd[u].present = u < n; fd[u].chng = 1; fd[u].mfm_track = -1; }
	if (!fd_handoff_valid()) return;
	for (u = 0; u < FD_UNITS; u++) {
		u32 fl = fd_handoff_flags(u), b = (u32)fd_handoff_buf(u), e = b + FD_BUF_OF(fl >> 24);
		if (!(fl & 4)) continue;
		if (u >= n || (b & 3) || !fd_keepable(b) || !mapped(b, e)) {
			puts_("[fd] DF"); dec_((u32)u); puts_(": image at $"); hex(b, 8); puts_(" not in mapped fast RAM\n");
			FDI(u)[0] = fl & ~4u; FDI(u)[2] = fdi_check(u);
			continue;
		}
		res(b, e);
		puts_("[fd] DF"); dec_((u32)u); puts_(": image kept at $"); hex(b, 8); puts_("\n");
	}
}
