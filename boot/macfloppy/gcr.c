/* GCR sectors of an 800 KB disk through the SWIM2: 80 cylinders of 2 sides in five zones of 16 cylinders, 12, 11, 10, 9 and 8 sectors a side;
 * the drive turns at each zone's speed by itself. Bytes are nibbles of 16 us with bit 7 set, each stands for 6 bits.
 * Address field: D5 AA 96, cylinder (its low 6 bits), sector, side ($20) with the cylinder's high bits, format, checksum, DE AA.
 * Data field: D5 AA AD, sector, 12 tag and 512 data bytes in 699 nibbles, a checksum of 4, DE AA.
 * The disk has no index mark and the chip checks nothing: all is told by the nibbles.
 * Sequences: Apple's .Sony driver, SonyMFM.a jtISMRdAddr and jtISMRdData, SonyWrite.a jtWrData; checked against MAME swim2.cpp. */
#define SWIM2_CHIP
#include "swim2.h"

#define HDRTIME 24000                   /* us: 1500 nibbles without an address mark (MustFindCt) */
#define TAGS    12                      /* bytes before the data, for the file system of old Macs: read over, written as 0 */
#define GROUPS  175                     /* of 3 bytes in 4 nibbles; the last one has 2 bytes in 3 */

static const u8 nibble[64] = {
	0x96, 0x97, 0x9A, 0x9B, 0x9D, 0x9E, 0x9F, 0xA6, 0xA7, 0xAB, 0xAC, 0xAD, 0xAE, 0xAF, 0xB2, 0xB3,
	0xB4, 0xB5, 0xB6, 0xB7, 0xB9, 0xBA, 0xBB, 0xBC, 0xBD, 0xBE, 0xBF, 0xCB, 0xCD, 0xCE, 0xCF, 0xD3,
	0xD6, 0xD7, 0xD9, 0xDA, 0xDB, 0xDC, 0xDD, 0xDE, 0xDF, 0xE5, 0xE6, 0xE7, 0xE9, 0xEA, 0xEB, 0xEC,
	0xED, 0xEE, 0xEF, 0xF2, 0xF3, 0xF4, 0xF5, 0xF6, 0xF7, 0xF9, 0xFA, 0xFB, 0xFC, 0xFD, 0xFE, 0xFF };
static u8 value[256];                   /* the reverse, $80 = no such nibble */

/* the value of the next nibble; $80 in it: a wrong one, or none came */
static u32 get(void) { return ready() ? value[rd(R_DATA)] : 0x80; }
/* the next nibble is this one */
static int is(u8 n) { return ready() && rd(R_DATA) == n; }

/* the next address field into f: cylinder, sector, side, format */
static int read_address(u8 *f, u16 start, u16 limit)
{
	static const u8 mark[3] = { 0xD5, 0xAA, 0x96 };
	u32 i, n, side;
	u8 v[5];
	read_start();
	for (i = 0; i < 3; ) {
		if (!ready_by(start, limit)) return SW_NOHDR;
		n = rd(R_DATA);
		i = n == mark[i] ? i + 1 : n == mark[0];
		if (!i && since(start) >= limit) return SW_NOHDR;
	}
	for (i = 0; i < 5; i++) v[i] = get();
	if ((v[0] | v[1] | v[2] | v[3] | v[4]) & 0x80 || v[0] ^ v[1] ^ v[2] ^ v[3] ^ v[4]) return SW_HDRCRC;
	if (!is(0xDE) || !is(0xAA)) return SW_HDRCRC;
	side = v[2];
	f[0] = v[0] | (side & 0x1F) << 6; f[1] = v[1]; f[2] = side >> 5; f[3] = v[3];
	return SW_OK;
}

