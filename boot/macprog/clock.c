/* The Mac's time: date, parameter RAM, the timer of VIA1, on which the Mac's Time Manager stands, VIA1's interrupts, and a sound chip that takes sound at its pace and is silent.
 *
 * VIA1's second page ($50F01000: timer 2, the interrupts' flags and enables; Guide to the Macintosh Family Hardware, "The VIA1 and VIA2 chips") is closed in the
 * Mac task's map. An access to it comes to chip_fault: a register's value is put into its cell, the page opened for that one instruction (traced), and closed by
 * chip_step, which takes a written value out of the cell. So the ROM's Time Manager, the System's changes to it and Microseconds run as they are. Timer 2 counts by
 * AmigaOS's E clock; its end is a request to timer.device, made by the host process (gate $04), which puts the Mac's interrupt in (trap.c). The other registers
 * and chips are cells of RAM.
 *
 * Sound: the sound chip is the Quadra 800's (version $B0). Its interrupt says that half of a FIFO, 512 samples, has been played; it comes here at that pace, the
 * System's sound output component then writes the next samples into cells, and a sound, its completion routine and its commands end when they would on a Mac.
 * What is to be heard goes in at the same place: the interrupt asks for 512 samples, chip_sound is where they are due. */
#include <exec/types.h>
#include <devices/timer.h>
#include <intuition/preferences.h>
#include "macprog.h"
#ifndef KEPT
#define KEPT "SYS:Macintosh"
#endif
#define PRAM KEPT "/ParameterRAM"
#define VIA_HZ 783360u                    /* timer 2's clock (Guide, "The timers": 783.36 kHz) */
#define ASC 0x14000                       /* the sound chip's cells */
#define CA2 1                             /* VIA1's flags: a second, the vertical blank, timer 2 */
#define CA1 2
#define T2  0x20

/* ---- the chips' state. It lies in cells that nobody reads (behind VIA1's last register), so an image of the started Mac OS holds it (image.c) */
struct via { u32 t0; u16 t2; u8 latch, on, ifr, ier, given, asc; };
#define V (*(volatile struct via *)(io_cells + 0x1F00))
extern u32 *io_pt, phys(u32 a);           /* map.c */
static u32 e_hz, e_via, e_half, asc_at;   /* the E clock: its rate, VIA ticks in one of its ticks (16.16), its ticks in 512 samples */
static u32 pte;                           /* the page's descriptor when it is open */
volatile u8 chip_open;                    /* 1, 2: open for one instruction, to read, to write */
static u32 open_at;
static u8 arm;
u32 chip_n[4];                            /* for the log: accesses, ends of timer 2, sound interrupts, requests */
static void *TimerBase;

static u32 eclock(void) { struct EClockVal e; lc(TimerBase, -60, 0, 0, 0, 0, (u32)&e, 0, 0, 0); return e.ev_lo; }      /* ReadEClock */
static u32 t2_ran(void) { return (unsigned long long)(eclock() - V.t0) * e_via >> 16; }
static u32 flags(void)
{
	if (V.on && t2_ran() > V.t2) { V.on = 0; V.ifr |= T2; V.given &= ~T2; chip_n[1]++; }
	return V.ifr;
}
/* the level of the interrupt that is due, 0: none. A flag that a handler leaves standing is given once */
u32 irq_level(void)
{
	if (V.asc && !(B(io_cells + ASC + 0xF29) & 1)) return 2;
	return V.ifr & V.ier & ~V.given & 0x7F ? 1 : 0;
}
static void irq_look(void) { mp_pend = mp_go && irq_level(); }
/* the Mac's code goes to its handler of this level now */
void irq_taken(u32 level)
{
	if (level == 1) V.given |= V.ifr & V.ier;
	else {                                 /* VIA2's flag of the sound chip (CB1), at both places where this ROM's machines have it */
		V.asc = 0; chip_n[2]++;
		B(io_cells + 0x3A00) = B(io_cells + 0x3A03) = 0x90; B(io_cells + 0x3C00) = B(io_cells + 0x3C13) = 0x90;
	}
	irq_look();
}
void via_ack(u32 bits) { V.ifr &= ~bits; V.given = 0; irq_look(); }

