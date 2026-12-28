/* this program's host process: a Mac OS in a task of its own beside AmigaOS's programs. The Mac's code runs on the CPU as it is, in user
 * mode (trap.c); this process does what needs AmigaOS: memory, disk, screen, the 60 Hz signal, the log. It never touches the
 * Mac's volume but by reading.
 * Usage: OpenMacProgram UNIT [SECONDS [UNIT2]]: the units of macscsi.device that hold the Mac volumes. SYS:Layer, when it is there: blocks laid over the
 * first volume. What the Mac OS writes goes into the layer in memory, the volumes are only read. */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <devices/timer.h>
#include "macprog.h"
#define RAM_MB 16
struct vol vols[2];
u32 ram_base, ram_size, ram_blocks, fb_base, fb_w = 640, fb_h = 400, fb_bpr = 80;
static void *SysBase, *DOSBase, *IntuitionBase, *GfxBase;
#define exec(o, d0, d1, a0, a1)  lc(SysBase, o, d0, d1, 0, 0, a0, a1, 0, 0)
#define AllocMem(s, f)  exec(-198, s, f, 0, 0)
#define FreeMem(p, s)   exec(-210, s, 0, 0, (u32)(p))
#define Signal(t, s)    exec(-324, s, 0, 0, (u32)(t))
#define Wait(s)         exec(-318, s, 0, 0, 0)
#define FindTask(n)     exec(-294, 0, 0, 0, n)
#define CTRL_C  0x1000
#define S_DONE  0x20000
static struct Task *me;
static u8 mact[92 + 8] __attribute__((aligned(4)));
#define MT ((u32)mact)
extern u32 trap_n[8], trap_last[8], mac_time, gate_n[64];
static u32 my_req, stack0[8192];
static struct { volatile u32 vol, wr, off, len, to; volatile s32 err; const char *volatile stop; } rq;

