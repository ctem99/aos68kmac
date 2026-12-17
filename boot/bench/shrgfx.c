/* shrgfx: a super-hires screen opened through intuition.library and coloured through graphics.library, for the ECS
 * chip set (tests/run.py shrgfx; qemu -append chipset=ecs, cart/vecs.c bootinfo). Where bench/shrtest writes its own
 * copper lists, here graphics.library builds them and loads the colour registers: on ECS Denise in its super-hires
 * encoding (one register for two pixels, the upper and lower two bits of each gun: HRM Appendix C "SuperHires Mode and
 * Denise Color Registers"; the 3.1 source, graphics/a/newcolorstuff.asm DefaultPokeColors and _scramble_colors), by the
 * cartridge's encoder where its build has none (40.068's AA build: cart/vecs.c patch_shrpoke).
 * Screen: OpenScreenTagList with SA_DisplayID SUPER_KEY (default monitor), 640 x 256, 2 planes, SA_Quiet and no title
 * bar; on it a backdrop, borderless, activated window whose pointer is a transparent sprite line (SetPointer), so that
 * no sprite shows. The bitmap's pixel x of row y has the pen ((((x >> 2) + 41 * (y >> 3)) & 255) >> (2 * (x & 3))) & 3
 * (bench/shrtest's pattern: every combination of the four pixels of a lores pixel), written into the planes.
 * Opened 5 s after the start (S:User-Startup runs before LoadWB, whose Workbench would come in front), brought to
 * the front (ScreenToFront) until its ViewPort is no longer hidden (VP_HIDE).
 * Phases (pens 0-3 set with SetRGB4, guns of 0, 5, 10 or 15, which two bits a gun show as they are):
 *   1. $50A, $FA0, $0F5, $A5F;  2. $A0F, $5F0, $F55, $0AA.
 * Output on the cartridge's console (RTGINFO[8]): "[shrgfx] start chiprev XX modes XXXX dwidth N dheight N bpr N",
 * "[shrgfx] phase N ready" once the pens are set and a second has passed (the phase is held 5 s), "[shrgfx] done";
 * "[shrgfx] failed: <what>" when a library, the screen or the window does not open.
 * Library calls: register arguments per the AmigaOS 3.1 autodocs (v40/fd LVOs), through lc(); one HUNK_CODE with
 * RELOC32 (p96/elf2hunk.py). Built by "make shrgfx". */
#include <exec/types.h>
#include <exec/memory.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <graphics/gfxbase.h>
#include <graphics/modeid.h>
#include <utility/tagitem.h>

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef int s32;

#define RTGINFO ((volatile u32 *)0x00F7F100)
#define W 640
#define H 256

s32 sg_main(void);
__asm__(
	"\t.section .text.entry,\"ax\"\n"
	"\t.globl\t_start\n"
	"_start:\n"
	"\tmovem.l\t%d2-%d7/%a2-%a6, -(%sp)\n"
	"\tjsr\tsg_main\n"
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
	"\trts\n");
u32 lc(void *base, s32 lvo, u32 d0, u32 d1, u32 d2, u32 d3, u32 a0, u32 a1);
static void *SysBase, *DOSBase, *IntuitionBase;
static struct GfxBase *GfxBase;
#define CloseLibrary(b)          lc(SysBase, -414, 0, 0, 0, 0, 0, (u32)(b))
#define OpenLibrary(n, v)        lc(SysBase, -552, v, 0, 0, 0, 0, (u32)(n))
#define AllocMem(s, f)           lc(SysBase, -198, s, f, 0, 0, 0, 0)
#define FreeMem(p, s)            lc(SysBase, -210, s, 0, 0, 0, 0, (u32)(p))
#define Delay(t)                 lc(DOSBase, -198, 0, (u32)(t), 0, 0, 0, 0)
#define WaitTOF()                lc(GfxBase, -270, 0, 0, 0, 0, 0, 0)
#define SetRGB4(vp, n, r, g, b)  lc(GfxBase, -288, n, r, g, b, (u32)(vp), 0)
#define OpenScreenTagList(t)     lc(IntuitionBase, -612, 0, 0, 0, 0, 0, (u32)(t))
#define OpenWindowTagList(t)     lc(IntuitionBase, -606, 0, 0, 0, 0, 0, (u32)(t))
#define CloseScreen(s)           lc(IntuitionBase, -66, 0, 0, 0, 0, (u32)(s), 0)
#define CloseWindow(w)           lc(IntuitionBase, -72, 0, 0, 0, 0, (u32)(w), 0)
#define SetPointer(w, d, h, wd)  lc(IntuitionBase, -270, h, wd, 0, 0, (u32)(w), (u32)(d))
#define ClearPointer(w)          lc(IntuitionBase, -60, 0, 0, 0, 0, (u32)(w), 0)
#define ScreenToFront(s)         lc(IntuitionBase, -252, 0, 0, 0, 0, (u32)(s), 0)

