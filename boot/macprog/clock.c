/* The Mac's time: date, parameter RAM, the timer of VIA1, on which the Mac's Time Manager stands, VIA1's interrupts, and a sound chip that takes sound at its pace and is silent.
 *
 * VIA1's second page ($50F01000: timer 2, the interrupts' flags and enables; Guide to the Macintosh Family Hardware, "The VIA1 and VIA2 chips") is closed in the
 * Mac task's map. An access to it comes to chip_fault: a register's value is put into its cell, the page opened for that one instruction (traced), and closed by
 * chip_step, which takes a written value out of the cell. So the ROM's Time Manager, the System's changes to it and Microseconds run as they are. Timer 2 counts by
 * AmigaOS's E clock; its end is a request to timer.device, which wakes the host process, and with that the Mac's interrupt goes in (trap.c). The other registers
 * and chips are cells of RAM.
 *
 * Sound: the sound chip is the Quadra 800's (version $B0). Its interrupt says that half of a FIFO, 512 samples, has been played; it comes here at that pace, the
 * System's sound output component then writes the next samples into cells, and a sound, its completion routine and its commands end when they would on a Mac.
 * What is to be heard goes in at the same place: the interrupt asks for 512 samples, chip_sound is where they are due. */
#include <exec/types.h>
#include <devices/timer.h>
#include <intuition/preferences.h>
#include "macprog.h"
#include "settings.h"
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
struct via { u32 t0; u16 t2; u8 latch, on, ifr, ier, given, asc, flag, due; };
#define V (*(volatile struct via *)(io_cells + 0x1F00))
extern u32 *io_pt, phys(u32 a);           /* map.c */
static u32 e_hz, e_via, e_half, asc_at;   /* the E clock: its rate, VIA ticks in one of its ticks (16.16), its ticks in 512 samples */
static u32 pte, pte2, via2;               /* the pages' descriptors when they are open; VIA2's cells ($CEC), 0: not known yet */
volatile u8 chip_open;                    /* 1, 2: open for one instruction, to read, to write */
static u32 open_at;
u32 chip_n[4];                            /* for the log: accesses, ends of timer 2, sound interrupts, requests */
static void *TimerBase;

static u32 eclock(void) { struct EClockVal e; lc(TimerBase, -60, 0, 0, 0, 0, (u32)&e, 0, 0, 0); return e.ev_lo; }      /* ReadEClock */
/* The time of the accesses to VIA1. The Time Manager reads timer 2, works and sets it again, all interrupts masked, and takes the time in between for a few
 * microseconds; with an exception for each access it is a hundred times that and would be lost each time. So the clock stands still for a stretch between two
 * privileged instructions (trap_n[0]) in a handler or with interrupts masked, for 64 accesses at most: a loop that waits for the timer goes on */
static u32 clk, clk_n, clk_at;
extern u32 trap_n[8];                     /* trap.c */
static u32 fresh(void) { clk_n = 0; return clk = eclock(); }
static void section(void) { if (!(mp_srh & 7) || clk_at != trap_n[0] || ++clk_n > 64) { fresh(); clk_at = trap_n[0]; } }
static u32 t2_ran(void) { return (unsigned long long)(clk - V.t0) * e_via >> 16; }
static u32 flags(void)
{
	if (V.on && t2_ran() > V.t2) { V.on = 0; V.ifr |= T2; V.given &= ~T2; chip_n[1]++; }
	return V.ifr;
}
static u32 taken, busy;                   /* when timer 2's last interrupt went in; how long its handler ran */
/* the level of the interrupt that is due, 0: none. A flag that a handler leaves standing is given once */
u32 irq_level(void)
{
	if (V.asc && !(B(io_cells + ASC + 0xF29) & 1)) return 2;
	return V.ifr & V.ier & ~V.given & 0x7F ? 1 : 0;
}
static u8 arm;                            /* timer 2 has been set: clock_ask is due when the Mac's code lets interrupts in (trap.c) */
static void irq_look(void) { mp_pend = mp_go && (irq_level() || arm); }
/* the Mac's code goes to its handler of this level now */
void irq_taken(u32 level)
{
	if (level == 1 && V.ifr & T2 & ~V.given) taken = fresh() | 1;
	if (level == 1) V.given |= V.ifr & V.ier;
	else { V.asc = 0; V.flag = 0x10; chip_n[2]++; }
	irq_look();
}
void via_ack(u32 bits) { V.ifr &= ~bits; V.given = 0; irq_look(); }

