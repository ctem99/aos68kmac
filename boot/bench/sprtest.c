/* sprtest: sprite test for the chipset emulation (hardware-banging, run from S:User-Startup with
 * "Run >NIL: sprtest"). After 15 seconds it replaces the display with its own copper lists, one
 * phase after the other, prints "[sprtest] phase N ready" on the cartridge's serial console (RTGINFO[8]
 * puts_, RTGINFO[9] hex at $F7F100, cart/vecs.c) once the phase is on the screen, then the CLXDAT
 * values, and gives the display back at the end. bench/check_sprtest.py has the expected pixels.
 * Display: lores 320 x 256, DIW $2C81-$2CC1, DDF $38-$D0, 4 planes. A sprite at display (x, y) has
 * HSTART $80 + x and VSTART $2C + y: it is shown one lores pixel right of the display window position
 * of its HSTART (HRM "Sprite Hardware", "Horizontal Position": the window starts at sprite pixel 64,
 * the value $40 of SPRxPOS bits 7-0). Shape S (16 pixels): pixels 0-3 colour 1, 4-7 colour 2, 8-11
 * colour 3, 12-15 transparent (DATA $F0F0, DATB $0FF0).
 *   1. Single playfield (plane value 5 in 8-pixel stripes at odd x / 8, else 0), sprite DMA: S at
 *      x 16, 24, 56, 96, 60, 136 (sprites 0-5), attached pair 6/7 at x 176 with the pixel values
 *      0-15; each sprite three times in one DMA list (reuse) at y 20, 100, 180 (20 lines). BPLCON2
 *      $0024 above y 80, $0000 from y 80 (playfield in front), $0010 from y 160 (PF2P 2: sprites
 *      0-3 in front, 4-7 behind). CLXDAT with CLXCON 0, then with CLXCON $1082 (ENSP1, ENBP2,
 *      MVBP2).
 *   2. Manual mode (DMACON SPREN off): the copper writes SPR3POS/CTL/DATB/DATA at y 40 (S at x 100)
 *      and SPR3CTL at y 60; the CPU arms sprite 5 (S at x 200), shown on every line.
 *   3. Dual playfield (BPLCON0 $4600): playfield 1 (planes 1, 3) value (x / 16) & 3, playfield 2
 *      (planes 2, 4) value (x / 32) & 3 on lines with (y / 8) odd, scrolled 4 pixels right
 *      (BPLCON1 $0040). BPLCON2 $0019 (PF1P 1, PF2P 3) above y 128, $004B (PF2PRI, PF2P 1, PF1P 3)
 *      from y 128. S as sprites 0-7 at x 8 + 38 n, y 40 and 170.
 *   4. AGA only (Alice id $23 in VPOSR): phase 1's playfield, FMODE $0004 (32-pixel sprites),
 *      BPLCON4 $008C (even sprites from colour 128, odd sprites and attached pairs from 192), 256
 *      colours (BPLCON3 banks, LOCT). Sprites 0 x 16, 1 x 24, attached pair 2/3 x 80 (pixel values
 *      i & 15), 4 x 140, 5 x 190, 6 x 230, 7 x 270, y 30, 150 and 200 (30 lines); 32-pixel shape S S.
 *      From y 196 a window of 224 pixels from x 64 with the sprites in its border, too (BRDSPRT).
 *   5. Moves within a line, at the pixel the beam is at; phase 1's playfield, the lists of l5_* below. y 8-15: sprites 0
 *      and 1 placed eight times along the line, SPRxDATB, DATA and POS each, colour 17 changed twice (Battle Squadron's
 *      "1UP HIGH 2UP"), 5 planes, whose fetches take copper cycles; y 20-27 twelve times, DATA and POS, 5 planes, and y
 *      32-39 with 4 (its digits). y 44-91: a move of SPR2DATA, SPR2POS, SPR2DATA of a disarmed sprite and SPR2CTL, each at
 *      six beam positions about the sprite's own, even and odd. y 96-103: sprite 3 started again 12 pixels after its
 *      start. y 108-131: colours 5, 0 and 5 changed on the line. y 136-143: WAITs already passed between two colours. y
 *      148-163: sprite 6 by DMA, moved behind its place and back on every line. y 168-175: sprite 0 moved 24 times
 *      without a pause, started again every 8 pixels (the cartridge's 23 pieces a line and the sprite).
 *      y 180-187: plane 2's pointer moved behind the line's last fetch, by turns to plane 1's data and back to zeros, which
 *      the next line shows. y 194-209: sprite 6 by DMA again, whose slots the planes' fetch takes up to y 199 (DDFSTRT $28).
 * With the argument SER the output goes to Paula's serial port at 9600 baud (as bench/shrtest), for a run in WinUAE:
 * bench/sprtest_winuae.py.
 * Built by "make sprtest" (bench/), position independent, one hunk, no relocations. */
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
/* The library call wrappers are kept out of line: inlined into _start, whose frame GCC addresses
 * through A6 (link a6), the base register in A6 overwrote the frame pointer. */

