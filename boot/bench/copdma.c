/* copdma: copper moves to the blitter and to Paula's audio registers (cart/vecs.c ci_apply; HRM hard_2 "Control
 * Register", hard_c COPCON). After 5 s (the Workbench up), OwnBlitter, LoadView(NULL), Forbid, COPER, VERTB, BLIT and
 * AUD0 off in INTENA (polled), the copper and blitter DMA on. Phases:
 *   off     COPCON 0: a copper list that waits for line 64 ($40), sets up the blitter (BLTCON0/1, masks, A and D
 *           pointers, modulos) and starts a copy of 16 words x 8 rows from a source to a buffer with BLTSIZE, then
 *           waits for line 192 ($C0) and clears the buffer with a D-only blit (minterm 0), then MOVE $8010 to INTREQ
 *   on      the same with COPCON CDANG (bit 1) set
 *   big     COPCON CDANG set, the two blits started by BLTSIZV and BLTSIZH (ECS Agnus)
 * Each runs 100 new frames, counted from the first frame that starts with the list (COPJMP1 restarts the copper at
 * once, and a WAIT for a line the beam has passed holds no longer: [HRM] hard_2 "Jump Strobe Address" 369-378, 230,
 * so the blits of the frame the list is set in can come at any line), and samples the beam (VPOSR/VHPOSR, a read that traps and carries out the copper's moves
 * up to the line: vecs.c beam_live) around a read of the buffer's first word; prints "[copdma] <phase>: set at line
 * 64 S times, elsewhere T; cleared at line 192 C times, elsewhere D; across frames X; copies wrong W" (set: the word
 * became the source's between two samples whose lines span 64 in one frame; cleared: became 0 spanning 192; across:
 * a new frame between the samples; wrong: at a change, the whole buffer not the source's copy or not all 0).
 *   audio   COPCON 0, a list that waits for line 64 and moves AUD0LCH/L (a 512-byte sawtooth in chip RAM), AUD0LEN
 *           256, AUD0PER 400, AUD0VOL 64 and $8201 to DMACON (AUD0 DMA on); the CPU set those cells to other values
 *           and the channel's DMA off first. After 3 new frames prints "[copdma] audio: LC $L of $S, LEN N, PER P,
 *           VOL V, DMACONR $D; channel 0 mode M, period R, volume U, at $A to $E; buffer ends B in 30 frames" (the
 *           cells as the port holds them; Paula's channel 0 from the cartridge's diagnostic table, cart/paula.c
 *           struct pch: mode 1 is DMA, A the next byte, E the end of the buffer it latched; B: AUD0 interrupts
 *           polled over the next 30 new frames, at 3546895 / 400 / 512 = 17.3 a second about 10).
 *   changed AUD0's DMA off, a list that moves AUD0VOL twice at the frame's start and at line 200 AUD0LEN 256 and AUD0PER
 *           400; the second move is made a NOP (register $1FE) or a move again by the CPU after it was carried out, in
 *           turn, in 100 frames, so that the renderer reads the list again within the frame, a move shorter or longer:
 *           "[copdma] changed: AUD0LEN n, AUD0PER n of 100", the frames after whose line 210 the cell held the
 *           list's value, both cells set to others before by the CPU (cart/vecs.c ci_go).
 * Then the copper list, COPCON, DMACON, INTENA as found, Permit, the old View, DisownBlitter, "[copdma] done".
 * tests/run.py test copdma runs it on OCS, ECS and AGA (qemu -append chipset=...) and checks the figures. Built by
 * "make copdma", one hunk. */
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
#include "../cart/diag.h"

#define CUST(o) (*(volatile u16 *)(0xDFF000 + (o)))
#define CUSTL(o) (*(volatile u32 *)(0xDFF000 + (o)))
#define RTGINFO ((volatile u32 *)0x00F7F100)
static void say(const char *s) { if (RTGINFO[8]) ((void (*)(const char *))RTGINFO[8])(s); }