void *memcpy(void *d, const void *s, unsigned long n) { u8 *a = d; const u8 *b = s; while (n--) *a++ = *b++; return d; }
/* the log: from both tasks into a buffer, out of it by the host process alone */
static char lbuf[16384];
static volatile u32 lin, lout;
static void lch(char c) { lbuf[lin & 16383] = c; lin++; }
void mlog(const char *f, ...)
{
	__builtin_va_list v;
	__builtin_va_start(v, f);
	for (; *f; f++) {
		if (*f != '%') { lch(*f); continue; }
		f++;
		if (*f == 's') { const char *s = __builtin_va_arg(v, const char *); while (*s) lch(*s++); }
		else {
			u32 x = __builtin_va_arg(v, u32), b = *f == 'x' ? 16 : 10; char t[12]; int n = 0;
			if (b == 10 && (s32)x < 0) { lch('-'); x = -x; }
			do { t[n++] = "0123456789abcdef"[x % b]; x /= b; } while (x);
			while (n) lch(t[--n]);
		}
	}
}
static void lflush(void)
{
	static char line[256]; u32 n = 0;
	while (lout != lin) {
		line[n++] = lbuf[lout++ & 16383];
		if (n == 200 || line[n - 1] == '\n') {
			line[n] = 0;
			if (((volatile u32 *)0x00F7F100)[8]) { ((void (*)(const char *))((volatile u32 *)0x00F7F100)[8])("[macprog] "); ((void (*)(const char *))((volatile u32 *)0x00F7F100)[8])(line); }
			n = 0;
		}
	}
}
/* the Mac task: bytes of the volume; the host process reads them */
int host_disk(u32 vol, u32 wr, u32 off, u32 len, u32 to)
{
	rq.vol = vol; rq.wr = wr; rq.off = off; rq.len = len; rq.to = to;
	Signal(me, my_req);
	Wait(S_DONE);
	return rq.err;
}
/* the Mac task has nothing to do until the next tick */
volatile u8 mp_sleep;
void host_idle(void) { mp_sleep = 1; if (in_t == in_h) Wait(S_DONE); mp_sleep = 0; }
struct inp inq[64]; volatile u8 in_h, in_t, in_move; volatile u16 in_x, in_y;
static void in_put(u32 key, u32 code) { if ((u8)(in_h - in_t) < 63) { inq[in_h & 63].key = key; inq[in_h & 63].code = code; in_h++; } }
void mac_stop(const char *why)
{
	rq.stop = why;
	Signal(me, my_req);
	for (;;) Wait(S_DONE);
}
static u8 blk[2048] __attribute__((aligned(16)));
static struct MsgPort *port;
static struct timerequest *tr;
static struct IOStdReq *dk[2];
static int rd(u32 v, u32 off, u32 len, u32 to)
{
	struct IOStdReq *d = dk[v];
	d->io_Command = 2; d->io_Offset = off; d->io_Length = len; d->io_Data = (APTR)to;
	return exec(-456, 0, 0, 0, (u32)d);
}
/* the layer: the blocks that differ from the volumes, by a hash of volume and block number */
#define LH 4096
static struct lb { struct lb *next; u32 key; u8 d[512]; } *lh[LH];
u32 layer_n;
static struct lb *lfind(u32 key) { struct lb *l; for (l = lh[key & (LH - 1)]; l && l->key != key; l = l->next) ; return l; }
static void lput(u32 key, const u8 *d)
{
	struct lb *l = lfind(key); u32 i;
	if (!l) { if (!(l = (void *)AllocMem(sizeof *l, 1))) return; l->key = key; l->next = lh[key & (LH - 1)]; lh[key & (LH - 1)] = l; layer_n++; }
	for (i = 0; i < 512; i += 4) L(l->d + i) = L(d + i);
}
static void lfree(void) { u32 i; struct lb *l, *n; for (i = 0; i < LH; i++) for (l = lh[i]; l; l = n) { n = l->next; FreeMem(l, sizeof *l); } }
static int disk(void)
{
	u32 b = rq.off / 512, n = rq.len / 512, i, k; struct lb *l;
	if (rq.wr) { for (i = 0; i < n; i++) lput(rq.vol << 28 | (b + i), (u8 *)rq.to + i * 512); return 0; }
	if (rd(rq.vol, vols[rq.vol].off + rq.off, rq.len, rq.to)) return -36;
	for (i = 0; i < n; i++) if ((l = lfind(rq.vol << 28 | (b + i)))) for (k = 0; k < 512; k += 4) L(rq.to + i * 512 + k) = L(l->d + k);
	return 0;
}
static void layer_load(const char *name)
{
	u32 fh = lc(DOSBase, -30, 0, (u32)name, 1005, 0, 0, 0, 0, 0), h[2], i, *k;
	if (!fh) return;
	if (lc(DOSBase, -42, 0, fh, (u32)h, 8, 0, 0, 0, 0) == 8 && h[0] == 0x4C415952 && (k = (u32 *)AllocMem(h[1] * 4, 1))) {
		lc(DOSBase, -42, 0, fh, (u32)k, h[1] * 4, 0, 0, 0, 0);
		for (i = 0; i < h[1]; i++) { lc(DOSBase, -42, 0, fh, (u32)blk, 512, 0, 0, 0, 0); lput(k[i], blk); }
		FreeMem(k, h[1] * 4);
	}
	lc(DOSBase, -36, 0, fh, 0, 0, 0, 0, 0, 0);
	mlog("layer: %d blocks\n", layer_n);
}
static int volume(u32 v)                /* the first HFS partition of an Apple partition map, or a bare volume */
{
	u32 i, n = 1, vol_off = 0, vol_blocks = 0;
	if (rd(v, 0, 1024, (u32)blk)) return 0;
	if (W(blk + 512) == 0x504D) {
		for (i = 1; i <= n; i++) {
			if (rd(v, i * 512, 512, (u32)blk) || W(blk) != 0x504D) return 0;
			n = L(blk + 4);
			if (L(blk + 48) == 0x4170706C && L(blk + 52) == 0x655F4846) { vol_off = L(blk + 8) * 512; vol_blocks = L(blk + 12); break; }
		}
	} else { vol_off = 0; vol_blocks = 0; }
	if (rd(v, vol_off, 2048, (u32)blk)) return 0;
	if (!vol_blocks) vol_blocks = W(blk + 1024 + 18) * (L(blk + 1024 + 20) / 512) + W(blk + 1024 + 28) + 2;   /* the volume header's block count and size */
	mlog("volume at %x, %d blocks, boot blocks %x, volume header %x\n", vol_off, vol_blocks, W(blk), W(blk + 1024));
	vols[v].off = vol_off; vols[v].blocks = W(blk + 1024) == 0x4244 ? vol_blocks : 0;
	return vols[v].blocks;
}
/* the started Mac OS kept as a file, and taken from it instead of a start: the pages of the Mac's RAM, low memory and chip cells that are not
 * empty, the task's kept registers (they lie on its stack) and this program's own state of the Mac. It fits the same ROM, System and settings, the same
 * addresses of the Mac's RAM and of this program (its drivers are called from the Mac's memory): head[] */
