/* aos68kmac: macscsi.device - Amiga exec device for the Macintosh Quadra 53C96 (ESP) SCSI bus.
 *
 * Hardware (no interrupts; block data by blind transfer through the pseudo-DMA port, esp_blind):
 *  - Linux drivers/scsi/mac_esp.c: Quadra ESP registers at $50F10000, one register every 16 bytes;
 *    PIO through the 16-byte FIFO as esp_scsi.c esp_send_pio_cmd():
 *    data in = one byte per Transfer Information command, data out = up to 16 FIFO bytes per TI.
 *  - Register and command values: Linux drivers/scsi/esp_scsi.h. Clock conversion factor and selection
 *    timeout: by the chip's clock, measured at the first set-up (../espclk.h).
 *  - qemu hw/scsi/esp.c (non-DMA): one data-in byte per TI; the last byte may still be in the FIFO
 *    when the status phase starts, so the FIFO is drained after every interrupt in data-in.
 * Selection is "select without ATN" (no IDENTIFY), so targets never disconnect mid-command.
 *
 * Exec side: units 0-6 = SCSI IDs, unit 7 = first CD-ROM drive, units 8-15 = Mac HFS and HFS+ volumes
 * (partition views, see make_pm; writes only inside the volume), units 16-19 = disk image files (a file
 * of a volume on a drive, block for block through its block list: scsi_file_unit, rw_file), units from 100
 * on = partition units (../partunit.h, part_unit: part of a drive as a disk of its own); CMD_READ/CMD_WRITE and TD_READ64/
 * TD_WRITE64 (high part of the byte offset in io_Actual, up to 2 TB) in units of the drive's logical
 * block size, TD_GETGEOMETRY, HD_SCSICMD,
 * TD_CHANGENUM/TD_CHANGESTATE/TD_PROTSTATUS/TD_EJECT, TD_ADDCHANGEINT/
 * TD_REMCHANGEINT, and the usual no-op trackdisk commands. Requests run in the device task, one bus
 * command at a time under a SignalSemaphore. CD-ROM units are never mounted as AmigaDOS volumes.
 * HD_SCSICMD (devices/scsidisk.h, struct SCSICmd) is complete enough for SCSI-direct drivers such as
 * a DaynaPORT SANA-II driver: data direction from scsi_Flags (SCSIF_READ), variable-length transfers
 * (scsi_Actual = what the target sent or took), one attempt only (no retry: a network WRITE must not
 * be sent twice), SCSIF_AUTOSENSE (REQUEST SENSE into scsi_SenseData, scsi_SenseActual), errors
 * HFERR_SelTimeout (no target), HFERR_Phase (bus timeout / phase error), HFERR_BadStatus. Non-block
 * devices (peripheral device type other than 0, 5, 7; e.g. a DaynaPORT, type 3 processor) are probed
 * with INQUIRY + TEST UNIT READY only and are never mounted.
 *
 * Boot: a disk whose block 0 starts with "DOS" (a plain partition image, e.g. a WinUAE HDF) is
 * mounted whole as DHn with MakeDosNode and AddBootNode, the way Kickstart's own scsi.device does
 * for built-in controllers (scsidisk/init.asm, mountstuff.asm): a fake ConfigDev with
 * ERTF_DIAGVALID and a DiagArea (DAC_CONFIGTIME) whose BootPoint calls dos.library's init. */
#include "vecs.h"
#include "../caps.h"
#include "../espclk.h"
#include "../diskcache/diskcache.h"
#include "../partunit.h"

typedef signed char s8;

#define ESP ((volatile u8 *)0x50F10000)
#define ER(r)    (ESP[(r) * 16])
#define EW(r, v) (ESP[(r) * 16] = (u8)(v))
enum { TCLOW = 0, TCMED = 1, FIFO = 2, CMD = 3, STATUS = 4, BUSID = 4, INTR = 5, TIMEO = 5,
       SSTEP = 6, STP = 6, FFLAGS = 7, SOFF = 7, CFG1 = 8, CFACT = 9, CFG2 = 11, CFG3 = 12 };
enum { C_NOP = 0x00, C_FLUSH = 0x01, C_RESET = 0x02, C_TI = 0x10, C_ICCS = 0x11, C_MOK = 0x12,
       C_SEL = 0x41 };
#define I_FDONE 0x08
#define I_BSERV 0x10
#define I_DC    0x20
#define PH_DO 0
#define PH_DI 1
#define PH_CMD 2
#define PH_ST 3
#define PH_MO 6
#define PH_MI 7

/* exec / expansion calls (cart.S lvo_call: regs[] = d0, d1, a0, a1, a2, a3) */
extern u32 lvo_call(u32 base, s32 lvo, u32 *regs);
#define SYSBASE (*(volatile u32 *)4)
static u32 call6(u32 base, s32 lvo, u32 d0, u32 d1, u32 a0, u32 a1, u32 a2, u32 a3)
{
	u32 r[6];
	r[0] = d0; r[1] = d1; r[2] = a0; r[3] = a1; r[4] = a2; r[5] = a3;
	return lvo_call(base, lvo, r);
}
static u32 call(u32 base, s32 lvo, u32 d0, u32 d1, u32 a0, u32 a1, u32 a2)
{
	return call6(base, lvo, d0, d1, a0, a1, a2, 0);
}
#define AllocMem(sz, req)  call(SYSBASE, -198, (sz), (req), 0, 0, 0)
#define ReplyMsg(m)        call(SYSBASE, -378, 0, 0, 0, (u32)(m), 0)
#define ObtainSem(s)       call(SYSBASE, -564, 0, 0, (u32)(s), 0, 0)
#define ReleaseSem(s)      call(SYSBASE, -570, 0, 0, (u32)(s), 0, 0)
#define PutMsg(p, m)       call(SYSBASE, -366, 0, 0, (u32)(p), (u32)(m), 0)
#define GetMsg(p)          call(SYSBASE, -372, 0, 0, (u32)(p), 0, 0)
#define Wait(s)            call(SYSBASE, -318, (s), 0, 0, 0, 0)
#define MEMF_PUBLIC 1
#define MEMF_CLEAR 0x10000

#define B8(a)  (*(volatile u8 *)(a))
#define W16(a) (*(volatile u16 *)(a))
#define L32(a) (*(volatile u32 *)(a))

/* ---------------- 53C96 ---------------- */
static u32 esp_ok;
static struct espclk esp_clk;         /* the chip's clock and the registers set by it (espclk.h) */

static int esp_wait(u8 *st, u8 *ir)
{
	u32 n = 4000000;
	while (n--) {
		u8 s = ER(STATUS);
		if (s & 0x80) { *st = s; (void)ER(SSTEP); *ir = ER(INTR); return 0; }
	}
	return -1;
}

static COLD void esp_init(void)
{
	u8 st, ir;
	espclk_init(ESP, (volatile u8 *)0x50F00000, 0x07, &esp_clk);      /* our ID 7, no parity */
	if (ER(STATUS) & 0x80) esp_wait(&st, &ir);   /* drop anything pending */
	esp_ok = 1;
}

#define E_NOTARGET  -1
#define E_TIMEOUT   -2
#define E_PHASE     -3

/* Blind transfer: the data phase of a block command through the 53C96's pseudo-DMA port, 512 bytes
 * at a time (Linux drivers/scsi/mac_esp.c mac_esp_send_pdma_cmd: Quadra 800 class, MAC_SCSI_QUADRA,
 * port at the chip's base + $100; qemu hw/m68k/q800.c ESP_PDMA): long moves into a long-aligned buffer,
 * as the Quadra 800 ROM's SCSI Manager makes them ($408D1FB6 "move.l (a1),(a2)+", $408D20CA
 * "move.l (a2)+,(a1)", a1 = the chip's base + $100), word moves otherwise (cart.S pdma_in_l, pdma_in_w,
 * pdma_out_l, pdma_out_w). Transfer Information with the DMA bit and the transfer counter set; before each
 * 512-byte block the FIFO shows the target's data (data in: a move's worth, 4 or 2 bytes) or has been
 * emptied (data out), the same wait at every block boundary as the Mac's SCSIRBlind/SCSIWBlind with one
 * scInc per block (macdrv/macdrv.S); inside a block the port's handshake paces the moves.
 * A target that pauses inside a block longer than the port waits makes the move a bus error:
 * cart.S fix_tab resumes after the move loop (chip.c fix_fault, counted in fix_tea_c).
 * The bytes moved are then those before the faulted read (data in: the loop's end address), or what the chip
 * took by its transfer counter once its FIFO has emptied (data out, as Linux mac_esp.c does after its loop);
 * the wait for the FIFO follows as at a block boundary, and the block goes on from there (16 bus errors in a
 * row that move nothing end the transfer as a bus timeout).
 * An interrupt before the counter runs out (phase change, error) ends the blind part: the bytes the chip
 * took or received are counted from the transfer counter and the FIFO, and the command goes on in the
 * polled phase loop. Returns 0 (*st, *ir: the interrupt that ended the transfer; *moved: bytes moved to or
 * from p) or -1 (no interrupt: bus timeout). */
extern u8 *pdma_in_l(u8 *p, u32 n), *pdma_in_w(u8 *p, u32 n);
extern void pdma_out_l(const u8 *p, u32 n), pdma_out_w(const u8 *p, u32 n);
extern u32 fix_tea_c;
#define BLIND_MAX 0x8000u            /* bytes per Transfer Information: the 16-bit transfer counter */
static int esp_wait_fifo(int write, u32 need)
{
	u32 t = 4000000, ff;
	for (;;) {
		if (ER(STATUS) & 0x80) return 1;
		ff = ER(FFLAGS) & 0x1f;
		if (write ? ff == 0 : ff >= need) return 0;
		if (!--t) return -1;
	}
}
static int esp_blind(int write, u8 *p, u32 n, u32 *moved, u8 *st, u8 *ir)
{
	u32 pos = 0, end, tc, ff, k, c, last = ~0u, same = 0;
	int r;
	if (n > BLIND_MAX) n = BLIND_MAX;
	*moved = 0;
	if (!write) EW(CMD, C_FLUSH);
	EW(TCLOW, n); EW(TCMED, n >> 8);
	EW(CMD, C_TI | 0x80);
	while (pos < n) {
		/* long moves for a long-aligned buffer, word moves otherwise and for the rest of a block that a
		 * bus error left at 2 mod 4 (data out: the counter's count) */
		int lm = !((u32)p & 3) && !(pos & 3);
		if ((r = esp_wait_fifo(write, lm ? 4 : 2)) < 0) return -1;
		if (r) goto early;
		end = (pos + 512) & ~511u;
		c = fix_tea_c;
		if (!write) pos = (u32)((lm ? pdma_in_l : pdma_in_w)(p + pos, end - pos) - p);
		else {
			(lm ? pdma_out_l : pdma_out_w)(p + pos, end - pos);
			if (fix_tea_c == c) pos = end;
			else {
				if ((r = esp_wait_fifo(1, 0)) < 0) return -1;   /* a bus error: what the chip took */
				if (r) goto early;
				pos = n - (ER(TCLOW) | ((u32)ER(TCMED) << 8));
				if (pos & 1) return -1;                         /* a byte of a word taken: polled from here on */
			}
		}
		if (fix_tea_c == c) continue;
		if (pos != last) { last = pos; same = 0; }
		else if (++same >= 16) return -1;               /* bus errors with the FIFO ready and nothing moved */
	}
	if (esp_wait(st, ir)) return -1;
	*moved = n;
	return 0;
early:
	if (esp_wait(st, ir)) return -1;
	tc = ER(TCLOW) | ((u32)ER(TCMED) << 8);
	ff = ER(FFLAGS) & 0x1f;
	if (write) {
		k = n - tc;                                  /* bytes pushed into the chip */
		*moved = k > ff ? k - ff : 0;                /* minus those still in the FIFO */
		EW(CMD, C_FLUSH);
	} else {
		k = pos;                                     /* bytes read through the port */
		while (ff-- && k < n) p[k++] = ER(FIFO);     /* the rest of what the chip received */
		*moved = k;
	}
	return 0;
}

/* One command. The data phase follows the target; dir limits what buf is used for:
 * DIR_ANY both ways (block I/O), DIR_IN data-out sends zeros, DIR_OUT data-in is discarded.
 * DIR_BLIND (with any of them; data in the direction dir allows): data of whole 512-byte blocks moves by blind transfer (esp_blind), the
 * rest of it, a phase the target changes to and every other phase polled.
 * DIR_KEPT (with any of them): rw_bus's own command, whose blocks the disk cache looks after itself. Any other command that is not known
 * to leave the medium as it is, and any that ends with CHECK CONDITION (a changed medium, a reset), marks what the cache holds of the
 * drive as stale, at whatever level it is sent.
 * Returns 0 and the SCSI status byte, or E_*. *actual = bytes moved to/from buf. */
#define DIR_ANY 0
#define DIR_IN  1
#define DIR_OUT 2
#define DIR_BLIND 4
#define DIR_KEPT  8
static volatile u8 dc_stale[8];       /* the disk cache (diskcache/diskcache.c): by SCSI ID */
u32 dcache[DC_N];                     /* its switch and counters (diskcache.h) */
/* the commands that change nothing on a medium. SPC, SBC: READ(10), TEST UNIT READY, REQUEST SENSE, READ(6), INQUIRY, MODE SENSE(6),
 * READ CAPACITY, MODE SENSE(10), READ(16), READ(12); MMC: READ SUB-CHANNEL, READ TOC, PLAY AUDIO (10) and MSF, PAUSE/RESUME, READ CD */