/* the data field behind it. a, b, c: the running checksum, which each byte is mixed with as well */
static int read_data(u8 *p, u8 sec)
{
	static const u8 mark[3] = { 0xD5, 0xAA, 0xAD };
	u32 a = 0, b = 0, c = 0, bad, h, i, n, v, x;
	s32 skip = TAGS;
	(void)rd(R_ERROR);
	wr(MODE1, M_ACTION);
	for (i = 0, n = 48; i < 3; n--) {
		if (!n || !ready()) return SW_NODATA;
		v = rd(R_DATA);
		i = v == mark[i] ? i + 1 : v == mark[0];
	}
	if (get() != sec) return SW_NODATA;
	for (n = GROUPS, bad = 0; ; ) {
		bad |= h = get();
		x = c >> 7; c = (c << 1 | x) & 0xFF;
		bad |= v = get(); v = ((h << 2 & 0xC0) | v) ^ c; a += v + x; x = a >> 8; a &= 0xFF;
		if (--skip < 0) *p++ = v;
		bad |= v = get(); v = ((h << 4 & 0xC0) | v) ^ a; b += v + x; x = b >> 8; b &= 0xFF;
		if (--skip < 0) *p++ = v;
		if (!--n) break;
		bad |= v = get(); v = ((h << 6 & 0xC0) | v) ^ b; c = (c + v + x) & 0xFF;
		if (--skip < 0) *p++ = v;
	}
	bad |= h = get();
	bad |= v = get(); a ^= (h << 2 & 0xC0) | v;
	bad |= v = get(); b ^= (h << 4 & 0xC0) | v;
	bad |= v = get(); c ^= (h << 6 & 0xC0) | v;
	return bad & 0x80 || a | b | c || !is(0xDE) || !is(0xAA) ? SW_DATCRC : SW_OK;
}

/* three bytes as four nibbles; the last group of the data goes without the fourth */
static int put_group(u32 a, u32 b, u32 c, int last)
{
	return put(DATA, nibble[(a >> 2 & 0x30) | (b >> 4 & 0x0C) | c >> 6]) && put(DATA, nibble[a & 0x3F]) && put(DATA, nibble[b & 0x3F]) &&
		(last || put(DATA, nibble[c & 0x3F]));
}
static int put_all(const u8 *p, u32 n) { for (; n; n--) if (!put(DATA, *p++)) return 0; return 1; }

/* a data field over the old one, at once behind the address field: six bytes that bring a reader into step, then the field */
static int write_data(const u8 *p, u8 sec)
{
	static const u8 head[8] = { 0x3F, 0xCF, 0xF3, 0xFC, 0xFF, 0xD5, 0xAA, 0xAD }, tail[5] = { 0xDE, 0xAA, 0xFF, 0xFF, 0xFF };
	u32 a = 0, b = 0, c = 0, d, e, f, n, x, h;
	s32 skip = TAGS;
	wr(PHASE, 0xF5);                                                    /* off the read data line, as with MFM */
	write_start();
	wr(DATA, 0xFF);
	wr(MODE1, M_ACTION);
	if (!put_all(head, 8) || !put(DATA, nibble[sec])) return SW_UNDERRUN;
	for (n = GROUPS; ; ) {
		x = c >> 7; c = (c << 1 | x) & 0xFF;
		d = --skip < 0 ? *p++ : 0; a += d + x; x = a >> 8; a &= 0xFF; d ^= c;
		e = --skip < 0 ? *p++ : 0; b += e + x; x = b >> 8; b &= 0xFF; e ^= a;
		if (!--n) break;
		f = --skip < 0 ? *p++ : 0; c = (c + f + x) & 0xFF; f ^= b;
		if (!put_group(d, e, f, 0)) return SW_UNDERRUN;
	}
	if (!put_group(d, e, 0, 1) || !put_group(a, b, c, 0) || !put_all(tail, 5) || !(h = ready())) return SW_UNDERRUN;
	wr(DATA, 0xFF);
	return h & H_ERROR ? SW_UNDERRUN : SW_OK;
}

/* the next sector that comes by; its number on the disk begins at 0 */
u32 gcr_sector(u32 arg)
{
	struct sector_op *op = (struct sector_op *)arg;
	u16 start;
	u8 f[4];
	u32 i;
	int r;
	if (!value[0]) {
		for (i = 0; i < 256; i++) value[i] = 0x80;
		for (i = 0; i < 64; i++) value[nibble[i]] = i;
	}
	start = t2();
	address(op->side ? L_INDEX | 0x100 : L_INDEX);
	do {
		r = read_address(f, t2(), US(HDRTIME));
		stop();
	} while (r == SW_OK && f[0] == op->cyl && f[2] == op->side && !(f[1] < MAXSECS && op->want & 1u << f[1]) &&
	         wanted_near(op, f[1], f[3] & 0x1F, start));                 /* the format byte names the interleave, 2 to 1 on a Mac's disk */
	if (r == SW_OK) {
		op->sec = f[1] + 1; op->format = f[3];
		if (f[0] != op->cyl || f[2] != op->side) r = SW_CYL;
		else if (f[1] >= MAXSECS || !(op->want & 1u << f[1])) r = SW_SKIP;
		else {
			u8 *p = op->buf + f[1] * SECSIZE;
			r = op->write ? write_data(p, f[1]) : read_data(p, f[1]);
			stop();
		}
	}
	op->ticks = since(start);
	return r;
}
