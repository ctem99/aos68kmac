/* macfloppy.device: the floppy drive built into a Mac with a SWIM2 controller, unit 0, with the commands of trackdisk.device.
 * It reads and writes MFM disks of 1.44 MB (18 sectors a track side) and 720 KB (9), formats the former, and reads and writes the GCR disks of
 * 800 KB of older Macs (12 to 8 sectors a track side, gcr.c). Those have no fixed number of sectors a track, so their geometry is one track
 * of 1600 sectors; their 12 tag bytes a sector are not handed on and are written as 0.
 * - The first OpenDevice looks for the chip and the drive (swim2.c swim_probe) and fails with TDERR_BadUnitNum where there is none; only then
 *   the unit's task is made. The task does all the work, its waits above 1 ms go through timer.device; it stays until the system ends.
 * - Offset and length are multiples of 512 bytes inside the disk, else IOERR_BADLENGTH; no disk: TDERR_DiskChanged; protected: TDERR_WriteProt.
 * - Reading: one track side is kept, and whatever sector of it comes by until the ones asked for are there is taken.
 *   A sector that does not come right in 4 revolutions gets a new seek from track 0 and 4 more.
 * - Writing goes straight to the disk, so CMD_UPDATE has nothing to do. The motor stops 2 s after the last access to the disk, whatever TD_MOTOR said.
 * - The drive tells of no disk change by itself: its "disk in" line is looked at before each access and every 2 s while the device is
 *   open and the motor stands. TD_CHANGENUM counts, the interrupts of TD_ADDCHANGEINT and TD_REMOVE are caused.
 * Offsets: exec/io.h (IOStdReq), exec/ports.h, exec/tasks.h, exec/libraries.h, devices/timer.h, devices/trackdisk.h; NSCMD_*: New Style
 * Device definition (NSDEVTYPE_TRACKDISK, 64-bit commands with the offset's high half in io_Actual). */
#include "swim2.h"

extern u32 lvo_call(u32 base, s32 lvo, u32 *regs);
extern void task_entry(void);
extern const char devname[];

#define SYSBASE (*(volatile u32 *)4)
#define B(p, o)  (*(volatile u8 *)((u32)(p) + (o)))
#define W(p, o)  (*(volatile u16 *)((u32)(p) + (o)))
#define L(p, o)  (*(volatile u32 *)((u32)(p) + (o)))

/* exec LVOs (exec/exec_lib.fd) */
#define LVO_Disable      (-120)
#define LVO_Enable       (-126)
#define LVO_Forbid       (-132)
#define LVO_Permit       (-138)
#define LVO_Cause        (-180)
#define LVO_AllocMem     (-198)
#define LVO_FreeMem      (-210)
#define LVO_AddTail      (-246)
#define LVO_Remove       (-252)
#define LVO_AddTask      (-282)
#define LVO_FindTask     (-294)
#define LVO_Wait         (-318)
#define LVO_Signal       (-324)
#define LVO_AllocSignal  (-330)
#define LVO_PutMsg       (-366)
#define LVO_GetMsg       (-372)
#define LVO_ReplyMsg     (-378)
#define LVO_OpenDevice   (-444)
#define LVO_DoIO         (-456)
#define LVO_SendIO       (-462)
#define LVO_CopyMem      (-624)
#define LVO_ReadEClock   (-60)          /* of timer.device */

/* IOStdReq, IOExtTD */
#define IO_DEVICE   20
#define IO_UNIT     24
#define IO_COMMAND  28
#define IO_FLAGS    30
#define IO_ERROR    31
#define IO_ACTUAL   32
#define IO_LENGTH   36
#define IO_DATA     40
#define IO_OFFSET   44
#define IOTD_COUNT  48
#define IOTD_SECLABEL 52
#define IOF_QUICK   1

#define IOERR_OPENFAIL   (-1)
#define IOERR_ABORTED    (-2)
#define IOERR_NOCMD      (-3)
#define IOERR_BADLENGTH  (-4)
#define TDERR_NotSpecified 20
#define TDERR_NoSecHdr   21
#define TDERR_BadHdrSum  24
#define TDERR_BadSecSum  25
#define TDERR_WriteProt  28
#define TDERR_DiskChanged 29
#define TDERR_SeekError  30
#define TDERR_NoMem      31
#define TDERR_BadUnitNum 32
#define TDERR_BadDriveType 33