static int cdb_keeps(u8 op)
{
	static const u8 keeps[] = { 0x28, 0x00, 0x03, 0x08, 0x12, 0x1A, 0x25, 0x5A, 0x88, 0xA8, 0x42, 0x43, 0x45, 0x47, 0x4B, 0xBE };
	u32 i;
	for (i = 0; i < sizeof keeps; i++) if (op == keeps[i]) return 1;
	return 0;
}
volatile u32 scsi_act;                /* bus commands started << 3 | the last one's target ID (vecs.c ovl_draw) */
volatile u8 esp_on;                   /* a command is on the bus: a restart waits for its end (adb.c adb_tick) or resets the bus (cart.S goaway) */
static int esp_cmd_dir(int id, const u8 *cdb, int clen, u8 *buf, u32 len, u32 *actual, u8 *status, int dir)
{
	u8 st, ir;
	u32 done = 0;
	int i, r = 0, guard = 0, blind = dir & DIR_BLIND;
	esp_on = 1;
	scsi_act = ((scsi_act + 8) & ~7u) | (u32)(id & 7);
	if (!(dir & DIR_KEPT) && !cdb_keeps(cdb[0])) dc_stale[id & 7] = 1;
	dir &= 3;
	*status = 0xff;
	EW(CMD, C_FLUSH);
	EW(BUSID, id & 7);
	EW(TIMEO, esp_clk.to);
	EW(STP, 0); EW(SOFF, 0);
	for (i = 0; i < clen; i++) EW(FIFO, cdb[i]);
	EW(CMD, C_SEL);
	if (esp_wait(&st, &ir)) goto timeout;
	if (ir & I_DC) { r = E_NOTARGET; goto out; }
	for (;;) {
		u8 ph = st & 7;
		if (++guard > 2000000) goto timeout;
		if (ir & I_DC) break;                       /* target let go of the bus */
		if (blind && ((ph == PH_DI && dir != DIR_OUT) || (ph == PH_DO && dir != DIR_IN)) && done < len && len - done >= 512) {
			u32 m;
			if (esp_blind(ph == PH_DO, buf + done, (len - done) & ~511u, &m, &st, &ir)) goto timeout;
			done += m;
			if (!m) blind = 0;                      /* nothing moved: polled from here on */
			continue;
		}
		if (ph == PH_DI) {
			u32 n;
			EW(CMD, C_TI);
			if (esp_wait(&st, &ir)) goto timeout;
			n = ER(FFLAGS) & 0x1f;
			while (n--) { u8 b = ER(FIFO); if (done < len && dir != DIR_OUT) buf[done] = b; done++; }
			continue;
		}
		if (ph == PH_DO) {
			u32 n = 0, left;
			EW(CMD, C_FLUSH);
			while (n < 16 && done + n < len) { EW(FIFO, dir == DIR_IN ? 0 : buf[done + n]); n++; }
			if (!n) EW(FIFO, 0);                    /* target wants more than we have: pad */
			EW(CMD, C_TI);
			if (esp_wait(&st, &ir)) goto timeout;
			left = ER(FFLAGS) & 0x1f;               /* bytes the target did not take */
			done += n > left ? n - left : 0;
			continue;
		}
		if (ph == PH_ST) {
			u32 n;
			n = ER(FFLAGS) & 0x1f;                  /* leftover data-in byte (qemu) */
			while (n--) { u8 b = ER(FIFO); if (done < len && dir != DIR_OUT) buf[done] = b; done++; }
			EW(CMD, C_ICCS);
			if (esp_wait(&st, &ir)) goto timeout;
			n = ER(FFLAGS) & 0x1f;
			if (n >= 1) *status = ER(FIFO);
			if (n >= 2) (void)ER(FIFO);             /* message: COMMAND COMPLETE */
			EW(CMD, C_MOK);
			if (esp_wait(&st, &ir)) goto timeout;
			break;
		}
		if (ph == PH_MI) {
			EW(CMD, C_TI);
			if (esp_wait(&st, &ir)) goto timeout;
			(void)ER(FIFO);
			EW(CMD, C_MOK);
			if (esp_wait(&st, &ir)) goto timeout;
			continue;
		}
		if (ph == PH_MO) {
			EW(CMD, C_FLUSH);
			EW(FIFO, 0x08);                          /* NO OPERATION */
			EW(CMD, C_TI);
			if (esp_wait(&st, &ir)) goto timeout;
			continue;
		}
		goto phase;
	}
	goto out;
timeout:
	r = E_TIMEOUT;
	goto fail;
phase:
	r = E_PHASE;
fail:
	esp_init();
out:
	esp_on = 0;
	if (*status == 2) dc_stale[id & 7] = 1;
	*actual = done > len ? len : done;
	return r;
}

/* ---------------- units ---------------- */
/* Unit numbers: 0-6 = SCSI IDs. Unit 7 (the host adapter's own ID, never a target) = the first CD-ROM
 * drive on the bus (lowest ID with peripheral device type 5), so one DOSDriver entry (CD0: Unit = 7)
 * fits every machine; without a CD-ROM drive unit 7 opens as an empty drive with no medium, so a
 * mounted CD filesystem stays idle instead of failing with a requester.
 * Removable units (INQUIRY RMB bit, or type 5): logical block size from READ CAPACITY (2048 for CD-ROM;
 * other values reported by some drives for CD-ROM, e.g. 2340/2352 or 0 without a disc, count as 2048,
 * as Linux drivers/scsi/sr.c get_sectorsize does); medium state from TEST UNIT READY and the sense
 * data (SPC: key 2 NOT READY + ASC 3A = no medium, key 6 UNIT ATTENTION = medium may have changed /
 * reset), counted in changenum for TD_CHANGENUM like trackdisk.device does for floppies. */
#define NCHGINT 4
struct unit {
	u8 msgport[34];            /* struct Unit: MsgPort, then flags/pad/opencnt */
	u8 flags, pad;
	u16 opencnt;
	u8 present, type, removable, media;
	s8 id;                     /* SCSI ID; -1: no drive behind this unit */
	u8 bshift;                 /* log2(bsize) */
	u16 pad2;
	u32 blocks, bsize;
	u32 start;                 /* first block on the drive (partition units), 0 = whole drive */
	u32 changenum, notified;
	u32 chgint[NCHGINT];       /* pending TD_ADDCHANGEINT requests */
	union {
		struct { u32 hstart, hcount; };   /* Mac partition unit: the Apple_HFS partition shown in its map */
		struct { const u32 *runs; u32 nruns; };   /* file unit: pairs (first block of the file, block on the
		                                   * drive), ascending; pair nruns ends the list with the file's block count */
	};
	u8 macpart, polled, wprot, file;   /* polled: a blind transfer failed on this drive (rw_unit); file: a file unit */
	char vendor[29];
	u8 part;                   /* a partition unit: start and blocks in 512-byte blocks; the rest is its drive's (id) */
};
/* the partition units, in the order in which they were made; none is ever taken away */
struct partu { struct unit u; struct partu *next; u32 num; };
static struct partu *parts;

/* A read window of rw512: logical blocks [lba, lba + n) of u as read at change count chg (n 0: nothing
 * held), filled with fill blocks, last used at tick */
#define WIN_N 2
#define WIN_BYTES 0x10000u
struct win { struct unit *u; u32 lba, n, fill, chg, tick; };

#define NUNITS 16              /* in struct dev: 0-6 = IDs, 7 = no-drive stand-in, 8-15 = Mac partition units */
#define NMACPART 8
#define NFILE 4                /* units 16-19: file units, in memory taken by the first scsi_file_unit (fu) */
struct dev {
	u8 lib[34];                /* struct Library */
	u8 sem[46];                /* struct SignalSemaphore */
	struct unit u[NUNITS];
	u8 port[34];               /* struct MsgPort of the device task */
	u8 task[92];               /* struct Task (exec/tasks.i) */
	u8 tport[34];              /* timer.device reply port (change interrupt polling) */
	u8 treq[40];               /* struct timerequest (devices/timer.h) */
	s8 cdunit;                 /* unit 7 maps to u[cdunit] */
	u8 timer_open, timer_busy, nmac;
	u8 nchg;                   /* pending TD_ADDCHANGEINT requests of all units */
	u8 *win;                   /* memory of the read windows of rw512: WIN_N x wcap bytes, 0 until the first use */
	u32 wcap, wtick;
	struct win w[WIN_N];
};
#define TASK_SIGBIT 16
#define TIMER_SIGBIT 17
#define TASK_STACK 8192
#define CHG_POLL_SECS 2
static struct dev *devb;
static struct unit *fu;        /* the NFILE file units, 0 until one is made (not in struct dev: its size stays) */
static int nfu;                /* file units made */
static const char devname[] = "macscsi.device";
static const char devid[] = "macscsi.device 40.5 (29.12.2026) Quadra 53C96\r\n";

static void set_media(struct unit *u, int m)
{
	if (u->media != m) { u->media = (u8)m; u->changenum++; }
}

/* sense data (fixed format): key byte 2 bits 0-3, ASC byte 12 */
static COLD void note_sense(struct unit *u, const u8 *sense, u32 n)
{
	if (!u->removable || n < 3) return;
	if ((sense[2] & 15) == 6) { u->media = 0; u->changenum++; }             /* UNIT ATTENTION */
	else if ((sense[2] & 15) == 2 && n >= 13 && sense[12] == 0x3A) set_media(u, 0);   /* no medium */
}

/* One command under the semaphore, no retry; dir as for esp_cmd_dir. On CHECK CONDITION (status 2)
 * the sense data is fetched with REQUEST SENSE into sense[0..slen) when sense != 0 (slen 1..255, the
 * one-byte allocation length) and *sact holds its length. */
static int scsi_once(struct unit *u, const u8 *cdb, int clen, u8 *buf, u32 len, u32 *act, u8 *st, u8 *sense, u32 slen, u32 *sact, int dir)
{
	int r;
	*sact = 0;
	if (u->id < 0) { *act = 0; *st = 0xff; return E_NOTARGET; }
	ObtainSem(devb->sem);
	r = esp_cmd_dir(u->id, cdb, clen, buf, len, act, st, dir);
	if (r == 0 && *st == 2 && sense) {
		u8 rs[6] = { 0x03, 0, 0, 0, 0, 0 }, st2;
		u32 i;
		rs[4] = (u8)slen;
		for (i = 0; i < slen; i++) sense[i] = 0;
		if (esp_cmd_dir(u->id, rs, 6, sense, slen, sact, &st2, DIR_IN) || st2) *sact = 0;
	}
	ReleaseSem(devb->sem);
	return r;
}

/* CHECK CONDITION: fetch the sense data (clears UNIT ATTENTION after reset or media change; a media
 * change on a removable unit is counted) and retry, up to 3 times. */
static int do_scsi_ud(struct unit *u, const u8 *cdb, int clen, u8 *buf, u32 len, u32 *act, u8 *stat, int dir)
{
	int r, tries = 0;
	for (;;) {
		u8 sense[18];
		u32 sa;
		r = scsi_once(u, cdb, clen, buf, len, act, stat, sense, 18, &sa, dir);
		if (r || *stat != 2) break;
		note_sense(u, sense, sa);
		if ((sense[2] & 15) == 2 && u->removable) break;  /* NOT READY: no medium, retry is useless */
		if (++tries > 3) break;
	}
	if (r != E_NOTARGET && (r || *stat)) ev_put(EVT_SCSI, (u32)u->id << 24 | (u32)(r & 255) << 16 | (u32)*stat << 8 | cdb[0]);
	return r;
}
static int do_scsi_u(struct unit *u, const u8 *cdb, int clen, u8 *buf, u32 len, u32 *act, u8 *stat)
{
	return do_scsi_ud(u, cdb, clen, buf, len, act, stat, DIR_ANY);
}
static int do_scsi(int id, const u8 *cdb, int clen, u8 *buf, u32 len, u32 *act, u8 *stat)
{
	return do_scsi_u(&devb->u[id], cdb, clen, buf, len, act, stat);
}

static COLD void read_capacity(struct unit *u)
{
	u8 cdb[10], buf[8], st;
	u32 act, i, bs;
	for (i = 0; i < 10; i++) cdb[i] = 0;
	cdb[0] = 0x25;                                     /* READ CAPACITY(10) */
	u->blocks = 0;
	bs = u->type == 5 ? 2048 : 512;
	if (do_scsi_u(u, cdb, 10, buf, 8, &act, &st) == 0 && st == 0 && act == 8) {
		u->blocks = (((u32)buf[0] << 24) | ((u32)buf[1] << 16) | ((u32)buf[2] << 8) | buf[3]) + 1;
		bs = ((u32)buf[4] << 24) | ((u32)buf[5] << 16) | ((u32)buf[6] << 8) | buf[7];
	}
	if (bs != 512 && bs != 1024 && bs != 2048 && bs != 4096) bs = u->type == 5 ? 2048 : 512;
	u->bsize = bs;
	for (u->bshift = 9; (1u << u->bshift) < bs; u->bshift++) ;
}

/* Medium state of a removable unit: TEST UNIT READY until it answers without UNIT ATTENTION. */
static void check_media(struct unit *u)
{
	int tries;
	if (!u->removable) return;
	if (u->id < 0) { u->media = 0; return; }
	for (tries = 0; tries < 4; tries++) {
		u8 cdb[6] = { 0, 0, 0, 0, 0, 0 }, st, sense[18];
		u32 act, sa;
		if (scsi_once(u, cdb, 6, 0, 0, &act, &st, sense, 18, &sa, DIR_ANY)) { set_media(u, 0); return; }
		if (st == 0) {
			if (!u->media) { read_capacity(u); set_media(u, 1); }
			return;
		}
		if (st != 2 || sa < 3) return;                       /* BUSY etc.: state unchanged */
		if ((sense[2] & 15) == 6) { u->media = 0; u->changenum++; continue; }
		if ((sense[2] & 15) == 2 && sa >= 13 && sense[12] == 0x3A) { set_media(u, 0); return; }
		return;                                               /* becoming ready: state unchanged */
	}
}

