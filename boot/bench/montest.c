/* montest: the mode of the Mac display's monitor driver (monitor/macchipset.c), run by tests/run.py macmonitor from
 * S:User-Startup, before the Workbench opens. Lines on the extension's console (RTGINFO[8]):
 *   "[montest] mode $IIIIIIII "NAME": W x H, D planes, not available $A, total rows R, colour clocks C, first row M"
 *      the display database's entry (GetDisplayInfoData: name, dimensions, display, monitor)
 *   "[montest] screen: OpenScreen error E, MakeScreen M, mode $IIIIIIII, W x H x D, view D,D"
 *      a screen of that size and depth on the mode (OpenScreenTagList, SA_ErrorCode); MakeScreen gives MakeVPort's
 *      result since V39 (intuition autodocs; 0 MVP_OK); GetVPModeID of its ViewPort; the View's DxOffset, DyOffset
 *   "[montest] shown"      a test pattern: a one-pixel white frame on the screen's edge; inside, 2^D colours in squares
 *      of 1/16 of the screen each way, a block of one-pixel columns and one of one-pixel rows in the middle
 *   "[montest] VERTB N in C of F Hz"   vertical blanks (a server on INTB_VERTB) over 5 s of E-clock, the pattern shown
 *   "[montest] done"       once the left mouse button went down and up again; the screen is closed
 * or "[montest] not found" / "[montest] not opened: error E". Library calls by register per the AmigaOS 3.1 autodocs
 * (v40/fd); one HUNK_CODE (p96/elf2hunk.py). Built by "make montest". */
#include <exec/types.h>
#include <graphics/displayinfo.h>
#include <graphics/gfxbase.h>
#include <graphics/rastport.h>
#include <graphics/view.h>
#include <intuition/screens.h>
#include "../monitor/macchipset.h"

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef int s32;

#define RTGINFO ((volatile u32 *)0x00F7F100)
#define CIAA_PRA (*(volatile u8 *)0xBFE001)

s32 mt_main(void);
void vb_code(void);
__asm__(
	"\t.section .text.entry,\"ax\"\n"
	"\t.globl\t_start\n"
	"_start:\n"
	"\tmovem.l\t%d2-%d7/%a2-%a6, -(%sp)\n"
	"\tjsr\tmt_main\n"
	"\tmovem.l\t(%sp)+, %d2-%d7/%a2-%a6\n"
	"\trts\n"
	"\t.text\n"
	/* u32 lc(base, lvo, d0, d1, d2, d3, a0, a1) */
	"\t.globl\tlc\n"
	"lc:\n"
	"\tmovem.l\t%d2-%d7/%a2-%a6, -(%sp)\n"
	"\tmove.l\t48(%sp), %a6\n"
	"\tmove.l\t52(%sp), %d7\n"
	"\tmovem.l\t56(%sp), %d0-%d3/%a0-%a1\n"
	"\tjsr\t0(%a6, %d7.l)\n"
	"\tmovem.l\t(%sp)+, %d2-%d7/%a2-%a6\n"
	"\trts\n"
	/* the VERTB server: is_Data in a1, Z set so that the chain goes on (exec autodocs AddIntServer) */
	"\t.globl\tvb_code\n"
	"vb_code:\n"
	"\taddq.l\t#1, (%a1)\n"
	"\tmoveq\t#0, %d0\n"
	"\trts\n");
u32 lc(void *base, s32 lvo, u32 d0, u32 d1, u32 d2, u32 d3, u32 a0, u32 a1);
static void *SysBase, *GfxBase, *IntBase, *TimerBase;
#define EX(lvo, d0, d1, a0, a1)         lc(SysBase, lvo, (u32)(d0), (u32)(d1), 0, 0, (u32)(a0), (u32)(a1))
#define GF(lvo, d0, d1, d2, d3, a0, a1) lc(GfxBase, lvo, (u32)(d0), (u32)(d1), (u32)(d2), (u32)(d3), (u32)(a0), (u32)(a1))
#define OpenLibrary(n, v)               EX(-552, v, 0, 0, n)
#define GetDisplayInfoData(b, n, t, id) GF(-756, n, t, id, 0, 0, b)
#define SetAPen(rp, c)                  GF(-342, c, 0, 0, 0, 0, rp)
#define RectFill(rp, x0, y0, x1, y1)    GF(-306, x0, y0, x1, y1, 0, rp)
#define SetRGB32(vp, n, r, g, b)        GF(-852, n, r, g, b, vp, 0)

