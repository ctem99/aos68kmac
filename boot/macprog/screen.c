/* The Amiga's screen of the Mac programs: one of its own, black and white; every second tick the rows that have changed are drawn. */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include "macprog.h"
u32 fb_base, fb_w = 640, fb_h = 400, fb_bpr = 80;
struct Window *mac_window;
static struct Screen *scr;
static struct BitMap bm;
static u8 *shadow;                        /* the picture as it is on the screen, in chip RAM */
static u16 *none;
/* graphics BltBitMapRastPort (-606): a0 bit map, a1 rast port, d0-d1 from, d2-d3 to, d4-d5 size, d6 minterm */
static void blit(struct BitMap *b, struct RastPort *rp, u32 y, u32 h)
{
	register u32 d0 __asm__("d0") = 0, d1 __asm__("d1") = y, d2 __asm__("d2") = 0, d3 __asm__("d3") = y, d4 __asm__("d4") = fb_w, d5 __asm__("d5") = h, d6 __asm__("d6") = 0xC0;
	register void *a0 __asm__("a0") = b, *a1 __asm__("a1") = rp, *a5 __asm__("a5") = GfxBase;
	__asm__ volatile("move.l %%a6,-(%%sp)\n\tmove.l %%a5,%%a6\n\tjsr -606(%%a6)\n\tmove.l (%%sp)+,%%a6" : "+d"(d0), "+d"(d1), "+a"(a0), "+a"(a1) : "d"(d2), "d"(d3), "d"(d4), "d"(d5), "d"(d6), "a"(a5) : "cc", "memory");
}
static const char *screen_start(void)
{
	struct TagItem t[] = { { SA_Width, 640 }, { SA_Height, 400 }, { SA_Depth, 1 }, { SA_DisplayID, 0x8004 }, { SA_Quiet, 1 }, { SA_Behind, 1 }, { SA_ShowTitle, 0 }, { SA_Title, (u32)"Macintosh Software Support" }, { TAG_DONE, 0 } };
	struct TagItem w[] = { { WA_CustomScreen, 0 }, { WA_Left, 0 }, { WA_Top, 0 }, { WA_Width, 640 }, { WA_Height, 400 }, { WA_Backdrop, 1 }, { WA_Borderless, 1 },
		{ WA_Activate, 1 }, { WA_RMBTrap, 1 }, { WA_ReportMouse, 1 }, { WA_IDCMP, IDCMP_RAWKEY | IDCMP_MOUSEBUTTONS | IDCMP_MOUSEMOVE }, { TAG_DONE, 0 } };
	if (IntuitionBase) scr = (void *)lc(IntuitionBase, -612, 0, 0, 0, 0, 0, (u32)t, 0, 0);
	if (!scr) return 0;
	w[0].ti_Data = (u32)scr;
	mac_window = (void *)lc(IntuitionBase, -606, 0, 0, 0, 0, 0, (u32)w, 0, 0);
	lc(GfxBase, -288, 0, 15, 15, 15, (u32)&scr->ViewPort, 0, 0, 0); lc(GfxBase, -288, 1, 0, 0, 0, (u32)&scr->ViewPort, 0, 0, 0);    /* SetRGB4: a set bit is black */
	/* the picture's own bit map in chip RAM, shown by the blitter call, so that a screen of a graphics card takes it as well */
	bm.BytesPerRow = fb_bpr; bm.Rows = fb_h; bm.Flags = 0; bm.Depth = 1; bm.Planes[0] = shadow = (u8 *)AllocMem(fb_bpr * fb_h, 0x10002);
	none = (u16 *)AllocMem(16, 0x10002);
	if (mac_window && none) lc(IntuitionBase, -270, 1, 16, 0, 0, (u32)mac_window, (u32)none, 0, 0);                  /* SetPointer: the Mac draws its own */
	return 0;
}
static void screen_tick(u32 n)            /* the rows that have changed */
{
	u32 y, y0 = fb_h, y1 = 0, k;
	if (!mac_window || !shadow || n % 2) return;
	for (y = 0; y < fb_h; y++) {
		u32 f = fb_base + y * fb_bpr, t = (u32)shadow + y * fb_bpr;
		for (k = 0; k < fb_bpr && L(f + k) == L(t + k); k += 4) ;
		if (k < fb_bpr) { for (; k < fb_bpr; k += 4) L(t + k) = L(f + k); if (y < y0) y0 = y; y1 = y + 1; }
	}
	if (y1 > y0) blit(&bm, mac_window->RPort, y0, y1 - y0);
}
static void screen_close(void)
{
	if (mac_window) lc(IntuitionBase, -72, 0, 0, 0, 0, (u32)mac_window, 0, 0, 0);
	if (none) FreeMem(none, 16);
	if (shadow) FreeMem(shadow, fb_bpr * fb_h);
	if (scr) lc(IntuitionBase, -66, 0, 0, 0, 0, (u32)scr, 0, 0, 0);
}
const struct part screen_part = { 0, screen_start, screen_tick, screen_close };