static u32 via_read(u32 reg, int look)    /* look: for an instruction that writes: without the read's effect */
{
	u32 v;
	switch (reg) {
	case 8: v = V.t2 - t2_ran(); flags(); if (!look) via_ack(T2); return v & 0xFF;
	case 9: return (V.t2 - t2_ran()) >> 8 & 0xFF;
	case 13: v = flags() & 0x7F; return v & V.ier ? v | 0x80 : v;
	case 14: return V.ier | 0x80;
	}
	return B(io_cells + reg * 512);
}
static void via_write(u32 reg, u32 v)
{
	switch (reg) {
	case 8: V.latch = v; return;
	case 9: V.t2 = v << 8 | V.latch; V.t0 = eclock(); V.on = 1; via_ack(T2); arm = 1; return;
	case 13: flags(); via_ack(v & 0x7F); return;
	case 14: if (v & 0x80) V.ier |= v & 0x7F; else V.ier &= ~v; irq_look(); return;
	}
	B(io_cells + reg * 512) = v;
}
static void page(u32 d)
{
	u32 *p = io_pt, i;
	for (i = 1; i < 64; i += 32) {
		p[i] = d;
		__asm__ volatile ("cpushl %%dc,(%0)\n\tnop\n\tmovec %%dfc,%%d1\n\tmoveq #1,%%d0\n\tmovec %%d0,%%dfc\n\tpflush (%1)\n\tmovec %%d1,%%dfc\n\tnop"
			: : "a" (phys((u32)(p + i))), "a" (IO_AT + i * 4096) : "d0", "d1", "memory");
	}
}
static u32 page_shut(u32 x) { (void)x; page(0); return 0; }
static int armed(void) { int a = arm; arm = 0; return a ? 2 : 1; }
/* an access fault with its frame at f, supervisor mode. 0: not one of these; 1: done; 2: done, and the end of timer 2 is to be asked for (gate $04).
 * Write-backs of the 68040: M68040 User's Manual 8.4.6.3 to 8.4.6.5 */
int chip_fault(u32 f)
{
	static const u8 so[3] = { 0x12, 0x10, 0x0E }, ao[3] = { 0x30, 0x24, 0x18 }, dt[3] = { 0x34, 0x28, 0x1C };
	u32 a = L(f + 0x14), o = (a - IO_AT) & 0x1FFFF, i, n = 0, w = !(W(f + 12) & 0x100);
	if (a - IO_AT >= IO_SIZE || o >> 12 != 1) return 0;
	chip_n[0]++;
	if (w) for (i = 0; i < 3; i++) {
		u32 s = W(f + so[i]), b = L(f + ao[i]), d = L(f + dt[i]);
		if (!(s & 0x80) || b - IO_AT >= IO_SIZE || ((b - IO_AT) & 0x1F000) != 0x1000) continue;
		via_write((b & 0x1FFF) >> 9, i ? d & 0xFF : d >> (24 - (b & 3) * 8) & 0xFF);
		W(f + so[i]) = s & ~0x80; n++;
	}
	if (n) return armed();
	/* the instruction begins again, on the cell */
	B(io_cells + o) = via_read(o >> 9, w);
	open_at = o; chip_open = w ? 2 : 1;
	page(w ? pte : pte | 4);
	W(f) |= 0x8000;
	return 1;
}
/* the trace behind it. 0: not of this */
int chip_step(void)
{
	u32 w = chip_open;
	if (!w) return 0;
	chip_open = 0; page(0);
	if (w == 2) via_write(open_at >> 9, B(io_cells + open_at));
	return armed();
}

/* ---- the end of timer 2 by timer.device, host process */
static struct MsgPort *port;
static struct timerequest *req;
static u8 asked;
u32 clock_sig;                            /* main.c waits for it too, and calls clock_due */
static void take_back(void) { if (asked) { exec(-480, 0, 0, 0, (u32)req); exec(-474, 0, 0, 0, (u32)req); asked = 0; } }      /* AbortIO, WaitIO */
static s32 ask(u32 *a)
{
	u32 ran = t2_ran();
	(void)a;
	take_back();
	if (!V.on) return 0;
	req->tr_node.io_Command = TR_ADDREQUEST; req->tr_time.tv_secs = 0;
	req->tr_time.tv_micro = ran > V.t2 ? 1 : (V.t2 - ran + 1) * 1277u / 1000 + 1;                         /* 1000000 / VIA_HZ us */
	exec(-462, 0, 0, 0, (u32)req); asked = 1; chip_n[3]++;                                             /* SendIO */
	return 0;
}
void clock_due(void)
{
	if (asked && exec(-468, 0, 0, 0, (u32)req)) { exec(-474, 0, 0, 0, (u32)req); asked = 0; }          /* CheckIO, WaitIO */
	flags(); irq_look();
	if (V.on && !asked) ask(0);
}