#define IMG "SYS:MacImage"
static u32 img_h[16];
static void img_head(u32 *h)
{
	u32 i, c = 0;
	for (i = 0; i < 16; i++) h[i] = 0;
	for (i = 0; i < ROM_SIZE; i += 1024) c = (c << 1 | c >> 31) + L(rom_copy + i);
	h[0] = 0x4D414331; h[1] = ram_base; h[2] = ram_size; h[3] = (u32)drv_disk; h[4] = c; h[5] = vols[0].blocks;
}
static u32 img_pages(void) { return (rom_copy - ram_base) >> 12; }                /* RAM with the picture, low memory */
static u32 dw(s32 lvo, u32 fh, u32 a, u32 n) { return lc(DOSBase, lvo, 0, fh, a, n, 0, 0, 0, 0); }
static void img_save(void)
{
	u32 fh = lc(DOSBase, -30, 0, (u32)IMG, 1006, 0, 0, 0, 0, 0), i, k, n = 0, a;
	if (!fh) return;
	img_head(img_h); img_h[6] = L(MT + 54); img_h[7] = mp_usp; img_h[8] = mp_srh; img_h[9] = B(io_cells + 0x1C00) << 8 | B(io_cells + 0x1A00);
	dw(-48, fh, (u32)img_h, 64);
	for (i = 0; i < img_pages(); i++) {
		a = ram_base + (i << 12);
		for (k = 0; k < 4096 && !L(a + k); k += 4) ;
		if (k < 4096) { dw(-48, fh, (u32)&i, 4); dw(-48, fh, a, 4096); n++; }
	}
	i = ~0u; dw(-48, fh, (u32)&i, 4); dw(-48, fh, io_cells, IO_SIZE / 2);
	lc(DOSBase, -36, 0, fh, 0, 0, 0, 0, 0, 0);
	mlog("image: %d pages kept, Ticks %d\n", n, L(mp_low + 0x16A));
}
static int img_load(void)
{
	u32 fh = lc(DOSBase, -30, 0, (u32)IMG, 1005, 0, 0, 0, 0, 0), h[16], i, n = 0;
	if (!fh) return 0;
	img_head(h);
	if (dw(-42, fh, (u32)img_h, 64) != 64) i = 99; else for (i = 0; i < 6 && img_h[i] == h[i]; i++) ;
	if (i < 6 || i == 99) { mlog("image: of another start (%d: %x, %x)\n", i, img_h[i & 7], h[i & 7]); lc(DOSBase, -36, 0, fh, 0, 0, 0, 0, 0, 0); return 0; }
	while (dw(-42, fh, (u32)&i, 4) == 4 && i < img_pages()) { dw(-42, fh, ram_base + (i << 12), 4096); n++; }
	dw(-42, fh, io_cells, IO_SIZE / 2);
	lc(DOSBase, -36, 0, fh, 0, 0, 0, 0, 0, 0);
	mlog("image: %d pages taken, Ticks %d\n", n, L(mp_low + 0x16A));
	return 1;
}
/* graphics BltBitMapRastPort (-606): a0 bit map, a1 rast port, d0-d1 from, d2-d3 to, d4-d5 size, d6 minterm */
static void blit(struct BitMap *b, struct RastPort *rp, u32 y, u32 h)
{
	register u32 d0 __asm__("d0") = 0, d1 __asm__("d1") = y, d2 __asm__("d2") = 0, d3 __asm__("d3") = y, d4 __asm__("d4") = fb_w, d5 __asm__("d5") = h, d6 __asm__("d6") = 0xC0;
	register void *a0 __asm__("a0") = b, *a1 __asm__("a1") = rp, *a5 __asm__("a5") = GfxBase;
	__asm__ volatile("move.l %%a6,-(%%sp)\n\tmove.l %%a5,%%a6\n\tjsr -606(%%a6)\n\tmove.l (%%sp)+,%%a6" : "+d"(d0), "+d"(d1), "+a"(a0), "+a"(a1) : "d"(d2), "d"(d3), "d"(d4), "d"(d5), "d"(d6), "a"(a5) : "cc", "memory");
}
static void tick(void) { tr->tr_node.io_Command = TR_ADDREQUEST; tr->tr_time.tv_secs = 0; tr->tr_time.tv_micro = 16667; exec(-462, 0, 0, 0, (u32)tr); }
#ifdef SHARE
/* make CDEF=-DSHARE: a counting task below the Mac task's priority: what it reaches in two seconds beside it, against alone, is what the Mac leaves over */
static volatile u32 cnt; static u8 ct[92] __attribute__((aligned(4))); static u32 cstk[512];
static void count(void) { for (;;) cnt++; }
#endif
int mp_main(const char *arg, u32 len)
{
	u32 unit = 1, unit2 = 0, secs = 0, i, n = 0, mem = 0, memsz = 0, sig, top; struct Screen *scr = 0; struct Window *win = 0; static struct BitMap bm; u8 *shadow = 0; u16 *none = 0; u32 more = 0, keep = 0, img;
	(void)len;
	SysBase = *(void **)4;
	while (*arg == ' ') arg++;
	for (i = 0; *arg >= '0' && *arg <= '9'; arg++) i = i * 10 + *arg - '0', unit = i;
	while (*arg == ' ') arg++;
	for (; *arg >= '0' && *arg <= '9'; arg++) secs = secs * 10 + *arg - '0';
	while (*arg == ' ') arg++;
	for (; *arg >= '0' && *arg <= '9'; arg++) unit2 = unit2 * 10 + *arg - '0';
	while (*arg == ' ') arg++;
	for (; *arg >= '0' && *arg <= '9'; arg++) keep = keep * 10 + *arg - '0';                 /* the image is kept after so many seconds */
	me = (struct Task *)FindTask(0); my_req = 1u << lc(SysBase, -330, -1, 0, 0, 0, 0, 0, 0, 0);
	DOSBase = (void *)exec(-552, 36, 0, 0, (u32)"dos.library"); IntuitionBase = (void *)exec(-552, 37, 0, 0, (u32)"intuition.library"); GfxBase = (void *)exec(-552, 37, 0, 0, (u32)"graphics.library");
	port = (void *)exec(-666, 0, 0, 0, 0); tr = (void *)exec(-654, sizeof *tr, 0, (u32)port, 0); dk[0] = (void *)exec(-654, sizeof **dk, 0, (u32)port, 0); dk[1] = (void *)exec(-654, sizeof **dk, 0, (u32)port, 0);
	if (lc(SysBase, -444, 0, 0, 0, 0, (u32)"timer.device", (u32)tr, 0, 0)) return 20;
	if (lc(SysBase, -444, unit, 0, 0, 0, (u32)"macscsi.device", (u32)dk[0], 0, 0) || !volume(0)) { mlog("no Mac volume on unit %d\n", unit); lflush(); return 20; }
	if (unit2 && !lc(SysBase, -444, unit2, 0, 0, 0, (u32)"macscsi.device", (u32)dk[1], 0, 0)) volume(1);
	layer_load("SYS:Layer");
	/* one piece of memory: the Mac's RAM from a page's start, its low memory, the ROM's copy, the chips' cells, the map's tables */
	ram_size = RAM_MB << 20; memsz = ram_size + LOW_SIZE + ROM_SIZE + IO_SIZE / 2 + 0x3000 + 0x40000;
	if (!(mem = AllocMem(memsz, 0x10001))) { mlog("no memory\n"); lflush(); return 20; }
	ram_base = (mem + 0x3FFFF) & ~0x3FFFFu; ram_blocks = ram_size >> 18; top = ram_base + ram_size;
	mp_low = top; rom_copy = mp_low + LOW_SIZE; io_cells = rom_copy + ROM_SIZE; tab_mem = io_cells + IO_SIZE / 2; rom_spare = tab_mem + 0x2000;
	ram_size -= 0x10000; fb_base = ram_base + ram_size;                          /* the picture behind the Mac's RAM */
	for (i = 0; i < ROM_SIZE; i += 4) L(rom_copy + i) = L(ROM_AT + i);
	gate_reset(); mac_time = 0xB0000000;
	if (!rom_prepare(fb_base, fb_w, fb_h, fb_bpr) || !map_make()) { lflush(); FreeMem(mem, memsz); return 20; }
	mp_hsp = (u32)(stack0 + 8192); mp_srh = 0x27; mp_host = 0; mp_cur = &mp_mac;
	{
		struct TagItem t[] = { { SA_Width, 640 }, { SA_Height, 400 }, { SA_Depth, 1 }, { SA_DisplayID, 0x8004 }, { SA_Quiet, 1 }, { SA_ShowTitle, 0 }, { SA_Title, (u32)"Macintosh Software Support" }, { TAG_DONE, 0 } };
		if (IntuitionBase) scr = (void *)lc(IntuitionBase, -612, 0, 0, 0, 0, 0, (u32)t, 0, 0);
	}
	if (scr) {
		static struct TagItem w[] = { { WA_CustomScreen, 0 }, { WA_Left, 0 }, { WA_Top, 0 }, { WA_Width, 640 }, { WA_Height, 400 }, { WA_Backdrop, 1 }, { WA_Borderless, 1 },
			{ WA_Activate, 1 }, { WA_RMBTrap, 1 }, { WA_ReportMouse, 1 }, { WA_IDCMP, IDCMP_RAWKEY | IDCMP_MOUSEBUTTONS | IDCMP_MOUSEMOVE }, { TAG_DONE, 0 } };
		w[0].ti_Data = (u32)scr;
		win = (void *)lc(IntuitionBase, -606, 0, 0, 0, 0, 0, (u32)w, 0, 0);
		lc(GfxBase, -288, 0, 15, 15, 15, (u32)&scr->ViewPort, 0, 0, 0); lc(GfxBase, -288, 1, 0, 0, 0, (u32)&scr->ViewPort, 0, 0, 0);    /* SetRGB4: a set bit is black */
		/* the picture's own bit map in chip RAM, shown by the blitter call, so that a screen of a graphics card takes it as well */
		bm.BytesPerRow = fb_bpr; bm.Rows = fb_h; bm.Flags = 0; bm.Depth = 1; bm.Planes[0] = shadow = (u8 *)AllocMem(fb_bpr * fb_h, 0x10002);
		none = (u16 *)AllocMem(16, 0x10002);
		if (win && none) lc(IntuitionBase, -270, 1, 16, 0, 0, (u32)win, (u32)none, 0, 0);                  /* SetPointer: the Mac draws its own */
	}
	mlog("ram %x size %x low %x rom %x screen %x; ROMBase copy %x\n", ram_base, ram_size, mp_low, rom_copy, (u32)scr, L(rom_copy));
	B(MT + 8) = 1; B(MT + 9) = -2; L(MT + 10) = (u32)"Mac OS";
	L(MT + 18) = 0x3FFFF; L(MT + 50) = (u32)mp_trap;
	L(MT + 54) = (u32)(stack0 + 1024); L(MT + 58) = ram_base; L(MT + 62) = ram_base + ram_size; L(MT + 66) = (u32)mp_switch; L(MT + 70) = (u32)mp_launch;
	img = img_load();
#ifdef SHARE
	{
		u32 c0;
		ct[8] = 1; ct[9] = -3; L((u32)ct + 10) = (u32)"count"; L((u32)ct + 54) = L((u32)ct + 62) = (u32)(cstk + 512); L((u32)ct + 58) = (u32)cstk;
		lc(SysBase, -282, 0, 0, 0, 0, 0, (u32)ct, (u32)count, 0);
		lc(DOSBase, -198, 0, 10, 0, 0, 0, 0, 0, 0); c0 = cnt; lc(DOSBase, -198, 0, 100, 0, 0, 0, 0, 0, 0);
		mlog("share: alone %d in 2 s\n", cnt - c0); cnt = 0;
	}
#endif
	lflush();
	lc(SysBase, -282, 0, 0, 0, 0, 0, MT, (u32)mac_entry, 0);
	B(MT + 14) |= 0xC0;                /* TF_SWITCH, TF_LAUNCH: AddTask clears them; the task has a lower priority and has not run yet */
	if (img) { L(MT + 54) = img_h[6]; mp_usp = img_h[7]; mp_srh = img_h[8]; mp_go = 1; }
	mlog("switches %d; vars low %x regs %x ring %x mac %x task %x\n", mp_nsw, mp_low, (u32)mp_regs, (u32)mp_ring, (u32)&mp_mac, MT); lflush();
	tick();
	for (;;) {
		sig = Wait(CTRL_C | my_req | 1u << port->mp_SigBit);
		if (sig & CTRL_C) { mlog("ended by break\n"); break; }
		if (sig & my_req) {
			if (rq.stop) { mlog("stopped: %s\n", rq.stop); break; }
			rq.err = disk();
			gate_n[60]++; gate_n[61] += rq.len;
			Signal(MT, S_DONE);
		}
		if (exec(-468, 0, 0, 0, (u32)tr)) {
			exec(-474, 0, 0, 0, (u32)tr); tick(); n++;
			mp_pend = mp_go;                   /* taken when exec launches the task again, right after this (trap.c launch_c) */
			if (n % 60 == 0) mac_time++;
			if (!img && keep && n >= keep * 60 && !mp_host && !(mp_srh & 7)) { keep = 0; img_save(); }
			mp_polls = 0;
			if (mp_sleep) Signal(MT, S_DONE);
			if (win && n % 2 == 0) {                             /* the rows that have changed */
				u32 y, y0 = fb_h, y1 = 0, k;
				for (y = 0; y < fb_h; y++) {
					u32 f = fb_base + y * fb_bpr, t = (u32)shadow + y * fb_bpr;
					for (k = 0; k < fb_bpr && L(f + k) == L(t + k); k += 4) ;
					if (k < fb_bpr) { for (; k < fb_bpr; k += 4) L(t + k) = L(f + k); if (y < y0) y0 = y; y1 = y + 1; }
				}
				if (y1 > y0) blit(&bm, win->RPort, y0, y1 - y0);
			}
			if (win) {
				struct IntuiMessage *m;
				while ((m = (void *)exec(-372, 0, 0, (u32)win->UserPort, 0))) {              /* GetMsg */
					u32 c = m->Code;
					if (m->Class == IDCMP_RAWKEY && !(m->Qualifier & 0x200)) in_put(1, c);
					if (m->Class == IDCMP_MOUSEBUTTONS && (c & 0x7F) == 0x68) { in_put(2, c & 0x80); mlog("button %x at %d,%d\n", c, m->MouseX, m->MouseY); }
					in_x = m->MouseX < 0 ? 0 : m->MouseX; in_y = m->MouseY < 0 ? 0 : m->MouseY; in_move = 1;
					exec(-378, 0, 0, 0, (u32)m);
				}
			}
#ifdef SHARE
			if (n % 120 == 0) { mlog("share: beside %d\n", cnt); cnt = 0; }
#endif
			if (n % 120 == 0 && more++ < 400) {
				mlog("%d s: A-lines %d at %x, switches %d, Ticks %d, SR %x, privileged %d gates %d other %d interrupts %d RTE %d; last %d at %x word %x; read %d in %d, layer %d, waits %d\n", n / 60, mp_nal, mp_ring[mp_ri / 4],
				     mp_nsw, L(mp_low + 0x16A), mp_srh, trap_n[0], trap_n[1], trap_n[2], trap_n[3], trap_n[4], trap_last[0], trap_last[1], trap_last[2], gate_n[61], gate_n[60], layer_n, trap_n[7]);
			}
			lflush();
			if (secs && n / 60 >= secs) { extern void last_traps(void); last_traps(); mlog("time over\n"); break; }
		}
	}
	mlog("vars: low %x regs %x ring %x fb %x\n", mp_low, (u32)mp_regs, (u32)mp_ring, fb_base);
	lflush();
#ifdef SHARE
	exec(-288, 0, 0, 0, (u32)ct);
#endif
	exec(-288, 0, 0, 0, MT);                                                     /* RemTask: it is not running, so the system's map is in place */
	exec(-480, 0, 0, 0, (u32)tr); exec(-474, 0, 0, 0, (u32)tr); exec(-450, 0, 0, 0, (u32)tr); exec(-450, 0, 0, 0, (u32)dk[0]); if (unit2) exec(-450, 0, 0, 0, (u32)dk[1]);
	lfree();
	if (win) lc(IntuitionBase, -72, 0, 0, 0, 0, (u32)win, 0, 0, 0);
	if (none) FreeMem(none, 16);
	if (shadow) FreeMem(shadow, fb_bpr * fb_h);
	if (scr) lc(IntuitionBase, -66, 0, 0, 0, 0, (u32)scr, 0, 0, 0);
	FreeMem(mem, memsz);
	return 0;
}