static void probe(int id)
{
	struct unit *u = &devb->u[id];
	u8 cdb[10], buf[36], st;
	u32 act, i;
	u->id = (s8)id;
	for (i = 0; i < 10; i++) cdb[i] = 0;
	cdb[0] = 0x12; cdb[4] = 36;                       /* INQUIRY */
	if (do_scsi(id, cdb, 6, buf, 36, &act, &st) || st != 0 || act < 5) return;
	u->type = buf[0] & 0x1f;
	u->removable = (buf[1] & 0x80) || u->type == 5;
	for (i = 0; i < 28 && i + 8 < act; i++) u->vendor[i] = (char)((buf[8 + i] >= 32 && buf[8 + i] < 127) ? buf[8 + i] : ' ');
	u->vendor[i] = 0;
	u->present = 1;
	if (u->type != 0 && u->type != 5 && u->type != 7) {
		/* not a block device (DaynaPORT = 3, processor): TEST UNIT READY only, which also takes
		 * a pending UNIT ATTENTION (do_scsi fetches the sense), so the first command of a
		 * SCSI-direct driver is not answered with CHECK CONDITION; no READ CAPACITY, no medium
		 * state, never mounted (bsize 0) */
		u->removable = 0;
		for (i = 0; i < 10; i++) cdb[i] = 0;
		(void)do_scsi(id, cdb, 6, buf, 0, &act, &st);
		return;
	}
	if (u->removable) check_media(u);
	else read_capacity(u);
}

static int rw_unit(struct unit *u, int write, u32 lba, u32 count, u8 *buf, u32 *act);

/* A file unit: blocks [lba, lba + count) of the file, run by run on its drive (binary search for the
 * run of lba, then the runs in order). */
static COLD __attribute__((noinline)) int rw_file(struct unit *u, int write, u32 lba, u32 count, u8 *buf, u32 *act)
{
	const u32 *r = u->runs;
	u32 lo = 0, hi = u->nruns;
	if (count > u->blocks || lba > u->blocks - count) return 26;      /* TDERR_SeekError */
	while (hi - lo > 1) { u32 m = (lo + hi) / 2; if (r[2 * m] <= lba) lo = m; else hi = m; }
	for (r += 2 * lo; count; r += 2) {
		u32 n = r[2] - lba;
		int e;
		if (n > count) n = count;
		if ((e = rw_unit(&devb->u[u->id], write, u->start + r[1] + (lba - r[0]), n, buf, act)) != 0) return e;
		lba += n; count -= n; buf += n << 9;
	}
	return 0;
}

static struct partu *part_of(u32 num)
{
	struct partu *p = parts;
	while (p && p->num != num) p = p->next;
	return p;
}

/* The unit of blocks [start, start + count) of drive id (512-byte blocks): one that is there, or a new one; its
 * number, or -1. Called by scsi_init and then by the device task alone (PU_MAKE). */
static COLD int part_unit(int id, u32 start, u32 count)
{
	struct partu *p, **at = &parts;
	u32 num = PU_FIRST + (u32)id, mask, all;
	const struct unit *d = &devb->u[id];
	if (!d->present || !d->bsize || !count) return -1;
	mask = (1u << (d->bshift - 9)) - 1;                        /* whole blocks of the drive, all on it */
	all = d->blocks << (d->bshift - 9);
	if ((start | count) & mask || (all && (count > all || start > all - count))) return -1;
	for (; (p = *at); at = &p->next) if (p->u.id == id) {
		if (p->u.start == start && p->u.blocks == count) return (int)p->num;
		num = p->num + PU_FIRST;
	}
	if (!(p = (struct partu *)AllocMem(sizeof *p, MEMF_PUBLIC | MEMF_CLEAR))) return -1;
	p->u.id = (s8)id; p->u.start = start; p->u.blocks = count; p->u.bsize = 512; p->u.bshift = 9; p->u.media = 1;
	p->u.part = 1; p->u.present = 1; p->num = num;
	*at = p;
	return (int)num;
}

/* Unit 16 + k for a file on drive id, or on partition unit id (512-byte blocks): runs as in struct unit, kept by the caller for as
 * long as the system runs; the unit number, or -1 (no free unit, no such drive, no memory). The file
 * units' memory is taken at the first call (a system without image files keeps it free). */
COLD int scsi_file_unit(int id, const u32 *runs, u32 nruns, u32 blocks, int wprot)
{
	struct unit *p;
	struct partu *on = part_of((u32)id);
	if (on) id = on->u.id;
	if ((unsigned)id > 6 || !devb->u[id].present || devb->u[id].bsize != 512 || nfu == NFILE) return -1;
	if (!fu && !(fu = (struct unit *)AllocMem(NFILE * sizeof(struct unit), MEMF_PUBLIC | MEMF_CLEAR))) return -1;
	p = &fu[nfu];
	p->id = (s8)id; p->bsize = 512; p->bshift = 9; p->media = 1; p->blocks = blocks; p->wprot = (u8)wprot;
	p->start = on ? on->u.start : 0;
	p->runs = runs; p->nruns = nruns; p->file = 1; p->present = 1;
	return NUNITS + nfu++;
}

/* count blocks of u's drive from its block lba on, by commands of up to 128 blocks */
static int rw_bus(void *unit, int write, u32 lba, u32 count, u8 *buf, u32 *act)
{
	struct unit *u = unit;
	u32 done = 0, bs = u->bsize;
	while (done < count) {
		u32 n = count - done, a = 0, l = lba + done;
		u8 cdb[10], st;
		int r;
		if (n > 128) n = 128;
		cdb[0] = write ? 0x2A : 0x28; cdb[1] = 0;
		cdb[2] = (u8)(l >> 24); cdb[3] = (u8)(l >> 16); cdb[4] = (u8)(l >> 8); cdb[5] = (u8)l;
		cdb[6] = 0; cdb[7] = (u8)(n >> 8); cdb[8] = (u8)n; cdb[9] = 0;
		/* blind transfer of the blocks (esp_blind); a command that fails with it is sent again polled,
		 * and the drive stays polled, as macdrv does with SCSIRBlind/SCSIWBlind */
		r = do_scsi_ud(u, cdb, 10, buf + done * bs, n * bs, &a, &st, u->polled ? DIR_ANY | DIR_KEPT : DIR_ANY | DIR_BLIND | DIR_KEPT);
		if (!u->polled && (r == E_TIMEOUT || r == E_PHASE || (r == 0 && st == 0 && a != n * bs))) {
			u->polled = 1;
			logf_("[scsi] id \001: blind transfer failed, polled from now on\n", u->id);
			a = 0;
			r = do_scsi_ud(u, cdb, 10, buf + done * bs, n * bs, &a, &st, DIR_ANY | DIR_KEPT);
		}
		*act += a;
		if (r == E_NOTARGET) return u->removable ? 29 /* TDERR_DiskChanged */ : -1 /* IOERR_OPENFAIL */;
		if (r || st != 0) return (u->removable && !u->media) ? 29 : 45 /* HFERR_BadStatus */;
		done += n;
	}
	return 0;
}
/* The disk cache (diskcache/diskcache.c, loaded by bm_stub.c dv_stub_init), 0 without it. Every read and write of the device task comes
 * through here with the drive's own block numbers. A drive with a removable medium is asked for it once a second before the cache may
 * answer: after a change TEST UNIT READY ends with CHECK CONDITION. */
dc_rw_t dc_rw;
const struct dc_cart dc_cart = { rw_bus, dc_stale, dcache };
static int rw_unit(struct unit *u, int write, u32 lba, u32 count, u8 *buf, u32 *act)
{
	extern volatile u32 frames_c;         /* vecs.c: 50 Hz */
	static u32 seen[8];
	struct unit *d;
	if (u->file) return rw_file(u, write, lba, count, buf, act);
	if (!dc_rw || u->id < 0) return rw_bus(u, write, u->start + lba, count, buf, act);
	d = &devb->u[(int)u->id];
	if (d->removable && frames_c - seen[(int)u->id] >= 50) { seen[(int)u->id] = frames_c; check_media(d); }
	return dc_rw(u, (u32)u->id, write, u->start + lba, count, buf, act, u->bshift, d->blocks);
}
static int rw_blocks(int id, int write, u32 lba, u32 count, u8 *buf, u32 *act)
{
	return rw_unit(&devb->u[id], write, lba, count, buf, act);
}

/* 512-byte blocks on a drive with larger logical blocks (CD-ROM 2048, magneto-optical 1024/2048/4096).
 * AmigaDOS partitions on such a drive (the install CD) have 512-byte blocks in their DosEnvec. The
 * FastFileSystem of Kickstart 3.1 reads them mostly a block at a time and in runs of up to 72 blocks (the
 * data blocks one file header or extension block lists), which start at any 512-byte block
 * (docs/devices.md "512-byte blocks on drives with larger blocks": the requests and commands of an install).
 * Reads go through WIN_N windows of up to WIN_BYTES. A part of a logical block that no window holds fills
 * a window from that logical block on, in one command, and the 512-byte blocks are copied out of it. The
 * fill is one logical block (or what the request needs, up to the window) where no window ends, and twice
 * the last fill where one does, so the windows follow the places read in order (a file's data, the headers
 * of a directory) with fills up to WIN_BYTES and take little from a place read once. The window used
 * longest ago is filled. Whole logical blocks that no window holds go straight into buf; the ones that
 * follow a part served from a window fill it again unless they are as many as a window holds.
 * A window holds what one unit showed at one change count: a write to the unit, an HD_SCSICMD and a medium
 * change drop it. A fill that fails (the unreadable run-out blocks at the end of a recorded track) is read
 * again with the blocks the request needs only.
 * Writes: whole logical blocks straight from buf, the parts of a logical block read into the first
 * window's memory, changed and written back. *act counts the bytes of buf moved. */
typedef u32 __attribute__((may_alias)) u32a;

/* n 512-byte blocks by long moves; a 68040 takes a long at any address */
static void copy512(u8 *d, const u8 *s, u32 n)
{
	u32a *dl = (u32a *)d;
	const u32a *sl = (const u32a *)s;
	for (n <<= 4; n; n--) {
		dl[0] = sl[0]; dl[1] = sl[1]; dl[2] = sl[2]; dl[3] = sl[3];
		dl[4] = sl[4]; dl[5] = sl[5]; dl[6] = sl[6]; dl[7] = sl[7];
		dl += 8; sl += 8;
	}
}

/* the windows' memory, taken at the first use: WIN_BYTES each, or one logical block each (4096 bytes at
 * most) when that much is not free */
static int win_mem(void)
{
	if (devb->win) return 1;
	devb->wcap = WIN_BYTES;
	if (!(devb->win = (u8 *)AllocMem(WIN_N * devb->wcap, MEMF_PUBLIC))) {
		devb->wcap = 4096;
		devb->win = (u8 *)AllocMem(WIN_N * devb->wcap, MEMF_PUBLIC);
	}
	return devb->win != 0;
}

static void win_drop(struct unit *u)
{
	int k;
	for (k = 0; k < WIN_N; k++) if (devb->w[k].u == u) devb->w[k].n = 0;
}

static int rw512(struct unit *u, int write, u32 lba, u32 count, u8 *buf, u32 *act)
{
	u32 s = u->bshift - 9, mask = (1u << s) - 1, used = 0;
	int r, k;
	if (!s) return rw_unit(u, write, lba, count, buf, act);
	if (write) win_drop(u);
	while (count) {
		u32 off = lba & mask, lb = lba >> s, a = 0, n, need;
		struct win *w = 0, *v = &devb->w[0], *e = 0;
		/* w: the window that holds lb; e: one that ends at lb; v: the one to fill, e or the one used longest ago */
		for (k = 0; k < WIN_N && !write; k++) {
			struct win *x = &devb->w[k];
			if (x->n && x->chg != x->u->changenum) x->n = 0;
			if (!x->n) x->tick = 0;
			else if (x->u == u) {
				if (lb - x->lba < x->n) { w = x; break; }
				if (x->lba + x->n == lb) e = x;
			}
			if (x->tick < v->tick) v = x;
		}
		if (e) v = e;
		if (w) {
			u32 m = ((w->lba + w->n - lb) << s) - off;
			if (m > count) m = count;
			copy512(buf, devb->win + (u32)(w - devb->w) * devb->wcap + ((lb - w->lba) << u->bshift) + (off << 9), m);
			w->tick = ++devb->wtick;
			*act += m << 9;
			lba += m; count -= m; buf += m << 9;
			used = 1;
			continue;
		}
		n = count >> s;
		if (!off && n && (write || !used || n >= (devb->wcap >> u->bshift))) {   /* wcap: set once a window was used */
			r = rw_unit(u, write, lb, n, buf, act);
			if (r) return r;
			n <<= s;
			lba += n; count -= n; buf += n << 9;
			continue;
		}
		if (!win_mem()) return 45 /* HFERR_BadStatus */;
		if (write) {
			u32 m = mask + 1 - off;
			if (m > count) m = count;
			devb->w[0].n = 0;
			if ((r = rw_unit(u, 0, lb, 1, devb->win, &a)) != 0) return r;
			copy512(devb->win + (off << 9), buf, m);
			if ((r = rw_unit(u, 1, lb, 1, devb->win, &a)) != 0) return r;
			*act += m << 9;
			lba += m; count -= m; buf += m << 9;
			continue;
		}
		/* fill v from lb: twice its last fill when it ends at lb, else one logical block; the blocks the
		 * request needs at least; up to the window's size and to the end of the medium */
		need = (off + count + mask) >> s;
		n = e ? e->fill << 1 : 1;
		if (n < need) n = need;
		if (n > (devb->wcap >> u->bshift)) n = devb->wcap >> u->bshift;
		if (u->blocks && lb < u->blocks && n > u->blocks - lb) n = u->blocks - lb;
		v->n = 0;
		r = rw_unit(u, 0, lb, n, devb->win + (u32)(v - devb->w) * devb->wcap, &a);
		if (r) {
			if (need >= n) return r;
			n = need; a = 0;
			if ((r = rw_unit(u, 0, lb, n, devb->win + (u32)(v - devb->w) * devb->wcap, &a)) != 0) return r;
		}
		v->u = u; v->lba = lb; v->n = v->fill = n; v->chg = u->changenum; v->tick = ++devb->wtick;
	}
	return 0;
}