/* ---- the date and parameter RAM */
static u8 pram[256];
static u32 mac_time, pram_at;             /* seconds since 1904; the tick of the last change that is not in the file */
/* AmigaOS's date: seconds since 1978 there, 27029 days after 1904 */
static u32 now(void) { struct timeval t; lc(TimerBase, -66, 0, 0, 0, 0, (u32)&t, 0, 0, 0); return t.tv_secs + 27029u * 86400u; }
static void pram_file(int save)
{
	u8 b[257]; u32 fh, i, l;
	if (save) {
		if ((l = dos(-84, (u32)KEPT, -2, 0)) || (l = dos(-120, (u32)KEPT, 0, 0))) dos(-90, l, 0, 0);       /* Lock, CreateDir, UnLock */
		if (!(fh = dos(-30, (u32)PRAM, 1006, 0))) return;
		dos(-48, fh, (u32)pram, 256); dos(-36, fh, 0, 0);
		return;
	}
	if (!(fh = dos(-30, (u32)PRAM, 1005, 0))) return;
	i = dos(-42, fh, (u32)b, 257); dos(-36, fh, 0, 0);
	if (i == 256 && b[12] == 'N' && b[13] == 'u' && b[14] == 'M' && b[15] == 'c') for (i = 0; i < 256; i++) pram[i] = b[i];
}
static u32 units(const struct timeval *t, u32 ticks)          /* a time of AmigaOS's settings in units of so many Ticks, 1 to 15 */
{
	u32 n = t->tv_secs > 4 ? 15 : ((t->tv_secs * 1000 + t->tv_micro / 1000) * 60 / 1000 + ticks / 2) / ticks;
	return n < 1 ? 1 : n > 15 ? 15 : n;
}
/* the places: the 20 bytes of the system parameters record (Inside Macintosh: Operating System Utilities, "Parameter RAM Utilities") are $10 to $1F and $8 to $B */
static void pram_start(void)
{
	static const u8 p[] = { 0xA8, 0, 0, 0x22, 0xCC, 0x0A, 0xCC, 0x0A, 0, 0, 0, 0, 0, 2, 0x63, 0 };
	struct Preferences f; u32 i;
	for (i = 0; i < 16; i++) pram[0x10 + i] = p[i];
	pram[0x0C] = 'N'; pram[0x0D] = 'u'; pram[0x0E] = 'M'; pram[0x0F] = 'c';
	pram[8] = 0x13; pram[9] = 0x88; pram[0x0B] = 0x4C;
	pram_file(0);
	pram[0x8A] = 5;                        /* 32-bit addressing */
	for (i = 0x78; i < 0x7C; i++) pram[i] = 0;                /* the default startup drive: any in the drive queue */
	for (i = 0; i < sizeof f; i++) ((u8 *)&f)[i] = 0;
	lc(IntuitionBase, -132, sizeof f, 0, 0, 0, (u32)&f, 0, 0, 0);                                        /* GetPrefs */
	if (f.DoubleClick.tv_secs | f.DoubleClick.tv_micro) pram[9] = units(&f.DoubleClick, 4) << 4 | (pram[9] & 15);
	if (f.KeyRptDelay.tv_secs | f.KeyRptDelay.tv_micro) pram[0x1E] = units(&f.KeyRptDelay, 4) << 4 | units(&f.KeyRptSpeed, 2);
}
/* clock and parameter RAM: d1 the command, d2 the value; the answer in d1 (the command's form: "Guide to the Macintosh Family Hardware"). The date is AmigaOS's: a
 * date set by the Mac is dropped, at the next second it is AmigaOS's again */
