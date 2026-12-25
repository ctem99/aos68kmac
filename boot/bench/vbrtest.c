/* vbrtest: the virtual VBR 0 of WHDLoad (cart/vbr.c vbr_movec), run as C:WHDLoad on a test volume (the
 * cartridge reroutes MOVEC VBR only in a task of that name). In supervisor mode through exec
 * Supervisor() (LVO -30): a write into page 0 above the vectors ($800), as WHDLoad clears the program's
 * memory, makes the cartridge reroute this program's MOVEC to and from VBR; MOVEC D0,VBR with 0, then
 * MOVEC VBR,D1 reads 0 while the CPU stays on the cartridge's table; a TRAP #0 with its handler written
 * at $80 and the supervisor stack at $600, in page 0 (WHDLoad's Kickstart emulation keeps its stack at
 * $400: a frame stacked into a write-protected page 0 halts the CPU); an A-line word with its handler written at $28
 * (the extension's Line-A dispatcher, cart/cart.S aline_hook, passes a word that is no site on to the program's
 * handler); MOVEC of the old value back.
 * Program records at the takeover (cart/vbr.c rec_take; docs/bootmenu.md "Program records"): the cells a record can
 * set (Display Updates, Paula, Chip Set, MOVE16: diag.h D_RENDER_DIV, D_PAULA_LEVEL, D_CHIPSET, D_MOVE16) read through
 * the diagnostic table before, during VBR 0 and after the return; before each read in supervisor mode the interrupts
 * are let in (IPL 0) until the VIA1 tick has come 8 times, so that the cartridge's tick also sees a VBR 0 it did not
 * reroute (run under another name than WHDLoad: the MOVEC is not rerouted, VBR is 0 for the CPU, and the trap and the
 * A-line word on page 0 are left out).
 * Save states (savestate/savestate.c, a module of the boot disk: from the image, not with -kernel;
 * docs/cartridge.md "Save states"): with SAVE on the command line,
 * during VBR 0 it writes 12 KB of fast RAM and a page of chip RAM it allocated before the takeover, then waits with
 * INTENA's master bit clear at IPL 0 for the left mouse button (CIA-A PRA bit 6), with D0-D7 $5A5A0000-$5A5A0007,
 * A0-A6 $A5A50000-$A5A50006 and FP0-FP7 257-264, so that a save state taken meanwhile holds those registers and a
 * memory dump taken while it waits equals the state's memory. Meanwhile it shows its first picture (pic: one lores
 * bitplane, a copper list with colour changes, sprite 0 whose colours the CPU wrote, AUD0's DMA playing a wave, CIA-B
 * timer A stopped with its latch set); after the button the second one, every part of it other than in the first
 * (the bitplane, the list and its place, the display window, the sprite, the colours, the wave's period and length,
 * the latch, the fast RAM and the page of chip RAM), until the button is pressed again: a state of the first wait
 * loaded there shows the first picture and waits in the first loop.
 * The beam (cart/vecs.c beam_n): with BEAM on the command line, during VBR 0 it shows the first
 * picture and does nothing but read the beam for BM_FRAMES frames, then once more while four channels play: which lines
 * it never read, and for how many frames at most it did not read one off the picture. Result on the debug console (RTGINFO[8]). Built by
 * "make vbrtest", position independent, one hunk. */
typedef unsigned int u32;
typedef unsigned short u16;
typedef unsigned char u8;
#include "../cart/diag.h"
#define RTGINFO ((volatile u32 *)0x00F7F100)
void say(const char *s) { if (RTGINFO[8]) ((void (*)(const char *))RTGINFO[8])(s); }
/* supervisor mode: a whole line at IPL 7: the cartridge's tick writes lines of its own (the heartbeat) into one that it
 * interrupts, and would not be found */
