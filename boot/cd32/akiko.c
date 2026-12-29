/* The CD32's Akiko at $B80000-$B8003F (docs/cartridge.md "Chip set CD32"): identification, interrupts,
 * chunky to planar, the CD controller with its command, reply and subcode rings and its sector transfer, and the
 * NVRAM's I2C lines. A module of the boot disk (cart/bootmenu/bm_calls.h BMOD_AKIKO), loaded at a start with the chip set
 * AGA on a Mac with a CD-ROM drive, or with the chip set CD32; the cartridge calls it through struct ak_ops (akiko.h).
 *
 * The register model is WinUAE's (akiko.cpp, flashrom.cpp: I2C EEPROM 24C08), checked against Minimig's
 * (rtl/akiko.v, akiko_nvram.v). Its page is invalid while AGA or CD32 is presented; every access faults, and the
 * cartridge sends the faults here from the first one on (ak_first):
 *  - MOVE.B/W/L between a register and a data or address register, an immediate or RAM is carried out here, and the
 *    MOVEs after it that touch Akiko as well (ak_batch): a chunky to planar conversion of sixteen moves is one or two
 *    faults;
 *  - every other instruction runs once on a page that holds the registers' values, traced (arm; cart/chip.c trace_c); what
 *    it wrote is replayed then (ak_traced);
 *  - a write a real 68040 left in the fault frame's write-backs is taken from there (backs).
 * Time is VIA timer 2's (783360 Hz): ak_run, at every access and VIA1 tick, does WinUAE's scan line step every 50
 * clocks, so a program that polls with interrupts off goes on too. The disc is the Mac's CD-ROM drive, read with
 * READ(10) straight on the 53C96 when no task has the bus (cart/scsi.c scsi_tick). A raw sector is made from its
 * 2048 bytes: sync, header (mode 1), data; the EDC and ECC bytes are 0. An audio play is read as data, a sector a
 * tick, and mixed into the Mac's sound (cdda.h), its position the sector heard; or the drive plays (PLAY AUDIO MSF),
 * as the user's choice CD Audio has it, and the position is counted here. A drive that refuses the one gets the
 * other, and one that refuses both plays silence. */
#include "../cart/bootmenu/bm_calls.h"
#include "../cart/floppy/fdf.h"
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef int s32;
#include "../memmap.h"
#include "akiko.h"
#define CDDA_PLAYER
#include "cdda.h"
struct sv_ent { u8 id, flags; u16 bytes; const void *at; };      /* cart/vecs.h */

static const struct bm_calls *c;
#ifdef RELEASE
#define SAY(s) ((void)0)
#define DEC(v) ((void)0)
#else
#define SAY(s) c->puts(s)
#define DEC(v) c->dec(v)
#endif
#define F16(o) (*(volatile u16 *)(frame + (o)))
#define F32(o) (*(volatile u32 *)(frame + (o)))

/* INTREQ, INTENA (akiko.cpp CDINTERRUPT_*) and CONFIG (CDFLAG_*) */
#define I_SUB   0x80000000u
#define I_XMIT  0x40000000u
#define I_RECV  0x20000000u
#define I_RXD   0x10000000u
#define I_TXD   0x08000000u
#define I_PBX   0x04000000u
#define I_OVER  0x02000000u
#define C_SUB   0x80000000u
#define C_TXD   0x40000000u
#define C_RXD   0x20000000u
#define C_PBX   0x08000000u
#define C_EN    0x04000000u
#define NODISK  0xF8                    /* CH_ERR_NODISK */
#define DOOR    1                       /* closed */
#define STEP    50u                     /* VIA clocks of a scan line: 783360 / 15625 */
#define FRAME   10445u                  /* of 1/75 s */
#define TOCS    103                     /* A0, A1, A2 and 99 tracks */

/* everything a save state holds (ak_sv); all of it survives being copied away and back */
static struct st {
	u32 intreq, intena, data, misc, flags;
	u32 in[8], out[8];              /* chunky to planar: written, converted */
	s32 c2r;                        /* next long read, -1: to convert first */
	u32 c2w;
	u32 step, sclk, fclk, qclk;     /* clocks towards the next scan line, sector, frame, subcode */
	s32 off;                        /* first sector of the read command, -1 none */
	u32 cnt, seek, speed;           /* sectors since ENABLE, sector times to wait, 1 or 2 */
	s32 toc, atime;                 /* next lead-in packet (three per entry), cdrom_audiotimeout */
	u32 pbeg, pend, ppos, pclk;     /* audio: first sector, end, now, clocks in it */
	u32 stamp;                      /* counts ak_run; another value than stamp_now: a state was loaded */
	u16 pbx;
	u8  subo, txi, rxi, txc, rxc, txd, rxd, lastrx;
	u8  cmd[32], res[32];
	u8  cl, rl, ro, act, bad;       /* bytes of the command, of the reply, sent of it; command going on; its error */
	u8  init, play, pause, used, led;
	u8  aop;                        /* for the drive's audio: 1 play, 2 stop, 3 pause, 4 on */
	/* the I2C lines and the EEPROM's state (flashrom.cpp bitbang_i2c_interface) */
	u8  dir, scl, sda, ist, ld, lc, dout, buf, est, dev;
	u16 ea;
} s;
static u32 stamp_now;

/* outside the save states: the clock, the disc, the sector read ahead, the NVRAM */
static u16 t2_last;
static u8  media, tocn;                 /* a disc is in the drive; entries of tocb */
static u8  tocb[TOCS][13];
static u32 trk[TOCS], leadout;          /* sector and control of each track (trk: lsn | control << 28) */
static u8  first, last;
static u32 bsize;                       /* the drive's logical block size, 0 not asked */
static u32 idle, looked, busyt;         /* clocks since the program's last CD register, since the disc was asked for, the bus was refused */
static u32 have;                        /* sector in sect, NONE */
static u32 errt;                        /* clocks to wait after a read error */
#define NONE 0xFFFFFFFFu
static u8  sect[2048] __attribute__((aligned(16)));
static u8  tmp[1024] __attribute__((aligned(4)));
static struct cdda cd;                  /* the audio play's sectors; a loaded state's are read again from s.ppos */
#define CD_SECS 16
static u32 cd_ring[CD_SECS * CDDA_RAW / 4];
static u8  ringp, pick, tried, fails;   /* the play goes through cd; its way is to be chosen; bit 0 cd, bit 1 the drive:
                                         * had its turn; reads failed */
static u32 cd_heard, cd_still;          /* cd.heard as last seen, clocks since it changed */
#define NV_BYTES 1024
#define NV_MAGIC 0x414B4E56             /* 'AKNV' */
static u8  nv[NV_BYTES] __attribute__((aligned(4)));
static u8  nv_ch[NV_BYTES / 8];          /* the bytes written before the file was read: kept when it is */
static u8  nv_dirty, nv_state;          /* nv_state: 0 not looked for, 1 kept, 2 no file */
static u32 nv_wait, nv_try;

static u8 bcd(u32 v) { return (u8)((v / 10) << 4 | v % 10); }
static u32 unbcd(u8 v) { return (u32)(v >> 4) * 10 + (v & 15); }
static void msf(u8 *d, u32 lba)         /* of an address with the 150 frames in */
{
	d[0] = bcd(lba / 4500 % 100); d[1] = bcd(lba / 75 % 60); d[2] = bcd(lba % 75);
}
static s32 lsn(const u8 *d) { return (s32)((unbcd(d[0]) * 60 + unbcd(d[1])) * 75 + unbcd(d[2])) - 150; }

