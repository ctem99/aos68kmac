/* The loader's countdown picture: the ball of Commodore's demo Boing! (1984) in its room, drawn by stage 2 on the
 * Mac's screen while the Mac ROM still runs. All of it lies in stage 2 on the boot disk; nothing of it is in the cartridge or
 * on the Amiga side.
 * The movement is the demo's own, one step for each of its frames (60 a second there; here one for each tick of the
 * Mac's, 60.15 a second): the speed down grows by 1, the ball goes down by a tenth of it in whole lines, and at line 96 it
 * goes up again with the same speed; sideways one pixel, turned round at -80 and 104; the fourteen colours turn one
 * place a frame, the other way round when the ball goes the other way.
 * The picture is 480 x 360 pixels on every screen, its room in the middle, a pixel of it one of the screen's; the wall goes on round it. It is no enlarged
 * bitmap: the demo's figures (its sphere of 9 x 56 points, its shadow, its room) are worked out for this size, where the demo's
 * 320 x 200 become 480 x 360, both 4:3: across times 3/2, down times 9/5. Lines are one pixel wide. */
#include "s2video.h"

#define VW 480
#define VH 360
#define BW 204                            /* the ball's and the shadow's box, at BX, BY for the demo's position 0, 0 */
#define BH 177
#define BX 156
#define BY 11
enum { C_WALL, C_LINE, C_SHADOW, C_LSHADOW, C_WHITE, C_EDGE, C_RED, C_N };
static const u16 rgb[C_N] = { 0xAAA, 0xA0A, 0x666, 0x606, 0xFFF, 0xFDD, 0xF00 };
/* places in the grey ramps of 4 and 2 bits (set_clut), by brightness; the first and the last place stay the Mac's white and black, in
 * which a message is drawn (gate.c) */
static const u8 idx4[C_N] = { 10, 5, 6, 2, 14, 13, 4 }, idx2[C_N] = { 2, 1, 1, 0, 3, 3, 0 };

/* The work memory (ram, BO_RAM bytes of it, stage2.c splash_begin): a row being made, a byte a pixel, and the same in the screen's
 * depth; the kinds of the room's rows, each in light and in shadow; the ball, a byte a pixel. */
#define KINDS 16                          /* 0 the wall between the lines, 1 a line across, then the floor's 14 rows */
#define FLOOR (VH - KINDS + 2)            /* the first of them */
_Static_assert(BO_RAM == 5 * VW + 2 * KINDS * VW + BW * BH, "BO_RAM");
static u8 *line, *room, *ball;
static u8 span[4][BH];                    /* each row of the ball: from span[0] on, before span[1]; of its shadow [2], [3] */
static u32 sfb, srow, sd, made;           /* the picture on the screen: address, the screen's bytes a row, its depth */
/* A pixel of each colour in the screen's depth, by the row's and the column's oddness: 2 bits mix the shadow of two greys; 1 bit has the wall one
 * black in four, the shadow three in four, lines and red black. */
static u32 px[2][2][C_N];
static u8 cv[C_N];                        /* a colour's byte in a row being made: 8 bits its pixel, else its number */
static int bx, by, vx, vy, ph, dir;       /* the demo's variables */
static int ox, oy;                        /* where the last frame has the box; its rim may lie outside the picture, the figures in it do not */

/* What the driver is given for each colour. It corrects every value for the monitor through its gamma table (g, from
 * cscGetGamma; 0: none known), the chip set's picture after the takeover is not corrected: so the value is the one the table turns into the
 * demo's. Its layout is Video.a's: type, formula size, channels, entries a channel, bits an entry from +2; the entries behind the formula. */
