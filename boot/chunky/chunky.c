/* the chunky plane (chip set Chunky: AGA and these registers; docs/cartridge.md "Chip set Chunky"): a picture of 8, 15,
 * 16, 24 or 32 bits a pixel from any RAM in front of the Amiga's. A module of the boot disk (cart/bootmenu/bm_calls.h
 * BMOD_CHUNKY), loaded only for the chip set Chunky; the cartridge calls it through struct sg_ops (chunky.h).
 *
 * The registers are those of Apollo's published documentation (sagadoc: bplhmod.htm, bplhpth.htm, gfxmode.htm,
 * chunkycol.htm; the board number: ApolloKnowledgeBase core/saga-registers/system.md):
 *   $DFF1E6 BPLHMOD  bytes added after each row, signed
 *   $DFF1EC BPLHPT   the picture's address, 32 bits
 *   $DFF1F4 GFXMODE  resolution (bits 15-8, mode[]) and format (bits 7-0, F_*); no picture for a value not listed there
 *   $DFF388          a colour of the 8-bit format: index, red, green, blue, a long
 *   $DFF3FC          board number (bits 15-8) and clock multiplier (bits 7-0)
 * The first three are plain cells of the register page (cart/chip.c cus_plain), read here once a frame through its alias
 * at $DFE000, where programs read them back too. Not here: the YUV formats and the planar ones of GFXMODE, picture in
 * picture, the 16 audio channels.
 *
 * A row whose format is the Mac screen's goes into the video RAM as it is: 8 bits on a CLUT the cartridge loads, 15 bits
 * on a 16-bit screen, 32 on a 32-bit one. Any other is converted. Only rows in pages the CPU wrote since the frame before are
 * drawn (cart/chip.c mb_take), all of them after a change of address, mode, modulo or, where colours are in the pixels, palette. */
#include "../cart/bootmenu/bm_calls.h"
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef int s32;
typedef short s16;
#include "../vsprite.h"
#include "chunky.h"
struct sv_ent { u8 id, flags; u16 bytes; const void *at; };      /* cart/vecs.h */

static const struct bm_calls *c;
#ifdef RELEASE
#define SAY(s) ((void)0)
#define DEC(v) ((void)0)
#else
#define SAY(s) c->puts(s)
#define DEC(v) c->dec(v)
#endif
#define CELL(o) (*(volatile u16 *)(0x00DFE000u + (o)))
#define RTGINFO ((volatile u32 *)0x00F7F100)      /* cart/vecs.c */
#define BOARD   0x0501                            /* a compatibility value, read by programs; the multiplier says nothing about this CPU */
#define MBU_CHUNKY 6                                /* cart/vecs.h */

enum { F_CLUT8 = 1, F_565, F_1555, F_888, F_8888 };
static const u8 bpp[6] = { 0, 1, 2, 2, 3, 4 };
/* GFXMODE's resolutions from 1 on: width, height, and how often a pixel and a row are shown */
static const struct { u16 w, h; u8 xm, ym; } mode[] = {
	{ 320, 200, 2, 2 }, { 320, 240, 2, 2 }, { 320, 256, 2, 2 }, { 640, 400, 1, 1 }, { 640, 480, 1, 1 }, { 640, 512, 1, 1 },
	{ 960, 540, 1, 1 }, { 480, 270, 2, 2 }, { 304, 224, 2, 2 }, { 1280, 720, 1, 1 }, { 640, 360, 2, 2 }, { 800, 600, 1, 1 },
	{ 1024, 768, 1, 1 }, { 720, 576, 1, 1 }, { 848, 480, 1, 1 }, { 640, 200, 1, 2 }, { 1920, 1080, 1, 1 }, { 1280, 1024, 1, 1 },
	{ 1280, 800, 1, 1 }, { 1440, 900, 1, 1 }, { 720, 405, 1, 1 },
};
#define MODES (sizeof mode / sizeof mode[0])

static struct { u32 pal[256]; u16 col; } s;       /* the state: the colours, the first word of one being written */
/* what the picture on the screen was made from */
static struct key { u32 ptr, fb, fbrow; u16 mode, mod, fbw, fbh, h, depth; } now, was;
static int shown;
static u32 cur[256], border;                      /* the palette drawn with; the pixel around the picture */
static struct { u32 w, h, step, xm, wo, ho, x0, y0; s32 row; u32 rb, lo, hi; } g;
#define BM_PAGES 4096
#define LINE     2048                             /* pixels of the widest Mac screen */
static u32 bm[BM_PAGES / 32], line[LINE];
static u32 tab[256];                              /* the pixel of a colour index */
static u16 dbl[256];                              /* on 8 bits the same pixel twice */
static u8 tab4[4096];                             /* up to 8 bits: the pixel of 4 bits of red, green, blue each */