#define CUST(o) (*(volatile u16 *)(0xDFF000 + (o)))
#define CUSTL(o) (*(volatile u32 *)(0xDFF000 + (o)))
#define RTGINFO ((volatile u32 *)0x00F7F100)
#define BPR 40
#define H 256
#define PLSZ (BPR * H)

int run(const char *args);
__asm__(".section .text.entry\n\t.globl _start\n_start:\n\tmove.l %a0,-(%sp)\n\tbsr run\n\taddq.l #4,%sp\n\trts\n\t.text\n");

static __attribute__((noinline)) void *open_lib(void *exec, const char *name, u32 ver)
{
	register void *a6 __asm__("a6") = exec;
	register const char *a1 __asm__("a1") = name;
	register u32 d0 __asm__("d0") = ver;
	__asm__ volatile("jsr -552(%%a6)" : "+d"(d0), "+a"(a1) : "a"(a6) : "d1", "a0", "memory", "cc");
	return (void *)d0;
}
static __attribute__((noinline)) void close_lib(void *exec, void *lib)
{
	register void *a6 __asm__("a6") = exec;
	register void *a1 __asm__("a1") = lib;
	__asm__ volatile("jsr -414(%%a6)" : "+a"(a1) : "a"(a6) : "d0", "d1", "a0", "memory", "cc");
}
static __attribute__((noinline)) void *alloc_mem(void *exec, u32 size, u32 flags)
{
	register void *a6 __asm__("a6") = exec;
	register u32 d0 __asm__("d0") = size;
	register u32 d1 __asm__("d1") = flags;
	__asm__ volatile("jsr -198(%%a6)" : "+d"(d0), "+d"(d1) : "a"(a6) : "a0", "a1", "memory", "cc");
	return (void *)d0;
}
static __attribute__((noinline)) void free_mem(void *exec, void *p, u32 size)
{
	register void *a6 __asm__("a6") = exec;
	register void *a1 __asm__("a1") = p;
	register u32 d0 __asm__("d0") = size;
	__asm__ volatile("jsr -210(%%a6)" : "+d"(d0), "+a"(a1) : "a"(a6) : "d1", "a0", "memory", "cc");
}
static __attribute__((noinline)) void load_view(void *gfx, void *view)
{
	register void *a6 __asm__("a6") = gfx;
	register void *a1 __asm__("a1") = view;
	__asm__ volatile("jsr -222(%%a6)" : "+a"(a1) : "a"(a6) : "d0", "d1", "a0", "memory", "cc");
}
static __attribute__((noinline)) void wait_tof(void *gfx)
{
	register void *a6 __asm__("a6") = gfx;
	__asm__ volatile("jsr -270(%%a6)" : : "a"(a6) : "d0", "d1", "a0", "a1", "memory", "cc");
}
static __attribute__((noinline)) void dos_delay(void *dos, u32 ticks)
{
	register void *a6 __asm__("a6") = dos;
	register u32 d1 __asm__("d1") = ticks;
	__asm__ volatile("jsr -198(%%a6)" : "+d"(d1) : "a"(a6) : "d0", "a0", "a1", "memory", "cc");
}
static int ser;                                       /* output on Paula's serial port */
static void ser_put(char c) { while (!(CUST(0x018) & 0x2000)) ; CUST(0x030) = (u16)(0x100 | (u8)c); }
static void say(const char *s)
{
	if (!ser) { if (RTGINFO[8]) ((void (*)(const char *))RTGINFO[8])(s); return; }
	for (; *s; s++) { if (*s == '\n') ser_put('\r'); ser_put(*s); }
}
static void hx(u32 v, int n)
{
	if (!ser) { if (RTGINFO[9]) ((void (*)(u32, int))RTGINFO[9])(v, n); return; }
	while (n--) { u32 d = (v >> (4 * n)) & 15; ser_put((char)(d < 10 ? '0' + d : 'a' + d - 10)); }
}