static u8 val[C_N][3];
void boing_colours(const u8 *g)
{
	const u16 *w = (const u16 *)g;
	u32 i, k, j;
	for (i = 0; i < C_N; i++) for (k = 0; k < 3; k++) {
		u32 want = (rgb[i] >> (8 - 4 * k) & 15) * 17, best = 256;
		val[i][k] = (u8)want;
		if (!g || w[4] != 256 || w[5] != 8 || (w[3] != 1 && w[3] != 3)) continue;
		for (j = 0; j < 256; j++) {
			u32 o = g[12 + w[2] + (w[3] == 3 ? 256 * k : 0) + j], e = o > want ? o - want : want - o;
			if (e < best) { best = e; val[i][k] = (u8)j; }
		}
	}
}

/* the colours' places among the entries of set_clut's table: colour k is place *at; its red, green and blue, or 0 behind the last */
const u8 *boing_entry(int k, int depth, u32 *at)
{
	u32 c;
	if (k >= C_N || depth < 4) return 0;
	c = rgb[k];
	*at = depth == 8 ? k == C_WHITE ? 0xFE : ((c >> 8) * 7 + 7) / 15 << 5 | ((c >> 4 & 15) * 7 + 7) / 15 << 2 | ((c & 15) * 3 + 7) / 15 : idx4[k];
	return val[k];
}


static void step(void)
{
	dir = vx;
	if (vx >= 0) { if (--ph < 0) ph = 13; } else if (++ph > 13) ph = 0;
	by += vy / 10;
	if (by <= 0) { by = -by; vy = -vy; }
	if (by > 96) { by = 192 - by; vy = -vy; }
	bx += vx;
	if (bx < -80) { bx = -160 - bx; vx = -vx; }
	if (bx > 104) { bx = 208 - bx; vx = -vx; }
	vy++;
}

/* 32767 sin(pi i / 56) */
static const u16 sn[29] = { 0, 1837, 3669, 5489, 7291, 9071, 10822, 12539, 14217, 15850, 17433, 18961, 20430, 21834, 23170, 24432, 25618, 26723, 27745, 28678, 29522, 30273, 30928, 31486, 31945, 32304, 32561, 32715, 32767 };
/* the shadow's sixteen corners */
static const u16 shade[16][2] = { { 358, 118 }, { 345, 150 }, { 322, 174 }, { 293, 187 }, { 260, 187 }, { 231, 173 }, { 208, 148 }, { 196, 115 }, { 197, 80 }, { 210, 48 }, { 233, 24 }, { 262, 11 }, { 295, 11 }, { 324, 25 }, { 347, 50 }, { 359, 83 } };
static int sine(int i) { return i <= 28 ? sn[i] : sn[56 - i]; }
static int cosine(int i) { return i <= 28 ? sn[28 - i] : -(int)sn[i - 28]; }

