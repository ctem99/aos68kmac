/* blitpat: the blitter's copy and fill shapes against a model of the general loop (cart/chip.c blit_gen), for the fast
 * paths of plain copies and of D-only blits (cart/chip.c fast_plan, fill_plan, analysis/possibilities.md CN1) and the
 * blits next to them that the fast
 * paths leave to the general loop. Each case fills 128 KB of chip RAM with a pattern of its own, copies it to a
 * second buffer, runs the blit (graphics.library OwnBlitter/WaitBlit; BLTSIZE, or BLTSIZV and BLTSIZH for a big
 * blit) and runs the model on the copy at the same offsets: the two buffers, the pointer cells ($DFF048-$DFF057:
 * plain memory reads in this emulation, write-only registers on an Amiga) and BZERO (DMACONR bit 13) must agree.
 * The shapes: ascending and descending; source and D apart, or overlapping in the direction a copy keeps (D behind
 * the source: scrolls by rows and by a word) and against it (the general loop's one-word-late write shows); rows
 * of MOVE16 length at a line distance and off it, D on a long or a word boundary, odd widths, 1 x 1, more than 32
 * rows; D = B with channel A on; channel C on beside D = A; a source of zeros (BZERO); the same source and D; rows
 * of D that overlap each other (negative modulo); masks that are not $FFFF, a shift, a fill. D only
 * (A, B and C off): clears and fills of one to 100 words, ascending and descending, masks $FFFF and not, A and B
 * shifts, B and C held, rows of MOVE16 length, D on a word, more than 32 rows, a big blit, and beside them rows that
 * overlap (negative modulo) and fill mode. Rows of longs (long_run: cases 40 on): bobs (cookie cuts) of 3 to 32 words both
 * ways, one and two shifts, A or B held, a shift in place and with D a word behind or ahead of A, the three fills, no
 * D (BZERO alone), a big blit, a column. Odd modulos (cases 58 on). The same cases agree with Minimig-AGA_MiSTer's blitter in simulation. Prints
 * "[blitpat] case N differs: ..." per case that differs and "[blitpat] done: N cases, M differ" on the cartridge's
 * serial console (RTGINFO[8] puts_, RTGINFO[9] hex). Run from S:User-Startup (test blitcheck, tests/run.py). Built
 * by "make blitpat" (bench/), position independent, one hunk, no relocations. */
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef short s16;
typedef int s32;

#define CUST(o) (*(volatile u16 *)(0xDFF000 + (o)))
#define CUSTL(o) (*(volatile u32 *)(0xDFF000 + (o)))
#define RTGINFO ((volatile u32 *)0x00F7F100)
#define HALF 65536u                               /* the case offsets are from the middle of the 128 KB */

static void say(const char *s) { if (RTGINFO[8]) ((void (*)(const char *))RTGINFO[8])(s); }
static void hx(u32 v, int n) { if (RTGINFO[9]) ((void (*)(u32, int))RTGINFO[9])(v, n); }

/* library calls out of line (sprtest.c: inlined into _start, the base register in A6 overwrote the frame pointer) */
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
static __attribute__((noinline)) u32 alloc_mem(void *exec, u32 size, u32 flags)
{
	register void *a6 __asm__("a6") = exec;
	register u32 d0 __asm__("d0") = size;
	register u32 d1 __asm__("d1") = flags;
	__asm__ volatile("jsr -198(%%a6)" : "+d"(d0), "+d"(d1) : "a"(a6) : "a0", "a1", "memory", "cc");
	return d0;
}
static __attribute__((noinline)) void free_mem(void *exec, u32 p, u32 size)
{
	register void *a6 __asm__("a6") = exec;
	register u32 a1 __asm__("a1") = p;
	register u32 d0 __asm__("d0") = size;
	__asm__ volatile("jsr -210(%%a6)" : "+d"(d0), "+a"(a1) : "a"(a6) : "d1", "a0", "memory", "cc");
}
static __attribute__((noinline)) void gfx_call(void *gfx, int lvo)
{
	register void *a6 __asm__("a6") = gfx;
	register int d0 __asm__("d0") = lvo;
	__asm__ volatile("jsr (%%a6,%%d0.l)" : "+d"(d0) : "a"(a6) : "d1", "a0", "a1", "memory", "cc");
}
#define OWN(g) gfx_call(g, -456)
#define WAIT(g) gfx_call(g, -228)
#define DISOWN(g) gfx_call(g, -462)

