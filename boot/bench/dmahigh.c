/* dmahigh: the custom chips' DMA pointers above 4 MB of chip RAM (23 bits with 8 MB: cart/vecs.c chip_mask $7FFFFE;
 * test dmahigh, tests/run.py; docs/memory.md "Memory Options"). Takes 64 KB blocks of chip RAM (AllocMem MEMF_CHIP)
 * until one starts at $400000 or above, then in that block:
 *  1 a plain copy A -> D (BLTCON0 $09F0; cart/chip.c fast_plan), 20 words x 50 rows;
 *  2 a D-only fill (BLTCON0 $01FF; fill_plan), 20 words x 50 rows, modulo 8;
 *  3 a general blit: A shifted by 4, B, C, D = AB + ~AC (BLTCON0 $4FCA), masks $0FFF/$FFF0, modulos 4, 20 x 50;
 * each D first filled with $DEAD, the result read by the CPU against a model (bench/blitpat.c model: the A shift's
 * previous word carried across rows), one word after D left alone, and the pointer cells ($DFF048-$DFF057: plain
 * memory reads in this emulation) at their end addresses with every bit above bit 21; then
 *  4 Paula channel 0 (left) plays a 32-sample sine from the block by DMA at period 111 (3546895 / (32 * 111) =
 *    998.6 Hz): a buffer of 111 cycles (3552 bytes, 111 ms), 9 times (the start interrupt, then 9 buffer ends polled
 *    in INTREQR, as bench/paulatest.c segment A): 999 cycles, 1.00 s, checked in qemu's WAV by the host (tests/run.py
 *    tone). The buffers are longer than the 30 ms the channel renders at once when it catches up with the wall clock
 *    (cart/paula.c audio_tick): shorter ones would share interrupts (32 samples: 1001 interrupts took 2.5 s). Pointers cut to 22 bits would play and blit at the address 4 MB lower.
 *  5 a level-4 handler in the block, written at $70(VBR), that builds a 68000 interrupt frame by hand (pea d16(pc) /
 *    move.w sr,-(sp) / jmp d16(pc) to a routine that ends in RTE, cart/m68k.c): an AUD3 request (INTREQ set by the
 *    program, INTENA AUD3 on, as bench/cputest.c step 4) enters it; the cartridge rewrites the pea and the move into
 *    a JSR to its stub (first word $4EB9) for a chip RAM program above 2 MB too, and the routine's RTE comes back.
 * Logs "[dmahigh] ..." on the cartridge's serial console (RTGINFO[8] puts_, RTGINFO[9] hex): the block, a line per
 * blit, "[dmahigh] done, errors NN". Without such a block (chip RAM of 4 MB or less): "[dmahigh] no chip block
 * above $400000". Built by "make dmahigh" (bench/), position independent, one hunk, no relocations. */
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef signed char s8;
typedef short s16;

#define RTGINFO ((volatile u32 *)0x00F7F100)
#define REG(o)  (*(volatile u16 *)(0x00DFF000 + (o)))
#define REGL(o) (*(volatile u32 *)(0x00DFF000 + (o)))
#define BS 0x10000u                                 /* block size */
#define NB 128                                      /* 8 MB of blocks */
#define HIGH 0x00400000u

/* library call through an assembler stub (bench/paulatest.c: an a6 register variable in C miscompiles here) */
u32 lvo(void *base, int off, u32 d0, u32 d1, u32 a0, u32 a1);
__asm__(".text\n\t.even\nlvo:\n\tmovem.l %d2/%a6,-(%sp)\n\tmove.l 12(%sp),%a6\n\tmove.l 16(%sp),%d2\n"
	"\tmove.l 20(%sp),%d0\n\tmove.l 24(%sp),%d1\n\tmove.l 28(%sp),%a0\n\tmove.l 32(%sp),%a1\n"
	"\tjsr 0(%a6,%d2.l)\n\tmovem.l (%sp)+,%d2/%a6\n\trts\n");
