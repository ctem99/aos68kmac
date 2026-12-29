/* The display as the Mac has it: a card in slot 0 with a declaration ROM, and its driver. The picture is a piece of memory (fb_base) in the form that
 * pic_depth and pic_bpr state, its colours are pic_rgb; changes.c finds what is new in it, screen.c shows it.
 * CARDS: "Designing Cards and Drivers for the Macintosh Family", 3rd edition. */
#include "macprog.h"
u32 fb_base, fb_w, fb_h, fb_bpr, fb_depth;
u32 pic_depth = 1, pic_bpr;
u8 pic_rgb[256][3]; volatile u8 pic_rgb_new;
/* The declaration ROM of the display, behind the ROM's end downwards (CARDS chapter 8): a board and one video resource with a mode
 * for each depth, from 128 on (CARDS p. 201) */
static u8 *dp, *d0;
static u32 at_(void) { return dp - d0; }
static void w_(u32 v) { *dp++ = v >> 8; *dp++ = v; }
static void l_(u32 v) { w_(v >> 16); w_(v); }
static void rs(u32 id, u32 v) { *dp++ = id; *dp++ = v >> 16; *dp++ = v >> 8; *dp++ = v; }
static void of(u32 id, u32 to) { rs(id, (to - at_()) & 0xFFFFFF); }
static void end_(void) { rs(0xFF, 0); }
static void st(const char *s) { while ((*dp++ = *s++)) ; if (at_() & 1) *dp++ = 0; }
static u8 dbuf[2048];
static u32 row(u32 depth) { return ((fb_w + 31) & ~31u) * depth / 8; }         /* whole longs at every depth */
static u32 top_mode(void) { u32 m = 128, d; for (d = 1; d < fb_depth; d *= 2) m++; return m; }
void video_declaration(void)
{
	u32 btype, bname, vend, vinf, board, vtype, vname, drv, dir, base, len, par[4], mode[4], video, top, i, k, crc = 0, n, m = top_mode() - 127;
	d0 = dp = dbuf;
	btype = at_(); w_(1); w_(0); w_(0); w_(0);
	bname = at_(); st("Amiga Display");
	vend = at_(); st("aos68kmac");
	vinf = at_(); of(1, vend); end_();
	board = at_(); of(1, btype); of(2, bname); rs(0x20, 0x4D52); of(0x24, vinf); end_();
	vtype = at_(); w_(3); w_(1); w_(1); w_(0x4D52);
	vname = at_(); st("Display_Video_Amiga");
	drv = at_(); n = drv_video_end - drv_video; l_(n + 4); for (i = 0; i < n; i++) *dp++ = drv_video[i];
	dir = at_(); of(2, drv); end_();
	base = at_(); l_(fb_base); len = at_(); l_(fb_bpr * fb_h);
	for (k = 0; k < m; k++) {
		par[k] = at_(); l_(50); l_(0); w_(row(1 << k)); w_(0); w_(0); w_(fb_h); w_(fb_w); w_(1); w_(0); l_(0); l_(0x480000); l_(0x480000);
		w_(0); w_(1 << k); w_(1); w_(1 << k); l_(0);
	}
	for (k = 0; k < m; k++) { mode[k] = at_(); of(1, par[k]); rs(3, 1); rs(4, 0); end_(); }
	video = at_(); of(1, vtype); of(2, vname); of(4, dir); rs(8, 0x4D52); of(0x0A, base); of(0x0B, len); rs(0x7D, 6);
	for (k = 0; k < m; k++) of(0x80 + k, mode[k]);
	end_();
	top = at_(); of(1, board); of(0x80, video); end_();
	of(0, top); l_(at_() + 16); l_(0); w_(0x0101); l_(0x5A932BC7); w_(0x000F);
	n = dp - d0;
	for (i = 0; i < n; i++) crc = (crc << 1 | crc >> 31) + d0[i];
	dp[-12] = crc >> 24; dp[-11] = crc >> 16; dp[-10] = crc >> 8; dp[-9] = crc;
	for (i = 0; i < n; i++) B(rom_copy + ROM_SIZE - n + i) = d0[i];
	pic_bpr = row(1);
}
/* The mode the Mac's start sets is in the slot's 8 bytes of parameter RAM behind the board's number (CARDS p. 200). The ROM keeps slot 0's where slot B's
 * would be, and clears them unless they name a board of the slot (ROM $6146): so they are there before it looks. The deepest mode, until the Mac has kept another */
