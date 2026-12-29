/* The display as the Mac has it: a card in slot 0 with a declaration ROM, and its driver. The picture is a piece of memory (fb_base); screen.c shows it. */
#include "macprog.h"
/* The declaration ROM of the display, behind the ROM's end downwards ("Designing Cards and Drivers for the Macintosh Family", chapter 8):
 * a board and one video resource with one mode. */
static u8 *dp, *d0;
static u32 at_(void) { return dp - d0; }
static void w_(u32 v) { *dp++ = v >> 8; *dp++ = v; }
static void l_(u32 v) { w_(v >> 16); w_(v); }
static void rs(u32 id, u32 v) { *dp++ = id; *dp++ = v >> 16; *dp++ = v >> 8; *dp++ = v; }
static void of(u32 id, u32 to) { rs(id, (to - at_()) & 0xFFFFFF); }
static void end_(void) { rs(0xFF, 0); }
static void st(const char *s) { while ((*dp++ = *s++)) ; if (at_() & 1) *dp++ = 0; }
static u8 dbuf[2048];
void video_declaration(void)
{
	u32 btype, bname, vend, vinf, board, vtype, vname, drv, dir, base, len, par, mode, video, top, i, crc = 0, n;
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
	par = at_(); l_(50); l_(0); w_(fb_bpr); w_(0); w_(0); w_(fb_h); w_(fb_w); w_(0); w_(0); l_(0); l_(0x480000); l_(0x480000);
	w_(0); w_(1); w_(1); w_(1); l_(0); l_(0);
	mode = at_(); of(1, par); rs(3, 1); rs(4, 0); end_();
	video = at_(); of(1, vtype); of(2, vname); of(4, dir); rs(8, 0x4D52); of(0x0A, base); of(0x0B, len); rs(0x7D, 6); of(0x80, mode); end_();
	top = at_(); of(1, board); of(0x80, video); end_();
	of(0, top); l_(at_() + 16); l_(0); w_(0x0101); l_(0x5A932BC7); w_(0x000F);
	n = dp - d0;
	for (i = 0; i < n; i++) crc = (crc << 1 | crc >> 31) + d0[i];
	dp[-12] = crc >> 24; dp[-11] = crc >> 16; dp[-10] = crc >> 8; dp[-9] = crc;
	for (i = 0; i < n; i++) B(rom_copy + ROM_SIZE - n + i) = d0[i];
}
/* the driver ("Designing Cards and Drivers", chapter 9): op 0 open, 1 prime, 2 control, 3 status */
static u32 video(u32 op, u32 pb, u32 dce)
{
	u32 c = MW(pb + 26), t = ML(pb + 28), i;
	(void)dce;
	if (op == 0) return 0;
	if (op == 1) return -20;
	if (op == 2) {
		if (c == 5) for (i = 0; i < fb_bpr * fb_h; i++) MB(fb_base + i) = (i / fb_bpr & 1) ? 0x55 : 0xAA;
		if (c == 2 || c == 0) { MW(t + 6) = 0; ML(t + 8) = fb_base; }
		if (c <= 9) return 0;
		mlog("video: control %d\n", c); return -17;
	}
	if (c == 2) { MW(t) = 0x80; MW(t + 6) = 0; ML(t + 8) = fb_base; return 0; }
	if (c == 4) { MW(t + 6) = 1; return 0; }
	if (c == 5) { ML(t + 8) = fb_base; return 0; }
	if (c == 9) { MW(t) = 0x80; return 0; }
	mlog("video: status %d\n", c); return -18;
}
void video_gate(struct gate *g) { g->r[0] = video(g->op & 15, g->r[8], g->r[9]); }