/* Library calls: a6 saved and loaded inside the asm (bench/beamtest.c: GCC 16.2 used a bound a6 as a frame pointer) */
static __attribute__((noinline)) u32 lib(void *base, int lvo, u32 d0v, u32 d1v, void *a0v, void *a1v)
{
	register u32 d0 __asm__("d0") = d0v;
	register u32 d1 __asm__("d1") = d1v;
	register void *a0 __asm__("a0") = a0v;
	register void *a1 __asm__("a1") = a1v;
	__asm__ volatile("move.l %%a6,-(%%sp)\n\tmove.l %[b],%%a6\n\tjsr (%%a6,%[o].l)\n\tmove.l (%%sp)+,%%a6"
	                 : "+d"(d0), "+d"(d1), "+a"(a0), "+a"(a1) : [b] "r"(base), [o] "d"(lvo) : "memory", "cc");
	return d0;
}
/* exec, graphics and dos LVOs: the 3.1 fd files (v40/fd exec_lib.fd, graphics_lib.fd, dos_lib.fd) */
#define open_lib(e, n, v)    ((void *)lib(e, -552, v, 0, 0, (void *)(n)))
#define close_lib(e, l)      lib(e, -414, 0, 0, 0, l)
#define alloc_mem(e, n, f)   ((void *)lib(e, -198, n, f, 0, 0))
#define free_mem(e, p, n)    lib(e, -210, n, 0, 0, p)
#define exec_call(e, lvo)    lib(e, lvo, 0, 0, 0, 0)            /* Forbid -132, Permit -138 */
#define load_view(g, v)      lib(g, -222, 0, 0, 0, v)
#define wait_tof(g)          lib(g, -270, 0, 0, 0, 0)
#define gfx_call(g, lvo)     lib(g, lvo, 0, 0, 0, 0)            /* WaitBlit -228, OwnBlitter -456, DisownBlitter -462 */
#define dos_delay(d, t)      lib(d, -198, 0, t, 0, 0)

static __attribute__((noinline)) char *dec(char *p, u32 v)
{
	char t[12];
	int n = 0;
	do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
	while (n) *p++ = t[--n];
	return p;
}
static __attribute__((noinline)) char *str(char *p, const char *s) { while (*s) *p++ = *s++; return p; }
static __attribute__((noinline)) char *hex(char *p, u32 v, int n)
{
	int i;
	for (i = (n - 1) * 4; i >= 0; i -= 4) *p++ = "0123456789ABCDEF"[(v >> i) & 15];
	return p;
}

/* the beam's line: V10-V8 from VPOSR, V7-V0 from VHPOSR (one long read, which traps: vecs.c beam_live) */
static u32 vline(void) { u32 l = CUSTL(0x004); return ((l >> 16) & 7) << 8 | ((l >> 8) & 0xFF); }
static void new_frames(u32 n)
{
	u32 z = vline(), v;
	while (n) { v = vline(); if (v < z) n--; z = v; }
}

#define BW 16                                             /* the blit: words a row, rows */
#define BH 8
#define L_SET 64
#define L_CLR 192
static u16 *src, *smp, *cop;
static volatile u16 *dst;                                /* written by the blits the copper starts */

static u16 *mv(u16 *c, u16 reg, u16 val) { *c++ = reg; *c++ = val; return c; }
static u16 *mvl(u16 *c, u16 reg, u32 val) { c = mv(c, reg, (u16)(val >> 16)); return mv(c, (u16)(reg + 2), (u16)val); }
static u16 *wait_line(u16 *c, u32 line) { *c++ = (u16)((line & 0xFF) << 8 | 1); *c++ = 0xFFFE; return c; }
static u16 *blit_size(u16 *c, int big)
{
	if (big) { c = mv(c, 0x05C, BH); return mv(c, 0x05E, BW); }      /* BLTSIZV, BLTSIZH (starts) */
	return mv(c, 0x058, (u16)(BH << 6 | BW));                          /* BLTSIZE */
}

