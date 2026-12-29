/* What of the Mac's picture has changed: the pages the Mac's code has written, by the modified bits of its own map's page descriptors (map.c
 * makes tables for the picture alone), and in their rows what differs from the last look. Nothing here knows how the picture is shown. */
#include "macprog.h"
u32 pic_tab[PIC_TABS], pic_tab_p[PIC_TABS];      /* map.c: a page table for each 256 KB from the picture's first block on, and its physical address */
const u8 *pic_seen;                              /* the picture as it was at the last look, in the form of video.c */
static u32 *seen, seen_n;
static u8 page[PIC_TABS * 64 + 4] __attribute__((aligned(4)));                 /* a page of the picture (from fb_base) is to be looked at */
static volatile u8 whole;
#define PAGES ((fb_bpr * fb_h + 0xFFF) >> 12)
int changes_open(void)
{
	seen_n = fb_bpr * fb_h;
	pic_seen = (void *)(seen = AllocMem(seen_n, 0x10000));
	whole = 1;
	return seen != 0;
}
void changes_close(void) { if (seen) FreeMem(seen, seen_n); seen = 0; }
/* written by this program itself, through the system's map */
void pic_wrote(u32 a, u32 n)
{
	u32 i, e = a + n;
	if (a >= fb_base + fb_bpr * fb_h || e <= fb_base) return;
	if (a < fb_base) a = fb_base;
	for (i = (a - fb_base) >> 12; i < PAGES && fb_base + (i << 12) < e; i++) page[i] = 1;
}
void pic_new(void) { whole = 1; }                /* another depth: nothing of the last look holds */
/* supervisor mode, the Mac task stands: the modified bits into page[], and cleared; its next start flushes the ATC (low.S map_load).
 * CPUSHL before and after: the MMU reads and writes the tables in memory (MC68040UM 3.2), which this program's map caches */
static u32 take(u32 arg)
{
	u32 k = (fb_base >> 12) & 63, n = PAGES, t; u8 *g = page;
	(void)arg;
	for (t = 0; n; t++, k = 0) {
		u32 *d = (u32 *)pic_tab[t] + k, p = pic_tab_p[t] + k * 4, m = 64 - k;
		if (m > n) m = n;
		n -= m;
		__asm__ volatile("cpushl %%dc,(%0)" : : "a"(p) : "memory");
		for (; m; m--, d++, g++, p += 4) {
			if (!(p & 15)) __asm__ volatile("cpushl %%dc,(%0)" : : "a"(p) : "memory");
			if (*d & 0x10) { *d &= ~0x10u; *g = 1; __asm__ volatile("cpushl %%dc,(%0)" : : "a"(p) : "memory"); }
		}
	}
	return 0;
}
/* the longs that are the same from a and b on, of n */
static u32 same(const u32 *a, const u32 *b, u32 n)
{
	const u32 *s = a; u32 c = n - 1; u8 ne;
	__asm__ volatile("1: cmpm.l (%0)+,(%1)+\n\tdbne %2,1b\n\tsne %3" : "+a"(a), "+a"(b), "+d"(c), "=d"(ne) : : "cc", "memory");
	return ne ? a - s - 1 : n;
}
static void copy(const u32 *a, u32 *b, u32 n)
{
	n--;                                     /* a row: less than 65536 longs */
	__asm__ volatile("1: move.l (%0)+,(%1)+\n\tdbra %2,1b" : "+a"(a), "+a"(b), "+d"(n) : : "cc", "memory");
}
/* what has changed since the last call, as rectangles in pixels, their sides on whole longs of the picture; pic_seen holds the new picture when show is called */
void changes(void (*show)(u32 x, u32 y, u32 w, u32 h))
{
	u32 bpr = pic_bpr, nl = bpr / 4, i, y = 0, y1, a = 0, b = 0, t = 0, e = 0, px = 32 / pic_depth;
	super(take, 0);
	page[PAGES] = 0xFF;                      /* the end for the search below */
	if (whole) {
		u32 *f = (u32 *)fb_base;
		whole = 0;
		for (i = 0; i < PAGES; i++) page[i] = 0;
		for (y = 0; y < fb_h; y++) copy(f + y * nl, seen + y * nl, nl);
		show(0, 0, fb_w, fb_h);
		return;
	}
	for (i = 0;; i++) {
		while (!(i & 3) && !L((u32)page + i)) i += 4;
		if (!page[i]) continue;
		if (i >= PAGES) break;
		page[i] = 0;
		if (y < (i << 12) / bpr) y = (i << 12) / bpr;
		y1 = ((i << 12) + 0xFFF) / bpr + 1;
		if (y1 > fb_h) y1 = fb_h;
		for (; y < y1; y++) {
			u32 *f = (u32 *)(fb_base + y * bpr), *s = seen + y * nl, k = same(f, s, nl), l = nl;
			if (k == nl) continue;
			while (f[l - 1] == s[l - 1]) l--;
			copy(f + k, s + k, l - k);
			if (e) {                           /* with the rows above, unless two rectangles are clearly less */
				u32 a1 = k < a ? k : a, b1 = l > b ? l : b;
				if (y - e < 3 && (b1 - a1) * (y + 1 - t) <= 2 * ((b - a) * (e - t) + l - k) + 64) { a = a1; b = b1; e = y + 1; continue; }
				show(a * px, t, (b - a) * px, e - t);
			}
			a = k; b = l; t = y; e = y + 1;
		}
	}
	if (e) show(a * px, t, (b - a) * px, e - t);
}