/* a case: BLTCON0, BLTCON1, the channels' pointers as byte offsets from the middle of the buffer, the modulos in
 * bytes, width in words, height, BLTAFWM/BLTALWM, flags */
#define K_BIG 1                                   /* started by BLTSIZV and BLTSIZH */
#define K_ZERO 2                                  /* the source rows set to 0 first (from A, else B) */
struct kase { u16 con0, con1; s32 a, b, c, d; s16 amod, bmod, cmod, dmod; u16 w, h, fwm, lwm, fl; };
static const struct kase ks[] = {
	{ 0x09F0, 0x0000, -40000, 0, 0, 1000, 0, 0, 0, 0, 20, 16, 0xFFFF, 0xFFFF, 0 },          /* 1 apart, 40-byte rows */
	{ 0x09F0, 0x0000, -40000, 0, 0, 2000, 16, 0, 0, 48, 64, 40, 0xFFFF, 0xFFFF, 0 },       /* 2 MOVE16 rows */
	{ 0x09F0, 0x0000, -40000, 0, 0, 2002, 0, 0, 0, 0, 64, 40, 0xFFFF, 0xFFFF, 0 },         /* 3 off the line, D on a word */
	{ 0x09F0, 0x0002, -30000, 0, 0, 30000, 6, 0, 0, 10, 33, 40, 0xFFFF, 0xFFFF, 0 },       /* 4 descending, apart */
	{ 0x09F0, 0x0000, 1160, 0, 0, 1000, 0, 0, 0, 0, 32, 50, 0xFFFF, 0xFFFF, 0 },           /* 5 scroll up 2.5 rows */
	{ 0x09F0, 0x0000, 1160, 0, 0, 1000, 16, 0, 0, 16, 32, 50, 0xFFFF, 0xFFFF, 0 },         /* 6 scroll up 2 rows */
	{ 0x09F0, 0x0000, 5002, 0, 0, 5000, 0, 0, 0, 0, 40, 10, 0xFFFF, 0xFFFF, 0 },           /* 7 a word left */
	{ 0x09F0, 0x0002, 20000, 0, 0, 20240, 16, 0, 0, 16, 32, 50, 0xFFFF, 0xFFFF, 0 },       /* 8 descending, scroll down */
	{ 0x09F0, 0x0002, 25000, 0, 0, 25002, 0, 0, 0, 0, 40, 10, 0xFFFF, 0xFFFF, 0 },         /* 9 descending, a word right */
	{ 0x09F0, 0x0000, 8000, 0, 0, 8004, 0, 0, 0, 0, 30, 5, 0xFFFF, 0xFFFF, 0 },            /* 10 against the direction */
	{ 0x09F0, 0x0002, 45000, 0, 0, 44996, 0, 0, 0, 0, 30, 5, 0xFFFF, 0xFFFF, 0 },          /* 11 descending, against */
	{ 0x3DCC, 0x0000, -1000, -20000, 0, 12000, 2, 4, 0, 6, 7, 5, 0x0F0F, 0xF0F0, 0 },      /* 12 D = B, A on */
	{ 0x05CC, 0x0002, 0, 40000, 0, 40160, 0, 20, 0, 20, 30, 20, 0xFFFF, 0xFFFF, 0 },       /* 13 D = B descending */
	{ 0x09F0, 0x0000, -50000, 0, 0, 50000, 0, 0, 0, 0, 10, 10, 0xFFFF, 0xFFFF, K_ZERO },   /* 14 zeros: BZERO */
	{ 0x09F0, 0x0000, -100, 0, 0, 100, 0, 0, 0, 0, 1, 1, 0xFFFF, 0xFFFF, 0 },              /* 15 1 x 1 */
	{ 0x09F0, 0x0000, -20000, 0, 0, 44000, 0, 0, 0, -48, 16, 8, 0xFFFF, 0xFFFF, 0 },       /* 16 D rows overlap */
	{ 0x0BF0, 0x0000, -10000, 0, 33334, 15000, 0, 0, -4, 0, 12, 12, 0xFFFF, 0xFFFF, 0 },   /* 17 C on */
	{ 0x09F0, 0x0000, 3000, 0, 0, 3000, 0, 0, 0, 0, 20, 10, 0xFFFF, 0xFFFF, 0 },           /* 18 D = source */
	{ 0x09F0, 0x0000, -40000, 0, 0, 1000, 0, 0, 0, 0, 20, 16, 0x0FFF, 0xFFFF, 0 },         /* 19 a mask */
	{ 0x09F0, 0x0000, -60000, 0, 0, 52000, 0, 0, 0, 0, 100, 40, 0xFFFF, 0xFFFF, K_BIG },   /* 20 big blit */
	{ 0x09F0, 0x0000, -64000, 0, 0, -40000, 0, 0, 0, 0, 64, 70, 0xFFFF, 0xFFFF, 0 },       /* 21 70 MOVE16 rows */
	{ 0x09F0, 0x0002, 60000, 0, 0, 40000, 0, 0, 0, 0, 64, 20, 0xFFFF, 0xFFFF, 0 },         /* 22 descending MOVE16 */
	{ 0x19F0, 0x0000, -40000, 0, 0, 1000, 0, 0, 0, 0, 20, 16, 0xFFFF, 0xFFFF, 0 },         /* 23 a shift */
	{ 0x09F0, 0x000A, 60000, 0, 0, 40000, 0, 0, 0, 0, 20, 16, 0xFFFF, 0xFFFF, 0 },         /* 24 a fill */
	{ 0x09F0, 0x0000, -40000, 0, 0, -20000, 0, 0, 0, 0, 1, 300, 0xFFFF, 0xFFFF, K_ZERO },  /* 25 zeros, a column */
	{ 0x05CC, 0x0000, 0, 30000, 0, 29984, 0, 8, 0, 8, 40, 30, 0xFFFF, 0xFFFF, 0 },         /* 26 D = B, MOVE16 up */
	{ 0x0100, 0x0000, 0, 0, 0, 1000, 0, 0, 0, 0, 20, 16, 0xFFFF, 0xFFFF, 0 },              /* 27 D only: clear, longs */
	{ 0x01F0, 0x0000, 0, 0, 0, 2000, 0, 0, 0, 16, 64, 40, 0xFFFF, 0xFFFF, 0 },             /* 28 fill, MOVE16 rows */
	{ 0x01F0, 0x0002, 0, 0, 0, 30000, 0, 0, 0, 10, 33, 40, 0x0FFF, 0xFFF0, 0 },            /* 29 descending, masks */
	{ 0x31F0, 0x0000, 0, 0, 0, -3000, 0, 0, 0, 6, 7, 5, 0xF0F0, 0x0FF0, 0 },               /* 30 a shift, masks */
	{ 0x01FF, 0x0000, 0, 0, 0, -20000, 0, 0, 0, 38, 1, 300, 0xFFFF, 0xFFFF, 0 },           /* 31 ones, a column */
	{ 0x0100, 0x0000, 0, 0, 0, 7002, 0, 0, 0, 2, 2, 3, 0x00FF, 0xFF00, 0 },                /* 32 clear, 2 words */
	{ 0xA1CA, 0x5002, 0, 0, 0, 12000, 0, 0, 0, 4, 3, 4, 0xF00F, 0x7FFE, 0 },               /* 33 shifts, B, C held */
	{ 0x0100, 0x0000, 0, 0, 0, -60000, 0, 0, 0, 0, 100, 40, 0xFFFF, 0xFFFF, K_BIG },       /* 34 big clear */
	{ 0x01F0, 0x0000, 0, 0, 0, 44000, 0, 0, 0, -48, 16, 8, 0xFFFF, 0xFFFF, 0 },            /* 35 D rows overlap */
	{ 0x01F0, 0x000A, 0, 0, 0, 40000, 0, 0, 0, 0, 20, 16, 0x0FF0, 0xFFFF, 0 },             /* 36 fill mode */
	{ 0x71F0, 0x0002, 0, 0, 0, 25002, 0, 0, 0, 2, 4, 6, 0xFFFF, 0xFFFF, 0 },               /* 37 descending shift */
	{ 0x01F0, 0x0000, 0, 0, 0, 5002, 0, 0, 0, 0, 40, 20, 0x00FF, 0xFF00, 0 },              /* 38 D on a word, masks */
	{ 0x010F, 0x0000, 0, 0, 0, 8000, 0, 0, 0, 0, 24, 70, 0xFFFF, 0xFFFF, 0 },              /* 39 not A, 70 rows */
	/* rows of longs (long_run): 40 on */
	{ 0x7FCA, 0x7000, -40000, -20000, 1000, 1000, -2, -2, 34, 34, 3, 16, 0xFFFF, 0x0000, 0 },   /* 40 bob, 3 words */
	{ 0x3FCA, 0x3002, -30000, -10000, 21000, 21000, 0, 0, 36, 36, 4, 20, 0xFFFF, 0x0000, 0 },   /* 41 descending */
	{ 0x9FCA, 0x9002, -30000, -10000, 21002, 21002, 2, 4, 30, 30, 5, 33, 0x7FFF, 0xFF00, 0 },   /* 42 descending, odd */
	{ 0x0FCA, 0x0000, -40000, -20000, 1000, 1000, 0, 0, 0, 0, 32, 40, 0xFFFF, 0xFFFF, 0 },      /* 43 cookie cut */
	{ 0x4FCA, 0xB000, -40000, -20000, 1002, 1002, 6, 2, 8, 8, 6, 12, 0x0FFF, 0xFFF0, 0 },       /* 44 two shifts */
	{ 0x3BFA, 0x0000, -40000, 0, 5000, 5000, 4, 0, 32, 32, 2, 17, 0xFFFF, 0x0000, 0 },          /* 45 A or C */
	{ 0x03AC, 0x0000, 0, 0, 5002, 5002, 0, 0, 10, 10, 15, 30, 0x03FF, 0xF000, 0 },              /* 46 A, B held */
	{ 0x19F0, 0x0000, 8000, 0, 0, 8000, 0, 0, 0, 0, 21, 30, 0xFFFF, 0xFFFF, 0 },                /* 47 in place, right */
	{ 0x59F0, 0x0002, 30000, 0, 0, 30000, 2, 0, 0, 2, 20, 30, 0xFFFF, 0xFFFF, 0 },              /* 48 in place, left */
	{ 0xF9F0, 0x0000, 8002, 0, 0, 8000, 2, 0, 0, 2, 21, 30, 0xFFFF, 0xFFFF, 0 },                /* 49 D a word behind */
	{ 0xF9F0, 0x0000, 8000, 0, 0, 8002, 2, 0, 0, 2, 21, 30, 0xFFFF, 0xFFFF, 0 },                /* 50 ahead (general) */
	{ 0x09F0, 0x0012, 50000, 0, 0, 50000, 0, 0, 0, 0, 20, 40, 0xFFFF, 0xFFFF, 0 },              /* 51 exclusive fill */
	{ 0x09F0, 0x000E, 50000, 0, 0, 20000, 2, 0, 0, 4, 9, 20, 0xFFFF, 0xFFFF, 0 },               /* 52 inclusive, FCI */
	{ 0x09F0, 0x001A, 50000, 0, 0, 20000, 0, 0, 0, 0, 10, 20, 0xFFFF, 0xFFFF, 0 },              /* 53 both fill bits */
	{ 0x2E80, 0x1000, -40000, -20000, 9000, 0, 0, 0, 0, 0, 7, 9, 0xFFFF, 0xFFFF, 0 },           /* 54 no D: BZERO */
	{ 0x0A00, 0x0000, -40000, 0, 9000, 0, 0, 0, 0, 0, 7, 9, 0xFFFF, 0xFFFF, 0 },                /* 55 no D, zero */
	{ 0x6D96, 0x2000, -50000, -20000, 0, 20000, 0, -6, 0, 2, 100, 40, 0xFFFF, 0x8000, K_BIG },  /* 56 big, xor */
	{ 0x4B5A, 0x0000, -40000, 0, 5000, 5000, 0, 0, 38, 38, 1, 24, 0x0FF0, 0xFFFF, 0 },          /* 57 a column */
	/* odd modulos: the registers have no bit 0 */
	{ 0x09F0, 0x0000, -40000, 0, 0, 1000, 0, 0, 0, 33, 4, 48, 0xFFFF, 0xFFFF, 0 },               /* 58 a copy (Turrican II) */
	{ 0x3FCA, 0x3002, -30000, -10000, 21000, 21000, 1, 3, 37, 37, 4, 20, 0xFFFF, 0x0000, 0 },   /* 59 a bob, descending */
	{ 0x01F0, 0x0000, 0, 0, 0, 2000, 0, 0, 0, 17, 64, 40, 0xFFFF, 0xFFFF, 0 },                  /* 60 D only */
};
#define NK ((int)(sizeof ks / sizeof ks[0]))