static void blit_phase(const char *name, u16 copcon, int big)
{
	u16 *c = cop, x, last = 0;
	u32 sa, sv, za, zv, n = 0, set_in = 0, set_out = 0, clr_in = 0, clr_out = 0, across = 0, wrong = 0, i;
	char b[200], *p;
	c = wait_line(c, L_SET);
	c = mv(c, 0x040, 0x09F0); c = mv(c, 0x042, 0x0000);                /* A -> D */
	c = mv(c, 0x044, 0xFFFF); c = mv(c, 0x046, 0xFFFF);
	c = mvl(c, 0x050, (u32)src); c = mvl(c, 0x054, (u32)dst);
	c = mv(c, 0x064, 0); c = mv(c, 0x066, 0);
	c = blit_size(c, big);
	c = wait_line(c, L_CLR);
	c = mv(c, 0x040, 0x0100); c = mv(c, 0x042, 0x0000);                /* D only, minterm 0 */
	c = mvl(c, 0x054, (u32)dst); c = mv(c, 0x066, 0);
	c = blit_size(c, big);
	c = mv(c, 0x09C, 0x8010);                                          /* COPER */
	*c++ = 0xFFFF; *c++ = 0xFFFE;
	for (i = 0; i < BW * BH; i++) dst[i] = 0;
	CUST(0x02E) = copcon;
	CUSTL(0x080) = (u32)cop; CUST(0x088) = 0;
	new_frames(1);                                                     /* a frame from its start */
	last = dst[0];
	za = zv = vline();
	while (n < 100) {
		sa = vline(); x = dst[0]; sv = vline();
		n += (sa < zv) + (sv < sa);                                    /* new frames */
		if (x != last) {
			/* carried out after the word's read in the sample before (the copper's moves up to za were done then)
			 * and before this one's (by sv: a tick between sa and the read can pass the line); in one frame when
			 * the four lines do not go back */
			u32 L = x ? L_SET : L_CLR, ok = 1;
			for (i = 0; i < BW * BH; i++) if (dst[i] != (x ? src[i] : 0)) ok = 0;
			if (!ok) wrong++;
			if (!(za <= zv && zv <= sa && sa <= sv)) across++;
			else if (za < L && L <= sv) { if (x) set_in++; else clr_in++; }
			else if (x) set_out++;
			else clr_out++;
			last = x;
		}
		za = sa; zv = sv;
	}
	p = str(b, "[copdma] "); p = str(p, name); p = str(p, ": set at line 64 "); p = dec(p, set_in);
	p = str(p, " times, elsewhere "); p = dec(p, set_out); p = str(p, "; cleared at line 192 "); p = dec(p, clr_in);
	p = str(p, " times, elsewhere "); p = dec(p, clr_out); p = str(p, "; across frames "); p = dec(p, across);
	p = str(p, "; copies wrong "); p = dec(p, wrong); p = str(p, "\n"); *p = 0;
	say(b);
}

/* a cell of the cartridge's diagnostic table (cart/diag.h; bench/paulaser.c dx_val): value i of id, 0 if none */
static u32 dx_val(int id, int i)
{
	const struct dx_tab *t = (const struct dx_tab *)RTGINFO[DX_SLOT];
	u32 p, k;
	if (!t || t->magic != DX_MAGIC) return 0;
	for (p = 0; p < t->nparts && p < 8; p++)
		for (k = 0; k < t->part[p].n; k++) {
			const struct dx_ent *e = &t->part[p].ent[k];
			u32 a;
			if (e->id != id || i >= e->count) continue;
			a = e->addr + (u32)i * e->stride;
			return e->size == 1 ? *(volatile u8 *)a : e->size == 2 ? *(volatile u16 *)a : *(volatile u32 *)a;
		}
	return 0;
}