/* a figure of n corners (x, y) without hollows, its edges with it: into the ball in colour c, or (0) as the shadow's rows */
static void poly(const int *v, int n, int c)
{
	int i, y, y0 = BH, y1 = -1;
	static short lo[BH], hi[BH];
	for (i = 0; i < n; i++) {
		y = v[2 * i + 1];
		if (y < y0) y0 = y;
		if (y > y1) y1 = y;
	}
	for (y = y0; y <= y1; y++) { lo[y] = BW; hi[y] = -1; }
	for (i = 0; i < n; i++) {
		const int *a = v + 2 * i, *b = v + 2 * (i + 1 < n ? i + 1 : 0), *t;
		int x, d;                              /* in 65536ths; 200: a half goes up although d is cut off */
		if (a[1] > b[1]) { t = a; a = b; b = t; }
		d = b[1] > a[1] ? (b[0] - a[0]) * 65536 / (b[1] - a[1]) : 0;
		for (x = a[0] * 65536 + 32768 + 200, y = a[1]; y <= b[1]; y++, x += d) {
			int q = x >> 16;
			if (q < lo[y]) lo[y] = (short)q;
			if (q > hi[y]) hi[y] = (short)q;
		}
		if (a[1] == b[1]) { if (b[0] < lo[a[1]]) lo[a[1]] = (short)b[0]; if (b[0] > hi[a[1]]) hi[a[1]] = (short)b[0]; }
	}
	for (y = y0; y <= y1; y++) {
		u8 *s = span[c ? 0 : 2] + y, *e = span[c ? 1 : 3] + y;
		if (c) for (i = lo[y]; i <= hi[y]; i++) ball[y * BW + i] = (u8)c;
		if (!*e || lo[y] < *s) *s = (u8)lo[y];
		if (hi[y] >= *e) *e = (u8)(hi[y] + 1);
	}
}
/* the demo's point: latitude la of 8 from pole to pole, longitude lo of 56 round the half that is seen; the axis leans */
static void point(int *v, int la, int lo)
{
	int x = (sine(7 * la) * cosine(lo)) >> 16, z = cosine(7 * la) >> 1;
	int fx = (z >> 1) + 2 * x - (x >> 2) - (x >> 4), fy = (z >> 1) + z - (z >> 4) - (x >> 1);
	v[0] = (3 * fx + 240 * 1024 + 512) / 1024 - BX;    /* (160 + fx / 512) * 3 / 2 */
	v[1] = (99 * 2560 - 9 * fy + 1280) / 2560 - BY;    /* (55 - fy / 512) * 9 / 5 */
}
static void make(u8 *ram)
{
	int v[32], i, la, lo;
	line = ram; room = line + 5 * VW; ball = room + 2 * KINDS * VW;
	for (i = 0; i < BH; i++) span[0][i] = span[1][i] = span[2][i] = span[3][i] = 0;
	for (i = 0; i < 16; i++) { v[2 * i] = shade[i][0] - BX; v[2 * i + 1] = shade[i][1] - BY; }
	poly(v, 16, 0);
	for (la = 0; la < 8; la++) {
		point(v + 6, la, 0); point(v + 4, la + 1, 0);
		for (lo = 0; lo < 55; lo++) {
			v[0] = v[6]; v[1] = v[7]; v[2] = v[4]; v[3] = v[5];
			point(v + 4, la + 1, lo + 1); point(v + 6, la, lo + 1);
			poly(v, 4, ((la & 1) * 7 + lo) % 14 + 2);
		}
	}
	made = 1;
}

/* the kinds of the room's rows: lines down every 16 of the demo's pixels from 48 to 288 and across every 16 to 192; the floor's
 * run from row 192 on to 5/4 of their distance from the middle at row 215, those across at 192, 194 and 197 (201, 207 and 215 lie below the picture) */
static void rooms(void)
{
	int k, x, i;
	for (k = 0; k < 2 * KINDS; k++) {
		u8 *r = room + k * VW, w = cv[k & 1 ? C_SHADOW : C_WALL], l = cv[k & 1 ? C_LSHADOW : C_LINE];
		int f = (k >> 1) - 2, y = FLOOR + f;              /* y / 1.8 - 192 is the way down the floor, of 23 */
		int num = f < 0 ? 0 : 5 * y - 9 * 192, den = 9 * 23;
		int a = 72, b = 432;
		for (x = 0; x < VW; x++) r[x] = w;
		for (i = 0; i <= 15; i++) {
			int o = i * 24 - 168;                         /* from the middle */
			x = (240 * 4 * den + o * (4 * den + num) + 2 * den) / (4 * den);
			if (!i) a = x;
			if (i == 15) b = x;
			r[x] = l;
		}
		if (k >> 1 == 1 || y == FLOOR || y == 349 || y == 355) for (x = a; x <= b; x++) r[x] = l;
	}
}