/* ---------------- memory the controller writes ---------------- */
/* Akiko's DMA: 24-bit addresses, RAM only; page 0 (write protected, vbr.c) is left out */
static u8 *ram(u32 a, u32 n)
{
	return a >= 0x1000 && c->vecs_ram_addr(a) && c->vecs_ram_addr(a + n - 1) ? (u8 *)a : 0;
}

/* ---------------- chunky to planar ---------------- */
static void c2p(void)
{
	u32 i, r7 = 0, r6 = 0, r5 = 0, r4 = 0, r3 = 0, r2 = 0, r1 = 0, r0 = 0;
	for (i = 0; i < 8; i += 2) {            /* eight pixels: an 8 x 8 bit transpose */
		u32 a = s.in[i], b = s.in[i + 1], t;
		t = (a ^ (a >> 7)) & 0x00AA00AA; a ^= t ^ (t << 7);
		t = (b ^ (b >> 7)) & 0x00AA00AA; b ^= t ^ (t << 7);
		t = (a ^ (a >> 14)) & 0x0000CCCC; a ^= t ^ (t << 14);
		t = (b ^ (b >> 14)) & 0x0000CCCC; b ^= t ^ (t << 14);
		t = (a & 0xF0F0F0F0) | ((b >> 4) & 0x0F0F0F0F);
		b = ((a << 4) & 0xF0F0F0F0) | (b & 0x0F0F0F0F);
		r7 = r7 << 8 | t >> 24; r6 = r6 << 8 | ((t >> 16) & 255); r5 = r5 << 8 | ((t >> 8) & 255); r4 = r4 << 8 | (t & 255);
		r3 = r3 << 8 | b >> 24; r2 = r2 << 8 | ((b >> 16) & 255); r1 = r1 << 8 | ((b >> 8) & 255); r0 = r0 << 8 | (b & 255);
	}
	s.out[0] = r0; s.out[1] = r1; s.out[2] = r2; s.out[3] = r3; s.out[4] = r4; s.out[5] = r5; s.out[6] = r6; s.out[7] = r7;
}

/* ---------------- the NVRAM ---------------- */
enum { STOPPED, SB7, WACK = SB7 + 8, RB7, SACK = RB7 + 8, NACK };
enum { E_DEV, E_WORD, E_DATA };
/* one of the lines set (flashrom.cpp eeprom_i2c_set); the data line's level */
static int i2c_ret(int v) { s.dout = (u8)v; return v & s.ld; }
static int i2c(int clock, int v)
{
	int d = s.ld;
	if (!clock) {
		if (v == s.ld) return i2c_ret(s.dout);
		s.ld = (u8)v;
		if (!s.lc) return i2c_ret(s.dout);
		if (!v) { s.ist = SB7; s.est = E_DEV; }                    /* START, a repeated one too: the device's address (WinUAE's stays) */
		else { s.ist = STOPPED; s.est = E_DEV; }                   /* STOP */
		return i2c_ret(1);
	}
	if (v == s.lc) return i2c_ret(s.dout);
	s.lc = (u8)v;
	if (!v) return i2c_ret(1);
	if (s.ist == STOPPED || s.ist == NACK) return i2c_ret(1);
	if (s.ist < WACK) { s.buf = (u8)(s.buf << 1 | d); s.ist++; return i2c_ret(1); }
	if (s.ist == WACK) {
		if (s.est == E_DEV) {
			s.dev = s.buf;
			if ((s.dev & 0xF0) != 0xA0) { s.ist = STOPPED; return i2c_ret(0); }
			if (s.dev & 1) s.est = E_DATA;
			else { s.est = E_WORD; s.ea = (u16)(((s.dev >> 1) & 3) << 8); }
		} else if (s.est == E_WORD) { s.est = E_DATA; s.ea = (u16)((s.ea & 0x300) | s.buf); }
		else if (!(s.dev & 1)) {
			if (!nv_state) nv_ch[s.ea >> 3] |= (u8)(1 << (s.ea & 7));
			if (nv[s.ea] != s.buf) { nv[s.ea] = s.buf; nv_dirty = 1; nv_wait = 0; }
			s.ea = (u16)((s.ea & ~15) | ((s.ea + 1) & 15));    /* within the page of 16 bytes */
		}
		s.ist = s.dev & 1 ? RB7 : SB7;
		return i2c_ret(0);
	}
	if (s.ist == SACK) { s.ist = d ? NACK : RB7; return i2c_ret(1); }
	if (s.ist == RB7) { s.buf = nv[s.ea]; s.ea = (u16)((s.ea + 1) & (NV_BYTES - 1)); }
	d = s.buf >> 7;
	s.buf = (u8)(s.buf << 1);
	s.ist++;
	return i2c_ret(d);
}
/* its file on the Mac's boot disk (AK_NVNAME; mkimage.py): 'AKNV', 1, 1024, then from the second block the bytes. Read
 * at the first tick that finds the disk free, written a quarter of a second after the last change */
static void nv_file(u32 clk)
{
	u32 loc[2], i;
	const u8 *h;
	if (nv_state == 2 || (nv_state == 1 && !nv_dirty)) return;
	nv_wait += clk;
	if (nv_wait < (nv_state ? 195840u : 7834u)) return;
	nv_wait = 0;
	h = c->fdf_state(AK_NVNAME, loc);
	if (h && fdf_be(h, 0) == NV_MAGIC && fdf_be(h, 1) == 1 && fdf_be(h, 2) == NV_BYTES && loc[1] >= 1 + NV_BYTES / 512) {
		if (nv_state) {
			int e = c->scsi_raw(c->fdf_parts->hfs_id, 1, loc[0] + 1, NV_BYTES / 512, nv, 0);
			if (e == -1) return;
			if (e) { nv_state = 2; SAY("[akiko] NVRAM file not written: not kept\n"); return; }
			nv_dirty = 0;
		} else {
			if (c->scsi_raw(c->fdf_parts->hfs_id, 0, loc[0] + 1, NV_BYTES / 512, tmp, 0)) return;
			nv_dirty = 0;
			for (i = 0; i < NV_BYTES; i++) {
				if (!(nv_ch[i >> 3] & 1 << (i & 7))) nv[i] = tmp[i];
				else if (nv[i] != tmp[i]) nv_dirty = 1;
			}
			SAY("[akiko] NVRAM read from its file\n");
		}
		nv_state = 1;
		return;
	}
	if (++nv_try > 300 && !nv_state) { nv_state = 2; SAY("[akiko] no NVRAM file on the Mac's boot disk: not kept\n"); }
}

/* ---------------- the drive ---------------- */
/* one command: 0 done, 1 not now (the bus is in use), -1 failed. A CHECK CONDITION is cleared with REQUEST SENSE;
 * NOT READY (2) and UNIT ATTENTION (6): *key */
