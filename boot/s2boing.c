/* The loader's countdown picture: the ball of Commodore's demo Boing! (1984) in its room, drawn by stage 2 on the
 * Mac's screen while the Mac ROM still runs. All of it lies in stage 2 on the boot disk; nothing of it is in the cartridge or
 * on the Amiga side.
 * The movement is the demo's own, one step for each of its frames (60 a second there; here one for each tick of the
 * Mac's, 60.15 a second): the speed down grows by 1, the ball goes down by a tenth of it in whole lines, and at line 96 it
 * goes up again with the same speed; sideways one pixel, turned round at -80 and 104; the fourteen colours turn one
 * place a frame, the other way round when the ball goes the other way.
 * The demo's 320 x 200 pixels fill a picture of 4:3, as on its monitor: the whole of 640 x 480 and 512 x 384. */
#include "s2video.h"
#include "boing.h"

#define VW 320
#define VH 200
enum { C_WALL, C_LINE, C_SHADOW, C_LSHADOW, C_WHITE, C_EDGE, C_RED, C_N };
static const u16 rgb[C_N] = { 0xAAA, 0xA0A, 0x666, 0x606, 0xFFF, 0xFDD, 0xF00 };
/* places in the grey ramps of 4 and 2 bits (set_clut), by brightness; the first and the last place stay the Mac's white and black, in
 * which a message is drawn (gate.c) */
static const u8 idx4[C_N] = { 10, 5, 6, 2, 14, 13, 4 }, idx2[C_N] = { 2, 1, 1, 0, 3, 3, 0 };

static u8 cls[VW];
/* At the image's end (stage2.ld .far), more than 32 KB from here, so the address is taken with a long offset: a row of the screen
 * being made, four whole rows of the room (without and with a line across, each in light and in shadow), and the ball, a byte a pixel. */
#define BO_LINE 1200                      /* longs of a row of the widest screen drawn on */
__asm__(".section .far,\"aw\",@nobits\n\t.balign 16\nboing_ram:\t.space 5*4800+13600\n\t.text");
_Static_assert(BO_LINE * 4 == 4800 && BO_W * BO_H == 13600, "boing_ram");
static u8 *ball, in0[BO_H], in1[BO_H];    /* the ball's own pixels in each row: from in0 on, before in1 (none: both 0) */
static u8 *line, *room[2][2];             /* room[shadow][line across] */
static u8 *far_ram(void)
{
	u8 *p;
	__asm__("lea .Lfar(%%pc),%0\n.Lfar:\tadd.l #boing_ram-.Lfar,%0" : "=a"(p));
	return p;
}
static const u8 *run[BO_H];               /* the ball's rows in boing_rle */
static u16 col[VW + 1];                   /* the first screen pixel of each of the picture's columns, in the picture */
static u32 sfb, srow, sw, sh, sd;          /* the screen: address, bytes a row, size, depth */
static u32 px[C_N];                       /* a pixel of each colour in the screen's depth */
static u32 xo, yo, vw, vh;                /* the picture on the screen */
static int bx, by, vx, vy, ph, dir;       /* the demo's variables */
static int ox0, ox1, oy0, oy1;            /* what the last frame covered */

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

/* n pixels of one colour from pixel x of a row on, 8, 16 or 32 bits deep */
static void fill(u8 *p, u32 x, u32 n, u32 c)
{
	u32 *l;
	if (sd == 32) { for (l = (u32 *)p + x; n; n--) *l++ = c; return; }
	if (sd == 16) {
		u16 *h = (u16 *)p + x;
		if (((u32)h & 2) && n) { *h++ = (u16)c; n--; }
		c |= c << 16;
		for (l = (u32 *)h; n >= 2; n -= 2) *l++ = c;
		if (n) *(u16 *)l = (u16)c;
		return;
	}
	p += x;
	while (((u32)p & 3) && n) { *p++ = (u8)c; n--; }
	c |= c << 8; c |= c << 16;
	for (l = (u32 *)p; n >= 4; n -= 4) *l++ = c;
	for (p = (u8 *)l; n; n--) *p++ = (u8)c;
}
static void copy(u32 *t, const u32 *f, u32 n)
{
	__asm__ volatile("lsr.l #2,%2\n\tbra.s 2f\n1:\tmove.l (%0)+,(%1)+\n\tmove.l (%0)+,(%1)+\n\tmove.l (%0)+,(%1)+\n\tmove.l (%0)+,(%1)+\n2:\tdbra %2,1b"
		: "+a"(f), "+a"(t), "+d"(n) :: "memory");
}
static u32 lined(int x, int y)            /* is the room's pixel a line? */
{
	if (y > 192) return boing_floor[(y - 193) * 40 + (x >> 3)] >> (7 - (x & 7)) & 1;
	return (u32)(x - 48) <= 240 && (!(y & 15) || !(x & 15));
}