/* n longs */
static void copy(u32 *t, const u32 *f, u32 n)
{
	u32 m = n & 3;
	__asm__ volatile("lsr.l #2,%2\n\tbra.s 2f\n1:\tmove.l (%0)+,(%1)+\n\tmove.l (%0)+,(%1)+\n\tmove.l (%0)+,(%1)+\n\tmove.l (%0)+,(%1)+\n2:\tdbra %2,1b\n"
		"\tbra.s 4f\n3:\tmove.l (%0)+,(%1)+\n4:\tdbra %3,3b" : "+a"(f), "+a"(t), "+d"(n), "+d"(m) :: "cc", "memory");
}
/* a row's pixels m0 to m1 (whole longs) from their bytes into the screen's depth, behind the bytes */
static u32 *turn(int y, u32 m0, u32 m1)
{
	const u8 *f = line + m0;
	u32 *o = (u32 *)(line + VW), *t = o, n = m1 - m0, v = 0;
	const u32 *p0 = px[y & 1][0], *p1 = px[y & 1][1];
	if (sd >= 16) {
		n--;
		if (sd == 32) __asm__ volatile("1:\tmove.b (%0)+,%3\n\tmove.l (%4,%3.l*4),(%1)+\n\tdbra %2,1b" : "+a"(f), "+a"(t), "+d"(n), "+d"(v) : "a"(p0) : "cc", "memory");
		else __asm__ volatile("1:\tmove.b (%0)+,%3\n\tmove.w (2,%4,%3.l*4),(%1)+\n\tdbra %2,1b" : "+a"(f), "+a"(t), "+d"(n), "+d"(v) : "a"(p0) : "cc", "memory");
		return o;
	}
	for (n = n * sd / 32; n; n--) {                   /* a long at a time, two pixels a round */
		u32 w = 0, k = 16 / sd;
		__asm__ volatile("1:\tlsl.l %5,%1\n\tmove.b (%0)+,%3\n\tor.l (%4,%3.l*4),%1\n\tlsl.l %5,%1\n\tmove.b (%0)+,%3\n\tor.l (%6,%3.l*4),%1\n\tsubq.l #1,%2\n\tbne.s 1b"
			: "+a"(f), "+d"(w), "+d"(k), "+d"(v) : "a"(p0), "d"(sd), "a"(p1) : "cc", "memory");
		*t++ = w;
	}
	return o;
}

/* the picture's rows y0 to y1 between the columns x0 and x1 (all inside): the room's row, over it the shadow's part of the same row in
 * shadow, over that the ball's */
static void draw(int x0, int x1, int y0, int y1)
{
	u8 pal[16];
	u32 m0 = (u32)x0 & ~31u, m1 = ((u32)x1 + 32) & ~31u, n = (m1 - m0) * sd / 32;
	int y, i;
	for (i = 0; i < 14; i++) pal[(i + ph) % 14 + 2] = cv[i < 7 ? C_WHITE : C_RED];
	pal[(dir >= 0 ? ph : (ph + 6) % 14) + 2] = cv[C_EDGE];
	for (y = y0; y <= y1; y++) {
		int j = y - oy, k = y >= FLOOR ? y - FLOOR + 2 : 0;
		u8 *r;
		if (!k) {                                 /* a line across at 16 i * 1.8, to the nearest */
			int q = (y * 5 + 72) / 144;
			k = (q * 144 + 2) / 5 == y;
		}
		r = room + 2 * k * VW;
		copy((u32 *)(line + m0), (u32 *)(r + m0), (m1 - m0) / 4);
		if ((u32)j < BH) {
			int a = ox + span[2][j], e = ox + span[3][j];
			for (r += VW; a < e && (a & 3); a++) line[a] = r[a];
			if (e > a) copy((u32 *)(line + a), (u32 *)(r + a), (u32)(e - a) / 4);
			for (a = a < e ? e & ~3 : e; a < e; a++) line[a] = r[a];
			if (span[1][j]) {
				const u8 *f = ball + j * BW + span[0][j]; u8 *t = line + ox + span[0][j]; u32 c = span[1][j] - span[0][j] - 1u, v = 0;
				__asm__ volatile("1:\tmove.b (%0)+,%3\n\tmove.b (%4,%3.l),(%1)+\n\tdbra %2,1b" : "+a"(f), "+a"(t), "+d"(c), "+d"(v) : "a"(pal) : "cc", "memory");
			}
		}
		copy((u32 *)(sfb + (u32)y * srow + m0 * sd / 8), sd == 8 ? (u32 *)(line + m0) : turn(y, m0, m1), n);
	}
}
static void place(void)                   /* the box for the demo's position, to the nearest pixel */
{
	ox = BX + (800 - 3 * bx + 1) / 2 - 400;
	oy = BY + (18 * by + 5) / 10;
}