static int cmd(const u8 *cdb, int cl, u8 *buf, u32 len, u32 *act, u8 *key)
{
	u8 st = 0, sn[18];
	static const u8 rs[6] = { 3, 0, 0, 0, 18, 0 };
	u32 a;
	int e;
	*key = 0;
	e = c->scsi_tick(cdb, cl, buf, len, act, &st, busyt > 10 * 783360u);     /* ten seconds refused: its holder is dead */
	if (e == -1) return 1;
	busyt = 0;
	if (e) return -1;
	if (st == 0) return 0;
	if (st == 2) { sn[2] = 0; if (!c->scsi_tick(rs, 6, sn, 18, &a, &st, 0)) *key = sn[2] & 15; }
	return -1;
}
static void toc_entry(u32 *n, u32 ctl, u32 point, u32 lba, int msfv)
{
	u8 *d = tocb[(*n)++];
	u32 i;
	for (i = 0; i < 13; i++) d[i] = 0;
	d[1] = (u8)(ctl << 4 | 1);
	d[3] = point < 100 ? bcd(point) : (u8)point;
	if (msfv) msf(d + 8, lba + 150); else d[8] = bcd(lba);
}
/* the disc: 1 not now. Asks for the media, its block size and its table of contents when it is new */
static int disc(int force)
{
	static const u8 tur[6] = { 0 }, cap[10] = { 0x25 };
	static const u8 rt[10] = { 0x43, 0, 0, 0, 0, 0, 0, sizeof tmp >> 8, sizeof tmp & 255, 0 };
	u32 act, n, k, i;
	u8 key;
	int e, was = media, t;
	for (t = 0; t < 3; t++) {
		e = cmd(tur, 6, 0, 0, &act, &key);
		if (e == 1) return 1;
		if (e == 0) break;
		if (key == 6) force = 1;
	}
	looked = 0;
	media = e == 0;
	if (!media) { tocn = 0; have = NONE; return 0; }
	if (was && !force && tocn) return 0;
	have = NONE; tocn = 0; bsize = 0;
	if ((e = cmd(cap, 10, tmp, 8, &act, &key)) != 0) { media = (u8)(e == 1 ? was : media); return e == 1; }
	bsize = fdf_be(tmp, 1);
	if ((e = cmd(rt, 10, tmp, sizeof tmp, &act, &key)) != 0) return e == 1;
	first = tmp[2]; last = tmp[3];
	n = 3; k = 0;
	for (i = 4; i + 8 <= act && i < fdf_bw(tmp) + 2u; i += 8) {
		u32 ctl = tmp[i + 1] & 15, tr = tmp[i + 2], lba = fdf_bl(tmp + i + 4);
		if (tr == 0xAA) leadout = lba;
		else if (n < TOCS && tr < 100) { trk[k++] = lba | ctl << 28; toc_entry(&n, ctl, tr, lba, 1); }
	}
	if (!k) return 0;
	i = 0;
	toc_entry(&i, trk[0] >> 28, 0xA0, first, 0);
	toc_entry(&i, trk[k - 1] >> 28, 0xA1, last, 0);
	toc_entry(&i, trk[k - 1] >> 28, 0xA2, leadout, 1);
	tocn = (u8)n;
	SAY("[akiko] disc: "); DEC(k); SAY(" track(s), "); DEC(leadout); SAY(" sectors, block size "); DEC(bsize); SAY("\n");
	return 0;
}
/* the track of sector l: its index, or -1 */
static int track(u32 l)
{
	int i, n = tocn - 3;
	if (l >= leadout) return -1;
	for (i = n - 1; i > 0 && (trk[i] & 0x0FFFFFFF) > l; i--) ;
	return i;
}
/* sector l into sect: 0 done, 1 not now, -1 no such data */
static int sector(u32 l)
{
	u8 cdb[10], key;
	u32 m = bsize && bsize < 2048 ? 2048 / bsize : 1, b = l * m, act = 0;
	int e;
	if (have == l) return 0;
	if (!tocn || l >= leadout) return -1;
	have = NONE;
	for (e = 0; e < 10; e++) cdb[e] = 0;
	cdb[0] = 0x28; cdb[2] = (u8)(b >> 24); cdb[3] = (u8)(b >> 16); cdb[4] = (u8)(b >> 8); cdb[5] = (u8)b; cdb[8] = (u8)m;
	if ((e = cmd(cdb, 10, sect, 2048, &act, &key)) != 0) {
		if (e < 0) { errt = 78336; if (key == 2 || key == 6) (void)disc(key == 6); }
		return e;
	}
	if (act != 2048) { errt = 78336; return -1; }
	have = l;
	return 0;
}
/* a play's way: the user's choice first, then the other */
static void way(void)
{
	int drive = CDDA_BY_DRIVE();
	if (tried & (1 << drive)) drive = !drive;
	ringp = !drive;
	pick = 0;
	tried |= (u8)(1 << drive);
	fails = 0;
	if (ringp) {
		cd.ring = cd_ring; cd.mask = CD_SECS - 1; cd.gain = CDDA_FULL;
		cd_heard = cd_still = 0;
		cdda_start(&cd, s.ppos, s.pend > s.ppos ? s.pend - s.ppos : 0);
		cdda_hold(&cd, s.pause);
	}
}
/* the way in use does not go: the one left; neither: the drive's, silent */
static void other(int bit)
{
	cdda_stop(&cd);
	ringp = 0;
	if (!(tried & bit)) { s.aop = 1; pick = 1; }
}
/* the play in cd, at every tick: the next sector read, the position */
static void ring(u32 clk)
{
	u8 cdb[12], key;
	u32 act;
	int e;
	if (cdda_room(&cd, 1) && !errt) {
		cdda_cdb(&cd, cdb, 1);
		e = cmd(cdb, 12, cdda_at(&cd), CDDA_RAW, &act, &key);
		if (!e && act == CDDA_RAW) { cdda_got(&cd, 1); fails = 0; }
		else if (e != 1 && (++fails == 3 || (key == 6 && cd.in))) {
			if (!cd.in) { other(2); return; }                    /* refused */
			cd.total = cd.in;                                    /* unreadable, another disc: what was read, then the end */
			if (key == 6) (void)disc(1);
		} else if (e < 0 && key != 5 && key != 6) errt = 78336;
	}
	if (s.pause || s.play != 2 || cd.heard != cd_heard) { cd_heard = cd.heard; cd_still = 0; }
	else if ((cd_still += clk) > 783360) {                           /* the mixer asks for nothing: no sound chip */
		other(2);
		return;
	}
	if (s.play == 2) {
		s.ppos = cd.start + cd.out;
		if (cd.out == cd.total) { s.ppos = s.pend; s.atime = -1; ringp = 0; cdda_stop(&cd); }
	}
}
/* what a command left to do for the audio play (s.aop); the drive may refuse its part */
static void audio(void)
{
	u8 cdb[10], key;
	u32 act;
	int i;
	if (s.aop == 1 && pick) {
		cdda_stop(&cd);
		way();
	}
	if (ringp) {
		if (s.aop == 2) { cdda_stop(&cd); ringp = 0; }
		else if (s.aop > 2) cdda_hold(&cd, s.aop == 3);
		s.aop = 0;
		return;
	}
	for (i = 0; i < 10; i++) cdb[i] = 0;
	if (s.aop == 1) {
		u8 t[3];
		cdb[0] = 0x47;
		msf(t, s.ppos + 150); for (i = 0; i < 3; i++) cdb[3 + i] = (u8)unbcd(t[i]);
		msf(t, s.pend + 150); for (i = 0; i < 3; i++) cdb[6 + i] = (u8)unbcd(t[i]);
	} else if (s.aop == 2) cdb[0] = 0x4E;
	else { cdb[0] = 0x4B; cdb[8] = s.aop == 4; }
	i = cmd(cdb, 10, 0, 0, &act, &key);
	if (i == 1) return;
	if (i && s.aop == 1) { s.aop = 0; other(1); return; }
	if (s.aop == 1 && s.pause) { s.aop = 3; return; }
	s.aop = 0;
}