/* ---------------- exec device entry points (called from cart.S stubs) ---------------- */
#define IO_UNIT(io)    L32((io) + 24)
#define IO_COMMAND(io) W16((io) + 28)
#define IO_FLAGS(io)   B8((io) + 30)
#define IO_ERROR(io)   B8((io) + 31)
#define IO_ACTUAL(io)  L32((io) + 32)
#define IO_LENGTH(io)  L32((io) + 36)
#define IO_DATA(io)    L32((io) + 40)
#define IO_OFFSET(io)  L32((io) + 44)
#define Forbid()       call(SYSBASE, -132, 0, 0, 0, 0, 0)
#define Permit()       call(SYSBASE, -138, 0, 0, 0, 0, 0)
#define Cause(i)       call(SYSBASE, -180, 0, 0, 0, (u32)(i), 0)

static struct unit *unit_for(u32 unit)
{
	if (unit < 7) return devb->u[unit].present ? &devb->u[unit] : 0;
	if (unit == 7) return &devb->u[(int)devb->cdunit];
	if (unit < 8 + NMACPART) return unit - 8 < devb->nmac ? &devb->u[unit] : &devb->u[7];
	if (unit < NUNITS + (u32)nfu) return &fu[unit - NUNITS];
	{ struct partu *p = part_of(unit); return p ? &p->u : 0; }
}
/* unit k of the device's units and the file units made (0 past them), for walks over all units */
static struct unit *unit_k(int k)
{
	return k < NUNITS ? &devb->u[k] : k < NUNITS + nfu ? &fu[k - NUNITS] : 0;
}

/* Partition map view (Inside Macintosh: Devices, "Partition Map Entry"): HFS filesystem handlers find
 * the volume through the map (CDVDFS 1.10 hfs.c HFS_Find_Master_Directory_Block: entry at block 1,
 * first "Apple_HFS" entry, master directory block 'BD' at its start + 2). A Mac partition unit shows its
 * drive with block 1 replaced by a one-entry map for its partition, so every Apple_HFS partition (not
 * only the first one of a disk) and a bare HFS volume (no map) can be mounted. On a CD-ROM without a
 * map whose block 2 holds an HFS master directory block (a bare HFS disc) block 1 is replaced the same
 * way. Fields: pmSig 0, pmMapBlkCnt 4, pmPyPartStart 8, pmPartBlkCnt 12, pmPartName 16, pmParType 48,
 * pmDataCnt 84, pmPartStatus 88 (valid, allocated, in use, readable). */
static COLD void make_pm(u8 *p, u32 start, u32 count)
{
	static const char type[] = "Apple_HFS", name[] = "MacHFS";
	u32 i;
	for (i = 0; i < 512; i++) p[i] = 0;
	p[0] = 'P'; p[1] = 'M';
	p[7] = 1;
	for (i = 0; i < 4; i++) { p[8 + i] = (u8)(start >> (24 - 8 * i)); p[12 + i] = (u8)(count >> (24 - 8 * i)); p[84 + i] = p[12 + i]; }
	for (i = 0; name[i]; i++) p[16 + i] = (u8)name[i];
	for (i = 0; type[i]; i++) p[48 + i] = (u8)type[i];
	p[91] = 0x37;
}

static SMALL void patch_map(struct unit *u, u32 off, u32 len, u8 *buf)
{
	u8 *p, *q;
	if (off > 512 || off + len < 1024) return;                /* block 1 is not in the read */
	p = buf + (512 - off);
	if (u->macpart) { make_pm(p, u->hstart, u->hcount); return; }
	if (off + len < 1026) return;                             /* a bare HFS disc is known by block 2 */
	q = buf + (1024 - off);
	if (u->type == 5 && !(p[0] == 'P' && p[1] == 'M') && q[0] == 'B' && q[1] == 'D')
		make_pm(p, 0, u->blocks << (u->bshift - 9));
}

COLD void dev_open_c(u32 base, u32 io, u32 unit, u32 flags)
{
	struct unit *u = unit_for(unit);
	(void)flags;
#ifdef SCSI_TRACE
	logf_("[scsi] open unit \002\n", unit);
#endif
	if (!u) { IO_ERROR(io) = (u8)-1; L32(io + 20) = 0; return; }
	IO_UNIT(io) = (u32)u;
	L32(io + 20) = base;                             /* io_Device */
	IO_ERROR(io) = 0;
	u->opencnt++;
	W16(base + 32) = (u16)(W16(base + 32) + 1);      /* lib_OpenCnt */
	B8(base + 14) &= (u8)~8;                          /* clear LIBF_DELEXP */
}

COLD u32 dev_close_c(u32 base, u32 io)
{
	struct unit *u = (struct unit *)IO_UNIT(io);
	if (u) u->opencnt--;
	IO_UNIT(io) = (u32)-1; L32(io + 20) = (u32)-1;
	W16(base + 32) = (u16)(W16(base + 32) - 1);
	return 0;
}

/* Every request runs in the device task (own 8 KB stack): BeginIO is called on the caller's stack,
 * and a filesystem handler gets only dn_StackSize = 600 bytes from MakeDosNode (expansion/disks.asm).
 * Kickstart's scsi.device works the same way (scsidisk/iotask.asm). */
static void perform(u32 io);

void dev_beginio_c(u32 base, u32 io)
{
	(void)base;
	B8(io + 8) = 5;                                   /* NT_MESSAGE */
	IO_FLAGS(io) &= (u8)~1;                           /* not quick: replied by the task */
	PutMsg(devb->port, io);
}

/* AbortIO: only pending TD_ADDCHANGEINT requests wait in the device; they are replied with
 * IOERR_ABORTED. Everything else completes in the device task without waiting. */
COLD u32 dev_abortio_c(u32 base, u32 io)
{
	struct unit *u;
	int k, j;
	(void)base;
	Forbid();
	for (k = 0; (u = unit_k(k)); k++) for (j = 0; j < NCHGINT; j++)
		if (u->chgint[j] == io) {
			u->chgint[j] = 0;
			devb->nchg--;
			IO_ERROR(io) = (u8)-2;
			Permit();
			ReplyMsg(io);
			return 0;
		}
	Permit();
	return 0;
}

#define OpenDevice(n, un, req, fl) call(SYSBASE, -444, (un), (fl), (u32)(n), (u32)(req), 0)
#define SendIO(req)                call(SYSBASE, -462, 0, 0, 0, (u32)(req), 0)


/* Change interrupts: every CHG_POLL_SECS while any TD_ADDCHANGEINT request is pending, the medium of
 * its unit is checked, and each interrupt of a unit whose change count moved is Cause()d. */
static COLD void poll_changes(void)
{
	int k, j;
	struct unit *u;
	for (k = 0; (u = unit_k(k)); k++) {
		u32 ints[NCHGINT];
		int n = 0;
		for (j = 0; j < NCHGINT; j++) if (u->chgint[j]) n++;
		if (!n) continue;
		check_media(u);
		if (u->changenum == u->notified) continue;
		u->notified = u->changenum;
		Forbid();
		for (j = 0; j < NCHGINT; j++) ints[j] = u->chgint[j] ? IO_DATA(u->chgint[j]) : 0;
		Permit();
		for (j = 0; j < NCHGINT; j++) if (ints[j]) Cause(ints[j]);
	}
}

void scsi_task(void)
{
	u32 tr = (u32)devb->treq;
	if (!devb->timer_open)
		devb->timer_open = OpenDevice("timer.device", 1 /* UNIT_VBLANK */, tr, 0) == 0 ? 1 : 2;
	for (;;) {
		u32 io, sigs = Wait((1u << TASK_SIGBIT) | (1u << TIMER_SIGBIT));
		if ((sigs & (1u << TIMER_SIGBIT)) && GetMsg(devb->tport)) {
			devb->timer_busy = 0;
			poll_changes();
		}
		while ((io = GetMsg(devb->port)) != 0)
			perform(io);
		if (devb->timer_open == 1 && !devb->timer_busy && devb->nchg) {
			W16(tr + 28) = 9;                         /* TR_ADDREQUEST */
			L32(tr + 32) = CHG_POLL_SECS; L32(tr + 36) = 0;   /* tr_time */
			devb->timer_busy = 1;
			SendIO(tr);
		}
	}
}

/* HD_SCSICMD with blind transfer: a READ or WRITE (6), (10) or (12) to a block device (peripheral type 0,
 * 5 or 7) whose scsi_Length is exactly the blocks the command names. Anything else, a DaynaPORT (type 3)
 * among them, moves polled, so the target's own length decides (scsi_Actual). Sent once either way. */
static int blind_cdb(struct unit *u, const u8 *c, u32 clen, u32 len)
{
	u32 n;
	if (u->polled || (u->type != 0 && u->type != 5 && u->type != 7) || !u->bsize) return 0;
	if ((c[0] == 0x08 || c[0] == 0x0A) && clen >= 6) n = c[4] ? c[4] : 256;
	else if ((c[0] == 0x28 || c[0] == 0x2A) && clen >= 10) n = ((u32)c[7] << 8) | c[8];
	else if ((c[0] == 0xA8 || c[0] == 0xAA) && clen >= 12) n = ((u32)c[6] << 24) | ((u32)c[7] << 16) | ((u32)c[8] << 8) | c[9];
	else return 0;
	return n && n <= (0xFFFFFFFFu >> u->bshift) && n << u->bshift == len;
}