static void say7(const char *s)
{
	u16 sr;
	__asm__ volatile("move.w %%sr, %0\n\tori.w #0x0700, %%sr" : "=d"(sr) :: "memory", "cc");
	say(s);
	__asm__ volatile("move.w %0, %%sr" :: "d"(sr) : "memory", "cc");
}
/* user mode: the same, through exec Supervisor() */
void sayu(const char *s);
__asm__(
"	.globl	sayu\n"
"sayu:\n"
"	move.l	4(%sp), %d0\n"
"	movem.l	%d2-%d7/%a2-%a6, -(%sp)\n"
"	move.l	%d0, %d2\n"
"	move.l	4.w, %a6\n"
"	lea	1f(%pc), %a5\n"
"	jsr	-30(%a6)\n"
"	movem.l	(%sp)+, %d2-%d7/%a2-%a6\n"
"	rts\n"
"1:	ori.w	#0x0700, %sr\n"
"	move.l	%d2, -(%sp)\n"
"	bsr	say\n"
"	addq.l	#4, %sp\n"
"	rte\n");

static const struct dx_ent *cell(u32 id)                 /* the diagnostic table's entry of a cell, or 0 */
{
	const struct dx_tab *t = (const struct dx_tab *)RTGINFO[DX_SLOT];
	u32 p, i;
	if (!t || t->magic != DX_MAGIC) return 0;
	for (p = 0; p < t->nparts && p < 8; p++)
		for (i = 0; i < t->part[p].n; i++) if (t->part[p].ent[i].id == id) return &t->part[p].ent[i];
	return 0;
}
static u32 value(u32 id)
{
	const struct dx_ent *e = cell(id);
	if (!e) return 0xFFFFFFFF;
	return e->size == 1 ? *(volatile u8 *)e->addr : e->size == 2 ? *(volatile u16 *)e->addr : *(volatile u32 *)e->addr;
}
static const u16 rec_ids[4] = { D_RENDER_DIV, D_PAULA_LEVEL, D_CHIPSET, D_MOVE16 };
u32 rec_cells[3][4] = { { 1 } };                         /* before, during VBR 0, after the return (.data: in the hunk) */
extern u32 sv_v[5];
#define CUST(o) (*(volatile u16 *)(0xDFF000 + (o)))
/* supervisor mode, from vtest: IPL 0 until 8 VIA1 ticks have gone by (at most 2^24 loops), IPL 7 again, the cells into
 * rec_cells[k] */
void rec_read(u32 k)
{
	u32 t0 = value(D_TICKS), n = 0, i;
	/* SAVE, during VBR 0: the system's interrupts off: the baseline is copied at a tick in here, and a
	 * list of the system's they changed after it (timer.device's requests) would count as the program's, so that a load
	 * into another run put it over that run's */
	int off = k == 1 && sv_v[0] == 1 && (CUST(0x01C) & 0x4000);
	if (off) CUST(0x09A) = 0x4000;
	__asm__ volatile("move.w #0x2000, %%sr" ::: "memory");
	while (value(D_TICKS) - t0 < 8 && ++n < 0x1000000) ;
	__asm__ volatile("ori.w #0x0700, %%sr" ::: "memory");
	if (off) CUST(0x09A) = 0xC000;
	for (i = 0; i < 4; i++) rec_cells[k][i] = value(rec_ids[i]);
}

/* the save test (SAVE): [0] 1 to run it (2: the beam test, BEAM), [1] the fast RAM buffer, [2] the chip RAM page,
 * [3] the pictures' chip RAM, [4] graphics' start-up copper list (.data: in the hunk) */
#define SV_FAST 12288
#define SV_CHIP 4096
#define SV_PIC  20480
u32 sv_v[5] = { ~0u };
#define CUSTL(o) (*(volatile u32 *)(0xDFF000 + (o)))
#define CIAB(r) (*(volatile u8 *)(0xBFD000 + ((r) << 8)))
static u16 *mv(u16 *c, u32 reg, u32 val) { *c++ = (u16)reg; *c++ = (u16)val; return c; }
static u16 *mvl(u16 *c, u32 reg, u32 val) { c = mv(c, reg, val >> 16); return mv(c, reg + 2, val & 0xFFFF); }
/* picture k (0, 1) into the chip RAM at sv_v[3] (the bitplane at 0, 320 x 200; the copper list at 8192 or 9216, the
 * sprite at 10240, an empty one at 10496, the wave at 10752) and on the screen */