/* ---------------- subcode ---------------- */
/* the Q channel's 10 bytes at sector l: control and mode, track, index, time in the track, time on the disc */
static void qcode(u8 *q, u32 l)
{
	int k = track(l);
	u32 i, b = k >= 0 ? trk[k] & 0x0FFFFFFF : leadout;
	for (i = 0; i < 10; i++) q[i] = 0;
	q[0] = (u8)((k >= 0 ? trk[k] >> 28 : 0) << 4 | 1);
	q[1] = k >= 0 ? bcd(first + (u32)k) : 0xAA;
	q[2] = 1;
	msf(q + 3, l >= b ? l - b : 0);
	msf(q + 7, l + 150);
}
/* one frame's subcode into its ring half (akiko.cpp cdrom_run_read, AKIKO_hsync_handler): the Q bits, bit 6 */
static void subcode(u32 l)
{
	u8 q[12], *d;
	u32 i, k, crc = 0;
	s.subo = s.subo >= 128 ? 0 : 128;
	if ((d = ram(s.misc + 0x100 + s.subo, 100))) {
		qcode(q, l);
		for (i = 0; i < 10; i++)
			for (crc ^= (u32)q[i] << 8, k = 0; k < 8; k++) crc = crc & 0x8000 ? (crc << 1 ^ 0x1021) & 0xFFFF : crc << 1;
		crc ^= 0xFFFF;
		q[10] = (u8)(crc >> 8); q[11] = (u8)crc;
		for (i = 0; i < 96; i++) d[i] = q[i >> 3] & (0x80 >> (i & 7)) ? 0x40 : 0;
		d[96] = d[97] = 0xFF; d[98] = d[99] = 0;
	}
	s.subo = (u8)(s.subo + 100);
	s.intreq |= I_SUB;
}

/* ---------------- commands and replies ---------------- */
static void reply(u32 n)
{
	u8 sum = 0xFF;
	u32 i;
	for (i = 0; i < n; i++) sum = (u8)(sum - s.res[i]);
	s.res[n] = sum;
	s.rl = (u8)(n + 1); s.ro = 0;
	s.intreq |= I_RECV;
}
static void reply2(u32 a, u32 b) { s.res[0] = (u8)a; s.res[1] = (u8)b; reply(2); }
static int may_send(void) { return s.init && !s.act && !s.rl; }
static void add_byte(u8 b)
{
	static const signed char len[16] = { 1, 2, 1, 1, 12, 2, 1, 1, 4, 1, 2, -1, -1, -1, -1, -1 };
	int n, i;
	u8 sum = 0;
	s.cmd[s.cl++] = b;
	n = len[s.cmd[0] & 15];
	if (n < 0) { s.bad = 0x80; s.act = 1; return; }                  /* CH_ERR_BADCOMMAND */
	if (s.cl <= n) return;
	for (i = 0; i <= n; i++) sum = (u8)(sum + s.cmd[i]);
	s.bad = sum == 0xFF ? 0 : 0x88;                                   /* CH_ERR_CHECKSUM */
	s.act = 1;
}
static void stop(void) { if (s.play) { s.play = 0; s.aop = 2; } }
static void play(s32 a, s32 e)
{
	int k = track((u32)a);
	/* a data track: the next one, whole (cd_play_audio) */
	if (k >= 0 && (trk[k] >> 28 & 0xC) == 4) {
		if (k + 1 >= tocn - 3) { s.atime = -3; return; }
		if ((u32)a + 150 < (trk[k + 1] & 0x0FFFFFFF)) e = k + 2 < tocn - 3 ? (s32)(trk[k + 2] & 0x0FFFFFFF) : (s32)leadout;
		a = (s32)(trk[k + 1] & 0x0FFFFFFF);
	}
	if (k < 0) { s.atime = -3; return; }
	s.pbeg = s.ppos = (u32)a;
	s.pend = (u32)e < leadout ? (u32)e : leadout;
	s.pclk = 0;
	s.atime = 10;
	s.aop = 1; pick = 1; tried = 0;
}
static void command(void)
{
	static const char fw[18] = "CHINON  O-658-2 24";
	u32 i, op = s.cmd[0], n = 2;
	s.cl = 0;
#ifndef RELEASE
	SAY("[akiko] command"); for (i = 0; i < 12 && (i == 0 || (op & 15) == 4); i++) { SAY(" "); DEC(s.cmd[i] >> 4); SAY("/"); DEC(s.cmd[i] & 15); }
	SAY(s.bad ? " bad\n" : "\n");
#endif
	for (i = 0; i < sizeof s.res; i++) s.res[i] = 0;
	if (s.bad) { reply2((op & 0xF0) | 5, s.bad | DOOR); return; }
	s.res[0] = (u8)op;
	switch (op & 15) {
	case 0: n = 1; break;
	case 1:
		s.atime = 0;
		if (!media) s.res[1] = NODISK | DOOR; else stop();
		s.off = -1;
		break;
	case 2: case 3:
		if ((op & 15) == 2) { s.atime = 0; s.toc = -1; }
		if (!media) { s.res[1] = NODISK | DOOR; break; }
		s.res[1] = (s.play ? 8 : 0) | DOOR;
		i = (op & 15) == 2;
		if (s.pause != i) { s.pause = (u8)i; if (s.play) s.aop = i ? 3 : 4; }
		break;
	case 4: {
		s32 a = lsn(s.cmd + 1), e = lsn(s.cmd + 4);
		stop();
		s.pause = 0;
		s.speed = s.cmd[8] & 0x40 ? 2 : 1;
		if (!media) { s.res[1] = 1; break; }
		if (s.cmd[7] & 0x80) { s.off = a; s.seek = 1; s.sclk = 0; s.res[1] = 2; }
		else if (a < 0) s.toc = 0;                                 /* the lead-in: its table of contents, a packet a frame */
		else { s.toc = -1; s.res[1] = 0x42; s.play = 1; play(a, e); }
		break; }
	case 5:
		s.led = s.cmd[1] & 1;
		if (!(s.cmd[1] & 0x80)) n = 0;
		s.res[1] = s.led;
		break;
	case 6:
		if (s.play == 2) {
			u8 q[10];
			qcode(q, s.ppos);
			/* akiko.cpp cd_qcode: 0, control and mode, track, index, time in the track, 0, time on the disc */
			for (i = 0; i < 10; i++) s.res[3 + i] = q[i];
		}
		n = 15;
		break;
	case 7:
		s.res[1] = DOOR;
		for (i = 0; i < 18; i++) s.res[2 + i] = (u8)fw[i];
		s.init = 2;
		n = 20;
		break;
	default: n = 0;
	}
	if (n) reply(n); else s.intreq |= I_XMIT;
}
static void toc_packet(void)
{
	u32 i, e = (u32)s.toc / 3;
	s.res[0] = 6;
	if (!tocn) { s.res[1] = 0x80 | DOOR; reply(15); s.toc = -1; return; }
	s.res[1] = 0x0A;
	if (e >= tocn) e = 0;
	for (i = 0; i < 13; i++) s.res[2 + i] = tocb[e][i];
	s.res[6] = bcd(99); s.res[7] = bcd(24 + (u32)s.toc / 75); s.res[8] = bcd((u32)s.toc % 75);
	if ((u32)++s.toc / 3 >= tocn) s.toc = -1;
	reply(15);
}
/* a scan line: the reply's DMA, a byte of a command, the command, the packets the controller sends itself (akiko.cpp
 * akiko_internal, akiko_handler). frame: 1/75 s (at speed 2 half of it) has gone by */
