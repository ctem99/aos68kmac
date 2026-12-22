/* regtest: register semantics the chip register audit fixed, each as a program sees it. Prints
 * "[regs] <name> ... ok" or "... BAD" per check, then "[regs] done, errors <n>" (hex) on the console. Built by
 * "make regtest" (bench/), position independent, one hunk; tests/run.py "regs" runs it from S:User-Startup.
 *  - joytest: JOYTEST $A8A8 gives JOY0DAT and JOY1DAT bits 15-10 and 7-2 of $A8A8 (AA p. 26); the old mouse counters
 *    are written back after.
 *  - vposw: VPOSW $0000 clears VPOSR's LOF, $8000 sets it (AA p. 29); read at once, three tries for a frame's end.
 *  - clxcon2 (AGA): a write to CLXCON clears CLXCON2 (AA p. 4 and 18); read through the cell at $DFF10E, which a real
 *    chip does not show (a write-only register): the port's own state.
 *  - cascade: a CIA's timer B with INMODE 10 counts timer A's underflows (CIA specification p. 11, CRB): timer A at period 100
 *    E-clocks, timer B from $FFFF; after 2 ticks of dos Delay (about 28,000 E-clocks) B has counted 100-1000.
 *  - cnt: timer A with INMODE 1 counts CNT's edges, none here: it stays at $FFFF.
 * The two timers of one CIA are taken through its resource (AddICRVector; CIA-B first, then CIA-A) and given back. */