enum { CMD_RESET = 1, CMD_READ, CMD_WRITE, CMD_UPDATE, CMD_CLEAR, CMD_STOP, CMD_START, CMD_FLUSH,
       TD_MOTOR, TD_SEEK, TD_FORMAT, TD_REMOVE, TD_CHANGENUM, TD_CHANGESTATE, TD_PROTSTATUS, TD_RAWREAD, TD_RAWWRITE,
       TD_GETDRIVETYPE, TD_GETNUMTRACKS, TD_ADDCHANGEINT, TD_REMCHANGEINT, TD_GETGEOMETRY, TD_EJECT,
       TD_READ64, TD_WRITE64, TD_SEEK64, TD_FORMAT64 };
#define TDF_EXTCOM         0x8000
#define NSCMD_DEVICEQUERY  0x4000
#define NSCMD_TD_READ64    0xC000       /* to $C003: the order of TD_READ64 to TD_FORMAT64 */

static const u16 nsd_cmds[] = { CMD_RESET, CMD_READ, CMD_WRITE, CMD_UPDATE, CMD_CLEAR, CMD_STOP, CMD_START, CMD_FLUSH,
	TD_MOTOR, TD_SEEK, TD_FORMAT, TD_REMOVE, TD_CHANGENUM, TD_CHANGESTATE, TD_PROTSTATUS, TD_GETDRIVETYPE, TD_GETNUMTRACKS,
	TD_ADDCHANGEINT, TD_REMCHANGEINT, TD_GETGEOMETRY, TD_EJECT, TD_READ64, TD_WRITE64, TD_SEEK64, TD_FORMAT64,
	0x8002, 0x8003, 0x8004, 0x8005, 0x8009, 0x800A, 0x800B,
	NSCMD_DEVICEQUERY, 0xC000, 0xC001, 0xC002, 0xC003, 0 };

/* the task's signals: a new task has 16 to 31 free (exec/tasks.h SIGB_*, the lower ones are the system's) */
#define SIG_UNIT  16                    /* a request */
#define SIG_WAIT  17                    /* timer.device: the wait inside a request */
#define SIG_TICK  18                    /* timer.device: motor and disk are looked after */
#define SIG_WAKE  19                    /* the device was opened */

#define TASKSIZE  92
#define STACKSIZE 6144
#define SIDEBYTES (MAXSECS * SECSIZE)
#define IDLETICKS 4                     /* of 500 ms: the motor stops */
#define REV4      (VIA_HZ * 4 / 5)      /* 4 revolutions at 300 rpm */
#define SETTLE    30000                 /* us after the last step (hwprobe/floppy.c step_to) */
#define STEADY    600000                /* us from ready until the speed is right to 1.5 %, for writing (SonyUtil.a PowerUp) */
#define GCRSECS   1600                  /* sectors of an 800 KB disk */

/* struct TDU_PublicUnit (devices/trackdisk.h): programs read the change count and the track there */
struct pubunit {
	u8  port[34];                       /* struct Unit: its message port */
	u8  flags, pad;
	u16 opencnt;
	u16 comp01, comp10, comp11;
	u32 stepdelay, settledelay;
	u8  retrycnt, pubflags;
	u16 currtrk;
	u32 calibratedelay;
	u32 counter;                        /* the change number */
};

static struct pubunit unit;
static u8 waitport[34], tickport[34], waitio[40], tickio[40];
static u32 changelist[4];               /* struct List of the TD_ADDCHANGEINT requests */
static u32 removeint;                   /* TD_REMOVE's struct Interrupt */
static u32 task, buf;                   /* the task and the kept track side, one piece of memory */
static u32 opens;                       /* lib_OpenCnt */

/* the task's own */
static u8  disk, secs, motor, selected, ticking, wrote;   /* secs: sectors a side, 0 = not known yet */
static u8  gcr;                         /* the disk is one of 800 KB; changes only while the motor stands, or with set_mode */
static u8  unsteady;                    /* the motor has started and nothing was written since */
static u8  idle;
static s32 cyl;                         /* where the head is, -1 = not known */
static u32 kept, valid;                 /* the kept track side (2 * cylinder + side) and its good sectors, bit n: sector n + 1 */