/* the picture on w x h Mac pixels: each pixel xm times across, or every step-th pixel of every step-th row where it is
 * larger than the screen; rows are left out or repeated evenly down to 7/8 of the height (256 lines twice on 480 rows,
 * as the Amiga's 256 lines are shown). 0: its memory is not RAM */
static int geometry(void)
{
	const u32 m = (now.mode >> 8) - 1, b = bpp[now.mode & 255];
	u32 a, rows;
	s32 end;
	g.w = mode[m].w; g.h = mode[m].h; g.xm = mode[m].xm; g.step = 1;
	rows = g.h * mode[m].ym;
	if (g.w * g.xm > now.fbw || rows * 7 / 8 > now.h) { g.xm = 1; rows = g.h; }
	while (g.w / g.step > now.fbw || rows / g.step * 7 / 8 > now.h) g.step++;
	g.wo = g.w / g.step * g.xm;
	g.ho = rows / g.step;
	if (g.ho > now.h) g.ho = now.h;
	g.x0 = (now.fbw - g.wo) / 2 & ~15u; g.y0 = (now.h - g.ho) / 2;
	g.rb = g.w * b;
	g.row = (s32)g.rb + (s16)now.mod;
	end = g.row * (s32)(g.h - 1);
	g.lo = now.ptr + (end < 0 ? (u32)end : 0);
	g.hi = now.ptr + (end > 0 ? (u32)end : 0) + g.rb;
	if (g.hi <= g.lo || (g.lo < 0x01000000u && g.hi > 0x00A00000u)) return 0;     /* the CIAs, registers and ROM */
	for (a = g.lo; a < g.hi; a += 0x40000) if (!c->vecs_ram_addr(a)) return 0;
	return c->vecs_ram_addr(g.hi - 1);
}

static __attribute__((always_inline)) inline u32 rgb(int f, const volatile u8 *p)
{
	u32 v;
	if (f == F_8888) return *(const volatile u32 *)p & 0xFFFFFF;
	if (f == F_888) return (u32)p[0] << 16 | (u32)p[1] << 8 | p[2];
	v = *(const volatile u16 *)p;                   /* the high bits of a gun again below them: full white stays white */
	if (f == F_565) { v = (v & 0xF800) << 8 | (v & 0x07E0) << 5 | (v & 0x001F) << 3; return v | (v >> 5 & 0x070007) | (v >> 6 & 0x000300); }
	v = (v & 0x7C00) << 9 | (v & 0x03E0) << 6 | (v & 0x001F) << 3;
	return v | (v >> 5 & 0x070707);
}
static __attribute__((always_inline)) inline u32 pixel(int f, int depth, const volatile u8 *p)
{
	u32 v;
	if (f == F_CLUT8) return tab[*p];
	if (depth == 16 && f == F_1555) return *(const volatile u16 *)p & 0x7FFF;
	if (depth == 16 && f == F_565) { v = *(const volatile u16 *)p; return (v >> 1 & 0x7FE0) | (v & 0x1F); }
	v = rgb(f, p);
	if (depth == 32) return v;
	if (depth == 16) return (v >> 9 & 0x7C00) | (v >> 6 & 0x03E0) | (v >> 3 & 0x1F);
	return tab4[(v >> 12 & 0xF00) | (v >> 8 & 0xF0) | (v >> 4 & 0xF)];
}
/* a row of the picture from p into line[], in pixels of the screen (below 8 bits a byte each) */
static __attribute__((always_inline)) inline void conv(int f, int depth, const volatile u8 *p)
{
	u32 n = g.w / g.step, a = g.step * bpp[f], v;
	if (depth == 32) {
		u32 *d = line;
		if (g.xm == 2) for (; n; n--, p += a) { v = pixel(f, depth, p); *d++ = v; *d++ = v; }
		else for (; n; n--, p += a) *d++ = pixel(f, depth, p);
	} else if (depth == 16) {
		u16 *d = (u16 *)line;
		if (g.xm == 2) for (; n; n--, p += a) { v = pixel(f, depth, p); *d++ = (u16)v; *d++ = (u16)v; }
		else for (; n; n--, p += a) *d++ = (u16)pixel(f, depth, p);
	} else {
		u8 *d = (u8 *)line;
		if (g.xm == 2) for (; n; n--, p += a) { v = pixel(f, depth, p); *d++ = (u8)v; *d++ = (u8)v; }
		else for (; n; n--, p += a) *d++ = (u8)pixel(f, depth, p);
	}
}
#define CONV(f) case f: if (now.depth == 32) conv(f, 32, p); else if (now.depth == 16) conv(f, 16, p); else conv(f, 8, p); break
static void row_conv(const volatile u8 *p)
{
	u32 i, k, v, per;
	const u8 *q = (const u8 *)line;
	u8 *d = (u8 *)line;
	if (now.depth == 8 && g.xm == 2 && g.step == 1 && (now.mode & 255) == F_CLUT8) {     /* widths are multiples of 4 */
		u16 *e = (u16 *)line;
		for (i = g.w >> 2; i; i--) { *e++ = dbl[*p++]; *e++ = dbl[*p++]; *e++ = dbl[*p++]; *e++ = dbl[*p++]; }
		return;
	}
	switch (now.mode & 255) { CONV(F_CLUT8); CONV(F_565); CONV(F_1555); CONV(F_888); CONV(F_8888); }
	if (now.depth >= 8) return;
	per = 8 / now.depth;
	for (i = 0; i < g.wo; i += per) {
		for (k = v = 0; k < per; k++) v = v << now.depth | *q++;
		*d++ = (u8)v;
	}
}
/* n bytes of the border from a on */
static void blank(u32 a, u32 n)
{
	u32 v = border, k;
	for (k = now.depth; k < 32; k <<= 1) v |= v << k;
	for (; n && a & 3; a++, n--) *(volatile u8 *)a = (u8)v;
	for (; n >= 4; a += 4, n -= 4) *(volatile u32 *)a = v;
	for (; n; a++, n--) *(volatile u8 *)a = (u8)v;
}

