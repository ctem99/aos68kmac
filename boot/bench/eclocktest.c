/* eclocktest: timer.device's E-clock (ReadEClock, LVO -60) called back to back against CIA-A TOD (50 Hz) and the
 * cartridge's VIA1 tick count (diag.h D_TICKS, 783360 / 200 = 3916.8 Hz). timer.device keeps the E-clock as a count of
 * CIA-A timer B underflows (latch $FFFF), added to in its interrupt (EClock_Int), and ReadEClock reads the timer under
 * Disable() and adds one period when the underflow's interrupt is still pending ([V40] kickstart/timer/micro.asm
 * ReadEClockTime 465-563, EClock_Int 748-794); a caller that holds interrupts off for more than one period (92 ms)
 * between two of those interrupts sees the count go back. Each phase calls ReadEClock until CIA-A TOD has counted
 * 150 (3 s) and prints
 * "[eclocktest] <phase>: reads R, E-clock E of Q Hz, TOD-A T, ticks K, backward B, largest step S"
 * (E: the E-clock from the phase's first read to its last; B: reads below the one before; S: the largest step up):
 *   task     at task level, nothing else in the loop: the caller sits in ReadEClock's own Disable() most of the time
 *   forbid   the same under Forbid() (an early bench/beamtest, CN2, saw the E-clock stop there)
 *   disable  Disable() held for 3 TOD counts (40-60 ms, below one period) with ReadEClock called inside, Enable(),
 *            again
 * Then 100000 pairs of calls one after the other, of ReadEClock and of GetSysTime (LVO -66):
 * "[eclocktest] pairs <function>: 100000, equal E, backward B" (E: the second reading the first's; B: a reading below the
 * one before it, as where timer B stands at 0 with its underflow already told). An 8520's
 * timer goes on between two calls; the virtual CIAs count at the VIA1 ticks, 181 counts apart, and in these two functions
 * (cart/vecs.c cia_now).
 * tests/run.py test eclock checks the figures. Built by "make eclocktest", one hunk. */
typedef unsigned char u8;
typedef unsigned int u32;
typedef int s32;
#include "../cart/diag.h"

#define RTGINFO ((volatile u32 *)0x00F7F100)
#define CIAA(o) (*(volatile u8 *)(0xBFE001 + (o)))
static void say(const char *s) { if (RTGINFO[8]) ((void (*)(const char *))RTGINFO[8])(s); }

/* Library calls: a6 saved and loaded inside the asm (bench/beamtest.c lib: GCC may keep its frame pointer in a6) */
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
static void *exec, *timer_base;
static u32 eclock(u32 *freq)                             /* the low long */
{
	u32 ev[2], f = lib(timer_base, -60, 0, 0, ev, 0);
	if (freq) *freq = f;
	return ev[1];
}
/* TODHI first, TODLO last: the 8520 latches the three on the TODHI read until TODLO is read (HRM appendix F) */
static u32 tod_a(void) { u32 h = CIAA(0xA00), m = CIAA(0x900), l = CIAA(0x800); return h << 16 | m << 8 | l; }
/* a cell of the extension's diagnostic table (diag.h): its address, 0 when absent (as bench/traptest.c) */
static u32 dx_addr(unsigned id)
{
	const struct dx_tab *t = (const struct dx_tab *)RTGINFO[DX_SLOT];
	u32 p, i;
	if (!t || t->magic != DX_MAGIC) return 0;
	for (p = 0; p < t->nparts && p < 8; p++)
		for (i = 0; i < t->part[p].n; i++) if (t->part[p].ent[i].id == id) return t->part[p].ent[i].addr;
	return 0;
}
static __attribute__((noinline)) char *dec(char *p, u32 v)
{
	char t[12];
	int n = 0;
	do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
	while (n) *p++ = t[--n];
	return p;
}
static __attribute__((noinline)) char *str(char *p, const char *s) { while (*s) *p++ = *s++; return p; }

static volatile u32 *ticks;
static void phase(const char *name, int mode)
{
	u32 q, e0, e, prev, t0, k0, t1, k1, reads = 0, back = 0, step = 0, h;
	s32 d;
	char b[160], *p = b;
	if (mode == 1) lib(exec, -132, 0, 0, 0, 0);          /* Forbid */
	t0 = tod_a(); k0 = ticks ? *ticks : 0; e0 = prev = eclock(&q);
	for (;;) {
		if (mode == 2) {
			lib(exec, -120, 0, 0, 0, 0);                  /* Disable */
			h = tod_a();
			while (((tod_a() - h) & 0xFFFFFF) < 3) {
				e = eclock(0); d = (s32)(e - prev);
				if (d < 0) back++; else if ((u32)d > step) step = (u32)d;
				prev = e; reads++;
			}
			lib(exec, -126, 0, 0, 0, 0);                  /* Enable */
		}
		e = eclock(0); d = (s32)(e - prev);
		if (d < 0) back++; else if ((u32)d > step) step = (u32)d;
		prev = e; reads++;
		if (((tod_a() - t0) & 0xFFFFFF) >= 150) break;
	}
	t1 = tod_a(); k1 = ticks ? *ticks : 0;
	if (mode == 1) lib(exec, -138, 0, 0, 0, 0);          /* Permit */
	p = str(p, "[eclocktest] "); p = str(p, name); p = str(p, ": reads "); p = dec(p, reads);
	p = str(p, ", E-clock "); p = dec(p, prev - e0); p = str(p, " of "); p = dec(p, q);
	p = str(p, " Hz, TOD-A "); p = dec(p, (t1 - t0) & 0xFFFFFF); p = str(p, ", ticks "); p = dec(p, k1 - k0);
	p = str(p, ", backward "); p = dec(p, back); p = str(p, ", largest step "); p = dec(p, step); p = str(p, "\n"); *p = 0;
	say(b);
}

static void pairs(const char *name, int lvo)
{
	u32 a[2], z[2] = { 0, 0 }, i, eq = 0, back = 0;
	char b[120], *p = b;
	for (i = 0; i < 100000; i++) {
		lib(timer_base, lvo, 0, 0, a, 0);
		if (a[0] < z[0] || (a[0] == z[0] && a[1] < z[1])) back++;
		lib(timer_base, lvo, 0, 0, z, 0);
		if (z[0] == a[0] && z[1] == a[1]) eq++;
		else if (z[0] < a[0] || (z[0] == a[0] && z[1] < a[1])) back++;
	}
	p = str(p, "[eclocktest] pairs "); p = str(p, name); p = str(p, ": "); p = dec(p, i); p = str(p, ", equal ");
	p = dec(p, eq); p = str(p, ", backward "); p = dec(p, back); p = str(p, "\n"); *p = 0;
	say(b);
}

__attribute__((section(".text.entry"))) int _start(void)
{
	u32 tio[10] = { 0 };                                  /* struct timerequest (40 bytes) */
	exec = *(void **)4;
	if (lib(exec, -444, 2, 0, (void *)"timer.device", tio)) { say("[eclocktest] timer.device not opened\n"); return 20; }   /* OpenDevice, UNIT_ECLOCK */
	timer_base = (void *)tio[5];                          /* io_Device */
	ticks = (volatile u32 *)dx_addr(D_TICKS);
	if (!ticks) say("[eclocktest] no tick count in the diagnostic table\n");
	say("[eclocktest] start\n");
	phase("task", 0);
	phase("forbid", 1);
	phase("disable", 2);
	pairs("ReadEClock", -60);
	pairs("GetSysTime", -66);
	lib(exec, -450, 0, 0, 0, tio);                        /* CloseDevice */
	say("[eclocktest] done\n");
	return 0;
}