static void rings(void)
{
	u8 *p;
	if (s.rl && (s.flags & C_RXD) && s.rxi != s.rxc && !s.rxd) {
		while (s.ro < s.rl) {
			s.lastrx = s.res[s.ro++];
			if ((p = ram(s.misc + s.rxi, 1))) *p = s.lastrx;
			if (++s.rxi == s.rxc) { s.intreq |= I_RXD; break; }
		}
		if (s.ro == s.rl) { s.rl = s.ro = 0; s.intreq = (s.intreq & ~I_RECV) | I_XMIT; }
	}
	if ((s.flags & C_TXD) && !(s.flags & C_EN) && s.txi != s.txc && !s.txd && may_send()) {
		p = ram(s.misc + 0x200 + s.txi, 1);
		add_byte(p ? *p : 0);
		if (++s.txi == s.txc) s.intreq |= I_TXD;
	}
	if (s.act && !--s.act) command();
}
static void line(int frame)
{
	if (s.txd) s.txd--;
	if (s.rxd) s.rxd--;
	rings();
	if (s.rl) return;
	if (!s.init) { s.init = 1; if (media) reply2(0x0A, 1); return; }
	if (s.init < 2) return;
	if (s.init == 3) { s.init = 2; reply2(0x0A, media ? 1 : 0); return; }       /* the disc changed */
	if (s.atime > 1) s.atime--;
	if (s.atime == 1) { s.atime = 0; if (s.play == 1) { s.play = 2; reply2(4, 0x0A | DOOR); } return; }
	if (s.atime == -1) { if (s.play) { s.play = 0; s.atime = -2; } else s.atime = 0; }
	if (s.atime == -2) { s.atime = 0; reply2(4, DOOR); return; }                  /* played to the end */
	if (s.atime == -3) { s.atime = 0; s.play = 0; reply2(4, 0x80 | DOOR); return; }     /* it did not start */
	if (s.toc >= 0 && frame && !s.act) toc_packet();
}
/* the next sector into the highest slot the program gave (akiko.cpp cdrom_run_read); 0: not now */
static int transfer(void)
{
	u32 k = 15, l, i, *d;
	const u32 *q = (const u32 *)sect;
	if ((s.flags & (C_EN | C_PBX)) != (C_EN | C_PBX) || !s.pbx || s.off < 0) return 0;
	if (s.seek) { s.seek--; return 1; }
	l = (u32)s.off + s.cnt;
	if (errt || sector(l)) return 0;
	while (!(s.pbx >> k & 1)) k--;
	if ((d = (u32 *)ram(s.data + k * 4096, 0xC92))) {
		u8 *h = (u8 *)(d + 3);
		d[0] = s.cnt & 31; d[1] = 0xFFFFFFFF; d[2] = 0xFFFFFF00;
		msf(h, l + 150); h[3] = 1;
		for (i = 0; i < 512; i += 4) { d[4 + i] = q[i]; d[5 + i] = q[i + 1]; d[6 + i] = q[i + 2]; d[7 + i] = q[i + 3]; }
		for (i = 2064 / 4; i < 2352 / 4; i++) d[i] = 0;
		for (i = 0xC00 / 4; i < 0xC90 / 4; i++) d[i] = 0;
		*(u16 *)((u8 *)d + 0xC90) = 0;
		__asm__ volatile("nop\n\tcpusha %%bc" ::: "memory");       /* the program may run what it loaded */
	}
	s.pbx &= (u16)~(1u << k);
	s.cnt++;
	s.intreq |= I_PBX;
	if (s.flags & C_SUB) subcode(l);
	return 1;
}
/* the time since the last call: scan lines, sectors, the audio's position, the disc and the NVRAM's file */
static void ak_run(void)
{
	u16 now = c->t2();
	u32 clk = (u16)(t2_last - now), per = FRAME / s.speed, n;
	int frame = 0;
	t2_last = now;
	if (s.stamp != stamp_now) { have = NONE; tocn = 0; media = 0; if (s.used) (void)disc(1); if (s.play) { s.aop = 1; pick = 1; tried = 0; } }   /* a state was loaded */
	stamp_now = ++s.stamp;
	nv_file(clk);
	if (!s.used) return;
	idle += clk; looked += clk; busyt += clk;
	errt = errt > clk ? errt - clk : 0;
	if (s.aop) audio();
	if (ringp) ring(clk);
	else if (s.play == 2 && !s.pause) {
		for (s.pclk += clk; s.pclk >= FRAME; s.pclk -= FRAME) {
			if (++s.ppos >= s.pend) { s.ppos = s.pend; s.atime = -1; s.pclk = 0; break; }
		}
	}
	if ((s.flags & C_SUB) && s.play) {
		if ((s.qclk += clk) >= per) { s.qclk = s.qclk >= 2 * per ? 0 : s.qclk - per; subcode(s.ppos); }
	}
	if ((s.fclk += clk) >= per) { s.fclk = s.fclk >= 2 * per ? 0 : s.fclk - per; frame = 1; }
	if ((s.sclk += clk) >= per) s.sclk = transfer() ? (s.sclk >= 2 * per ? per : s.sclk - per) : per;
	else if ((s.flags & C_EN) && s.pbx && s.off >= 0 && !s.seek && !errt) (void)sector((u32)s.off + s.cnt);   /* read ahead */
	s.step += clk;
	for (n = s.step / STEP, s.step %= STEP, n = n > 400 ? 400 : n; n; n--) { line(frame); frame = 0; }
	/* the disc looked at once a second while a program uses the controller and reads nothing; not once it is
	 * done with it: the system's own look at the drive would miss the change */
	if (looked > 783360 && idle < 5 * 783360u && !(s.flags & C_EN) && !s.play) {
		u8 was = media, wn = tocn;
		if (!disc(0) && (was != media || !wn != !tocn) && s.init == 2) s.init = 3;
	}
}