static void audio_phase(void)
{
	u16 *c = cop;
	u32 lc, len, per, vol, dm, n = 0, z, v, fr = 0, i;
	char b[300], *p;
	for (i = 0; i < 256; i++) smp[i] = (u16)(((i * 2) & 0xFF) << 8 | ((i * 2 + 1) & 0xFF));
	CUST(0x096) = 0x0001;                                              /* AUD0 DMA off */
	CUST(0x0A8) = 0; CUST(0x0A6) = 0x1000; CUSTL(0x0A0) = 0; CUST(0x0A4) = 1;
	c = wait_line(c, L_SET);
	c = mvl(c, 0x0A0, (u32)smp); c = mv(c, 0x0A4, 256); c = mv(c, 0x0A6, 400); c = mv(c, 0x0A8, 64);
	c = mv(c, 0x096, 0x8201);                                          /* DMAEN, AUD0EN */
	*c++ = 0xFFFF; *c++ = 0xFFFE;
	CUST(0x02E) = 0;
	CUSTL(0x080) = (u32)cop; CUST(0x088) = 0;
	new_frames(3);
	lc = CUSTL(0x0A0); len = CUST(0x0A4); per = CUST(0x0A6); vol = CUST(0x0A8); dm = CUST(0x002);
	p = str(b, "[copdma] audio: LC $"); p = hex(p, lc, 8); p = str(p, " of $"); p = hex(p, (u32)smp, 8);
	p = str(p, ", LEN "); p = dec(p, len); p = str(p, ", PER "); p = dec(p, per); p = str(p, ", VOL "); p = dec(p, vol);
	p = str(p, ", DMACONR $"); p = hex(p, dm, 4);
	/* Paula's channel 0 as cart/paula.c holds it */
	p = str(p, "; channel 0 mode "); p = dec(p, dx_val(D_P_MODE, 0)); p = str(p, ", period "); p = dec(p, dx_val(D_P_PER, 0));
	p = str(p, ", volume "); p = dec(p, dx_val(D_P_VOL, 0)); p = str(p, ", at $"); p = hex(p, dx_val(D_P_POS, 0), 8);
	p = str(p, " to $"); p = hex(p, dx_val(D_P_END, 0), 8);
	CUST(0x09C) = 0x0080;
	z = vline();
	while (fr < 30) {                                                  /* buffer ends (AUD0 interrupts) */
		v = vline();
		if (v < z) fr++;
		z = v;
		if (CUST(0x01E) & 0x0080) { CUST(0x09C) = 0x0080; n++; }
	}
	p = str(p, "; buffer ends "); p = dec(p, n); p = str(p, " in 30 frames\n"); *p = 0;
	say(b);
}

static void changed_phase(void)
{
	u16 *c = cop, *x;
	u32 k, a = 0, e = 0;
	char b[80], *p;
	CUST(0x096) = 0x0001;
	c = wait_line(c, 2);
	c = mv(c, 0x0A8, 0); x = c; c = mv(c, 0x0A8, 0);
	c = wait_line(c, 200);
	c = mv(c, 0x0A4, 256); c = mv(c, 0x0A6, 400);
	*c++ = 0xFFFF; *c++ = 0xFFFE;
	CUSTL(0x080) = (u32)cop; CUST(0x088) = 0;
	new_frames(2);
	for (k = 0; k < 100; k++) {
		new_frames(1);
		while (vline() < 4) ;
		*(volatile u16 *)x = k & 1 ? 0x0A8 : 0x1FE;
		CUST(0x0A4) = 1; CUST(0x0A6) = 0x1000;
		while (vline() < 210) ;
		if (CUST(0x0A4) == 256) a++;
		if (CUST(0x0A6) == 400) e++;
	}
	p = str(b, "[copdma] changed: AUD0LEN "); p = dec(p, a); p = str(p, ", AUD0PER "); p = dec(p, e); p = str(p, " of 100\n"); *p = 0;
	say(b);
}

/* Copper lists and the frame's start, the marks COPER (the right list) and AUD3 (the wrong one) in INTREQ, both off in INTENA.
 * off: with COPEN off a frame begins on a list with a move to COLOR00 and one to INTREQ at line 36; in the same frame it is
 * written over (COPER to INTREQ, then the bits of AUD3 to COLOR00) and COPEN set: the copper reads the memory as it is then
 * (Brian the Lion). last: a list with 300 moves to COP1LC of a list with AUD3 and one
 * to itself behind them: the next frame begins on the last one's (Brian the Lion moves COP1LC on every line). 20 times each. */