/* 1 to 4 bits a pixel: each pixel by itself, a row of colours in cls first */
static void thin(int y, u32 m0, u32 m1)
{
	u32 *l = (u32 *)line, w = 0, k = 0, mx, x = m0 * VW / vw;
	for (mx = m0; mx < m1; mx++) {
		u32 c;
		while (mx >= col[x + 1]) x++;
		c = cls[x];
		if (sd < 4 && (c == C_SHADOW || c == C_LSHADOW)) c = (mx + (u32)y) & 1 ? C_WALL : C_LINE;
		w = w << sd | px[c];
		if ((k += sd) == 32) { *l++ = w; w = 0; k = 0; }
	}
}

/* n pixels of the ball, each two wide on the screen (640 pixels a row, the usual screen): its colour out of c, 2, 4 or 8 bytes at a time */
static void twice(u8 *t, const u8 *f, u32 n, const u32 *c)
{
	u32 k = 0;
	if (sd == 8) __asm__ volatile("bra.s 2f\n1:\tmove.b (%0)+,%3\n\tmove.w (2,%4,%3.l*4),(%1)+\n2:\tdbra %2,1b" : "+a"(f), "+a"(t), "+d"(n), "+d"(k) : "a"(c) : "cc", "memory");
	else if (sd == 16) __asm__ volatile("bra.s 2f\n1:\tmove.b (%0)+,%3\n\tmove.l (%4,%3.l*4),(%1)+\n2:\tdbra %2,1b" : "+a"(f), "+a"(t), "+d"(n), "+d"(k) : "a"(c) : "cc", "memory");
	else __asm__ volatile("bra.s 2f\n1:\tmove.b (%0)+,%3\n\tmove.l (%4,%3.l*4),(%1)+\n\tmove.l (%4,%3.l*4),(%1)+\n2:\tdbra %2,1b" : "+a"(f), "+a"(t), "+d"(n), "+d"(k) : "a"(c) : "cc", "memory");
}

/* the picture's rows y0 to y1 between the columns x0 and x1 (all inside): the room's row, over it the runs of the ball's, and that as
 * many times onto the screen as the row is high there */
static void draw(int x0, int x1, int y0, int y1)
{
	u8 pal[16];
	u32 m0, m1, r, n, b0, two[16];
	int quick = sd >= 8 && vw == 2 * VW;
	int y, x, i;
	for (i = 0; i < 14; i++) pal[(i + ph) % 14 + 2] = i < 7 ? C_WHITE : C_RED;
	pal[(dir >= 0 ? ph : (ph + 6) % 14) + 2] = C_EDGE;
	for (i = 2; i < 16; i++) { u32 c = px[pal[i]]; two[i] = sd == 8 ? c | c << 8 : sd == 16 ? c | c << 16 : c; }
	m0 = col[x0] & ~31u;
	m1 = (col[x1 + 1] + 31u) & ~31u;
	if (m1 > vw) m1 = vw;
	b0 = m0 * sd / 8; n = (m1 - m0) * sd / 32;
	for (y = y0, r = ((u32)y0 * vh + VH - 1) / VH; y <= y1; y++) {
		u32 e = ((u32)(y + 1) * vh + VH - 1) / VH, by0 = (u32)(y - by - BO_Y);
		int across = y <= 192 && !(y & 15);
		if (sd < 8) for (x = 0; x < VW; x++) cls[x] = lined(x, y) ? C_LINE : C_WALL;
		else if (y <= 192) copy((u32 *)(line + b0), (u32 *)(room[0][across] + b0), n);
		else for (x = 0; x < VW; x++) fill(line, col[x], (u32)(col[x + 1] - col[x]), px[lined(x, y) ? C_LINE : C_WALL]);
		if (by0 < BO_H) {
			const u8 *s = run[by0];
			for (x = BO_X - bx, i = x + BO_W; x < i; s++) {
				int a = x, z = x += (*s & 15) + 1, v = *s >> 4;
				if (!v || (quick && v > 1)) continue;
				if (a < 0) a = 0;
				if (z > VW) z = VW;
				if (a >= z) continue;
				if (sd < 8) for (; a < z; a++) cls[a] = v > 1 ? pal[v] : cls[a] == C_LINE ? C_LSHADOW : C_SHADOW;
				else if (v > 1) fill(line, col[a], (u32)(col[z] - col[a]), px[pal[v]]);
				else if (y > 192) for (; a < z; a++) fill(line, col[a], (u32)(col[a + 1] - col[a]), px[lined(a, y) ? C_LSHADOW : C_SHADOW]);
				else {
					const u8 *f = room[1][across]; u32 q = col[a] * (sd / 8), o = col[z] * (sd / 8);
					for (; q < o; q++) line[q] = f[q];
				}
			}
		}
		if (quick && by0 < BO_H && in1[by0]) {
			int a = BO_X - bx + in0[by0], z = BO_X - bx + in1[by0], o = in0[by0];
			if (a < 0) { o -= a; a = 0; }
			if (z > VW) z = VW;
			if (a < z) twice(line + (u32)a * 2 * (sd / 8), ball + by0 * BO_W + (u32)o, (u32)(z - a), two);
		}
		if (sd < 8) thin(y, m0, m1);
		for (; r < e; r++) copy((u32 *)(sfb + (yo + r) * srow + (xo + m0) * sd / 8), (u32 *)(line + (sd < 8 ? 0 : b0)), n);
	}
}