static void perform(u32 io)
{
	struct unit *u = (struct unit *)IO_UNIT(io), *p = 0;
	int err = 0;
	u32 act = 0;
	u16 cmd = IO_COMMAND(io);
	if (u->part) { p = u; u = &devb->u[p->id]; }      /* a partition unit: its place on the drive p, everything else the drive's */
	switch (cmd) {
	case 2: case 3:                                   /* CMD_READ, CMD_WRITE */
	case 11:                                          /* TD_FORMAT: a write, as in Kickstart's scsi.device (scsidisk/iotask.asm) */
	case 24: case 25: {                               /* TD_READ64, TD_WRITE64 (high word in io_Actual) */
		u32 m = u->bsize - 1, hi = cmd >= 24 ? IO_ACTUAL(io) : 0, b512 = (IO_OFFSET(io) >> 9) | (hi << 23), wr = cmd == 3 || cmd == 11 || cmd == 25;
		if ((hi >> 9) || ((IO_OFFSET(io) | IO_LENGTH(io)) & 511)) { err = 26 /* TDERR_SeekError */; break; }
		if (p) {                                  /* nothing outside the partition */
			if ((IO_LENGTH(io) >> 9) > p->blocks || b512 > p->blocks - (IO_LENGTH(io) >> 9)) { err = 26; break; }
			b512 += p->start;
		}
		/* a Mac partition unit takes writes inside its volume only, and never to block 1, which it shows
		 * as a partition map (make_pm) */
		if (wr && (u->type == 5 || u->wprot || (u->macpart && (b512 < 2 || b512 < u->hstart || (IO_LENGTH(io) >> 9) > u->hcount ||
		    b512 - u->hstart > u->hcount - (IO_LENGTH(io) >> 9))))) { err = 28 /* TDERR_WriteProt */; break; }
		if (u->removable && !u->media) check_media(u);
		if (u->removable && !u->media) { err = 29 /* TDERR_DiskChanged */; break; }
		if (((b512 << 9) | IO_LENGTH(io)) & m) {
			/* 512-byte blocks on a drive with larger blocks: an AmigaDOS partition there */
			err = rw512(u, (int)wr, b512, IO_LENGTH(io) >> 9, (u8 *)IO_DATA(io), &act);
			break;
		}
		{
			u32 lba = b512 >> (u->bshift - 9), n = IO_LENGTH(io) >> u->bshift, have = n;
			/* CD-ROM: blocks past the end of the disc read as zeros. CD filesystems read ahead in
			 * fixed chunks (CDVDFS 1.10 cdrom.c Read_Chunk: 16 blocks = 32 KB at a time) and fail
			 * the whole chunk when the drive rejects a READ that runs past the last block (sense
			 * ILLEGAL REQUEST, LBA out of range), e.g. on a disc smaller than 32 blocks or for the
			 * last chunk of a disc. */
			if (u->type == 5 && u->blocks && lba + n > u->blocks) {
				u8 *z;
				u32 i;
				have = lba < u->blocks ? u->blocks - lba : 0;
				z = (u8 *)IO_DATA(io) + (have << u->bshift);
				for (i = 0; i < ((n - have) << u->bshift); i++) z[i] = 0;
				act = (n - have) << u->bshift;
			}
			/* whole logical blocks: a read of a drive with larger blocks takes what the window of rw512
			 * holds from there; a write drops the window (in rw512) */
			if (have) err = rw512(u, (int)wr, lba << (u->bshift - 9), have << (u->bshift - 9), (u8 *)IO_DATA(io), &act);
			if (!err && !wr && !hi && !p) patch_map(u, IO_OFFSET(io), IO_LENGTH(io), (u8 *)IO_DATA(io));
		}
		break;
	}
	case 22: {                                        /* TD_GETGEOMETRY (devices/trackdisk.h DriveGeometry) */
		u32 g = IO_DATA(io), bpt = 32, n;
		if (u->removable) check_media(u);
		n = (u->removable && !u->media) ? 0 : p ? p->blocks : u->blocks;
		while (bpt > 1 && n % bpt) bpt >>= 1;
		L32(g + 0) = p ? 512 : u->bsize; L32(g + 4) = n; L32(g + 8) = n / bpt; L32(g + 12) = bpt;
		L32(g + 16) = 1; L32(g + 20) = bpt; L32(g + 24) = MEMF_PUBLIC;
		B8(g + 28) = u->type; B8(g + 29) = u->removable ? 1 : 0;   /* DGF_REMOVABLE */
		W16(g + 30) = 0;
		act = 32;
		break;
	}
	case 28: {                                        /* HD_SCSICMD: struct SCSICmd */
		/* scsi_Data +0, scsi_Length +4, scsi_Actual +8, scsi_Command +12, scsi_CmdLength +16,
		 * scsi_CmdActual +18, scsi_Flags +20, scsi_Status +21, scsi_SenseData +22,
		 * scsi_SenseLength +26, scsi_SenseActual +28 (devices/scsidisk.h). One attempt only
		 * (scsi_once, no retry). With SCSIF_AUTOSENSE the sense data goes straight into
		 * scsi_SenseData; a scsi_SenseLength below 18 reads the 18 bytes of fixed-format sense
		 * into a local buffer first, so note_sense sees key and ASC and a CD-ROM medium change
		 * reported to a SCSI-direct caller is counted for TD_CHANGENUM as well. */
		u32 sc = IO_DATA(io), a = 0, sa = 0, slen, i;
		u16 clen;
		u8 st = 0xff, fl, sense[18], *sb = 0;
		int r;
		if (!sc || IO_LENGTH(io) < 30 || (clen = W16(sc + 16)) == 0 || clen > 16) { err = -4 /* IOERR_BADLENGTH */; break; }
		if (u->macpart || u->file || p) { err = -3 /* IOERR_NOCMD */; break; }   /* the view of one volume, file or partition of a disk: no raw commands */
		win_drop(u);                                             /* the command may write or change the medium */
		fl = B8(sc + 20);
		slen = W16(sc + 26);
		if (slen > 255) slen = 255;
		W16(sc + 28) = 0;
		if ((fl & 2) && L32(sc + 22) && slen)                     /* SCSIF_AUTOSENSE */
			sb = slen < 18 ? sense : (u8 *)L32(sc + 22);
		r = scsi_once(u, (const u8 *)L32(sc + 12), clen, (u8 *)L32(sc + 0), L32(sc + 4), &a, &st,
		              sb, sb == sense ? 18 : slen, &sa, ((fl & 1) ? DIR_IN : DIR_OUT) |   /* SCSIF_READ : SCSIF_WRITE */
		              (blind_cdb(u, (const u8 *)L32(sc + 12), clen, L32(sc + 4)) ? DIR_BLIND : 0));
		if (sa) {
			note_sense(u, sb, sa);
			if (sa > slen) sa = slen;
			if (sb == sense) for (i = 0; i < sa; i++) B8(L32(sc + 22) + i) = sense[i];
			W16(sc + 28) = (u16)sa;
		}
#ifdef SCSI_TRACE
		{
			const u8 *c = (const u8 *)L32(sc + 12);
			u32 k;
			logf_("[scsi] HD_SCSICMD id \002 cdb", u->id);
			for (k = 0; k < clen; k++) logf_(" \002", c[k]);
			logf_(" fl \002 len \004 act \004 st \002 r \002 sense \002\n", fl, L32(sc + 4), a, st, r, sa);
		}
#endif
		L32(sc + 8) = a; W16(sc + 18) = clen; B8(sc + 21) = st;
		err = r == E_NOTARGET ? 44 /* HFERR_SelTimeout */ : r ? 42 /* HFERR_Phase */ : st ? 45 /* HFERR_BadStatus */ : 0;
		act = 30;                                 /* sizeof(struct SCSICmd) */
		break;
	}
	case 20: {                                        /* TD_ADDCHANGEINT: kept until TD_REMCHANGEINT/AbortIO */
		int j;
		Forbid();
		for (j = 0; j < NCHGINT && u->chgint[j] != io; j++) ;           /* sent again: it stays */
		if (j == NCHGINT) for (j = 0; j < NCHGINT && u->chgint[j]; j++) ;
		if (j < NCHGINT && !u->chgint[j]) { u->chgint[j] = io; u->notified = u->changenum; devb->nchg++; }
		Permit();
		if (j < NCHGINT) return;
		err = -3;
		break;
	}
	case 21: {                                        /* TD_REMCHANGEINT: the request given to TD_ADDCHANGEINT */
		int j;
		Forbid();
		for (j = 0; j < NCHGINT; j++) if (u->chgint[j] == io) { u->chgint[j] = 0; devb->nchg--; }
		Permit();
		break;
	}
	case 13:                                          /* TD_CHANGENUM */
		check_media(u);
		act = u->changenum;
		break;
	case 14:                                          /* TD_CHANGESTATE: 0 = medium present */
		check_media(u);
		act = (u->removable && !u->media) ? 1 : 0;
		break;
	case 15: act = u->type == 5 || u->wprot ? 1 : 0; break;   /* TD_PROTSTATUS: a CD-ROM, a write-protected image file */
	case 23:                                          /* TD_EJECT (CMD_NONSTD+14): io_Length != 0 eject, 0 load (START STOP UNIT LoEj) */
		if (u->removable) {
			u8 cdb[6] = { 0x1B, 0, 0, 0, 0, 0 }, st;
			u32 a;
			cdb[4] = IO_LENGTH(io) ? 0x02 : 0x03;
			if (do_scsi_u(u, cdb, 6, 0, 0, &a, &st) || st) err = 45;
			check_media(u);
		}
		break;
	case PU_MAKE: {
		int k = p || u->macpart || u->file ? -1 : part_unit(u->id, IO_OFFSET(io), IO_LENGTH(io));
		if (k < 0) err = -4 /* IOERR_BADLENGTH */; else act = (u32)k;
		break;
	}
	case PU_PLACE:
		if (!p) { err = -3; break; }
		IO_LENGTH(io) = p->blocks;
		act = p->start;
		break;
	case 1: case 5:                                   /* CMD_RESET, refused, and CMD_CLEAR: the next read comes from the medium */
		if (u->id >= 0) dc_stale[(int)u->id] = 1;
		win_drop(u);
		if (cmd == 1) err = -3;
		break;
	case 0: case 4: case 9: case 10: case 12: break;
	default: err = -3;                                /* IOERR_NOCMD */
	}
	IO_ERROR(io) = (u8)err;
	IO_ACTUAL(io) = act;
	ReplyMsg(io);
}

/* ---------------- init: device, bus scan, boot nodes ---------------- */
extern u32 dev_vectors[];
extern u8 diag_area[];

u8 blk[512];                          /* scsi_init's alone; after it floppy/adffile.c's (cartridge room) */

/* Mount blocks [start, start+count) of drive id as DHn: on the drive's own unit when they end within its first 4 GB,
 * else on their partition unit, from cylinder 0 on. Geometry: cylinders of a power of two blocks that
 * divides both start and count (tracks of up to 32 blocks), so LowCyl/HighCyl land exactly on the
 * partition. */
/* Boot priority: the partitions on the SCSI disk the Mac booted from (loader handoff HWINFO[16] at
 * $F7F000, magic 'AOSH') boot first (0); partitions on other disks stay mounted and bootable at -10
 * (fallback / Early Startup menu). With Cmd-Opt-Shift-Delete the Mac boots the next SCSI disk, and the
 * Amiga then boots that disk's system too. The qemu -kernel bench has no handoff: all 0. */
static s32 boot_pri_for(int id)
{
	volatile u32 *hw = (volatile u32 *)0x00F7F000;
	if (hw[0] != 0x414F5348) return 0;
	return (u32)id == hw[16] ? 0 : -10;
}

/* Duplicate volumes: AmigaOS tells volumes apart by name + creation date (root block: BCPL name at
 * +432, c_days/c_mins/c_ticks at +484, AmigaDOS root block layout). Two identical copies of a system
 * (same name and date) on the bus make DOS ask to "replace volume". So the root blocks of the boot
 * disk's partitions are remembered, and a partition on another disk that matches one is not mounted.
 * Root block = (Reserved 2 + last block) / 2 within the partition. */
#define MAXBOOTVOL 8
static u8 bootvol[MAXBOOTVOL][44];
static int nbootvol;
/* the root block read into blk: scsi_init's walk has taken what it needs from blk before it calls
 * mount_part, and reads blk again afterwards (one buffer, cartridge room) */
static int read_volkey(int id, u32 start, u32 count, u8 *key)
{
	u8 *rb = blk;
	u32 act = 0, i;
	if (rw512(&devb->u[id], 0, start + (count + 1) / 2, 1, rb, &act)) return 0;
	if (rb[3] != 2 || rb[511] != 1) return 0;                      /* T_HEADER / ST_ROOT */
	for (i = 0; i < 32; i++) key[i] = rb[432 + i];
	for (i = 0; i < 12; i++) key[32 + i] = rb[484 + i];
	return 1;
}

static int mount_part1(int id, u32 start, u32 count, u32 dostype, int n);
/* returns 1 when a DHn: was added */
static SMALL int mount_part(int id, u32 start, u32 count, u32 dostype, int n)
{
	u8 key[44];
	int k, i;
	if (read_volkey(id, start, count, key)) {
		if (boot_pri_for(id) == 0) {
			if (nbootvol < MAXBOOTVOL) { for (i = 0; i < 44; i++) bootvol[nbootvol][i] = key[i]; nbootvol++; }
		} else {
			for (k = 0; k < nbootvol; k++) {
				for (i = 0; i < 44 && bootvol[k][i] == key[i]; i++) ;
				if (i == 44) {
					logf_("[scsi] id \001 start \010: same volume (name and date) as one on the boot disk, not mounted\n", id, start);
					return 0;
				}
			}
		}
	}
	return mount_part1(id, start, count, dostype, n);
}

static int mount_part1(int id, u32 start, u32 count, u32 dostype, int n)
{
	static u32 pkt[4 + 20];
	static char dosname[8];
	u32 exp, dn, cd, cyl = 2048, bpt, blocks = count, i, first = start;
	int unit = id;
	if (PU_PAST(start, count) && start) {
		if ((unit = part_unit(id, start, count)) < 0) { logf_("[scsi] id \001 start \010: no unit for the partition, not mounted\n", id, start); return 0; }
		start = 0;
	}
	exp = call(SYSBASE, -552, 0, 0, 0, (u32)"expansion.library", 0);
	if (!exp) return 0;
	/* blocks per cylinder: the largest power of two up to 2048 that divides start and count; FFS of
	 * Kickstart 3.1 multiplies the cylinder count with MULU.W (fs/init.asm: (UpperCyl - LowerCyl + 1)
	 * * secspercyl), so a partition has at most 65535 cylinders (64 GB at 2048 blocks a cylinder) */
	while (cyl > 1 && ((blocks % cyl) || (start % cyl))) cyl >>= 1;
	bpt = cyl > 32 ? 32 : cyl;
	i = 0;
	dosname[i++] = 'D'; dosname[i++] = 'H';
	if (n >= 100) dosname[i++] = (char)('0' + n / 100);
	if (n >= 10) dosname[i++] = (char)('0' + n / 10 % 10);
	dosname[i++] = (char)('0' + n % 10); dosname[i] = 0;
	for (i = 0; i < 24; i++) pkt[i] = 0;
	pkt[0] = (u32)dosname; pkt[1] = (u32)devname; pkt[2] = (u32)unit; pkt[3] = 0;
	pkt[4 + 0] = 16;              /* de_TableSize: through de_DosType (BootPoint boot, not BootBlocks) */
	pkt[4 + 1] = 128;             /* de_SizeBlock (longs) */
	pkt[4 + 3] = cyl / bpt;       /* de_Surfaces */
	pkt[4 + 4] = 1;               /* de_SectorPerBlock */
	pkt[4 + 5] = bpt;             /* de_BlocksPerTrack */
	pkt[4 + 6] = 2;               /* de_Reserved */
	pkt[4 + 9] = start / cyl;     /* de_LowCyl */
	pkt[4 + 10] = (start + blocks) / cyl - 1;
	pkt[4 + 11] = 30;             /* de_NumBuffers */
	pkt[4 + 12] = MEMF_PUBLIC;    /* de_BufMemType */
	pkt[4 + 13] = 0x00FE00;       /* de_MaxTransfer */
	pkt[4 + 14] = 0x7FFFFFFE;     /* de_Mask */
	pkt[4 + 15] = (u32)boot_pri_for(id);   /* de_BootPri */
	pkt[4 + 16] = dostype;        /* de_DosType */
	dn = call(exp, -144, 0, 0, (u32)pkt, 0, 0);                  /* MakeDosNode */
	cd = call(exp, -48, 0, 0, 0, 0, 0);                           /* AllocConfigDev */
	if (dn && cd) {
		B8(cd + 16) = 0x10;                                   /* cd_Rom.er_Type = ERTF_DIAGVALID */
		L32(cd + 28) = (u32)diag_area;                        /* cd_Rom.er_Reserved0c: DiagArea */
		call(exp, -36, (u32)boot_pri_for(id), 1, dn, cd, 0);  /* AddBootNode(pri, ADNF_STARTPROC, dn, cd) */
		logf_("[scsi] \016: unit \017 start \010 \010 blocks, dostype \010, boot pri \002\n", dosname, unit, first, blocks, dostype, boot_pri_for(id));
	}
	call(SYSBASE, -414, 0, 0, 0, exp, 0);                         /* CloseLibrary */
	return dn && cd;
}

/* Mac partition unit 8 + k for the k-th Mac volume found at boot: an Apple_HFS or Apple_HFSX partition of
 * a disk's partition map, or a disk that is one bare volume. Block 2 of the volume holds the HFS master
 * directory block ('BD') or the HFS+ volume header ('H+', 'HX': Apple TN1150). */
static SMALL void add_macpart(int id, u32 start, u32 count)
{
	struct unit *p, *d = &devb->u[id];
	u32 i;
	u8 mdb[512];
	u32 a = 0;
	if (devb->nmac >= NMACPART) return;
	if (rw_blocks(id, 0, start + 2, 1, mdb, &a) || !((mdb[0] == 'B' && mdb[1] == 'D') || (mdb[0] == 'H' && (mdb[1] == '+' || mdb[1] == 'X')))) return;
	p = &devb->u[8 + devb->nmac];
	p->id = (s8)id; p->present = 1; p->type = 0; p->removable = 0; p->media = 1;
	p->bsize = 512; p->bshift = 9; p->blocks = d->blocks; p->start = 0;
	p->hstart = start; p->hcount = count; p->macpart = 1;
	for (i = 0; mdb[0] == 'B' && i < 27 && mdb[36 + 1 + i] && i < mdb[36]; i++)   /* drVN: Pascal string at +36 */
		p->vendor[i] = (char)((mdb[37 + i] >= 32 && mdb[37 + i] < 127) ? mdb[37 + i] : '?');
	p->vendor[i] = 0;
	logf_("[scsi] unit \002 = HFS\016 volume '\016' on id \001 start \010 \010 blocks\n", 8 + devb->nmac, mdb[0] == 'B' ? "" : "+", p->vendor, id, start, count);
	devb->nmac++;
}