#define NOINLINE __attribute__((noinline))
static NOINLINE u32 ex(s32 lvo, u32 d0, u32 d1, u32 a0, u32 a1)
{
	u32 r[6];
	r[0] = d0; r[1] = d1; r[2] = a0; r[3] = a1; r[4] = 0; r[5] = 0;
	return lvo_call(SYSBASE, lvo, r);
}
static void copy(u32 from, u32 to, u32 n) { ex(LVO_CopyMem, n, 0, from, to); }

static void newlist(u32 l) { L(l, 0) = l + 4; L(l, 4) = 0; L(l, 8) = l; }
static void newport(void *p, u32 sig)
{
	B(p, 8) = 4;                                                        /* NT_MSGPORT, PA_SIGNAL */
	B(p, 14) = 0; B(p, 15) = sig; L(p, 16) = task;
	newlist((u32)p + 20);
}

/* ------------------------------------------------------------ time */
static void timer(void *io, u32 us)
{
	W(io, IO_COMMAND) = 9;                                              /* TR_ADDREQUEST: tv_secs, tv_micro */
	B(io, IO_FLAGS) = 0;
	L(io, 32) = us / 1000000; L(io, 36) = us % 1000000;
}
/* tells op the time since *last, by timer.device's E clock, 6 s at most, together with timer 2; *last = now. An interrupt between the two
 * readings has them made again. */
static NOINLINE void lap(struct format_op *op, u32 *last)
{
	u32 now[2], r[6], freq, d;
	u16 t;
	do {
		r[2] = (u32)now;                                                /* a0 */
		t = swim_time();
		freq = lvo_call(L(waitio, IO_DEVICE), LVO_ReadEClock, r);
	} while ((u16)(t - swim_time()) > VIA_HZ / 1000 * 2);
	d = now[1] - *last;
	*last = now[1];
	swim_passed(op, (d < 5000000 ? d : 5000000) * (VIA_HZ / 1000) / (freq / 1000), t);
}
static NOINLINE void wait_us(u32 us) { timer(waitio, us); ex(LVO_DoIO, 0, 0, 0, (u32)waitio); }
static void tick(void)
{
	if (ticking) return;
	if (!motor && !opens) { secs = 0; gcr = 0; valid = 0; return; }     /* nobody looks: the next opener may find another disk */
	timer(tickio, motor ? 500000 : 2000000);
	ex(LVO_SendIO, 0, 0, 0, (u32)tickio);
	ticking = 1;
}

/* ------------------------------------------------------------ the drive */
/* the drive ignores a change of head for 750 us after a write (mFmtTrack), and most lines need head select: 1 ms before anything else */
static void after_write(void) { if (wrote) { wrote = 0; wait_us(1000); } }
static NOINLINE void select_drive(int on)
{
	if (selected == on) return;
	after_write();
	swim_select(on);
	selected = on;
}
static NOINLINE int line(u32 code) { after_write(); select_drive(1); return swim_line(code); }
static NOINLINE void action(u32 code) { after_write(); select_drive(1); swim_action(code); }

static void notify(void)
{
	u32 n;
	ex(LVO_Forbid, 0, 0, 0, 0);
	if (removeint) ex(LVO_Cause, 0, 0, 0, removeint);
	for (n = changelist[0]; L(n, 0); n = L(n, 0)) ex(LVO_Cause, 0, 0, 0, L(n, IO_DATA));
	ex(LVO_Permit, 0, 0, 0, 0);
}
static void motor_off(void)
{
	if (motor) action(A_MOTOROFF);
	motor = 0;
	select_drive(0);
}
static void disk_is(int in)
{
	if (in == disk) return;
	disk = in; secs = 0; valid = 0;
	unit.counter++;
	motor_off();                                                        /* it starts again set up for MFM */
	gcr = 0;
	notify();
}
static NOINLINE int check_disk(void) { disk_is(line(L_DISKIN)); return disk; }