static void say(const char *s) { if (RTGINFO[8]) ((void (*)(const char *))RTGINFO[8])(s); }
static char ln[240], *lp;
static void s_(const char *s) { while (*s) *lp++ = *s++; }
static void d_(s32 v)
{
	char t[12];
	s32 n = 0;
	u32 u = v < 0 ? -(u32)v : (u32)v;
	if (v < 0) *lp++ = '-';
	do { t[n++] = (char)('0' + u % 10); u /= 10; } while (u);
	while (n) *lp++ = t[--n];
}
static void x_(u32 v, s32 n) { while (n--) *lp++ = "0123456789ABCDEF"[(v >> (4 * n)) & 15]; }
static void out(void) { s_("\n"); *lp = 0; say(ln); lp = ln; }

static u8 vb_int[22];                            /* struct Interrupt (exec/interrupts.h) */
static volatile u32 vb_n;
static u32 tio[10];                              /* struct timerequest */

static u32 eclock(u32 *hz)
{
	u32 ev[2], f = lc(TimerBase, -60, 0, 0, 0, 0, (u32)ev, 0);
	if (hz) *hz = f;
	return ev[1];
}

/* the colours: 0 black, the last white, between them the bits of the number spread over red, green and blue, so that
 * neighbours differ */
static void colours(struct ViewPort *vp, u32 n)
{
	u32 i, b, r, g, bl, c;
	for (i = 0; i < n; i++) {
		for (r = g = bl = 0, b = 0, c = i; b < 8; b++, c >>= 1)
			if (c & 1) { if (b % 3 == 0) r |= 0x80000000u >> b / 3; else if (b % 3 == 1) g |= 0x80000000u >> b / 3; else bl |= 0x80000000u >> b / 3; }
		if (i == n - 1) r = g = bl = 0xFFFFFFFFu;
		SetRGB32(vp, i, r, g, bl);
	}
}

static void pattern(struct RastPort *rp, u32 w, u32 h, u32 n)
{
	u32 x, y, cw = w / 16, ch = h / 16, x0, y0;
	for (y = 0; y < 16; y++) for (x = 0; x < 16; x++) {
		SetAPen(rp, (y * 16 + x) % n);
		RectFill(rp, x * cw, y * ch, x == 15 ? w - 1 : x * cw + cw - 1, y == 15 ? h - 1 : y * ch + ch - 1);
	}
	x0 = w / 2 - 64; y0 = h / 2 - 32;
	for (x = 0; x < 64; x++) { SetAPen(rp, x & 1 ? n - 1 : 0); RectFill(rp, x0 + x, y0, x0 + x, y0 + 63); }
	for (y = 0; y < 64; y++) { SetAPen(rp, y & 1 ? n - 1 : 0); RectFill(rp, x0 + 64, y0 + y, x0 + 127, y0 + y); }
	SetAPen(rp, n - 1);
	RectFill(rp, 0, 0, w - 1, 0); RectFill(rp, 0, h - 1, w - 1, h - 1);
	RectFill(rp, 0, 0, 0, h - 1); RectFill(rp, w - 1, 0, w - 1, h - 1);
}