/* VIA2, registers 16 and up here: its flag of the sound chip (CB1) alone. The System's handler clears the flag, asks the sound chip whether half of a FIFO is free, fills it, and
 * begins again until it is not: the first clearing belongs to the interrupt, at the next the FIFO is full */
static u32 via2_read(u32 reg) { return reg == 13 ? V.flag ? 0x90 : 0 : reg == 14 ? 0xFF : B(io_cells + via2 + reg * 512); }
static void via2_write(u32 reg, u32 v)
{
	if (reg == 13 && v & 0x10) {
		V.flag = 0;
		if (V.due) V.due = 0; else B(io_cells + ASC + 0x804) = 0;
	}
	if (reg != 13 && reg != 14) B(io_cells + via2 + reg * 512) = v;
}
static u32 via_read(u32 reg, int look)    /* look: for an instruction that writes: without the read's effect */
{
	u32 v;
	if (reg > 15) return via2_read(reg - 16);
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
	if (reg > 15) { via2_write(reg - 16, v); return; }
	switch (reg) {
	case 8: V.latch = v; return;
	case 9: V.t2 = v << 8 | V.latch; V.t0 = clk; V.on = 1; arm = 1; via_ack(T2); return;
	case 13: flags(); via_ack(v & 0x7F); return;
	case 14: if (v & 0x80) V.ier |= v & 0x7F; else V.ier &= ~v; irq_look(); return;
	}
	B(io_cells + reg * 512) = v;
}
/* the register at place o of the cells (VIA2's from 16), ~0: none of a closed page */
static u32 closed(u32 o) { return o >> 12 == 1 ? o >> 9 : via2 && o >> 12 == (via2 >> 12) + 1 ? 16 + ((o - via2) >> 9) : ~0u; }
static void page(u32 pg, u32 d)
{
	u32 *p = io_pt, i;
	for (i = pg; i < 64; i += 32) {
		p[i] = d;
		__asm__ volatile ("cpushl %%dc,(%0)\n\tnop\n\tmovec %%dfc,%%d1\n\tmoveq #1,%%d0\n\tmovec %%d0,%%dfc\n\tpflush (%1)\n\tmovec %%d1,%%dfc\n\tnop"
			: : "a" (phys((u32)(p + i))), "a" (IO_AT + i * 4096) : "d0", "d1", "memory");
	}
}
/* the last piece of the ROM's Time Manager, the only one that sets the timer (ROM $B086; gate $7105 in its place, taken in trap.c without leaving supervisor mode): d2 the time in
 * units of 16 ticks, a2 the Time Manager's variables: 8 the time so far, 12 how late it is. The Mac's code goes on at the address given back: the status register out of d3, RTS */
u32 clock_set(void)
{
	u32 a2 = mp_regs[10], n = mp_regs[2] & 0xFFFF, left; u16 d1, d3 = mp_regs[3]; s32 x;
	/* the ROM's measure of its own work (a2 + 4, at its start, against timer 1) is taken out again: no time passes here in between */
	d3 = (d3 & 0xFF00) | ((d3 - MB(a2 + 4)) & 0xFF);
	section(); left = V.t2 - t2_ran();
	for (;;) {                             /* as the ROM does it: d3 what is over of the reading, with the length of its own work */
		d1 = d3; ML(a2 + 8) += n;
		d3 = (d3 & 0xFF00) | ((d3 - left) & 0xFF);
		if ((x = (s32)(n << 4 & 0xFFFF) - d3) > 0) break;
		d3 += x; d1 = (d1 & 0xFF00) | ((d1 - d3) & 0xFF);
		n = (u16)(MW(a2 + 6) - x) >> 4;
		ML(a2 + 12) += n; d3 = d1;
	}
	V.latch = x; via_write(9, x >> 8);
	return ROM_AT + 0xB0A8;
}
static u32 page_shut(u32 pg) { page(pg, MAP_NONE); return 0; }
/* the instructions by which the Mac's Time Manager and its handlers reach the registers, with the address in (An) or d16(An): MOVE.B to and from a data register, MOVE.B #,
 * SUB.B, AND.B to a data register, BTST #. Carried out here they cost one exception instead of two. 0: another one */
