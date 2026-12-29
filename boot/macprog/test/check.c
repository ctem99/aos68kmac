/* MacProgramCheck: what the Mac task asks of the processor, shown without a Mac OS: the task's map, traps and switches (../map.c, ../trap.c, ../low.S as
 * OpenMacProgram has them) under test code in the Mac's place. For a real 68040 above all: an emulator has no caches, no write-backs of a faulted write and
 * no FPU instructions left to software.
 *   MacProgramCheck [FILE]    (S:MacProgramCheck.txt)
 * Each case is one line, in the file before the next one begins: name, ok or FAILED with the checks that failed (bits), values, the last access fault's SSW and
 * write-back status words. The code of a case runs in user mode with the task's map: it writes only the Mac's memory (struct sh, the stack, low memory). */
#include "../macprog.h"
volatile u8 mp_ext; u32 ext_back; u32 ext_dead; u16 mp_finfo[2], mp_dead[1]; int ext_error(u32 v) { return 0; }                  /* extensions.c, drivers.S */
void *SysBase, *DOSBase, *IntuitionBase, *GfxBase;
u32 ram_base, ram_size, ram_blocks, fb_base, fb_bpr, fb_h, pic_tab[PIC_TABS], pic_tab_p[PIC_TABS];
volatile u32 host_ticks;
u8 mac_task[100] __attribute__((aligned(4)));
#define MT ((u32)mac_task)
extern u16 acc_last[30];
extern u32 trap_n[8];
static u32 stack0[8192], mem, mem2, over;
static const char *over_why;
static u32 real;                          /* the first case has seen a write-back: a real 68040. qemu gives a packed number's exception no frame of the FPU's to work from */
static char fname[108];
#define CK_FSAVE 0x8DB22u              /* the FSAVE of the ROM's package for a format 2 frame */
#define RAM  0x100000u
#define MEM2 (ROM_SIZE + IO_SIZE / 2 + TAB_SIZE + 0x4000)
struct sh { volatile u32 go, done, fail, v[8], ticks; u32 a[256]; u8 pg[0x4000], code[256]; };      /* ticks: check_low.S */
#define SH ((struct sh *)(ram_base + 0x40000))
struct exc { u32 sp, n, back_sp, back_pc; u16 f[46]; u32 good; };        /* what an exception on the Mac's side leaves (check_low.S) */
#define EX ((struct exc *)(ram_base + 0x60000))
extern u32 ck_try(u32 (*fn)(u32), u32 arg), ck_frest(u32), ck_sin(u32), ck_pack(u32), ck_rom_sin(u32), ck_sp(u32 sp, volatile u32 *t), ck_loop(u32 which, volatile u32 *t, u32 most);
extern void ck_main(void), ck_exc(void), ck_fix(void), ck_tick(void);