static u16 minterm(u16 a, u16 b, u16 c, u8 mt)
{
	u16 r = 0;
	if (mt & 0x80) r |= a & b & c;
	if (mt & 0x40) r |= a & b & ~c;
	if (mt & 0x20) r |= a & ~b & c;
	if (mt & 0x10) r |= a & ~b & ~c;
	if (mt & 0x08) r |= ~a & b & c;
	if (mt & 0x04) r |= ~a & b & ~c;
	if (mt & 0x02) r |= ~a & ~b & c;
	if (mt & 0x01) r |= ~a & ~b & ~c;
	return r;
}
/* exclusive fill of one word (HRM "Area fill mode"; cart/chip.c build_filltab), fc the fill carry in and out */
static u16 fillw(u16 d, int incl, int *fc)
{
	u16 out = 0, m;
	for (m = 1; m; m <<= 1) {
		int bit = (d & m) != 0;
		if (*fc) out |= m;
		if (bit) { if (incl) out |= m; else out ^= m; *fc = !*fc; }
	}
	return out;
}

/* the general loop (cart/chip.c blit_gen) on the copy: addresses + off; p[0..3] = A, B, C, D pointers in and out */
static void model(const struct kase *k, u32 off, u32 *p, u16 adat, u16 bdat, u16 cdat, int *zero)
{
	u16 con0 = k->con0, con1 = k->con1;
	u32 apt = p[0], bpt = p[1], cpt = p[2], dpt = p[3], dstp = 0;
	int ash = con0 >> 12, bsh = con1 >> 12, desc = con1 & 2, fill = con1 & 0x18, incl = (con1 & 0x18) == 0x08;    /* both bits: exclusive */
	int usea = con0 & 0x800, useb = con0 & 0x400, usec = con0 & 0x200, used = con0 & 0x100;
	int inc = desc ? -2 : 2, x, y, dodst = 0, w = k->w, h = k->h;
	u16 aold = 0, bold = 0, ddat = 0, bhold = desc ? (u16)(bdat << bsh) : (u16)(bdat >> bsh);
	*zero = 1;
	for (y = 0; y < h; y++) {
		int fc = (con1 >> 2) & 1;
		for (x = 0; x < w; x++) {
			u16 a, ah, d;
			if (usea) { a = *(u16 *)(apt + off); apt += inc; } else a = adat;
			if (x == 0) a &= k->fwm;
			if (x == w - 1) a &= k->lwm;
			ah = desc ? (u16)((((u32)a << 16) | aold) >> (16 - ash)) : (u16)((((u32)aold << 16) | a) >> ash);
			aold = a;
			if (useb) {
				u16 b = *(u16 *)(bpt + off); bpt += inc;
				bhold = desc ? (u16)((((u32)b << 16) | bold) >> (16 - bsh)) : (u16)((((u32)bold << 16) | b) >> bsh);
				bold = b;
			}
			if (usec) { cdat = *(u16 *)(cpt + off); cpt += inc; }
			if (dodst) *(u16 *)(dstp + off) = ddat;
			d = minterm(ah, bhold, cdat, (u8)con0);
			if (fill) d = fillw(d, incl, &fc);
			if (d) *zero = 0;
			ddat = d;
			if (used) { dodst = 1; dstp = dpt; dpt += inc; }
		}
		if (usea) apt += desc ? -(k->amod & ~1) : k->amod & ~1;
		if (useb) bpt += desc ? -(k->bmod & ~1) : k->bmod & ~1;
		if (usec) cpt += desc ? -(k->cmod & ~1) : k->cmod & ~1;
		if (used) dpt += desc ? -(k->dmod & ~1) : k->dmod & ~1;
	}
	if (dodst) *(u16 *)(dstp + off) = ddat;
	p[0] = apt; p[1] = bpt; p[2] = cpt; p[3] = dpt;
}