static int known(u32 f, u32 reg, u32 w)
{
	u32 pc = L(f + 2), op = MW(pc), dn = op >> 9 & 7, ea = op & 0x3F, v, d, r, cc;
	u16 *sr = (u16 *)f;
	if (w) {
		u32 m = op >> 6 & 7;
		if (op >> 12 != 1 || (m != 2 && m != 5) || (ea > 7 && ea != 0x3C)) return 0;
		v = ea > 7 ? MW(pc + 2) : mp_regs[ea];
		L(f + 2) = pc + 2 + (ea > 7 ? 2 : 0) + (m == 5 ? 2 : 0);
		*sr = (*sr & ~15) | ((v & 0x80) >> 4) | (!(v & 0xFF)) << 2;
		via_write(reg, v & 0xFF);
		return 1;
	}
	if (ea >> 3 != 2 && ea >> 3 != 5) return 0;
	if ((op & 0xFFC0) != 0x0800 && (op & 0xF1C0) != 0x1000 && (op & 0xF1C0) != 0x9000 && (op & 0xF1C0) != 0xC000) return 0;
	v = via_read(reg, 0); pc += ea >> 3 == 5 ? 4 : 2;
	if (op >> 12 == 0) {
		L(f + 2) = pc + 2;
		*sr = (*sr & ~4) | (v >> (MW(L(f + 2) - (ea >> 3 == 5 ? 4 : 2)) & 7) & 1 ? 0 : 4);
		return 1;
	}
	d = mp_regs[dn] & 0xFF; r = op >> 12 == 1 ? v : op >> 12 == 9 ? (d - v) & 0xFF : d & v;
	cc = r >> 4 & 8; if (!r) cc |= 4;
	if (op >> 12 == 9) cc |= ((d ^ v) & (d ^ r)) >> 6 & 2, cc |= d < v ? 0x11 : 0;
	*sr = (*sr & (op >> 12 == 9 ? ~31 : ~15)) | cc;
	mp_regs[dn] = (mp_regs[dn] & ~0xFFu) | r;
	L(f + 2) = pc;
	return 1;
}
/* a byte for a closed page's register: what a 68040 has still to write behind a fault (trap.c access). 0: not one of these */
int chip_put(u32 a, u32 v)
{
	u32 r = a - IO_AT < IO_SIZE ? closed((a - IO_AT) & 0x1FFFF) : ~0u;
	if (r == ~0u) return 0;
	chip_n[0]++; section(); via_write(r, v);
	return 1;
}
/* an access fault with its frame at f, supervisor mode, its write-backs made (trap.c access). 0: not one of these */
int chip_fault(u32 f)
{
	u32 a = L(f + 0x14), o = (a - IO_AT) & 0x1FFFF, w = !(W(f + 12) & 0x100);
	if (a - IO_AT >= IO_SIZE || closed(o) == ~0u) return 0;
	chip_n[0]++;
	section();
	if (W(f + 12) & 0x0200) w = 1;                         /* a locked access is checked as a write (UM 8.4.6.7) */
	else if (known(f, closed(o), w)) return 1;
	/* the instruction begins again, on the cell */
	B(io_cells + o) = via_read(closed(o), w);
	open_at = o; chip_open = w ? 2 : 1;
	page(o >> 12, (o >> 12 == 1 ? pte : pte2) | (w ? 0 : 4));
	return 1;                              /* traced: trap.c */
}
/* the trace behind it. 0: not of this */
int chip_step(void)
{
	u32 w = chip_open;
	if (!w) return 0;
	chip_open = 0; page(open_at >> 12, MAP_NONE);
	if (w == 2) via_write(closed(open_at), B(io_cells + open_at));
	return 1;
}