static void list_phase(void)
{
	u16 *c, *l, *bad = cop + 1600;
	u32 i, n, oldm = 0, newm = 0, badm = 0, good = 0, v;
	char b[200], *p;
	c = wait_line(bad, 200); c = mv(c, 0x09C, 0x8400); *c++ = 0xFFFF; *c++ = 0xFFFE;
	for (i = 0; i < 20; i++) {
		CUST(0x096) = 0x0080;                                          /* COPEN off */
		l = cop + (i & 1) * 64;                                        /* another list than the last: read at the frame's start */
		c = wait_line(l, 36); c = mv(c, 0x180, 0); c = mv(c, 0x09C, 0); *c++ = 0xFFFF; *c++ = 0xFFFE;
		CUSTL(0x080) = (u32)l;
		new_frames(2);
		while ((v = vline()) < 5 || v > 20) ;                  /* before the redraw, which reads the list as well */
		l[2] = 0x09C; l[3] = 0x8010; l[4] = 0x180; l[5] = 0x8400;     /* the old INTREQ move's place: AUD3 for COLOR00 */
		CUST(0x09C) = 0x0410;
		CUST(0x096) = 0x8080;
		while (vline() < 230) ;
		v = CUST(0x01E);
		if (v & 0x0400) oldm++;
		if (v & 0x0010) newm++;
	}
	c = mv(cop, 0x09C, 0x8010);
	for (n = 0; n < 300; n++) c = mvl(c, 0x080, (u32)bad);
	c = mvl(c, 0x080, (u32)cop);
	*c++ = 0xFFFF; *c++ = 0xFFFE;
	CUSTL(0x080) = (u32)cop; CUST(0x088) = 0;
	new_frames(2);
	for (i = 0; i < 20; i++) {
		CUST(0x09C) = 0x0410;
		new_frames(1);
		while ((v = vline()) < 220) ;
		v = CUST(0x01E);
		if (v & 0x0400) badm++;
		if (v & 0x0010) good++;
	}
	CUST(0x09C) = 0x0410;
	p = str(b, "[copdma] lists: written while off: old moves "); p = dec(p, oldm); p = str(p, ", new "); p = dec(p, newm);
	p = str(p, " of 20; last COP1LC of 301: other lists "); p = dec(p, badm); p = str(p, ", its "); p = dec(p, good);
	p = str(p, " of 20\n"); *p = 0;
	say(b);
}

/* The BLIT interrupt against the program behind BLTSIZE (Banshee): 200 blits of 32 KB, so that a VIA1 tick is due at the end of
 * most, each with a flag set in the instruction after BLTSIZE; the handler, entered by exec's level 3 code (which asks INTREQR for
 * BLIT before VERTB), counts the flag found 0 and 1. On an Amiga the blit takes 4 ms: the flag is always set. */
static volatile u32 bl[3];                               /* the flag; found 0; found 1 */
void bl_int(void);
__asm__(
"	.globl	bl_int\n"
"bl_int: tst.l	(%a1)\n"
"	bne.s	1f\n"
"	addq.l	#1, 4(%a1)\n"
"	bra.s	2f\n"
"1:	addq.l	#1, 8(%a1)\n"
"2:	move.w	#0x0040, 0xDFF09C\n"
"	rts\n");
static void lag_phase(void *exec, u16 *big)
{
	static struct { void *s, *p; u8 type; signed char pri; char *name; void *data; void (*code)(void); } is;
	void *old;
	u32 i, k, lost = 0, taken = 0, before, behind;
	char b[160], *p;
	is.type = 2; is.name = 0; is.data = (void *)bl; is.code = bl_int;    /* NT_INTERRUPT */
	old = (void *)lib(exec, -162, 6, 0, 0, &is);                        /* SetIntVector(INTB_BLIT) */
	CUST(0x09C) = 0x0040; CUST(0x09A) = 0x8040;
	for (i = 0; i < 200; i++) {
		u32 n = bl[1] + bl[2];
		bl[0] = 0;
		CUSTL(0x040) = 0x01000000; CUSTL(0x054) = (u32)big; CUST(0x066) = 0;
		CUST(0x058) = (u16)(256 << 6);                                  /* 64 words, 256 rows */
		bl[0] = 1;
		for (k = 0; k < 2000000 && bl[1] + bl[2] == n; k++) ;
		if (bl[1] + bl[2] == n) lost++;
	}
	before = bl[1]; behind = bl[2];
	/* a wait until BBUSY is clear: on an Amiga BLIT comes as it falls, so its handler has run by the loop's end */
	for (i = 0; i < 200; i++) {
		u32 n = bl[1] + bl[2];
		CUSTL(0x040) = 0x01000000; CUSTL(0x054) = (u32)big; CUST(0x066) = 0;
		CUST(0x058) = (u16)(256 << 6);
		while (CUST(0x002) & 0x4000) ;
		if (bl[1] + bl[2] != n) taken++;
		for (k = 0; k < 2000000 && bl[1] + bl[2] == n; k++) ;
	}
	CUST(0x09A) = 0x0040;
	lib(exec, -162, 6, 0, 0, old);
	CUST(0x09C) = 0x0040;
	p = str(b, "[copdma] BLIT interrupts: before the next instruction "); p = dec(p, before); p = str(p, ", behind it ");
	p = dec(p, behind); p = str(p, ", none "); p = dec(p, lost); p = str(p, " of 200\n"); *p = 0;
	say(b);
	p = str(b, "[copdma] BBUSY waited for: BLIT taken by then "); p = dec(p, taken); p = str(p, " of 200\n"); *p = 0;
	say(b);
}

