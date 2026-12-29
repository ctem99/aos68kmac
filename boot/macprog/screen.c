/* The Amiga's screen of the Mac programs: one of its own with one window, as large as the Workbench's, opened behind the others (shell.c shows it). What changes.c finds new in the Mac's picture is drawn
 * on it: into a screen of a graphics card by Picasso96, into the bitplanes of a chip set screen by the CPU.
 * The Mac does not draw into the card's memory itself: Picasso96 gives its address only under a lock, moves the bit map between two locks, and
 * switches no screen while one is held (Picasso96API autodoc, "bitmaps").
 * ENV:MacPrograms/Screen, "WIDTHxHEIGHT" or "WIDTHxHEIGHTxBITS" (1, 2, 4 or 8 bits; 0x0: the Workbench's size): another size, fewer or more colours */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <intuition/intuitionbase.h>
#include <intuition/screens.h>
#include <graphics/gfx.h>
#include <graphics/gfxbase.h>
#include <graphics/videocontrol.h>
#include "macprog.h"
#define MIN_W 512                         /* the Macintosh's first screen, which programs count on */
#define MIN_H 342
#define NOID  0xFFFFFFFFu
#ifndef CHIP_BITS
#define CHIP_BITS 4                       /* colours on a chip set screen, bits */
#endif
struct Window *mac_window;
static struct Screen *scr;
static void *P96;                         /* 0: not a graphics card's screen */
static u32 id, planes, left, top;             /* left, top: where the picture lies on a larger screen */
static u16 *none;
static u32 *line;                         /* rows of a picture of fewer than 8 bits, a byte a pixel */
#define LINES 16
static u32 wide[256];                     /* the pixels of a byte of the picture (1 bit: of half a one), a byte each */
static volatile u8 drawn;
#ifdef DRAWTIME                           /* make CDEF=-DDRAWTIME: the processor's time for the drawing, into the log every two seconds */
static void *TB; static u32 t_all, t_show, n_call, n_rect, n_px, t_tick, t_lag, n_lag;     /* t_lag: from the tick that reads the hand to the pointer on the screen */
static u32 now(void) { u32 e[2]; lc(TB, -60, 0, 0, 0, 0, (u32)e, 0, 0, 0); return e[1]; }
#endif
/* a library call with d0-d7, a0-a2 from r */
u32 lcr(void *base, s32 lvo, const u32 *r);
__asm__("	.text\n	.even\n	.globl lcr\nlcr:	movem.l %d2-%d7/%a2-%a6,-(%sp)\n	move.l 48(%sp),%a6\n	move.l 52(%sp),%a5\n	move.l 56(%sp),%a4\n"
	"	movem.l (%a4),%d0-%d7/%a0-%a2\n	jsr 0(%a6,%a5.l)\n	movem.l (%sp)+,%d2-%d7/%a2-%a6\n	rts\n");
#define intui(o, d0, d1, a0, a1)  lc(IntuitionBase, o, d0, d1, 0, 0, a0, a1, 0, 0)
#define gfx(o, d0, d1, a0, a1)    lc(GfxBase, o, d0, d1, 0, 0, a0, a1, 0, 0)

