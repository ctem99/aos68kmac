/* The SWIM2 floppy controller and the SuperDrive behind it, MFM side: the chip has no DMA and its FIFO holds two bytes of
 * 16 us each, so a field is moved by polling at interrupt level 7, one sector a call (device.S super_call). GCR sectors: gcr.c.
 * Sequences: Apple's .Sony driver, SonyMFM.a (named by routine below) and Sony.a, checked against MAME swim2.cpp and mfloppy.cpp.
 * Every wait has a limit, by VIA1 timer 2 or by count. */
#define SWIM2_CHIP
#include "swim2.h"

extern u32 super_call(u32 (*fn)(u32), u32 arg);

#define SETUP_MFM  0x20
#define SETUP_GCR  0x44
#define SETUP_FAST 0x08                 /* the chip's clock is 32 MHz, not 16 */

static u8 fast, gcr;                    /* SETUP_FAST or 0; the chip is set up for GCR */

static void delay(u16 ticks) { u16 t = t2(); while (since(t) < ticks) ; }

/* ------------------------------------------------------------ the drive's actions and lines (mAdrDisk, mPulse, mSense) */
void address(u32 code)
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
/* the handshake once the FIFO is ready for the next byte, 0 when it did not come: some byte times, by count */
u32 ready(void)
{
	u32 n, h;
	for (n = 4000; n; n--)
		if ((h = rd(R_HAND)) & H_READY) return h;
	return 0;
}
/* the same until a time, for the gaps between fields */
u32 ready_by(u16 start, u16 limit)
{
	u32 n, h;
	do
		for (n = 16; n; n--)
			if ((h = rd(R_HAND)) & H_READY) return h;
	while (since(start) < limit);
	return 0;
}

void read_start(void)
{
	(void)rd(R_ERROR);
	stop();
	wr(MODE1, M_CLFIFO); wr(MODE0, M_CLFIFO);
	(void)rd(R_ERROR);
	wr(MODE1, M_ACTION);
}
void write_start(void)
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
int put(u32 reg, u8 v)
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

/* Whether a call goes on behind the address field of sector s (0 for the first) that is not wanted: when a wanted one is the next or the
 * one after it. Interrupts let in there have work that lasts 20 ms (a redraw of the screen on a slow machine), almost two sectors, and it comes
 * at the same place of each revolution: 50 frames a second, 5 revolutions. The wanted sector would go by unseen in every one of them.
 * No new search begins 36 ms after the call did: with 22 ms for it and 18 for a data field at 300 rpm (GCR 24 and 12) that ends below 77 ms,
 * the longest stretch that the system's clock takes at a time. */
#define AHEAD 2
#define HOLD  US(36000)
int wanted_near(const struct sector_op *op, u32 s, u32 interleave, u16 start)
{
	u8 order[MAXSECS];                                                  /* the sectors as they come by */
	u32 i, k, n = op->n;
	if (!op->want || since(start) >= HOLD) return 0;
	for (i = 0; i < n; i++) order[i] = 0xFF;
	for (i = k = 0; i < n; i++) {
		while (order[k] != 0xFF) if (++k == n) k = 0;
		order[k] = i;
		for (k += interleave; k >= n; ) k -= n;
	}
	for (k = 0; k < n && order[k] != s; k++) ;
	if (k == n) return 0;
	for (i = 0; i < AHEAD; i++) {
		if (++k == n) k = 0;
		if (op->want >> order[k] & 1) return 1;
	}
	return 0;
}

