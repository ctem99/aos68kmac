/* The SWIM2 floppy controller and the SuperDrive behind it, MFM side: the chip has no DMA and its FIFO holds two bytes of
 * 16 us each, so a field is moved by polling at interrupt level 7, one sector a call (device.S super_call).
 * Sequences: Apple's .Sony driver, SonyMFM.a (named by routine below) and Sony.a, checked against MAME swim2.cpp and mfloppy.cpp.
 * Every wait has a limit, by VIA1 timer 2 or by count. */
#include "swim2.h"

extern u32 super_call(u32 (*fn)(u32), u32 arg);

#define SWIM   0x50F1E000u              /* registers $200 apart, the read side at +$1000 */
#define VIA1   0x50F00000u
enum { DATA, MARK, CRC, PARAM, PHASE, SETUP, MODE0, MODE1 };            /* written; MODE0 clears mode bits, MODE1 sets them */
enum { R_DATA, R_MARK, R_ERROR, R_PARAM, R_PHASE, R_SETUP, R_MODE, R_HAND };
#define ORA    (*(volatile u8 *)(VIA1 + 0x1E00))                        /* port A without handshake */
#define ORA_HEADSEL 0x20

/* mode bits */
#define M_CLFIFO 0x01                   /* empties the FIFO while set */
#define M_ACTION 0x08
#define M_WRITE  0x10
#define M_HDSEL  0x20
/* handshake bits */
#define H_MARK   0x01
#define H_CRCNZ  0x02
#define H_SENSE  0x08                   /* the drive's line, 0 = asserted */
#define H_ERROR  0x20
#define H_READY  0x80                   /* reading: a byte is there; writing: there is room for one */

#define SETUP_MFM  0x20
#define SETUP_FAST 0x08                 /* the chip's clock is 32 MHz, not 16 */

#define US(us) ((us) * (VIA_HZ / 1000) / 1000 + 1)                      /* in timer 2 ticks, rounded up */

/* the nop makes a write reach the chip before the next access (NonSerializedIO in SonyMFM.a) */
static inline void wr(u32 reg, u8 v) { *(volatile u8 *)(SWIM + reg * 0x200) = v; __asm__ volatile ("nop"); }
static inline u8 rd(u32 reg) { return *(volatile u8 *)(SWIM + 0x1000 + reg * 0x200); }

/* timer 2 counts down and is read only, the system's clock uses it too; the high byte is read again as the low one wraps */
static u16 t2(void)
{
	volatile u8 *lo = (volatile u8 *)(VIA1 + 0x1000), *hi = (volatile u8 *)(VIA1 + 0x1200);
	u8 h = *hi, l = *lo, h2 = *hi;
	if (h != h2) l = *lo;
	return (u16)(h2 << 8 | l);
}
static inline u16 since(u16 start) { return (u16)(start - t2()); }
static void delay(u16 ticks) { u16 t = t2(); while (since(t) < ticks) ; }

/* ------------------------------------------------------------ the drive's actions and lines (mAdrDisk, mPulse, mSense) */
static void address(u32 code)
{
	wr(PHASE, 0xF3);                                                    /* phases 0 and 1 are high while head select changes */
	if (code & 0x100) { wr(MODE1, M_HDSEL); ORA |= ORA_HEADSEL; }
	else { wr(MODE0, M_HDSEL); ORA &= (u8)~ORA_HEADSEL; }
	wr(PHASE, 0xF0 | (code & 7));
}
static u32 do_action(u32 code)
{
	address(code);
	wr(PHASE, 0xF8 | (code & 7));
	delay(US(2));
	wr(PHASE, 0xF0 | (code & 7));
	return 0;
}
static u32 do_line(u32 code)
{
	address(code);
	delay(US(10));
	return !(rd(R_HAND) & H_SENSE);
}

static void drive_select(void) { wr(MODE0, 0x04); wr(MODE1, 0x82); }    /* mDiskSelect: the internal drive */
static u32 do_select(u32 on)
{
	if (on) { drive_select(); return 0; }
	wr(MODE0, M_ACTION | M_WRITE);
	wr(PHASE, 0xF0);
	wr(MODE0, 0x86);
	return 0;
}

/* ------------------------------------------------------------ bytes */
static inline void stop(void) { wr(MODE0, M_ACTION | M_WRITE); }

/* the handshake once the FIFO is ready for the next byte, 0 when it did not come: some byte times, by count */
static inline u32 ready(void)
{
	u32 n, h;
	for (n = 4000; n; n--)
		if ((h = rd(R_HAND)) & H_READY) return h;
	return 0;
}
/* the same until a time, for the gaps between fields */
static u32 ready_by(u16 start, u16 limit)
{
	u32 n, h;
	do
		for (n = 16; n; n--)
			if ((h = rd(R_HAND)) & H_READY) return h;
	while (since(start) < limit);
	return 0;
}

static void read_start(void)
{
	(void)rd(R_ERROR);
	stop();
	wr(MODE1, M_CLFIFO); wr(MODE0, M_CLFIFO);
	(void)rd(R_ERROR);
	wr(MODE1, M_ACTION);
}
static void write_start(void)
{
	(void)rd(R_ERROR);
	stop();
	wr(MODE1, M_WRITE);
	wr(MODE1, M_CLFIFO); wr(MODE0, M_CLFIFO);
	(void)rd(R_ERROR);
}