/* The room and the ball, at its start or (first 0: the screen has changed) where it is, after boing_colours and stage2.c set_clut. Returns 0
 * where the screen is none it draws on. */
int boing_start(int first, u8 *ram, u32 at, u32 row, u32 w, u32 h, u32 d)
{
	u32 i, x, y;
	if (!ram || !at || !(d == 1 || d == 2 || d == 4 || d == 8 || d == 16 || d == 32) || w < VW || h < VH) return 0;
	if (!made) make(ram);
	sd = d; srow = row;
	for (i = 0; i < C_N; i++) {
		u32 r = val[i][0], g = val[i][1], b = val[i][2], c;
		if (d == 32) c = r << 16 | g << 8 | b;
		else if (d == 16) c = r >> 3 << 10 | g >> 3 << 5 | b >> 3;
		else if (d == 2) c = idx2[i];
		else if (d == 1) c = i != C_WHITE && i != C_EDGE;
		else boing_entry((int)i, (int)d, &c);
		px[0][0][i] = px[0][1][i] = px[1][0][i] = px[1][1][i] = c;
		cv[i] = d == 8 ? (u8)c : (u8)i;
	}
	if (d == 2) for (i = C_SHADOW; i <= C_LSHADOW; i++) { px[0][0][i] = px[1][1][i] = px[0][0][C_WALL]; px[0][1][i] = px[1][0][i] = px[0][0][C_LINE]; }
	if (d == 1) px[0][0][C_WALL] = px[0][1][C_WALL] = px[1][1][C_WALL] = px[0][0][C_SHADOW] = 0;
	/* The room in the middle of the screen: in the picture its walls stand at 72 and 432, 12 right of the middle. A screen too narrow for that
	 * has the picture in the middle, so that the ball is never cut off. To the nearest whole long. */
	x = (w - VW) / 2; y = (h - VH) / 2;
	if (x >= 12) x -= 12;
	if (d < 32) x = (x + 16 / d) & ~(32 / d - 1);
	{
		u32 c[2], *p, k;
		for (k = 0; k < 2; k++) {
			c[k] = d == 32 ? px[k][0][C_WALL] : px[k][0][C_WALL] << d | px[k][1][C_WALL];
			for (i = 2 * d; i < 32; i <<= 1) c[k] |= c[k] << i;
		}
		for (i = 0; i < h; i++) for (k = (i ^ y) & 1, p = (u32 *)(at + i * row); p < (u32 *)(at + i * row + w * d / 8); ) *p++ = c[k];
	}
	sfb = at + y * row + x * d / 8;
	rooms();
	if (first) { bx = 0; by = 1; vx = 1; vy = 0; ph = 3; step(); }
	place();
	draw(0, VW - 1, 0, VH - 1);
	return 1;
}

/* n frames on */
void boing_move(u32 n)
{
	int x = ox, y = oy, a, b, e;
	if (!n) return;
	while (n--) step();
	place();
	e = (oy > y ? oy : y) + BH - 1;
	a = ox < x ? ox : x; b = (ox > x ? ox : x) + BW - 1;
	draw(a < 0 ? 0 : a, b < VW ? b : VW - 1, oy < y ? oy : y, e < VH ? e : VH - 1);
}
