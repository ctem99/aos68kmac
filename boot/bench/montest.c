/* montest: the modes of the Mac displays' monitor driver (monitor/macchipset.c), run by tests/run.py macmonitor from
 * S:User-Startup, before the Workbench opens. The mode of the Mac screen's size, then that size's HAM mode; with the
 * argument OTHERS instead the modes of the smaller Mac sizes (p96/macmodes.h, those that fit, in its order). Lines on the
 * extension's console (RTGINFO[8]), each with the mode's display ID:
 *   "[montest] $IIIIIIII "NAME": W x H, D planes, not available $A, total rows R, colour clocks C, first row M"
 *      the display database's entry (GetDisplayInfoData: name, dimensions, display, monitor)
 *   "[montest] $IIIIIIII screen: OpenScreen error E, MakeScreen M, mode $IIIIIIII, W x H x D, view D,D"
 *      a screen of that size and depth on the mode (OpenScreenTagList, SA_ErrorCode); MakeScreen gives MakeVPort's
 *      result since V39 (intuition autodocs; 0 MVP_OK); GetVPModeID of its ViewPort; the View's DxOffset, DyOffset
 *   "[montest] $IIIIIIII shown, drawn in N ms"      a test pattern: a one-pixel white frame on the screen's edge; inside, 2^D colours in
 *      squares of 1/16 of the screen each way, a block of one-pixel columns and one of one-pixel rows in the middle; HAM:
 *      16 bands, each a base colour and then a change of one component every 8 pixels (ham_pattern)
 *   "[montest] $IIIIIIII beam: BEAMCON0 $BBBB, L lines of C colour clocks"   the registers' cells (the extension's own line for
 *      a new beam comes 16 times at most)
 *   "[montest] $IIIIIIII VERTB N in C of F Hz; renders R, idle I, full U, rows W, VIA clocks V"   vertical blanks (a server
 *      on INTB_VERTB) over 3 s of E-clock, once that clock runs evenly (settle), the pattern shown; the renderer's counters
 *   "[montest] $IIIIIIII button down" when the left mouse button is held,
 *   "[montest] $IIIIIIII closed"     once it went up again
 * "[montest] done" at the end, or "[montest] $IIIIIIII not found" / "... not opened: error E" for a mode (the next one
 * follows). Library calls by register per the AmigaOS 3.1 autodocs (v40/fd); one HUNK_CODE (p96/elf2hunk.py). Built by
 * "make montest". */
#include <exec/types.h>
#include <graphics/displayinfo.h>
#include <graphics/gfxbase.h>
#include <graphics/rastport.h>
#include <graphics/view.h>
#include <intuition/screens.h>
#include "../monitor/macchipset.h"
#include "../cart/diag.h"

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef int s32;

#define RTGINFO ((volatile u32 *)0x00F7F100)
#define CIAA_PRA (*(volatile u8 *)0xBFE001)
#define CUS_CELL(r) (*(volatile u16 *)(0xDFF000 + (r)))     /* a write-only register's cell here holds what was written */