/* ---- which screen ---- */
static u32 num(const char **s) { u32 v = 0; while (**s >= '0' && **s <= '9') v = v * 10 + *(*s)++ - '0'; if (**s) (*s)++; return v; }
static u32 p96_id(u32 i, u32 what) { return lc(P96, -84, i, what, 0, 0, 0, 0, 0, 0); }                 /* p96GetModeIDAttr: 0 width, 1 height, 2 depth, 6 a card's */
static const char *screen_open(const struct args *a)
{
	char v[32]; const char *s = v; struct Screen *wb; u32 own, w = 0, h = 0, bits = 0, wid = NOID, card = 0, wbh = 0, var[11] = { 0, (u32)"MacPrograms/Screen", (u32)v, 31 };
	(void)a;
	if (!IntuitionBase || !GfxBase) return "";
	if (windows_open()) return 0;
	if ((s32)lcr(DOSBase, -906, var) > 0) { w = num(&s); h = num(&s); bits = num(&s); }                              /* GetVar */
	own = w && h;
	if ((wb = (void *)intui(-510, 0, 0, (u32)"Workbench", 0))) {                    /* LockPubScreen */
		wid = gfx(-792, 0, 0, (u32)&wb->ViewPort, 0);                           /* GetVPModeID */
		if (wid != NOID && wid & 0x8000) wbh = wb->Height;                      /* a chip set mode of 640 pixels or more */
		if (!w || !h) { w = wb->Width; h = wb->Height; }
		intui(-516, 0, 0, 0, (u32)wb);
	}
	if (!w || !h) { w = 640; h = 400; }
	P96 = (void *)exec(-552, 2, 0, 0, (u32)"Picasso96API.library");
	if (P96) {                                /* 8 bits on a graphics card: the Workbench's own mode, or the one next to the size */
		if (wid != NOID && p96_id(wid, 6) && p96_id(wid, 2) == 8 && p96_id(wid, 0) == w && p96_id(wid, 1) == h) id = wid;
		else {
			struct TagItem t[] = { { TAG_USER + 99, w < 640 ? 640 : w }, { TAG_USER + 100, h < MIN_H ? 480 : h }, { TAG_USER + 101, 8 }, { TAG_DONE, 0 } };
			id = lc(P96, -60, 0, 0, 0, 0, (u32)t, 0, 0, 0);                 /* p96BestModeIDTagList: NominalWidth, NominalHeight, Depth */
			if (id != NOID && p96_id(id, 6) && p96_id(id, 2) == 8) {
				u32 sw = p96_id(id, 0), sh = p96_id(id, 1);
				if (!own || w > sw || w < MIN_W) w = sw;
				if (!own || h > sh || h < MIN_H) h = sh;
			} else id = NOID;
		}
		card = id != NOID;
		if (!card) { exec(-414, 0, 0, 0, (u32)P96); P96 = 0; }
	}
	if (card) planes = 8, fb_depth = 8;
	else {                                    /* the chip set: the Workbench's mode, interlaced where it is too low for Mac programs */
		id = wbh ? wid : 0x8000;
		if (w < MIN_W) w = 640;
		if (h < MIN_H) h *= 2;
		if (h < MIN_H) h = 400;
		if (h > wbh) id |= LACE;
		if (gfx(-726, id, 0, 0, 0) == 0) { id = 0x8004; w = 640; h = 400; }     /* FindDisplayInfo */
		fb_depth = CHIP_BITS;
		if (bits) fb_depth = bits;
		if (fb_depth > 4 && !(((struct GfxBase *)GfxBase)->ChipRevBits0 & 8)) fb_depth = 4;      /* eight bitplanes: Lisa */
		planes = fb_depth;
	}
	if (bits && bits < fb_depth) fb_depth = bits;
	fb_depth = fb_depth >= 8 ? 8 : fb_depth >= 4 ? 4 : fb_depth >= 2 ? 2 : 1;
	if (!card) planes = fb_depth;
	fb_w = w & ~31u; fb_h = h;                /* whole longs a row at every depth, and 32 pixels a turn in planar() */
	if (fb_w > 2048) fb_w = 2048;
	fb_bpr = fb_w * fb_depth / 8;
	if (card) left = (p96_id(id, 0) - fb_w) / 2;
	if (fb_h > (PIC_TABS - 4) * 0x40000 / fb_bpr) fb_h = (PIC_TABS - 4) * 0x40000 / fb_bpr;
	if (card) top = (p96_id(id, 1) - fb_h) / 2;
	return 0;
}

/* ---- drawing ---- */
/* Rows of the picture, 32 pixels at a time, into the bitplanes. In the d longs of 32 pixels of d bits a pixel's number has its upper bits in the long's number, and
 * the bit's number stands at the long's end; a TURN changes a bit of the one for a bit of the other, in all pairs of longs, until the long's number is the bit's */