/* the two CRC bytes: the handshake tells the CRC's state while the second one is still in the FIFO (CheckCRC); -1 = none came */
static int crc_bad(void)
{
	u32 h;
	if (!ready()) return -1;
	(void)rd(R_MARK);
	if (!(h = ready())) return -1;
	(void)rd(R_MARK);
	return (h & (H_CRCNZ | H_ERROR)) != 0;
}

/* the next address field: A1 A1 A1 FE, cylinder, side, sector, size, CRC (mRdAddr). Bytes are taken from the mark register, which gives
 * marks and data without an error. Ordinary bytes can look like a mark, so a mismatch starts the search again. */
static int read_header(u8 *f, u16 start, u16 limit)
{
	static const u8 marks[4] = { 0xA1, 0xA1, 0xA1, 0xFE };
	u32 i;
	int bad;
	for (;;) {
		read_start();
		for (i = 0; i < 4; i++) {
			if (!ready_by(start, limit)) return SW_NOHDR;
			if (rd(R_MARK) != marks[i]) break;
		}
		if (i == 4) break;
		if (since(start) >= limit) return SW_NOHDR;
	}
	for (i = 0; i < 4; i++) {
		if (!ready()) return SW_NOHDR;
		f[i] = rd(R_MARK);
	}
	bad = crc_bad();
	return bad < 0 ? SW_NOHDR : bad ? SW_HDRCRC : SW_OK;
}

/* the data field that follows it: what comes before the mark is dropped, two tries (mRdData) */
static int read_data(u8 *p)
{
	static const u8 marks[4] = { 0xA1, 0xA1, 0xA1, 0xFB };
	u32 h, i, n, try;
	u16 start = t2();
	int bad;
	for (try = 0; try < 2; try++) {
		read_start();
		for (;;) {
			if (!(h = ready_by(start, US(1500)))) return SW_NODATA;
			if (h & H_MARK) break;
			(void)rd(R_MARK);
		}
		for (i = 0; i < 4; i++) {
			if (!ready()) return SW_NODATA;
			if (rd(R_MARK) != marks[i]) break;
		}
		if (i == 4) break;
	}
	if (try == 2) return SW_NODATA;
	for (n = SECSIZE; n; n--) {
		if (!ready()) return SW_NODATA;
		*p++ = rd(R_MARK);
	}
	bad = crc_bad();
	return bad < 0 ? SW_NODATA : bad ? SW_DATCRC : SW_OK;
}

/* put bytes: 0 when the chip stopped taking them */
static inline int put(u32 reg, u8 v)
{
	if (!ready()) return 0;
	wr(reg, v);
	return 1;
}
static int fill(u8 v, u32 n)
{
	for (; n; n--) if (!put(DATA, v)) return 0;
	return 1;
}
/* three marks and the byte that names the field */
static int put_mark(u8 mark, u8 name)
{
	return put(MARK, mark) && put(MARK, mark) && put(MARK, mark) && put(DATA, name);
}
static int put_data(const u8 *p)
{
	u32 n;
	for (n = SECSIZE; n; n--) if (!put(DATA, *p++)) return 0;
	return put(CRC, 0);
}

#define GAP  0x4E
#define SYNC 12                         /* bytes of $00 before each mark */
#define GAP2 22                         /* bytes between the address and the data field */

/* a data field over the old one, 22 bytes behind the address field that ended at `end` (mWrData) */
static int write_data(const u8 *p, u16 end)
{
	u32 h = 0, i;
	wr(PHASE, 0xF5);                                                    /* off the index line, which disturbs the data */
	write_start();
	while (since(end) < US(GAP2 * 16)) ;
	wr(DATA, 0); wr(DATA, 0);
	wr(MODE1, M_ACTION);
	if (!fill(0, SYNC - 2) || !put_mark(0xA1, 0xFB) || !put_data(p)) return SW_UNDERRUN;
	for (i = 0; i < 4; i++) {                                           /* they push the CRC out of the chip */
		if (!(h = ready())) return SW_UNDERRUN;
		wr(DATA, GAP);
	}
	return h & H_ERROR ? SW_UNDERRUN : SW_OK;
}

/* The next address field comes at the latest after the gap at a track's end: 17 sectors of 658 bytes (gap 3 of 84 bytes, the shortest in
 * use) take 179 of the 200 ms of a revolution. Less would lose the first sector for good: when interrupts are let in after the search,
 * their work covers its address field in every revolution. */
#define HDRTIME 22000                   /* us */