static const u16 pens[2][4] = { { 0x50A, 0xFA0, 0x0F5, 0xA5F }, { 0xA0F, 0x5F0, 0xF55, 0x0AA } };

static void say(const char *s) { if (RTGINFO[8]) ((void (*)(const char *))RTGINFO[8])(s); }
static char *put(char *d, const char *s) { while (*s) *d++ = *s++; return d; }
static char *num(char *d, u32 v)
{
	char t[12];
	int n = 0;
	do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
	while (n) *d++ = t[--n];
	return d;
}
static char *hexn(char *d, u32 v, int n) { while (n--) *d++ = "0123456789abcdef"[(v >> (4 * n)) & 15]; return d; }
static void fail(const char *what) { char b[80], *d = put(b, "[shrgfx] failed: "); d = put(d, what); d = put(d, "\n"); *d = 0; say(b); }

s32 sg_main(void)
{
	struct Screen *scr;
	struct Window *win;
	struct BitMap *bm;
	u16 *ptr;
	char b[120], *d;
	u32 x, y, ph, n;
	static struct TagItem st[] = {
		{ SA_DisplayID, SUPER_KEY }, { SA_Width, W }, { SA_Height, H }, { SA_Depth, 2 }, { SA_Type, CUSTOMSCREEN },
		{ SA_Quiet, TRUE }, { SA_ShowTitle, FALSE }, { SA_Draggable, FALSE }, { TAG_DONE, 0 }
	};
	static struct TagItem wt[] = {
		{ WA_CustomScreen, 0 }, { WA_Width, W }, { WA_Height, H }, { WA_Backdrop, TRUE }, { WA_Borderless, TRUE },
		{ WA_Activate, TRUE }, { WA_RMBTrap, TRUE }, { WA_SimpleRefresh, TRUE }, { WA_NoCareRefresh, TRUE }, { TAG_DONE, 0 }
	};
	SysBase = *(void **)4;
	DOSBase = (void *)OpenLibrary("dos.library", 36);
	GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 39);
	IntuitionBase = (void *)OpenLibrary("intuition.library", 39);
	if (!DOSBase || !GfxBase || !IntuitionBase) { fail("libraries"); return 20; }
	ptr = (u16 *)AllocMem(16, MEMF_CHIP | MEMF_CLEAR);             /* position words, one line of 0, the end */
	if (!ptr) { fail("chip memory"); return 20; }
	Delay(250);                                                     /* the Workbench opened by LoadWB first */
	scr = (struct Screen *)OpenScreenTagList(st);
	if (!scr) { fail("screen"); FreeMem(ptr, 16); return 20; }
	wt[0].ti_Data = (u32)scr;
	win = (struct Window *)OpenWindowTagList(wt);
	if (!win) { fail("window"); CloseScreen(scr); FreeMem(ptr, 16); return 20; }
	SetPointer(win, ptr, 1, 16);
	for (n = 0; n < 20 && (scr->ViewPort.Modes & VP_HIDE); n++) { ScreenToFront(scr); Delay(25); }
	bm = scr->RastPort.BitMap;
	for (y = 0; y < H && y < bm->Rows; y++)
		for (x = 0; x < W; x += 8) {
			u8 p0 = 0, p1 = 0;
			for (n = 0; n < 8; n++) {
				u32 X = x + n, v = (((((X >> 2) + 41 * (y >> 3)) & 255) >> (2 * (X & 3))) & 3);
				p0 |= (u8)((v & 1) << (7 - n)); p1 |= (u8)(((v >> 1) & 1) << (7 - n));
			}
			((u8 *)bm->Planes[0])[y * bm->BytesPerRow + (x >> 3)] = p0;
			((u8 *)bm->Planes[1])[y * bm->BytesPerRow + (x >> 3)] = p1;
		}
	d = put(b, "[shrgfx] start chiprev "); d = hexn(d, GfxBase->ChipRevBits0, 2);
	d = put(d, " modes "); d = hexn(d, scr->ViewPort.Modes, 4);
	d = put(d, " dwidth "); d = num(d, (u32)scr->ViewPort.DWidth); d = put(d, " dheight "); d = num(d, (u32)scr->ViewPort.DHeight);
	d = put(d, " bpr "); d = num(d, bm->BytesPerRow); d = put(d, "\n"); *d = 0;
	say(b);
	for (ph = 0; ph < 2; ph++) {
		for (n = 0; n < 4; n++) SetRGB4(&scr->ViewPort, n, (pens[ph][n] >> 8) & 15, (pens[ph][n] >> 4) & 15, pens[ph][n] & 15);
		WaitTOF(); WaitTOF();
		Delay(50);
		d = put(b, "[shrgfx] phase "); d = num(d, ph + 1); d = put(d, " ready\n"); *d = 0;
		say(b);
		Delay(250);
	}
	ClearPointer(win);
	CloseWindow(win);
	CloseScreen(scr);
	FreeMem(ptr, 16);
	CloseLibrary(IntuitionBase); CloseLibrary(GfxBase); CloseLibrary(DOSBase);
	say("[shrgfx] done\n");
	return 0;
}