/* the palette's change: into the CLUT where indices are the pixels, else into tab; 1: the rows are to be drawn again */
static int colours(int own, int all)
{
	u32 i, k = 0, l, best = ~0u, b = border;
	const int clut = (now.mode & 255) == F_CLUT8;
	if (!all) { for (i = 0; i < 256 && cur[i] == s.pal[i]; i++) ; if (i == 256) return 0; }
	for (i = 0; i < 256; i++) cur[i] = s.pal[i];
	border = c->pix24(0);
	if (clut && own) {
		c->clut_set(cur);
		for (i = 0; i < 256; i++) {               /* the border: the darkest colour */
			tab[i] = i; dbl[i] = (u16)(i * 0x101);
			l = (cur[i] >> 16) + (cur[i] >> 8 & 255) + (cur[i] & 255);
			if (l < best) { best = l; k = i; }
		}
		border = k;
		return border != b;
	}
	if (own && all) { c->clut_set(0); border = c->pix24(0); }
	if (clut) for (i = 0; i < 256; i++) { tab[i] = c->pix24(cur[i]); dbl[i] = (u16)((tab[i] & 255) * 0x101); }
	else if (all && now.depth <= 8) for (i = 0; i < 4096; i++) tab4[i] = (u8)c->pix24((i >> 8) * 0x110000 | (i >> 4 & 15) * 0x1100 | (i & 15) * 0x11);
	return clut;
}

static int same(const struct key *a, const struct key *b)
{
	const u32 *x = (const u32 *)a, *y = (const u32 *)b;
	u32 i;
	for (i = 0; i < sizeof *a / 4; i++) if (x[i] != y[i]) return 0;
	return 1;
}
/* the picture goes: an RTG screen behind it gets its CLUT back (Mac.card's: red, green, blue a byte each); the
 * cartridge draws the rest again */
static u32 leave(void)
{
	const u8 *q = (const u8 *)RTGINFO[VS_CLUT];
	u32 i;
	if (!shown) return 0;
	shown = 0;
	SAY("[chunky] chunky plane off\n");
	if (RTGINFO[6] && was.depth == 8 && q) {
		for (i = 0; i < 256; i++, q += 3) cur[i] = (u32)q[0] << 16 | (u32)q[1] << 8 | q[2];
		c->clut_set(cur);
	}
	return 0;
}
/* An RTG screen in front is covered where its bitmap is not the video RAM itself (RTGINFO[13]: Picasso96 memory in
 * system RAM), and at 8 bits where the cartridge can load the CLUT */