s32 mt_main(void)
{
	struct NameInfo nm;
	struct DimensionInfo dim;
	struct DisplayInfo dsp;
	struct MonitorInfo mon;
	struct Screen *sc;
	struct View *vw;
	u32 w, h, dp, err = 0, e0, e1, v0, v1, hz, i;
	lp = ln;
	SysBase = *(void **)4;
	GfxBase = (void *)OpenLibrary("graphics.library", 39);
	IntBase = (void *)OpenLibrary("intuition.library", 39);
	if (!GfxBase || !IntBase) { say("[montest] no libraries\n"); return 20; }
	for (i = 0; i < sizeof nm; i++) ((u8 *)&nm)[i] = 0;
	if (!GetDisplayInfoData(&dim, sizeof dim, DTAG_DIMS, MC_MODE_ID) || !GetDisplayInfoData(&dsp, sizeof dsp, DTAG_DISP, MC_MODE_ID) ||
	    !GetDisplayInfoData(&mon, sizeof mon, DTAG_MNTR, MC_MODE_ID)) { say("[montest] not found\n"); return 5; }
	GetDisplayInfoData(&nm, sizeof nm, DTAG_NAME, MC_MODE_ID);
	w = dim.Nominal.MaxX - dim.Nominal.MinX + 1; h = dim.Nominal.MaxY - dim.Nominal.MinY + 1; dp = dim.MaxDepth;
	s_("[montest] mode $"); x_(MC_MODE_ID, 8); s_(" \""); s_((char *)nm.Name); s_("\": "); d_(w); s_(" x "); d_(h); s_(", "); d_(dp);
	s_(" planes, not available $"); x_(dsp.NotAvailable, 4); s_(", total rows "); d_(mon.TotalRows);
	s_(", colour clocks "); d_(mon.TotalColorClocks); s_(", first row "); d_(mon.MinRow); out();
	{
		u32 tags[] = { SA_Width, w, SA_Height, h, SA_Depth, dp, SA_DisplayID, MC_MODE_ID, SA_Type, CUSTOMSCREEN, SA_Quiet, 1,
		               SA_ShowTitle, 0, SA_ErrorCode, (u32)&err, 0, 0 };
		sc = (struct Screen *)lc(IntBase, -612, 0, 0, 0, 0, 0, (u32)tags);       /* OpenScreenTagList */
	}
	if (!sc) { s_("[montest] not opened: error "); d_(err); out(); return 5; }
	colours(&sc->ViewPort, 1u << dp);
	pattern(&sc->RastPort, w, h, 1u << dp);
	vw = (struct View *)lc(IntBase, -294, 0, 0, 0, 0, 0, 0);                     /* ViewAddress */
	i = lc(IntBase, -378, 0, 0, 0, 0, (u32)sc, 0);                               /* MakeScreen */
	lc(IntBase, -390, 0, 0, 0, 0, 0, 0);                                         /* RethinkDisplay */
	s_("[montest] screen: OpenScreen error "); d_(err); s_(", MakeScreen "); d_(i); s_(", mode $");
	x_(GF(-792, 0, 0, 0, 0, &sc->ViewPort, 0), 8); s_(", "); d_(sc->Width); s_(" x "); d_(sc->Height); s_(" x "); d_(sc->BitMap.Depth);
	s_(", view "); d_(vw->DxOffset); s_(","); d_(vw->DyOffset); out();
	for (i = 0; i < 4; i++) GF(-270, 0, 0, 0, 0, 0, 0);                          /* WaitTOF */
	say("[montest] shown\n");

	*(u16 *)((u8 *)tio + 18) = sizeof tio;
	if (EX(-444, 2, 0, "timer.device", tio)) { say("[montest] no timer.device\n"); return 20; }       /* OpenDevice UNIT_ECLOCK */
	TimerBase = (void *)tio[5];
	vb_int[8] = 2; *(const char **)(vb_int + 10) = "montest"; *(volatile u32 **)(vb_int + 14) = &vb_n;
	*(void (**)(void))(vb_int + 18) = vb_code;
	EX(-168, 5, 0, 0, vb_int);                                                   /* AddIntServer INTB_VERTB */
	/* from one vertical blank to another, so that the count is exact */
	for (v0 = vb_n; vb_n == v0; ) ;
	e0 = eclock(&hz); v0 = vb_n;
	do {
		for (v1 = vb_n; vb_n == v1; ) ;
		e1 = eclock(0); v1 = vb_n;
	} while (e1 - e0 < 5 * hz);
	EX(-174, 5, 0, 0, vb_int);                                                   /* RemIntServer */
	s_("[montest] VERTB "); d_(v1 - v0); s_(" in "); d_(e1 - e0); s_(" of "); d_(hz); s_(" Hz"); out();
	while (CIAA_PRA & 0x40) GF(-270, 0, 0, 0, 0, 0, 0);
	while (!(CIAA_PRA & 0x40)) GF(-270, 0, 0, 0, 0, 0, 0);
	EX(-450, 0, 0, 0, tio);                                                      /* CloseDevice */
	lc(IntBase, -66, 0, 0, 0, 0, (u32)sc, 0);                                    /* CloseScreen */
	say("[montest] done\n");
	return 0;
}