static void clock(u32 *r)
{
	u32 c = r[1] & 0xFF, a = ~0u, rd = c & 0x80, v = 0;
	if ((c & 0x78) == 0x38) a = (c & 7) << 5 | (r[1] >> 10 & 31);
	else if ((c >> 2 & 31) >= 8) { a = c >> 2 & 31; if (a >= 12 && a < 16) a = ~0u; }
	else v = mac_time >> (c >> 2 & 3) * 8 & 0xFF;
	if (a != ~0u) {
		if (rd) v = pram[a];
		else if (pram[a] != (u8)r[2]) { pram[a] = r[2]; pram_at = host_ticks | 1; }
	}
	r[0] = 0; r[1] = rd ? v : r[2] & 0xFF;
}

/* ---- the part */
static const char *clock_open(const struct args *a)
{
	struct EClockVal e;
	(void)a;
	if (!(port = (void *)exec(-666, 0, 0, 0, 0)) || !(req = (void *)exec(-654, sizeof *req, 0, (u32)port, 0))) return "Not enough memory.";
	if (lc(SysBase, -444, 0, 0, 0, 0, (u32)"timer.device", (u32)req, 0, 0)) return "timer.device did not open.";
	TimerBase = req->tr_node.io_Device; clock_sig = 1u << port->mp_SigBit;
	e_hz = lc(TimerBase, -60, 0, 0, 0, 0, (u32)&e, 0, 0, 0);
	e_via = ((unsigned long long)VIA_HZ << 16) / e_hz;
	e_half = e_hz * 1508u >> 16;           /* 512 samples at 22254.5454 Hz (Inside Macintosh: Sound, rate22khz): 1508 / 65536 s */
	pram_start();
	return 0;
}
static const char *clock_start(void)
{
	mac_time = now();
	V.ier = V.ifr = V.on = V.given = V.asc = 0; V.t2 = V.latch = 0; V.t0 = eclock();
	B(io_cells + ASC + 0x800) = 0xB0;      /* the version (docs/macintosh/Enhanced_Apple_Sound_Chip_EASC.html) */
	B(io_cells + ASC + 0xF09) = B(io_cells + ASC + 0xF29) = 1;       /* its interrupts are off */
	pte = io_pt[1]; super(page_shut, 0);
	return 0;
}
/* the sound chip has played half a FIFO: the System's handler is to write 512 samples more */
static void chip_sound(void)
{
	u32 t = eclock();
	if (B(io_cells + ASC + 0xF29) & 1) { asc_at = 0; V.asc = 0; return; }
	if (asc_at && (s32)(t - asc_at) < 0) return;
	asc_at = (asc_at && t - asc_at < e_half * 4 ? asc_at : t) + e_half; asc_at |= 1;
	V.asc = 1;
}
static void clock_tick(u32 n)
{
	u32 t = now();
	if (t != mac_time) { mac_time = t; if (mp_go) ML(0x20C) = t - 1; V.ifr |= CA2; V.given &= ~CA2; }        /* the Mac's handler adds the second to Time */
	V.ifr |= CA1; V.given &= ~CA1;
	chip_sound();
	clock_due();
	if (pram_at && host_ticks - pram_at > 120) { pram_at = 0; pram_file(1); }
	if (n % 120 == 0) mlog("clock: chip %d timer %d of %d, sound %d; ier %x ifr %x t2 %d\n", chip_n[0], chip_n[1], chip_n[3], chip_n[2], V.ier, V.ifr, V.t2);
}
static void clock_close(void)
{
	if (pram_at) pram_file(1);
	if (TimerBase) { take_back(); exec(-450, 0, 0, 0, (u32)req); }
	if (req) exec(-660, 0, 0, (u32)req, 0);
	if (port) exec(-672, 0, 0, (u32)port, 0);
}
void clock_gate(struct gate *g)
{
	switch (g->op & 15) {
	case 2: clock(g->r); break;
	case 3: g->r[0] = -43; break;          /* the open of .Sound */
	case 4: host_call(ask, 0); break;
	default: mac_stop("a gate word without a meaning");
	}
}
const struct part clock_part = { clock_open, clock_start, clock_tick, clock_close };