typedef unsigned int u32;
typedef unsigned short u16;
typedef unsigned char u8;
#define RTGINFO ((volatile u32 *)0x00F7F100)
#define CUS(o) (*(volatile u16 *)(0x00DFF000 + (o)))
static void say(const char *s) { if (RTGINFO[8]) ((void (*)(const char *))RTGINFO[8])(s); }
static __attribute__((noinline)) u32 call_a1(u32 base, int lvo, u32 a1v, u32 d0v)
{
	register u32 a6 __asm__("a6") = base;                      /* not base + lvo in C: gcc takes a6 there for its frame pointer */
	register u32 a1 __asm__("a1") = a1v;
	register u32 d0 __asm__("d0") = d0v;
	register int d1 __asm__("d1") = lvo;
	__asm__ volatile("jsr (0,%%a6,%%d1.l)" : "+d"(d0), "+a"(a1), "+d"(d1) : "a"(a6) : "a0", "memory", "cc");
	return d0;
}
static __attribute__((noinline)) void delay(u32 dos, u32 ticks)
{
	register u32 a6 __asm__("a6") = dos;
	register u32 d1 __asm__("d1") = ticks;
	__asm__ volatile("jsr -198(%%a6)" : "+d"(d1) : "a"(a6) : "d0", "a0", "a1", "memory", "cc");
}
static char line[64];
static u32 errs;
static void hex4(char *p, u32 v) { int i; for (i = 3; i >= 0; i--, v >>= 4) p[i] = "0123456789abcdef"[v & 15]; }
/* "[regs] <name> $aaaa $bbbb ok|BAD" */
static void report(const char *name, u32 a, u32 b, int ok)
{
	char *p = line;
	const char *s = "[regs] ";
	while (*s) *p++ = *s++;
	while (*name) *p++ = *name++;
	*p++ = ' '; *p++ = '$'; hex4(p, a); p += 4;
	*p++ = ' '; *p++ = '$'; hex4(p, b); p += 4;
	s = ok ? " ok\n" : " BAD\n";
	while (*s) *p++ = *s++;
	*p = 0;
	if (!ok) errs++;
	say(line);
}
/* struct Interrupt: ln_Succ, ln_Pred, ln_Type, ln_Pri, ln_Name, is_Data, is_Code; the code returns at once */
__asm__(".text\n\t.globl rg_irq\nrg_irq:\n\tmoveq #0,%d0\n\trts");
extern void rg_irq(void);
struct irq { u32 succ, pred; u8 type, pri; u32 name, data, code; } __attribute__((packed));
__asm__(".section .text.entry\n\t.globl _start\n_start:\n\tbsr.w rg_main\n\tmoveq #0,%d0\n\trts\n\t.text");
int rg_main(void)
{
	static const char dosname[] = "dos.library", nb[] = "ciab.resource", na[] = "ciaa.resource";
	static struct irq ia, ib;
	u32 eb = *(volatile u32 *)4, dos, res = 0, v0, v1, t;
	volatile u8 *cia = 0;
	int k, ok;
	dos = call_a1(eb, -552, (u32)dosname, 0);                  /* OpenLibrary */
	if (!dos) { say("[regs] no dos.library\n"); return 0; }
	/* JOYTEST */
	v0 = CUS(0x00A);
	CUS(0x036) = 0xA8A8;
	v1 = CUS(0x00C); t = CUS(0x00A);
	report("joytest JOY0DAT JOY1DAT", t, v1, (t & 0xFCFC) == 0xA8A8 && (v1 & 0xFCFC) == 0xA8A8);
	CUS(0x036) = (u16)(v0 & 0xFCFC);                           /* the mouse counters as they were (bits 1-0 kept) */
	/* VPOSW LOF */
	ok = 0;
	for (k = 0; k < 3 && !ok; k++) { CUS(0x02A) = 0x0000; v0 = CUS(0x004); ok = !(v0 & 0x8000); }
	CUS(0x02A) = 0x8000; v1 = CUS(0x004);
	report("vposw VPOSR after $0000 and $8000", v0, v1, ok && (v1 & 0x8000));
	/* CLXCON2: AGA alone (VPOSR's Agnus id, bits 14-8: Alice $22 or $23, $32 or $33 NTSC) */
	t = (CUS(0x004) >> 8) & 0x6F;
	if (t == 0x22 || t == 0x23) {
		CUS(0x10E) = 0x00C3;
		v0 = CUS(0x10E);
		CUS(0x098) = 0x0000;
		v1 = CUS(0x10E);
		report("clxcon2 cell before and after CLXCON", v0, v1, v0 == 0x00C3 && v1 == 0);
	} else say("[regs] clxcon2 not AGA\n");
	/* CIA timers: both of one CIA through its resource */
	ia.type = ib.type = 2; ia.code = ib.code = (u32)rg_irq;      /* NT_INTERRUPT */
	for (k = 0; k < 2 && !cia; k++) {
		res = call_a1(eb, -498, (u32)(k ? na : nb), 0);           /* OpenResource */
		if (!res) continue;
		if (call_a1(res, -6, (u32)&ia, 0)) continue;              /* AddICRVector TA: 0 when it is ours */
		if (call_a1(res, -6, (u32)&ib, 1)) { call_a1(res, -12, (u32)&ia, 0); continue; }
		cia = k ? (volatile u8 *)0x00BFE001 : (volatile u8 *)0x00BFD000;
	}
	if (!cia) say("[regs] cascade no free CIA with both timers\n");
	else {
		call_a1(res, -18, 0, 3);                                   /* AbleICR: TA and TB off */
		cia[0xE00] = 0; cia[0xF00] = 0;                            /* both stopped */
		cia[0x400] = 99; cia[0x500] = 0;                           /* TA latch 99: period 100 */
		cia[0x600] = 0xFF; cia[0x700] = 0xFF;                      /* TB latch $FFFF */
		cia[0xF00] = 0x51;                                         /* TB: INMODE 10, FORCE LOAD, START */
		cia[0xE00] = 0x11;                                         /* TA: FORCE LOAD, START, continuous */
		delay(dos, 2);
		cia[0xF00] = 0; cia[0xE00] = 0;
		t = (u32)cia[0x700] << 8 | cia[0x600];
		report("cascade TB counted, from $FFFF", 0xFFFF - t, t, 0xFFFF - t >= 100 && 0xFFFF - t <= 1000);
		cia[0x400] = 0xFF; cia[0x500] = 0xFF;
		cia[0xE00] = 0x31;                                         /* TA: INMODE CNT, FORCE LOAD, START */
		delay(dos, 2);
		cia[0xE00] = 0;
		t = (u32)cia[0x500] << 8 | cia[0x400];
		report("cnt TA, from $FFFF", 0xFFFF - t, t, t == 0xFFFF);
		call_a1(res, -12, (u32)&ib, 1);                            /* RemICRVector */
		call_a1(res, -12, (u32)&ia, 0);
	}
	{ char d[] = "[regs] done, errors ..\n"; d[20] = "0123456789abcdef"[(errs >> 4) & 15]; d[21] = "0123456789abcdef"[errs & 15]; say(d); }
	return 0;
}