static int until(u32 code, u32 us, u32 step)
{
	for (;;) {
		if (line(code)) return 1;
		if (us < step) return 0;
		wait_us(step); us -= step;
	}
}
/* chip and drive for the kind of disk, and the motor on; a drive that never reports ready is used all the same: what is on the disk decides */
static void set_mode(void)
{
	swim_mode(gcr);
	action(gcr ? A_GCR : A_MFM);
	action(A_MOTORON);
	motor = 1; unsteady = 1;
	wait_us(75000);                                                     /* SonyUtil.a PowerUp */
	until(L_READY, 1500000, 20000);
}
static NOINLINE void motor_on(void)
{
	idle = 0;
	if (!motor) set_mode();
}
/* before writing */
static void motor_steady(void)
{
	motor_on();
	if (unsteady) wait_us(STEADY);
	unsteady = 0;
}

static void step(void)
{
	u32 n;
	action(A_STEP);
	wait_us(200);
	for (n = 0; n < 20 && line(L_STEPPING); n++) wait_us(1000);
}
/* a new cylinder: the head comes to rest, and in another zone of a GCR disk the motor to another speed (SonyUtil.a SeekEnd1) */
static void settle(void) { wait_us(SETTLE); if (gcr) until(L_READY, 1000000, 10000); }
static int recalibrate(void)
{
	u32 n;
	action(A_DIROUT);
	for (n = 0; n < 85 && !line(L_TRACK0); n++) step();
	if (n == 85) { cyl = -1; return TDERR_SeekError; }
	settle();
	cyl = 0; unit.currtrk = 0;
	return 0;
}
static NOINLINE int seek(s32 to)
{
	int err;
	if (cyl < 0 && (err = recalibrate())) return err;
	if (cyl == to) return 0;
	action(to > cyl ? A_DIRIN : A_DIROUT);
	while (cyl != to) { step(); cyl += to > cyl ? 1 : -1; }
	unit.currtrk = to * 2;
	settle();
	return 0;
}

/* ------------------------------------------------------------ sectors */
static int td_error(int r)
{
	switch (r) {
	case SW_HDRCRC: return TDERR_BadHdrSum;
	case SW_CYL: return TDERR_SeekError;
	case SW_NODATA: case SW_DATCRC: return TDERR_BadSecSum;
	case SW_UNDERRUN: return TDERR_NotSpecified;
	}
	return TDERR_NoSecHdr;
}

/* the sectors of a track side; GCR: 12 in the first 16 cylinders, one less in each 16 that follow */
static u32 side_secs(u32 trk) { return gcr ? 12 - (trk >> 5) : secs; }

/* read into, or write from, `p` until the sectors `need` of a track side are done; reading takes every sector of `take` on the way.
 * *done gets a bit for each one moved */
static int transfer(u32 trk, u32 need, u32 take, u32 p, int write, u32 *done)
{
	struct sector_op op;
	u32 pass, ticks;
	int err = 0, r, worst;
	op.cyl = trk >> 1; op.side = trk & 1; op.n = side_secs(trk); op.write = write; op.buf = (u8 *)p;
	for (pass = 0; pass < 2; pass++) {
		if (pass) cyl = -1;
		if ((err = seek(trk >> 1))) return err;
		if (wrote && !write) after_write();
		worst = SW_NOHDR;
		for (ticks = 0; ticks < REV4; ticks += op.ticks) {
			op.want = (need | take) & ~*done;
			r = swim_sector(&op);
			if (write && r != SW_SKIP) wrote = 1;
			if (r == SW_OK) *done |= 1u << (op.sec - 1);
			else if (r != SW_SKIP && r != SW_NOHDR) worst = r;
			if (!(need & ~*done)) return 0;
		}
		err = td_error(worst);
	}
	return err;
}

/* 18 sectors on an HD disk, 9 on another one with an MFM address field at cylinder 0, else the GCR disk of 800 KB, whose address fields say
 * that it has two sides (fmt2Byte $22, a disk of 400 KB $02) */
static int identify(void)
{
	struct sector_op op;
	u32 ticks;
	int err;
	if (secs) return 0;
	if (line(L_HD)) { secs = 18; return 0; }
	motor_on();
	if ((err = seek(0))) return err;
	op.cyl = 0; op.side = 0; op.write = 0; op.want = 0; op.buf = 0;
	for (;;) {
		for (ticks = 0; ticks < REV4; ticks += op.ticks)
			if (swim_sector(&op) == SW_SKIP && (!gcr || op.format & 0x20)) { secs = gcr ? 12 : 9; return 0; }
		if (gcr) break;
		gcr = 1;
		set_mode();
	}
	motor_off();
	gcr = 0;
	return TDERR_NoSecHdr;
}