s32 mt_main(const char *arg);
void vb_code(void);
__asm__(
	"\t.section .text.entry,\"ax\"\n"
	"\t.globl\t_start\n"
	"_start:\n"
	"\tmovem.l\t%d2-%d7/%a2-%a6, -(%sp)\n"
	"\tmove.l\t%a0, -(%sp)\n"
	"\tjsr\tmt_main\n"
	"\taddq.l\t#4, %sp\n"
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
static void id_(u32 id) { s_("[montest] $"); x_(id, 8); }

/* a value of the extension's diagnostic table (cart/diag.h), 0 where it has none */
static u32 cell(u32 id)
{
	const struct dx_tab *t = (const struct dx_tab *)RTGINFO[DX_SLOT];
	u32 p, i;
	for (p = 0; p < t->nparts; p++)
		for (i = 0; i < t->part[p].n; i++)
			if (t->part[p].ent[i].id == id) return *(volatile u32 *)t->part[p].ent[i].addr;
	return 0;
}

static u8 vb_int[22];                            /* struct Interrupt (exec/interrupts.h) */
static volatile u32 vb_n;
static u32 tio[10];                              /* struct timerequest */

static u32 eclock(u32 *hz)
{
	u32 ev[2], f = lc(TimerBase, -60, 0, 0, 0, 0, (u32)ev, 0);
	if (hz) *hz = f;
	return ev[1];
}

/* until the E-clock runs with the extension's tick count (783360 / 200 Hz) again: after long renders the virtual CIAs pay
 * the counts back that they owe (cart/vecs.c cia_owed), faster than the clock; 0: not within 400 looks */
static u32 settle(void)
{
	u32 i, e, t, hz, n;
	for (i = 0; i < 400; i++) {
		e = eclock(&hz); t = cell(D_TICKS);
		for (n = 0; n < 8; n++) GF(-270, 0, 0, 0, 0, 0, 0);                  /* WaitTOF */
		e = eclock(0) - e; t = (cell(D_TICKS) - t) * 181;
		if (e < t + t / 50 && e + t / 50 > t) return 1;
	}
	return 0;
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

/* HAM8 (AGA: the pixel's bits 7-6 0 a colour register, 1 blue, 2 red, 3 green changed to its bits 5-0; graphics puts the
 * BitMap's two upper planes into the chips' lower two): band b starts each line with register 4 b, then each cell of 8
 * pixels changes blue, red, green in turn to (5 cell + 7 b) & 63; the frame as above in a register of its own (63, white) */
static void ham_pattern(struct RastPort *rp, u32 w, u32 h)
{
	u32 b, x, ch = h / 16, y0, y1;
	for (b = 0; b < 16; b++) {
		y0 = b * ch; y1 = b == 15 ? h - 1 : y0 + ch - 1;
		for (x = 0; x < w; x += 8) {
			SetAPen(rp, x ? (x / 8 % 3 + 1) << 6 | ((x / 8 * 5 + b * 7) & 63) : b * 4);
			RectFill(rp, x, y0, x + 7, y1);
		}
	}
	SetAPen(rp, 63);
	RectFill(rp, 0, 0, w - 1, 0); RectFill(rp, 0, h - 1, w - 1, h - 1);
	RectFill(rp, w - 1, 0, w - 1, h - 1);
}

static void mode(u32 id)
{
	struct NameInfo nm;
	struct DimensionInfo dim;
	struct DisplayInfo dsp;
	struct MonitorInfo mon;
	struct Screen *sc;
	struct View *vw;
	u32 w, h, dp, err = 0, e0, e1, v0, v1, hz, i, n, ct, c0[5];
	static const u16 cid[5] = { D_RENDERS, D_RND_IDLE, D_RND_FULL, D_RND_ROWS, D_RND_CLK };
	for (i = 0; i < sizeof nm; i++) ((u8 *)&nm)[i] = 0;
	if (!GetDisplayInfoData(&dim, sizeof dim, DTAG_DIMS, id) || !GetDisplayInfoData(&dsp, sizeof dsp, DTAG_DISP, id) ||
	    !GetDisplayInfoData(&mon, sizeof mon, DTAG_MNTR, id)) { id_(id); s_(" not found"); out(); return; }
	GetDisplayInfoData(&nm, sizeof nm, DTAG_NAME, id);
	w = dim.Nominal.MaxX - dim.Nominal.MinX + 1; h = dim.Nominal.MaxY - dim.Nominal.MinY + 1; dp = dim.MaxDepth;
	id_(id); s_(" \""); s_((char *)nm.Name); s_("\": "); d_(w); s_(" x "); d_(h); s_(", "); d_(dp);
	s_(" planes, not available $"); x_(dsp.NotAvailable, 4); s_(", total rows "); d_(mon.TotalRows);
	s_(", colour clocks "); d_(mon.TotalColorClocks); s_(", first row "); d_(mon.MinRow); out();
	{
		u32 tags[] = { SA_Width, w, SA_Height, h, SA_Depth, dp, SA_DisplayID, id, SA_Type, CUSTOMSCREEN, SA_Quiet, 1,
		               SA_ShowTitle, 0, SA_ErrorCode, (u32)&err, 0, 0 };
		sc = (struct Screen *)lc(IntBase, -612, 0, 0, 0, 0, 0, (u32)tags);       /* OpenScreenTagList */
	}
	if (!sc) { id_(id); s_(" not opened: error "); d_(err); out(); return; }
	ct = cell(D_TICKS);
	n = id & 0x800 ? 64 : 1u << dp;                                              /* HAM: modeid.h */
	colours(&sc->ViewPort, n);
	if (id & 0x800) ham_pattern(&sc->RastPort, w, h); else pattern(&sc->RastPort, w, h, n);
	ct = cell(D_TICKS) - ct;
	vw = (struct View *)lc(IntBase, -294, 0, 0, 0, 0, 0, 0);                     /* ViewAddress */
	i = lc(IntBase, -378, 0, 0, 0, 0, (u32)sc, 0);                               /* MakeScreen */
	lc(IntBase, -390, 0, 0, 0, 0, 0, 0);                                         /* RethinkDisplay */
	id_(id); s_(" screen: OpenScreen error "); d_(err); s_(", MakeScreen "); d_(i); s_(", mode $");
	x_(GF(-792, 0, 0, 0, 0, &sc->ViewPort, 0), 8); s_(", "); d_(sc->Width); s_(" x "); d_(sc->Height); s_(" x "); d_(sc->BitMap.Depth);
	s_(", view "); d_(vw->DxOffset); s_(","); d_(vw->DyOffset); out();
	for (i = 0; i < 4; i++) GF(-270, 0, 0, 0, 0, 0, 0);                          /* WaitTOF */
	id_(id); s_(" shown, drawn in "); d_(ct * 10 / 39); s_(" ms"); out();

	id_(id); s_(" beam: BEAMCON0 $"); x_(CUS_CELL(0x1DC), 4); s_(", "); d_((CUS_CELL(0x1C8) & 0x7FF) + 1); s_(" lines of ");
	d_((CUS_CELL(0x1C0) & 0xFF) + 1); s_(" colour clocks"); out();
	if (!settle()) { id_(id); s_(" E-clock not settled"); out(); }
	EX(-168, 5, 0, 0, vb_int);                                                   /* AddIntServer INTB_VERTB */
	/* from one vertical blank to another, so that the count is exact */
	for (v0 = vb_n; vb_n == v0; ) ;
	e0 = eclock(&hz); v0 = vb_n;
	for (i = 0; i < 5; i++) c0[i] = cell(cid[i]);
	do {
		for (v1 = vb_n; vb_n == v1; ) ;
		e1 = eclock(0); v1 = vb_n;
	} while (e1 - e0 < 3 * hz);
	EX(-174, 5, 0, 0, vb_int);                                                   /* RemIntServer */
	id_(id); s_(" VERTB "); d_(v1 - v0); s_(" in "); d_(e1 - e0); s_(" of "); d_(hz); s_(" Hz; renders ");
	for (i = 0; i < 5; i++) { static const char *const nm[5] = { "", ", idle ", ", full ", ", rows ", ", VIA clocks " }; s_(nm[i]); d_(cell(cid[i]) - c0[i]); }
	out();
	while (CIAA_PRA & 0x40) GF(-270, 0, 0, 0, 0, 0, 0);
	id_(id); s_(" button down"); out();
	while (!(CIAA_PRA & 0x40)) GF(-270, 0, 0, 0, 0, 0, 0);
	lc(IntBase, -66, 0, 0, 0, 0, (u32)sc, 0);                                    /* CloseScreen */
	id_(id); s_(" closed"); out();
}

s32 mt_main(const char *arg)                                                 /* the command line as the Shell gives it (a0) */
{
	u32 w = RTGINFO[3], h = RTGINFO[4];                                          /* the Mac screen (cart/vecs.c) */
	s32 i;
	lp = ln;
	SysBase = *(void **)4;
	GfxBase = (void *)OpenLibrary("graphics.library", 39);
	IntBase = (void *)OpenLibrary("intuition.library", 39);
	if (!GfxBase || !IntBase) { say("[montest] no libraries\n"); return 20; }
	*(u16 *)((u8 *)tio + 18) = sizeof tio;
	if (EX(-444, 2, 0, "timer.device", tio)) { say("[montest] no timer.device\n"); return 20; }       /* OpenDevice UNIT_ECLOCK */
	TimerBase = (void *)tio[5];
	vb_int[8] = 2; *(const char **)(vb_int + 10) = "montest"; *(volatile u32 **)(vb_int + 14) = &vb_n;
	*(void (**)(void))(vb_int + 18) = vb_code;
	if ((arg[0] | 32) != 'o') {
		mode(MC_ID(mc_size(w, h), MC_MODE_KEY));
		mode(MC_ID(mc_size(w, h), MC_HAM_KEY));
	} else
		for (i = 0; i < MAC_MODES; i++)
			if (mac_modes[i].w <= w && mac_modes[i].h <= h && i != mc_size(w, h)) mode(MC_ID(i, MC_MODE_KEY));
	EX(-450, 0, 0, 0, tio);                                                      /* CloseDevice */
	say("[montest] done\n");
	return 0;
}