#define call(b, o, d0, d1, a0, a1) lvo((void *)(b), (o), (u32)(d0), (u32)(d1), (u32)(a0), (u32)(a1))
static void say(const char *s) { if (RTGINFO[8]) ((void (*)(const char *))RTGINFO[8])(s); }
static void hx(u32 v, int n) { if (RTGINFO[9]) ((void (*)(u32, int))RTGINFO[9])(v, n); }

/* u32 super(fn): fn run by exec Supervisor() (LVO -30), d0 back (bench/cputest.c) */
static u32 super(void (*fn)(void))
{
	register u32 d0 __asm__("d0");
	register void (*a5)(void) __asm__("a5") = fn;
	register void *a6 __asm__("a6") = *(void **)4;
	__asm__ volatile("jsr -30(%%a6)" : "=d"(d0) : "a"(a5), "a"(a6) : "d1", "a0", "a1", "memory", "cc");
	return d0;
}
extern void sv_vbr(void);
__asm__(".text\n\t.even\nsv_vbr:\tmovec\t%vbr, %d0\n\trte\n");

/* step 5's handler, copied to the block at +$A000 (the count at +$A100, its address put into the ADDQ):
 *   +0  pea 10(pc) [+10]  +4 move.w sr,-(sp)  +6 jmp 20(pc) [+20]
 *   +10 move.w #$0400,$DFF09C (INTREQ: AUD3 off)  +18 rte
 *   +20 addq.l #1,count.l  +26 rte                                 */
static const u16 l4code[14] = { 0x487A, 0x0008, 0x40E7, 0x4EFA, 0x000C, 0x33FC, 0x0400, 0x00DF, 0xF09C, 0x4E73,
                                0x52B9, 0x0000, 0x0000, 0x4E73 };

static __attribute__((noinline, optimize("no-auto-inc-dec"))) void put16(u32 d, const u16 *s, u32 n)   /* chkops.py */
{
	for (; n; n--, d += 2, s++) *(volatile u16 *)d = *s;
}

static const s8 sin32[32] = { 0, 25, 49, 71, 90, 106, 117, 125, 127, 125, 117, 106, 90, 71, 49, 25,
                              0, -25, -49, -71, -90, -106, -117, -125, -127, -125, -117, -106, -90, -71, -49, -25 };

/* a blit: BLTCON0, BLTCON1 (0: ascending, no fill), the channels' offsets in the block, modulos in bytes, size */
struct kase { u16 con0, fwm, lwm; u32 a, b, c, d; s16 mod; u16 w, h; };
static const struct kase ks[3] = {
	{ 0x09F0, 0xFFFF, 0xFFFF, 0x0000, 0, 0, 0x4000, 0, 20, 50 },
	{ 0x01FF, 0xFFFF, 0xFFFF, 0, 0, 0, 0x5000, 8, 20, 50 },
	{ 0x4FCA, 0x0FFF, 0xFFF0, 0x0000, 0x1000, 0x2000, 0x6000, 4, 20, 50 },
};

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

/* the expected word of D at row y, column x (ascending; A, B, C with the same modulo as D; A's data $FFFF when off) */
static u16 model(const struct kase *k, u32 blk, int y, int x)
{
	u32 row = (u32)y * (2u * k->w + (u32)k->mod), ash = k->con0 >> 12;
	u16 a, ao, b, c;
	int ua = k->con0 & 0x800, ub = k->con0 & 0x400, uc = k->con0 & 0x200;
	a = ua ? *(volatile u16 *)(blk + k->a + row + 2u * x) : 0xFFFF;
	if (x == 0) a &= k->fwm;
	if (x == k->w - 1) a &= k->lwm;
	if (x) { ao = ua ? *(volatile u16 *)(blk + k->a + row + 2u * x - 2) : 0xFFFF; if (x - 1 == 0) ao &= k->fwm; }
	else if (y) { ao = ua ? *(volatile u16 *)(blk + k->a + row - (u32)k->mod - 2) : 0xFFFF; ao &= k->lwm; if (k->w == 1) ao &= k->fwm; }
	else ao = 0;
	a = (u16)((((u32)ao << 16) | a) >> ash);
	b = ub ? *(volatile u16 *)(blk + k->b + row + 2u * x) : 0;
	c = uc ? *(volatile u16 *)(blk + k->c + row + 2u * x) : 0;
	return minterm(a, b, c, (u8)k->con0);
}