static u32 total(void) { return gcr ? GCRSECS : CYLS * SIDES * secs; }
/* the track side of a sector of the disk, and the sector's place there */
static u32 locate(u32 sec, u32 *first)
{
	u32 trk = 0;
	if (gcr) for (; sec >= 32 * side_secs(trk); trk += 32) sec -= 32 * side_secs(trk);
	*first = sec % side_secs(trk);
	return trk + sec / side_secs(trk);
}
static u32 mask(u32 first, u32 n) { return ((1u << n) - 1) << first; }
static void keep(u32 trk) { if (kept != trk) { kept = trk; valid = 0; } }

/* sectors of one track side, through the kept one */
static int read_side(u32 trk, u32 first, u32 n, u32 p)
{
	u32 need = mask(first, n);
	int err = 0;
	keep(trk);
	if (need & ~valid) {
		motor_on();
		err = transfer(trk, need, mask(0, side_secs(trk)), buf, 0, &valid);
	}
	if (!err) copy(buf + first * SECSIZE, p, n * SECSIZE);
	return err;
}
static int write_side(u32 trk, u32 first, u32 n, u32 p)
{
	u32 need = mask(first, n), done = 0;
	int err;
	keep(trk);
	valid &= ~need;
	copy(p, buf + first * SECSIZE, n * SECSIZE);
	motor_steady();
	err = transfer(trk, need, 0, buf, 1, &done);
	valid |= done;
	return err;
}
/* one track side written new and read back */
static int format_side(u32 trk, u32 p)
{
	struct format_op op;
	u32 check, done, i, try, time;
	int err = 0;
	if (!(check = ex(LVO_AllocMem, SIDEBYTES, 1, 0, 0))) return TDERR_NoMem;    /* MEMF_PUBLIC */
	kept = trk; valid = 0;
	copy(p, buf, SIDEBYTES);
	op.cyl = trk >> 1; op.side = trk & 1; op.buf = (u8 *)buf;
	motor_steady();
	for (try = 0; try < 2; try++) {
		if (try) cyl = -1;
		if ((err = seek(trk >> 1))) break;
		after_write();
		op.written = 0; op.turn = 0; op.lost = 0; op.last = 0;
		lap(&op, &time);
		op.pos = 0; op.spent = 0; op.begun = 0;
		for (; (err = swim_format(&op)) == SW_SKIP; lap(&op, &time)) if (op.rest) wait_us(op.rest);
		wrote = 1;
		if (err) { err = td_error(err); continue; }
		done = 0;
		if ((err = transfer(trk, mask(0, secs), 0, check, 0, &done))) continue;
		for (i = 0; i < SIDEBYTES && L(buf, i) == L(check, i); i += 4) ;
		if (i == SIDEBYTES) { valid = mask(0, secs); break; }
		err = TDERR_BadSecSum;
	}
	ex(LVO_FreeMem, SIDEBYTES, 0, 0, check);
	return err;
}

static int transfer_io(u32 io, u32 cmd)
{
	u32 off = L(io, IO_OFFSET), len = L(io, IO_LENGTH), p = L(io, IO_DATA), at, n, first, size, trk;
	int err;
	L(io, IO_ACTUAL) = 0;
	if ((err = identify())) return err;
	size = total() * SECSIZE;
	if ((off | len) & (SECSIZE - 1) || off > size || len > size - off) return IOERR_BADLENGTH;
	if (cmd != CMD_READ && line(L_WPROT)) return TDERR_WriteProt;
	if (cmd == TD_FORMAT) {
		if (secs != 18) return TDERR_BadDriveType;
		if (off % SIDEBYTES || len % SIDEBYTES) return IOERR_BADLENGTH;
	}
	for (at = off / SECSIZE, len /= SECSIZE; len; at += n, len -= n, p += n * SECSIZE) {
		trk = locate(at, &first);
		n = side_secs(trk) - first;
		if (n > len) n = len;
		if (!line(L_DISKIN)) { disk_is(0); return TDERR_DiskChanged; }
		err = cmd == CMD_READ ? read_side(trk, first, n, p) :
			cmd == CMD_WRITE ? write_side(trk, first, n, p) : format_side(trk, p);
		if (err) return err;
		L(io, IO_ACTUAL) += n * SECSIZE;
	}
	return 0;
}