/* colour register n of phases 1-3 (12 bits): red n & 15, green 3 or 11, blue 15 - (n & 15) */
static u16 col12(int n) { return (u16)((n & 15) << 8 | ((n >> 4) * 8 + 3) << 4 | (15 - (n & 15))); }
/* phase 4: 24-bit colour n */
static u32 col24(u32 n) { return n << 16 | (255 - n) << 8 | ((n * 7) & 255); }

static int pf_value(int ph, int x, int y)
{
	if (ph == 3) {
		int p1 = (x >> 4) & 3, p2 = (y >> 3) & 1 ? (x >> 5) & 3 : 0;
		return (p1 & 1) | (p2 & 1) << 1 | (p1 & 2) << 1 | (p2 & 2) << 2;   /* planes 1 2 3 4 */
	}
	return (x >> 3) & 1 ? 5 : 0;
}
static void draw(u8 *pl, int ph)
{
	int y, xb, b, p;
	for (y = 0; y < H; y++)
		for (xb = 0; xb < BPR; xb++)
			for (p = 0; p < 4; p++) {
				u32 o = 0;
				for (b = 0; b < 8; b++) o |= (u32)((pf_value(ph, xb * 8 + b, y) >> p) & 1) << (7 - b);
				pl[p * PLSZ + y * BPR + xb] = (u8)o;
			}
}

/* one sprite DMA list: n appearances (x, y[i], h lines) with DATA a[], DATB b[] (ww 16-bit words
 * per line: 1 = 16 pixels, 2 = 32), attach bit; returns the end */
static u16 *spr_list(u16 *p, int ww, int x, const int *ys, int n, int h, const u16 *a, const u16 *b, int att)
{
	int i, l, k, hs = 0x80 + x;
	for (i = 0; i < n; i++) {
		int vs = 0x2C + ys[i], ve = vs + h;
		*p++ = (u16)((vs & 0xFF) << 8 | ((hs >> 1) & 0xFF)); for (k = 1; k < ww; k++) *p++ = 0;
		*p++ = (u16)((ve & 0xFF) << 8 | (att ? 0x80 : 0) | ((vs >> 8) & 1) << 2 | ((ve >> 8) & 1) << 1 | (hs & 1));
		for (k = 1; k < ww; k++) *p++ = 0;
		for (l = 0; l < h; l++) { for (k = 0; k < ww; k++) *p++ = a[k]; for (k = 0; k < ww; k++) *p++ = b[k]; }
	}
	for (k = 0; k < 2 * ww; k++) *p++ = 0;
	return p;
}

static u16 *cop_head(u16 *c, u8 *pl, u16 con0, u16 con1, u16 con2, u16 fmode, u16 con4, u16 **sp)
{
	int i;
	*c++ = 0x100; *c++ = con0;
	*c++ = 0x102; *c++ = con1;
	*c++ = 0x104; *c++ = con2;
	*c++ = 0x106; *c++ = 0x0C00;
	*c++ = 0x10C; *c++ = con4;
	*c++ = 0x1FC; *c++ = fmode;
	*c++ = 0x08E; *c++ = 0x2C81;
	*c++ = 0x090; *c++ = 0x2CC1;
	*c++ = 0x092; *c++ = 0x0038;
	*c++ = 0x094; *c++ = 0x00D0;
	*c++ = 0x108; *c++ = 0;
	*c++ = 0x10A; *c++ = 0;
	for (i = 0; i < 4; i++) {
		u32 a = (u32)(pl + i * PLSZ);
		*c++ = (u16)(0x0E0 + 4 * i); *c++ = (u16)(a >> 16);
		*c++ = (u16)(0x0E2 + 4 * i); *c++ = (u16)a;
	}
	for (i = 0; i < 8; i++) {
		u32 a = (u32)sp[i];
		*c++ = (u16)(0x120 + 4 * i); *c++ = (u16)(a >> 16);
		*c++ = (u16)(0x122 + 4 * i); *c++ = (u16)a;
	}
	return c;
}
static u16 *cop_col12(u16 *c)
{
	int n;
	for (n = 0; n < 32; n++) { *c++ = (u16)(0x180 + 2 * n); *c++ = col12(n); }
	return c;
}
static u16 *cop_wait(u16 *c, int line) { *c++ = (u16)((line & 0xFF) << 8 | 0x07); *c++ = 0xFFFE; return c; }
static u16 *cop_end(u16 *c) { *c++ = 0xFFFF; *c++ = 0xFFFE; return c; }

