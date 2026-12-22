/* dispauto: Display Updates Automatic (cart/vecs.c render_cur, "Display Updates Automatic"; analysis/possibilities.md
 * CN11), run by tests/run.py dispauto. A hires HAM8 screen (display ID $8800, 8 planes; HWProbe SPEED's mode, whose
 * full frame is the costliest of its modes) in front, and per phase the extension's render divisor cell (diag.h
 * D_RENDER_DIV: 1 Every Frame, 2 Every Second Frame, 3 Automatic) set, then frames heavy (the screen moved a line
 * down or up each frame by MoveScreen: each frame a full redraw), rows (19 rows, 8-26, filled with one of 3 colours in turn each
 * frame: a render of them takes more than half a frame and less than a whole one, two frames' changes in one render no
 * longer) or light (the
 * screen unchanged). An Automatic
 * phase first waits (at most 400 frames) until the divisor in effect (D_RENDER_CUR) is the one it should go to; then
 * every phase counts over 50 frames (graphics WaitTOF) the frames whose divisor in effect differs from the expected one,
 * and from the extension's counters (D_RND_CLK, D_RENDERS, D_FRAMES, D_TICKS) the renders, the frames of 50 Hz, the
 * mean render time and the renderer's share of the time (VIA clocks of renders against the VIA ticks' 200 clocks).
 * One line per phase on the extension's console (RTGINFO[8]):
 *   "[dispauto] <phase>: cell <D_RENDER_DIV>, reached <0|1> after <n> frames; over <n> frames <frames of 50 Hz> beam
 *    frames, <renders> renders of <us> us, share <n> per mille, divisor other than <d> in <n> frames"
 * then "[dispauto] done". The cell is put back to the boot's value. After 5 s (dos Delay), so that the Workbench's
 * start is over. Library calls by register per the AmigaOS 3.1 autodocs; one HUNK_CODE (p96/elf2hunk.py). Built by
 * "make dispauto". */
#include "../cart/diag.h"

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef int s32;

#define RTGINFO ((volatile u32 *)0x00F7F100)

s32 rt_main(void);
__asm__(
	"\t.section .text.entry,\"ax\"\n"
	"\t.globl\t_start\n"
	"_start:\n"
	"\tmovem.l\t%d2-%d7/%a2-%a6, -(%sp)\n"
	"\tjsr\trt_main\n"
	"\tmovem.l\t(%sp)+, %d2-%d7/%a2-%a6\n"
	"\trts\n"
	"\t.text\n"
	/* u32 lcx(base, lvo, const u32 r[14] = d0-d7 a0-a5): the call's address and the return pushed, the registers
	 * loaded, RTS to the call */
	"\t.globl\tlcx\n"
	"lcx:\n"
	"\tmovem.l\t%d2-%d7/%a2-%a6, -(%sp)\n"
	"\tmove.l\t48(%sp), %a6\n"
	"\tmove.l\t56(%sp), %a5\n"
	"\tmove.l\t%a6, %d0\n"
	"\tadd.l\t52(%sp), %d0\n"
	"\tpea\t1f(%pc)\n"
	"\tmove.l\t%d0, -(%sp)\n"
	"\tmovem.l\t(%a5), %d0-%d7/%a0-%a4\n"
	"\tmove.l\t52(%a5), %a5\n"
	"\trts\n"
	"1:\tmovem.l\t(%sp)+, %d2-%d7/%a2-%a6\n"
	"\trts\n");
u32 lcx(void *base, s32 lvo, const u32 *r);
enum { XD0, XD1, XD2, XD3, XD4, XD5, XD6, XD7, XA0, XA1, XA2, XA3, XA4, XA5 };
static void *SysBase, *DOSBase, *GfxBase, *IntBase;
#define EXEC(lvo, ...) lcx(SysBase, lvo, (u32[14]){ __VA_ARGS__ })
#define DOS(lvo, ...)  lcx(DOSBase, lvo, (u32[14]){ __VA_ARGS__ })
#define GFX(lvo, ...)  lcx(GfxBase, lvo, (u32[14]){ __VA_ARGS__ })
#define INTU(lvo, ...) lcx(IntBase, lvo, (u32[14]){ __VA_ARGS__ })
#define SA_(n) (0x80000020u + (n))
#define SA_DEPTH SA_(5)
#define SA_TYPE SA_(13)
#define SA_DISPLAYID SA_(18)
#define SA_SHOWTITLE SA_(22)
#define SA_QUIET SA_(24)
#define CUSTOMSCREEN 0x000F
#define MODE_ID 0x00008800u                  /* hires HAM8 */
#define DEPTH 8
#define WINDOW 50                            /* frames counted per phase */
#define REACH 400                            /* frames an Automatic phase waits for its divisor */

static volatile u32 *c_div, *c_cur, *c_clk, *c_rn, *c_fr, *c_tk;
static u32 scr;
static char ln[200];
static u32 lp;