static u32 do_sector(u32 arg)
{
	struct sector_op *op = (struct sector_op *)arg;
	u16 start = t2();
	u8 f[4];
	int r;
	address(op->side ? L_INDEX | 0x100 : L_INDEX);                      /* the line of this head's read data */
	do r = read_header(f, t2(), US(HDRTIME));
	while (r == SW_OK && f[0] == op->cyl && f[1] == op->side && !(f[2] - 1u < MAXSECS && op->want & 1u << (f[2] - 1)) &&
	       wanted_near(op, f[2] - 1u, 1, start));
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

/* ------------------------------------------------------------ a whole track side (mDoFormat's bytes) */
/* Written in six parts of three sectors and not in one stream of 205 ms, as interrupts are let in between them: the system's clock counts
 * timer 2, which wraps after 84 ms (cart/vecs.c takes 77 ms at a time). In bytes of 16 us, 12,500 in a revolution: 146 before sector 1, 675 a
 * sector.
 *   first revolution   part 0 from the index pulse, parts 2 and 4 by the time since then
 *   second one         parts 1, 3 and 5, each behind the last address field of the part before it, the last one with gap up to the next index pulse
 * A part begins 60 bytes before its first sector and ends 70 bytes behind its last one, inside the gap of 101 bytes, so two parts overlap by 29
 * bytes and nothing of an earlier format stays between them: that could be an address field with a sector of its own behind it. An address
 * field counts only at its own distance from the index pulse, where the part before has written; one of an earlier format stands elsewhere.
 * A redraw of the screen between two calls can last some 20 ms and comes at the same place of each revolution (50 frames a second, 5
 * revolutions), so a call begins 26 ms before its moment. */
#define LEAD   146
#define SECTOR 675
#define SEAM   60                       /* gap bytes before a part's first sector */
#define RUN    3                        /* sectors of a part */
#define TAIL   70                       /* and behind its last one */
#define PARTS  (18 / RUN)
#define BYTES(n) ((n) * 12534u / 1000)                                  /* in timer 2 ticks: 16 us each */
#define HEADER_END(s) BYTES(LEAD + ((s) - 1) * SECTOR + 22)             /* since the index pulse */
#define BEGIN(s) BYTES(LEAD + ((s) - 1) * SECTOR - SEAM)
#define TURN   (VIA_HZ / 5)
#define EARLY  US(26000)                /* so long before its moment a call begins */
#define LATE   US(8000)                 /* so long after the time of an index pulse it gives up */
#define HUNT   US(36000)                /* and so long it looks for the first one; part 0 follows at once, 34 ms */

/* the time since the index pulse, within one step */
static void keep_time(struct format_op *op)
{
	u16 now = t2(), d = (u16)(op->last - now);
	op->pos += d; op->spent += d; op->last = now;
}
/* From one step to the next timer 2 may have wrapped: another clock, read together with it, tells how often. */
void swim_passed(struct format_op *op, u32 ticks, u16 now)
{
	u32 d = (u16)(op->last - now);
	while ((s32)(ticks - (op->spent + d - op->begun)) > 0x8000) d += 0x10000;
	op->pos += d; op->begun = op->spent += d; op->last = now;
}
u16 swim_time(void) { return t2(); }
/* the index line goes up within that time; one that is up already has gone up unseen */
static int index_pulse(u16 limit)
{
	u16 start;
	int low = 0;
	delay(US(10));                                                      /* the line follows its address */
	start = t2();
	do {
		if (!(rd(R_HAND) & H_SENSE)) low = 1;
		else if (low) return 1;
	} while (since(start) < limit);
	return 0;
}
static int write_part(struct format_op *op, u32 k)
{
	u32 first = k * RUN + 1, end = first + RUN - 1, h, n, s;
	const u8 *p = op->buf + (first - 1) * SECSIZE;
	wr(PHASE, 0xF5);
	write_start();
	wr(DATA, GAP); wr(DATA, GAP);
	wr(MODE1, M_ACTION);
	if (!k) {
		keep_time(op); op->pos = 0;
		if (!fill(GAP, 78) || !fill(0, SYNC) || !put_mark(0xC2, 0xFC) || !fill(GAP, 50)) return SW_UNDERRUN;
	} else if (!fill(GAP, SEAM - 2)) return SW_UNDERRUN;
	for (s = first; s <= end; s++, p += SECSIZE) {
		if (s > first && !fill(GAP, 101)) return SW_UNDERRUN;           /* gap3Sz1440K */
		if (!fill(0, SYNC) || !put_mark(0xA1, 0xFE)) return SW_UNDERRUN;
		if (!put(DATA, op->cyl) || !put(DATA, op->side) || !put(DATA, s) || !put(DATA, 2) || !put(CRC, 0)) return SW_UNDERRUN;
		if (!fill(GAP, GAP2) || !fill(0, SYNC) || !put_mark(0xA1, 0xFB) || !put_data(p)) return SW_UNDERRUN;
	}
	if (k == PARTS - 1) {
		if (!fill(GAP, 5)) return SW_UNDERRUN;                          /* the CRC is on the disk before the line changes */
		wr(PHASE, 0xF4);
		if (!fill(GAP, 2)) return SW_UNDERRUN;
		for (n = 1000; ; n--) {
			if (!n) return SW_NOINDEX;
			if (!(h = ready())) return SW_UNDERRUN;
			wr(DATA, GAP);
			if (h & H_SENSE) break;
		}
		if (!fill(GAP, 23)) return SW_UNDERRUN;                         /* over the beginning of the first part */
	} else if (!fill(GAP, TAIL - 1)) return SW_UNDERRUN;
	if (!(h = ready())) return SW_UNDERRUN;
	wr(DATA, GAP);
	return h & H_ERROR ? SW_UNDERRUN : SW_OK;
}

/* the rest of a wait of `ticks`, 60 ms at most */
static u32 rest(struct format_op *op, u32 ticks)
{
	if (ticks > US(60000)) ticks = US(60000);
	op->rest = ticks * 1000 / (VIA_HZ / 1000);
	return SW_SKIP;
}
/* the next step of it; SW_SKIP: call again, after op->rest us */
static u32 do_format(u32 arg)
{
	struct format_op *op = (struct format_op *)arg;
	u32 k, w = op->written, at;
	u16 start;
	u8 f[4];
	int r;
	address(op->side ? L_INDEX | 0x100 : L_INDEX);
	keep_time(op);
	op->rest = 0;
	if (op->spent > 10 * TURN) return SW_NOINDEX;
	for (k = 2; op->turn == 1 && !op->lost && k < PARTS; k += 2)
		if (!(w & 1 << k) && op->pos < BEGIN(k * RUN + 1)) break;
	if (op->turn == 1 && !op->lost && k < PARTS) {                    /* by the time */
		at = BEGIN(k * RUN + 1) - op->pos;
		if (at > EARLY) return rest(op, at - EARLY);
	} else {
		for (k = 1; k < PARTS; k++)
			if (!(w & 1 << k) && w & 1 << (k - 1) && op->pos < HEADER_END(k * RUN)) break;
		if (!op->turn || op->lost || k == PARTS) {                      /* the index pulse is next */
			int hunt = !op->turn || op->lost;
			at = TURN - op->pos % TURN;
			if (!hunt && at > EARLY) return rest(op, at - EARLY);
			if (!index_pulse(hunt ? HUNT : EARLY + LATE)) { op->lost = op->turn != 0; return SW_SKIP; }
			op->turn++; op->lost = 0;
			keep_time(op); op->pos = 0;
			if (w) return SW_SKIP;
			k = at = 0;
		} else {                                                        /* the address field before the part */
			at = HEADER_END(k * RUN) - op->pos;
			if (at > EARLY) return rest(op, at - EARLY);
			start = op->last;
			do {
				r = read_header(f, start, at + BYTES(300));
				keep_time(op);
				if (r == SW_NOHDR) { stop(); return SW_SKIP; }
			} while (r != SW_OK || f[0] != op->cyl || f[1] != op->side || f[2] != k * RUN || op->pos + BYTES(300) < HEADER_END(k * RUN));
			at = BEGIN(k * RUN + 1) - HEADER_END(k * RUN);
		}
	}
	start = op->last;
	while (since(start) < at) ;
	r = write_part(op, k);
	stop();
	keep_time(op);
	op->written = w |= 1 << k;
	return r ? r : w == (1 << PARTS) - 1 ? SW_OK : SW_SKIP;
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
/* MFM or GCR: the setup register, then the read parameters, 4th to 1st, two VIA accesses before each (SetChipMode, SetParams) */
static u32 do_mode(u32 on)
{
	static const u8 parameter[2][4] = { { 0x97, 0x1B, 0x57, 0x3B }, { 0x88, 0x3C, 0x88, 0x3C } };
	u32 i;
	wr(MODE0, 0x38);
	wr(SETUP, (on ? SETUP_GCR : SETUP_MFM) | fast);
	for (i = 0; i < 4; i++) { (void)ORA; (void)ORA; wr(PARAM, parameter[on][i]); }
	gcr = on;
	return 0;
}
static u32 do_probe(u32 arg)
{
	u8 phase = rd(R_PHASE), setup, mode, v;
	int clock32, present;
	(void)arg;
	for (v = 0xF5; v <= 0xF7; v++) {
		wr(PHASE, v);
		if (rd(R_PHASE) != v) { wr(PHASE, phase); return 0; }
	}
	setup = rd(R_SETUP); mode = rd(R_MODE);
	wr(MODE0, 0x38);
	wr(SETUP, SETUP_MFM);
	if (rd(R_SETUP) == SETUP_MFM && (clock32 = clock_fast()) >= 0) {
		fast = clock32 ? SETUP_FAST : 0;
		do_mode(0);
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
void swim_mode(int on) { super_call(do_mode, on); }
int  swim_sector(struct sector_op *op) { return super_call(gcr ? gcr_sector : do_sector, (u32)op); }
int  swim_format(struct format_op *op) { return super_call(do_format, (u32)op); }