void *memcpy(void *d, const void *s, unsigned long n) { u8 *a = d; const u8 *b = s; while (n--) *a++ = *b++; return d; }
static char lbuf[8192]; static volatile u32 lin, lout;
void mlog(const char *f, ...)
{
	__builtin_va_list v;
	__builtin_va_start(v, f);
	for (; *f; f++) {
		if (*f != '%') { lbuf[lin++ & 8191] = *f; continue; }
		f++;
		if (*f == 's') { const char *s = __builtin_va_arg(v, const char *); while (*s) lbuf[lin++ & 8191] = *s++; }
		else {
			u32 x = __builtin_va_arg(v, u32), b = *f == 'x' ? 16 : 10; char t[12]; int n = 0;
			if (b == 10 && (s32)x < 0) { lbuf[lin++ & 8191] = '-'; x = -x; }
			do { t[n++] = "0123456789abcdef"[x % b]; x /= b; } while (x);
			while (n) lbuf[lin++ & 8191] = t[--n];
		}
	}
}
/* the file is closed after every line: a machine that stands keeps it */
static void flush(void)
{
	static char t[600]; u32 n, fh;
	void (*say)(const char *) = ((void (**)(const char *))0x00F7F100)[8];
	while (lout != lin) {
		for (n = 0; lout != lin && n < 590; ) { t[n++] = lbuf[lout++ & 8191]; if (t[n - 1] == '\n') break; }
		t[n] = 0;
		if (say) { say("[check] "); say(t); }
		if ((fh = dos(-30, (u32)fname, 1004, 0))) { dos(-66, fh, 0, 1); dos(-48, fh, (u32)t, n); dos(-36, fh, 0, 0); }
		if ((fh = dos(-60, 0, 0, 0))) dos(-48, fh, (u32)t, n);
	}
}
static void ended(u32 how, const char *why) { over_why = why; over = how; for (;;) lc(SysBase, -318, 0x20000, 0, 0, 0, 0, 0, 0, 0); }
void mac_end(u32 how, u32 n) { (void)n; ended(how, "the same fault again and again"); }
void mac_stop(const char *why) { ended(99, why); }
/* clock.c's side of trap.c: one interrupt of level 1 a tick, no register behind closed pages */
volatile u8 chip_open;
int chip_put(u32 a, u32 v) { (void)a; (void)v; return 0; }
int chip_fault(u32 f) { (void)f; return 0; }
int chip_step(void) { return 0; }
void clock_ask(void) { }
u32 clock_set(void) { return 0; }
u32 irq_level(void) { return 1; }
void irq_taken(u32 l) { (void)l; mp_pend = 0; }
/* gates of the test code: $71C0 the long at a0 through ha(), $71C1 d0 there, $71C2 in the place of an FSAVE: the frame that $B04 points to */
void gate_c(struct gate *g)
{
	u32 i;
	switch (g->op) {
	case 0x71C0: g->r[0] = ML(g->r[8]); break;
	case 0x71C1: ML(g->r[8]) = g->r[0]; break;
	case 0x71C2: g->r[15] -= 52; for (i = 0; i < 52; i += 4) ML(g->r[15] + i) = ML(ML(0xB04) + i); break;
	default: mac_stop("a gate word without a meaning");
	}
}
/* ---- the Mac's side ---- */
static u32 amiga(u32 a) { register u32 a0 __asm__("a0") = a; register u32 d0 __asm__("d0"); __asm__ volatile(".word 0x71C0" : "=d"(d0) : "a"(a0) : "memory"); return d0; }
static void amiga_put(u32 a, u32 x) { register u32 a0 __asm__("a0") = a; register u32 d0 __asm__("d0") = x; __asm__ volatile(".word 0x71C1" : "+d"(d0) : "a"(a0) : "memory"); }
#define OK(bit, c) do { if (!(c)) fail |= 1u << (bit); } while (0)
#define ROMP (ROM_AT + 0x81000)           /* two pages of the ROM */
static u32 host_mem[3072];
#define HOST (((u32)host_mem + 0xFFF) & ~0xFFFu)     /* two pages of AmigaOS's memory */
static u32 sum(u32 a, u32 n) { u32 s = 0; while (n--) { s = (s << 1 | s >> 31) + L(a); a += 4; } return s; }
/* plain writes to the ROM, long, word, byte at every alignment and over a page's end, each with writes to RAM right behind it */
static u32 c_rom(struct sh *s)
{
	u32 fail = 0, i, r0 = sum(ROMP, 2048), n = 0;
	volatile u32 *a = s->a;
	for (i = 0; i < 200; i++) {
		u32 t = ROMP + 0xFA0 + i;
		a[0] = a[2] = 0; a[1] = i;
		__asm__ volatile("move.l %1, (%0)\n\tmove.l %1, (%2)\n\tmove.w %1, (%0)\n\taddq.l #1, 4(%2)\n\tmove.b %1, (%0)\n\tmove.l %1, -(%%sp)\n\tmove.l (%%sp)+, 8(%2)"
			: : "a"(t), "d"(0x12345600 + i), "a"(a) : "memory", "cc");
		n += a[0] == 0x12345600 + i && a[1] == i + 1 && a[2] == a[0];
	}
	s->v[0] = n;
	OK(0, n == 200); OK(1, sum(ROMP, 2048) == r0);
	i = L(ROMP); __asm__ volatile("addq.l #1, (%0)\n\tclr.l (%0)\n\tmove.l (%0), (%1)" : : "a"(ROMP), "a"(a) : "memory", "cc");
	OK(2, a[0] == i);
	return fail;
}
/* MOVEM, MOVE16, TAS, CAS to the ROM */
static u32 c_rom2(struct sh *s)
{
	u32 fail = 0, r0 = sum(ROMP, 2048), a, b, c, d; u8 cc;
	a = ROMP + 0xFF0; __asm__ volatile("movem.l %%d0-%%d7, (%0)" : "+a"(a) : : "memory"); OK(0, a == ROMP + 0xFF0);
	a = ROMP + 0x1010; __asm__ volatile("movem.l %%d0-%%d7/%%a2-%%a5, -(%0)" : "+a"(a) : : "memory"); OK(1, a == ROMP + 0x1010 - 48);
	a = ROMP + 0xFE0; b = 8; __asm__ volatile("movem.l %%d0-%%d3, (4,%0,%1.l)" : "+a"(a), "+d"(b) : : "memory"); OK(2, a == ROMP + 0xFE0 && b == 8);
	s->v[0] = acc_last[6];
	c = a = (u32)(s->pg + 15) & ~15u; b = ROMP + 0xFF0;
	__asm__ volatile("move16 (%0)+, (%1)+" : "+a"(a), "+a"(b) : : "memory"); OK(3, a == c + 16 && b == ROMP + 0x1000);
	s->v[1] = acc_last[6]; s->v[2] = acc_last[8];
	__asm__ volatile("tas (%1)\n\tsmi %0" : "=d"(cc) : "a"(ROMP + 5) : "memory", "cc"); OK(4, !!cc == B(ROMP + 5) >> 7);
	s->v[3] = acc_last[6];
	d = L(ROMP + 8); c = d; __asm__ volatile("cas.l %0, %2, (%1)" : "+d"(c) : "a"(ROMP + 8), "d"(~d) : "memory", "cc"); OK(5, c == d);
	OK(6, sum(ROMP, 2048) == r0);
	return fail;
}
/* writes to AmigaOS's memory below the Mac's top: dropped, whatever the instruction; the chips' places: a page of RAM */
static u32 c_away(struct sh *s)
{
	u32 fail = 0, h = HOST, r0 = sum(h, 2048), i, a, n = 0; volatile u32 *t = s->a;
	if (h >= ram_base) { s->v[0] = h; return 0; }
	for (i = 0; i < 100; i++) { t[0] = 0; __asm__ volatile("move.l %1, (%0)\n\tmove.l %1, (%2)" : : "a"(h + 0xF80 + i * 2), "d"(i + 77), "a"(t) : "memory", "cc"); n += t[0] == i + 77; }
	s->v[1] = n; OK(0, n == 100);
	a = h + 0xFF0; __asm__ volatile("movem.l %%d0-%%d7, (%0)" : "+a"(a) : : "memory");
	a = h + 0x1010; __asm__ volatile("movem.l %%d0-%%d7/%%a2-%%a5, -(%0)" : "+a"(a) : : "memory"); OK(1, a == h + 0x1010 - 48);
	a = (u32)(s->pg + 15) & ~15u; i = h; __asm__ volatile("move16 (%0)+, (%1)+" : "+a"(a), "+a"(i) : : "memory"); OK(2, i == h + 16);
	OK(3, sum(h, 2048) == r0);
	L(0xDFF180) = 0x0F000F00; L(0xDFF09A) = 0x7FFF7FFF; B(0xBFE001) = 0; OK(4, L(0xDFF180) == 0x0F000F00);
	return fail;
}
/* bus errors: the Mac's handler gets the frame, and the write behind the faulted one is made */
#define NOWHERE 0x3A000010u
static u32 f_rd(u32 a) { return L(a); }
static u32 f_wr(u32 a) { __asm__ volatile("move.l %1, (%0)\n\tmove.l %1, (%2)\n\tnop" : : "a"(a), "d"(0x5A5A0001), "a"(SH->a) : "memory", "cc"); return 0; }
static u32 f_mm(u32 a) { __asm__ volatile("movem.l (%0), %%d0-%%d3" : : "a"(a) : "d0", "d1", "d2", "d3"); return 0; }
static u32 c_berr(struct sh *s)
{
	u32 fail = 0, i, r; struct exc *e = EX;
	for (i = 0; i < 50; i++) {
		e->n = 0; r = ck_try(f_rd, NOWHERE); OK(0, !r && e->n == 1 && e->f[3] == 0x7008 && *(u32 *)(e->f + 10) == NOWHERE && e->f[6] & 0x100);
		if (!i) s->v[0] = e->f[6];
		s->a[0] = 0; e->n = 0; r = ck_try(f_wr, NOWHERE); OK(1, !r && e->n == 1 && *(u32 *)(e->f + 10) == NOWHERE && !(e->f[6] & 0x100));
		if (!i) { s->v[1] = e->f[6]; s->v[2] = e->f[8]; s->v[3] = s->a[0]; }
		OK(2, !(e->f[7] & 0x80));                                      /* nothing left to be made but the faulted write itself */
	}
	e->n = 0; r = ck_try(f_mm, NOWHERE); OK(3, !r && e->n == 1); s->v[4] = e->f[6];
	/* the handler goes back: a MOVEM with an index begins again at the address in the frame (CM); without CM, with the register put right */
	L(8) = (u32)ck_fix; e->good = (u32)s->a; e->n = 0;
	for (i = 0; i < 4; i++) s->a[i] = 0x1111 * (i + 1);
	{
		register u32 d0 __asm__("d0") = 0x1000, d1 __asm__("d1") = 0, d2 __asm__("d2") = 0, a0 __asm__("a0") = NOWHERE - 0x1000;
		__asm__ volatile("movem.l (0,%3,%0.l), %%d0-%%d2" : "+d"(d0), "+d"(d1), "+d"(d2), "+a"(a0) : : "memory");
		r = d0 == 0x1111 && d1 == 0x2222 && d2 == 0x3333;
	}
	OK(4, r); s->v[5] = e->n; L(8) = (u32)ck_exc;
	__asm__ volatile("movem.l (%0), %%d0-%%d3\n\tmovem.l %%d0-%%d3, 16(%0)" : : "a"(s->a) : "d0", "d1", "d2", "d3", "memory"); OK(5, s->a[7] == 0x4444);
	return fail;
}
/* low memory: the same bytes for both sides */
static u32 c_low(struct sh *s)
{
	u32 fail = 0, i, n = 0, m = 0;
	for (i = 0; i < 300; i++) {
		u32 a = 0xC00 + (i * 52 & 0x7FC), x = i * 0x10001 + 7;
		L(a) = x; n += amiga(a) == x;
		amiga_put(a, ~x); m += L(a) == ~x;
	}
	s->v[0] = n; s->v[1] = m; OK(0, n == 300); OK(1, m == 300);
	return fail;
}
/* code written, then run: with CPUSHA always the new one; without it only counted */
static u32 c_code(struct sh *s)
{
	u32 fail = 0, i, k, n;
	for (k = 0; k < 4; k++) {
		volatile u16 *c = k & 1 ? (volatile u16 *)0x1400 : (volatile u16 *)(((u32)s->code + 31) & ~31u);
		for (i = n = 0; i < 200; i++) {
			register u32 d0 __asm__("d0");
			c[0] = 0x7000 | (i & 127); c[1] = 0x4E75;               /* MOVEQ #i, D0; RTS */
			if (k < 2) __asm__ volatile("cpusha %%bc" : : : "memory");
			__asm__ volatile("jsr (%1)" : "=d"(d0) : "a"(c) : "memory", "cc");
			n += d0 == (i & 127);
		}
		s->v[k] = n; if (k < 2) OK(k, n == 200);
	}
	return fail;
}
/* the FPU's state over task switches and over the Mac's own FSAVE and FRESTORE */
static u32 c_fpu(struct sh *s)
{
	u32 fail = 0, t0 = host_ticks, bad = 0, n, w = 0; volatile u32 *b = s->a;
	for (n = 0; host_ticks - t0 < 60; n++) {
		b[0] = 0x3FF00000 + (n & 0xFFFF); b[1] = n; b[40] = b[41] = 0;
		__asm__ volatile("fmove.d (%1), %%fp2\n\tfmul.s #2, %%fp2\n\tfsave -(%%sp)\n\tmove.l (%%sp), %0\n\tfrestore (%%sp)+\n\tfdiv.s #2, %%fp2\n\tfmove.d %%fp2, 160(%1)" : "=&d"(w) : "a"(b) : "fp2", "memory");
		if (b[40] != b[0] || b[41] != b[1]) bad++;
	}
	s->v[0] = n; s->v[1] = w; s->v[2] = bad; OK(0, !bad);
	b[0] = 0x99FF0000; EX->n = 0; OK(1, !ck_try(ck_frest, (u32)b) && EX->n == 1 && (EX->f[3] & 0xFFF) == 56);        /* no FPU's frame: a format error, the Mac's */
	return fail;
}
/* instructions left to software: by the system's package; by the Mac's in its ROM for a result that goes to low memory; by that one alone, with a frame made up */
static u32 c_fpsp(struct sh *s)
{
	u32 fail = 0, i, r; volatile u32 *b = s->a;
	b[0] = 0x3FF00000; b[1] = 0; b[2] = b[3] = 0;
	EX->n = 0; r = ck_try(ck_sin, (u32)b); s->v[0] = b[2]; s->v[1] = b[3];
	OK(0, r && b[2] == 0x3FEAED54 && b[3] - 0x8F090CEA < 9);         /* sin 1 = 0.841470984807896507 */
	for (i = 0; i < 3; i++) b[4 + i] = L(0xD00 + i * 4) = 0;
	if (!real) goto rom;
	EX->n = 0; r = ck_try(ck_pack, (u32)(b + 4)); s->v[2] = r ? b[4] : EX->f[3]; s->v[3] = b[5]; OK(1, r && b[4] == 0x00000001 && b[5] == 0x50000000);
	EX->n = 0; r = ck_try(ck_pack, 0xD00); s->v[4] = r ? L(0xD00) : EX->f[3]; s->v[5] = L(0xD04); OK(2, r && L(0xD00) == 0x00000001 && L(0xD04) == 0x50000000);
rom:	if (L(ROM_AT + 0x8D9FE) == 0x0C6F202C) {                         /* the package of the ROM F1ACAD13 */
		b[2] = b[3] = 0; EX->n = 0; r = ck_try(ck_rom_sin, (u32)b); s->v[6] = b[2]; s->v[7] = r ? b[3] : EX->f[3];
		OK(3, r && b[2] == 0x3FEAED54 && b[3] - 0x8F090CEA < 9);
	}
	return fail;
}
/* a stack pointer that is no stack's, while tasks are switched */
static u32 c_stack(struct sh *s)
{
	u32 fail = 0, h = HOST, r0 = sum(h, 2048), r1 = sum(ROMP, 1024), n0 = mp_gs, i;
	for (i = 0; i < 0x400; i += 4) L(0x1000 + i) = i;
	OK(0, ck_sp(0x1400, &host_ticks) == 0x1400); OK(1, ck_sp(h + 0x1000, &host_ticks) == h + 0x1000);
	OK(2, ck_sp(ROMP + 0x1000, &host_ticks) == ROMP + 0x1000); OK(3, ck_sp(3, &host_ticks) == 3);
	for (i = 0; i < 0x400; i += 4) OK(4, L(0x1000 + i) == i);
	OK(5, sum(h, 2048) == r0); OK(6, sum(ROMP, 1024) == r1);
	s->v[0] = mp_gs - n0; OK(7, mp_gs - n0 >= 4);
	return fail;
}
/* frames of other exceptions, the status register, operands that are not the Mac's */
static u32 f_div(u32 a) { __asm__ volatile("divu.w %1, %0" : "+d"(a) : "d"(0) : "cc"); return a; }
static u32 f_srn(u32 a) { __asm__ volatile("move.w (%0), %%sr" : : "a"(a) : "cc"); return 0; }
static u32 c_misc(struct sh *s)
{
	u32 fail = 0, x, y, i, t; struct exc *e = EX;
	e->n = 0; OK(0, !ck_try(f_div, 5) && e->f[3] == 0x2014); s->v[0] = e->f[3];
	e->n = 0; OK(1, !ck_try(f_srn, NOWHERE) && e->f[3] == 0x7008 && *(u32 *)(e->f + 10) == NOWHERE);
	__asm__ volatile("move.w %%sr, %0" : "=d"(x)); OK(2, (x & 0xFF00) == 0x2000);
	__asm__ volatile("ori.w #0x0700, %%sr\n\tmove.w %%sr, %0" : "=d"(x) : : "cc"); OK(3, (x & 0xFF00) == 0x2700);
	t = s->ticks; y = host_ticks; while (host_ticks - y < 6) ;
	OK(4, s->ticks == t);
	__asm__ volatile("andi.w #0xF8FF, %%sr" : : : "cc"); y = host_ticks; while (host_ticks - y < 6) ;
	s->v[1] = s->ticks - t; OK(5, s->v[1] >= 4);
	x = L(ROMP); __asm__ volatile("move.w %%sr, (%0)" : : "a"(ROMP) : "memory"); OK(6, L(ROMP) == x);
	for (i = 0; i < 1000; i++) { __asm__ volatile("move.w %%sr, -(%%sp)\n\tori.w #0x0700, %%sr\n\tmove.w (%%sp)+, %%sr\n\tmove.w %%sr, %0" : "=d"(x) : : "cc", "memory"); OK(7, (x & 0xFF00) == 0x2000); }
	return fail;
}
/* what qemu lends a page for is done 300 times there: 4 KB copied each time, in supervisor mode, and no other task gets on meanwhile */
static u32 c_speed(struct sh *s) { u32 i; for (i = 0; i < 8; i++) s->v[i] = ck_loop(i, &host_ticks, real || (i != 4 && i != 5) ? ~0u : 300); return 0; }
static const struct { const char *name; u32 (*fn)(struct sh *s); u8 n, dec; const char *v; } cs[] = {
	{ "writes to the ROM", c_rom, 1, 1, "right of 200" },
	{ "MOVEM, MOVE16, TAS, CAS to the ROM", c_rom2, 4, 0, "SSW of MOVEM, of MOVE16, its WB2S, SSW of TAS" },
	{ "writes to AmigaOS's memory", c_away, 2, 0, "address when not tried, right of 64" },
	{ "bus errors", c_berr, 6, 0, "SSW read, write, WB2S, the write behind it, SSW MOVEM, the handler's returns" },
	{ "low memory", c_low, 2, 1, "right of 300, Mac to Amiga, Amiga to Mac" },
	{ "code written and run", c_code, 4, 1, "right of 200, RAM and low memory with CPUSHA, the same without" },
	{ "FPU state", c_fpu, 3, 0, "rounds, FSAVE's first long, wrong" },
	{ "FPU instructions in software", c_fpsp, 8, 0, "sin 1, 1.5 packed to RAM, to low memory (a real 68040 alone), sin 1 by the ROM's package" },
	{ "stack pointers elsewhere", c_stack, 1, 1, "switches with one" },
	{ "frames and status register", c_misc, 2, 0, "a division's frame, ticks let in" },
	{ "speed", c_speed, 8, 1, "rounds in 30 ticks, nothing, MOVE SR pair, A-line with RTE, gate, write to the ROM, MOVEM to it, bus error, CPUSHA" },
};
#define CASES (sizeof cs / sizeof *cs)
void ck_cases(void)                       /* the Mac task, for ever */
{
	struct sh *s = SH; u32 i;
	for (;;) {
		while (!s->go) ;
		i = s->go - 1; s->fail = cs[i].fn(s); s->go = 0; s->done = 1;
	}
}
/* ---- the host process ---- */
/* Frames as the M68040 User's Manual describes them (8.4.6, figures 8-7 and 8-8, tables 8-5 and 8-6), given to trap_c before the Mac task is there: shows the
 * handler's side of it on an emulator too. In supervisor mode as a whole: the task's map may be loaded meanwhile */