/* Sony.a: head to cylinder 40, motor off, 200 ms, eject; the drive stays selected until the disk is out, 3 s at most */
static int eject(void)
{
	int out;
	if (!check_disk()) return TDERR_DiskChanged;
	motor_on();
	seek(40);
	action(A_MOTOROFF);
	motor = 0;
	wait_us(200000);
	action(A_EJECT);
	for (out = 0; out < 30 && line(L_DISKIN); out++) wait_us(100000);
	wait_us(1000);
	if (line(L_DISKIN)) return TDERR_NotSpecified;
	disk_is(0);
	return 0;
}

/* ------------------------------------------------------------ requests */
static void reply(u32 io, int err) { B(io, IO_ERROR) = err; ex(LVO_ReplyMsg, 0, 0, 0, io); }

static int geometry(u32 io)
{
	u32 g = L(io, IO_DATA);
	int err;
	if (L(io, IO_LENGTH) < 32) return IOERR_BADLENGTH;
	if (!check_disk()) return TDERR_DiskChanged;
	if ((err = identify())) return err;
	L(g, 0) = SECSIZE; L(g, 4) = total();
	if (gcr) { L(g, 8) = 1; L(g, 12) = GCRSECS; L(g, 16) = 1; L(g, 20) = GCRSECS; }
	else { L(g, 8) = CYLS; L(g, 12) = SIDES * secs; L(g, 16) = SIDES; L(g, 20) = secs; }
	L(g, 24) = 1;                                                       /* dg_BufMemType: MEMF_PUBLIC */
	B(g, 28) = 0; B(g, 29) = 1; W(g, 30) = 0;                           /* DG_DIRECT_ACCESS, DGF_REMOVABLE */
	L(io, IO_ACTUAL) = 32;
	return 0;
}

static int perform(u32 io)
{
	u32 cmd = W(io, IO_COMMAND), q, i;
	int err = 0, ext = 0;
	if (cmd >= NSCMD_TD_READ64 && cmd <= NSCMD_TD_READ64 + 3) cmd = cmd - NSCMD_TD_READ64 + TD_READ64;
	if (cmd >= TD_READ64 && cmd <= TD_FORMAT64) {
		static const u8 plain[4] = { CMD_READ, CMD_WRITE, TD_SEEK, TD_FORMAT };
		if (L(io, IO_ACTUAL)) return IOERR_BADLENGTH;                   /* the offset's high half */
		cmd = plain[cmd - TD_READ64];
	} else if (cmd & TDF_EXTCOM) {
		cmd &= ~TDF_EXTCOM;
		if (!(cmd >= CMD_READ && cmd <= CMD_CLEAR) && !(cmd >= TD_MOTOR && cmd <= TD_FORMAT)) return IOERR_NOCMD;
		check_disk();
		if (unit.counter > L(io, IOTD_COUNT)) return TDERR_DiskChanged;
		ext = 1;
	}
	switch (cmd) {
	case CMD_READ: case CMD_WRITE: case TD_FORMAT:
		if (!check_disk()) return TDERR_DiskChanged;
		err = transfer_io(io, cmd);
		if (!err && ext && cmd == CMD_READ && (q = L(io, IOTD_SECLABEL)))
			for (i = 0; i < L(io, IO_LENGTH) / SECSIZE * 16; i++) B(q, i) = 0;  /* sector labels: MFM disks have none, tags are none */
		return err;
	case CMD_CLEAR: valid = 0; return 0;
	case CMD_RESET: case CMD_UPDATE: case CMD_STOP: case CMD_START: return 0;
	case CMD_FLUSH:
		while ((q = ex(LVO_GetMsg, 0, 0, (u32)&unit, 0))) reply(q, IOERR_ABORTED);
		return 0;
	case TD_MOTOR:
		i = motor;
		if (!L(io, IO_LENGTH)) motor_off();
		else if (!check_disk()) return TDERR_DiskChanged;
		else motor_on();
		L(io, IO_ACTUAL) = i;
		return 0;
	case TD_SEEK:
		if (!check_disk()) return TDERR_DiskChanged;
		if ((err = identify())) return err;
		if (L(io, IO_OFFSET) >= total() * SECSIZE) return IOERR_BADLENGTH;
		motor_on();
		return seek(locate(L(io, IO_OFFSET) / SECSIZE, &i) >> 1);
	case TD_CHANGENUM: check_disk(); L(io, IO_ACTUAL) = unit.counter; return 0;
	case TD_CHANGESTATE: L(io, IO_ACTUAL) = check_disk() ? 0 : 0xFF; return 0;
	case TD_PROTSTATUS:
		if (!check_disk()) return TDERR_DiskChanged;
		L(io, IO_ACTUAL) = line(L_WPROT) ? 0xFF : 0;
		return 0;
	case TD_GETDRIVETYPE:                                               /* DRIVE3_5_150RPM for an HD disk, else DRIVE3_5 */
		L(io, IO_ACTUAL) = check_disk() && line(L_HD) ? 3 : 1;
		return 0;
	case TD_GETNUMTRACKS: L(io, IO_ACTUAL) = CYLS * SIDES; return 0;
	case TD_GETGEOMETRY: return geometry(io);
	case TD_EJECT: return eject();                                      /* io_Length 0 would load: this drive cannot, so it ejects too */
	case NSCMD_DEVICEQUERY:
		if (L(io, IO_LENGTH) < 16) return IOERR_BADLENGTH;
		q = L(io, IO_DATA);
		L(q, 0) = 0; L(q, 4) = 16; W(q, 8) = 5; W(q, 10) = 0;           /* NSDEVTYPE_TRACKDISK */
		L(q, 12) = (u32)nsd_cmds;
		L(io, IO_ACTUAL) = 16;
		return 0;
	}
	return IOERR_NOCMD;
}