static u32 do_sector(u32 arg)
{
	struct sector_op *op = (struct sector_op *)arg;
	u16 start = t2();
	u8 f[4];
	int r;
	address(op->side ? L_INDEX | 0x100 : L_INDEX);                      /* the line of this head's read data */
	r = read_header(f, start, US(HDRTIME));
	if (r == SW_OK) {
		u16 end = t2();
		op->sec = f[2];
		if (f[0] != op->cyl || f[1] != op->side) r = SW_CYL;
		else if (f[3] != 2 || f[2] - 1u >= MAXSECS || !(op->want & 1u << (f[2] - 1))) r = SW_SKIP;
		else {
			u8 *p = op->buf + (f[2] - 1) * SECSIZE;
			r = op->write ? write_data(p, end) : read_data(p);
		}
	}
	stop();
	op->ticks = since(start);
	return r;
}

/* ------------------------------------------------------------ a whole track side (mDoFormat): one stream that begins behind the
 * index pulse, each byte of it on time, so nothing is computed between two bytes */
static int index_is(int high)
{
	u32 h, n;
	for (n = 2 * 6750; n; n--) {                                        /* two revolutions at 300 rpm */
		if (!(h = ready())) return 0;
		wr(DATA, GAP);
		if (!(h & H_SENSE) == !high) return 1;
	}
	return 0;
}
static int format_stream(const struct format_op *op)
{
	const u8 *p = op->buf;
	u32 h, n, s;
	write_start();
	wr(DATA, GAP); wr(DATA, GAP);
	wr(MODE1, M_ACTION);
	if (!index_is(0) || !index_is(1)) return SW_NOINDEX;
	wr(PHASE, 0xF5);
	if (!fill(GAP, 79) || !fill(0, SYNC) || !put_mark(0xC2, 0xFC) || !fill(GAP, 50)) return SW_UNDERRUN;
	for (s = 1; s <= op->secs; s++, p += SECSIZE) {
		if (s > 1 && !fill(GAP, op->gap3)) return SW_UNDERRUN;
		if (!fill(0, SYNC) || !put_mark(0xA1, 0xFE)) return SW_UNDERRUN;
		if (!put(DATA, op->cyl) || !put(DATA, op->side) || !put(DATA, s) || !put(DATA, 2) || !put(CRC, 0)) return SW_UNDERRUN;
		if (!fill(GAP, GAP2) || !fill(0, SYNC) || !put_mark(0xA1, 0xFB) || !put_data(p)) return SW_UNDERRUN;
	}
	if (!fill(GAP, 5)) return SW_UNDERRUN;                              /* the CRC is on the disk before the line changes */
	wr(PHASE, 0xF4);
	for (n = 1000; n; n--) {
		if (!(h = ready())) return SW_UNDERRUN;
		wr(DATA, GAP);
		if (h & H_SENSE) return h & H_ERROR ? SW_UNDERRUN : SW_OK;
	}
	return SW_NOINDEX;
}
static u32 do_format(u32 arg)
{
	struct format_op *op = (struct format_op *)arg;
	int r;
	address(op->side ? L_INDEX | 0x100 : L_INDEX);
	r = format_stream(op);
	stop();
	return r;
}

/* ------------------------------------------------------------ is there a SWIM2? */
/* 21 bytes written with no drive enabled take 336 us with a 16 MHz clock, 168 us with 32 MHz (CheckFor32Mhz): 1 = 32 MHz, -1 = the chip takes none */
static int clock_fast(void)
{
	u16 t;
	int ok;
	wr(MODE0, 0x86);
	write_start();
	wr(DATA, 0); wr(DATA, 0);
	t = t2();
	wr(MODE1, M_ACTION);
	ok = fill(0, 21);
	stop();
	return ok ? since(t) < US(240) : -1;
}
/* the read parameters for MFM, 4th to 1st, two VIA accesses before each (SetParams) */
static void parameters(void)
{
	static const u8 mfm[4] = { 0x97, 0x1B, 0x57, 0x3B };
	u32 i;
	wr(MODE0, 0x38);
	for (i = 0; i < 4; i++) { (void)ORA; (void)ORA; wr(PARAM, mfm[i]); }
}
static u32 do_probe(u32 arg)
{
	u8 phase = rd(R_PHASE), setup, mode, v;
	int fast, present;
	(void)arg;
	for (v = 0xF5; v <= 0xF7; v++) {
		wr(PHASE, v);
		if (rd(R_PHASE) != v) { wr(PHASE, phase); return 0; }
	}
	setup = rd(R_SETUP); mode = rd(R_MODE);
	wr(MODE0, 0x38);
	wr(SETUP, SETUP_MFM);
	if (rd(R_SETUP) == SETUP_MFM && (fast = clock_fast()) >= 0) {
		if (fast) wr(SETUP, SETUP_MFM | SETUP_FAST);
		parameters();
		drive_select();
		present = do_line(L_DRIVE);
		do_select(0);
		if (present) return 1;
	}
	wr(SETUP, setup);
	wr(MODE0, (u8)~mode); wr(MODE1, mode);
	wr(PHASE, phase);
	return 0;
}

int  swim_probe(void) { return super_call(do_probe, 0); }
void swim_select(int on) { super_call(do_select, on); }
int  swim_line(u32 code) { return super_call(do_line, code); }
void swim_action(u32 code) { super_call(do_action, code); }
int  swim_sector(struct sector_op *op) { return super_call(do_sector, (u32)op); }
int  swim_format(struct format_op *op) { return super_call(do_format, (u32)op); }