/* a DaynaPORT network device: INQUIRY peripheral type 3 (processor), vendor "Dayna" (net/dayna.c) */
static int is_dayna(const struct unit *u)
{
	const char *v = u->vendor;
	while (*v == ' ') v++;
	return u->present && u->type == 3 && v[0] == 'D' && v[1] == 'a' && v[2] == 'y' && v[3] == 'n' && v[4] == 'a';
}

/* the SCSI part of the capability table (caps.h), when stage 2 handed one over: the IDs with a device,
 * their peripheral types, and the DaynaPORT network devices (is_dayna) */
static void caps_scsi(void)
{
	volatile u32 *c = (volatile u32 *)CAPS_ADDR;
	u32 i, ids = 0, types = 0xFFFFFFFF, net = 0;
	if (c[CAPS_ID] != CAPS_MAGIC) return;
	for (i = 0; i < 7; i++) {
		struct unit *u = &devb->u[i];
		if (!u->present) continue;
		ids |= 1u << i;
		types = (types & ~(15u << (4 * i))) | ((u32)(u->type & 15) << (4 * i));
		if (is_dayna(u)) net |= 1u << i;
	}
	c[CAPS_SCSI] = CAPS_SCSI_FILLED | ids; c[CAPS_SCSITYPES] = types; c[CAPS_SCSINET] = net;
}

#ifndef RELEASE
static void netlog_find(void);
#endif
static void serlink_find(void);
COLD void scsi_init(void)
{
	u32 base, i;
	int ndh = 0, pass;
	base = call(SYSBASE, -84, sizeof(struct dev), 0, (u32)dev_vectors, 0, 0);   /* MakeLibrary */
	if (!base) { puts_("[scsi] MakeLibrary failed\n"); return; }
	devb = (struct dev *)base;
	B8(base + 8) = 3;                                     /* NT_DEVICE */
	L32(base + 10) = (u32)devname;
	B8(base + 14) = 6;                                    /* LIBF_SUMUSED | LIBF_CHANGED */
	W16(base + 20) = 40; W16(base + 22) = 5;
	L32(base + 24) = (u32)devid;
	call(SYSBASE, -558, 0, 0, (u32)devb->sem, 0, 0);      /* InitSemaphore */
	esp_init();
	logf_("[scsi] chip clock: \017 kHz by \017 VIA clocks; conversion factor \017, timeout \017, configuration 3 \017\n",
	      esp_clk.khz, esp_clk.via, esp_clk.ccf, esp_clk.to, esp_clk.cfg3);
	{
		struct unit *s = &devb->u[7];             /* no-drive stand-in for unit 7 */
		s->id = -1; s->present = 1; s->type = 5; s->removable = 1; s->bsize = 2048; s->bshift = 11;
		devb->cdunit = 7;
	}
	for (i = 0; i < 7; i++) {
		probe((int)i);
		if (devb->u[i].present) {
			logf_("[scsi] id \001 type \002 '\016' \010 x \004\016\n", i, devb->u[i].type, devb->u[i].vendor, devb->u[i].blocks, devb->u[i].bsize,
			      !devb->u[i].removable ? "" : devb->u[i].media ? " removable, medium present" : " removable, no medium");
			if (devb->u[i].type == 5 && devb->cdunit == 7) {
				devb->cdunit = (s8)i;
				logf_("[scsi] unit 7 = CD-ROM drive at id \001\n", i);
			}
		}
	}
	caps_scsi();
#ifndef RELEASE
	netlog_find();
#endif
	serlink_find();
	{
		/* device task: struct Task + MsgPort (exec/tasks.i, ports.i), started with AddTask */
		u32 t = (u32)devb->task, p = (u32)devb->port, stk = AllocMem(TASK_STACK, MEMF_PUBLIC | MEMF_CLEAR);
		extern void scsi_task_entry(void);
		B8(t + 8) = 1;                                /* NT_TASK */
		B8(t + 9) = 10;                               /* priority */
		L32(t + 10) = (u32)devname;
		L32(t + 18) = 0x0000FFFF | (1u << TASK_SIGBIT) | (1u << TIMER_SIGBIT);   /* tc_SigAlloc */
		W16(t + 34) = 0x8000;                         /* tc_TrapAlloc */
		L32(t + 58) = stk; L32(t + 62) = stk + TASK_SIGBIT * 0 + TASK_STACK; L32(t + 54) = stk + TASK_STACK;
		L32(t + 74) = t + 78; L32(t + 78) = 0; L32(t + 82) = t + 74; B8(t + 86) = 10;  /* tc_MemEntry NewList */
		B8(p + 8) = 4;                                /* NT_MSGPORT */
		L32(p + 10) = (u32)devname;
		B8(p + 14) = 0;                               /* PA_SIGNAL */
		B8(p + 15) = TASK_SIGBIT;
		L32(p + 16) = t;
		L32(p + 20) = p + 24; L32(p + 24) = 0; L32(p + 28) = p + 20; B8(p + 32) = 5;    /* mp_MsgList NewList */
		p = (u32)devb->tport;
		B8(p + 8) = 4; L32(p + 10) = (u32)devname; B8(p + 14) = 0; B8(p + 15) = TIMER_SIGBIT; L32(p + 16) = t;
		L32(p + 20) = p + 24; L32(p + 24) = 0; L32(p + 28) = p + 20; B8(p + 32) = 5;
		B8((u32)devb->treq + 8) = 5;                  /* NT_MESSAGE */
		L32((u32)devb->treq + 14) = p;                /* mn_ReplyPort */
		W16((u32)devb->treq + 18) = 40;               /* mn_Length: sizeof(struct timerequest) */
		if (stk) call6(SYSBASE, -282, 0, 0, 0, t, (u32)scsi_task_entry, 0);         /* AddTask */
		else puts_("[scsi] no memory for the device task\n");
	}
	call(SYSBASE, -432, 0, 0, 0, base, 0);                /* AddDevice */
	/* Every disk on the bus is mounted. The disk the Mac booted from goes first (its partitions become
	 * DH0.. and boot, pri 0); other disks follow at boot pri -10 (see boot_pri_for). */
	for (pass = 0; pass < 2; pass++) for (i = 0; i < 7; i++) {
		struct unit *u = &devb->u[i];
		u32 act = 0;
		if ((boot_pri_for((int)i) == 0) != (pass == 0)) continue;
		if (!u->present || (u->type != 0 && u->type != 5) || !u->bsize) continue;
		if (u->type == 5 && !u->media) continue;
		if (u->blocks == 1760 && u->bsize == 512) continue;   /* an ADF image: a floppy disk (cart/floppy/trackdisk.c) */
		if (rw512(u, 0, 0, 1, blk, &act)) continue;
		if (blk[0] == 'D' && blk[1] == 'O' && blk[2] == 'S') {
			ndh += mount_part((int)i, 0, u->blocks << (u->bshift - 9), ((u32)blk[0] << 24) | ((u32)blk[1] << 16) | ((u32)blk[2] << 8) | blk[3], ndh);
		} else if (blk[0] == 'E' && blk[1] == 'R') {
			/* Apple Partition Map (Inside Macintosh: Devices): entries from block 1, pmSig "PM",
			 * pmMapBlkCnt +4, pmPyPartStart +8, pmPartBlkCnt +12, pmParType +48, in the drive's
			 * logical blocks; on a CD-ROM the map of 2048-byte blocks (entry k at byte 2048 k, as Mac OS
			 * CDs and the install CD (mkcd.py) have it), whatever block size the drive is set to. mu =
			 * 512-byte blocks per map block. Mount every "AOS31_FFS" partition whose first block is
			 * an AmigaDOS boot block. */
			u32 nmap = 1, k, mu = u->type == 5 ? 4 : 1u << (u->bshift - 9);
			for (k = 1; k <= nmap && k < 64; k++) {
				static const char want[] = "AOS31_FFS";
				u32 a2 = 0, st, cnt, j;
				int match = 1;
				if (rw512(u, 0, k * mu, 1, blk, &a2) || blk[0] != 'P' || blk[1] != 'M') break;
				nmap = ((u32)blk[4] << 24) | ((u32)blk[5] << 16) | ((u32)blk[6] << 8) | blk[7];
				st = (((u32)blk[8] << 24) | ((u32)blk[9] << 16) | ((u32)blk[10] << 8) | blk[11]) * mu;
				cnt = (((u32)blk[12] << 24) | ((u32)blk[13] << 16) | ((u32)blk[14] << 8) | blk[15]) * mu;
				for (j = 0; j < sizeof want; j++) if (blk[48 + j] != (u8)want[j]) { match = 0; break; }
				if (!match) {
					static const char hfs[] = "Apple_HFS";
					for (j = 0; j < sizeof hfs - 1; j++) if (blk[48 + j] != (u8)hfs[j]) break;
					if (j == sizeof hfs - 1 && (!blk[57] || (blk[57] == 'X' && !blk[58])) && u->type == 0 && u->bsize == 512) add_macpart((int)i, st, cnt);
					continue;
				}
				a2 = 0;
				if (rw512(u, 0, st, 1, blk, &a2)) continue;
				if (blk[0] == 'D' && blk[1] == 'O' && blk[2] == 'S')
					ndh += mount_part((int)i, st, cnt, ((u32)blk[0] << 24) | ((u32)blk[1] << 16) | ((u32)blk[2] << 8) | blk[3], ndh);
				else logf_("[scsi] id \001: AOS31_FFS partition without a DOS boot block\n", i);
			}
		} else if (u->type == 5 || u->bsize != 512) {
			continue;                                     /* a CD for a CD filesystem (unit 7); a drive with larger blocks: rw_blocks reads more than blk holds */
		} else if (rw_blocks((int)i, 0, 2, 1, blk, &act) == 0 && ((blk[0] == 'B' && blk[1] == 'D') || (blk[0] == 'H' && (blk[1] == '+' || blk[1] == 'X')))) {
			add_macpart((int)i, 0, u->blocks);
		} else {
			rw_blocks((int)i, 0, 0, 1, blk, &act);
			{ char t[5]; u32 k; for (k = 0; k < 4; k++) t[k] = (char)((blk[k] >= 32 && blk[k] < 127) ? blk[k] : '.'); t[4] = 0;
			logf_("[scsi] id \001: block 0 '\016' not an AmigaDOS volume (RDB/APM not handled yet)\n", i, t); }
		}
	}
}
/* Block I/O for the machine reports (crash.c, diagrun.c): straight to the 53C96, not through the device
 * task, so it works while DOS or the system is dead. The bus is free when no request holds the
 * device's semaphore (exec/semaphores.i: ss_QueueCount at +44 is -1 when nobody holds or waits for it):
 * every task's 53C96 command of this file runs under it (scsi_once). Otherwise -1, unless force (the holder is
 * taken as dead: the chip is reset first); -1 too while a frame of the network console or the serial link is on the bus
 * (net_busy).
 * Callers run at IPL 7 or in the VIA1 tick, so no task starts a command in between. A CHECK CONDITION (unit
 * attention) is cleared with REQUEST SENSE and the command sent again. write bit 1: by blind transfer, polled when that
 * fails (savestate.c: megabytes). Returns 0, -1 bus in use, -2 SCSI error. */
static volatile u8 net_busy;          /* netlog_tick or serlink_tick has a command on the bus */
#define NET_BUSY net_busy
static __attribute__((noinline)) int scsi_bus(int force)
{
	if (devb && !force && ((s16)W16((u32)devb->sem + 44) >= 0 || NET_BUSY)) return -1;
	if (!esp_ok || force) esp_init();
	return 0;
}
COLD int scsi_raw(int id, int write, u32 lba, u32 n, u8 *buf, int force)
{
	u8 cdb[10], st, sense[18];
	u32 act, t;
	if (scsi_bus(force)) return -1;
	for (t = 0; t < 3; t++) {
		u32 i;
		for (i = 0; i < 10; i++) cdb[i] = 0;
		cdb[0] = write & 1 ? 0x2A : 0x28;
		cdb[2] = (u8)(lba >> 24); cdb[3] = (u8)(lba >> 16); cdb[4] = (u8)(lba >> 8); cdb[5] = (u8)lba;
		cdb[7] = (u8)(n >> 8); cdb[8] = (u8)n;
		i = (u32)esp_cmd_dir(id, cdb, 10, buf, n * 512, &act, &st, write & 2 ? DIR_ANY | DIR_BLIND : DIR_ANY);
		if (!i && st == 0 && act == n * 512) return 0;
		if (write & 2) { write &= 1; if (i || st != 2) continue; }
		if (i || st == 0) return -2;
		if (st != 2) return -2;
		{ u8 rs[6] = { 0x03, 0, 0, 0, 18, 0 }, st2; (void)esp_cmd_dir(id, rs, 6, sense, 18, &act, &st2, DIR_IN); }
	}
	return -2;
}

/* the first CD-ROM drive: 0 there is none, 1 empty, 2 with a disc, as last looked at */
int scsi_cd(void) { return !devb || devb->cdunit == 7 ? 0 : 1 + !!devb->u[(int)devb->cdunit].media; }

/* One command to the first CD-ROM drive (unit 7) at a tick, for the Akiko module (cd32/akiko.c), under scsi_raw's
 * conditions: -1 the bus is in use, -2 no such drive, else esp_cmd_dir's result */
int scsi_tick(const u8 *cdb, int clen, u8 *buf, u32 len, u32 *act, u8 *st, int force)
{
	if (!devb || devb->cdunit == 7) return -2;
	if (scsi_bus(force)) return -1;
	return esp_cmd_dir(devb->cdunit, cdb, clen, buf, len, act, st, DIR_ANY) ? -3 : 0;
}

/* One command for the diagnostic run (diagrun.c, from the Early Startup Control: a task, DOS not
 * started): under the device's semaphore when the device exists, straight to the chip before. A CHECK
 * CONDITION is answered with REQUEST SENSE and the command sent once more. Returns 0 and the status
 * byte in *st, or E_*. */