static void on_tick(void)
{
	if (!motor) { if (opens) check_disk(); }
	else if (++idle >= IDLETICKS) motor_off();
}

void mf_task(void)
{
	u32 io, i;
	for (i = SIG_UNIT; i <= SIG_WAKE; i++) ex(LVO_AllocSignal, i, 0, 0, 0);
	disk = line(L_DISKIN);
	for (;;) {
		if (ex(LVO_GetMsg, 0, 0, (u32)tickport, 0)) { ticking = 0; on_tick(); }
		if ((io = ex(LVO_GetMsg, 0, 0, (u32)&unit, 0))) {
			int err = perform(io);
			if (err > 0 && err != TDERR_WriteProt && err != TDERR_BadDriveType) motor_off();
			reply(io, err);
			continue;
		}
		if (!motor) select_drive(0);
		tick();
		ex(LVO_Wait, 1u << SIG_UNIT | 1u << SIG_TICK | 1u << SIG_WAKE, 0, 0, 0);
	}
}

/* ------------------------------------------------------------ the device's vectors (device.S), in the caller's task */
/* no Wait here: OpenDevice runs under Forbid, and a second opener must find the unit finished */
static int start(void)
{
	u32 mem = ex(LVO_AllocMem, TASKSIZE + STACKSIZE + SIDEBYTES, 0x10001, 0, 0), stk, i, r[6];   /* MEMF_PUBLIC | MEMF_CLEAR */
	if (!mem) return 0;
	r[0] = 0; r[1] = 0; r[2] = (u32)"timer.device"; r[3] = (u32)waitio; r[4] = 0; r[5] = 0;      /* UNIT_MICROHZ */
	task = mem;
	newport(&unit, SIG_UNIT); newport(waitport, SIG_WAIT); newport(tickport, SIG_TICK);
	L(waitio, 14) = (u32)waitport; W(waitio, 18) = sizeof waitio;
	if (lvo_call(SYSBASE, LVO_OpenDevice, r)) {
		task = 0;
		ex(LVO_FreeMem, TASKSIZE + STACKSIZE + SIDEBYTES, 0, 0, mem);
		return 0;
	}
	for (i = 0; i < sizeof tickio; i += 2) W(tickio, i) = W(waitio, i);
	L(tickio, 14) = (u32)tickport;
	newlist((u32)changelist);
	unit.retrycnt = 8; unit.stepdelay = 200; unit.settledelay = SETTLE;
	cyl = -1;
	buf = mem + TASKSIZE + STACKSIZE;
	stk = mem + TASKSIZE;
	B(mem, 8) = 1; B(mem, 9) = 5;                                       /* NT_TASK, priority 5 */
	L(mem, 10) = (u32)devname;
	L(mem, 58) = stk; L(mem, 62) = stk + STACKSIZE; L(mem, 54) = stk + STACKSIZE;    /* tc_SPLower, tc_SPUpper, tc_SPReg */
	newlist(mem + 74);                                                  /* tc_MemEntry */
	r[2] = 0; r[3] = mem; r[4] = (u32)task_entry; r[5] = 0;             /* a1 task, a2 initial PC, a3 final PC (0: exec's) */
	lvo_call(SYSBASE, LVO_AddTask, r);
	return 1;
}