#define TURN(a, b, s, m) t = (a ^ b >> s) & m; a ^= t; b ^= t << s;
static void planar2(const u32 *s, u32 *const *to, u32 n)
{
	u32 i, t, v0, v1;
	for (i = 0; i < n; i++, s += 2) {
		v0 = s[0]; v1 = s[1];
		TURN(v0, v1, 16, 0x0000FFFF)
		TURN(v0, v1, 8, 0x00FF00FF)
		TURN(v0, v1, 4, 0x0F0F0F0F)
		TURN(v0, v1, 2, 0x33333333)
		TURN(v0, v1, 1, 0x55555555)
		to[0][i] = v1; to[1][i] = v0;
	}
}
static void planar4(const u32 *s, u32 *const *to, u32 n)
{
	u32 i, t, v0, v1, v2, v3;
	for (i = 0; i < n; i++, s += 4) {
		v0 = s[0]; v1 = s[1]; v2 = s[2]; v3 = s[3];
		TURN(v0, v2, 16, 0x0000FFFF) TURN(v1, v3, 16, 0x0000FFFF)
		TURN(v0, v1, 8, 0x00FF00FF) TURN(v2, v3, 8, 0x00FF00FF)
		TURN(v0, v2, 4, 0x0F0F0F0F) TURN(v1, v3, 4, 0x0F0F0F0F)
		TURN(v0, v1, 2, 0x33333333) TURN(v2, v3, 2, 0x33333333)
		TURN(v0, v2, 1, 0x55555555) TURN(v1, v3, 1, 0x55555555)
		to[0][i] = v3; to[1][i] = v1; to[2][i] = v2; to[3][i] = v0;
	}
}
static void planar8(const u32 *s, u32 *const *to, u32 n)
{
	u32 i, t, v0, v1, v2, v3, v4, v5, v6, v7;
	for (i = 0; i < n; i++, s += 8) {
		v0 = s[0]; v1 = s[1]; v2 = s[2]; v3 = s[3]; v4 = s[4]; v5 = s[5]; v6 = s[6]; v7 = s[7];
		TURN(v0, v4, 16, 0x0000FFFF) TURN(v1, v5, 16, 0x0000FFFF) TURN(v2, v6, 16, 0x0000FFFF) TURN(v3, v7, 16, 0x0000FFFF)
		TURN(v0, v2, 8, 0x00FF00FF) TURN(v1, v3, 8, 0x00FF00FF) TURN(v4, v6, 8, 0x00FF00FF) TURN(v5, v7, 8, 0x00FF00FF)
		TURN(v0, v1, 4, 0x0F0F0F0F) TURN(v2, v3, 4, 0x0F0F0F0F) TURN(v4, v5, 4, 0x0F0F0F0F) TURN(v6, v7, 4, 0x0F0F0F0F)
		TURN(v0, v4, 2, 0x33333333) TURN(v1, v5, 2, 0x33333333) TURN(v2, v6, 2, 0x33333333) TURN(v3, v7, 2, 0x33333333)
		TURN(v0, v2, 1, 0x55555555) TURN(v1, v3, 1, 0x55555555) TURN(v4, v6, 1, 0x55555555) TURN(v5, v7, 1, 0x55555555)
		to[0][i] = v7; to[1][i] = v5; to[2][i] = v3; to[3][i] = v1; to[4][i] = v6; to[5][i] = v4; to[6][i] = v2; to[7][i] = v0;
	}
}
void chunky_planar(const u32 *s, struct BitMap *b, u32 y, u32 n, u32 depth)
{
	static u32 none_[80]; u32 i, *to[8];
	for (i = 0; i < 8; i++) to[i] = i < depth ? (u32 *)(b->Planes[i] + y * b->BytesPerRow) : none_;
	planar8(s, to, n / 32);
}
static void planar(u32 x, u32 y, u32 w, u32 h)
{
	struct BitMap *b = scr->RastPort.BitMap;
	u32 i, k, n, d = pic_depth, *to[8]; const u32 *s;
	n = (((x + w + 31) & ~31u) - (x & ~31u)) / 32; x &= ~31u;
	for (; h; h--, y++) {
		s = (const u32 *)(pic_seen + y * pic_bpr + x * d / 8);
		for (i = 0; i < planes; i++) to[i] = (u32 *)(b->Planes[i] + y * b->BytesPerRow + x / 8);
		if (d == 1) for (k = 0; k < n; k++) to[0][k] = s[k];
		else if (d == 2) planar2(s, to, n);
		else if (d == 4) planar4(s, to, n);
		else planar8(s, to, n);
		for (i = d; i < planes; i++) for (k = 0; k < n; k++) to[i][k] = 0;
	}
}
static void chunky(u32 x, u32 y, u32 w, u32 h)
{
	struct { const void *mem; s16 bpr, pad; u32 format; } ri = { pic_seen + y * pic_bpr + x, pic_bpr, 0, 1 };      /* struct RenderInfo, RGBFB_CLUT */
	u32 r[11] = { 0, 0, x, y, w, h, 0, 0, (u32)&ri, (u32)mac_window->RPort, 0 }, k, n, i;
	if (pic_depth == 8) { lcr(P96, -102, r); return; }                      /* p96WritePixelArray */
	for (; h; h -= n, y += n) {
		n = h > LINES ? LINES : h;
		for (k = 0; k < n; k++) {
			const u8 *s = pic_seen + (y + k) * pic_bpr + x * pic_depth / 8; u32 *t = line + k * w / 4;
			if (pic_depth == 1) for (i = 0; i < w; i += 8, s++) { *t++ = wide[*s >> 4]; *t++ = wide[*s & 15]; }
			else if (pic_depth == 2) for (i = 0; i < w; i += 4) *t++ = wide[*s++];
			else for (i = 0; i < w; i += 4, s += 2) *t++ = wide[s[0]] << 16 | wide[s[1]];
		}
		ri.mem = line; ri.bpr = w; r[3] = y; r[5] = n;
		lcr(P96, -102, r);
	}
}
static void wide_make(void)
{
	u32 i, k, d = pic_depth, n = d == 1 ? 16 : 256, p = d == 4 ? 2 : 4;
	for (i = 0; i < n; i++) for (wide[i] = 0, k = p; k--; ) wide[i] |= (i >> k * d & ((1 << d) - 1)) << k * 8;
}
static void show(u32 x, u32 y, u32 w, u32 h)
{
#ifdef DRAWTIME
	u32 t = now(); n_rect++; n_px += w * h;
#endif
	if (P96) chunky(x, y, w, h); else planar(x, y, w, h);
#ifdef DRAWTIME
	t_show += now() - t;
#endif
}
static void colours(void)
{
	static u32 t[2 + 256 * 3]; u32 i, n = 1 << planes;
	pic_rgb_new = 0;
	t[0] = n << 16;
	for (i = 0; i < n * 3; i++) t[1 + i] = i / 3 >> pic_depth ? 0 : pic_rgb[i / 3][i % 3] * 0x01010101u;      /* what the picture does not use: black */
	t[1 + n * 3] = 0;
	if (((struct Library *)GfxBase)->lib_Version >= 39) gfx(-882, 0, 0, (u32)&scr->ViewPort, (u32)t);                /* LoadRGB32 */
	else for (i = 0; i < n && i < 32; i++) lc(GfxBase, -288, i, t[1 + i * 3] >> 28, t[2 + i * 3] >> 28, t[3 + i * 3] >> 28, (u32)&scr->ViewPort, 0, 0, 0);
}
/* is another screen in front, and does it cover this one: then what changes is drawn when it is seen again. Over another screen the Amiga's pointer is seen:
 * Intuition shows that of the active window, which is still this one until the user has clicked there */