COLD int scsi_diag(int id, const u8 *cdb, int clen, u8 *buf, u32 len, u8 *st)
{
	u32 act;
	int r, t;
	if (!devb) { if (!esp_ok) esp_init(); return esp_cmd_dir(id, cdb, clen, buf, len, &act, st, DIR_ANY); }
	for (t = 0; t < 2; t++) {
		u8 sense[18];
		u32 sa;
		r = scsi_once(&devb->u[id & 7], cdb, clen, buf, len, &act, st, sense, 18, &sa, DIR_ANY);
		if (r || *st != 2) break;
	}
	return r;
}

/* the ones'-complement sum of the 16-bit words at p (n bytes, p even; an odd last byte as its word's high half) */
static u32 nl_sum(u32 s, const void *p, u32 n)
{
	const u16 *w = p;
	for (; n > 1; n -= 2) s += *w++;
	if (n) s += (u32)*(const u8 *)w << 8;
	while (s >> 16) s = (s & 0xFFFF) + (s >> 16);
	return s;
}

/* the network console and the serial link: the first DaynaPORT on the bus and its MAC address (command $09: 6 bytes,
 * then 3 counters; 02:00:00:00:00:<id> when it gives none); its SCSI ID, or -1. net_busy is set while the command is
 * on the bus: serlink_find asks after netlog_find has switched the network console on, and netlog_tick, from the VIA1
 * tick, would otherwise start a frame in the middle of it (the command then failed and the link took the made-up MAC) */
static COLD int dayna_mac(u8 *mac)
{
	static const u8 cdb[6] = { 0x09, 0, 0, 0, 18, 0 };
	u8 b[18], st;
	u32 act = 0, i, k;
	int id;
	for (id = 0; id < 7 && !is_dayna(&devb->u[id]); id++) ;
	if (id == 7) return -1;
	net_busy = 1;
	k = (u32)esp_cmd_dir(id, cdb, 6, b, 18, &act, &st, DIR_IN);
	net_busy = 0;
	if (k || st || act < 6) { b[0] = 2; for (i = 1; i < 6; i++) b[i] = 0; b[5] = (u8)id; }
	for (i = 0; i < 6; i++) mac[i] = b[i];
	return id;
}

#ifndef RELEASE
/* ---------------- network console (development builds; docs/diagnostics.md "Network console") ----------------
 * The RAM log (vecs.c blog_put) goes out as UDP broadcasts through the DaynaPORT (is_dayna), in its WRITE(6) $0A:
 * cdb[3..4] the frame's length, cdb[5] 0, the data out phase one raw Ethernet frame (net/dayna.c after BlueSCSI-v2
 * lib/SCSI2SD/src/firmware/network.c; qemupatches/qemu-scsi-daynaport.patch dp_write_data). The VIA1 tick (vecs.c
 * vecs_service1) calls netlog_tick while the switch netlog[0] is set; the frame goes straight to the 53C96 as scsi_raw's
 * commands do, only while no request holds macscsi.device's semaphore (ss_QueueCount at +44 is -1): every task's command
 * runs under it (scsi_once), and the tick runs between a task's commands, never inside one. While it is held the text
 * stays in the ring for a later tick. Whole 512-byte blocks of the frame move by blind transfer (esp_blind), the rest
 * polled.
 * Frame: Ethernet II (broadcast, the DaynaPORT's MAC from its command $09, type $0800); IPv4 (RFC 791 3.1: version 4,
 * 5 header longs, total length, identification = frame number, TTL 64, protocol 17, header checksum; source
 * 169.254.x.y from the MAC's last two bytes, the link-local range of RFC 3927, destination 255.255.255.255); UDP
 * (RFC 768: port NL_PORT both ways, length, checksum over the pseudo header, header and data, $FFFF for 0); then the
 * record, big-endian longs: its kind, frame number from 0 (one count for all kinds), boot count (handoff HWINFO[13], 0
 * without one), three longs of the kind, then its data. Kinds:
 *  'ALOG' the RAM log: the ring position of the text's first byte (blog_pos counts every character written), ticks that
 *    found the bus held so far, bytes the ring lost before this frame (written over before they went out); the text,
 *    whole lines of at most NL_TEXT bytes (a longer line in pieces; a line without its end goes after 1 s);
 *  'ACRS' a piece of a crash record (crash.c crash_piece: entry number, text and dump as the report files hold them)
 *    once crash.c has written it or found it not writable: the record's number (crash.c crash_net[0], from 1 at each
 *    start), the piece's offset in it, its length; at most NL_TEXT bytes of it;
 *  'ACNT' the status overlay's counters (vecs.c ovl_counts), once a second: the ring position, ticks that found the
 *    bus held, ring bytes lost; 8 longs: frames_c (50 Hz), VIA1 ticks, ticks lost, renders, render VIA clocks,
 *    trapped custom-chip writes, the floppy lamp (fd_lamp), scsi_act.
 * A crash piece goes first, then the counters when due, then text. Checksums: RFC 1071, the ones' complement of the
 * ones'-complement sum of 16-bit words. boot/netlog.py receives the frames.
 * netlog[] (diag.h D_NETLOG): [0] the switch (1 on, set at the start when a DaynaPORT answers; 0 off), [1] the
 * DaynaPORT's SCSI ID (~0: none), [2] frames sent, [3] ticks that found the bus held, [4] bytes lost, [5] sends that
 * failed (8 in a row turn the switch off). */
extern u8 blog_buf[];
extern volatile u32 blog_pos, frames_c, ticks_c;
extern u32 crash_net[];               /* crash.c: [0] crash records finished since the start */
u32 crash_piece(u8 *d, u32 off, u32 max, u32 *total);
void ovl_counts(u32 *v);              /* vecs.c: the status overlay's counters, 8 longs */
#define NL_ALOG  0x414C4F47           /* 'ALOG' */
#define NL_ACRS  0x41435253           /* 'ACRS' */
#define NL_ACNT  0x41434E54           /* 'ACNT' */
#define NL_PORT  6810
#define NL_TEXT  1024                 /* text bytes per frame at most */
#define NL_EVERY 64                   /* ticks between frames that carry less than NL_TEXT (16 ms at 3916.8 Hz) */
struct nl_frame {                     /* m68k-elf: u16 and u32 aligned to 2 bytes, so no padding */
	u8 dst[6], src[6]; u16 type;                              /* Ethernet II */
	u8 vihl, tos; u16 tot, id, frag; u8 ttl, proto; u16 ipck; u8 sip[4], dip[4];   /* IPv4 */
	u16 sport, dport, ulen, uck;                              /* UDP */
	u32 magic, seq, boot, pos, held, lost;                    /* the record */
	u8 text[NL_TEXT];
};
_Static_assert(__builtin_offsetof(struct nl_frame, text) == 66, "nl_frame: 14 + 20 + 8 + 24 bytes before the text");
u32 netlog[6] = { 0, ~0u, 0, 0, 0, 0 };
static u32 nl_sent, nl_tick, nl_seq, nl_lost, nl_fail, nl_part;
static u32 nl_crash, nl_coff, nl_cdone, nl_cfr;   /* the crash record being sent, its offset, the last one sent; counters' frame */
static u8 nl_parted, nl_held;
static u32 nl_hsince;                 /* frames_c when the bus was first found held, in a row (nl_held) */
static struct nl_frame *nl_f;         /* exec memory, long-aligned (the blind transfer's long moves) */

/* scsi_init: the first DaynaPORT on the bus (dayna_mac); the frame's fixed fields */
static COLD void netlog_find(void)
{
	struct nl_frame *f;
	u8 b[6];
	u32 i;
	int id = dayna_mac(b);
	if (id < 0 || !(f = (struct nl_frame *)AllocMem(sizeof *f, MEMF_PUBLIC | MEMF_CLEAR))) return;
	for (i = 0; i < 6; i++) { f->dst[i] = 0xFF; f->src[i] = b[i]; }
	logf_("[netlog] DaynaPORT at id \001, MAC \002:\002:\002:\002:\002:\002: the RAM log as UDP broadcasts to port 6810\n", id, b[0], b[1], b[2], b[3], b[4], b[5]);
	f->type = 0x0800; f->vihl = 0x45; f->ttl = 64; f->proto = 17;
	f->sip[0] = 169; f->sip[1] = 254; f->sip[2] = (u8)(1 + b[4] % 254); f->sip[3] = b[5];
	for (i = 0; i < 4; i++) f->dip[i] = 0xFF;
	f->sport = f->dport = NL_PORT;
	nl_f = f;
	netlog[1] = (u32)id;
	netlog[0] = 1;
}

/* VIA1 tick, IPL 6, while netlog[0] is set: one frame when the bus is free, the first of: a piece of a finished crash
 * record not sent yet, the counters once a second, text that is due */
SMALL void netlog_tick(void)
{
	struct nl_frame *f = nl_f;
	volatile u32 *hw = (volatile u32 *)0x00F7F000;
	u32 bp = blog_pos, p = nl_sent, n = ~0u, k, len, act, magic = NL_ALOG, total = 0;
	u8 cdb[6], st;
	int id = (int)netlog[1];
	if (net_busy) return;
	if (netlog[1] > 6) { netlog[0] = 0; return; }
	if (crash_net[0] != nl_cdone) {                             /* crash.c try_write finished one */
		if (crash_net[0] != nl_crash) { nl_crash = crash_net[0]; nl_coff = 0; }
		n = crash_piece(f->text, nl_coff, NL_TEXT, &total);      /* ~0: a newer event being recorded over it */
		magic = NL_ACRS;
	}
	if (n == ~0u && frames_c - nl_cfr >= 50) { ovl_counts((u32 *)f->text); n = 32; magic = NL_ACNT; }
	if (n == ~0u) {
		magic = NL_ALOG;
		if (bp == p) return;
		if (bp - p > BLOG_SIZE) {                               /* written over: on from the first whole line left */
			k = bp - BLOG_SIZE;
			while (k < bp && blog_buf[k++ & (BLOG_SIZE - 1)] != '\n') ;
			nl_lost += k - p; netlog[4] += k - p;
			nl_sent = p = k;
			if (p == bp) return;
		}
		n = bp - p;
		if (n < NL_TEXT && ticks_c - nl_tick < NL_EVERY) return;
		if (n > NL_TEXT) n = NL_TEXT;
		for (k = n; k && blog_buf[(p + k - 1) & (BLOG_SIZE - 1)] != '\n'; k--) ;
		if (k) n = k;
		else if (n < NL_TEXT) {                                 /* a line without its end yet: up to 1 s */
			if (!nl_parted) { nl_parted = 1; nl_part = frames_c; }
			if (frames_c - nl_part < 50) return;
		}
	}
	if ((s16)W16((u32)devb->sem + 44) >= 0) {
		netlog[3]++;
		if (!nl_held) { nl_held = 1; nl_hsince = frames_c; }
		if (magic != NL_ACRS || frames_c - nl_hsince < 500) return;
		esp_init();          /* held 10 s with a crash record waiting: its request taken as dead, as crash.c's write does */
	} else nl_held = 0;
	f->pos = magic == NL_ACRS ? nl_crash : p; f->held = magic == NL_ACRS ? nl_coff : netlog[3];
	f->lost = magic == NL_ACRS ? total : magic == NL_ACNT ? netlog[4] : nl_lost;
	if (magic == NL_ALOG) for (k = 0; k < n; k++) f->text[k] = blog_buf[(p + k) & (BLOG_SIZE - 1)];
	len = (u32)sizeof *f - NL_TEXT + n;
	f->tot = (u16)(len - 14); f->id = (u16)nl_seq; f->ipck = 0;
	f->ipck = (u16)~nl_sum(0, &f->vihl, 20);
	f->ulen = (u16)(len - 34); f->uck = 0;
	f->magic = magic; f->seq = nl_seq; f->boot = hw[0] == 0x414F5348 ? hw[13] : 0;
	k = (u16)~nl_sum(nl_sum(17 + len - 34, f->sip, 8), &f->sport, len - 34);
	f->uck = (u16)(k ? k : 0xFFFF);
	cdb[0] = 0x0A; cdb[1] = cdb[2] = 0; cdb[3] = (u8)(len >> 8); cdb[4] = (u8)len; cdb[5] = 0;
	net_busy = 1; p = scsi_act;                                 /* the overlay's SCSI ID: the machine's own commands */
	k = (u32)esp_cmd_dir(id, cdb, 6, (u8 *)f, len, &act, &st, DIR_OUT | DIR_BLIND);
	net_busy = 0; scsi_act = p; p = f->pos;
	if (k || st) {
		netlog[5]++;
		if (++nl_fail >= 8) { netlog[0] = 0; puts_("[netlog] off: 8 frames in a row not taken by the DaynaPORT\n"); }
		return;
	}
	nl_fail = 0; nl_seq++; netlog[2]++;
	if (magic == NL_ACRS) { if ((nl_coff += n) >= total) nl_cdone = nl_crash; }
	else if (magic == NL_ACNT) nl_cfr = frames_c;
	else { nl_parted = 0; nl_lost = 0; nl_sent = p + n; nl_tick = ticks_c; }
}
#endif