static __attribute__((noinline, optimize("no-auto-inc-dec"))) void copy(u32 d, u32 s, u32 n)
{
	for (; n; n -= 4, d += 4, s += 4) *(volatile u32 *)d = *(volatile u32 *)s;
}

__attribute__((section(".text.entry"))) int _start(void)
{
	void *exec = *(void **)4, *gfx;
	u32 buf, mbuf, sz = 2 * HALF, seed, i, bad = 0, got[4], want[4];
	int n, j;
	gfx = open_lib(exec, "graphics.library", 39);
	if (!gfx) return 20;
	buf = alloc_mem(exec, sz, 0x00002);                                 /* MEMF_CHIP */
	mbuf = alloc_mem(exec, sz, 0x00000);
	if (!buf || !mbuf) { say("[blitpat] no memory\n"); if (buf) free_mem(exec, buf, sz); close_lib(exec, gfx); return 20; }
	say("[blitpat] start\n");
	for (n = 0; n < NK; n++) {
		const struct kase *k = &ks[n];
		u32 base = buf + HALF, off = mbuf - buf, ptr[4];
		int zero, bz, diff = 0;
		u16 adat = 0xA5A5, bdat = 0x5A5A, cdat = 0x1234;
		for (seed = 0x9E3779B9u * (u32)(n + 1), i = 0; i < sz; i += 4) {
			seed = seed * 1664525u + 1013904223u;
			*(volatile u32 *)(buf + i) = seed ^ (seed >> 15);
		}
		if (k->fl & K_ZERO) {
			u32 s = base + (u32)((k->con0 & 0x800) ? k->a : k->b);
			s16 m = (k->con0 & 0x800) ? k->amod : k->bmod;
			for (j = 0; j < k->h; j++, s += 2 * k->w + m) for (i = 0; i < 2u * k->w; i += 2) *(volatile u16 *)(s + i) = 0;
		}
		copy(mbuf, buf, sz);
		ptr[0] = base + (u32)k->a; ptr[1] = base + (u32)k->b; ptr[2] = base + (u32)k->c; ptr[3] = base + (u32)k->d;
		OWN(gfx); WAIT(gfx);
		CUST(0x040) = k->con0; CUST(0x042) = k->con1; CUST(0x044) = k->fwm; CUST(0x046) = k->lwm;
		CUST(0x074) = adat; CUST(0x072) = bdat; CUST(0x070) = cdat;
		CUSTL(0x050) = ptr[0]; CUSTL(0x04C) = ptr[1]; CUSTL(0x048) = ptr[2]; CUSTL(0x054) = ptr[3];
		CUST(0x064) = (u16)k->amod; CUST(0x062) = (u16)k->bmod; CUST(0x060) = (u16)k->cmod; CUST(0x066) = (u16)k->dmod;
		if (k->fl & K_BIG) { CUST(0x05C) = k->h; CUST(0x05E) = k->w; }
		else CUST(0x058) = (u16)((k->h << 6) | (k->w & 63));
		WAIT(gfx);
		bz = (CUST(0x002) & 0x2000) != 0;
		got[0] = CUSTL(0x050); got[1] = CUSTL(0x04C); got[2] = CUSTL(0x048); got[3] = CUSTL(0x054);
		DISOWN(gfx);
		for (j = 0; j < 4; j++) want[j] = ptr[j];
		model(k, off, want, adat, bdat, cdat, &zero);
		for (i = 0; i < sz; i += 2)
			if (*(volatile u16 *)(buf + i) != *(volatile u16 *)(mbuf + i)) {
				say("[blitpat] case "); hx((u32)n + 1, 2); say(" differs: D at +"); hx(i, 5);
				say(" blit $"); hx(*(volatile u16 *)(buf + i), 4); say(" model $"); hx(*(volatile u16 *)(mbuf + i), 4); say("\n");
				diff = 1;
				break;
			}
		for (j = 0; j < 4; j++)
			if (got[j] != want[j]) {
				say("[blitpat] case "); hx((u32)n + 1, 2); say(" differs: pointer "); hx((u32)j, 1);
				say(" blit $"); hx(got[j], 8); say(" model $"); hx(want[j], 8); say("\n");
				diff = 1;
			}
		if (bz != zero) { say("[blitpat] case "); hx((u32)n + 1, 2); say(" differs: BZERO\n"); diff = 1; }
		bad += (u32)diff;
	}
	say("[blitpat] done: "); hx((u32)NK, 2); say(" cases, "); hx(bad, 2); say(" differ\n");
	free_mem(exec, mbuf, sz);
	free_mem(exec, buf, sz);
	close_lib(exec, gfx);
	return 0;                                                        /* the log line tells; a script goes on */
}