/* last: the list's last colour, set anew with the picture at rest: the top of the frame after it follows */
static void show(void *gfx, void *dos, u16 *cop, int ph, u16 *last)
{
	CUSTL(0x080) = (u32)cop; CUST(0x088) = 0;
	dos_delay(dos, 20);
	if (last) *last = 0xF80;
	(void)CUST(0x00E);                                                      /* cleared on an Amiga: the last phase's collisions */
	dos_delay(dos, 20);
	say("[sprtest] phase "); hx((u32)ph, 1); say(" ready clxdat "); hx(CUST(0x00E), 4); say("\n");
	(void)gfx;
}

/* phase 5 (bench/check_sprtest.py copper5 makes the same list) */
#define M(r, v) (*c++ = (u16)(r), *c++ = (u16)(v))
#define WT(y, hp) (*c++ = (u16)((0x2C + (y)) << 8 | (hp) | 1), *c++ = 0xFFFE)
static u16 l5_data(int i, int y) { return (u16)(0x9009 ^ (i * 0x0450) ^ (y << 5)); }
static u16 *l5_line(u16 *c, int y, const u8 *pos, int n, int datb)
{
	int i;
	WT(y, datb ? 0x34 : 0x30);
	M(0x1A2, 0xF00 | y);
	if (!datb) { M(0x146, 0); M(0x14E, 0); }
	for (i = 0; i < n; i++) {
		int r = 0x140 + 8 * (i & 1);
		if (datb ? i == 4 || i == 6 : i == 8) M(0x1A2, (i == 6 ? 0x0F0 : 0x00F) | y << 8);
		if (datb) M(r + 6, 0x0FF0 >> (i & 3));
		M(r + 4, l5_data(i, y));
		M(r, pos[i]);
	}
	return c;
}
static u16 *l5_list(u16 *c, u32 pl)
{
	static const u8 p8[8] = { 0x54, 0x5D, 0x65, 0x88, 0x90, 0xB2, 0xBB, 0xC3 };
	static const u8 p12[12] = { 0x50, 0x58, 0x60, 0x68, 0x80, 0x88, 0x90, 0x98, 0xAE, 0xB6, 0xBE, 0xC6 };
	int y, k, odd, i;
	WT(4, 6); M(0x18A, col12(5)); M(0x100, 0x5200);
	for (y = 8; y < 16; y++) c = l5_line(c, y, p8, 8, 1);
	WT(16, 6); M(0x142, 0); M(0x14A, 0);
	for (y = 20; y < 28; y++) c = l5_line(c, y, p12, 12, 0);
	WT(28, 6); M(0x142, 0); M(0x14A, 0); M(0x100, 0x4200);
	for (y = 32; y < 40; y++) c = l5_line(c, y, p12, 12, 0);
	WT(40, 6); M(0x142, 0); M(0x14A, 0);
	for (y = 44, k = 0; k < 4; k++)
		for (odd = 0; odd < 2; odd++)
			for (i = 0; i < 6; i++, y++) {
				WT(y, 6);
				M(0x152, odd); M(0x156, 0); M(0x154, 0xFFFF); M(0x150, 0x60);
				if (k == 2) M(0x152, odd);
				WT(y, 0x56 + 2 * i);
				if (k == 1) M(0x150, 0xA0); else if (k == 3) M(0x152, odd); else M(0x154, 0xF0F0);
				WT(y, 0xC0);
				M(0x152, 0);
			}
	for (y = 96; y < 104; y++) {
		WT(y, 6);
		M(0x15A, 0); M(0x15E, 0xFFFF); M(0x15C, 0xFFFF); M(0x158, 0x60);
		WT(y, 0x5E);
		M(0x15C, 0xF0F0); M(0x158, 0x66);
	}
	WT(104, 6); M(0x15A, 0);
	for (y = 108; y < 132; y++) {
		WT(y, 6); M(0x18A, col12(5)); M(0x180, col12(0));
		WT(y, 0x40 + 2 * (y & 31)); M(0x18A, 0xFF0); M(0x180, 0x0FF);
		WT(y, 0x90 + (y & 7)); M(0x18A, 0xF0F);
	}
	WT(132, 6); M(0x18A, col12(5)); M(0x180, col12(0));
	for (y = 136; y < 144; y++) {
		WT(y, 0x50 + 2 * (y & 7)); M(0x18A, 0xFF0); WT(y, 6); M(0x18A, 0xF0F); WT(y, 6); WT(y, 6); M(0x18A, col12(5));
	}
	for (y = 148; y < 164; y++) {
		WT(y, 0x60); M(0x170, 0xA4 + y - 148);
		WT(y, 0xB4); M(0x170, 0x54);
	}
	for (y = 168; y < 176; y++) {
		WT(y, 6); M(0x142, 0); M(0x146, 0x0FF0); M(0x144, 0xF0F0); M(0x140, 0xD0);
		WT(y, 0x38);
		for (i = 0; i < 24; i++) M(0x140, 0x3C + 4 * i);
	}
	WT(176, 6); M(0x142, 0);
	for (y = 180; y < 188; y++) {
		u32 p = pl + (y & 1 ? PLSZ : 0);                                    /* plane 2: zeros, or plane 1's */
		WT(y, 0xD8); M(0x0E4, p >> 16); M(0x0E6, p);
	}
	WT(192, 6); M(0x092, 0x28); M(0x108, -4); M(0x10A, -4);
	WT(200, 6); M(0x092, 0x38); M(0x108, 0); M(0x10A, 0);
	WT(211, 0xDE); WT(256, 6); M(0x18A, 0x08F);                                /* below the window: the next frame's first lines */
	return c;
}