static void pic(u32 k)
{
	u32 m = sv_v[3], i, *pl = (u32 *)m;
	u16 *c = (u16 *)(m + 8192 + 1024 * k), *s = (u16 *)(m + 10240), *w = (u16 *)(m + 10752);
	for (i = 0; i < 2000; i++) pl[i] = k ? (i / 10 + i) & 8 ? 0xFF00FF00 : 0x0F0F3333 : (i / 80) & 1 ? 0xFFFF0000 : 0x00FFAA55;
	for (i = 0; i < 128; i++) w[i] = (u16)(k ? (i & 8 ? 0x1818 : 0xE8E8) : (i & 32 ? 0x1010 : 0xF0F0));
	s[0] = (u16)(k ? 0x9098 : 0x5060); s[1] = (u16)((k ? 0xA0 : 0x60) << 8);       /* SPR0POS, SPR0CTL: 16 lines */
	for (i = 0; i < 16; i++) { s[2 + 2 * i] = (u16)(0xFFFF >> (k ? 15 - i : i)); s[3 + 2 * i] = (u16)(0xF00F << k); }
	s[34] = s[35] = 0;
	*(u32 *)(m + 10496) = 0;
	{
		u16 *b = c;
		c = mv(c, 0x08E, 0x2C81); c = mv(c, 0x090, k ? 0xD4A1 : sv_v[0] == 2 ? 0xC0C1 : 0xF4C1);   /* DIWSTRT, DIWSTOP */
		c = mv(c, 0x092, 0x0038); c = mv(c, 0x094, 0x00D0);                         /* DDFSTRT, DDFSTOP */
		c = mv(c, 0x100, 0x1200); c = mv(c, 0x102, 0); c = mv(c, 0x104, 0x0024); c = mv(c, 0x108, 0);
		c = mvl(c, 0x0E0, m);
		c = mvl(c, 0x120, (u32)s);
		for (i = 1; i < 8; i++) c = mvl(c, 0x120 + 4 * i, m + 10496);
		c = mv(c, 0x180, k ? 0x0520 : 0x0025); c = mv(c, 0x182, k ? 0x0FF0 : 0x0FFF);
		*c++ = (u16)(k ? 0x6001 : 0x9001); *c++ = 0xFFFE;
		c = mv(c, 0x180, k ? 0x0252 : 0x0707);
		*c++ = 0xFFFF; *c++ = 0xFFFE;
		CUST(0x096) = 0x03A1;                                                      /* off: copper, bitplanes, sprites, AUD0 */
		CUSTL(0x080) = (u32)b; CUST(0x088) = 0;
	}
	CUST(0x1A2) = k ? 0x00F0 : 0x0F00; CUST(0x1A4) = k ? 0x0F0F : 0x0FA0; CUST(0x1A6) = k ? 0x0888 : 0x0AFA;   /* COLOR17-19 */
	CUSTL(0x0A0) = (u32)w; CUST(0x0A4) = k ? 64 : 128; CUST(0x0A6) = k ? 300 : 800; CUST(0x0A8) = k ? 5 : 9;
	CIAB(4) = k ? 0x21 : 0x34; CIAB(5) = k ? 0x43 : 0x12;                           /* TALO, TAHI: stopped, the latch */
	CUST(0x096) = 0x83A1;
}
void swait(void);
extern const char swait_loop[], swait_end[];
/* the second wait: INTENA's master bit clear, IPL 0, the left button released, then pressed */
static void bwait(void)
{
	u16 ie = CUST(0x01C);
	CUST(0x09A) = 0x4000;
	__asm__ volatile("move.w #0x2000, %%sr" ::: "memory");
	while (!(*(volatile u8 *)0xBFE001 & 0x40)) ;
	say7("[vbrtest] save test: the second picture, waiting for the left mouse button\n");
	while (*(volatile u8 *)0xBFE001 & 0x40) ;
	say7("[vbrtest] save test: the second button\n");
	while (!(*(volatile u8 *)0xBFE001 & 0x40)) ;             /* released: the next run would take it for its own */
	__asm__ volatile("ori.w #0x0700, %%sr" ::: "memory");
	if (ie & 0x4000) CUST(0x09A) = 0xC000;
}
static void hexs(char *p, u32 v) { u32 n; for (n = 0; n < 8; n++) p[n] = "0123456789ABCDEF"[(v >> (28 - 4 * n)) & 15]; }
/* the beam test (BEAM), supervisor mode during VBR 0 with picture 0 shown: BM_FRAMES frames of nothing but VPOSR and
 * VHPOSR read as one long word, INTENA's master bit clear, IPL 0: each line of the frame has to be read in one of them,
 * those off the picture (BM_OFF) again within a few frames. What hides lines comes at the same ones in each frame: the
 * picture's drawing, and (sound: four channels play) the filling of the sound chip, which qemu's audio timer of 10 ms asks
 * for twice a frame. A program that waits for one of those lines would wait for ever, as Lemmings' loader does, or give up,
 * as Worms does after 30,000 reads (cart/vecs.c beam_n, cart/devices/audio.c macaudio_tick) */