/* ---------------- registers ---------------- */
/* the byte at offset o (akiko.cpp akiko_bget2); peek: without what reading does */
static u32 rd8(u32 o, int peek)
{
	static const u8 id[4] = { 0xC0, 0xCA, 0xCA, 0xFE };
	u32 sh = 8 * (3 - (o & 3)), v;
	switch (o >> 2) {
	case 0: return id[o];
	case 1: return (u8)(s.intreq >> sh);
	case 2: case 3: return (u8)(s.intena >> sh);
	case 4: case 5: case 6: case 7:
		return (o & 3) == 0 ? s.subo : (o & 3) == 1 ? s.txi : (o & 3) == 2 ? s.rxi : 0;
	case 8: return o < 0x22 ? (u8)(s.pbx >> (sh - 16)) : 0;
	case 9: return (u8)(s.flags >> sh);
	case 10:
		if (o != 0x28) return 0;
		v = !(s.flags & C_RXD) && s.ro < s.rl;
		if (peek) return v ? s.res[s.ro] : s.lastrx;
		if (v) {
			s.lastrx = s.res[s.ro++];
			if (s.ro == s.rl) { s.rl = s.ro = 0; s.intreq = (s.intreq & ~I_RECV) | I_XMIT; }
		} else s.intreq &= ~I_RECV;
		return s.lastrx;
	case 12:
		if (o == 0x32) return s.dir;
		if (o != 0x30) return 0;
		if (peek) return (s.scl ? 0x80 : 0) | (s.dout & s.sda ? 0x40 : 0);
		v = i2c(1, s.scl) ? 0x80 : 0;
		return v | (i2c(0, s.sda) ? 0x40 : 0);
	case 14:
		if (s.c2r < 0) { c2p(); s.c2r = 0; }
		if (!peek) s.c2w = 0;
		return (u8)(s.out[s.c2r] >> sh);
	}
	return 0;
}
static void put(u32 *r, u32 o, u32 v) { u32 sh = 8 * (3 - (o & 3)); *r = (*r & ~(255u << sh)) | v << sh; }
static void wr8(u32 o, u32 v)
{
	u32 t;
	switch (o) {
	case 0x08: case 0x09: case 0x0A: case 0x0B: put(&s.intena, o, v); s.intena &= 0xFF000000; break;
	case 0x10: case 0x11: case 0x12: case 0x13: put(&s.data, o, v); s.data &= 0x00FFF000; break;
	case 0x14: case 0x15: case 0x16: case 0x17: put(&s.misc, o, v); s.misc &= 0x00FFFC00; break;
	case 0x18: s.intreq &= ~I_SUB; break;
	case 0x1D: s.intreq &= ~I_TXD; s.txc = (u8)v; s.txd = 3; break;
	case 0x1F: s.intreq &= ~I_RXD; s.rxc = (u8)v; s.rxd = 3; break;
	case 0x20: case 0x21:
		s.pbx |= (u16)(o & 1 ? v : v << 8);
		if (!(s.flags & C_PBX)) s.pbx = 0;
		s.intreq &= ~I_PBX;
		break;
	case 0x24: case 0x25: case 0x26: case 0x27:
		t = s.flags;
		put(&s.flags, o, v);
		s.flags &= 0xFF800000;
		if (s.flags & ~t & C_EN) { s.cnt = 0; s.intreq &= ~I_OVER; }
		if (!(s.flags & C_PBX)) s.pbx = 0;
		break;
	case 0x28:
		if (s.flags & C_TXD) break;
		s.intreq &= ~I_XMIT;
		if (may_send()) { add_byte((u8)v); if (may_send()) s.intreq |= I_XMIT; }
		break;
	case 0x30:
		s.scl = s.dir & 0x80 ? v >> 7 & 1 : 1;
		(void)i2c(1, s.scl);
		s.sda = s.dir & 0x40 ? v >> 6 & 1 : 1;
		(void)i2c(0, s.sda);
		break;
	case 0x32: s.dir = (u8)v; break;
	case 0x38: case 0x39: case 0x3A: case 0x3B:
		if (o == 0x3B) s.in[s.c2w] = 0;
		put(&s.in[s.c2w], o, v);
		if (o == 0x38) s.c2w = (s.c2w + 1) & 7;
		s.c2r = -1;
		break;
	}
}
/* the time brought up to now before a register of the CD controller; its first use asks the drive for the disc */
static void cd_reg(u32 o)
{
	if (o < 4 || o >= 0x2C) return;
	idle = 0;
	if (!s.used) { if (disc(1)) return; s.used = 1; t2_last = c->t2(); SAY("[akiko] CD controller in use\n"); }
	ak_run();
}
/* make AKLOG=<n>: the first n accesses to the CD controller on the console, equal ones in a row counted */
#ifdef AKLOG
static u32 tr_pc;
static void trace_reg(u32 o, u32 n, u32 v, int w)
{
	static u32 left = AKLOG, lo, lv, same;
	static const char hx[] = "0123456789abcdef";
	char b[48], *p = b;
	int i;
	if (!left) return;
	if (o == lo && v == lv && !w) { same++; return; }
	lo = o; lv = v; left--;
	if (same) { SAY("[akreg] again "); DEC(same); SAY("\n"); same = 0; }
	for (i = 28; i >= 0; i -= 4) *p++ = hx[tr_pc >> i & 15];
	*p++ = ' '; *p++ = w ? 'W' : 'R'; *p++ = (char)('0' + n); *p++ = ' '; *p++ = hx[o >> 4 & 15]; *p++ = hx[o & 15]; *p++ = ' ';
	for (i = 8 * (int)n - 4; i >= 0; i -= 4) *p++ = hx[v >> i & 15];
	*p++ = '\n'; *p = 0;
	SAY("[akreg] "); SAY(b);
}
#define TRACE(o, n, v, w) trace_reg(o, n, v, w)
#else
#define TRACE(o, n, v, w) ((void)0)
#endif
/* n bytes (1, 2, 4) at a, the last byte first (akiko_lget, akiko_lput) */
static u32 rdn(u32 a, u32 n)
{
	u32 o = a & 0x3F, v = 0, i;
	cd_reg(o);
	if (o == 0x38 && n == 4) {
		if (s.c2r < 0) { c2p(); s.c2r = 0; }
		s.c2w = 0; v = s.out[s.c2r]; s.c2r = (s.c2r + 1) & 7;
		return v;
	}
	for (i = 0; i < n; i++) v |= rd8((o + n - 1 - i) & 0x3F, 0) << (8 * i);
	if (o >= 0x38 && o < 0x3C) s.c2r = (s.c2r + 1) & 7;
	else TRACE(o, n, v, 0);
	return v;
}
static void wrn(u32 a, u32 v, u32 n)
{
	u32 o = a & 0x3F, i;
	if (o == 0x38 && n == 4) { s.in[s.c2w] = v; s.c2w = (s.c2w + 1) & 7; s.c2r = -1; return; }
	cd_reg(o);
	for (i = 0; i < n; i++) wr8((o + n - 1 - i) & 0x3F, (v >> (8 * i)) & 255);
	if (o >= 4 && o < 0x2C) rings();
	TRACE(o, n, v, 1);
}

/* ---------------- the program's accesses ---------------- */
#define AKP(a) (((a) & 0xFFFFF000u) == AK_PAGE)
static u32 *const no_reg = 0;
/* the program's register n (0-7 D, 8-14 A) in r as cart.S has it: d2-d7/a2-a6, d0, d1, a0, a1 */
static u32 *reg(u32 *r, u32 n)
{
	static const u8 at[15] = { 11, 12, 0, 1, 2, 3, 4, 5, 13, 14, 6, 7, 8, 9, 10 };
	return n < 15 ? r + at[n] : no_reg;
}
/* the operand mode, n of size z bytes at *pc: 0 not one taken here, 1 the register *a points to, 2 memory at *a, 3 the
 * value *a */