/* The room and the ball, at its start or (first 0: the screen has changed) where it is, after boing_colours and stage2.c set_clut. Returns 0 where the
 * screen is none it draws on. */
int boing_start(int first, u32 at, u32 row, u32 w, u32 h, u32 d)
{
	const u8 *s = boing_rle;
	u32 i, x, y;
	sfb = at; srow = row; sw = w; sh = h; sd = d;
	if (!sfb || !(d == 1 || d == 2 || d == 4 || d == 8 || d == 16 || d == 32) || sw < VW || sh < VH || sw * d / 32 > BO_LINE) return 0;
	line = far_ram();
	for (i = 0; i < 4; i++) room[i >> 1][i & 1] = line + (i + 1) * BO_LINE * 4;
	ball = line + 5 * BO_LINE * 4;
	for (y = 0; y < BO_H; y++)
		for (run[y] = s, in0[y] = in1[y] = 0, x = 0; x < BO_W; s++) for (i = 0; i <= (*s & 15u); i++, x++) {
			ball[y * BO_W + x] = *s >> 4;
			if (*s >= 0x20) { if (!in1[y]) in0[y] = (u8)x; in1[y] = (u8)(x + 1); }
		}
	for (i = 0; i < C_N; i++) {
		u32 r = val[i][0], g = val[i][1], b = val[i][2];
		at = 0;
		if (d == 32) at = r << 16 | g << 8 | b;
		else if (d == 16) at = r >> 3 << 10 | g >> 3 << 5 | b >> 3;
		else if (d == 2) at = idx2[i];
		else if (d == 1) at = i == C_LINE || i == C_RED;
		else boing_entry((int)i, (int)d, &at);
		px[i] = at;
	}
	vw = sw & ~31u; vh = vw * 3 / 4;
	if (vh > sh) { vh = sh; vw = vh * 4 / 3 & ~31u; }
	xo = (sw - vw) / 2 & ~31u; yo = (sh - vh) / 2;
	for (x = 0; x <= VW; x++) col[x] = (u16)((x * vw + VW - 1) / VW);
	if (d >= 8) for (i = 0; i < 4; i++) for (x = 0; x < VW; x++) {
		u32 l = lined((int)x, i & 1 ? 16 : 1);
		fill(room[i >> 1][i & 1], col[x], (u32)(col[x + 1] - col[x]), px[i & 2 ? (l ? C_LSHADOW : C_SHADOW) : (l ? C_LINE : C_WALL)]);
	}
	{
		u32 w = px[C_WALL];
		for (i = d; i < 32; i <<= 1) w |= w << i;
		for (y = 0; y < sh; y++) for (x = 0; x < sw * d / 32; x++) ((volatile u32 *)(sfb + y * srow))[x] = w;
	}
	if (first) { bx = 0; by = 1; vx = 1; vy = 0; ph = 3; step(); }
	draw(0, VW - 1, 0, VH - 1);
	ox0 = BO_X - bx; ox1 = ox0 + BO_W - 1; oy0 = BO_Y + by; oy1 = oy0 + BO_H - 1;
	return 1;
}

/* n frames on */
void boing_move(u32 n)
{
	int x0, x1, y0, y1, a, b, c, e;
	if (!n) return;
	while (n--) step();
	x0 = BO_X - bx; x1 = x0 + BO_W - 1; y0 = BO_Y + by; y1 = y0 + BO_H - 1;
	a = x0 < ox0 ? x0 : ox0; b = x1 > ox1 ? x1 : ox1; c = y0 < oy0 ? y0 : oy0; e = y1 > oy1 ? y1 : oy1;
	ox0 = x0; ox1 = x1; oy0 = y0; oy1 = y1;
	draw(a < 0 ? 0 : a, b > VW - 1 ? VW - 1 : b, c < 0 ? 0 : c, e > VH - 1 ? VH - 1 : e);
}