void video_pram(u8 *p)
{
	if (p[0x56] == 0x4D && p[0x57] == 0x52 && p[0x58] >= 128 && p[0x58] <= top_mode()) return;
	p[0x56] = 0x4D; p[0x57] = 0x52; p[0x58] = top_mode();
}
/* the driver (CARDS chapter 9): op 0 open, 1 prime, 2 control, 3 status. c: csCode, t: csParam */
static u16 col[256][3];                   /* the colours as they were given, for GetEntries */
static u16 gam[6 + 512];                  /* the gamma table, a copy: CARDS p. 208 */
static u32 gamma; static u8 gray, no_vbl, def_id = 0x80;
static void set_gamma(u32 t)
{
	u32 i, n = t ? 12 + MW(t + 4) + MW(t + 6) * MW(t + 8) * ((MW(t + 10) + 7) >> 3) : 0;
	if (n > sizeof gam) n = 0;                /* none, or one longer than any of 8 bits: no correction */
	for (i = 0; i < n; i++) B((u32)gam + i) = MB(t + i);
	gamma = n ? (u32)gam : 0;
}
static u8 lookup(u32 ch, u32 v)           /* the gamma table (CARDS p. 215) for a colour's part of 16 bits */
{
	u32 n, wd, by;
	v >>= 8;
	if (!gamma) return v;
	n = MW(gamma + 8); wd = MW(gamma + 10); by = (wd + 7) >> 3;
	if (v >= n || !by || by > 2) return v;
	n = gamma + 12 + MW(gamma + 4) + (MW(gamma + 6) == 3 ? ch * n * by : 0) + v * by;
	v = by == 1 ? MB(n) : MW(n);
	return wd >= 8 ? v >> (wd - 8) : v << (8 - wd);
}
static void entry(u32 i, u32 r, u32 g, u32 b)
{
	if (i > 255) return;
	col[i][0] = r; col[i][1] = g; col[i][2] = b;
	if (gray) r = g = b = (r * 30 + g * 59 + b * 11) / 100;      /* SetGray: CARDS p. 572 */
	pic_rgb[i][0] = lookup(0, r); pic_rgb[i][1] = lookup(1, g); pic_rgb[i][2] = lookup(2, b);
	pic_rgb_new = 1;
}
static void set_mode(u32 m)
{
	u32 i;
	pic_depth = 1 << (m - 128); pic_bpr = row(pic_depth);
	for (i = 0; i < 256; i++) entry(i, 0x7FFF, 0x7FFF, 0x7FFF);  /* 50 % gray until SetEntries (CARDS p. 206) */
	pic_new();
}
static void gray_screen(void)             /* every second pixel, 50 % (CARDS p. 208) */
{
	static const u32 dots[4] = { 0x55555555, 0x33333333, 0x0F0F0F0F, 0x00FF00FF };
	u32 y, k, m = pic_depth == 1 ? 0 : pic_depth == 2 ? 1 : pic_depth == 4 ? 2 : 3;
	for (y = 0; y < fb_h; y++) for (k = 0; k < pic_bpr; k += 4) L(fb_base + y * pic_bpr + k) = y & 1 ? dots[m] : ~dots[m];
	pic_new();
}
static u32 mode(void) { u32 m = 128, d; for (d = 1; d < pic_depth; d *= 2) m++; return m; }
static u32 video(u32 op, u32 pb)
{
	u32 c = MW(pb + 26), t = ML(pb + 28), i, a, n; s16 s;
	if (op == 0) return 0;
	if (op == 1) return -20;
	if (c == 3) {                             /* SetEntries, GetEntries: count - 1 of { value, r, g, b }; start -1: value is the place */
		a = ML(t); s = MW(t + 4); n = MW(t + 6);
		if (!a || n > 255) return op == 2 ? -17 : -18;
		for (i = 0; i <= n; i++, a += 8) {
			u32 e = s < 0 ? MW(a) : s + i;
			if (op == 2) entry(e, MW(a + 2), MW(a + 4), MW(a + 6));
			else if (e < 256) { MW(a) = e; MW(a + 2) = col[e][0]; MW(a + 4) = col[e][1]; MW(a + 6) = col[e][2]; }
		}
		return 0;
	}
	if (op == 2) switch (c) {
	case 0: set_mode(128); MW(t) = 128; MW(t + 6) = 0; ML(t + 8) = fb_base; return 0;                /* Reset */
	case 1: return 0;                         /* KillIO */
	case 2:                                   /* SetMode */
		i = MW(t);
		if (i < 128 || i > top_mode() || MW(t + 6)) return -17;
		set_mode(i); ML(t + 8) = fb_base; return 0;
	case 4: set_gamma(ML(t)); return 0;       /* the SetEntries that follows takes it (CARDS p. 208) */
	case 5: gray_screen(); return 0;
	case 6: gray = MB(t); return 0;
	case 7: no_vbl = MB(t); return 0;
	case 9: def_id = MB(t); return 0;
	default: mlog("video: control %d\n", c); return -17;
	}
	switch (c) {
	case 2: MW(t) = mode(); MW(t + 6) = 0; ML(t + 8) = fb_base; return 0;
	case 4: MW(t + 6) = 1; return 0;
	case 5: ML(t + 8) = fb_base; return 0;
	case 6: MB(t) = gray; return 0;
	case 7: MB(t) = no_vbl; return 0;
	case 8: ML(t) = gamma; return gamma ? 0 : -18;
	case 9: MB(t) = def_id; return 0;
	default: mlog("video: status %d\n", c); return -18;
	}
}
void video_gate(struct gate *g) { g->r[0] = video(g->op & 15, g->r[8]); }