static int ea(u32 *r, u32 mode, u32 n, u32 z, const u16 **pc, u32 *a)
{
	const u16 *p = *pc;
	u32 *x;
	if (mode == 0) { *a = (u32)reg(r, n); return 1; }
	if (mode == 7) {
		if (n == 0) { *a = (u32)(s32)(short)p[0]; *pc = p + 1; return 2; }
		if (n == 1) { *a = (u32)p[0] << 16 | p[1]; *pc = p + 2; return 2; }
		if (n != 4) return 0;
		if (z == 4) { *a = (u32)p[0] << 16 | p[1]; *pc = p + 2; } else { *a = p[0]; *pc = p + 1; }
		return 3;
	}
	if (n == 7 || mode > 5) return 0;
	x = reg(r, 8 + n);
	if (mode == 1) { if (z == 1) return 0; *a = (u32)x; return 1; }
	if (mode == 4) *x -= z;
	*a = *x;
	if (mode == 3) *x += z;
	if (mode == 5) { *a += (u32)(s32)(short)p[0]; *pc = p + 1; }
	return 2;
}
/* the MOVEs at the stacked PC that touch Akiko, up to 32; their number. The frame's PC and condition codes follow */
static int ak_batch(u32 *r, u32 frame)
{
	const u16 *pc = (const u16 *)F32(2);
	u32 k, okpage = 1, sr = F16(0);
	for (k = 0; k < 32; k++) {
		const u16 *p = pc;
		u32 op = *p++, z = op >> 12, src, dst, v, sm, dm, o1 = 0, o2 = 0, *x1, *x2;
		int sk, dk;
		if (z == 0 || z > 3 || ((op >> 6) & 7) == 1) break;        /* not a MOVE; MOVEA */
		z = z == 1 ? 1 : z == 3 ? 2 : 4;
		sm = (op >> 3) & 7; dm = (op >> 6) & 7;
		x1 = sm && sm < 7 ? reg(r, 8 + (op & 7)) : no_reg; x2 = dm && dm < 7 ? reg(r, 8 + ((op >> 9) & 7)) : no_reg;
		if (x1) o1 = *x1;
		if (x2) o2 = *x2;
		sk = ea(r, sm, op & 7, z, &p, &src);
		dk = sk ? ea(r, dm, (op >> 9) & 7, z, &p, &dst) : 0;
		if (dk == 3) dk = 0;
		if (sk == 2 && !AKP(src)) { if ((src & ~0xFFFu) != okpage || (src & 0xFFF) > 0xFFC) sk = ram(src, z) ? 4 : 0; else sk = 4; }
		if (dk == 2 && !AKP(dst)) { if ((dst & ~0xFFFu) != okpage || (dst & 0xFFF) > 0xFFC) dk = ram(dst, z) ? 4 : 0; else dk = 4; }
		if (!sk || !dk || (sk != 2 && dk != 2)) {
			if (x2) *x2 = o2;
			if (x1) *x1 = o1;
			break;
		}
		if (sk == 4 && (src & 0xFFF) <= 0xFFC) okpage = src & ~0xFFFu;
		if (dk == 4 && (dst & 0xFFF) <= 0xFFC) okpage = dst & ~0xFFFu;
		if (sk == 1) v = *(u32 *)src;
		else if (sk == 2) v = rdn(src, z);
		else if (sk == 3) v = src;
		else v = z == 4 ? *(volatile u32 *)src : z == 2 ? *(volatile u16 *)src : *(volatile u8 *)src;
		if (z == 1) v &= 0xFF;
		if (z == 2) v &= 0xFFFF;
		if (dk == 1) {
			u32 *d = (u32 *)dst;
			*d = z == 4 ? v : z == 2 ? (*d & 0xFFFF0000) | v : (*d & 0xFFFFFF00) | v;
		} else if (dk == 2) wrn(dst, v, z);
		else if (z == 4) *(volatile u32 *)dst = v;
		else if (z == 2) *(volatile u16 *)dst = (u16)v;
		else *(volatile u8 *)dst = (u8)v;
		sr = (sr & ~15u) | (v ? 0 : 4) | (v >> (8 * z - 1) & 1 ? 8 : 0);
		pc = p;
	}
	if (!k) return 0;
	F16(0) = (u16)sr;
	F32(2) = (u32)pc;
	F16(0x0C) &= 0x0FFF;                    /* no continuation: RTE goes on at the PC (M68040 UM 8.4.6.7) */
	return 1;
}
/* the instruction that runs on the page's cells: the bytes it writes, [wa, wa + wn) */
static u32 wa, wn;
static void cells(u32 a)
{
	volatile u8 *p = (volatile u8 *)(MM_SCRATCH_PAGE + (a & 0xFC0));
	u32 i;
	for (i = 0; i < 0x40; i++) p[i] = (u8)rd8(i, 1);
}
static u32 bits(u32 m) { u32 n = 0; for (; m; m &= m - 1) n++; return n; }
/* the page let through once, traced (chip.c trace_one; trace_c puts void_old back and calls ak_traced); w: writable */
static void arm(u32 frame, int w)
{
	**c->ak_pte = *c->scratch_phys | (w ? MM_CB : MM_CB | MM_WP);
	*c->void_tr = *c->ak_pte;
	*c->void_old = MM_NEVER;
	__asm__ volatile("nop\n\tpflusha" ::: "memory");
	if (*c->tracing) return;
	*c->trace_ipl = F16(0) & 0xC700;         /* a program's own T1 and T0 too */
	F16(0) = (F16(0) & 0x3FFF) | 0x8700;
	*c->tracing = 1;
}
/* the write-backs of a write that faulted here (M68040 UM 8.4.6; chip.c complete_wbs), the oldest first: Akiko's
 * into its registers, the others by chip.c; WB1's data are aligned as on the bus. 1: the write is done */