#define BM_OFF(l) ((l) < 40 || (l) >= 220)   /* the beam test's picture ends at line 192, as Worms' does: its drawing is over by then */
#define BM_FRAMES (sound ? 480 : 80)   /* with sound: the filling, 0.3 lines later in each frame, comes over all of them */
#define BM_FIRST  10      /* frames before those: the picture new, its first redraws of other lengths */
static u16 bm_last[512], bm_gap[512];     /* the frame a line was last read in; the most frames from one read to the next */
static void btest(int sound)
{
	static char m[] = "[vbrtest] beam test, sound $........: $........ lines, $........ never read, the first $........, in $........ frames; off the picture at most $........ frames between two reads, line $........\n";
	u16 ie = CUST(0x01C);
	u32 i, l, last = 0, n = 0, top = 0, miss = 0, first = 0, k = 0, gap = 0, at = 0;
	volatile u32 *pl = (volatile u32 *)sv_v[3];
	CUST(0x09A) = 0x4000;
	if (sound) {
		for (i = 0x0A0; i < 0x0E0; i += 0x10) { CUSTL(i) = sv_v[3]; CUST(i + 4) = 1; CUST(i + 6) = 124; CUST(i + 8) = 1; }
		CUST(0x096) = 0x820F;
	}
	__asm__ volatile("move.w #0x2000, %%sr" ::: "memory");
	while (n < BM_FIRST + BM_FRAMES) {
		l = (CUSTL(0x004) >> 8) & 0x1FF;
		if (l < last && ++n == BM_FIRST) for (i = 0; i < 512; i++) bm_last[i] = BM_FIRST - 1, bm_gap[i] = 0;
		if ((u16)(n - bm_last[l]) > bm_gap[l]) bm_gap[l] = (u16)(n - bm_last[l]);
		bm_last[l] = (u16)n;
		pl[k] = n; if ((k += 10) == 200) k = 0;                  /* 20 rows with another long word in each frame: drawn again */
		last = l;
	}
	__asm__ volatile("ori.w #0x0700, %%sr" ::: "memory");
	if (sound) CUST(0x096) = 0x000F;
	if (ie & 0x4000) CUST(0x09A) = 0xC000;
	for (i = 0; i < 512; i++) if (bm_gap[i]) top = i;
	for (i = top + 1; i-- > 0;) {
		if (!bm_gap[i]) { miss++; first = i; }
		if ((u16)(n - bm_last[i]) > bm_gap[i]) bm_gap[i] = (u16)(n - bm_last[i]);
		if (BM_OFF(i) && bm_gap[i] > gap) { gap = bm_gap[i]; at = i; }
	}
	hexs(m + 28, (u32)sound); hexs(m + 39, top + 1); hexs(m + 56, miss); hexs(m + 88, first); hexs(m + 102, BM_FRAMES);
	hexs(m + 144, gap); hexs(m + 185, at);
	say(m);
}
/* supervisor mode, from vtest during VBR 0: the buffers written, then swait */
void stest(void)
{
	static char m[] = "[vbrtest] save test: fast $........-$........, chip $........-$........, loop $........-$........, waiting for the left mouse button\n";
	u32 i, *f = (u32 *)sv_v[1], *c = (u32 *)sv_v[2];
	if (sv_v[0] == 2 && sv_v[3]) {
		u16 dm = CUST(0x002) & 0x03A1;
		pic(0);
		btest(0); btest(1);
		CUST(0x096) = 0x03A1; CUST(0x09C) = 0x0080; CUST(0x0A8) = 0;
		CUSTL(0x080) = sv_v[4]; CUST(0x088) = 0;
		CUST(0x096) = (u16)(0x8000 | dm);
		return;
	}
	if (sv_v[0] != 1 || !f || !c || !sv_v[3]) return;
	{	/* the baseline is copied at the first tick in here (savestate/savestate.c sv_first): a frame at IPL 0 before the writes */
		u16 ie = CUST(0x01C);
		CUST(0x09A) = 0x4000;
		__asm__ volatile("move.w #0x2000, %%sr" ::: "memory");
		for (i = 0; i < 2; i++) { while (CUST(0x006) >> 8 != 0x40) ; while (CUST(0x006) >> 8 == 0x40) ; }
		__asm__ volatile("ori.w #0x0700, %%sr" ::: "memory");
		if (ie & 0x4000) CUST(0x09A) = 0xC000;
	}
	for (i = 0; i < SV_FAST / 4; i++) f[i] = 0x5AF00000u + i;
	for (i = 0; i < SV_CHIP / 4; i++) c[i] = 0xC5C00000u + i;
	hexs(m + 27, (u32)f); hexs(m + 37, (u32)f + SV_FAST); hexs(m + 53, (u32)c); hexs(m + 63, (u32)c + SV_CHIP);
	hexs(m + 79, (u32)swait_loop); hexs(m + 89, (u32)swait_end);
	say(m);
	{
		u16 dm = CUST(0x002) & 0x03A1;
		u8 cra = CIAB(14);
		CIAB(14) = 0;
		pic(0);
		swait();
		say("[vbrtest] save test: the button\n");
		for (i = 0; i < SV_FAST / 4; i++) f[i] = 0xB0000000u + 3 * i;
		for (i = 0; i < SV_CHIP / 4; i++) c[i] = 0xBC000000u + 5 * i;
		pic(1);
		bwait();
		CUST(0x096) = 0x03A1; CUST(0x09C) = 0x0080; CUST(0x0A8) = 0;
		CIAB(4) = 0xFF; CIAB(5) = 0xFF; CIAB(14) = cra;
		CUSTL(0x080) = sv_v[4]; CUST(0x088) = 0;
		CUST(0x096) = (u16)(0x8000 | dm);
	}
}
__asm__(
"	.globl	swait, swait_loop, swait_end\n"
"swait:\n"
"	movem.l	%d2-%d7/%a2-%a6, -(%sp)\n"
"	fmovem.x	%fp2-%fp7, -(%sp)\n"
"	move.w	0xdff01c, -(%sp)\n"
"	move.w	%sr, -(%sp)\n"
"	move.w	#0x4000, 0xdff09a\n"
"	fmove.l	#257, %fp0\n"
"	fmove.l	#258, %fp1\n"
"	fmove.l	#259, %fp2\n"
"	fmove.l	#260, %fp3\n"
"	fmove.l	#261, %fp4\n"
"	fmove.l	#262, %fp5\n"
"	fmove.l	#263, %fp6\n"
"	fmove.l	#264, %fp7\n"
"	move.l	#0x5A5A0000, %d0\n"
"	move.l	#0x5A5A0001, %d1\n"
"	move.l	#0x5A5A0002, %d2\n"
"	move.l	#0x5A5A0003, %d3\n"
"	move.l	#0x5A5A0004, %d4\n"
"	move.l	#0x5A5A0005, %d5\n"
"	move.l	#0x5A5A0006, %d6\n"
"	move.l	#0x5A5A0007, %d7\n"
"	move.l	#0xA5A50000, %a0\n"
"	move.l	#0xA5A50001, %a1\n"
"	move.l	#0xA5A50002, %a2\n"
"	move.l	#0xA5A50003, %a3\n"
"	move.l	#0xA5A50004, %a4\n"
"	move.l	#0xA5A50005, %a5\n"
"	move.l	#0xA5A50006, %a6\n"
"	move.w	#0x2000, %sr\n"
"swait_loop:\n"
"	btst	#6, 0xbfe001\n"
"	bne.s	swait_loop\n"
"swait_end:\n"
"	move.w	(%sp)+, %sr\n"
"	move.w	(%sp)+, %d0\n"
"	btst	#14, %d0\n"
"	beq.s	1f\n"
"	move.w	#0xc000, 0xdff09a\n"
"1:	fmovem.x	(%sp)+, %fp2-%fp7\n"
"	movem.l	(%sp)+, %d2-%d7/%a2-%a6\n"
"	rts\n");