static void pointer(int amiga)            /* SetPointer, ClearPointer: over its own screen the Mac draws its own */
{
	if (amiga) intui(-60, 0, 0, (u32)mac_window, 0);
	else lc(IntuitionBase, -270, 1, 16, 0, 0, (u32)mac_window, (u32)none, 0, 0);
}
static int covered(void)
{
	static u8 behind = 1; struct Screen *s; int c = 0; u8 b;
	exec(-132, 0, 0, 0, 0);                   /* Forbid */
	s = ((struct IntuitionBase *)IntuitionBase)->FirstScreen;
	b = s != scr;
	for (; s && s != scr; s = s->NextScreen) if (s->TopEdge <= 0) c = 1;
	if (scr->FirstWindow != mac_window || mac_window->NextWindow) c = 1;            /* a requester of shell.c's lies on it: the bitplanes know no windows */
	exec(-138, 0, 0, 0, 0);
	if (b != behind) pointer(behind = b);
	return c;
}
static s32 draw(u32 *a)
{
	static u32 depth;
	(void)a;
	if (!mac_window || covered()) return 0;
	if (pic_depth != depth) { depth = pic_depth; if (depth < 8) wide_make(); }
	if (pic_rgb_new) colours();
	{
#ifdef DRAWTIME
		u32 t = now();
#endif
		changes(show);
#ifdef DRAWTIME
		t_all += now() - t; n_call++;
#endif
	}
	drawn = 1;
	return 0;
}
#ifdef DRAWTIME
static s32 draw_now(u32 *a) { draw(a); t_lag += now() - t_tick; n_lag++; return 0; }
#define draw draw_now
#endif
void screen_now(void) { host_call(draw, 0); }
#undef draw
static const char *screen_start(void)
{
	if (win_on) return windows_start();
	/* a requester on this screen has the Mac's colours, of which the first is white and the last black: detail, block, text, shine, shadow, fill, its text, background, highlight, the bar's three */
	u16 k = (1 << planes) - 1, pens[] = { 0, k, k, 0, k, k, 0, 0, k, k, 0, k, 0xFFFF };
	struct TagItem t[] = { { SA_Pens, (u32)pens }, { SA_Width, P96 ? 0 : fb_w }, { SA_Height, fb_h }, { SA_Depth, planes }, { SA_DisplayID, id }, { SA_Quiet, 1 }, { SA_Behind, 1 }, { SA_ShowTitle, 0 },
		{ SA_Title, (u32)"Macintosh Software Support" }, { TAG_DONE, 0 } };
	struct TagItem w[] = { { WA_CustomScreen, 0 }, { WA_Left, left }, { WA_Top, top }, { WA_Width, fb_w }, { WA_Height, fb_h }, { WA_Backdrop, 1 }, { WA_Borderless, 1 },
		{ WA_Activate, 0 }, { WA_RMBTrap, 1 }, { WA_ReportMouse, 1 }, { WA_IDCMP, IDCMP_RAWKEY | IDCMP_MOUSEBUTTONS | IDCMP_MOUSEMOVE }, { TAG_DONE, 0 } };
	if (P96) { t[1].ti_Data = p96_id(id, 0); t[2].ti_Data = p96_id(id, 1); }
	none = (u16 *)AllocMem(16, 0x10002);
	line = (u32 *)AllocMem(fb_w * LINES, 0);
	if (!none || !line || !changes_open()) return "There is not enough free memory for the screen.";
	scr = (void *)intui(-612, 0, 0, 0, (u32)t);
	if (!scr) return "The screen for Macintosh programs could not be opened.";
	if (!P96 && ((struct Library *)GfxBase)->lib_Version >= 39 && !(gfx(-960, 0, 12, (u32)scr->RastPort.BitMap, 0) & 8)) return "This screen mode cannot be drawn on.";      /* GetBitMapAttr BMA_FLAGS, BMF_STANDARD */
	if (P96) gfx(-234, 255, 0, 0, (u32)&scr->RastPort);                     /* SetRast: black round a smaller picture (the Mac's last colour) */
	else if (((struct Library *)GfxBase)->lib_Version >= 39) {              /* round the picture black as well, not its first colour, the Mac's white: an ECS or AGA chip set's blank border */
		static struct TagItem v[] = { { VTAG_BORDERBLANK_SET, 0 }, { TAG_DONE, 0 } };
		gfx(-708, 0, 0, (u32)scr->ViewPort.ColorMap, (u32)v);           /* VideoControl */
		intui(-378, 0, 0, (u32)scr, 0); intui(-390, 0, 0, 0, 0);        /* MakeScreen, RethinkDisplay */
	}
	w[0].ti_Data = (u32)scr;
	if (!(mac_window = (void *)intui(-606, 0, 0, 0, (u32)w))) return "The window for Macintosh programs could not be opened.";
#ifdef DRAWTIME
	TB = (void *)exec(-276, 0, 0, (u32)SysBase + 350, (u32)"timer.device");
	mlog("picture at %d,%d of its screen; bitplanes %x, a row %d\n", left, top, P96 ? 0 : (u32)scr->RastPort.BitMap->Planes, P96 ? 0 : scr->RastPort.BitMap->BytesPerRow);
#endif
	mlog("screen: mode %x, %d x %d, %d bits, %s; depth at %x, row %x, colours %x\n", id, fb_w, fb_h, fb_depth, P96 ? "Picasso96" : "chip set", (u32)&pic_depth, (u32)&pic_bpr, (u32)pic_rgb);
	return 0;
}
static void screen_tick(u32 n)
{
	if (win_on) { windows_tick(n); return; }
	if (!drawn) draw(0);
	drawn = 0;
#ifdef DRAWTIME
	if (n % 120 == 0) { mlog("draw: %d calls, %d rectangles, %d pixels; E clocks: all %d, of it showing %d\n", n_call, n_rect, n_px, t_all, t_show); n_call = n_rect = n_px = t_all = t_show = 0; }
	if (n % 120 == 0) { mlog("pointer: %d moves, E clocks from the tick to the screen %d\n", n_lag, t_lag); n_lag = t_lag = 0; }
	t_tick = now();
#endif
	(void)n;
}
static void screen_close(void)
{
	if (win_on) { windows_close(); return; }
	if (mac_window) intui(-72, 0, 0, (u32)mac_window, 0);
	mac_window = 0;
	if (scr) intui(-66, 0, 0, (u32)scr, 0);
	scr = 0;
	if (none) FreeMem(none, 16);
	if (line) FreeMem(line, fb_w * LINES);
	changes_close();
	if (P96) exec(-414, 0, 0, 0, (u32)P96);
}
const struct part screen_part = { screen_open, screen_start, screen_tick, screen_close };