/* ---------------- serial link over Wi-Fi (docs/serial-midi.md "Serial link over Wi-Fi") ----------------
 * With HWINFO[48] bit 21 (Serial Options: Wi-Fi Link Peer) the modem port is a UDP link through the DaynaPORT:
 * serial.device unit 0, and Paula's serial port when it is on the modem port (cart/devices/serial.c, "Wi-Fi link"),
 * queue their bytes (sl_out, sl_sent) and take the bytes received (sl_ready, sl_give). The VIA1 tick calls serlink_tick
 * while serlink[0] is set; its commands go straight to the 53C96 as the network console's do (above), only while no
 * request holds macscsi.device's semaphore, with net_busy set while one is on the bus:
 *  - out: the bytes waiting, at most SL_DATA a frame, once SL_DATA of them wait or SL_WAIT ticks after the first one;
 *    WRITE(6) $0A, one Ethernet frame (at least 60 bytes);
 *  - in: READ(6) $08 with cdb[5] $80, one frame a command (BlueSCSI-v2 lib/SCSI2SD/src/firmware/network.c: "polled mode
 *    ... single packet"; 6-byte header, the frame, its CRC), every SL_POLL ticks and again at once after a frame, up to
 *    SL_RXN frames a tick, while the receive side has room for a frame (sl_ready); the DaynaPORT's reception is switched
 *    on at the start (command $0E, cdb[5] $80: it queues nothing before);
 *  - addresses: this end 169.254.x.y from the MAC as the network console's; the peer HWINFO[49] (IPv4, 0: any sender).
 *    Frames go to the peer's MAC and IPv4 once a frame of the link came from it (both learned from that frame), before
 *    that as Ethernet and IPv4 broadcasts. ARP requests for this end's address are answered (RFC 826), so a host's own
 *    UDP socket can send to it. Taken: UDP to port SL_PORT, to this end's address or as an Ethernet broadcast, from the
 *    peer (any sender when HWINFO[49] is 0), with both checksums right;
 *  - UDP port SL_PORT (6811) both ways; the datagram: 'ASLK', the sender's frame number (from 0 at its start), the bytes.
 *    A number after a gap counts the frames between as lost; one at or before the last taken (but 0: the peer started
 *    again) is dropped and counted.
 * serlink[] (diag.h D_SERLINK): [0] on, [1] the DaynaPORT's SCSI ID (~0: none), [2] frames sent, [3] frames taken,
 * [4] frames lost (gaps in the numbers), [5] frames dropped (repeated or out of order), [6] frames to the port not taken
 * (checksum, header, marker), [7] bytes sent, [8] bytes taken, [9] ARP answers, [10] READ(6) commands, [11] ticks that
 * found the bus held, [12] commands failed, [13] the peer's IPv4 as learned (0: none yet). */
#define SL_PORT  6811
#define SL_DATA  512                  /* bytes a frame at most */
#define SL_WAIT  4                    /* ticks the first waiting byte waits for more (1 ms at 3916.8 Hz) */
#define SL_POLL  8                    /* ticks between READ(6) commands while none brings a frame (2 ms) */
#define SL_RXN   4                    /* frames taken a tick at most */
#define SL_RXBUF 1536                 /* READ(6) allocation: 6-byte header, a frame of up to 1514 bytes, its CRC */
#define SL_MAGIC 0x41534C4B           /* 'ASLK' */
u32 sl_out(u8 *d, u32 max);           /* serial.c: up to max waiting bytes copied into d */
void sl_sent(u32 n);                  /* serial.c: n of them gone out */
int sl_ready(u32 max);                /* serial.c: room for a frame of max bytes */
void sl_give(const u8 *d, u32 n);     /* serial.c: bytes received */
struct sl_frame {                     /* m68k-elf: u16 and u32 aligned to 2 bytes, so no padding */
	u8 dst[6], src[6]; u16 type;                              /* Ethernet II */
	u8 vihl, tos; u16 tot, id, frag; u8 ttl, proto; u16 ipck; u8 sip[4], dip[4];   /* IPv4 */
	u16 sport, dport, ulen, uck;                              /* UDP */
	u32 magic, seq;
	u8 data[SL_DATA + 10];                                    /* + 10: a short frame padded to 60 bytes */
};
_Static_assert(__builtin_offsetof(struct sl_frame, data) == 50, "sl_frame: 14 + 20 + 8 + 8 bytes before the data");
u32 serlink[14] = { 0, ~0u };
extern volatile u32 ticks_c;          /* vecs.c: VIA1 ticks */
static struct sl_frame *sl_f;         /* exec memory, long-aligned (the blind transfer's long moves) */
static u8 *sl_a, *sl_rx;              /* an ARP answer (64 bytes, after sl_f); READ(6) data */
static u8 sl_pmac[6], sl_known, sl_pend, sl_got;   /* the peer's MAC, learned; bytes waiting; a frame taken */
static u32 sl_peer, sl_seq, sl_rseq, sl_t0, sl_tpoll;

/* one command of the link on the bus; 0 = done with GOOD status */
static int sl_cmd(const u8 *cdb, u8 *buf, u32 len, u32 *act, int dir)
{
	u32 k, p = scsi_act;                                      /* the overlay's SCSI ID: the machine's own commands */
	u8 st;
	net_busy = 1;
	k = (u32)esp_cmd_dir((int)serlink[1], cdb, 6, buf, len, act, &st, dir);
	net_busy = 0; scsi_act = p;
	if (k || st) { serlink[12]++; return -1; }
	return 0;
}

static int sl_write(u8 *b, u32 len)   /* the frame at b (long-aligned), len bytes */
{
	u8 cdb[6] = { 0x0A, 0, 0, 0, 0, 0 };
	u32 act;
	while (len < 60) b[len++] = 0;
	cdb[3] = (u8)(len >> 8); cdb[4] = (u8)len;
	return sl_cmd(cdb, b, len, &act, DIR_OUT | DIR_BLIND);
}

/* ARP (RFC 826) in frame f: a request for this end's address answered from sl_a */
static void sl_arp(const u8 *f, u32 n)
{
	const u8 *a = f + 14;
	u8 *r = sl_a;
	u32 i;
	if (n < 42 || a[0] || a[1] != 1 || a[2] != 8 || a[3] || a[4] != 6 || a[5] != 4 || a[6] || a[7] != 1) return;
	for (i = 0; i < 4; i++) if (a[24 + i] != sl_f->sip[i]) return;
	for (i = 0; i < 6; i++) { r[i] = a[8 + i]; r[6 + i] = sl_f->src[i]; r[22 + i] = sl_f->src[i]; r[32 + i] = a[8 + i]; }
	for (i = 0; i < 4; i++) { r[28 + i] = sl_f->sip[i]; r[38 + i] = a[14 + i]; }   /* this end; the asker */
	r[12] = 8; r[13] = 6;                                                 /* type ARP */
	r[14] = 0; r[15] = 1; r[16] = 8; r[17] = 0; r[18] = 6; r[19] = 4; r[20] = 0; r[21] = 2;   /* Ethernet, IPv4, reply */
	if (!sl_write(r, 42)) serlink[9]++;
}

/* a frame received (f, n bytes without the CRC) */
static void sl_in(const u8 *f, u32 n)
{
	const u8 *ip = f + 14, *u = f + 34;
	u32 tot, ulen, i, src, seq;
	int bc = 1;
	if (n < 14) { serlink[6]++; return; }
	if (f[12] == 8 && f[13] == 6) { sl_arp(f, n); return; }
	if (f[12] != 8 || f[13] || n < 50 || ip[0] != 0x45 || ip[9] != 17 || ((u[2] << 8) | u[3]) != SL_PORT) return;   /* other traffic */
	for (i = 0; i < 6; i++) if (f[i] != 0xFF) bc = 0;
	for (i = 0; !bc && i < 4; i++) if (ip[16 + i] != sl_f->sip[i]) return;   /* to another host */
	src = ((u32)ip[12] << 24) | ((u32)ip[13] << 16) | ((u32)ip[14] << 8) | ip[15];
	if (sl_peer && src != sl_peer) return;                                 /* not from the peer */
	tot = ((u32)ip[2] << 8) | ip[3]; ulen = ((u32)u[4] << 8) | u[5];
	if (tot < 36 || 14 + tot > n || ulen < 16 || ulen > tot - 20 || nl_sum(0, ip, 20) != 0xFFFF ||
	    ((u[6] | u[7]) && nl_sum(nl_sum(17 + ulen, ip + 12, 8), u, ulen) != 0xFFFF) ||
	    ((u[8] << 24) | (u[9] << 16) | (u[10] << 8) | u[11]) != SL_MAGIC) { serlink[6]++; return; }
	seq = ((u32)u[12] << 24) | ((u32)u[13] << 16) | ((u32)u[14] << 8) | u[15];
	if (sl_got && seq) {
		s32 d = (s32)(seq - sl_rseq - 1);
		if (d < 0) { serlink[5]++; return; }
		serlink[4] += (u32)d;
	}
	sl_got = 1; sl_rseq = seq;
	for (i = 0; i < 6; i++) sl_pmac[i] = f[6 + i];
	sl_known = 1; serlink[13] = src;
	serlink[3]++; serlink[8] += ulen - 16;
	sl_give(u + 16, ulen - 16);
}

/* VIA1 tick, IPL 6, while serlink[0] is set: a frame out when its bytes are due, then the frames that wait */
SMALL void serlink_tick(void)
{
	struct sl_frame *f = sl_f;
	u32 n, len, k, i;
	if (net_busy) return;
	if ((s16)W16((u32)devb->sem + 44) >= 0) { serlink[11]++; return; }
	n = sl_out(f->data, SL_DATA);
	if (!n) sl_pend = 0;
	else if (!sl_pend) { sl_pend = 1; sl_t0 = ticks_c; }
	if (n && (n >= SL_DATA || ticks_c - sl_t0 >= SL_WAIT)) {
		len = 50 + n;
		for (i = 0; i < 6; i++) f->dst[i] = sl_known ? sl_pmac[i] : 0xFF;
		for (i = 0; i < 4; i++) f->dip[i] = sl_known ? (u8)(serlink[13] >> (24 - 8 * i)) : 0xFF;
		f->tot = (u16)(len - 14); f->id = (u16)sl_seq; f->ipck = 0;
		f->ipck = (u16)~nl_sum(0, &f->vihl, 20);
		f->ulen = (u16)(len - 34); f->uck = 0; f->seq = sl_seq;
		k = (u16)~nl_sum(nl_sum(17 + len - 34, f->sip, 8), &f->sport, len - 34);
		f->uck = (u16)(k ? k : 0xFFFF);
		if (!sl_write((u8 *)f, len)) { sl_sent(n); sl_seq++; serlink[2]++; serlink[7] += n; sl_pend = n < SL_DATA ? 0 : 1; sl_t0 = ticks_c; }
	}
	if (ticks_c - sl_tpoll < SL_POLL) return;
	for (k = 0; k < SL_RXN && sl_ready(SL_DATA); k++) {
		static const u8 cdb[6] = { 0x08, 0, 0, SL_RXBUF >> 8, SL_RXBUF & 0xFF, 0x80 };
		u32 act = 0;
		sl_tpoll = ticks_c;
		serlink[10]++;
		if (sl_cmd(cdb, sl_rx, SL_RXBUF, &act, DIR_IN) || act < 6) break;
		len = ((u32)sl_rx[0] << 8) | sl_rx[1];
		if (!len) break;                                       /* nothing queued */
		if (len < 64 || len > act - 6) { serlink[6]++; continue; }
		sl_in(sl_rx + 6, len - 4);
		sl_tpoll -= SL_POLL;                                   /* a frame came: the next tick reads again */
	}
}

/* serial.c macser_close: the counters on the console */
COLD void serlink_log(void)
{
	static const char *const name[] = { "frames sent ", ", taken ", ", lost ", ", dropped ", ", not taken ", "; bytes sent ",
	                                    ", taken ", "; ARP answers ", ", READ(6) ", ", bus held ", ", failed " };
	static const u8 at[] = { 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12 };
	u32 i;
	puts_("[serlink] ");
	for (i = 0; i < sizeof at; i++) { puts_(name[i]); dec_(serlink[at[i]]); }
	puts_("\n");
}

/* scsi_init: with HWINFO[48] bit 21, the first DaynaPORT (dayna_mac), its reception on, the frame's fixed fields */
static COLD void serlink_find(void)
{
	static const u8 on[6] = { 0x0E, 0, 0, 0, 0, 0x80 };
	volatile u32 *hw = (volatile u32 *)0x00F7F000;
	struct sl_frame *f;
	u8 m[6];
	u32 i, act;
	int id;
	if (hw[0] != 0x414F5348 || !(hw[48] & 0x200000)) return;
	if ((id = dayna_mac(m)) < 0) { puts_("[serlink] no DaynaPORT: the modem port's Wi-Fi link stays off\n"); return; }
	if (!(f = (struct sl_frame *)AllocMem(sizeof *f + 68, MEMF_PUBLIC | MEMF_CLEAR)) || !(sl_rx = (u8 *)AllocMem(SL_RXBUF, MEMF_PUBLIC))) return;
	sl_f = f; sl_a = (u8 *)(((u32)(f + 1) + 3) & ~3u);
	serlink[1] = (u32)id;
	if (sl_cmd(on, 0, 0, &act, DIR_ANY)) { puts_("[serlink] DaynaPORT reception not switched on: the Wi-Fi link stays off\n"); return; }
	for (i = 0; i < 6; i++) f->src[i] = m[i];
	f->type = 0x0800; f->vihl = 0x45; f->ttl = 64; f->proto = 17;
	f->sip[0] = 169; f->sip[1] = 254; f->sip[2] = (u8)(1 + m[4] % 254); f->sip[3] = m[5];
	f->sport = f->dport = SL_PORT; f->magic = SL_MAGIC;
	sl_peer = hw[49];
	logf_("[serlink] DaynaPORT at id \001, MAC \002:\002:\002:\002:\002:\002, address ", id, m[0], m[1], m[2], m[3], m[4], m[5]);
	for (i = 0; i < 4; i++) { dec_(f->sip[i]); if (i < 3) puts_("."); }
	puts_(", peer ");
	if (!sl_peer) puts_("any");
	else for (i = 0; i < 4; i++) { dec_((sl_peer >> (24 - 8 * i)) & 0xFF); if (i < 3) puts_("."); }
	puts_(", UDP port 6811: the modem port's Wi-Fi link\n");
	serlink[0] = 1;
}

/* diagnostic table part (diag.h) */
#include "diag.h"
static const struct dx_ent dx_scsi[] = { DX_V(D_ESP_OK, esp_ok, DG_SCSI), DX_V(D_NBOOTVOL, nbootvol, DG_SCSI),
	DX_A(D_SERLINK, serlink, DG_SCSI), DX_A(D_DCACHE, dcache, DG_SCSI), { D_ESP_CLK, 2, 5, (unsigned int)&esp_clk, 2, DG_SCSI },
#ifndef RELEASE
	DX_A(D_NETLOG, netlog, DG_SCSI),
#endif
};
const struct dx_part dx_part_scsi = { dx_scsi, DX_N(dx_scsi) };