/* A BLIT interrupt raised by its own handler (cart/cart.S .Lexit). raise: the handler clears BLIT, counts, and the first time
 * sets it again: entered twice before the instruction behind the program's write of INTREQ, as the CPU takes the second at the
 * first one's RTE. stuck: the handler sets BLIT each time and never clears it: the program goes on all the same. */
static volatile u32 rs[3];                               /* times entered; times it still raises BLIT; 1: BLIT is not cleared */
void rs_int(void);
__asm__(
"	.globl	rs_int\n"
"rs_int: addq.l	#1, (%a1)\n"
"	tst.l	8(%a1)\n"
"	bne.s	1f\n"
"	move.w	#0x0040, 0xDFF09C\n"
"1:	tst.l	4(%a1)\n"
"	beq.s	2f\n"
"	subq.l	#1, 4(%a1)\n"
"	move.w	#0x8040, 0xDFF09C\n"
"2:	rts\n");
static void raise_phase(void *exec)
{
	static struct { void *s, *p; u8 type; signed char pri; char *name; void *data; void (*code)(void); } is;
	void *old;
	u32 i, k, twice = 0, on = 0;
	char b[160], *p;
	is.type = 2; is.name = 0; is.data = (void *)rs; is.code = rs_int;
	old = (void *)lib(exec, -162, 6, 0, 0, &is);                        /* SetIntVector(INTB_BLIT) */
	CUST(0x09C) = 0x0040; CUST(0x09A) = 0x8040;
	for (i = 0; i < 200; i++) {
		rs[0] = 0; rs[1] = 1;
		CUST(0x09C) = 0x8040;
		if (rs[0] == 2) twice++;
		for (k = 0; k < 2000000 && rs[0] < 2; k++) ;
	}
	rs[0] = 0; rs[1] = ~0u; rs[2] = 1;
	CUST(0x09C) = 0x8040;
	for (k = 0; k < 2000000 && rs[0] < 20; k++) on++;
	CUST(0x09A) = 0x0040;
	rs[1] = rs[2] = 0;
	lib(exec, -162, 6, 0, 0, old);
	CUST(0x09C) = 0x0040;
	p = str(b, "[copdma] raised in its handler: taken at its end "); p = dec(p, twice); p = str(p, " of 200; never cleared: the program on, ");
	p = str(p, on ? "yes" : "no"); p = str(p, "\n"); *p = 0;
	say(b);
}
/* graphics' blit queue: a node of two blits by QBlit, its memory given back (here: filled with odd words, as the next
 * AllocMem may) right after WaitBlit, 300 times. The node's cleanup has to be done by then. */