static u32 sg_render(u32 h)
{
	static int ram;
	u32 r, y, y1, done = ~0u, all, a, d, n, take;
	int copy, own;
	now.mode = CELL(0x1F4);
	if ((u32)(now.mode >> 8) - 1 >= MODES || (u32)(now.mode & 255) - 1 >= F_8888) return leave();
	now.ptr = (u32)CELL(0x1EC) << 16 | CELL(0x1EE);
	now.mod = CELL(0x1E6);
	now.fb = RTGINFO[1]; now.fbrow = RTGINFO[2]; now.fbw = (u16)RTGINFO[3]; now.fbh = (u16)RTGINFO[4];
	now.h = (u16)h; now.depth = RTGINFO[5] == 24 ? 32 : (u16)RTGINFO[5];
	own = now.depth == 8 && *c->clut_own;
	if (now.fbw > LINE || (RTGINFO[6] && (!RTGINFO[13] || (now.depth == 8 && !own)))) return leave();
	all = !shown || !same(&now, &was);
	if (all) ram = geometry();
	if (!ram) { was = now; return leave(); }
#ifndef RELEASE
	if (!shown || now.mode != was.mode) {
		SAY("[chunky] chunky plane "); DEC(g.w); SAY("x"); DEC(g.h); SAY(" format "); DEC(now.mode & 255);
		SAY(" on "); DEC(g.wo); SAY("x"); DEC(g.ho); SAY(" at "); DEC(g.x0); SAY(","); DEC(g.y0); SAY("\n");
	}
#endif
	r = colours(own, !shown || now.mode != was.mode || now.depth != was.depth);
	all |= r;
	shown = 1; was = now;

	/* the pages first, then the rows: a write in between marks its page again */
	take = ((g.hi - 1) >> 12) - (g.lo >> 12) < BM_PAGES;
	if (take) n = c->mb_take(MBU_CHUNKY, g.lo, g.hi, bm); else n = 1;
	if (!all && !n) return 1 | border << 8;
	copy = g.xm == 1 && g.step == 1 && (now.depth == 32 ? (now.mode & 255) == F_8888 : now.depth == 16 ? (now.mode & 255) == F_1555
	       : own && (now.mode & 255) == F_CLUT8);
	n = g.wo * now.depth / 8; d = now.fb + g.x0 * now.depth / 8;
	if (all) {
		blank(now.fb, g.y0 * now.fbrow);
		for (r = 0, a = now.fb + g.y0 * now.fbrow, y = g.x0 * now.depth / 8; r < g.ho; r++, a += now.fbrow) {
			blank(a, y);
			blank(a + y + n, now.fbw * now.depth / 8 - y - n);
		}
		blank(a, (now.fbh - g.y0 - g.ho) * now.fbrow);
	}
	d += g.y0 * now.fbrow;
	for (r = 0; r < g.ho; r++, d += now.fbrow) {
		y = r * g.h / g.ho;
		a = now.ptr + (u32)((s32)y * g.row);
		if (!all && take) {
			y1 = ((a + g.rb - 1) >> 12) - (g.lo >> 12);
			for (h = (a >> 12) - (g.lo >> 12); h <= y1 && !(bm[h >> 5] >> (h & 31) & 1); h++) ;
			if (h > y1) continue;
		}
		if (copy) { c->row_move(d, a, n); continue; }
		if (y != done) { row_conv((const volatile u8 *)a); done = y; }
		c->row_move(d, (u32)line, n);
	}
	return (all ? 3 : 1) | border << 8;
}

static void sg_wr(u32 off, u32 v)
{
	if (off == 0x388) s.col = (u16)v;
	if (off == 0x38A) s.pal[s.col >> 8] = (u32)(s.col & 255) << 16 | (v & 0xFFFF);
}
/* the board number is there only with the chip set; no picture is left over for the next time */
static void sg_on(int on)
{
	CELL(0x3FC) = on ? BOARD : 0;
	if (!on) { leave(); CELL(0x1F4) = 0; }
}
static const struct sv_ent sg_sv[2] = { { 0x48, 0, sizeof s, &s } };
static const struct sg_ops ops = { sg_wr, sg_render, sg_on, sg_sv };
__attribute__((section(".text.entry"))) const struct sg_ops *sg_main(const struct bm_calls *calls)
{
	c = calls;
	return &ops;
}