extern void trap_c(u32 vec, void *f);
static u16 mk[30] __attribute__((aligned(4)));
#define ML2(o) L((u32)mk + (o))
#define PCV 0x00123456u
enum { WR = 0x0401, RD = 0x0501, V = 0x81, BYTE = 0x20, WORD = 0x40, LINE = 0x60, M16 = 0x08, CM = 0x1000, CU = 0x4000 };      /* user data; ATC */
static void frame(u32 ssw, u32 fa)
{
	u32 i;
	for (i = 0; i < 30; i++) mk[i] = 0;
	mk[0] = 0x0004; ML2(2) = PCV; mk[3] = 0x7008; mk[6] = ssw; ML2(0x14) = fa;
	mp_regs[15] = ram_base + 0x20000; mp_srh = 0x20; mp_pend = 0;
}
static void slot(u32 n, u32 st, u32 a, u32 d) { mk[n == 1 ? 9 : n == 2 ? 8 : 7] = st; ML2(n == 1 ? 0x28 : n == 2 ? 0x20 : 0x18) = a; ML2(n == 1 ? 0x2C : n == 2 ? 0x24 : 0x1C) = d; }
static u32 frames(u32 arg)
{
	u32 fail = 0, r = ram_base + 0x50000, rom = rom_copy + 0x81000, old = L(rom), i, k, n, st, sp = ram_base + 0x20000, size[3] = { 4, 1, 2 };
	(void)arg;
	L(r) = L(r + 4) = L(r + 8) = 0;
	frame(WR, ROMP); slot(2, V, ROMP, 0x11223344); slot(3, V | BYTE, r + 5, 0xAB); trap_c(2, mk);                /* a write to the ROM, a byte to RAM behind it */
	OK(0, L(rom) == old && L(r + 4) == 0x00AB0000 && ML2(2) == PCV && !(mk[0] & 0x8000) && mp_regs[15] == sp);
	for (k = 0; k < 3; k++) for (i = 0; i < 4; i++) {                                                            /* write-back 1: the bytes on their lanes */
		u32 d = 0, x = 0xA1B2C3D4 >> (32 - size[k] * 8);
		for (n = 0; n < size[k]; n++) d |= (x >> (size[k] - 1 - n) * 8 & 0xFF) << (24 - ((i + n) & 3) * 8);
		st = k == 0 ? V : k == 1 ? V | BYTE : V | WORD;
		L(r) = L(r + 4) = 0; frame(WR, ROMP); slot(1, st, r + i, d); slot(2, V, ROMP, 1); trap_c(2, mk);
		for (n = 0; n < 8; n++) OK(1, B(r + n) == (n - i < size[k] ? (x >> (size[k] - 1 - (n - i)) * 8 & 0xFF) : 0));
	}
	L(r) = L(r + 4) = 0; frame(RD, NOWHERE); slot(3, V | WORD, r + 3, 0x5566); trap_c(2, mk);                    /* a read, a word of before still to be written */
	OK(2, L(r) == 0x55 && L(r + 4) == 0x66000000 && mp_regs[15] == sp - 60 && ML2(2) == L(mp_low + 8) && L(sp - 60 + 0x14) == NOWHERE && W(sp - 60 + 14) == 0 && W(sp - 60) == 0x2004);
	L(r) = 0; frame(WR | CU, NOWHERE); slot(2, V, NOWHERE, 7); slot(3, V, r, 0x77777777); trap_c(2, mk);         /* a write to nowhere; the RTE must not go on with the FPU's exception */
	OK(3, L(r) == 0x77777777 && W(sp - 60 + 16) == V && W(sp - 60 + 14) == 0 && W(sp - 60 + 12) == (WR | CU) && !(mk[6] & 0xF000));
	frame(WR, ROMP); slot(2, V, ROMP, 1); slot(3, V | WORD, NOWHERE + 2, 0x1234); trap_c(2, mk);                 /* the write behind the dropped one is the fault */
	OK(4, L(sp - 60 + 0x14) == NOWHERE + 2 && W(sp - 60 + 16) == (V | WORD) && L(sp - 60 + 0x20) == NOWHERE + 2 && L(sp - 60 + 0x24) == 0x1234 && W(sp - 60 + 12) == (0x0400 | V >> 7 << 0 | WORD) && W(sp - 60 + 14) == 0);
	L(r) = 0; frame(WR | CM, ROMP + 0xFF8); slot(2, V, ROMP + 0xFF8, 1); slot(3, V, r, 9); trap_c(2, mk);        /* a MOVEM: lent, traced, begun again; the write of before made */
	OK(5, L(r) == 9 && mk[0] == 0x8004 && mk[6] == (WR | CM) && ML2(2) == PCV);
	mp_pend = 1; for (i = 0; i < 4; i++) mk[i] = i == 3 ? 0x2024 : i ? 0 : 0x8004; mp_pend = 0; trap_c(9, mk); OK(6, mk[0] == 4 && L(rom) == old);
	frame(WR | 0x68, ROMP); slot(2, V | LINE | M16, ROMP, 0); trap_c(2, mk); OK(7, mk[0] == 0x8004 && mp_regs[15] == sp && ML2(2) == PCV);
	mk[0] = 0x8004; mk[3] = 0x2024; trap_c(9, mk);
	L(r) = 0; frame(WR, ROMP); slot(1, V, r, 0x01020304); slot(2, V, ROMP, 1); slot(3, V, r, 0x01020304); trap_c(2, mk); OK(8, L(r) == 0x01020304);       /* reported twice */
	frame(WR | CU, ROMP); slot(2, V, ROMP, 1); mp_pend = 1; trap_c(2, mk); OK(9, mk[6] == (WR | CU) && ML2(2) == PCV && mp_pend); mp_pend = 0;     /* the FPU's exception is still due, no interrupt between */
	frame(0, 0); mk[3] = 0x0020; W(r) = 0x4E73; ML2(2) = r;                                                      /* the Mac's RTE from a frame with a MOVEM begun */
	mp_regs[15] = sp - 60; for (i = 0; i < 60; i += 4) L(sp - 60 + i) = i; W(sp - 60) = 0x2015; L(sp - 58) = PCV; W(sp - 54) = 0x7008; W(sp - 48) = RD | CM;
	trap_c(8, mk); OK(10, mp_f7 && mp_fb[0] == 0x15 && L((u32)mp_fb + 2) == PCV && mp_fb[3] == 0x7008 && mp_fb[6] == (RD | CM) && L((u32)mp_fb + 8) == 8 && mp_regs[15] == sp);
	mp_f7 = 0; mp_cur = &mp_mac; map_load(&mp_sys); mp_cur = &mp_mac;
	for (i = 0; i < 8; i++) trap_n[i] = 0;
	return fail;
}
static volatile u32 cnt; static u8 ct[92] __attribute__((aligned(4))); static u32 cstk[512];
static void count(void) { for (;;) cnt++; }
#define KEPT 67
static u32 kept(u32 i) { return i < 64 ? i * 4 : 0xD00 + (i - 64) * 4; }       /* AmigaOS's vectors, and what case 8 writes in the Mac's low memory */
int mp_main(const char *arg, u32 len)
{
	u32 i, k, port, tr, timer = 0, page0[KEPT], n, bad = 0, rom; struct sh *s; const char *no = 0;
	(void)len;
	SysBase = *(void **)4;
	if (!(DOSBase = (void *)exec(-552, 36, 0, 0, (u32)"dos.library"))) return 20;
	for (i = 0; i < 107 && arg[i] > ' '; i++) fname[i] = arg[i];
	if (!i) memcpy(fname, "S:MacProgramCheck.txt", 22);
	dos(-72, (u32)fname, 0, 0);
	mlog("MacProgramCheck; AttnFlags %x, ExecBase version %d.%d\n", W((u32)SysBase + 296), W((u32)SysBase + 20), W((u32)SysBase + 22)); flush();
	port = exec(-666, 0, 0, 0, 0); tr = exec(-654, 40, 0, port, 0);
	if (!tr || lc(SysBase, -444, 0, 0, 0, 0, (u32)"timer.device", tr, 0, 0)) no = "no timer.device"; else timer = 1;
	mem = AllocMem(RAM + LOW_SIZE + 0x40000, 0x10001); mem2 = AllocMem(MEM2, 0x10001);
	if (!mem || !mem2) no = "not enough memory";
	if (!no) {
		ram_blocks = RAM >> 18; ram_size = RAM - 0x10000; ram_base = (mem + 0x3FFFF) & ~0x3FFFFu; mp_low = ram_base + RAM; fb_base = ram_base + ram_size;
		rom_copy = (mem2 + 0xFFF) & ~0xFFFu; io_cells = rom_copy + ROM_SIZE; tab_mem = io_cells + IO_SIZE / 2; rom_spare = tab_mem + TAB_SIZE;
		for (i = 0; i < ROM_SIZE; i += 4) L(rom_copy + i) = L(ROM_AT + i);
		rom = L(rom_copy + 0x8D9FE) == 0x0C6F202C && W(rom_copy + CK_FSAVE) == 0xF327;
		if (rom) W(rom_copy + CK_FSAVE) = 0x71C2; else W(rom_copy + 0x8D9FE) = 0;
		for (i = 0; i < 64; i++) L(mp_low + i * 4) = (u32)ck_exc;
		L(mp_low + 0x64) = (u32)ck_tick; L(mp_low + 0x28) = (u32)ck_tick + 2; L(mp_low + 0x108) = fb_base; L(mp_low + 0xB00) = (u32)EX;
		if (rom) {                                                   /* the vectors of the ROM's package, as Mac OS 7.6.1 has them */
			static const u32 a[] = { 0x2704, 0x2704, 0x8D856, 0x8D28C, 0x8D544, 0x8D68E, 0x8DAB0 };
			for (i = 0; i < 7; i++) L(mp_low + (49 + i) * 4) = ROM_AT + a[i];
		}
		if (!map_make()) no = "the address map cannot be made";
	}
	if (no) { mlog("not started: %s\n", no); flush(); goto end; }
	flush();
	for (i = 0; i < KEPT; i++) page0[i] = L(kept(i));
	mp_hsp = (u32)(stack0 + 8192); mp_srh = 0x20; mp_host = 0; mp_cur = &mp_mac; mp_first[15] = ram_base + 0x30000; mp_first[16] = (u32)ck_main; mp_go = 1;
	i = super(frames, 0); mlog("frames of the manual, made up: %s %x\n", i ? "FAILED" : "ok", i); if (i) bad++;
	flush(); mp_srh = 0x20; mp_pend = 0;
	trap_open();
	mac_task[8] = 1; mac_task[9] = -2; L(MT + 10) = (u32)"Mac check"; L(MT + 18) = 0x3FFFF; L(MT + 50) = (u32)mp_trap;
	L(MT + 54) = (u32)(stack0 + 1024); L(MT + 58) = ram_base; L(MT + 62) = fb_base; L(MT + 66) = (u32)mp_switch; L(MT + 70) = (u32)mp_launch;
	lc(SysBase, -282, 0, 0, 0, 0, 0, MT, (u32)mac_entry, 0); mac_task[14] |= 0xC0;
	ct[8] = 1; ct[9] = -2; L((u32)ct + 10) = (u32)"count"; L((u32)ct + 54) = L((u32)ct + 62) = (u32)(cstk + 512); L((u32)ct + 58) = (u32)cstk;
	lc(SysBase, -282, 0, 0, 0, 0, 0, (u32)ct, (u32)count, 0);       /* a task of the same priority: exec switches between the two */
	s = SH;
	for (k = 0; k < CASES && !over; k++) {
		for (i = 0; i < 30; i++) acc_last[i] = 0;
		for (i = 0; i < 8; i++) s->v[i] = 0;
		mlog("%s: ", cs[k].name);
		n = trap_n[6]; s->done = 0; s->go = k + 1;
		for (i = 0; !s->done && !over && i < 60 * 30; i++) {
			W(tr + 28) = 9; L(tr + 32) = 0; L(tr + 36) = 16667; exec(-456, 0, 0, 0, tr); host_ticks++; mp_pend = mp_go;
		}
		if (over) { mlog("FAILED: %s\n", over_why); bad++; }
		else if (!s->done) { mlog("FAILED: no end after 30 s; last A-line %x, privileged %d, other %d, gates %d\n", mp_ring[mp_ri / 4], trap_n[0], trap_n[2], trap_n[1]); bad++; over = 1; }
		else {
			if (!k && acc_last[8] & 0x80) real = 1;
			if (s->fail) { mlog("FAILED %x", s->fail); bad++; } else mlog("ok");
			mlog("; %s:", cs[k].v); for (i = 0; i < cs[k].n; i++) mlog(cs[k].dec ? " %d" : " %x", s->v[i]);
			mlog("; dropped %d; last fault SSW %x WB1 %x WB2 %x WB3 %x\n", trap_n[6] - n, acc_last[6], acc_last[9], acc_last[8], acc_last[7]);
		}
		for (i = 0; i < KEPT; i++) if (L(kept(i)) != page0[i]) { mlog("AmigaOS's memory changed at %x: %x, before %x\n", kept(i), L(kept(i)), page0[i]); page0[i] = L(kept(i)); bad++; }
		flush();
	}
	exec(-288, 0, 0, 0, MT); exec(-288, 0, 0, 0, (u32)ct);
	trap_close();
	mlog("%d of %d cases ran: %s\n", k, CASES, bad ? "FAILED" : "all right"); flush();
end:
	if (timer) exec(-450, 0, 0, 0, tr);
	if (tr) exec(-660, 0, 0, tr, 0);
	if (port) exec(-672, 0, 0, port, 0);
	if (mem) FreeMem(mem, RAM + LOW_SIZE + 0x40000);
	if (mem2) FreeMem(mem2, MEM2);
	return bad || no ? 10 : 0;
}