struct bn { struct bn *n; int (*fn)(void); char stat; short size, beam; int (*clean)(void); u32 left, done; };
int bn_fn(void), bn_clean(void);
__asm__(
"	.globl	bn_fn, bn_clean\n"
"bn_fn:	lea	0xDFF000, %a0\n"                       /* a1: the node; the second blit is its last: 0 returned */
"	move.l	#0x01000000, 0x40(%a0)\n"
"	move.l	bn_mem(%pc), 0x54(%a0)\n"
"	clr.w	0x66(%a0)\n"
"	move.w	#0x1008, 0x58(%a0)\n"
"	subq.l	#1, 18(%a1)\n"
"	move.l	18(%a1), %d0\n"
"	rts\n"
"bn_clean: addq.l	#1, 22(%a1)\n"
"	lea	bn_n(%pc), %a0\n"
"	addq.l	#1, (%a0)\n"
"	rts\n"
"	.globl	bn_mem, bn_n\n"
"bn_mem: .long	0\n"
"bn_n:	.long	0\n");
extern volatile u32 bn_mem, bn_n;
static void queue_phase(void *gfx, u16 *big)
{
	static struct bn n;
	u32 i, k, ok = 0;
	char b[120], *p;
	bn_mem = (u32)big;
	for (i = 0; i < 300; i++) {
		u32 at = bn_n;
		n.n = 0; n.fn = bn_fn; n.stat = 0x40; n.size = 0; n.beam = 0; n.clean = bn_clean; n.left = 2; n.done = 0;
		lib(gfx, -276, 0, 0, 0, &n);                                /* QBlit */
		gfx_call(gfx, -228);                                        /* WaitBlit */
		if (bn_n == at + 1) ok++;
		for (k = 0; k < 2000000 && bn_n == at; k++) ;               /* late: waited for, so that the check itself does no harm */
	}
	p = str(b, "[copdma] blit queue: done by WaitBlit's return "); p = dec(p, ok); p = str(p, " of 300\n"); *p = 0;
	say(b);
}

__attribute__((section(".text.entry"))) int _start(void)
{
	void *exec = *(void **)4, *gfx, *dos, *oldview;
	u16 intena, dmacon, copcon, *mem, *big;
	u32 i;
	gfx = open_lib(exec, "graphics.library", 39);
	dos = open_lib(exec, "dos.library", 36);
	if (!gfx || !dos) return 20;
	dos_delay(dos, 5 * 50);                               /* the Workbench up first (IPrefs, LoadWB) */
	mem = alloc_mem(exec, 8192, 0x10002);                 /* MEMF_CHIP | MEMF_CLEAR */
	big = alloc_mem(exec, 32768, 2);
	if (!mem || !big) { close_lib(exec, dos); close_lib(exec, gfx); return 20; }
	src = mem; dst = mem + 256; smp = mem + 512; cop = mem + 768;
	for (i = 0; i < BW * BH; i++) src[i] = (u16)(0x1357 * (i + 1) + 0x2468) | 1;
	say("[copdma] start\n");
	gfx_call(gfx, -456);                                  /* OwnBlitter */
	gfx_call(gfx, -228);                                  /* WaitBlit */
	oldview = *(void **)((u8 *)gfx + 34);                 /* gb_ActiView */
	load_view(gfx, 0);
	wait_tof(gfx); wait_tof(gfx);
	exec_call(exec, -132);                                /* Forbid */
	intena = CUST(0x01C); dmacon = CUST(0x002); copcon = CUST(0x02E);   /* the port's cells hold them */
	CUST(0x09A) = 0x00F0;                                 /* COPER, VERTB, BLIT, AUD0 off: polled */
	CUST(0x096) = 0x82C0;                                 /* DMAEN, COPEN, BLTEN */
	blit_phase("off", 0x0000, 0);
	blit_phase("on", 0x0002, 0);
	blit_phase("big", 0x0002, 1);
	audio_phase();
	changed_phase();
	list_phase();
	CUSTL(0x080) = *(u32 *)((u8 *)gfx + 38); CUST(0x088) = 0;    /* gb_copinit */
	new_frames(1);
	CUST(0x096) = 0x0001; CUST(0x0A8) = 0;                /* AUD0 off */
	CUST(0x02E) = copcon;
	CUST(0x096) = (u16)(0x02C0 & ~dmacon);
	CUST(0x09C) = 0x00F0;
	CUST(0x09A) = (u16)(0x8000 | (intena & 0x00F0));
	lag_phase(exec, big);
	raise_phase(exec);
	exec_call(exec, -138);                                /* Permit */
	load_view(gfx, oldview);
	wait_tof(gfx); wait_tof(gfx);
	gfx_call(gfx, -462);                                  /* DisownBlitter */
	queue_phase(gfx, big);
	free_mem(exec, mem, 8192); free_mem(exec, big, 32768);
	close_lib(exec, dos);
	close_lib(exec, gfx);
	say("[copdma] done\n");
	return 0;
}