static int backs(u32 frame, u32 ssw)
{
	static const u8 so[3] = { 0x12, 0x10, 0x0E }, ao[3] = { 0x28, 0x20, 0x18 }, dofs[3] = { 0x2C, 0x24, 0x1C };
	u32 k, done = 0;
	for (k = 0; k < 3; k++) {
		u32 st = F16(so[k]), a = F32(ao[k]), d = F32(dofs[k]), z = (st >> 5) & 3, n = z ? z : 4, al = 8 * (a & 3);
		if (!(st & 0x80)) continue;
		if ((st & 0x18) == 0x08) return 0;                             /* a MOVE16 line: the instruction again */
		if (k == 0) {
			if (al) d = d << al | d >> (32 - al);
			if (n < 4) d >>= 32 - 8 * n;
		}
		if (!AKP(a)) c->wb(a, d, z, 0x2000);
		else if (!(ssw & 0x1000)) wrn(a, d, n);                        /* a MOVEM (CM) runs again whole */
		F16(so[k]) = (u16)(st & ~0x80u);
		done = 1;
	}
	return done && !(ssw & 0x1200);
}
/* a program at IPL 6-7, where no VIA1 tick comes: Akiko's interrupt in INTREQ and the CIAs' timers as they stand */
static u8 virt;                         /* the takeover begun here */
#define V_LEVEL3 (*(volatile u32 *)0x6C)
static void masked(u32 frame)
{
	if ((F16(0) & 0x0700) < 0x0600) return;
	/* its own vectors in page 0 ($6C no longer in the ROM): it runs on them, as on the CD32, whose VBR is 0 */
	if (!*c->vbr_virt0 && (F16(0) & 0x2000) && c->vbr_virtual(1, F32(2))) { virt = 1; SAY("[akiko] the program's vectors in page 0 used\n"); }
	if (s.intreq & s.intena) *c->intreq |= 0x0008;
	c->cia_live();
}
static int ak_acc(u32 *r, u32 frame)
{
	u16 ssw = F16(0x0C);
	u32 fa = F32(0x14), n = (ssw >> 5) & 3, urp, srp, v, i;
	const u16 *pc = (const u16 *)F32(2);
	int rd = (ssw & 0x0300) == 0x0100;
#ifdef AKLOG
	tr_pc = (u32)pc;
#endif
	if ((F16(6) >> 12) != 7 || !(ssw & 0x0400)) return 0;
	masked(frame);
	n = n == 0 ? 4 : n == 1 ? 1 : n == 2 ? 2 : 16;
	if (!rd && backs(frame, ssw)) {                                    /* a real 68040 */
		if (!(F16(0) & 0xC000)) (void)ak_batch(r, frame);
		return 1;
	}
	__asm__ volatile("movec %%urp, %0\n\tmovec %%srp, %1" : "=d"(urp), "=d"(srp));
	/* not here: traced already (by the program itself, or the instruction faulted elsewhere before), a program's own
	 * user tables (24-bit addressing), a locked access, a MOVEM, writes of earlier instructions pending */
	if (!(F16(0) & 0xC000) && (urp == srp || (F16(0) & 0x2000)) && !(ssw & 0xF200) &&
	    !((F16(0x0E) | F16(0x10) | F16(0x12)) & 0x80) && ak_batch(r, frame)) return 1;
	if (rd) {
		cd_reg(fa & 0x3F);
		cells(fa);
		if (n <= 4) {
			v = rdn(fa, n);
			for (i = 0; i < n; i++) *(volatile u8 *)(MM_SCRATCH_PAGE + ((fa + i) & 0xFFF)) = (u8)(v >> (8 * (n - 1 - i)));
		}
		arm(frame, 0);
		return 1;
	}
	if (!wn) {
		wa = fa; wn = n;
		if ((*pc & 0xFF80) == 0x4880) {                             /* MOVEM to memory: all its registers */
			wn = bits(pc[1]) * (*pc & 0x40 ? 4 : 2);
			if ((*pc & 0x38) == 0x20) wa = fa + (*pc & 0x40 ? 4 : 2) - wn;
		}
		/* a write alone finds the registers as they are; one after a read (OR, BSET) what the read left */
		if (*(volatile u16 *)(MM_SCRATCH_PAGE + 2) != 0xCAFE || !(F16(0) & 0x8000)) cells(fa);
	}
	arm(frame, 1);
	return 1;
}
static void ak_traced(int drop)
{
	u32 a = wa, n = wn;
	wn = 0;
	if (drop) return;
	while (n) {
		u32 k = !(a & 3) && n >= 4 ? 4 : !(a & 1) && n >= 2 ? 2 : 1, v = 0, i;
		for (i = 0; i < k; i++) v = v << 8 | *(volatile u8 *)(MM_SCRATCH_PAGE + ((a + i) & 0xFFF));
		wrn(a, v, k);
		a += k; n -= k;
	}
}
/* The first access to the page. Until then the cartridge's access fault entry has no instruction for Akiko, so a program that
 * uses none pays nothing: the fault goes on to the old vector (cart.S acc_orig), where ak_first stands. On Akiko's page
 * it writes the entry's branch to ak_acc (cart.S ak_hook) and hands the same frame to the entry again; every other fault goes on to
 * the vector it found. IPL 7 (acc_fault), the frame on top of the stack, the registers the program's.
 * Until then the cartridge's ak_acc is 0 too, once the NVRAM's file is read (ak_tick), so that neither a tick nor a traced write calls
 * the module; ak_on sets it again, as before a save state is loaded (cart/sav.c sav_take) */
void ak_first(void);
u32 ak_next __attribute__((used)), ak_entry __attribute__((used));
static u8 seen;                         /* 1: the branch written, 2: and said */
static u8 shown;                        /* the page is Akiko's (ak_on) */
__attribute__((used)) int ak_seen(void)
{
	if (!shown || *c->ak_hook[0] == (u32)c->ak_hook[1]) return 0;     /* the branch stands: ak_acc did not take this one */
	if (!*c->ak_acc) { t2_last = c->t2(); *c->ak_acc = ak_acc; }        /* before acc_fault can call it */
	((void (*)(volatile u32 *, u32))c->ak_hook[5])(c->ak_hook[0], (u32)c->ak_hook[1]);
	__asm__ volatile("nop\n\tcpusha %%bc" ::: "memory");
	if (!seen) seen = 1;
	return 1;
}
__asm__(
"	.text\n	.balign 2\nak_first:\n"
"	movem.l	%d0-%d1/%a0-%a1, -(%sp)\n"
"	move.l	16+0x14(%sp), %d0\n"			/* the fault address (M68040 UM 8.4.6) */
"	sub.l	#0x00B80000, %d0\n"
"	cmp.l	#0x1000, %d0\n"
"	bcc.s	1f\n"
"	jsr	ak_seen\n"
"	tst.l	%d0\n"
"	beq.s	1f\n"
"	movem.l	(%sp)+, %d0-%d1/%a0-%a1\n"
"	move.l	ak_entry, -(%sp)\n"
"	rts\n"
"1:	movem.l	(%sp)+, %d0-%d1/%a0-%a1\n"
"	move.l	ak_next, -(%sp)\n"
"	rts\n"
);
/* the page invalid while the chip set is presented, else one with nothing behind it, as it was */
static void ak_on(int on)
{
	static u32 zero;
	if (!*c->ak_pte) return;
	if (!zero) zero = **c->ak_pte;
	if (on) {
		if (*c->ak_hook[3] != (u32)ak_first) {
			ak_next = *c->ak_hook[3]; ak_entry = (u32)c->ak_hook[4];
			*c->ak_hook[3] = (u32)ak_first;
		}
		*c->ak_acc = ak_acc;
	} else {
		*c->ak_hook[0] = (u32)c->ak_hook[2];
		__asm__ volatile("nop\n\tcpusha %%bc" ::: "memory");
		*c->ak_acc = 0; cdda_stop(&cd); ringp = 0;
	}
	shown = (u8)on;
	**c->ak_pte = on ? MM_NEVER : zero;
	__asm__ volatile("nop\n\tpflusha" ::: "memory");
}
static int ak_tick(void)
{
	if (virt && (!*c->vbr_virt0 || V_LEVEL3 >= 0x00E00000)) { virt = 0; if (*c->vbr_virt0) c->vbr_virtual(0, 0); }   /* the system's again */
	if (seen == 1) { seen = 2; SAY("[akiko] in use\n"); }
	if (s.used || nv_dirty || !nv_state) ak_run();
	else if (!virt && *c->ak_hook[0] != (u32)c->ak_hook[1]) *c->ak_acc = 0;      /* no program uses it: ak_seen sets it */
	else t2_last = c->t2();
	return (s.intreq & s.intena) != 0;
}

static const struct sv_ent ak_sv[2] = { { 0x40, 0, sizeof s, &s } };
static const struct ak_ops ops = { ak_acc, ak_traced, ak_on, ak_tick, ak_sv };
/* loaded: Akiko as after a reset (akiko.cpp akiko_reset) */
__attribute__((section(".text.entry"))) const struct ak_ops *ak_main(const struct bm_calls *calls)
{
	c = calls;
	s.intreq = I_SUB; s.subo = 0xC2; s.speed = 1; s.off = s.toc = s.c2r = -1;
	s.scl = s.sda = s.ld = s.lc = s.dout = 1;
	have = NONE;
	return &ops;
}