__attribute__((section(".text.entry"))) int _start(void)
{
	void *exec = *(void **)4, *gfx;
	u32 blk[NB], n = 0, h = 0, i, seed, errs = 0, k, end;
	gfx = (void *)call(exec, -552, 39, 0, 0, (u32)"graphics.library");      /* OpenLibrary */
	if (!gfx) { say("[dmahigh] no graphics.library\n"); return 20; }
	while (n < NB) {
		u32 p = call(exec, -198, BS, 0x00002, 0, 0);                            /* AllocMem MEMF_CHIP */
		if (!p) break;
		blk[n++] = p;
		if (p >= HIGH) { h = p; break; }
	}
	if (!h) {
		say("[dmahigh] no chip block above $400000 ("); hx(n, 4); say(" blocks, last $"); hx(n ? blk[n - 1] : 0, 8); say(")\n");
		errs = 1;
		goto out;
	}
	say("[dmahigh] chip block at $"); hx(h, 8); say(" after "); hx(n - 1, 4); say(" blocks below it\n");
	for (seed = 0x2545F491u, i = 0; i < 0x3000; i += 4) {                     /* A, B, C: a pattern */
		seed = seed * 1664525u + 1013904223u;
		*(volatile u32 *)(h + i) = seed ^ (seed >> 15);
	}
	call(gfx, -456, 0, 0, 0, 0);                                               /* OwnBlitter */
	for (k = 0; k < 3; k++) {
		const struct kase *c = &ks[k];
		u32 rows = 2u * c->w + (u32)c->mod, d = h + c->d, bad = 0, x, y, got[4], want[4];
		for (i = 0; i < 0x1000; i += 2) *(volatile u16 *)(d + i) = 0xDEAD;
		call(gfx, -228, 0, 0, 0, 0);                                           /* WaitBlit */
		REG(0x040) = c->con0; REG(0x042) = 0; REG(0x044) = c->fwm; REG(0x046) = c->lwm;
		REG(0x074) = 0xFFFF; REG(0x072) = 0; REG(0x070) = 0;
		REGL(0x050) = h + c->a; REGL(0x04C) = h + c->b; REGL(0x048) = h + c->c; REGL(0x054) = d;
		REG(0x064) = (u16)c->mod; REG(0x062) = (u16)c->mod; REG(0x060) = (u16)c->mod; REG(0x066) = (u16)c->mod;
		REG(0x058) = (u16)((c->h << 6) | (c->w & 63));
		call(gfx, -228, 0, 0, 0, 0);                                           /* WaitBlit */
		got[0] = REGL(0x050); got[1] = REGL(0x04C); got[2] = REGL(0x048); got[3] = REGL(0x054);
		end = (u32)c->h * rows;
		want[0] = (c->con0 & 0x800) ? h + c->a + end : h + c->a;
		want[1] = (c->con0 & 0x400) ? h + c->b + end : h + c->b;
		want[2] = (c->con0 & 0x200) ? h + c->c + end : h + c->c;
		want[3] = d + end;
		for (y = 0; y < c->h && !bad; y++)
			for (x = 0; x < c->w; x++) {
				u16 g = *(volatile u16 *)(d + y * rows + 2 * x), e = model(c, h, (int)y, (int)x);
				if (g != e) {
					say("[dmahigh] blit "); hx(k + 1, 1); say(" differs at $"); hx(d + y * rows + 2 * x, 8);
					say(": $"); hx(g, 4); say(" (model $"); hx(e, 4); say(")\n");
					bad = 1;
					break;
				}
			}
		for (y = 0; y < c->h && !bad && c->mod; y++)                           /* the modulo's gaps left alone */
			for (x = 2u * c->w; x < rows; x += 2)
				if (*(volatile u16 *)(d + y * rows + x) != 0xDEAD) { say("[dmahigh] blit "); hx(k + 1, 1); say(" wrote a modulo gap\n"); bad = 1; break; }
		if (!bad && *(volatile u16 *)(d + end) != 0xDEAD) { say("[dmahigh] blit "); hx(k + 1, 1); say(" wrote past D's end\n"); bad = 1; }
		for (i = 0; i < 4; i++)
			if (got[i] != want[i]) {
				say("[dmahigh] blit "); hx(k + 1, 1); say(" pointer "); hx(i, 1); say(" $"); hx(got[i], 8);
				say(" (model $"); hx(want[i], 8); say(")\n");
				bad = 1;
			}
		if (!bad) { say("[dmahigh] blit "); hx(k + 1, 1); say(" ok, D at $"); hx(d, 8); say(" to $"); hx(got[3], 8); say("\n"); }
		errs += bad;
	}
	call(gfx, -462, 0, 0, 0, 0);                                               /* DisownBlitter */
	{
		u8 *s = (u8 *)(h + 0x8000);
		for (i = 0; i < 3552; i++) s[i] = (u8)sin32[i & 31];
		REG(0x096) = 0x0001; REG(0x09A) = 0x0080; REG(0x09C) = 0x0080;
		REGL(0x0A0) = (u32)s; REG(0x0A4) = 3552 / 2; REG(0x0A6) = 111; REG(0x0A8) = 64;
		say("[dmahigh] sample at $"); hx((u32)s, 8); say(", 998.6 Hz for 1.00 s on channel 0\n");
		REG(0x096) = 0x8201;
		for (k = 0; k < 10; k++) {                                            /* the start, then 9 buffer ends */
			u32 t = 0;
			while (!(REG(0x01E) & 0x0080)) if (++t > 40000000) break;
			if (t > 40000000) { say("[dmahigh] timeout waiting for AUD0 in INTREQR\n"); errs++; break; }
			REG(0x09C) = 0x0080;
		}
		REG(0x096) = 0x0001; REG(0x0A8) = 0;
		say("[dmahigh] sample played, "); hx(k, 4); say(" interrupts\n");
	}
	{
		u32 hb = h + 0xA000, cnt = h + 0xA100, vbr, old, t;
		put16(hb, l4code, 14);
		*(volatile u32 *)(hb + 22) = cnt;
		*(volatile u32 *)cnt = 0;
		call(exec, -636, 0, 0, 0, 0);                                         /* CacheClearU */
		vbr = super(sv_vbr);
		old = *(volatile u32 *)(vbr + 0x70);
		*(volatile u32 *)(vbr + 0x70) = hb;
		REG(0x09A) = 0x8400;                                                   /* INTENA: AUD3 on */
		REG(0x09C) = 0x8400;                                                   /* INTREQ: AUD3 */
		for (t = 0; t < 2000000 && !*(volatile u32 *)cnt; t++) ;
		REG(0x09A) = 0x0400;
		*(volatile u32 *)(vbr + 0x70) = old;
		say("[dmahigh] level 4 handler at $"); hx(hb, 8); say(": entered "); hx(*(volatile u32 *)cnt, 4);
		say(" times, first word $"); hx(*(volatile u16 *)hb, 4);
		if (*(volatile u32 *)cnt && *(volatile u16 *)hb == 0x4EB9) say(", rewritten\n");
		else { say(", not rewritten\n"); errs++; }
	}
out:
	while (n) call(exec, -210, BS, 0, 0, blk[--n]);                         /* FreeMem */
	call(exec, -414, 0, 0, 0, (u32)gfx);                                       /* CloseLibrary */
	say("[dmahigh] done, errors "); hx(errs, 2); say("\n");
	return 0;
}