#define MEMSZ (4 * PLSZ + 32 * 1024 + 4 * 4096)
int run(const char *args)
{
	void *exec = *(void **)4, *gfx, *dos, *oldview;
	static const u16 sa[2] = { 0xF0F0, 0xF0F0 }, sb[2] = { 0x0FF0, 0x0FF0 };
	static const u16 a6[1] = { 0x5555 }, b6[1] = { 0x3333 }, a7[1] = { 0x0F0F }, b7[1] = { 0x00FF };
	static const u16 a2w[2] = { 0x5555, 0x5555 }, b2w[2] = { 0x3333, 0x3333 }, a3w[2] = { 0x0F0F, 0x0F0F }, b3w[2] = { 0x00FF, 0x00FF };
	static const int x1[6] = { 16, 24, 56, 96, 60, 136 }, y1[3] = { 20, 100, 180 }, y3[2] = { 40, 170 }, y4[3] = { 30, 150, 200 };
	static const int y5[2] = { 148, 194 };
	static const int x4[8] = { 16, 24, 80, 80, 140, 190, 230, 270 };
	u8 *mem, *pl;
	u16 *cop, *c, *sp[8], *q, *s4 = 0;
	int i, n, b;
	ser = args && (args[0] == 'S' || args[0] == 's');
	gfx = open_lib(exec, "graphics.library", 39);
	dos = open_lib(exec, "dos.library", 36);
	if (!gfx || !dos) return 20;
	mem = alloc_mem(exec, MEMSZ, 0x10002);                                  /* MEMF_CHIP | MEMF_CLEAR */
	if (!mem) return 20;
	pl = mem; q = (u16 *)(pl + 4 * PLSZ); cop = (u16 *)(pl + 4 * PLSZ + 4 * 4096);
	dos_delay(dos, ser ? 50 : 15 * 50);
	if (ser) CUST(0x032) = 368;
	say("[sprtest] start\n");
	oldview = *(void **)((u8 *)gfx + 34);                                   /* gb_ActiView */
	load_view(gfx, 0);
	wait_tof(gfx); wait_tof(gfx);

	/* phase 1 */
	draw(pl, 1);
	c = q;
	for (i = 0; i < 6; i++) { sp[i] = c; c = spr_list(c, 1, x1[i], y1, 3, 20, sa, sb, 0); }
	sp[6] = c; c = spr_list(c, 1, 176, y1, 3, 20, a6, b6, 0);
	sp[7] = c; c = spr_list(c, 1, 176, y1, 3, 20, a7, b7, 1);
	c = cop_head(cop, pl, 0x4200, 0, 0x0024, 0, 0x0011, sp);
	c = cop_col12(c);
	c = cop_wait(c, 0x2C + 80); *c++ = 0x104; *c++ = 0x0000;
	c = cop_wait(c, 0x2C + 160); *c++ = 0x104; *c++ = 0x0010;
	cop_end(c);
	CUST(0x098) = 0;
	CUST(0x096) = 0x83A0;                                                   /* DMAEN, BPLEN, COPEN, SPREN */
	show(gfx, dos, cop, 1, 0);
	CUST(0x098) = 0x1082;
	dos_delay(dos, 5);
	(void)CUST(0x00E);
	dos_delay(dos, 10);
	say("[sprtest] phase 1 clxcon 1082 clxdat "); hx(CUST(0x00E), 4); say("\n");
	CUST(0x098) = 0;
	dos_delay(dos, 150);

	/* phase 2: manual mode */
	for (i = 0; i < 8; i++) sp[i] = q + 2040;                               /* 0/0: no sprite */
	q[2040] = q[2041] = 0;
	c = cop_head(cop, pl, 0x4200, 0, 0x0024, 0, 0x0011, sp);
	c = cop_col12(c);
	c = cop_wait(c, 0x2C + 40);
	*c++ = 0x158; *c++ = (u16)(((0x80 + 100) >> 1) & 0xFF);
	*c++ = 0x15A; *c++ = (u16)((0x80 + 100) & 1);
	*c++ = 0x15E; *c++ = 0x0FF0;
	*c++ = 0x15C; *c++ = 0xF0F0;
	c = cop_wait(c, 0x2C + 60);
	*c++ = 0x15A; *c++ = (u16)((0x80 + 100) & 1);
	cop_end(c);
	CUST(0x096) = 0x0020;                                                   /* SPREN off */
	CUST(0x168) = (u16)(((0x80 + 200) >> 1) & 0xFF);
	CUST(0x16A) = (u16)((0x80 + 200) & 1);
	CUST(0x16E) = 0x0FF0;
	CUST(0x16C) = 0xF0F0;
	show(gfx, dos, cop, 2, 0);
	dos_delay(dos, 150);
	CUST(0x16A) = 0;                                                        /* sprite 5 disarmed */
	CUST(0x096) = 0x8020;

	/* phase 3: dual playfield */
	draw(pl, 3);
	c = q;
	for (i = 0; i < 8; i++) { sp[i] = c; c = spr_list(c, 1, 8 + 38 * i, y3, 2, 20, sa, sb, 0); }
	c = cop_head(cop, pl, 0x4600, 0x0040, 0x0019, 0, 0x0011, sp);
	c = cop_col12(c);
	c = cop_wait(c, 0x2C + 128); *c++ = 0x104; *c++ = 0x004B;
	cop_end(c);
	show(gfx, dos, cop, 3, 0);
	dos_delay(dos, 150);

	/* phase 4: AGA sprite colour banks, 32-pixel sprites */
	if (((CUST(0x004) >> 8) & 0x7F) == 0x23) {
		draw(pl, 1);
		c = q;
		for (i = 0; i < 8; i++) {
			sp[i] = c;
			if (i == 2) c = spr_list(c, 2, x4[i], y4, 3, 30, a2w, b2w, 0);
			else if (i == 3) c = spr_list(c, 2, x4[i], y4, 3, 30, a3w, b3w, 1);
			else if (i == 4) {                                              /* each appearance a list of its own */
				c = spr_list(c, 2, x4[i], y4, 1, 30, sa, sb, 0); s4 = c;
				c = spr_list(c, 2, x4[i], y4 + 1, 2, 30, sa, sb, 0);
			}
			else c = spr_list(c, 2, x4[i], y4, 3, 30, sa, sb, 0);
		}
		c = cop_head(cop, pl, 0x4200, 0, 0x0024, 0x0004, 0x008C, sp);
		for (b = 0; b < 8; b++) {
			*c++ = 0x106; *c++ = (u16)(b << 13 | 0x0C00);                  /* bank b, LOCT 0: high nibbles */
			for (n = 0; n < 32; n++) {
				u32 v = col24((u32)(b * 32 + n));
				*c++ = (u16)(0x180 + 2 * n); *c++ = (u16)(((v >> 12) & 0xF00) | ((v >> 8) & 0x0F0) | ((v >> 4) & 0x00F));
			}
			*c++ = 0x106; *c++ = (u16)(b << 13 | 0x0E00);                  /* LOCT 1: low nibbles */
			for (n = 0; n < 32; n++) {
				u32 v = col24((u32)(b * 32 + n));
				*c++ = (u16)(0x180 + 2 * n); *c++ = (u16)(((v >> 8) & 0xF00) | ((v >> 4) & 0x0F0) | (v & 0x00F));
			}
		}
		*c++ = 0x106; *c++ = 0x0C00;
		/* sprite 4's second list given in the last line of its first, behind its DMA slots ($25, $27): taken from the next line on
		 * (Brian the Lion's player) */
		*c++ = (u16)((0x2C + y4[0] + 29) << 8 | 0x41); *c++ = 0xFFFE;
		*c++ = 0x130; *c++ = (u16)((u32)s4 >> 16); *c++ = 0x132; *c++ = (u16)(u32)s4;
		/* 16 pixel sprites below the second one: the width holds from the move's line on, not for the frame (XTreme Racing, Brian) */
		c = cop_wait(c, 0x2C + y4[1] + 40); *c++ = 0x1FC; *c++ = 0;
		/* a window of 224 pixels from x 64 with the sprites in its border, too (BPLCON3 BRDSPRT, BPLCON0 ECSENA: Banshee's
		 * score panel); from y 210 with BPLAM $10 and the sprites behind the playfield */
		c = cop_wait(c, 0x2C + y4[2] - 4);
		*c++ = 0x1FC; *c++ = 0x0004; *c++ = 0x08E; *c++ = 0x2CC1; *c++ = 0x090; *c++ = 0x2CA1;
		*c++ = 0x100; *c++ = 0x4201; *c++ = 0x106; *c++ = 0x0C02;
		c = cop_wait(c, 0x2C + y4[2] + 10); *c++ = 0x10C; *c++ = 0x108C; *c++ = 0x104; *c++ = 0;
		cop_end(c);
		show(gfx, dos, cop, 4, 0);
		dos_delay(dos, 150);
	} else say("[sprtest] phase 4 skipped (no AGA)\n");

	/* phase 5: moves within a line */
	draw(pl, 1);
	c = q;
	sp[6] = c; c = spr_list(c, 1, 40, y5, 2, 16, sa, sb, 0);
	*c = c[1] = 0;
	for (i = 0; i < 8; i++) if (i != 6) sp[i] = c;
	c = cop_head(cop, pl, 0x4200, 0, 0x0024, 0, 0x0011, sp);
	*c++ = 0x0F0; *c++ = (u16)((u32)(pl + PLSZ) >> 16); *c++ = 0x0F2; *c++ = (u16)(u32)(pl + PLSZ);   /* plane 5: plane 2's zeros */
	c = cop_col12(c);
	c[-54] = 0x188; c[-53] = col12(4);                                      /* colour 5 at the top: the former frame's last */
	c = l5_list(c, (u32)pl);
	cop_end(c);
	show(gfx, dos, cop, 5, c - 1);
	dos_delay(dos, 150);

	/* give the display back */
	CUSTL(0x080) = *(u32 *)((u8 *)gfx + 38); CUST(0x088) = 0;              /* gb_copinit */
	load_view(gfx, oldview);
	wait_tof(gfx); wait_tof(gfx);
	say("[sprtest] done\n");
	free_mem(exec, mem, MEMSZ);
	close_lib(exec, dos);
	close_lib(exec, gfx);
	return 0;
}