static void say(const char *s) { if (RTGINFO[8]) ((void (*)(const char *))RTGINFO[8])(s); }
static void put(const char *s) { while (*s && lp < sizeof ln - 2) ln[lp++] = *s++; }
static void num(u32 x)
{
	char n[12];
	u32 k = 0;
	do { n[k++] = (char)('0' + x % 10); x /= 10; } while (x);
	while (k && lp < sizeof ln - 2) ln[lp++] = n[--k];
}
static void end(void) { ln[lp++] = '\n'; ln[lp] = 0; say(ln); lp = 0; }
static volatile u32 *cell(u32 id)            /* a 4-byte cell of the diagnostic table, 0 when it is not there */
{
	const struct dx_tab *t = (const struct dx_tab *)RTGINFO[DX_SLOT];
	u32 p, i;
	if (!t || t->magic != DX_MAGIC) return 0;
	for (p = 0; p < t->nparts && p < 8; p++)
		for (i = 0; i < t->part[p].n; i++) {
			const struct dx_ent *e = &t->part[p].ent[i];
			if (e->id == id) return e->size == 4 ? (volatile u32 *)e->addr : 0;
		}
	return 0;
}
static u32 frame_n;
enum { LIGHT, HEAVY, ROWS };
static void frame(int kind)                  /* one frame of the program: moved a line (down, then up), rows filled, or none */
{
	if (kind == HEAVY) INTU(-162, [XA0] = scr, [XD0] = 0, [XD1] = (frame_n & 1) ? (u32)-1 : 1);   /* MoveScreen */
	if (kind == ROWS) {
		GFX(-342, [XA1] = scr + 84, [XD0] = frame_n % 3 * 98 + 3);                              /* SetAPen */
		GFX(-306, [XA1] = scr + 84, [XD0] = 0, [XD1] = 8, [XD2] = 63, [XD3] = 26);             /* RectFill */
	}
	frame_n++;
	GFX(-270);                                                                           /* WaitTOF */
}
static void phase(const char *name, u32 div, int kind, u32 want)
{
	u32 k = 0, reached = 1, off = 0, clk, rn, fr, tk;
	*c_div = div;
	if (div == 3) {
		for (k = 0; k < REACH && *c_cur != want; k++) frame(kind);
		reached = *c_cur == want;
	}
	clk = *c_clk; rn = *c_rn; fr = *c_fr; tk = *c_tk;
	for (u32 i = 0; i < WINDOW; i++) { frame(kind); if (*c_cur != want) off++; }
	clk = *c_clk - clk; rn = *c_rn - rn; fr = *c_fr - fr; tk = *c_tk - tk;
	put("[dispauto] "); put(name); put(": cell "); num(*c_div); put(", reached "); num(reached); put(" after "); num(k);
	put(" frames; over "); num(WINDOW); put(" frames "); num(fr); put(" beam frames, "); num(rn); put(" renders of ");
	num(rn ? clk / rn * 1307 >> 10 : 0); put(" us, share "); num(tk ? clk * 5 / tk : 0); put(" per mille, divisor other than ");
	num(want); put(" in "); num(off); put(" frames"); end();
}

s32 rt_main(void)
{
	static const u32 tagv[11] = { SA_DISPLAYID, MODE_ID, SA_DEPTH, DEPTH, SA_QUIET, 1, SA_SHOWTITLE, 0, SA_TYPE, CUSTOMSCREEN, 0 };
	u32 keep, i, w, h;
	SysBase = *(void **)4;
	DOSBase = (void *)EXEC(-552, [XD0] = 37, [XA1] = (u32)"dos.library");
	GfxBase = (void *)EXEC(-552, [XD0] = 39, [XA1] = (u32)"graphics.library");
	IntBase = (void *)EXEC(-552, [XD0] = 39, [XA1] = (u32)"intuition.library");
	c_div = cell(D_RENDER_DIV); c_cur = cell(D_RENDER_CUR); c_clk = cell(D_RND_CLK); c_rn = cell(D_RENDERS);
	c_fr = cell(D_FRAMES); c_tk = cell(D_TICKS);
	if (!DOSBase || !GfxBase || !IntBase || !c_div || !c_cur || !c_clk || !c_rn || !c_fr || !c_tk) { say("[dispauto] not run: libraries or cells\n"); return 0; }
	DOS(-198, [XD1] = 250);                                                              /* Delay 5 s */
	if (GFX(-798, [XD0] = MODE_ID)) { say("[dispauto] not run: no hires HAM8 mode\n"); return 0; }   /* ModeNotAvailable */
	scr = INTU(-612, [XA0] = 0, [XA1] = (u32)tagv);                                      /* OpenScreenTagList */
	if (!scr) { say("[dispauto] not run: no screen\n"); return 0; }
	w = *(volatile u16 *)(scr + 12); h = *(volatile u16 *)(scr + 14);
	for (i = 0; i < 64; i++) {                                                           /* 64 stripes, as HWProbe SPEED */
		GFX(-342, [XA1] = scr + 84, [XD0] = (i * 7 + 1) & 255);                          /* SetAPen */
		GFX(-306, [XA1] = scr + 84, [XD0] = i * (w / 64), [XD1] = 0, [XD2] = i * (w / 64) + w / 64 - 1, [XD3] = h - 1);   /* RectFill */
	}
	for (i = 0; i < 10; i++) frame(0);
	keep = *c_div;
	phase("every frame, light", 1, LIGHT, 1);
	phase("every frame, heavy", 1, HEAVY, 1);
	phase("automatic, heavy", 3, HEAVY, 2);
	phase("automatic, light", 3, LIGHT, 1);
	phase("every frame, rows", 1, ROWS, 1);
	phase("automatic, rows", 3, ROWS, 2);
	phase("every second frame, heavy", 2, HEAVY, 2);
	phase("every second frame, light", 2, LIGHT, 2);
	*c_div = keep;
	INTU(-66, [XA0] = scr);                                                              /* CloseScreen */
	say("[dispauto] done\n");
	return 0;
}