u32 vtest(void);                        /* bit 0: VBR read 0 after MOVEC 0, bit 1: the trap taken, bit 2: the MOVEC rerouted,
                                         * bit 3: the A-line handler at $28 reached */
__asm__(
"	.globl	vtest\n"
"vtest:\n"
"	movem.l	%d2-%d6/%a2-%a6, -(%sp)\n"
"	move.l	4.w, %a6\n"
"	lea	1f(%pc), %a5\n"
"	jsr	-30(%a6)\n"
"	movem.l	(%sp)+, %d2-%d6/%a2-%a6\n"
"	rts\n"
"1:	move.w	%sr, %d6\n"
"	ori.w	#0x0700, %sr\n"
"	clr.l	0x800.w\n"
"	movec	%vbr, %d2\n"
"	moveq	#0, %d0\n"
"4:	movec	%d0, %vbr\n"
"	moveq	#-1, %d1\n"
"	movec	%vbr, %d1\n"
"	moveq	#0, %d4\n"
"	tst.l	%d1\n"
"	bne.s	6f\n"
"	moveq	#1, %d4\n"
"6:	moveq	#0, %d3\n"
"	pea	1.w\n"
"	bsr	rec_read\n"
"	addq.l	#4, %sp\n"
"	bsr	stest\n"
"	move.w	4b+2(%pc), %d0\n"
"	and.w	#0x0FFF, %d0\n"
"	cmp.w	#0x0FFF, %d0\n"
"	bne.s	8f\n"
"2:	move.l	0x80.w, %d5\n"
"	lea	3f(%pc), %a0\n"
"	move.l	%a0, 0x80.w\n"
"	move.l	%sp, %a3\n"
"	lea	0x600.w, %sp\n"
"	moveq	#0, %d3\n"
"	trap	#0\n"
"	move.l	%a3, %sp\n"
"	move.l	%d5, 0x80.w\n"
"	move.l	0x28.w, %a2\n"
"	lea	7f(%pc), %a0\n"
"	move.l	%a0, 0x28.w\n"
"	.short	0xA123\n"
"	move.l	%a2, 0x28.w\n"
"8:	movec	%d2, %vbr\n"
"	pea	2.w\n"
"	bsr	rec_read\n"
"	addq.l	#4, %sp\n"
"	or.l	%d3, %d4\n"
"	move.w	4b+2(%pc), %d0\n"
"	and.w	#0x0FFF, %d0\n"
"	cmp.w	#0x0FFF, %d0\n"
"	bne.s	5f\n"
"	addq.l	#4, %d4\n"
"5:\n"
"	move.l	%d4, %d0\n"
"	move.w	%d6, %sr\n"
"	rte\n"
"3:	moveq	#2, %d3\n"
"	rte\n"
"7:	addq.l	#8, %d4\n"
"	addq.l	#2, 2(%sp)\n"
"	rte\n");