void mf_open(u32 dev, u32 io, u32 num)
{
	int err = 0;
	if (num) err = TDERR_BadUnitNum;
	else if (!task) err = !swim_probe() ? TDERR_BadUnitNum : !start() ? IOERR_OPENFAIL : 0;
	B(io, IO_ERROR) = err;
	if (err) { L(io, IO_DEVICE) = 0xFFFFFFFF; L(io, IO_UNIT) = 0xFFFFFFFF; return; }
	L(io, IO_UNIT) = (u32)&unit;
	W(dev, 32)++;                                                       /* lib_OpenCnt */
	B(dev, 14) &= (u8)~8;                                               /* LIBF_DELEXP */
	unit.opencnt = opens = W(dev, 32);
	ex(LVO_Signal, 1u << SIG_WAKE, 0, 0, task);
}
void mf_close(u32 dev, u32 io)
{
	L(io, IO_DEVICE) = 0xFFFFFFFF; L(io, IO_UNIT) = 0xFFFFFFFF;
	W(dev, 32)--;
	unit.opencnt = opens = W(dev, 32);
}
/* unloaded only as long as no drive was found: the unit's task stays */
u32 mf_expunge(u32 dev)
{
	u32 seg = L(dev, 34);                                               /* device.S mf_SegList */
	if (task || W(dev, 32)) return 0;
	ex(LVO_Remove, 0, 0, 0, dev);
	ex(LVO_FreeMem, W(dev, 16) + W(dev, 18), 0, 0, dev - W(dev, 16));   /* lib_NegSize, lib_PosSize */
	return seg;
}

/* the change interrupts are entered at once: TD_REMCHANGEINT comes with the very request that is on the list, which must not be linked into the
 * unit's port. A TD_ADDCHANGEINT request is not replied */
void mf_beginio(u32 io)
{
	u32 cmd = W(io, IO_COMMAND);
	B(io, IO_ERROR) = 0;
	B(io, 8) = 5;                                                       /* NT_MESSAGE: not done yet, for CheckIO */
	if (cmd == TD_ADDCHANGEINT || cmd == TD_REMCHANGEINT || cmd == TD_REMOVE) {
		ex(LVO_Forbid, 0, 0, 0, 0);
		if (cmd == TD_ADDCHANGEINT) { B(io, IO_FLAGS) &= (u8)~IOF_QUICK; ex(LVO_AddTail, 0, 0, (u32)changelist, io); }
		else if (cmd == TD_REMCHANGEINT) ex(LVO_Remove, 0, 0, 0, io);
		else removeint = L(io, IO_DATA);
		ex(LVO_Permit, 0, 0, 0, 0);
		if (cmd != TD_ADDCHANGEINT && !(B(io, IO_FLAGS) & IOF_QUICK)) reply(io, 0);
		return;
	}
	B(io, IO_FLAGS) &= (u8)~IOF_QUICK;
	ex(LVO_PutMsg, 0, 0, (u32)&unit, io);
}
/* a request that waits in the queue is taken out; the one being worked on ends by itself */
u32 mf_abortio(u32 io)
{
	u32 n, found = 0;
	ex(LVO_Disable, 0, 0, 0, 0);
	for (n = L(&unit, 20); L(n, 0); n = L(n, 0))
		if (n == io) { ex(LVO_Remove, 0, 0, 0, io); found = 1; break; }
	ex(LVO_Enable, 0, 0, 0, 0);
	if (!found) return (u32)-1;
	reply(io, IOERR_ABORTED);
	return 0;
}