/* ---- the end of timer 2 by timer.device. The requests go out in supervisor mode (BeginIO of timer.device may be called from interrupts), once the Mac's code lets
 * interrupts in again: its Time Manager sets the timer several times in a row, and the program goes on for the time of a request at least, however many tasks are late.
 * One that ends earlier than the one before is another request; the other's end finds nothing */
#define REQS 4
static struct MsgPort *port;
static struct timerequest *req[REQS];
static u8 asked[REQS];
static u32 ends[REQS];
u32 clock_sig;                            /* main.c waits for it too, and calls clock_due */
/* The Mac's timer comes at its time beside busy programs too: this process runs at HOST_PRI, and the Mac task at HOST_PRI - 1 from the timer's end to the end of the
 * handler. Below this process: a handler that never ends can still be broken off. Else it keeps the priority that main.c gave it */
#define HOST_PRI 5
static u8 raised; static s8 mac_pri, own_pri;
static u32 task_pri(u32 t, s32 pri) { return exec(-300, pri, 0, 0, t); }                              /* SetTaskPri */
static void lower(void) { if (raised && !(V.ifr & T2)) { raised = 0; task_pri((u32)mac_task, mac_pri); } }
void clock_ask(void)
{
	u32 t, left, i, k = REQS;
	lower();
	if (!arm) return;
	arm = 0;
	if (!V.on || !clock_sig) return;
	t = fresh(); left = t2_ran(); left = left > V.t2 ? 0 : V.t2 - left;
	if (taken) { busy = t - taken; taken = 0; }
	left = ((left + 1) * 59349u >> 16) * (e_hz / 100) / 7094 + 1;                /* in the E clock: 59349 / 65536 is 709400 / VIA_HZ */
	if (left < busy) left = busy;                         /* tasks that take longer than their period leave the program half of the time */
	for (i = 0; i < REQS; i++) if (asked[i]) { if ((s32)(ends[i] - t - left) <= 20) return; } else k = i;
	if (k == REQS) return;                                /* the first of them to end asks again (clock_due) */
	ends[k] = t + left; asked[k] = 1; chip_n[3]++;
	req[k]->tr_node.io_Command = TR_ADDREQUEST; req[k]->tr_time.tv_secs = 0; req[k]->tr_time.tv_micro = left * 1000 / (e_hz / 1000) + 3;      /* not too early: it would be asked twice */
	req[k]->tr_node.io_Flags = 0;
	lc(req[k]->tr_node.io_Device, -30, 0, 0, 0, 0, 0, (u32)req[k], 0, 0);
}
static u32 ask(u32 x) { (void)x; clock_ask(); return 0; }
/* host process: a request has ended, or a tick */
void clock_due(void)
{
	u32 i;
	for (i = 0; i < REQS; i++) if (asked[i] && exec(-468, 0, 0, 0, (u32)req[i])) { exec(-474, 0, 0, 0, (u32)req[i]); asked[i] = 0; }      /* CheckIO, WaitIO */
	fresh(); flags(); irq_look();
	if (!raised && mp_go && V.ifr & V.ier & T2) { raised = 1; mac_pri = task_pri((u32)mac_task, HOST_PRI - 1); }
	if (V.on && !arm) { arm = 1; super(ask, 0); }
}