/* exec AllocMem (LVO -198) and FreeMem (-210): CAPE includes/AllSyms.i 2086, 2127 */
static u32 alloc_mem(u32 size, u32 req)
{
	register u32 d0 __asm__("d0") = size;
	register u32 d1 __asm__("d1") = req;
	register u32 a6 __asm__("a6") = *(volatile u32 *)4;
	__asm__ volatile("jsr -198(%%a6)" : "+d"(d0), "+d"(d1) : "a"(a6) : "a0", "a1", "memory", "cc");
	return d0;
}
static void free_mem(u32 p, u32 size)
{
	register u32 d0 __asm__("d0") = size;
	register u32 a1 __asm__("a1") = p;
	register u32 a6 __asm__("a6") = *(volatile u32 *)4;
	if (p) __asm__ volatile("jsr -210(%%a6)" : "+d"(d0), "+a"(a1) : "a"(a6) : "d1", "a0", "memory", "cc");
}
/* gb_copinit of graphics.library in ExecBase LibList (graphics/gfxbase.h: after the Library, 34 bytes, and gb_ActiView;
 * exec FindName, LVO -276) */
static u32 copinit(void)
{
	register u32 d0 __asm__("d0");
	register u32 a0 __asm__("a0") = *(volatile u32 *)4 + 378;
	register const char *a1 __asm__("a1") = "graphics.library";
	register u32 a6 __asm__("a6") = *(volatile u32 *)4;
	__asm__ volatile("jsr -276(%%a6)" : "=d"(d0), "+a"(a0), "+a"(a1) : "a"(a6) : "d1", "memory", "cc");
	return d0 ? *(volatile u32 *)(d0 + 38) : 0;
}
/* offset 0: the load file's entry (mkhunk.py); a0 the command line, d0 its length (dos RunCommand) */
__asm__(
"	.section .text.entry, \"ax\"\n"
"	.globl	_start\n"
"_start:\n"
"	move.l	%d0, -(%sp)\n"
"	move.l	%a0, -(%sp)\n"
"	bsr	vmain\n"
"	addq.l	#8, %sp\n"
"	rts\n"
"	.text\n");
int vmain(const char *args, u32 len)
{
	static char msg[] = "[vbrtest] VBR read 0: ?, trap on a page-0 stack: ?, MOVEC rerouted: ?, A-line word to the handler at $28: ?\n";
	u32 r;
	char *p;
	static char cl[] = "[vbrtest] cells before ........ ........ ........ ........, during ........ ........ ........ ........, after ........ ........ ........ ........\n";
	u32 i, k, n;
	say("[vbrtest] start\n");
	sv_v[0] = len >= 4 && (args[0] | 0x20) == 's' && (args[1] | 0x20) == 'a' && (args[2] | 0x20) == 'v' && (args[3] | 0x20) == 'e';
	if (len >= 4 && (args[0] | 0x20) == 'b' && (args[1] | 0x20) == 'e' && (args[2] | 0x20) == 'a' && (args[3] | 0x20) == 'm') sv_v[0] = 2;
	if (sv_v[0]) { sv_v[1] = alloc_mem(SV_FAST, 0x10004); sv_v[2] = alloc_mem(SV_CHIP, 0x10002);   /* MEMF_CLEAR, FAST / CHIP */
	                sv_v[3] = alloc_mem(SV_PIC, 0x10002); sv_v[4] = copinit(); }
	for (i = 0; i < 4; i++) rec_cells[0][i] = value(rec_ids[i]);
	r = vtest();
	if (sv_v[0]) { free_mem(sv_v[1], SV_FAST); free_mem(sv_v[2], SV_CHIP); free_mem(sv_v[3], SV_PIC); }
	for (p = msg; *p; p++) if (*p == '?') { *p = (r & 1) ? 'y' : 'n'; r >>= 1; }
	sayu(msg);
	for (p = cl, k = 0; k < 3; k++)
		for (i = 0; i < 4; i++) {
			while (*p != '.') p++;
			for (n = 0; n < 8; n++) *p++ = "0123456789ABCDEF"[(rec_cells[k][i] >> (28 - 4 * n)) & 15];
		}
	sayu(cl);
	return 0;
}