/* the vertical blank of the Mac's: 60.15 Hz (Inside Macintosh: Processes, "Vertical Retrace Manager") */
u32 clock_next(void)
{
	static u32 at; u32 t = eclock(), p = e_hz * 1000u / 60150u;
	if (!at || t - at > p * 8) at = t;     /* long held up: from here on */
	at += p;
	return (s32)(at - t) > 0 ? (at - t) * 1000u / (e_hz / 1000) : 1;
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
	if (setting(SET_INPUT)) return;        /* the Mac OS's own, as its control panels have left them */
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
	struct EClockVal e; u32 i, k;
	(void)a;
	if (!(port = (void *)exec(-666, 0, 0, 0, 0))) return "Not enough memory.";
	for (i = 0; i < REQS; i++) if (!(req[i] = (void *)exec(-654, sizeof **req, 0, (u32)port, 0))) return "Not enough memory.";
	if (lc(SysBase, -444, 0, 0, 0, 0, (u32)"timer.device", (u32)req[0], 0, 0)) return "timer.device did not open.";
	for (i = 1; i < REQS; i++) for (k = 0; k < sizeof **req; k++) ((u8 *)req[i])[k] = ((u8 *)req[0])[k];
	TimerBase = req[0]->tr_node.io_Device; clock_sig = 1u << port->mp_SigBit;
	e_hz = lc(TimerBase, -60, 0, 0, 0, 0, (u32)&e, 0, 0, 0);
	e_via = ((unsigned long long)VIA_HZ << 16) / e_hz;
	e_half = e_hz * 1508u >> 16;           /* 512 samples at 22254.5454 Hz (Inside Macintosh: Sound, rate22khz): 1508 / 65536 s */
	pram_start();
	return 0;
}
static const char *clock_start(void)
{
	mac_time = now(); video_pram(pram);
	own_pri = task_pri(exec(-294, 0, 0, 0, 0), HOST_PRI);     /* FindTask */
	V.ier = V.ifr = V.on = V.given = V.asc = 0; V.t2 = V.latch = 0; V.t0 = fresh();
	B(io_cells + ASC + 0x800) = 0xB0;      /* the version (docs/macintosh/Enhanced_Apple_Sound_Chip_EASC.html) */
	B(io_cells + ASC + 0xF09) = B(io_cells + ASC + 0xF29) = 1;       /* its interrupts are off */
	pte = io_pt[1]; super(page_shut, 1); via2 = 0;
	return 0;
}
/* the sound chip has played half a FIFO: the System's handler is to write 512 samples more */
static void chip_sound(void)
{
	u32 t = eclock();
	if (B(io_cells + ASC + 0xF29) & 1) { asc_at = 0; V.asc = 0; return; }
	if (asc_at && (s32)(t - asc_at) < 0) return;
	asc_at = (asc_at && t - asc_at < e_half * 4 ? asc_at : t) + e_half; asc_at |= 1;
	V.asc = V.due = 1; B(io_cells + ASC + 0x804) = 0x0F;       /* both FIFOs: half of it is free */
}
static void clock_tick(u32 n)
{
	u32 t = now();
	if (t != mac_time) { mac_time = t; if (mp_go) ML(0x20C) = t - 1; V.ifr |= CA2; V.given &= ~CA2; }        /* the Mac's handler adds the second to Time */
	V.ifr |= CA1; V.given &= ~CA1;
	if (!via2 && mp_go && (t = L(mp_low + 0xCEC)) - IO_AT < IO_SIZE - 0x2000) {      /* the ROM's start has found VIA2 */
		via2 = (t - IO_AT) & 0x1FFFF; pte2 = io_pt[(via2 >> 12) + 1]; super(page_shut, (via2 >> 12) + 1);
	}
	if (!(mp_srh & 7)) lower();
	chip_sound();
	clock_due();
	if (pram_at && host_ticks - pram_at > 120) { pram_at = 0; pram_file(1); }
	if (n % 120 == 0) mlog("clock: chip %d timer %d of %d, sound %d; ier %x ifr %x t2 %d\n", chip_n[0], chip_n[1], chip_n[3], chip_n[2], V.ier, V.ifr, V.t2);
}
static void clock_close(void)
{
	u32 i;
	if (pram_at) pram_file(1);
	if (pte) task_pri(exec(-294, 0, 0, 0, 0), own_pri);       /* started */
	for (i = 0; i < REQS; i++) if (asked[i]) { exec(-480, 0, 0, 0, (u32)req[i]); exec(-474, 0, 0, 0, (u32)req[i]); }      /* AbortIO, WaitIO */
	if (TimerBase) exec(-450, 0, 0, 0, (u32)req[0]);
	for (i = 0; i < REQS; i++) if (req[i]) exec(-660, 0, 0, (u32)req[i], 0);
	if (port) exec(-672, 0, 0, (u32)port, 0);
}
void clock_gate(struct gate *g)
{
	switch (g->op & 15) {
	case 2: clock(g->r); break;
	default: mac_stop("a gate word without a meaning");
	}
}
const struct part clock_part = { clock_open, clock_start, clock_tick, clock_close };
