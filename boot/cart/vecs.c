/* aos68kmac "virtual ECS/CIA v0": bootinfo, SCC console, VIA1 timer service, virtual CIA timers/TOD,
 * interrupt selection, copper/bitplane renderer. boot/cart fork: real-Mac handoff (HWINFO), dual SCC,
 * exception/Alert/heartbeat diagnostics, depth-aware pixels.
 * Custom register offsets: AmigaOS 3.1 v40/include/hardware/custom.i (vposr 4, vhposr 6, cop1lc $80,
 * diwstrt $8E, diwstop $90, ddfstrt $92, ddfstop $94, bplpt $E0, bplcon0 $100, bpl1mod $108,
 * bpl2mod $10A, color $180). Bootinfo: Linux uapi/asm/bootinfo.h + bootinfo-mac.h; qemu q800.c puts it
 * at (end of the highest ELF segment + 1) & ~1 = $1000000 for this image.
 * CIA: CIA-A reg n at $BFE001 + n*$100, CIA-B reg n at $BFD000 + n*$100 (hardware/cia.i naming);
 * regs 4 TALO 5 TAHI 6 TBLO 7 TBHI 8 TODLO 9 TODMID A TODHI D ICR E CRA F CRB. */
#include "vecs.h"
#include "../autocfg.h"
#include "diag.h"
#include "../memmap.h"
#define M16_DEFINE                    /* m16_lines, m16_fill defined here for the cartridge (chip.c too) */
#define M16_SCOPE
#include "../move16.h"
#include "../vsprite.h"
#include "../p96/front.h"
#include "../cd32/akiko.h"
#include "../chunky/chunky.h"
#include "../chips/chips.h"
#define MREC ((struct mm_rec *)MM_REC_ADDR)
extern u32 mmu_mapped[];              /* chip.c */
extern int mmu_a24;                   /* chip.c: 24-bit addressing in user mode */
u32 rtg_shadow(int full);             /* chip.c */
volatile u32 *rtg_pte(u32 a);
void rtg_rows(u32 y0, u32 y1);        /* chip.c */
extern void mmu_boot(u32 root);       /* cart.S */
extern struct dx_tab dx_tab;
void crash_exc(u32 frame, u32 vec), crash_alert(u32 num, u32 caller), crash_tick(void);   /* crash.c */
#ifndef RELEASE
extern u32 netlog[];                     /* scsi.c: the network console (diag.h D_NETLOG) */
void netlog_tick(void);
#endif
extern u32 serlink[];                    /* scsi.c: the serial link over Wi-Fi (diag.h D_SERLINK) */
void serlink_tick(void);
extern u32 crash_loop_n;                                   /* crash.c: a fault loop given up (chip.c acc_fault_c) */
static void dx_fill(void);
#define VIA1 ((volatile u8 *)0x50F00000)
#define vT1CL 0x0800
#define vT1CH 0x0A00
#define vT1LL 0x0C00
#define vT1LH 0x0E00
#define vT2CL 0x1000
#define vT2CH 0x1200
#define vACR  0x1600
#define vIFR  0x1A00
#define vIER  0x1C00
#define CIAA(n) (ciaa_p[(n) * 0x100])
#define CIAB(n) (ciab_p[(n) * 0x100])

extern void l6_handler(void);
extern volatile u8 icr_taken_a, icr_taken_b;
extern volatile u8 mouse_x, mouse_y, mouse_left, mouse_right;
extern volatile u32 adb_keys_c, adb_mouse_c, adb_sr_c, adb_replies_c, adb_btn_c;
extern volatile u8 adb_last_status, adb_last_state;
int key_pop(void); extern volatile u8 kq_head, kq_tail;
void adb_init(void);
void adb_tick(void);

static u32 fb, fbrow, fbw, fbh, fbdepth, scc;
static u32 ram_size;                /* bytes of Mac RAM (HWINFO[12] or the first bootinfo BI_MEMCHUNK) */
/* Physical RAM chunks (start, size; page aligned, ascending, merged): HWINFO[24..40] from the loader,
 * or the bootinfo BI_MEMCHUNK records on the qemu -kernel bench. mmu_enable() maps them and may
 * shorten the list (tables full, I/O space); what is left is RAM the cartridge may touch. */
#define MAXCK 8
static u32 ck[2 * MAXCK];
static int ck_n;
static void ck_add(u32 s, u32 len)
{
	u32 e = (s + len) & ~0xFFFu;
	int i, j, k;
	s = (s + 0xFFF) & ~0xFFFu;
	if (e <= s) return;
	for (i = 0; i < ck_n; i++) {
		u32 cs = ck[2 * i], ce = cs + ck[2 * i + 1];
		if (e < cs) break;
		if (s <= ce) {
			if (s < cs) cs = s;
			if (e > ce) ce = e;
			for (j = i + 1; j < ck_n && ck[2 * j] <= ce; j++)
				if (ck[2 * j] + ck[2 * j + 1] > ce) ce = ck[2 * j] + ck[2 * j + 1];
			ck[2 * i] = cs; ck[2 * i + 1] = ce - cs;
			for (k = j; k < ck_n; k++) { ck[2 * (k - j + i + 1)] = ck[2 * k]; ck[2 * (k - j + i + 1) + 1] = ck[2 * k + 1]; }
			ck_n -= j - (i + 1);
			return;
		}
	}
	if (ck_n == MAXCK) return;
	for (j = ck_n; j > i; j--) { ck[2 * j] = ck[2 * j - 2]; ck[2 * j + 1] = ck[2 * j - 1]; }
	ck[2 * i] = s; ck[2 * i + 1] = e - s; ck_n++;
}
/* a lies in memory the diagnostics may read: the low 16 MB (every page there is mapped, memmap.h)
 * or fast RAM the full tables map */
static int ram_addr(u32 a)
{
	u32 i;
	if (a < MM_LOW16) return 1;
	for (i = 0; i < MREC->n; i++) if (a - MREC->x[i].log < mmu_mapped[i]) return 1;
	return 0;
}
__attribute__((noinline)) int vecs_ram_addr(u32 a) { return ram_addr(a); }   /* crash.c, diagrun.c */
/* a lies in RAM that exec gives out (memmap.h extents MMX_CHIP, MMX_FAST, MMX_EXT, MMX_LENT, as far as the full
 * tables map them): not the block, its read-only view at its own physical address (MMX_VIEW), the
 * chip RAM mirror or the zero page behind unused addresses (vbr.c vbr_search) */
int vecs_exec_ram(u32 a)
{
	u32 i, k;
	for (i = 0; i < MREC->n; i++) {
		k = MREC->x[i].kind;
		if ((k == MMX_CHIP || k == MMX_FAST || k == MMX_EXT || k == MMX_LENT) && a - MREC->x[i].log < mmu_mapped[i]) return 1;
	}
	return 0;
}
/* the same without the port's own memory (sav.c own): RAM a program can own. What looks through a program's code and changes it
 * asks this for each place it would change: the modules lie among the programs. Whole pages go by vecs_exec_ram,
 * since a module and a program can share one */
int vecs_prog_ram(u32 a)
{
	u32 i;
	for (i = 0; i < own_n; i++) if (a - own[2 * i] < own[2 * i + 1] - own[2 * i]) return 0;
	return vecs_exec_ram(a);
}
static u32 renders;
u32 chip_mask = 0x001FFFFEu;
volatile u32 frames_c, ticks_c;

/* Real-Mac handoff block written by the boot loader (boot/stage2.c) at $F7F000, in cart space that
 * exec neither scans for code nor allocates. Absent on the qemu -kernel bench (RAM there is zero).
 * Layout (stage2.c header): [1] format, [3..7] framebuffer, [8..10] SCC/VIA1/VIA2, [12] RAM size,
 * [13] boot count, [14] render divisor (Display Updates: 1 every frame, 2 every second frame, 3 Automatic), [15] CLUT mode, [16] SCSI ID, [24] RAM chunk count,
 * [25..40] chunks; format 3 adds the boot settings (Early Startup Control, bootcfg.h): [17] chip set /
 * P96 / joystick flags, [18] fast RAM limit, [19..21] joystick keys, [22] bit 1 Mac mouse button
 * down at takeover, [23] settings block LBA; [48..55] serial (serial.device); [63] cart_state. */
#define HWINFO ((volatile u32 *)0x00F7F000)
#define HW_MAGIC 0x414F5348          /* 'AOSH' */
static int have_hw, dual_scc, clut_mode, cons_off;
static u32 render_div = 1;           /* Display Updates (HWINFO[14]; diag.h D_RENDER_DIV): 2 every second frame, UPD_AUTO by the render time, else 1 */
static u32 render_cur = 1;           /* the rate in effect (diag.h D_RENDER_CUR): 1 every frame, 2 every second, 3 two of 3, 5 two of 5 */
static u32 fast_limit = 0xFFFFFFFF;  /* bytes of fast RAM add_fast_ram may add (boot settings) */
static int rtg_off;                  /* boot settings: P96 Mac.card off (RTGINFO stays without magic) */

/* ---- P96 Mac.card (boot/p96/) info block: fixed address in the same exec-ignored cart page as HWINFO.
 * Filled in vecs_init on both boot paths; the card reads [1..5,7] in FindCard/InitCard and writes [6]
 * from SetSwitch. [0] 'RTGI', [1] fb, [2] bytes/row, [3] width, [4] height, [5] depth,
 * [6] rtg_active (card-owned: 1 = the RTG screen owns the framebuffer, chipset renderer stays out; ../p96/front.h),
 * [7] clut_mode (what the chipset renderer expects back), [8] puts_, [9] hex (debug console),
 * [10] physical end of the video RAM (HWINFO[43], format 4; 0 = unknown). Depth [5]: 8 (CLUT),
 * 16 (x1555) or 32/24 (xRGB) for the card. */
#define RTGINFO ((volatile u32 *)0x00F7F100)
#define RTG_MAGIC 0x52544749         /* 'RTGI' */

/* ---- sound chip (ASC/EASC, $50F14000: Linux ASC_BASE, qemu q800.c) interrupt ----
 * In the GLUE A/UX interrupt mapping this cartridge selects (VIA1 PB6 low), the sound chip has a CPU
 * level of its own, 5 (qemu hw/m68k/q800-glue.c, NetBSD: 2 VIA2 except ethernet and sound, 3 ethernet,
 * 4 SCC, 5 sound, 6 VIA1); it does not go through VIA2, so VIA2's IER does not hold it off. Reading
 * the FIFO interrupt status (+$804) acknowledges it. macirq_report (from cart.S macirq_hook, IPL 7) calls l5_service,
 * which acknowledges and keeps the status bits for the audio.device mixer (asc_irq_st). More than
 * L5_STORM interrupts between two VIA ticks (258 us at most) means the chip does not let go: FIFO mode off
 * for good (asc_dead), audio.device keeps its timing without sound. */
#define ASC ((volatile u8 *)0x50F14000)
#define L5_STORM 64
volatile u8 asc_irq_st, asc_dead;
static volatile u32 l5_c, l5_tick;
static u8 l5_said;
/* interrupts per Mac level that no source of the extension claimed (diag.h D_IRQ_UNEXP; the NuBus
 * controller's write-buffer error interrupt has no documented level): 0 the spurious interrupt (vector 24), 1 and 6
 * VIA1 without its shift register or timer 1 flag (cart.S l6_handler), 2 and 3 every one (macirq_report), 4 the SCC
 * without serial.device, 5 the sound chip with no status bit, 7 the level 7 autovector (passed on) */
u32 irq_unexp[8];
static void l5_service(void)
{
	u8 st = ASC[0x804];
	asc_irq_st |= st;
	if (!st) irq_unexp[5]++;
	l5_c++;
	if (++l5_tick > L5_STORM && !asc_dead) {
		asc_dead = 1;
		ASC[0x801] = 0;                  /* FIFO mode off */
		(void)ASC[0x804];
	}
}
static void asc_quiet(void)              /* nothing may interrupt later; pending interrupt acknowledged */
{
	if ((ASC[0x800] & 0xF0) == 0xB0) {
		/* Batman/EASC (Quadra 800): interrupts masked per channel as the ROM leaves them
		 * (SndPrimitives.a FinishBatmanInit); FIFO mode and the sample-rate converter stay as set
		 * up, since a mode change needs Batman's housekeeping (cart/devices/audio.c) */
		ASC[0xF09] = 1; ASC[0xF29] = 1;
	} else {
		ASC[0x801] = 0;                  /* classic ASC: off, FIFOs cleared */
		ASC[0x803] = 0x80; ASC[0x803] = 0;
	}
	(void)ASC[0x804];
}

/* ---- console: SCC channel A (modem port: ctl base+2, data base+6), and channel B (printer port:
 * ctl base+0, data base+4) when the loader set both up. Layout: Linux arch/m68k/mac/config.c
 * (MAC_SCC_QUADRA) and drivers/tty/serial/pmac_zilog. RR0 bit 2 = Tx buffer empty. */
/* A transmitter that never reports "Tx buffer empty" (no clock, absent chip) must not stall the
 * caller, which is often the IPL 6 tick: after 4 timeouts in a row that channel is dropped. */
static __attribute__((unused)) u8 scc_dead[2], scc_to[2];
/* Console output from the VIA tick waits ~1 ms a character at 9600 baud with the tick
 * held off: meanwhile it keeps draining the serial.device receivers (3-byte FIFOs). The heartbeat does not wait:
 * its 400 characters took 0.4 s, in which timer 2 (16 bits, 83.7 ms) went round, and every clock here lost that time
 * once in 5 s (seen on MAME, whose serial port takes its time as a Mac's does; qemu's takes none). */
static volatile u8 in_tick;
extern void macser_rx(void) __attribute__((weak));
#ifndef RELEASE
static void putc1(u32 ctl, u32 dat, char c)
{
	int n = 20000, ch = (ctl & 2) ? 0 : 1;
	if (scc_dead[ch]) return;
	while (!(*(volatile u8 *)ctl & 4) && --n) if (in_tick && macser_rx) macser_rx();
	if (!n) { if (++scc_to[ch] >= 4) scc_dead[ch] = 1; return; }
	scc_to[ch] = 0;
	*(volatile u8 *)dat = (u8)c;
}
/* RAM log: the console text without CRs in a ring at blog_buf (link.ld, outside the loaded image),
 * blog_pos = characters so far; cart/bootlog.c writes it to S:Boot.log once DOS is up. Kept whether
 * or not the serial console is on. */
extern u8 blog_buf[];
volatile u32 blog_pos;
static void blog_put(char c)
{
	/* callers run in user and supervisor mode (no SR access): an interrupt between the read and the
	 * increment of blog_pos can overwrite one character, which a log tolerates */
	if (c == '\r') return;
	blog_buf[blog_pos++ & (BLOG_SIZE - 1)] = (u8)c;
}
/* both ports set up (real Mac): console on the printer port (B); the modem port (A) belongs to
 * serial.device (cart/devices/serial.c). Otherwise (qemu -kernel bench) channel A. HWINFO[48]
 * bits 0-1 = 1 (boot selector; layout in serial.c): console off, the SCC is left alone and both
 * ports belong to serial.device. */
static __attribute__((noinline, optimize("Os"))) void putc2(char c)
{
	u32 p = dual_scc ? scc : scc + 2;
	putc1(p, p + 4, c);
}
/* The heartbeat's text goes into the RAM log alone and from there to the console, a character a tick when the port takes one.
 * Text of anyone else meanwhile sends what is left first, so the order stays. */
static u8 con_late;
static volatile u32 con_pos, con_end;           /* RAM log positions: the next character to send, the end */
static __attribute__((noinline, optimize("Os"))) void con_send(u32 e)          /* up to position e */
{
	u32 p = con_pos;
	con_pos = e;                             /* first: a tick in the loop then has nothing left to send */
	for (; p != e; p++) {
		char c = (char)blog_buf[p & (BLOG_SIZE - 1)];
		if (c == '\n') putc2('\r');
		putc2(c);
	}
}
static __attribute__((noinline, optimize("Os"))) void putc_(char c)
{
	blog_put(c);
	if (!scc || cons_off || con_late) return;
	if (con_pos != con_end) con_send(con_end);
	putc2(c);
}
__attribute__((noinline)) void puts_(const char *s) { while (*s) { if (*s == '\n') putc_('\r'); putc_(*s++); } }
__attribute__((noinline)) void hex(u32 v, int n) { static const char h[] = "0123456789abcdef"; while (n--) putc_(h[(v >> (4 * n)) & 15]); }
/* f, its characters 1-8 each replaced by the next argument in that many hexadecimal digits, 14 by one that is a text, 15 by one in decimal */
__attribute__((noinline, optimize("Os"))) void logf_(const char *f, ...)
{
	__builtin_va_list a;
	char b[2] = { 0, 0 };
	__builtin_va_start(a, f);
	while ((b[0] = *f++)) if (b[0] <= 8) hex(__builtin_va_arg(a, u32), b[0]); else if (b[0] == 15) dec_(__builtin_va_arg(a, u32)); else puts_(b[0] == 14 ? __builtin_va_arg(a, const char *) : b);
	__builtin_va_end(a);
}
#else
#endif
static u32 be32(const u8 *p) { return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | p[3]; }

/* BI_COMMAND_LINE (qemu -append; Linux uapi/asm/bootinfo.h tag 7, a NUL-terminated string) of the -kernel bench:
 * the text after key in the record at p (its tag and size first), or 0 */
static COLD const u8 *bi_arg(const u8 *p, const char *key)
{
	u32 n = ((u32)p[2] << 8) | p[3], i, k;
	for (i = 4; i < n && p[i]; i++) {
		for (k = 0; key[k] && i + k < n && p[i + k] == (u8)key[k]; k++) ;
		if (!key[k]) return p + i + k;
	}
	return 0;
}

static COLD void bootinfo(void)
{
	const u8 *p = (const u8 *)MM_BOOTINFO;          /* vecs_early's copy (qemu's at $1000000 is fast RAM now) */
	int n;
	for (n = 0; n < 64; n++) {
		u16 tag = (u16)((p[0] << 8) | p[1]), size = (u16)((p[2] << 8) | p[3]);
		const u8 *d = p + 4;
		if (tag == 0 || size < 4) break;
		if (tag == 0x8001) fb = be32(d);
		if (tag == 0x8002) fbdepth = be32(d);
		if (tag == 0x8003) fbrow = be32(d);
		if (tag == 0x8004) { u32 v = be32(d); fbw = v & 0xffff; fbh = v >> 16; }
		if (tag == 0x8006) scc = be32(d);
		if (tag == 0x0005) {                                         /* BI_MEMCHUNK: addr, size */
			if (!ram_size) ram_size = be32(d + 4);
			ck_add(be32(d), be32(d + 4));
		}
		/* BI_COMMAND_LINE (bi_arg): "chipset=ocs", "chipset=ecs" or "chipset=aga" presents that chip set on the
		 * -kernel bench, as the boot settings do on a Mac (boot_settings, HWINFO[17] bits 0-1); the string
		 * ends with a NUL, at which a comparison stops */
		if (tag == 0x0007 && (d = bi_arg(p, "chipset=")) != 0) {
			if (d[1] == 'c' && d[2] == 's') {
				if (d[0] == 'o') chip_select(0);
				if (d[0] == 'e') chip_select(1);
			}
			if (d[0] == 'a' && d[1] == 'g' && d[2] == 'a') chip_select(2);
		}
		/* "agnus=ntsc": an NTSC Agnus (vecs_init: agnus_boot) */
		if (tag == 0x0007 && bi_arg(p, "agnus=ntsc")) chip_ntsc = 1;
		p += size;
	}
}

static void scc_init(void)
{
	volatile u8 *ctl = (volatile u8 *)(scc + 2);
	static const u8 seq[] = { 9, 0x80, 4, 0x44, 3, 0xc1, 5, 0x6a, 11, 0x50, 12, 10, 13, 0, 14, 1 };
	unsigned i;
	(void)*ctl;
	for (i = 0; i < sizeof seq; i++) *ctl = seq[i];
}

/* ---- virtual CIA v0 ----
 * The registers are memory cells the tick (VIA1 timer 1: T1_PER, ev_set) keeps up to date. With the MMU on, every access
 * of Amiga code to the two CIA pages traps (chip.c): a read of a timer, a TOD, ICR or a control register counts up to now first
 * (cia_live), a write too, before it acts; every write arrives in cia_write(), so the 8520's write semantics hold
 * however often or with whatever value a register is written (8520 data sheet, interval timers;
 * HRM 8520 timers; WinUAE cia.cpp):
 *  - TxLO/TxHI writes go to the latch (reset value $FFFF); a TxHI write loads the counter from the
 *    latch when the timer is stopped, and in one-shot mode (RUNMODE, bit 3) always, starting it
 *    (START then reads back 1). A running continuous timer keeps counting: the counter cells get
 *    their count back.
 *  - FORCE LOAD (CRA/CRB bit 4, a strobe that reads back 0) loads the counter from the latch.
 *  - A timer counts while START (bit 0) is set, and only then: clearing START stops it and the
 *    counter holds its value. (Before, a write was inferred from a changed cell, and a stopped timer
 *    went on counting: a one-shot timer restarted with the count it held was never seen to restart.)
 *  - The count after 0 sets the pending ICR flag and reloads the counter from the latch; a one-shot
 *    timer then stops (START cleared). The period is latch + 1 counts (Minimig cia_timera.v "underflow =
 *    zero & start & count"). A timer that stands at 0 has not told its underflow: timer.device's
 *    ReadEClock adds $10000 for a pending one, so told at 0 the time was a period (92 ms) ahead there
 *    and the next reading below it (WolfPac divides by the frames a second worked out from it).
 *  - ICR writes set or clear mask bits (bit 7 SET/CLR) at once; the cell keeps the read value.
 *  - CIA-A PRA/DDRA writes: the input bits read the pins at once (pra_apply).
 *  - SDR with SPMODE (CRA bit 6) set: the byte goes out at half of timer A's underflow rate, and ICR's SP flag comes after
 *    the 8th pulse of CNT, 16 underflows (HRM appendix F, "Serial Shift Register (SDR)", Output Mode). One written before
 *    that flag follows without a gap. SPMODE cleared ends both.
 * The timers count the E-clock (709379 Hz) from VIA T2 time, at most CIA_STEP counts at a time
 * (cia_count). */
struct ciat { u8 run, ser; u16 last, lat; };      /* ser (timer A): underflows to the end of the bytes in SDR's shift register and in SDR */
static struct ciat ta_a = { 0, 0, 0, 0xffff }, tb_a = { 0, 0, 0, 0xffff }, ta_b = { 0, 0, 0, 0xffff }, tb_b = { 0, 0, 0, 0xffff };

/* A timer whose count v is passed by dec counts. One-shot: reload and stop. Continuous: its period is lat + 1, one count
 * of it at 0. The underflows << 16 | the count. Not inlined: rare, and tick_timer is in the cartridge eight times */
static __attribute__((noinline, optimize("Os"))) u32 tick_under(volatile u8 *cr, struct ciat *t, u8 *pend, u8 flag, u32 dec, u32 v)
{
	u32 p = t->lat + 1u, over = dec - v - 1, un = 1;
	if (*cr & 0x08) { t->run = 0; *cr &= (u8)~1; v = t->lat; }
	else { un = over / p + 1; v = t->lat - over % p; }
	*pend |= flag;
	if (t->ser) {                                               /* a byte's end, SP: ser passes 16 or comes to 0 */
		u32 s = t->ser > un ? t->ser - un : 0;
		if (!s || (t->ser > 16 && s <= 16)) *pend |= 0x08;
		t->ser = (u8)s;
	}
	return un << 16 | v;
}
/* Timer B on timer A's underflows, ua of them: it stands at 0 until the next one, which is its own underflow; the first comes
 * after count + 1, as the later ones (Minimig cia_timerb.v "underflow = zero & start & count"; WinUAE cia.cpp
 * CIA_update_check, "timer == 0 && (cr & (CR_INMODE | CR_INMODE1))") */
static __attribute__((noinline, optimize("Os"))) void tick_casc(volatile u8 *lo, struct ciat *t, u8 *pend, u32 v, u32 ua)
{
	if (v < ua) {
		*pend |= 0x02;
		if (lo[0x900] & 0x08) { t->run = 0; lo[0x900] &= (u8)~1; v = t->lat; }
		else v = t->lat - (ua - v - 1) % (t->lat + 1u);
	} else v -= ua;
	t->last = (u16)v; lo[0] = (u8)v; lo[0x100] = (u8)(v >> 8);
}
/* inlined: four calls a tick, whose arguments each cost more than a running timer's count. inm: the control register's INMODE
 * bits, ua timer A's underflows for a timer B that counts them (cia_count); returned: the underflows of this timer */
static inline __attribute__((always_inline)) u32 tick_timer(volatile u8 *lo, volatile u8 *hi, volatile u8 *cr, struct ciat *t, u8 *pend, u8 flag, u8 inm, u16 dec, u32 ua)
{
	u16 v = (u16)((*hi << 8) | *lo);
	u8 c = *cr;
	u32 un = 0;
	if (c & (0x10 | inm)) {                                     /* one test for both in the running case */
		if (c & 0x10) { v = t->lat; c &= (u8)~0x10; *cr = c; }  /* FORCE LOAD (cia_write handles it at once) */
		if (c & inm) {
			if ((c & inm & 0x40) && (c & 0x01)) { t->run = 1; tick_casc(lo, t, pend, v, ua); return 0; }
			dec = 0;
		}
	}
	t->run = c & 0x01;                                          /* START clear: stopped, the counter holds */
	if (t->run) {
		if (v < dec) {
			un = tick_under(cr, t, pend, flag, dec, v); v = (u16)un; un >>= 16;
		} else {
			v = (u16)(v - dec);
		}
		*lo = (u8)v; *hi = (u8)(v >> 8);
	}
	t->last = v;
	return un;
}

/* a write by Amiga code to timer register lo/hi of timer t (control register cr): the byte w is in
 * the cell now; latch, counter and START as an 8520 has them after that write */
static void timer_write(volatile u8 *lo, volatile u8 *hi, volatile u8 *cr, struct ciat *t, int is_hi, u8 w)
{
	u16 cnt = t->last;
	u8 c = *cr;
	t->lat = is_hi ? (u16)((t->lat & 0x00FF) | (w << 8)) : (u16)((t->lat & 0xFF00) | w);
	if (is_hi && (!(c & 0x01) || (c & 0x08))) {
		cnt = t->lat;
		if (c & 0x08) { *cr = (u8)(c | 0x01); t->run = 1; }
	}
	*lo = (u8)cnt; *hi = (u8)(cnt >> 8);
	t->last = cnt;
}

/* CIA-A PRA bits 7-6 (/FIR1, /FIR0) are inputs from the game ports. A write to PRA lands in the
 * cell, bits 7-6 included, and a program that turns a fire line into an output, drives it and turns
 * it back into an input (the CD32 pad clocking of lowlevel.library ReadJoyPort: bset ddra, bclr/bset
 * pra, bclr ddra, then it reads the fire button) left its last output level there, where a real
 * 8520 reads the pin again (pull-up: released): with the joystick layer off, port 2's fire bit read
 * "pressed" until the next tick. pra_apply puts the pin levels back: on every tick, and at once
 * after each PRA/DDRA write (cia_write). Output bits (DDRA set) keep what the program wrote. The register's other
 * addresses ($BFE003 to $BFE0FF) get the value at their read (chip.c cia_rd_regs). */
u8 pra_pins = 0xC0;                     /* /FIR1, /FIR0 pin levels (1 = released) */
/* Bits 5-2 (/RDY, /TK0, /WPRO, /CHNG) are the floppy drive lines (cart/floppy/drive.c fd_pra), high
 * without the floppy model. Bits 1-0 (/LED, OVL) are outputs. */
extern u8 fd_pra(void) __attribute__((weak));
void pra_apply(void)
{
	u8 ddr = CIAA(2), pins = (u8)(pra_pins | (fd_pra ? fd_pra() : 0x3C)), p = CIAA(0);
	CIAA(0) = (u8)((p & ddr) | (pins & ~ddr & 0xFC) | (p & ~ddr & 0x03));
}

/* TOD counters and alarms (8520 data sheet "Time of Day clock"; HRM 8520 "Alarm"): CIA-A counts the
 * 50 Hz power-line tick (A2000 J300 default) from VIA time, CIA-B counts HSYNC (one per line of the beam).
 * A write to TODHI/TODMID/TODLO sets the alarm when CRB bit 7 (ALARM) is set, else the counter;
 * a counter write to TODHI stops the count until TODLO is written. The counter reaching the alarm
 * value raises ICR ALRM (bit 2). The cells show the counter; the alarm lives here.
 * Users: timer.device keeps the system time as CIA-A TOD ticks x 20 ms (timer/main.asm SetTOD,
 * vblank.asm GetSTTOD) and sets the alarm to $001000 (main.asm "start the counters"), whose
 * interrupt folds the count into TD_SYSTIME and clears the counter (TOD_Int, TODIncSTTOD);
 * graphics' QBSBlit and some loaders wait for a CIA-B alarm.
 * Read latch (HRM appendix F "Time of Day Clock": all TOD registers latch on a read of TODHI and stay
 * latched until after a read of TODLO; the clock counts on meanwhile): while lat is set the cells
 * hold what they showed and the count goes on in cnt. A read of TODHI latches (tod_hi), one of TODLO
 * frees the latch after it (tod_free; both chip.c, at the read's trap), a write to the TOD too. timer.device's
 * ReadTOD takes cnt itself (patch_cia_reads). */
struct ciatod { u32 cnt, alarm, room; u8 halt, pad[3]; };
static struct ciatod tod[2];
static u8 tod_lat[2];                             /* the read latch: TODHI read, TODLO not yet */
static u32 toda_acc;
#define TOD_FN __attribute__((noinline, optimize("Os")))
/* the cells show the count; room: the counts tod_count may take with TODLO's cell alone (no carry, not the alarm's,
 * neither latched nor stopped) */
static TOD_FN void tod_cells(int b)
{
	struct ciatod *t = &tod[b];
	volatile u8 *c = b ? ciab_p : ciaa_p;
	u32 v = t->cnt, r = 0, a;
	c[0x800] = (u8)v; c[0x900] = (u8)(v >> 8); c[0xA00] = (u8)(v >> 16);
	if (!tod_lat[b] && !t->halt) {
		r = 0x100 - (v & 0xFF);
		a = ((t->alarm - v - 1) & 0xFFFFFF) + 1;
		if (a < r) r = a;
	}
	t->room = r;
}
/* the latch freed, the count shown (also after a TODLO read: chip.c trace_c) */
TOD_FN void tod_free(int b) { tod_lat[b] = 0; tod_cells(b); }
TOD_FN void tod_hi(int b) { if (!tod_lat[b]) { tod_lat[b] = 1; tod_cells(b); } }
static TOD_FN void tod_write(int b, u32 reg, u8 v)
{
	struct ciatod *t = &tod[b];
	u32 sh = (reg - 8) * 8, al = (b ? ciab_p : ciaa_p)[0xF00] >> 7, *w = &t->cnt + al;   /* CRB ALARM: alarm */
	*w = (*w & ~(0xFFu << sh)) | ((u32)v << sh);
	if (!al && !(reg & 1)) t->halt = reg == 10;     /* TODHI stops the count, TODLO starts it */
	tod_free(b);
}
/* n counts that leave no room: the alarm, a carry, the latch */
static TOD_FN void tod_slow(int b, u32 n, u8 *pend)
{
	struct ciatod *t = &tod[b];
	u32 was = t->cnt;
	if (t->halt || !n) return;
	if (((t->alarm - was - 1) & 0xFFFFFF) < n) *pend |= 0x04;     /* ICR ALRM: the alarm value among the counts */
	t->cnt = (was + n) & 0xFFFFFF;
	if (!tod_lat[b]) tod_cells(b);
}
/* n counts of TOD b (b constant): while there is room TODLO's cell alone */
static inline __attribute__((always_inline)) void tod_count(int b, u32 n, u8 *pend)
{
	struct ciatod *t = &tod[b];
	if (n < t->room) { t->room -= n; t->cnt += n; (b ? ciab_p : ciaa_p)[0x800] = (u8)t->cnt; }
	else tod_slow(b, n, pend);
}
static u8 pend_a, pend_b;
/* the tick's and cia_live's counts: CIA-B nb lines, CIA-A na 50 Hz counts; one call (HWProbe SPEED "Tick cost") */
static __attribute__((noinline)) void tod_ticks(u32 nb, u32 na) { tod_count(1, nb, &pend_b); tod_count(0, na, &pend_a); }

static u8 mask_a, mask_b;                         /* ICR's mask, exact: every write to a CIA page traps (cia_write) */
static u8 deliv_a, deliv_b;                       /* the interrupt was taken for the flags pending, ICR not read since */
static u32 keys_delivered;
/* The keyboard's side of its line, in VIA clocks (783360 a second). It sends a code and holds the next one until the
 * computer shakes hands, SPMODE of CIA-A's CRA set and cleared again (HRM 8, "Keyboard Communication"); a code takes it 480 us (HRM G: 60 us a
 * bit). Without a handshake it is out of sync after 143 ms (KEY_SYNC) and later sends the code again that nobody acknowledged (HRM G): here a
 * code whose SP flag nobody has read stays, and the 143 ms to the next one begin with the read */
#define KEY_CODE 576                              /* 480 us and the tick begun */
#define KEY_SYNC 112020
static u32 key_wait;                              /* clocks to the next code; they stand while SPMODE is set */
static u8 key_ack;                                /* a handshake since the last code */
void icr_out(int ipl);
static void ev_cia(int now);

/* a read of ICR by code at ipl, at its trap, counted up to now (chip.c cia_rd_regs): the flags it reads are cleared, as the
 * read-clear stubs (cart.S) do for the Kickstart's reads. A flag whose interrupt that code lets through is not for it: an Amiga takes the
 * interrupt at the flag, before the read, and the handler reads the flag; here it comes with the next tick. After the
 * instruction icr_out shows what is left. */
__attribute__((optimize("Os"))) void cia_icr_read(int b, int ipl)
{
	u8 *pend = b ? &pend_b : &pend_a, *deliv = b ? &deliv_b : &deliv_a, m = b ? mask_b : mask_a, v = *pend;
	if (!*deliv && ipl < (b ? 5 : 2) && (intena & 0x4000) && (intena & (b ? 0x2000 : 0x0008))) v &= (u8)~m;
	*deliv = 0;
	*pend &= (u8)~v;
	(b ? ciab_p : ciaa_p)[0xD00] = (u8)(v | (v & m ? 0x80 : 0));
}

/* floppy drive lines (cart/floppy/drive.c): CIA-B PRB outputs, the index pulse; weak: optional */
extern void fd_prb(u8 out) __attribute__((weak));
extern u8 fd_tick(u32 via_clocks, int nest) __attribute__((weak));
extern void fd_bytr(u32 fa) __attribute__((weak));
extern void fd_reserve(int (*mapped)(u32 lo, u32 hi), void (*res)(u32 lo, u32 hi)) __attribute__((weak));

/* chip.c, after a write by Amiga code to CIA b (0 = A, 1 = B) register reg; v = the byte written
 * (in the cell now), the timers and TODs counted up to it. Runs at IPL 7 (access-fault/trace handlers): no tick in between. */
__attribute__((optimize("Os"))) void cia_write(int b, u32 reg, u8 v)
{
	volatile u8 *c = b ? ciab_p : ciaa_p;
	struct ciat *ta = b ? &ta_b : &ta_a, *tb = b ? &tb_b : &tb_a;
	u8 *mask = b ? &mask_b : &mask_a;
	if (reg < 4 && (reg ^ (u32)b) & 1) { par_write(b, reg, v); return; }   /* the parallel port (adb.c) */
	switch (reg) {
	case 0: case 2:
		pra_apply(); if (pad_mode) pad_clock();   /* the CD32 pad's clock: PRA bit 7 (adb.c) */
		break;
	case 1: case 3:                              /* CIA-B PRB: floppy lines */
		if (fd_prb) fd_prb((u8)(c[0x100] | (u8)~c[0x300]));
		break;
	case 8: case 9: case 10: tod_write(b, reg, v); break;
	case 4: timer_write(&c[0x400], &c[0x500], &c[0xE00], ta, 0, v); break;
	case 5: timer_write(&c[0x400], &c[0x500], &c[0xE00], ta, 1, v); break;
	case 6: timer_write(&c[0x600], &c[0x700], &c[0xF00], tb, 0, v); break;
	case 7: timer_write(&c[0x600], &c[0x700], &c[0xF00], tb, 1, v); break;
	case 12: if (c[0xE00] & 0x40 && ta->ser <= 16) ta->ser += 16; break;     /* sent, or next behind the byte on its way */
	case 13:
		if (v & 0x80) *mask |= (u8)(v & 0x1f); else *mask &= (u8)~(v & 0x1f);
		icr_out(6);                              /* reads give the flags, not the mask; one enabled now raises its interrupt */
		break;
	case 14: case 15:
		if (v & 0x10) {                          /* FORCE LOAD strobe */
			struct ciat *t = reg == 14 ? ta : tb;
			u32 o = reg == 14 ? 0x400 : 0x600;
			c[o] = (u8)t->lat; c[o + 0x100] = (u8)(t->lat >> 8); t->last = t->lat;
			c[reg * 0x100] = (u8)(v & ~0x10);
		}
		if (!(v & 0x01)) (reg == 14 ? ta : tb)->run = 0;
		if (reg == 14 && !(v & 0x40)) ta->ser = 0;
		if (reg == 14 && !b && (v & 0x40) && !key_ack) { key_ack = 1; key_wait = KEY_CODE; }   /* the keyboard's handshake begun */
		break;
	}
	/* a timer's latch while it stands still sets no event */
	if (reg > 3 && intena & (b ? 0x2000 : 0x0008) && (reg > 7 || c[reg < 6 ? 0xE00 : 0xF00] & 1)) ev_cia(reg == 13);
}

void vecs_render(void);
#ifdef RNDCHECK
static int clut_direct;
/* make RNDCHECK=1: every 8th render that left rows as they were is drawn whole again from the same memory, twice, and the
 * rows' colours compared. On the console: rows unlike, the first one, its first byte column unlike, the bytes there before and after, rows
 * that the two full redraws draw unlike (then no fault of the render before), its way (1 new buffer, 2 scrolled, 3 idle, 0
 * lines), clut_direct, the new buffers so far. Not compared when the display itself is
 * another in the redraw (rnd_chkoff counts them): ticks nest in a render, and the copper's move of COP1LC to the next frame's list in
 * one (Alien Breed II's laced title) makes the redraw show the other list. Every 16 checks a line "[rndchecks] n unlike m", with the checks by way */
#define RC_COLD __attribute__((noinline, optimize("Os")))
static u8 rnd_force, *rnd_copy;                  /* exec memory (sig_alloc): the frame buffer's rows */
u32 rnd_chk, rnd_chkbad, rnd_chkrow, rnd_chkoff;
static u32 rnd_chkw[4];                          /* the checks by the render's way */
static u32 *clut_cur;
/* the four pixels of 8 bits show other colours (the copy's CLUT behind its rows) */
static RC_COLD int rnd_colcmp(u32 c, u32 q)
{
	u32 *cl = (u32 *)(rnd_copy + fbw * fbh);
	int i;
	if (fbdepth != 8) return 1;
	for (i = 0; i < 32; i += 8) if (cl[(c >> i) & 255] != clut_cur[(q >> i) & 255]) return 1;
	return 0;
}
static RC_COLD u32 rnd_rowcmp(u32 *v)           /* rows unlike the copy; the copy made again */
{
	u32 y, i, k, n = fbw * fbdepth / 32, b = 0;
	for (y = 0; y < fbh; y++) {
		u32 *q = (u32 *)(fb + y * fbrow), *c = (u32 *)rnd_copy + y * n;
		for (i = k = 0; i < n; i++) if (q[i] != c[i]) { if (rnd_colcmp(c[i], q[i]) && !k++) { if (!b++ && v) { v[1] = y; v[2] = i * 4; v[3] = c[i]; v[4] = q[i]; } } c[i] = q[i]; }
	}
	for (i = 0; i < 256; i++) ((u32 *)(rnd_copy + fbw * fbh))[i] = clut_cur[i];
	return b;
}
static u32 last_sig, rnd_dsig;                   /* the display drawn last: its setup, its colours */
static u8 fld_c;
static RC_COLD void rnd_check(void)
{
	extern u32 rnd_full, rnd_flip, rnd_scroll, rnd_idle;
	static u32 was, n, sc, id, fl;
	const u8 f = fld_c;
	u32 v[9], s[2], i, w = rnd_flip != fl ? 1 : rnd_scroll != sc ? 2 : rnd_idle != id ? 3 : 0;
	sc = rnd_scroll; id = rnd_idle; fl = rnd_flip;
	if ((rnd_full != was && w != 1) || RTGINFO[6]) { was = rnd_full; return; }
	if (++n & 7 || !rnd_copy) return;
	(void)rnd_rowcmp(0);
	s[0] = last_sig; s[1] = rnd_dsig;
	rnd_force = 1; vecs_render(); v[0] = rnd_rowcmp(v);
	if (s[0] != last_sig || s[1] != rnd_dsig || f != fld_c) { rnd_force = 0; was = rnd_full; rnd_chkoff++; return; }
	if (v[0]) {
		vecs_render(); v[5] = rnd_rowcmp(0); v[6] = w; v[7] = (u32)clut_direct; v[8] = rnd_flip;
		puts_("[rndcheck]"); for (i = 0; i < 9; i++) { puts_(" "); hex(v[i], i == 3 || i == 4 ? 8 : 4); } puts_("\n");
		rnd_chkrow = v[1]; rnd_chkbad++;
	}
	rnd_force = 0; was = rnd_full; rnd_chkw[w]++;
	if (!(++rnd_chk & 15)) { logf_("[rndchecks] \004 unlike \004 other display \004 ways", rnd_chk, rnd_chkbad, rnd_chkoff); for (i = 0; i < 4; i++) { puts_(" "); hex(rnd_chkw[i], 4); } puts_("\n"); }
}
#endif
static void rnd_alloc(void), sig_alloc(void), mb_alloc(void);
static void fill_screen(u16 c12);
static void clut_rgb332(void);
int clut_own;                       /* 8-bit DAFB video: the cartridge loads the CLUT itself */

/* ---- per-tick service, called from l6_handler at IPL 6 ----
 * Returns the INTREQ bit to dispatch into exec now (5 VERTB, 3 PORTS, 13 EXTER), or -1. */
#define T1_LATCH 200u                   /* VIA1 timer 1 with no event set: a tick every T1_PER clocks (258 us, 3878 a second) */
#define T1_PER   (T1_LATCH + 2)         /* the counter goes from the latch to -1 */
#define EV_MIN   39u                    /* 50 us: no event's tick comes nearer to the clock's present (ev_set) */
enum { EV_CIA, EV_BEAM, EV_AUD, EV_BLIT, EV_N };        /* the events' sources (ev_next) */
static u8 ev_new = (1 << EV_N) - 1;     /* bit n: source n's next event is to be worked out again */
static u16 vpos_c;
static u8 vbl_pend;
u16 t2_last = 0xffff;
static u32 t2_acc, cia_acc;         /* t2_acc: VIA clocks x 65536 into the current line (below beam_lq) */
static volatile u32 clk_c;          /* VIA clocks up to t2_last: the ticks' sum (clk_now) */

/* The beam (HRM hard_c "New BEAMCON0 Register", "Multi-Sync and Bi-Sync Monitors"; hard_2 "Vertical Beam
 * Position", "Using the Copper In Interlaced Mode"). Fixed PAL: 227 colour clocks a line, 50.135 VIA clocks
 * (227 / 3546895 s: 15625.1 lines a second), 312 lines a short field and 313 a long one: 49.92 Hz. A field is long while VPOSR LOF
 * is set, with LACE or without; LACE only toggles LOF at each field's end (Commodore's Agnus specification 390544,
 * "FAT AGNUS, 8375", sheet 43, figure 17: interlace long field 313 lines, short field 312, NTSC 263 and 262, "In
 * non-interlace mode the system may default at either long or short field"). Graphics keeps it long without LACE
 * (3.1 graphics/c/cpwrup.c MakeLongFrame, c/misc.asm: VPOSW with LOF set), and LOF is set here from the start (lof), so a field has 313 lines (PAL) and 263 (NTSC) without LACE, as WinUAE has (custom.cpp: a field
 * ends at maxvpos + lof_store; docs/cartridge.md "The beam"). With an ECS or AGA Agnus presented (chip_ecs)
 * BEAMCON0 sets it: PAL (bit 5) clear gives NTSC's 262 lines a short field; VARBEAMEN (bit 7) gives HTOTAL + 1
 * colour clocks a line and VTOTAL + 1 lines a field, one more only in a long interlaced field (hard_c VTOTAL: "the
 * number of lines in a field(+1)", laced "the long field (+2)"; WinUAE custom.cpp init_beamcon0, b6d970ca: maxvpos =
 * vtotal + 1, maxhpos = htotal + 1, and a field of maxvpos + lof_store lines laced or not).
 * A colour clock is 1/3,546,895 s ([HRM] hard_5 "the clock constant"), 115793/524288 VIA clocks (+2 ppm). The
 * Agnus a PAL Amiga resets to has BEAMCON0 $0020 (WinUAE custom.cpp 6953), so the beam starts PAL; OCS has no
 * BEAMCON0 and stays PAL. An NTSC Agnus (chip_ntsc, agnus_live) has the NTSC crystal: a colour clock of 1/3,579,545 s
 * (HRM hard_2 "One horizontal count takes one cycle of the system clock", 14342/65536 VIA clocks), BEAMCON0 $0000 at
 * reset (custom.cpp 6953) and OCS's fixed beam NTSC; the fixed NTSC beam's lines alternate long and short (hard_2
 * "There are alternating long and short lines"), 227.5 colour clocks each on average. BEAMCON0 takes effect when written (chip.c custom_write: beam_set); HTOTAL and VTOTAL
 * are plain registers whose cells beam_set reads, and again at each frame's start while VARBEAMEN is set
 * (graphics' vertical blank server writes VTOTAL every frame: graphics/c/misc.asm _vbasm). A frame lasts at
 * least 1/300 s (WinUAE custom.cpp 2110-2116 limits its frame rate to 10-300 Hz): VTOTAL raised to that if
 * lower; HTOTAL below 15 is taken as 15. BEAMCON0 bit 15 (without a use in hard_c) beside VARBEAMEN scales the time
 * unit: a line lasts HSSTRT / 256 VIA clocks, its HTOTAL + 1 colour clocks with it (a value below 256 is taken as a sync
 * position: not scaled). Only the Mac display's monitor driver sets it (monitor/macchipset.c line_time: VERTB at the Mac
 * display's frame rate where the totals have a lower one); graphics writes both from its MonitorSpec. Users: VPOSR/VHPOSR
 * (V8-V10, H), VERTB, the copper's lines (copper_run, cop_lines), CIA-B TOD (HSYNC: the lines). */
#define CC_PAL(n) ((n) * 115793u >> 3)   /* n PAL colour clocks in VIA clocks x 65536 */
u32 beam_lq = CC_PAL(227);          /* VIA clocks x 65536 a line */
u32 beam_own = CC_PAL(227);         /* the same with the Amiga's colour clock: beam_lq unless scaled (render_line, paula.c rates) */
static u16 beam_hcc = 227;          /* colour clocks a line */
static u16 beam_lines = 312;        /* lines of a short field */
static u16 frame_lines = 313;       /* lines of the frame the beam is in (LOF is set from the start: a long one) */
static u8 beam_pal = 1;             /* the fixed PAL beam: frames_c is its frame count */
static u8 beam_var;                 /* VARBEAMEN: a long field has a line more only when laced */
static u16 beam_said;
static u32 ln_n;                    /* lines the renderer's per-line tables have room for (0: none), */
u8 ln_due;                          /* fewer than the beam has: ln_fit takes larger ones */
static u32 vbl_n;                   /* frames of the beam (VERTB), for render_cur */
/* Display Updates Automatic (render_div UPD_AUTO, autocfg.h): the mean render time (VIA T2 clocks, as rnd_clk) of
 * each AU_RENDERS renders decides what is drawn: above AU_TOP 2 frames of 5 (render_cur 5), above AU_UP 2 of 3 at most (3), below AU_DOWN every
 * frame (1), between them it stays, but for 2 of 5 below AU_UP, which goes to 2 of 3 (frame_end). A frame of the 50 Hz beam is 15692 VIA clocks; AU_TOP is
 * three quarters of it, AU_UP a half, AU_DOWN a quarter: a render of fewer frames takes at least as long as one of every frame (changes add up),
 * so a steady load stays where it went (docs/bootmenu.md "Display Updates Automatic": the measured values). */
#define AU_RENDERS 8
#define AU_TOP     11770
#define AU_UP      7800
#define AU_DOWN    3900
static u32 rnd_f, rnd_gap;          /* the last render's frame (vbl_n), and how many after the one before */
static u32 au_clk, au_n;
/* the lines of a frame the renderer goes through: a variable beam's long field (VARBEAMEN), MAXLN at most; else 312 (PAL
 * and NTSC frames) */
#define LN_PAL 312u
#define MAXLN 1024u
static __attribute__((noinline, optimize("Os"))) u32 beam_nl(void)
{
	u32 n = beam_var ? beam_lines + 1u : 0;
	return n <= LN_PAL ? LN_PAL : n < MAXLN ? n : MAXLN;
}
__attribute__((noinline, optimize("Os"))) void beam_set(void)
{
	u16 bc = chip_ecs ? CR(0x1DC) : chip_ntsc ? 0x0000 : 0x0020;
	u32 hcc = 227, lines = bc & 0x20 ? 312 : 262, lq, lmin;
	if (bc & 0x80) {
		hcc = (CR(0x1C0) & 0xFF) + 1u;
		lines = (CR(0x1C8) & 0x7FF) + 1u;
		if (hcc < 16) hcc = 16;                 /* a copper line of 8 cycles at least (cop_lines) */
	}
	lq = chip_ntsc ? (hcc * 2u + !(bc & 0xA0)) * 14342u >> 1 : CC_PAL(hcc);
	beam_own = lq;
	if ((bc & 0x8080) == 0x8080 && CR(0x1DE) >> 8) lq = (u32)CR(0x1DE) << 8;
	lmin = (783360u / 300u << 16) / lq + 1u;
	if (lines < lmin) lines = lmin;
	if (lq == beam_lq && lines == beam_lines && hcc == beam_hcc && beam_var == !!(bc & 0x80) && beam_pal == ((bc & 0xA0) == 0x20)) return;
	ev_new |= 1 << EV_BEAM;
	beam_lq = lq; beam_hcc = (u16)hcc; beam_lines = (u16)lines;
	beam_var = !!(bc & 0x80); beam_pal = (bc & 0xA0) == 0x20;
	if (frame_lines < beam_lines || frame_lines > beam_lines + 1u) frame_lines = beam_lines;
	ln_due = ln_n && ln_n < beam_nl();
	if (beam_said < 16) {                       /* a program that switches the beam all the time: 16 lines */
		beam_said++;
		logf_("[vecs] beam: BEAMCON0 $\004, \017 lines of \017 colour clocks\n", bc, lines, hcc);
	}
}
/* the lines a frame that starts now has (the tick at the frame's start): a line more in a long field (LOF set), with
 * VARBEAMEN only when laced */
static inline __attribute__((always_inline)) u16 frame_len(u16 lofv)
{
	if (beam_var) beam_set();
	return (u16)(beam_lines + ((lofv & 0x8000) && (!beam_var || (CR(0x100) & 4))));
}

/* Mac-native devices: called every VIA tick with the elapsed VIA T2 clocks (783360 Hz). Weak: optional. */
extern void dev_tick(u32 via_clocks) __attribute__((weak));

u32 rnd_clk, rnd_rows, rnd_full, rnd_max;          /* render cost counters (VIA clocks, rows written, full redraws) */
u32 ticks_lost_c;                                   /* VIA1 timer 1 periods without a tick (the status overlay) */
/* the render's parts (diag.h D_RND_COPCLK ...): VIA clocks of the copper run and signatures and of the line
 * loop; rows the rolling band alone drew and their VIA clocks; lines gone through for sprites alone */
u32 rnd_copclk, rnd_lineclk, rnd_bandrows, rnd_bandclk, rnd_sprlines;
static u16 t2_now(void)
{
	u8 h1 = VIA1[vT2CH], l = VIA1[vT2CL], h2 = VIA1[vT2CH];
	if (h1 != h2) l = VIA1[vT2CL];
	return (u16)((h2 << 8) | l);
}
__attribute__((noinline)) u16 vecs_t2(void) { return t2_now(); }
/* The VIA clock now, at any IPL: the ticks' sum and what T2 has run since the last one. Right over any time in which a tick comes,
 * or at IPL 6 or 7 a read of the chips (cus_late), at least every 65536 clocks (84 ms, T2's wrap) */
__attribute__((noinline, optimize("Os"))) u32 clk_now(void)
{
	u32 c, t;
	do { c = clk_c; t = (u16)(*(volatile u16 *)&t2_last - t2_now()); } while (c != clk_c);
	return c + t;
}
static u32 clk_since(u32 t0) { return clk_now() - t0; }
/* the render's parts without the interrupts nested in it (diag.h D_RND_PART, RP_*): VIA clocks into each and the laps
 * that closed each (D_RND_PARTN); the line loop's parts only in a test build (make RNDLAPS=1: D_RND_LPARTS 1), whose laps
 * cost about 1.8 us each in qemu, three to ten a line */
#ifdef RNDLAPS
u32 rnd_part[RP_N], rnd_partn[RP_N];
static const u32 rnd_lparts = 1;
#define LLAP(n) rnd_lap(n)
#else
u32 rnd_part[RP_LEND], rnd_partn[RP_LEND];         /* the frame's parts only */
#define LLAP(n) ((void)0)
#endif
static u32 lap_t, lap_nest;                         /* the last lap of vecs_render: clk_now, rnd_part[RP_NEST] */
/* a lap of vecs_render: the VIA clocks since the last one into part n, less the nested ticks' clocks since (read with
 * the interrupts held, so that a tick falls wholly into one lap) */
static __attribute__((noinline, optimize("Os"))) void rnd_lap(int n)
{
	u16 sr;
	u32 now, ns, d;
	__asm__ volatile ("move.w %%sr,%0; ori.w #0x0700,%%sr" : "=d"(sr) :: "memory", "cc");
	now = clk_now(); ns = rnd_part[RP_NEST];
	__asm__ volatile ("move.w %0,%%sr" :: "d"(sr) : "memory", "cc");
	d = now - lap_t;
	ns -= lap_nest; lap_nest += ns;
	rnd_part[n] += d > ns ? d - ns : 0; rnd_partn[n]++;
	lap_t = now;
}
static u32 via_elapsed(void)
{
	u8 h1, l, h2;
	u16 now, d;
	h1 = VIA1[vT2CH]; l = VIA1[vT2CL]; h2 = VIA1[vT2CH];
	if (h1 != h2) l = VIA1[vT2CL];
	now = (u16)((h2 << 8) | l);
	d = (u16)(t2_last - now);
	t2_last = now;
	return d;
}

/* VPOSR/VHPOSR as the beam stands now: the tick's position plus the VIA clocks since that tick, read
 * when a program reads the custom page (chip.c acc_fault_c), possibly with interrupts masked for
 * longer than a tick. The tick's own state is left as it is. */
/* Copper writes to INTREQ ($09C; HRM "Copper": the copper writes registers $80 and up, and a MOVE
 * to INTREQ is how a copper list raises COPER or signals a program), to INTENA ($09A) and
 * DMACON ($096), which programs switch from their list at a line, to the blitter ($040-$07E: a list sets up the
 * registers and starts a blit with BLTSIZE, or BLTSIZV and BLTSIZH) and to Paula's audio channels ($0A0-$0DA:
 * AUDxLC, LEN, PER, VOL, DAT), to ADKCON ($09E) and, the last one of a list, to BPLCON3 (con3_see). The display model runs the list once per frame (copper_run); these moves take effect
 * when the beam reaches their line: in the tick as the line count passes them (ci_apply), and when a program reads
 * the custom page (beam_live); custom_write carries each out as a CPU write, so a BLTSIZE or BLTSIZH there starts the
 * blit at that line. The blitter's range is gated by COPCON CDANG (bit 1; the cell at $02E) as the manual has it:
 * on OCS the copper reaches $040-$07E only with CDANG set ([HRM] hard_2 "Control Register": "When CDANG is 0, these
 * registers cannot be written by the Copper"); on ECS and AGA it reaches $03E-$07E with CDANG clear and every
 * register with it set ([HRM] hard_c 663-668, COPCON). Two emulators differ from hard_c for ECS: WinUAE custom.cpp
 * test_copper_dangerous (b6d970ca) and MAME 0.289 agnus_copper.cpp (f34f0250) let the copper below $080 only with
 * CDANG set, on ECS as on OCS; the manual is followed here for the range. At a move it may not make the copper halts
 * until the next frame (cop_low, copper_run). The manual says nothing of that; both emulators do it, and Minimig's
 * agnus_copper.v ("the copper must halt until the next strobe or vertical blank"), and a graphics.library can
 * rely on it: one's vertical blank server sets COP2LC to the place behind the first list's end marker, where zeros stand
 * (MOVE to $000); read on from there, the structures behind gave a DMACON move that cleared DMAEN.
 * Each entry keeps the address of its move in the list, whose words are read when it is carried out: a
 * list that a program rewrites in place gives the values of the moment the beam reaches the line, and a move
 * whose instruction word changed meanwhile has the list read again, once: a program that writes a list anew each frame,
 * with a move more or less before it, moves it to another place.
 * WHDLoad restores the display through a copper list that ends with MOVE $8004,INTREQ and waits for
 * that bit at IPL 7. */
struct cim { u16 line, reg; u32 at; };   /* the line, the register with its place on the line in bits 15-9 (EV_AT), the address of the move's data word */
#define CI_ST 0x1FE                      /* reg: no move, a start of the copper by the CPU: its number in at (cop_s) */
#define CI_REG(m) ((m).reg & 0x1FEu)
static struct cslot *cl_s;               /* the two lists kept, in exec memory (rnd_alloc); none: no reuse */
static int cl_cur;                       /* the kept list in ev_buf and ci */
static u8 fld_c;                         /* the picture drawn last: 0 not interlaced, 1 the long field, 2 the short one */
static u32 cl_k[CL_K];                   /* the key of the list being read (cl_pick, cl_kept) */
static struct cim *ci;                   /* none before rnd_alloc: the list is not read then (copper_run) */
static int ci_n, ci_next, ci_max;
static u32 ci_lc = 1;                 /* the list the moves come from (cop_lc; 1: none, or it runs from another line now) */
/* the line after the last move carried out this frame (0: none): a list read again within its frame goes on there (ci_go).
 * By its place in ci it went wrong when the program had put a move in or taken one out meanwhile: Monkey Island's lists set
 * COP1LC on to the next and at the end back; the pair's first half was left out, and the frames after ran garbage. */
static int ci_done;
static u8 cop_sn, cop_sd;               /* the CPU's starts in the frame (cop_s), those that have come */
static int ci_sk;                       /* and behind so many of the line ci_done, which are made (ci_again) */
static __attribute__((noinline, optimize("Os"))) void ci_go(void)
{
	const struct cim *m = ci;
	int k = 0, n = ci_sk;
	if (cop_sd) {                                /* behind the last start that has come */
		for (; k < ci_n && !(CI_REG(*m) == CI_ST && m->at == cop_sd - 1u); k++) m++;
		if (k < ci_n) { k++; m++; } else { k = 0; m = ci; }
	}
	for (; k < ci_n && (m->line < ci_done || (m->line == ci_done && --n >= 0)); k++) m++;
	ci_next = k;
}
/* The list the copper runs. "At the start of each vertical blanking interval, COP1LC is automatically used to start the program
 * counter" ([HRM] hard_2 "About Copper restart"), and at no other time: ci_end takes it at line 0, and a COP1LC written later, by the
 * CPU or the list itself, is the next frame's. Turrican 2 starts its display with a list of MOVE COP1LC (its display list), MOVE
 * COLOR00 and the end. A strobe loads COP1LC or COP2LC at once, and the copper goes on from the beam's line (cop_go). */
static u32 cop_st;
static u32 cop_1;                            /* COP1LC as this list began: where its own COPJMP1 goes */
static u32 cop_c2;                           /* COP2LC as the list read last leaves it */
static u32 cop_2;                            /* COP2LC before the list's own move to it was made in this frame; 0: none was */
static __attribute__((noinline, optimize("Os"))) u32 cop_2lc(void) { return cop_2 ? cop_2 : CRL(0x084); }
/* The CPU's strobes in the picture, as many as a frame has: the frame's table of starts (cop_s, by their lines), of which cop_sd have come. The
 * frame is drawn before most of them come, so those that the module expects again (chips/chips.c cw_line: cop_j) are in it from
 * the frame's beginning on (cop_next). The list goes on from each start's place with that one's (copper_run); its acting moves wait
 * for the strobe (ci_apply, CI_ST), and without it by COP_JN lines later the start is taken out. The copper's DMA that comes on with a start due
 * is a start with no list before it (cop_st 0) */
static struct cop_j cop_j[CJ_N];
static struct cop_s cop_s[CJ_N];
static u8 cop_jc;                            /* frames in which one can be expected */
static u16 cop_kl;                           /* cop_keep has made the moves above this line in this frame: the CPU has written since */
static u8 cop_at_c;                          /* the place on its line of the move that set COPER last (cop_ln) */
#define COP_JN 8
static __attribute__((noinline, optimize("Os"))) void cop_del(int i) { if (i < cop_sn) for (cop_sn--; i < cop_sn; i++) cop_s[i] = cop_s[i + 1]; }
static __attribute__((noinline, optimize("Os"))) void cop_ins(int i, const struct cop_s *s)
{
	int k = cop_sn < CJ_N ? cop_sn++ : CJ_N - 1;
	if (i > k) i = k;
	for (; k > i; k--) cop_s[k] = cop_s[k - 1];
	cop_s[i] = *s;
}
/* the starts expected in the frame that begins */
static __attribute__((noinline, optimize("Os"))) void cop_next(void)
{
	struct cop_j *j;
	int i;
	cop_sn = cop_sd = 0;
	if (!cop_jc) return;
	cop_jc--;
	for (j = cop_j; j < cop_j + CJ_N; j++) if (j->n) {
		j->n--;
		for (i = cop_sn; i && cop_s[i - 1].line > j->s.line; i--) ;
		cop_ins(i, &j->s);
	}
}
/* The copper's DMA is off and a start fell due since it went off: at a frame's line 0 (bit 0) or by a strobe (bit 2; bit 1:
 * COPJMP2). The copper stands ([HRM] hard_2 "Stopping the Copper": "You can also stop the Copper by disabling its ability to use DMA
 * for retrieving instructions"), there is no list (0). The start is made as the DMA comes on, with what the location register holds
 * by then (the photographs of vAmigaTS Agnus/Copper/lc lc1 to lc3 on an A500 with ECS); without one the copper goes on where it stood (lc4).
 * What COP1LC names meanwhile need not be a list: WHDLoad has the DMA off and fills the memory with $CC, and each render that found it
 * written read up to 10880 moves, twice, and drew every line by them, 100 ms. In the frame the DMA goes off the picture waits
 * for it (render_ok): a program has it off for some lines while it changes its list. */
u8 cop_idle;
static __attribute__((noinline, optimize("Os"))) u32 cop_lc(void)       /* the list the copper runs this frame */
{
	return cop_idle && (dmacon & 0x0280) != 0x0280 ? 0 : cop_st;
}
#define COP_LC() cop_lc()
/* the frame (vbl_n) whose moves ci_next counts. A read can find the beam in the next frame before the tick has
 * ended this one (beam_live: the VIA clock since the tick); whichever comes first finishes the frame's moves and
 * starts the next frame's, once. Before, both did: the read set ci_next to 0 and the tick's end of the frame then
 * carried out every move of the list again at line 0 (bench/beamtest: COPER raised twice a frame). */
static u32 ci_frame;
static u32 copper_run(void), cop_low(void);
volatile u8 in_render;
/* ---- A render beside the program ----
 * The vertical blank "causes an interrupt at line 0" ([HRM] hard_7), and the copper's, the blitter's, the CIAs' and the sound channels'
 * come at their time, whatever the display DMA fetches meanwhile. So a render does not hold them: it runs as a coroutine on its own
 * part of the handlers' stack (cart.S co_new). A tick nested in it dispatches nothing itself; it asks for the way out (rnd_want), which the
 * render takes before its next line (rnd_park): the tick it was begun or gone on in ends as one without a render and
 * dispatches. A later tick below level 3 with no interrupt due goes on with it (rnd_go).
 * What it shares with the program's code, the traps and the ticks between holds from line to line:
 * - The registers, the palette, the sprites and the CPU's writes at their line are copies made before its first line. What the
 *   copper leaves in the display registers goes into the cells before the first way out (rnd_keep), so that a later write
 *   of the CPU stands.
 * - Its copper list is not read over: another one that begins meanwhile goes into the room of the other list kept (cl_rd, cl_pick).
 *   With no such room (a list over half of it, no M bits) it makes no move until the render is through (ci_turn).
 * - Memory written behind its look at a page has the M bit set again: the next render draws those lines.
 * - In its beginning it is left between two lines of the frame scan (not in a frame with the CPU's writes among the moves, whose cells
 *   are the frame's until cw_back), then before each line of the picture. */
extern u32 rnd_band;
u8 rnd_on;                                   /* a render is begun and not through */
static volatile u8 rnd_want;                 /* the way out is asked for */
static u8 rnd_ipl, rnd_lo;                   /* the IPL of the code it stands over; the first INTREQ bit above that */
static u8 rnd_left;                          /* it was left already */
static int rnd_y;                            /* the line it is left at */
static u32 rnd_sp;
static u32 rnd_gen, rnd_rows0;               /* c2p_gen, rnd_rows as it began */
/* the copper's DMA is off: nothing of the list in ci is carried out, whose memory need not hold one any more. Brian the Lion turns
 * the DMA off and unpacks its next part over the list COP1LC still names; the code read as a list held BLTSIZE moves, and their
 * blits cleared pieces of that part. On again in the same frame, the copper goes on where it stood */
static u8 ci_off;
/* what the list wrote is not in the cells yet, bit 0: the display registers, no render has kept them since the list was
 * new (vecs_render, at its end; cop_keep), bit 1: the first frame since the copper's DMA came on; ci_in: a move to DMACON is
 * carried out */
static u8 cop_new;
u8 ci_in;
static void cop_keep(u32 v);
static u16 cop_ln = CW_NOLN;                 /* the line of the move that set COPER last (chips/chips.c cw_irq) */
/* the instruction at the next move to act is no longer that move: the list read again, on behind those made on its line */
static __attribute__((noinline, optimize("Os"))) void ci_again(void)
{
	const struct cim *m = &ci[ci_next];
	int n = 0;
	ci_done = m->line;
	while (m-- != ci && m->line == ci_done && CI_REG(*m) != CI_ST) n++;
	ci_sk = n;
	copper_run();
	ci_sk = 0;
}
/* BPLCON3's bank and LOCT: whoever wrote the register last has set them, the CPU or the list's last move to it (a move for ci_apply). WHDLoad
 * reads the colours at a program's end and leaves bank 7 with LOCT; the system's list goes back to bank 0 in every frame, and with the
 * CPU's bank kept beside it the next program's colours went into the low bits of 224-255.
 * A list's value waits until the CPU's writes that were under way are through: 256 colours take a trap each here, 8 lines of the beam on
 * an Amiga and 60 here, and the list's move would come between two banks. So it waits for CON3_GAP VIA clocks (2 ms; a render
 * does not count) after the CPU's last write to BPLCON3; one that comes CON3_NEW clocks or more after the one before is no part of such a row, and
 * stands. */
#define CON3_GAP 1567
#define CON3_NEW 400
static u32 con3_t;                      /* the CPU's last write */
static u16 con3_v;                      /* the list's value */
static u8 con3_p;                       /* it waits */
__attribute__((noinline, optimize("Os"))) void con3_cpu(void)
{
	u32 t = clk_now();
	if (t - con3_t >= CON3_NEW) con3_p = 0;
	con3_t = t;
}
static __attribute__((noinline, optimize("Os"))) void con3_see(void)
{
	u32 t = clk_now();
	if (in_render) con3_t = t;
	else if (t - con3_t >= CON3_GAP) { con3_p = 0; CW(0x106) = CON3_KEPT(con3_v, CR(0x106)); }
}
extern u8 beam_rd; extern u32 beam_lag;
static __attribute__((noinline, optimize("Os"))) void ci_apply(u32 v)
{
	int any = 0, re = 0;
	if (!((dmacon & 0x0280) == 0x0280)) return;  /* DMAEN + COPEN */
	if (ci_off) { if (in_render) return; if (ci_lc != COP_LC()) copper_run(); ci_off = 0; }
	while (ci_next < ci_n && ci[ci_next].line <= v && (dmacon & 0x0280) == 0x0280) {
		const struct cim *m = &ci[ci_next];
		u16 r = m->reg, w;
		if (CI_REG(*m) == CI_ST && m->at >= cop_sd) {          /* the strobe has not come */
			if (in_render || v <= m->line + COP_JN + (beam_rd ? beam_lag / 50 : 0)) break;      /* nor has a program behind the beam read its line */
			cop_del(cop_sd); copper_run();
			continue;
		}
		if (CI_REG(*m) == CI_ST) { ci_next++; continue; }
		if (r & 1 && blit_look()) break;                       /* behind a WAIT with BFD 0 (ci_put): when the blitter is through */
		r &= 0x1FE;
		if (r == 0x106) {                                      /* changed meanwhile: not worth another reading of the list */
			if ((*(volatile u16 *)(m->at - 2) & 0x1FF) == r) { con3_v = *(volatile u16 *)m->at; con3_p = 1; }
			ci_next++; ci_done = m->line + 1;
			continue;
		}
		if ((*(volatile u16 *)(m->at - 2) & 0x1FF) != r) {
			if (re || in_render) { ci_next++; re = 0; } else { ci_again(); re = 1; }
			continue;
		}
		ci_next++; ci_done = m->line + 1; re = 0;
		w = *(volatile u16 *)m->at;
		if (r < cop_low()) {                                   /* CDANG cleared since the list was read: the copper halts until it is started again */
			while (ci_next < ci_n && CI_REG(ci[ci_next]) != CI_ST) ci_next++;
			continue;
		}
		if (r != 0x09C) {                                      /* as a CPU write */
			if ((r & ~2) == 0x084) cop_2 = cop_2lc();
			ci_in = 1; custom_write(r, w); ci_in = 0;
			continue;
		}
		intreq = (w & 0x8000) ? (u16)(intreq | (w & 0x7FFF)) : (u16)(intreq & ~w);
		if ((w & 0x8010) == 0x8010) { cop_ln = m->line; cop_at_c = (u8)(m->reg >> 9); }
		any = 1;
	}
	if (any) ir_show();
}
/* A frame begins in a render, where no list is read, or with the same COP1LC and another COP2LC: its acting moves are those of the list kept
 * under both. Two lists that name each other (a field each) else had the last one's made once more: the next field ran the same list, and
 * from then on each ran in the other's field. For the same reason one that is not kept makes no move until it is read: by the tick the
 * render is left for (cop_read), into the room that the render does not use (cl_rd). While a list is being read (ci_rd) ci and ci_n are the
 * reader's: the frame's turn is made behind it (copper_run) */
static u8 cl_rd = 0xFF;                      /* the kept list a render draws from; 0xFF: none, or not yet */
static __attribute__((noinline, optimize("Os"))) int cl_room(void) { return mb_set && mbit_self == 1 && !(rnd_band & 4) && !cl_s[0].big; }     /* for another one beside it */
static u32 ev_half, ci_half;                 /* half the room for a list's moves, for its acting ones (rnd_alloc) */
static u8 ci_rd;                             /* bit 0: a list is being read; bit 1: a frame began meanwhile */
static __attribute__((noinline, optimize("Os"))) void ci_turn(void)
{
	struct cslot *s = cl_s;
	int i;
	if (ci_rd) { ci_rd = 3; ci_next = 2 * (int)ci_half; return; }
	if (!s || cop_sn || (ci_lc != cop_st && !in_render)) return;
	for (i = 0; i < 2; i++, s++)
		if (s->ok && s->key[0] == cop_st && s->key[1] == CRL(0x084) && !s->key[8]) { ci = s->ci; ci_n = (int)s->cin; ci_lc = cop_st; return; }
	if (ci_lc == cop_st && (!in_render || cl_k[1] == CRL(0x084))) return;
	ci_n = 0; ci_lc = 1;
}
/* The list goes on under the same COP1LC: the moves before its first WAIT, on lines 0 and 1, are made as the frame begins, with the values they have then. A program that
 * changes them behind the beam has its change shown a frame later; read at the render alone (copper_run: top), it was shown in this one */
static u8 cop_tp;                            /* a frame has begun and cop_top is due: not while a list is read or drawn from; a render that is left has done
                                              * with these moves from line 2 on */
static __attribute__((noinline, optimize("Os"))) int cop_free(void) { return !in_render && !ci_rd && (!rnd_on || rnd_y > 1); }
static __attribute__((noinline, optimize("Os"))) void cop_top(void)
{
	struct cslot *s = cl_s;
	int i;
	cop_tp = 0;
	if (s) for (i = 0; i < 2; i++, s++) {
		struct cev *e = s->ev;
		const volatile u16 *p = (const volatile u16 *)(cop_st & chip_mask);
		u32 n = 0;
		if (s->key[0] == cop_st && !s->key[8]) for (; n < s->n && e->line < 2 && EV_REG(*e) == (*p & 0x1FFu); n++, e++, p += 2)
			if (e->val != p[1]) { e->val = p[1]; s->ok = s->sok = 0; }
		s->top = n;
	}
}
/* the frame's end: the rest of its moves, unless done; in frame f the list runs again */
static __attribute__((noinline, optimize("Os"))) void ci_end(u32 f)
{
	ci_apply(frame_lines - 1u);
	cop_keep(~1u);
	if ((dmacon & 0x0280) != 0x0280) cop_idle = 1;
	ci_next = ci_done = 0; ci_frame = f;
	cop_kl = 0;
	if (cop_sn) ci_lc = 1;
	cop_next();
	if (cop_sn) ci_lc = 1;
	cop_st = cop_1 = CRL(0x080); cop_2 = 0;
	cop_tp = 1;
	if (cop_free()) cop_top();
	ci_turn();
}
/* The time of a write to a sound register, or of a blit's start (b): the clock; for the copper's the start of its move's line
 * (vpos_c's is t2_acc before clk_c), or the end of the blit before a blit, which it may have waited for */
__attribute__((noinline, optimize("Os"))) u32 ci_clk(int b)
{
	u32 now = clk_now(), t = ci_done - 1u - vpos_c;
	if (!ci_in) return now;
	if (ci_frame != vbl_n) t -= frame_lines;
	t = clk_c + (u32)((s32)(t * beam_lq - t2_acc) >> 16);
	if (b && (s32)(blt.end - t) > 0) t = blt.end;
	return (s32)(now - t) < 0 ? now : t;
}
/* the copper's DMA goes on or off (custom_write of v to DMACON, before dmacon changes): the moves the beam has passed are made and what they
 * wrote to the display registers stays, as on the chips */
__attribute__((noinline, optimize("Os"))) void cop_stop(u16 v)
{
	if (!(v & 0x0280)) return;
	if ((dmacon & 0x0280) != 0x0280) { beam_live(); return; }
	if (v & 0x8000) return;
	if (ci_in) { cop_keep((u32)ci_done - 1); return; }       /* by the list itself */
	if (in_render || ci_lc != COP_LC()) return;
	beam_live();
	cop_keep(CRL(0x004) >> 8 & 0x7FF);
	ci_off = 1;
}
/* COPJMP1 or COPJMP2 (off) is strobed: "When you write to a Copper strobe address, the Copper reloads its program counter from the
 * corresponding location register" ([HRM] hard_2 "Jump Strobe Address"). The old list's moves to come are not made, the new one's
 * from the beam's line on (chips/chips.c cw_line; without the module from the frame's top); without DMA the start waits for it (cop_idle; off 0: DMACON is written).
 * One that comes as expected changes nothing but that its moves are made; else the table is changed and the frame's moves are read again */
__attribute__((optimize("Os"))) void cop_go(u32 off)
{
	const int on = (dmacon & 0x0280) == 0x0280, dma = !off;
	struct cop_s s, *t;
	int v;
	u16 sr;
	__asm__ volatile("move.w %%sr,%0\n\tori.w #0x0700,%%sr" : "=d"(sr) :: "memory");
	if (off) beam_live(); else off = cop_idle;
	if (!on) { cop_idle = (u8)((cop_idle & 1) | 4 | (off & 2)); goto out; }
	cop_idle = 0;
	s.lc = (CRL(0x080 + 2 * (off & 2)) & ~1u) | (off >> 1 & 1);
	s.line = cop_sd < cop_sn ? cop_s[cop_sd].line : 0; s.at = cop_at_c;
	v = co ? co->cw_line(&s) : 0;
	/* hidden by a redraw, and the list that runs already: a program that waits for its line is behind the beam (beam_lag), the moves
	 * the beam has passed are made and not made again */
	if (v < 0 && s.lc == (cop_sd ? cop_s[cop_sd - 1].lc : cop_st)) goto out;
	if (v <= 0) {                                /* the frame's top */
		cop_st = s.lc & ~1u; cop_1 = CRL(0x080); cop_2 = 0;
		if (cop_sd) { cop_sn = cop_sd = 0; ci_lc = 1; }
		ci_next = ci_done = 0;
	} else {
		cop_jc = 5;
		if (dma || cop_sd == CJ_N) {             /* what ran before stopped with the DMA; or more than the table holds: from here on alone */
			cop_keep(s.line);
			while (cop_sd) { cop_del(0); cop_sd--; ci_lc = 1; }
			if (cop_st) { cop_st = 0; ci_lc = 1; }
		}
		while (cop_sd < cop_sn && cop_s[cop_sd].line + COP_JN < s.line) { cop_del(cop_sd); ci_lc = 1; }     /* did not come */
		if (cop_new) { const u8 n = cop_new; cop_keep(s.line); cop_new = n; }
		cop_kl = s.line;
		t = &cop_s[cop_sd];
		if (cop_sd == cop_sn || t->line > s.line + COP_JN) { cop_ins(cop_sd, &s); ci_lc = 1; }
		else if (t->lc != s.lc || t->line != s.line || t->at != s.at) { *t = s; ci_lc = 1; }
		cop_sd++;
		ci_done = 0;
		if (ci_lc != 1) ci_go();
	}
	beam_live();
	if (co) co->cw_line(0);
out:
	__asm__ volatile("move.w %0,%%sr" :: "d"(sr) : "memory");
}
/* BPLCON0 ERSY (bit 1) set: the chips take their sync from outside (HRM hard_a BPLCON0 ERSY "External
 * resync"). No genlock is fitted, so none comes and the beam counters stand (3.1 source graphics/c/cpwrup.c
 * get_genloc: "without a genlock connected, there will not be any clocking and the beam will seem to stop";
 * WinUAE 6.1.0 custom.cpp issyncstopped: ERSY without genlock stops the syncs). VPOSR/VHPOSR keep the position
 * they had, and the TODs count nothing: CIA-B's counts HSYNC, CIA-A's VSYNC on an AGA machine (WinUAE 6.1.0
 * cfgfile.cpp: ciaatod "vblank" for the A1200 and A4000, the power line for the A1000, A2000 and A3000). The tick's
 * frame goes on. Graphics' genlock test sets ERSY and reads VHPOSR 372 times: with the cells moving it found a
 * genlock (DisplayFlags GENLOC, ERSY and GAUD in every display's BPLCON0: system_bplcon0 $0302, WinUAE $0200),
 * which marks every mode of an added monitor without DIPF_IS_GENLOCK not available (workbench/monitors/
 * addmonitor.c db_avail: DI_AVAIL_NOTWITHGENLOCK). With no genlock found it tests whether CIA-A's TOD runs
 * while ERSY is set (TODA_SAFE: timer.device then keeps the system time from it, timer/main.asm SetTOD); it does
 * not, as on WinUAE's A4000 (DisplayFlags $0014), so the system time stays on the E-clock as before. */
#define BEAM_STOPPED() (CR(0x100) & 2)
static u16 lof;
#define LOF_OTHER (lof ^ (CR(0x100) & 4) << 13)       /* in the frame before or after: LACE toggles it, at line 0, before the tick has come */
void beam_live(void)
{
	u32 acc = (u16)(t2_last - t2_now()), n, v, f = vbl_n;
	if (BEAM_STOPPED()) return;
	if (acc > 65000) acc = 65000;                /* 16.16 */
	acc = (acc << 16) + t2_acc; n = acc / beam_lq; v = vpos_c + n;
	while (v >= frame_lines) { v -= frame_lines; f++; }
	CW(0x004) = (u16)((CR(0x004) & 0x7FF8) | (f != vbl_n ? LOF_OTHER : lof) | ((v >> 8) & 7));
	CW(0x006) = (u16)((v << 8) | ((acc - n * beam_lq) * beam_hcc / beam_lq));
	if (f != ci_frame) ci_end(f);                /* a new frame: the list runs again */
	if (!in_render && ci_lc != COP_LC()) copper_run();
	ci_apply(v);
	if (con3_p) con3_see();
}
/* A program that waits for a line reads VPOSR or VHPOSR in a loop, each read a trap. A render, a long tick or a handler's blit, which the CPU
 * does here, hides lines from it, and with renders at one line of each frame always the same ones: WHDLoad 20.1's takeover waits for V8
 * set, then clear, Lemmings' loader for one line, the AROS ROM's timer.device in Disable() for a line change followed by line 0. So
 * the beam it reads stands while the program does: beam_lag is that time in VIA clocks, which its reads are behind the beam. It is made up
 * for by the loop itself: each round of it (a read at the PC of the one before or above it) finds the beam at least a line further, so
 * it sees every line, late by a part of a render at most; behind by a frame, it goes on in the next one at the same line. Half a millisecond of its own
 * time and four ticks below level 3 without a read end it (beam_rd: 15 at a read, halved by each such tick: many come in a row behind a long one). Code at level 3 or above reads the beam as it is. */
u8 beam_rd, rnd_sl;                          /* rnd_sl: the beam or INTREQR was read below level 3 since the last render's begin */
u32 beam_lag;
static u32 beam_o, beam_pc;                  /* where the beam stood for the last round's first read; the last read's PC */
/* VPOSR or VHPOSR read at pc below level 3: the beam as the program sees it (beam_lag). A program's own beam: as it is */
__attribute__((noinline, optimize("Os"))) void beam_see(u32 pc)
{
	const u32 now = clk_now(), q = beam_lq >> 16, c = ci_frame;
	u32 p, n, f;
	u16 l;
	beam_live();
	l = lof;
	rnd_sl = 1; beam_rd = 15;
	if (beam_var || BEAM_STOPPED()) beam_lag = 0;
	if (pc <= beam_pc) {
		if ((p = beam_o + q - (now - beam_lag)) <= q) beam_lag = beam_lag > p ? beam_lag - p : 0;
		beam_o = now - beam_lag;
	}
	beam_pc = pc;
	n = beam_lag;
	if (ci_frame != c) beam_lag += clk_since(now);   /* the new frame's list was read (beam_live) */
	if (!n) return;
	f = (frame_lines * beam_lq) >> 16;
	if (n > f) { n -= f; beam_lag -= f; beam_o += f; }
	n <<= 16;
	p = vpos_c * beam_lq + t2_acc + ((now - clk_c) << 16);
	if (p < n) {                                 /* the frame before's */
		n -= p; l = LOF_OTHER;
		p = (u32)frame_len(l) * beam_lq;
	}
	p -= n; n = p / beam_lq; p -= n * beam_lq;
	if (n >= frame_lines) { n -= frame_lines; l = LOF_OTHER; }
	CW(0x004) = (u16)((CR(0x004) & 0x7FF8) | l | n >> 8);
	CW(0x006) = (u16)(n << 8 | p * beam_hcc / beam_lq);
}

/* Amiga interrupt levels for the dispatched INTREQ bits (Amiga HRM: PORTS 2, VERTB 3, EXTER 6).
 * No tick comes while an EXTER handler runs: its reads of the chips count up to now (chip.c). */
volatile u16 disp_sr;

static void heartbeat(u32 pc, u32 ipl);
static int fv_seen;
static volatile u8 render_due, render_late;
/* A render over a program that waits for a line (beam_lag), or polls INTREQR, is done in parts, with a tick's time and more between them (rnd_go) */
#define RND_PART 1200u                       /* VIA clocks: 24 lines */
#define RND_TAIL 48                          /* lines before a frame's end in which no part runs: what the program writes there, a list's address, is for the next frame */
static u8 rnd_par;                           /* rnd_sl as this render began: it is drawn in parts */
static u32 rnd_t;                            /* the part's begin */
static u16 render_wait;
static u32 render_gap, render_line;  /* render_ok; vecs_render: the last frame's first display line (0: none) */
/* A level 3 handler was entered (2): the program has a tick's time behind it before a picture is begun or gone on with. That may last
 * into the next blank, whose handler would come before the program has seen this one's count. Agony waits for its count of
 * blanks to be 1, not 1 or more: 5 of 180 passes stood before its title. */
static u8 l3_new;
/* pc: where a tick interrupted the Amiga's code. That code waits in STOP ($4E72 #imm, 4 bytes: exec's
 * idle loop, $F81472 in 40.063 and 40.068 A1200, $F8147A in A4000) when the stacked pc follows one; read only within pc's own page, which held the
 * instruction before it. */
static __attribute__((noinline, optimize("Os"))) int in_stop(u32 pc) { return (pc & 0xFFF) >= 4 && *(volatile u16 *)(pc - 4) == 0x4E72; }
static __attribute__((noinline, optimize("Os"))) int l3_seen(u32 pc) { return !l3_new || in_stop(pc); }
/* ---- A program in STOP ----
 * STOP "stops the fetching and executing of instructions. A trace, interrupt, or reset exception causes the processor to resume instruction
 * execution" (M68000PM, STOP), an interrupt of a level above its mask. The Mac's end it too, of which the program knows nothing: the instruction behind it
 * came within a tick's time. So where such a one gives the program no interrupt, the program is put back on its STOP (stop_hold, at
 * the end of the Mac's handlers); where it gives one, the frame has the PC behind it, as on the chips (stop_wake).
 * - The code is in STOP when the frame's PC is behind one and the frame's SR is the one it loads (stop_in).
 * - The same frame stands on the stack when a handler has just returned there and an interrupt comes before the next instruction. The program was
 *   woken, and put back it would wait for another interrupt. So the handler's frame has T1 set: the SR is another one until that instruction is through,
 *   whose trace takes it away (chip.c trace_c, stop_trace). A BRA there is carried out in the frame instead: exec's idle loop has no trace.
 * - Put back, the program may not have come to the STOP yet when the next interrupt is there: stop_x tells.
 * - A loop that begins behind the STOP comes there without it: such a place is left as it is (stop_loop). */
static u32 stop_x;                           /* the STOP the program was put back on, 0: none */
static u32 stop_pc;                          /* the instruction traced last behind one */
static void wait_set(int on);
u8 stop_n;                                   /* frames with T1 set for it, of which some are never returned to */
static __attribute__((noinline, optimize("Os"))) int stop_in(const volatile u16 *f)
{
	const u32 pc = *(const volatile u32 *)(f + 1);
	if ((f[0] & 0xF000) != 0x2000 || f[3] >> 12 || pc & 1 || ((pc & 0xFFF) < 4 && !ram_addr(pc - 4))) return 0;
	return *(volatile u16 *)(pc - 4) == 0x4E72 && !((*(volatile u16 *)(pc - 2) ^ f[0]) & 0xF71F);
}
/* a branch back to pc within 64 words: a loop */
static __attribute__((noinline, optimize("Os"))) int stop_loop(u32 pc)
{
	static u32 at, op;
	static u8 is;
	const volatile u16 *p = (const volatile u16 *)pc;
	int i, n;
	if (pc == at && op == *(volatile u32 *)pc) return is;
	at = pc; op = *(volatile u32 *)pc;
	n = (pc & 0xFFF) > 0xF7C && !ram_addr(pc + 130) ? (int)(0xFFE - (pc & 0xFFE)) / 2 : 64;
	for (i = is = 0; i < n; i++) {
		const u16 w = p[i];
		const int back = -2 * i - 2;                 /* from the word behind it */
		if (w >> 12 == 6 ? (w & 0xFF ? (signed char)w : (s16)p[i + 1]) == back : (w & 0xF0F8) == 0x50C8 && (s16)p[i + 1] == back) { is = 1; break; }
	}
	return is;
}
/* an interrupt of the Mac's ends with none for the code at frame f (cart.S .Lheld), supervisor code */
__attribute__((optimize("Os"))) void stop_hold(u32 f)
{
	u32 *const pc = (u32 *)(f + 2);
	if (*pc == stop_x || !stop_in((u16 *)f) || (*(volatile u8 *)*pc != 0x60 && stop_loop(*pc))) return;
	*pc = stop_x = *pc - 4;
	wait_set(0);                                 /* its IPL does not fall there; qemu's STOP ends at any request, whatever its level */
}
/* a handler is entered over frame f of supervisor code (cart.S l6_disp) */
__attribute__((optimize("Os"))) void stop_wake(u32 f)
{
	u32 *const pc = (u32 *)(f + 2);
	u16 op;
	if (stop_x && *pc == stop_x && *(volatile u16 *)stop_x == 0x4E72) *pc += 4;
	stop_x = 0;
	if (!stop_in((u16 *)f)) return;
	op = *(volatile u16 *)*pc;
	if (op >> 8 == 0x60 && op != 0x60FF) *pc += 2 + (op & 0xFF ? (signed char)op : *(volatile s16 *)(*pc + 2));
	else {
		stop_pc = *pc;
		*(u16 *)f |= 0x8000;
		if (stop_n < 255) stop_n++;
	}
}
/* An exception's frame f with T1 set, or a trace's, while stop_n is not 0: 1 when stop_wake set it; it is taken away. A trace vector of
 * the program's own gets the others: with one a handler that goes back to another place than the STOP's is not known here.
 * STOP itself ends at once with T1 set: the program goes on standing there */
__attribute__((optimize("Os"))) int stop_trace(u32 f)
{
	u16 *const w = (u16 *)f;
	const int tr = (w[3] & 0xFFF) == 0x024 && w[3] >> 12 == 2;
	const u32 a = tr ? *(u32 *)(f + 8) : *(u32 *)(f + 2);
	if (a - stop_pc > 10 && vbr_get(9) != vbr_exec_tab[9]) return 0;
	if (tr) {
		if (*(volatile u16 *)a == 0x4E73) return 1;          /* RTE: another frame's */
		if (*(volatile u16 *)a == 0x4E72 && *(u32 *)(f + 2) == a + 4) *(u32 *)(f + 2) = a;
	} else if (w[3] >> 12 == 7) w[6] &= (u16)~0x2000;          /* SSW CT: the trace that RTE would go on with */
	if (w[0] & 0x8000) { w[0] &= 0x7FFF; if (stop_n < 255) stop_n--; }
	return 1;
}
/* the tick's test whether to draw now (vecs_service1, "Draw after graphics' VBlank server"); lines: the lines this tick
 * moved the beam on, pc: where it interrupted the Amiga's code */
/* INTENA's master bit is off in the interrupted code. exec's Disable() switches it off for some microseconds (timer.device at each GetSysTime), and
 * no interrupt can come before the code has gone on: a render begun or gone on with there was not left for any, and at its end the next tick found the code
 * at the same instruction, for the next frame's render. In ProTracker 3.15 a level 6 interrupt came up to 126 ms late so. The code gets
 * DIS_MAX lines (2 ms) to switch it on again; with it off for longer the program does without interrupts */
#define DIS_MAX 32
static u16 dis_l;                            /* the lines it has been off for, as the ticks found it, and one for each */
/* VERTB is not taken yet; else render_gap counts the lines since it was */
static __attribute__((noinline, optimize("Os"))) int vb_wait(u32 lines)
{
	if (intena & 0x4000) dis_l = 0;
	else if (!in_render && dis_l <= DIS_MAX) dis_l = (u16)(dis_l + lines + 1);
	if ((intreq & intena & 0x0020) && (intena & 0x4000)) return 1;
	render_gap += lines;
	return 0;
}
static __attribute__((noinline, optimize("Os"))) int render_ok(int ipl, u32 lines, u32 pc)
{
	if (vb_wait(lines)) ipl = 3;                 /* VERTB not taken yet: not now */
	if (!(render_due && !in_render && (cop_idle & 1 || (dmacon & 0x0280) == 0x0280) && ((ipl < 3 && (render_late || render_gap >= render_line
	        || in_stop(pc))) || (render_wait = (u16)(render_wait + lines)) > 320))) return 0;
	return l3_seen(pc) && (u16)(dis_l - 1) >= DIS_MAX;
}

/* An interlaced picture: a render draws one field, that of its frame, from the list that ran in it. A frame stays undrawn, and the next one is
 * due in its place (fld_skip), while its list may be the last field's: it began in a render without a VERTB interrupt (fld_late) or that was taken late, so that the
 * program could not name the list in time; and when it is the field drawn last again, else a render at every second frame would draw the
 * one field alone. Two frames in a row at most */
static u8 fld_skip, fld_late;
#define VERTB_LATE() ((s32)(vpos_c - render_gap) > 21)     /* graphics' server leaves COP2LC then ("too far?", vecs_service1) */
static __attribute__((noinline, optimize("Os"))) int fld_ok(void)
{
	if (fld_c && fld_skip < 2 && (CR(0x100) & 4) && (fld_late || VERTB_LATE() || fld_c == 1 + !lof)) { fld_skip++; render_due = 0; return 0; }
	fld_skip = 0;
	return 1;
}

/* Amiga levels (HRM): 0-2 -> 1, 3 -> 2, 4-6 -> 3, 7-10 -> 4, 11-12 -> 5, 13 (EXTER) -> 6 (alev: the handler's IPL and its slot
 * in the vector table). lev: the IPL of the interrupted code below which it is taken; EXTER not over 5, the cartridge's
 * own sound interrupt */
static const u8 lev[14] = { 1, 1, 1, 2, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5 };
static const u8 alev[14] = { 1, 1, 1, 2, 3, 3, 3, 4, 4, 4, 4, 5, 5, 6 };
static u16 irq_due(void) { return (u16)(intreq & intena & 0x3fff); }     /* INTREQ's bits that can be dispatched */
/* The tick at code of level ipl, while a render is left (lines: as render_ok's): it goes on now. Below level 3 and with nothing due, or after 8 lines all the
 * same, so that interrupts without end do not stop it; else after 320 lines. Not over a program that waits for a line and is behind the beam still, for
 * 40 lines at most, nor in the frame's last lines (RND_TAIL) */
static __attribute__((noinline, optimize("Os"))) int rnd_go(int ipl, u32 lines, u32 pc)
{
	rnd_ipl = (u8)ipl;
	for (rnd_lo = 0; rnd_lo < 14 && lev[rnd_lo] <= ipl; rnd_lo++) ;
	if (!rnd_on) return 1;
	icr_out(ipl);
	render_wait = (u16)(render_wait + lines);
	if (!(render_wait > 320 || (ipl < 3 && (render_wait > 8 || !(intena & 0x4000) || !(irq_due() >> rnd_lo)))) || !l3_seen(pc) || (u16)(dis_l - 1) < DIS_MAX) return 0;
	return ipl > 2 || !(rnd_par | rnd_sl) || (vpos_c + RND_TAIL <= frame_lines && !(beam_rd && beam_lag > 64 && render_wait < 40));
}
static void rnd_co(void);
/* The tick's start, at pc of code at level ipl: a blit whose time is over is finished, unless the program has not run on since its
 * write (chip.c blt.hold): then that is asked again soon, after 4 ticks there, or 48 in handlers, no more */
static __attribute__((noinline, optimize("Os"))) void blit_tick(int ipl, u32 pc)
{
	struct blt *b = BLT;
	u32 n = EV_MIN;
	if (b->on == 3) { if (ipl < 7 && (s32)(clk_c - b->end) >= 0) blit_step(); return; }    /* its program has not come back to its rows */
	if (ipl > b->ipl) { if (b->hold) b->hold++; n = T1_PER; }
	else b->hold = pc == b->pc ? (u8)(b->hold + 16) : 0;
	if (b->hold > 64) b->hold = b->pc = 0;
	if ((s32)(clk_c - b->irq) < 0) return;
	if (b->hold) { b->irq = clk_c + n; ev_new |= 1 << EV_BLIT; return; }
	blit_done();
	if (ipl < 3) b->try = 0;                    /* taken in this tick */
}
/* disp_sr, disp_vec, disp_prog for INTREQ bit b: the handler of its level in the Amiga vector table
 * (vbr.c), exec's (IntVects, cart.S) or a program's own (entered as an autovector); b, or -1.
 * A level 6 handler runs at IPL 6, as on an Amiga: at 5 the VIA1 tick
 * nests, and a tick taken before acc_fault's first instruction stacks its 8-byte frame under the
 * handler's 60-byte access fault frame (M68040 UM 8.3, 8.4.6: no CPU mode keeps it off the active
 * stack). Turrican 3's level 6 handler runs on its sound mixer's stack (cart.S ISTACKM), whose 148
 * bytes then ran out: qemu stopped with "DOUBLE MMU FAULT" (2 of 8 runs). The custom and CIA pages trap
 * reads, so a wait for the beam, a timer or a TOD in the handler sees it move (beam_live, cia_live).
 * IntVects directly only under Kickstart (ivec_ks): its level handlers (exec IFINT/DOINT) leave INTREQ to
 * the handler or to exec's server chain, which clears it after the chain. The AROS ROM's level handlers
 * (arch/m68k-amiga/kernel/amiga_irq.c Amiga_Level_n, rev 79f9976d5b1a) clear INTREQ themselves around
 * core_Cause, and its server chain (rom/exec/intservers.c IntServer) does not: entered through IntVects,
 * VERTB stayed set, the vertical blank servers ran at nearly every tick (about 3700 a second) and the
 * never-cleared check dropped the bit every 2000 dispatches. There the ROM's own level handler is entered, as a
 * program's (the line "level n interrupts to a program's handler" names it once per level). */
static u8 ivec_ks;
static u32 disp_said[8];             /* the program's handler of each level looked at (disp_set) */
static u8 disp_new;                  /* the levels whose handler is yet to be named (disp_say) */
static int disp_set(int b)
{
	u32 slot = 24u + alev[b], h = vbr_get((int)slot);
	if (co) co->cw_irq(b);
	static u8 said_n;                          /* a program that switches handlers all the time: 16 lines */
	/* odd: the mark of a frame made here (cart.S .Lchain). WHDLoad's own handler goes by the offset (vbr.c whd_keys): not there */
	disp_vec = (u16)(slot * 4 | !(vbr_virt0 && whd_keys));
	disp_prog = h == vbr_exec_tab[slot] && ivec_ks ? 0 : h;
	disp_sr = (u16)(0x2000 | alev[b] << 8);
	if (h & 1) return -1;                      /* no handler a CPU could enter */
	/* a key, in the mask or not: WHDLoad's QuitKey first (vbr.c; cart.S .Lprog). Its handler sets SP in the mask itself, then
	 * looks at INTREQR and SDR; on an Amiga it comes before every interrupt of the program */
	disp_whd = vbr_virt0 && !vbr_amiga && ((intreq | pend_a) & 8) ? whd_keys : 0;
	if (disp_prog && disp_said[alev[b]] != h) {
		disp_said[alev[b]] = h;
		m68k_patch_handler(h);
		if (said_n < 16) { said_n++; disp_new |= (u8)(1 << alev[b]); }
	}
	return b;
}
/* its line, by a tick some time after: written before the handler was entered it held that interrupt up for 200 us */
static __attribute__((noinline, optimize("Os"))) void disp_say(void)
{
	int l;
	for (l = 1; l < 7; l++) if (disp_new >> l & 1) logf_("[vecs] level \017 interrupts to a program's handler at $\010\n", l, disp_said[l]);
	disp_new = 0;
}
/* INTREQ bit b into the Amiga side from another interrupt (serial.device's SCC interrupt, IPL 7, cart.S
 * l6_disp): pending and enabled, its level above the interrupted ipl, not inside a tick (a tick
 * dispatches at its end, and a redraw takes none) */
u16 irq_late;                       /* vecs_enable */
static u32 late_pc;                 /* the instruction it waits for */
/* the order the tick dispatches pending bits in (vecs_service1, vecs_enable) */
static const u8 disp_order[14] = { 13, 12, 11, 10, 9, 8, 7, 5, 6, 4, 3, 2, 1, 0 };
/* bit b dispatched (disp_set): taken for the CIA flags pending, if any (PORTS is also raised for the Mac-native devices'
 * replies, romdev.c) */
static __attribute__((noinline)) int disp_take(int b)
{
	if (b == 3 && pend_a) deliv_a = 1;
	if (b == 13 && pend_b) deliv_b = 1;
	if (b == 5) vbl_pend = 0;
	if (alev[b] == 3) l3_new = 2;
	irq_soft &= (u16)~(1u << b);
	return disp_set(b);
}
/* ---- An interrupt that waits behind a handler ----
 * Only a bit above the interrupted code's IPL is dispatched. On the chips one that waits is taken as soon as the IPL falls, at the RTE of the
 * handler before it (M68040 UM, page 8-12), which the cartridge does not see when the handler is a program's own. So a real interrupt
 * waits with it: VIA2, level 2 of the CPU, whose timer 1 flag stands always (wait_init) and whose enable bit is the switch. The CPU takes it
 * when the IPL falls below 2, at macirq_hook, and wait_take dispatches what is due (wait_on: the switch is on). Nothing is written
 * while nothing waits. Behind a level 1 handler, or in code that runs on at IPL 2 or more, the tick dispatches.
 * The interrupted code gets on: at one place (wait_pc) each bit is taken once (wait_did) until a tick finds code below IPL 2, or a source
 * faster than its handler here would let that code never run. One that a write raised (irq_soft) is no such source. */
static volatile u8 *via2;                   /* 0: no VIA2 whose timer's flag comes */
static u8 wait_on;
static u16 wait_did;
static u32 wait_pc;
static __attribute__((noinline, optimize("Os"))) void wait_set(int on)
{
	if (!via2 || on == wait_on) return;
	wait_on = (u8)on;
	via2[vIER] = on ? 0xC0 : 0x40;
}
/* Bit b is entered next, or none (-1), over code at ipl: the switch for the others that are due. Returns b. IPL 6 or 7 */
static __attribute__((noinline, optimize("Os"))) int wait_for(int ipl, int b)
{
	u16 p = intena & 0x4000 ? irq_due() : 0;
	if (b >= 0) { p &= (u16)~(1u << b); ipl = alev[b]; }
	wait_set(ipl > 1 && p);
	return b;
}
__attribute__((optimize("Os"))) int vecs_disp(int ipl, int b)
{
	if (in_tick || !(intena & 0x4000) || !((intreq & intena) >> b & 1) || lev[b] <= ipl) return -1;
	return wait_for(ipl, disp_set(b));
}

/* The virtual CIAs' timers and TODs, counted by every tick with its elapsed VIA1 T2 clocks d and
 * the beam's lines, and by cia_live between ticks. 709379 / 783360 = 0.9055594 = 59347 / 65536 (+1.3 ppm); an NTSC
 * Agnus's E-clock (agnus_live), 715909 / 783360 = 0.9138948 = 59893 / 65536 (-6 ppm). CIA-A TOD 60 Hz there.
 * It was 927 / 1024 (0.9052734): the virtual CIAs, and with them timer.device's E-clock based
 * system time, ran 316 ppm slow, so the Workbench clock fell behind by about 1.1 s an hour (27 s a
 * day). d <= 60000: d * 59347 + 65535 < 2^32. CIA-B TOD counts HSYNC (the lines), CIA-A TOD 50 Hz.
 * The timers take at most CIA_STEP counts (11.5 ms of the E-clock) at a time, and in a redraw only while
 * INTENA lets a CIA's interrupt through, which is taken there. A program that polls a timer sees it as it stands at each read (cia_live).
 * graphics.library's TOD test (Kickstart 40.063
 * $F8C4B8-$F8C4FA, 40.068 A1200 $F8BBCC-$F8BC0E, A4000 $FAB124-$FAB166) starts CIA-A timer A one-shot from $FFFF and loops until TAHI reads below $80:
 * the counter stands in that window for 32768 counts (46 ms). A tick or read that counted more
 * than that at once (a long redraw with ticks nested in it, console output from the tick, a
 * stalled host) took the counter past 0, the one-shot timer stopped at $FFFF, and the loop never
 * ended. The counts not taken stay owed (cia_owed) and later ticks and reads take them, so the
 * timers lose no time. The loop reads TODLO and TAHI, a step each: with counts owed, three ticks between two of its reads of
 * TAHI passed the window (a loaded host: the processor runs now and then, each time with a tick due). So the ticks between two accesses
 * of a program to a timer, a TOD or a control register (cia_poll) take one step together. The limit ends after CIA_QUIET ticks with
 * counts owed and no such access (cia_pay). ICR is left out: music on a CIA timer has to catch up after a redraw.
 * CIA-A's TOD counts the counts taken, not the clock: counted at once, it stood still while a timer
 * started after a redraw or a stall took what was owed, 32768 counts in about a millisecond. Kickstart 1.3's timer.device waits for TODLO to
 * change with CIA-B's timer B run from $FFFF and gives alert $15000002 (AN_TMBadSupply) when TBHI falls below $80 first ($FE8F8E-$FE8FAC). */
#define CIA_STEP 0x2000
#define CIA_SMALL 512                            /* up to here nothing is owed: a tick's own counts are 183 */
#define CIA_QUIET 24
static u32 cia_owed, cia_room = CIA_STEP;       /* cia_room: the counts that may be taken at once */
static u8 cia_seen;                              /* calls of cia_pay left to the end of a program's poll */
/* the counts to take now of those owed */
static __attribute__((noinline, optimize("Os"))) u32 cia_pay(void)
{
	u32 n = cia_owed > cia_room ? cia_room : cia_owed;
	if (cia_seen) cia_room = --cia_seen ? cia_room - n : CIA_STEP;
	return n;
}
static u16 eclk_k = 59347;          /* the E-clock in VIA clocks x 65536 (agnus_live) */
static u8 tod_k = 50;               /* CIA-A TOD in Hz, and the E-clock's: a count every eclk_hz / tod_k E-clocks */
static u32 eclk_hz = 709379;
/* What a timer counts (Commodore's CIA specification, ARP cia/Specifications CIA.pdf p. 11: CRA bit 5 and CRB bits 6-5 INMODE): the E-clock (02), or
 * CNT's rising edges, of which none come here (CIA-A's CNT is the keyboard's clock, whose bits the port does not clock:
 * adb.c puts the key into SDR), or for timer B timer A's underflows (INMODE 10; 11 the same while CNT is high, which it
 * stays). Before, every timer counted the E-clock whatever INMODE said: a timer B cascaded on timer A ran ahead by
 * timer A's period. tick_timer looks at the control register it has read: read again here it cost the tick 4 %. */
static inline __attribute__((always_inline)) void cia_count(u32 d, u32 lines)
{
	u32 cdec, n;
	cia_acc += d * eclk_k; cia_owed += cia_acc >> 16; cia_acc &= 0xffff;
	cdec = in_render && !(rnd_on && intena & 0x4000 && intena & 0x2008) ? 0 : cia_owed > CIA_SMALL ? cia_pay() : cia_owed;
	cia_owed -= cdec;
	n = tick_timer(&CIAA(4), &CIAA(5), &CIAA(0xE), &ta_a, &pend_a, 0x01, 0x20, (u16)cdec, 0);
	tick_timer(&CIAA(6), &CIAA(7), &CIAA(0xF), &tb_a, &pend_a, 0x02, 0x60, (u16)cdec, n);
	n = tick_timer(&CIAB(4), &CIAB(5), &CIAB(0xE), &ta_b, &pend_b, 0x01, 0x20, (u16)cdec, 0);
	tick_timer(&CIAB(6), &CIAB(7), &CIAB(0xF), &tb_b, &pend_b, 0x02, 0x60, (u16)cdec, n);
	toda_acc += cdec * tod_k; n = toda_acc >= eclk_hz; if (n) toda_acc -= eclk_hz;     /* CIA_STEP * 60 < eclk_hz: one at most */
	if (!BEAM_STOPPED()) tod_ticks(lines, n);          /* ERSY: no HSYNC, no VSYNC (beam_live) */
}
/* The CIAs' ICR read values and interrupt lines, as an 8520 has them (HRM appendix F, "Interrupt Control"): every flag
 * shows in ICR, bit 7 and the line (PORTS, EXTER) only with a flag that the mask enables. An interrupt for a masked flag is not harmless: XTreme Racing ends its music by
 * taking timer A out of CIA-B's mask, the timer runs on, and its level 6 handler, entered for TA, played the module
 * whose memory had gone to the race.
 * ipl: the level of the code interrupted. A flag whose interrupt was taken (deliv_a, deliv_b) raises INTREQ again only for
 * code that the interrupt can stop: inside a handler that clears INTREQ first and reads ICR after, a tick between the
 * two left PORTS set with no flag behind it, and the interrupt came once more some lines after the handler's end
 * (Foundation's Waste had put another handler into the vector by then). On an Amiga it comes at the RTE if at all. */
__attribute__((noinline)) void icr_out(int ipl)
{
	u16 q = (u16)((pend_a & mask_a && !(deliv_a && ipl >= 2) ? 0x0008 : 0) | (pend_b & mask_b && !(deliv_b && ipl >= 5) ? 0x2000 : 0));
	CIAA(0xD) = (u8)(pend_a | (pend_a & mask_a ? 0x80 : 0));
	CIAB(0xD) = (u8)(pend_b | (pend_b & mask_b ? 0x80 : 0));
	if (q) intreq |= q;
	CW(0x01E) = intreq;
}
/* The flags that the Kickstart's ICR reads took (cart.S's stubs) are no longer pending. A flag nobody reads stays, however
 * often its interrupt is taken (8520: only a read of ICR clears it), so a key or a timer is not lost while the Amiga side
 * cannot read it (Disable(), a tick nested before cia.resource's read). */
static inline __attribute__((always_inline)) void icr_gone(void)
{
	if (icr_taken_a) { pend_a &= (u8)~icr_taken_a; icr_taken_a = 0; deliv_a = 0; }
	if (icr_taken_b) { pend_b &= (u8)~icr_taken_b; icr_taken_b = 0; deliv_b = 0; }
}
/* The CIAs' timers and TODs counted up to now, the ICR cells and INTREQ (PORTS, EXTER) as the tick would leave them: before
 * an access to a CIA register from TALO on, at any IPL, and a custom-page read by code at IPL 6 or 7, where no tick
 * comes (chip.c). What it counts (live_d clocks, live_l lines since the last tick) the next tick leaves out. The lines are the beam's
 * own (live_frac goes on from the tick's t2_acc). The floppy drives move here too, a tick's time at once: a loader with every
 * level masked that polls INTREQR for DSKBLK or DSKSYN gets them. */
static u16 live_t2;
static u32 live_d, live_l, live_frac;
__attribute__((optimize("Os"))) void cia_live(void)
{
	u16 now = t2_now();
	u32 d = (u16)((live_d ? live_t2 : t2_last) - now), l;
	live_t2 = now;
	if (d > 60000) d = 60000;
	if (!live_d) live_frac = t2_acc;
	live_frac += d << 16; l = live_frac / beam_lq; live_frac -= l * beam_lq;
	live_d += d; live_l += l;
	icr_gone();
	cia_count(d, l);
	if (fd_tick) pend_b |= fd_tick(d, -1);
	icr_out(6);
}
/* before a program's access to the CIA register at a, TALO on (chip.c); of a timer, a TOD, a control register: it sees one CIA_STEP pass at most
 * until the next (cia_count) */
__attribute__((noinline, optimize("Os"))) void cia_poll(u32 a)
{
	cia_live();
	if ((a & 0xE00) != 0xC00) { cia_room = CIA_STEP; cia_seen = CIA_QUIET; }
}
/* timer.device's ReadEClock and GetSysTime (cart.S clk_al), at any IPL: at least one count past the last. Each reads CIA-A's timer B
 * three times ([V40] kickstart/timer/micro.asm ReadEClockTime), so on an Amiga no two calls find the same count; a program divides
 * by the difference (WolfPac's frame limiter). Two VIA clocks are 1.8 counts. */
void cia_now(void)
{
	u16 t = live_d ? live_t2 : t2_last;
	while ((u16)(t - t2_now()) < 2) ;
	cia_room = CIA_STEP;                         /* none left: the same count as the call before */
	cia_live();
}
/* ---- Events: the tick at the time an interrupt is due ----
 * On the chips an interrupt comes when its cause does. The regular tick alone (T1_PER, 258 us, 4 lines) brought each up to
 * that much late, and a timer shorter than it one interrupt a tick. ev_next works out when each source raises its next
 * interrupt that INTENA lets through, as a time of the VIA clock (clk_now), and timer 1 is set to the nearest (ev_set). It is asked at
 * the tick's end (ev_due), when INTENA enables a source (vecs_enable) and after a write to a CIA (ev_cia). A source asks for an earlier
 * time by its bit in ev_new. A time is a promise of a tick and no more: the tick counts the chips up to itself and raises what
 * came, so one too early or in vain does no harm. Every source gives a time below 2^16 clocks away, the end of what
 * it looks ahead when nothing comes, so that the comparisons (s32) hold. Not inside a redraw: nothing is dispatched there. */
#define EV_FAR 0xE000u                  /* E-clocks looked ahead: 81 ms */
static u32 ev_at[EV_N], ev_first, t1_b; /* the sources' times, the nearest, when timer 1 interrupts next at the latest */
static u16 ev_ie;                       /* INTENA as ev_next saw it */
static u8 ev_low = EV_MIN;              /* the least time to an event (ev_due) */
/* A tick at VIA clock at, unless one comes by then: timer 1 counts from the event's time, the latch holds the regular period
 * again at once, so the tick after the event's comes T1_PER later by itself. A tick already due sets what comes next at its
 * own end. Outside a tick the timer is only set nearer: writes in a loop do not hold the ticks off. In a tick a regular one that would come
 * shortly before the event waits for it. IPL 6 or 7. */
static __attribute__((noinline, optimize("Os"))) void ev_set(u32 at)
{
	u32 now;
	s32 n, r;
	if (VIA1[vIFR] & 0x40) return;
	now = clk_now();
	n = (s32)(at - now); r = (s32)(t1_b - now);
	if (n < ev_low) n = ev_low;
	if (r <= 0) r = T1_PER;                     /* flag not seen yet: it comes about now */
	if (n >= (in_tick ? r + (s32)EV_MIN : r)) return;
	VIA1[vT1LL] = (u8)n; VIA1[vT1CH] = 0; VIA1[vT1LL] = T1_LATCH;
	t1_b = now + (u32)n;
}
/* The VIA clock at the beam's n-th line from vpos_c on; from 250 lines on their time (250 * beam_lq < 2^32: beam_set) */
static __attribute__((noinline, optimize("Os"))) u32 ev_line(u32 n)
{
	if (n > 250) n = 250;
	return clk_c + ((n * beam_lq - t2_acc + 0xFFFF) >> 16);
}
/* E-clocks to the next flag of CIA b that its mask lets through: a timer is at its underflow one count after 0, timer B
 * cascaded on timer A at that one's, SDR's byte at timer A's 16th; the alarm of CIA-A's TOD. CIA-B's counts lines: *ln */
static __attribute__((noinline, optimize("Os"))) u32 ev_ciat(int b, u32 *ln)
{
	volatile u8 *c = b ? ciab_p : ciaa_p;
	const struct ciatod *t = &tod[b];
	const struct ciat *ta = b ? &ta_b : &ta_a;
	u32 m = b ? mask_b : mask_a, ca = c[0xE00], cb = c[0xF00], a = EV_FAR, n = EV_FAR, x;
	if ((ca & 0x21) == 0x01) a = ((u32)c[0x500] << 8 | c[0x400]) + 1;
	if (m & 1) n = a;
	if (m & 8 && ta->ser && (x = a + ((ta->ser - 1) & 15) * (ta->lat + 1u)) < n) n = x;       /* SDR's byte sent */
	if (m & 2 && cb & 1 && (cb & 0x60) != 0x20) {
		x = (u32)c[0x700] << 8 | c[0x600];
		if (!(cb & 0x60)) x++;
		else if (x && ca & 8) x = EV_FAR;       /* a one-shot timer A underflows once */
		else if ((x *= ta->lat + 1u) < EV_FAR) x += a;
		if (x < n) n = x;
	}
	if (m & 4 && !t->halt) {
		x = ((t->alarm - t->cnt - 1) & 0xFFFFFF) + 1;
		if (b) *ln = x;
		else if (x <= 4 && (x = (x * eclk_hz - toda_acc) / tod_k + 1) < n) n = x;
	}
	return n;
}
static __attribute__((noinline, optimize("Os"))) void ev_next(void)
{
	u32 x, n, ln = ~0u;
	int i;
	if (intena & 0x3FFF & ~ev_ie) ev_new = (1 << EV_N) - 1;
	ev_ie = intena;
	for (i = 0; i < EV_N; i++) if ((s32)(ev_at[i] - clk_c) < 240) ev_new |= (u8)(1 << i);
	if (ev_new & 1 << EV_CIA) {
		n = EV_FAR;
		if (intena & 0x0008) n = ev_ciat(0, &ln);
		if (intena & 0x2000 && (x = ev_ciat(1, &ln)) < n) n = x;
		if (n > EV_FAR) n = EV_FAR;
		n = n > cia_owed ? ((n - cia_owed) << 16) - cia_acc : 0;
		n = clk_c + live_d + (n + eclk_k - 1) / eclk_k;
		if (ln < 250 && (s32)((x = ev_line(ln + live_l)) - n) < 0) n = x;
		ev_at[EV_CIA] = n;
	}
	if (ev_new & 1 << EV_BEAM) {                     /* the frame's end (VERTB), a copper move that sets an INTREQ bit */
		ln = frame_lines;
		if (!ci_off) for (i = ci_next; i < ci_n && ci[i].line < ln; i++) {
			if (CI_REG(ci[i]) != 0x09C || ci[i].line <= vpos_c) continue;
			x = *(volatile u16 *)ci[i].at;
			if (x & 0x8000 && x & intena & 0x3FFF) ln = ci[i].line;
		}
		ev_at[EV_BEAM] = ev_line(ln > vpos_c ? ln - vpos_c : 1);
	}
	if (ev_new & 1 << EV_AUD) ev_at[EV_AUD] = paula_next(clk_c);     /* a sound channel's */
	if (ev_new & 1 << EV_BLIT) {                     /* a blit's finish, for its interrupt; behind a handler asked for 8 times */
		x = 60000;
		if (intena & 0x0040) {
			if (blt.on == 1) x = blt.irq - clk_c;
			else if (intreq & 0x0040 && blt.try) { blt.try--; x = 0; }
		}
		ev_at[EV_BLIT] = clk_c + x;
	}
	ev_new = 0;
	for (ev_first = ev_at[0], i = 1; i < EV_N; i++) if ((s32)(ev_at[i] - ev_first) < 0) ev_first = ev_at[i];
	ev_set(ev_first);
}
/* The tick at pc, late VIA clocks after timer 1's time, asks for the next event when one is near, has passed or changed.
 * The program gets on: an interrupt's handler longer than the time to the next event (the traps of its chip accesses count) would be
 * entered again without an instruction of the interrupted code between, which the regular tick alone never did. Each third such tick
 * in a row at one place, each behind one that dispatched an interrupt, gives the code there more time: 80 us, or T1_PER when a handler
 * held the tick off (qemu's timer comes up to 13 clocks late by itself, and finds a short loop always at one place). */
static u8 ev_took;                      /* the tick before dispatched an interrupt */
static __attribute__((noinline, optimize("Os"))) void ev_due(u32 pc, s32 late)
{
	static u32 at;
	static u8 same;
	if (pc != at || !ev_took) { at = pc; same = 0; }
	else if (++same > 2) { same = 0; ev_low = late > 14 ? T1_PER : 63; }
	ev_next();
	ev_low = EV_MIN;
}
/* after a write to a CIA's timer, TOD, mask or control register (cia_write); now: a flag that waited behind the mask has raised
 * its interrupt */
static __attribute__((noinline, optimize("Os"))) void ev_cia(int now)
{
	ev_new |= 1 << EV_CIA;
	if (in_render || in_tick) return;
	ev_next();
	if (now && intreq & intena & 0x2008) ev_set(clk_c);
}
/* Paula (paula.c): a channel's next interrupt has another time (now: one was raised, out of a tick); a channel's INTREQ bit set, dispatched at the end of the write that did it */
__attribute__((optimize("Os"))) void ev_aud(int now)
{
	ev_new |= 1 << EV_AUD;
	if (in_render || in_tick) return;
	ev_next();
	if (now && intreq & intena & 0x0780) ev_set(clk_c);
}
__attribute__((optimize("Os"))) void aud_irq(u16 bit)
{
	intreq |= bit; ir_show();
	if (!in_tick && !in_render) { irq_soft |= bit; irq_new = -1; }
}
/* a blit started with BLIT enabled (chip.c). Its tick may come nearer than EV_MIN: the next one needs another write of the program's */
__attribute__((noinline, optimize("Os"))) void ev_blit(void)
{
	ev_new |= 1 << EV_BLIT;
	if (in_render || in_tick) return;
	ev_low = 5; ev_next(); ev_low = EV_MIN;
}
extern u32 lvo_call(u32 base, s32 lvo, u32 *regs);
extern void clk_eclock(void), clk_systime(void);
extern u32 clk_orig[2];
/* vbr.c rec_newlib, as dos.library comes: timer.device is there. One older than V36 has neither function: lib_NegSize */
COLD void clk_hook(void)
{
	static const char name[] = "timer.device";
	u32 eb = *(volatile u32 *)4, r[6], l;
	r[2] = eb + 350; r[3] = (u32)name;                                              /* FindName(&DeviceList, name) */
	l = lvo_call(eb, -276, r);
	if (!l || *(volatile u16 *)(l + 16) < 66) return;
	clk_orig[0] = *(volatile u32 *)(l - 58); clk_orig[1] = *(volatile u32 *)(l - 64);   /* the vectors' JMPs, before a call can come */
	r[3] = l;
	r[0] = (u32)clk_eclock; r[2] = (u32)-60; lvo_call(eb, -420, r);                 /* SetFunction */
	r[0] = (u32)clk_systime; r[2] = (u32)-66; lvo_call(eb, -420, r);
	lvo_call(eb, -636, r);                                                          /* CacheClearU */
	puts_("[vecs] timer.device clock led\n");
}

/* A read of $DFF018-$DFF01F (chip.c acc_take; frame: the access fault's): DSKBYTR (floppy/drive.c), and INTREQR by code that
 * VERTB's interrupt can interrupt, IPL 0-2. A program that polls it for VERTB while the
 * interrupt is enabled (Alien Breed 3D under AmigaOS) finds the bit on an Amiga when a read falls between the vertical
 * blank and the interrupt's start; here the interrupt starts in the tick that sets the bit, so the bit was never seen.
 * One that also read it in the frame before gets it once in the new frame. The same with COPER enabled alone: a list that
 * raises it at the frame's top has its handler start in that tick too, and Foundation's Waste's clears both bits. That
 * handler reads INTREQR itself, at IPL 3: no poll, it would take the bit from the loop it interrupted. */
__attribute__((optimize("Os"))) void vb_poll(u32 frame)
{
	static u32 last;
	u32 n = vbl_n, fa = *(volatile u32 *)(frame + 0x14);
	u16 ipl = *(volatile u16 *)frame & 0x0700, s;
	if (!(fa & 4)) { if (fd_bytr) fd_bytr(fa); return; }   /* DSKBYTR */
	if (paula_busy_tick) { s = sr_raise(); paula_poll(ipl >= 0x0600); sr_restore(s); }
	if (ipl >= 0x0300) return;
	rnd_sl = 1;
	beam_live();                                     /* first: a copper move to INTREQ up to now writes the cell */
	ir_show();
	if (n == last + 1 && (intena & 0x4000) && (intena & 0x0030)) CW(0x01E) |= 0x0020;
	last = n;
}

static int vecs_service1(int ipl, u32 pc, u32 fv);
static struct rc_c2p *c2p_rc;                    /* c2p_rec below */
COLD void c2p_seek(u32 pc);
/* VPOSR LOF (bit 15): Agnus toggles it at each frame while BPLCON0 LACE (bit 2) is set (HRM
 * "Interlaced mode"), whoever wrote it: the cell holds LACE as the list left it (cop_keep, vecs_render's end). Alien Breed Tower
 * Assault waits for line $A0 of a short frame; graphics' vertical blank server names the long or the short field's list by it. Set, a
 * field is a long one (frame_len: 313 lines PAL, 263 NTSC), as graphics keeps it without LACE (beam_set's notes). */
static u16 lof = 0x8000;
#define LOF_ST 4
static u8 lof_w = LOF_ST;                    /* LOF_ST or more: LOF stands. LACE was off at a frame's end, whatever the list set further up, or a program
                                              * writes LOF back in each frame (2 more at such a write, 1 less in each frame with LACE) */
/* VPOSW by the CPU (AA p. 29: "LOF=Long frame"; [HRM] hard_c VPOSW): LOF as written, in VPOSR at once; a laced program on
 * vectors of its own sets this way whether the field it is in is a long one, the frame's end toggles from it (above) or, without LACE,
 * leaves it as written; the other bits (V10-V8, the beam's line) are not taken: the beam follows the VIA clock */
COLD void beam_vposw(u16 v)
{
	if ((v ^ lof) & 0x8000 && lof_w < 8) lof_w += 2;
	lof = (u16)(v & 0x8000);
	frame_lines = frame_len(lof);
	CW(0x004) = (u16)((CR(0x004) & 0x7FFF) | lof);
}
/* JOYTEST by the CPU (AA p. 26): bits 15-10 and 7-2 of both ports' counters, Y7-Y2 and X7-X2; bits 9, 8, 1 and 0 kept. Port 1's
 * are the mouse's (adb.c mouse_x, mouse_y), port 2's the joystick layer's, whose JOY1DAT has its direction bits alone
 * (adb.c joy_dat): joy1_hi holds what JOYTEST gave its counters */
u16 joy1_hi;
COLD void joy_test(u16 v)
{
	mouse_y = (u8)((mouse_y & 3) | ((v >> 8) & 0xFC));
	mouse_x = (u8)((mouse_x & 3) | (v & 0xFC));
	joy1_hi = (u16)(v & 0xFCFC);
	joy_dat();
}
int vecs_service(int ipl, u32 pc, u32 fv)
{
	int r, nest = in_render;
	u32 t0 = nest | paula_man | beam_rd ? clk_now() : 0;
	in_tick++;
	if (!nest) paula_t0 = t0;
	r = vecs_service1(ipl, pc, fv);
	in_tick--;
	if (!nest) {
		if (ipl < 2) wait_did = 0;
		ev_took = r >= 0;
		if (wait_on || (intena & 0x4000 && irq_due() & (r < 0 ? 0x3FFF : ~(1u << r)))) wait_for(ipl, r);
	}
	if (nest) rnd_part[RP_NEST] += clk_since(t0);    /* a tick nested in a render (diag.h RP_NEST) */
	else if (t0) {                                   /* time the program did not have: one that feeds Paula by hand, */
		t0 = clk_since(t0);
		paula_held += t0; paula_t0 = 0;
		if (beam_rd) beam_lag += t0;             /* or waits for the beam */
	}
	return r;
}
/* The beam's frame has ended: VERTB, and the render of the new one is due, or not. Of pictures that change with each frame (two in turn, a sprite in
 * every second one) an even rhythm shows one alone. So with Display Updates Automatic an even gap between two renders does not come twice in a row, be it by the
 * rate (render_cur) or by a render's own length: 2 and 3 frames in turn at 2 of 5, 1 and 2 at 2 of 3. Once in 8 renders it is the other way round, for
 * three pictures in turn. An interlaced picture has a rule of its own (fld_ok) */
static __attribute__((noinline, optimize("Os"))) void frame_end(void)
{
	u32 g;
	while (vpos_c >= frame_lines) {
		if (ci_frame == vbl_n) ci_end(vbl_n + 1);  /* the rest of the frame's moves, unless a read did it */
		vpos_c -= frame_lines;
		if (beam_pal) frames_c++;
		if (CR(0x100) & 4) {
			lof ^= 0x8000;
			if (lof_w == LOF_ST || (lof_w && !in_render)) lof_w--;
		} else if (lof_w < LOF_ST) lof_w = LOF_ST;
		fld_late = 0;
		frame_lines = frame_len(lof);
		vbl_pend = 1;
		intreq |= 0x0020;                          /* VERTB */
		if (render_div != UPD_AUTO) { render_cur = render_div == 2 ? 2 : 1; au_n = 0; au_clk = 0; }
		vbl_n++;
	}
	g = vbl_n - rnd_f;
	if (!fld_skip && (g < render_cur >> (render_cur > 2) || (render_div == UPD_AUTO && !fld_c && g == rnd_gap && (g | render_cur) != 1 && !(g & 1 && render_cur != 3) == !!au_n))) { render_due = 0; return; }
	if (render_due && !in_render && !rnd_on && render_gap >= render_line) render_late = 1;     /* its window passed undrawn */
	render_due = 1; render_gap = 0;
	if (!rnd_on) render_wait = 0;
}
/* d VIA clocks and so many lines have gone by (the tick, cus_late) */
static inline __attribute__((always_inline)) void beam_on(u32 d, u32 lines)
{
	if (key_wait) {                                      /* the keyboard */
		if (pend_a & 0x08 && !key_ack) key_wait = KEY_SYNC;
		else if (!(CIAA(0xE) & 0x40)) key_wait = key_wait > d ? key_wait - d : 0;
	}
	vpos_c += lines;
	/* frames_c counts 50 Hz of real time (crash records, the heartbeat, the overlay's rates, time-outs):
	 * the frames of the fixed PAL beam, else VIA time (313 x 50.135 = 15692 VIA clocks) */
	if (!beam_pal) { static u32 rt_acc; rt_acc += d; while (rt_acc >= 15692) { rt_acc -= 15692; frames_c++; } }
	if (vpos_c >= frame_lines) frame_end();
}
/* A read of the custom page or of a CIA by code at IPL 6 or 7, where no tick comes (chip.c): the CIAs up to now; at the end of the beam's
 * frame, and long before T2 wraps, the time since the last tick is taken over as a tick takes it. So VERTB shows in INTREQR at the
 * frame's end (Battle Command waits for it there), LOF changes, the beam goes on for as long as the program polls, and an interrupt that is
 * due comes when the IPL falls. */
__attribute__((optimize("Os"))) void cus_late(void)
{
	u32 d, l;
	cia_live();
	d = live_d; l = live_l;
	if (in_tick || in_render || (vpos_c + l < frame_lines && d < 0x8000)) return;
	t2_last = live_t2; clk_c += d; t2_acc = live_frac;
	live_d = live_l = 0;
	beam_on(d, l);
	ir_show();
	(void)wait_for(7, -1);
}
/* The list of a frame that has begun, by the tick before it dispatches anything: the first moves of one that goes on (cop_top), another one read. 1,700 moves
 * take some 2 ms. So as a render reads it, at IPL 3 with ticks nested that dispatch nothing */
static __attribute__((noinline, optimize("Os"))) void cop_read(void)
{
	if (cop_tp && cop_free()) cop_top();
	if (in_render || ci_lc == cop_st || ci_lc == COP_LC()) return;
	in_render = 1;
	__asm__ volatile ("move.w #0x2300,%%sr" ::: "memory", "cc");
	copper_run();
	__asm__ volatile ("move.w #0x2600,%%sr" ::: "memory", "cc");
	in_render = 0;
}
/* A render over code at ipl, begun or gone on with until it is through or left */
static __attribute__((noinline, optimize("Os"))) void rnd_run(int ipl)
{
	/* Draw at IPL 3, not 6: VIA1 ticks and ADB bytes (IPL 6), the sound chip (5) and the SCC
	 * receive interrupt (4) nest during a long redraw, so time, input and serial input keep
	 * going; in_render stops a nested tick from rendering. An Amiga interrupt that is due
	 * has the render left for it (A render beside the program). */
	static u32 dt, v0;                           /* its time so far, the frame it began in */
	u32 t0 = clk_now();
	in_render = 1; rnd_t = t0;
	if (rnd_on) { rnd_want = 0; co_sw(&rnd_sp); }
	else {
		dt = 0; v0 = vbl_n; rnd_gap = v0 - rnd_f; rnd_f = v0;
		rnd_par = rnd_sl; rnd_sl = 0;
		render_due = 0; render_late = 0;
		rnd_go(ipl, 0, 0); rnd_on = 1; rnd_want = 0;
		co_new(&rnd_sp, rnd_co, (u32)istack + CO_RND);
	}
	in_render = 0;
	dt += clk_since(t0);                         /* a full redraw can take longer than T2 */
	if (cop_tp || ci_lc != cop_st) cop_read();   /* a frame that began in it: its list, */
	if (rnd_on) { render_wait = 0; beam_live(); return; }     /* its moves so far */
	if (vbl_n != v0 && (~intena & 0x4020)) fld_late = 1;     /* else its VERTB was let in: VERTB_LATE tells */
	{
		rnd_clk += dt; if (dt > rnd_max) rnd_max = dt;
		if (render_div == UPD_AUTO) {                /* Display Updates Automatic (render_cur, AU_UP) */
			au_clk += dt;
			if (++au_n == AU_RENDERS) {
				u32 m = au_clk / AU_RENDERS;
				if (m > AU_TOP) render_cur = 5;
				else if (m < AU_DOWN) render_cur = 1;
				else if (m < AU_UP ? render_cur > 3 : render_cur < 3) render_cur = 3;
				au_n = 0; au_clk = 0;
			}
		}
	}
}
static int vecs_service1(int ipl, u32 pc, u32 fv)
{
	const u16 ir_in = intreq;            /* INTREQ as this tick found it (for the never-cleared check) */
	/* Real elapsed time from VIA1 T2 (free-running down-counter at 783360 Hz), so virtual time keeps
	 * pace with the wall clock whatever the tick rate: the beam's lines (beam_lq: 50.135 VIA clocks a PAL
	 * line), CIA E-clock 709379 Hz (= 0.9056 VIA clocks, 59347/65536). A tick comes at timer 1's regular time or at an
	 * event's (ev_set) and takes a step of any length. hk: the regular tick's work is due, for so many clocks since the last
	 * (0: an event's tick between two). Regular ticks and the periods that had none (held off) count the time:
	 * ticks_c + ticks_lost_c, a T1_PER each. */
	static u32 hk_l, hk_t;               /* the clock at the last regular tick; when the next is due */
	u32 d = via_elapsed(), hk = 0, now = clk_c + d;
	s32 late = (s32)(now - t1_b), x = (s32)(now - hk_t);
	clk_c = now; t1_b = now + T1_PER;
	if (x > -(s32)EV_MIN) {
		hk = now - hk_l; hk_l = now;
		if (hk > 60000) hk = 60000;
		hk_t += T1_PER; ticks_c++;
		if (x >= (s32)T1_PER) { x /= (s32)T1_PER; ticks_lost_c += (u32)x; hk_t += (u32)x * T1_PER; }
	}
	if (blt.on & 1 && !in_render) blit_tick(ipl, pc);
	if (beam_rd && ipl < 3 && !in_render && clk_c - beam_lag - beam_o > 400 && !(beam_rd >>= 1)) beam_lag = 0;
	{
		u32 vbr;                         /* a MOVEC to VBR that was not rerouted, a level handler in an adopted table (vbr.c) */
		__asm__ volatile("movec %%vbr, %0" : "=d"(vbr));
		if (vbr != (u32)vbr_tab || vbr_lost || (vbr_amiga != vbr_os && !vbr_virt0)) vbr_tick(vbr, pc);
		if (low_back) low_close();
		if (cm_d && *cm_d != cm_v) mmu_modes();
		if (vbr_res_a && vbr_virt0 && !vbr_amiga) vbr_res_clear();
		if (rec_on && c2p_rc) c2p_seek(pc);     /* a record's c2p routine not yet found (c2p_rec) */
	}
	if (ln_due) ln_fit(fv >> 16, pc);
	l5_tick = 0;
	if (asc_dead && !l5_said) { l5_said = 1; puts_("[vecs] sound chip interrupt storm (level 5): FIFO mode off, audio.device silent\n"); }
	if (!fv_seen) {
		fv_seen = 1;
		logf_("[vecs] first VIA1 tick via vector offset \003\016", fv & 0xfff, (fv & 0xfff) == 0x78 ? " (level 6: GLUE A/UX mapping)\n" : " (not level 6: GLUE classic mapping?)\n");
	}
	if (hk) {
		static u32 hb_frame;
		u32 due = 250;                                       /* every 5 s (50 Hz) */
#ifndef RELEASE
		if (blog_buf[(blog_pos - 1) & (BLOG_SIZE - 1)] != '\n') due = 300;   /* a line that someone is writing is waited for, up to 1 s */
#endif
		if (frames_c - hb_frame >= due) { hb_frame = frames_c; heartbeat(pc, (u32)ipl); }
#ifndef RELEASE
		if (con_pos != con_end && (*(volatile u8 *)(dual_scc ? scc : scc + 2) & 4)) con_send(con_pos + 1);
#endif
		if (!(ticks_c & 255)) {
			if (disp_new) disp_say();
			crash_tick();                /* crash.c: a crash report waiting for the SCSI bus (every 256th tick) */
			if (istack[IST_CANARY - 1] != IST_FILL || istack[0] != IST_FILL || !(ticks_c & 4095))
				istack_check(pc);        /* vbr.c: the interrupt stack's canary (65 ms) and deepest use (1 s) */
		}
#ifndef RELEASE
		if (netlog[0]) netlog_tick();    /* scsi.c: the RAM log out through the DaynaPORT, when the SCSI bus is free */
#endif
		if (serlink[0]) serlink_tick();  /* scsi.c: the modem port's Wi-Fi link through the DaynaPORT */
	}
	icr_gone();

	{
		u32 lines;
		/* T2 is 16 bits (83.7 ms): deltas up to 60000 (76 ms) are real time. The old 25 ms clamp
		 * dropped time whenever a tick was held off longer (e.g. a full redraw in the tick). */
		if (d > 60000) d = 60000;                 /* clamp catch-up after a long stall */
		t2_acc += d << 16; lines = t2_acc / beam_lq; t2_acc -= lines * beam_lq;
		{
			u32 dc = d, lc = lines;
			if (live_d) {                                    /* cia_live counted part of it already */
				dc = d > live_d ? d - live_d : 0; lc = lines > live_l ? lines - live_l : 0;
				live_d = live_l = 0;
			}
			cia_count(dc, lc);                               /* CIA timers and TODs */
		}
		if (pot_t0) pot_tick(now);
		if (hk) {
		if (dev_tick) dev_tick(hk);                          /* Mac-native devices (cart/devices/): periodic work, IPL 6 */
		}
		beam_on(d, lines);
		/* a frame begun with another list: its moves from the frame's start, not the last list's */
		if (cop_tp || ci_lc != cop_st) cop_read();
		ci_apply(vpos_c);
		if (con3_p) con3_see();
		if (paula_tick(clk_c)) ev_new |= 1 << EV_AUD;       /* Paula up to now (paula.c) */
		/* Draw after graphics' VBlank server has run, not in the frame's first tick: for an
		 * interlaced view it loads COP2LC (LOF/SHF list, by LOF) only while the beam is still above the
		 * display's top line (graphics/c/misc.asm _vbasm, "too far?": ~21 lines, 1.3 ms), and a
		 * redraw in front of it took longer than that at 68040 speed, so laced screens never came
		 * up. And only once the program woken by the vertical blank (WaitTOF) has had its time to
		 * change its copper list: the renderer reads the list when it draws, and drawn in the middle
		 * of such a change (graphics' ScrollVPort writes the planes' pointer moves one by one,
		 * $F86162-$F86208 in 40.063, $F868DA-$F86980 in 40.068 A1200, $FA5E32-$FA5ED8 in A4000, from a task) it showed a frame with some planes moved and the
		 * others not; after a long render, which holds VERTB back, the program runs just when the
		 * next render is due. So: a tick that interrupted code below Amiga level 3 with VERTB taken
		 * and either the CPU waiting in STOP (the program done: exec's idle loop) or as many lines
		 * gone by since VERTB was taken as the frame's display starts below the top (render_line:
		 * on an Amiga the copper reads the plane pointers there; a program that never waits), or
		 * without either when the frame before passed its wait undrawn (render_late: code at level
		 * 3 or above from there to its end); or after 320 lines of waiting (render_wait; it restarts
		 * at each frame, so only while every second frame is drawn). */
		if (l3_new && ipl < 3 && !in_render) l3_new--;
		if (rnd_on ? (vb_wait(lines), !in_render && rnd_go(ipl, lines, pc)) : render_ok(ipl, lines, pc) && fld_ok()) rnd_run(ipl);
	}
	if (!BEAM_STOPPED()) {                   /* ERSY: the counters stand (beam_live) */
	CW(0x004) = (u16)(lof | (chip_aga ? 0x2300 : chip_ecs ? 0x2000 : 0) | (chip_ntsc << 12) | ((vpos_c >> 8) & 7));   /* VPOSR: LOF + V10-V8 (hard_c:154); Agnus id 0 (OCS PAL), $20 (ECS 8372 PAL) or $23 (Alice PAL), $10 more for NTSC (hard_c:160-162; WinUAE custom.cpp VPOSR 2516-2517) */
	/* VHPOSR: V7-V0 and the horizontal position H8-H1 in colour clocks (beam_hcc a line, 227 PAL), from the
	 * part of the current line VIA T2 has run (t2_acc): graphics busy-waits on H with interrupts disabled
	 * (e.g. graphics.library at $F87CB6 in 40.063, $F88436 in 40.068 A1200, $FA798E in A4000). */
	CW(0x006) = (u16)((vpos_c << 8) | (u16)(t2_acc * beam_hcc / beam_lq));
	}

	if (hk) {
		/* floppy drives (cart/floppy/): disk DMA, index (ICR FLG). Behind the render: a VERTB that came in it is known */
		if (fd_tick) pend_b |= fd_tick(hk, in_render << 3 | ipl);
		/* inputs (adb.c): mouse counters and buttons, one key per handshake into CIA-A SDR + SP flag */
		adb_tick();
		ports_tick();
		/* the next code (key_wait), whatever ICR's mask and INTENA say and whoever runs */
		if (kq_head != kq_tail && !key_wait && !(CIAA(0xE) & 0x40)) {
			u8 raw = (u8)key_pop();
			CIAA(0xC) = (u8)~(u8)((raw << 1) | (raw >> 7));               /* SDR, active low, rotated */
			pend_a |= 0x08;                                                /* ICR SP */
			key_ack = 0;
			key_wait = KEY_SYNC;
			keys_delivered++;
		}
	}
	/* ICR read value: IR bit + flags. Written after the key delivery above: written before it, the
	 * cell lacked the SP flag the same tick raised the interrupt for, and cia.resource's read in
	 * that interrupt found no SP. */
	if (hk && ak_acc && ak->tick()) intreq |= 0x0008;      /* Akiko on INT2 (cd32/akiko.c) */
	icr_out(in_render && rnd_on ? rnd_ipl : ipl);
	if (in_render && !rnd_on) return -1;                /* nested in a stretch of the save states' module (IPL 3): after it */
	if (in_render) {                                    /* in a render: it is left for an interrupt due, a new frame's list, and a program that waits, by parts */
		if ((intena & 0x4000 && irq_due() >> rnd_lo) || (cl_room() && ci_lc != COP_LC())
		    || (rnd_ipl < 3 && rnd_par | rnd_sl && (clk_c - rnd_t > RND_PART || vpos_c + RND_TAIL > frame_lines))) { rnd_want = !(rnd_band & 0x40); return -1; }
	}
	if (ev_new || intena & 0x3FFF & ~ev_ie || (s32)(ev_first - clk_c) < 240) { if (!in_render) ev_due(pc, late); else { ev_next(); return -1; } }
	if (in_render) return -1;
	if (!(intena & 0x4000)) return -1;
	if (irq_late) {                                      /* it comes behind the instruction at late_pc (vecs_enable) */
		if (pc == late_pc) return -1;
		irq_late = 0;                                    /* that one went elsewhere */
	}
	{
		static int last_bit = -1;
		static u32 same_c;
		u16 p = irq_due();
		int k;
		if (!p) { last_bit = -1; return -1; }
		for (k = 0; k < 14; k++) {
			int b = disp_order[k];
			if ((p >> b) & 1 && lev[b] > ipl) {
				/* nobody clears it: drop it once and say so. Only a bit still set from the tick before
				 * counts: one that was clear when this tick began was cleared by its handler and raised
				 * again, a new event (devices complete requests via PORTS on every tick under load). */
				if (b == last_bit && ((ir_in >> b) & 1) && (same_c += hk != 0) > 2000) {
					logf_("[vecs] INTREQ bit \002 never cleared; dropped\n", b);
					intreq &= (u16)~(1u << b); ir_show(); same_c = 0; return -1;
				}
				if (b != last_bit || !((ir_in >> b) & 1)) same_c = 0;
				last_bit = b;
				return disp_take(b);
			}
		}
	}
	return -1;
}

/* An ENABLE (cart.S intena_on) or an INTENA or INTREQ write with SET, trapped (cart.S trap_irq) or at a Line-A site
 * (aline_hook), by the code whose SR is at f, its PC behind it: the INTREQ bit the tick would dispatch, pending, enabled and above
 * the code's IPL, dispatched now (cart.S l6_disp), or -1. Left to the next VIA1 tick, a
 * caller that re-disables at once (ReadEClock back to back) was found disabled by nearly every tick (cart.S intena_on).
 * Not inside a tick (it dispatches at its end, a redraw takes none). */
static __attribute__((noinline, optimize("Os"))) int due_bit(int ipl, u16 p)
{
	int k;
	if (p) for (k = 0; k < 14; k++) {
		int b = disp_order[k];
		if ((p >> b) & 1 && lev[b] > ipl) return b;
	}
	return -1;
}
static __attribute__((noinline, optimize("Os"))) int due_at(int ipl, u16 p)
{
	int b;
	if (in_tick || in_render || !(p | wait_on)) return -1;
	b = intena & 0x4000 ? due_bit(ipl, p) : -1;
	return wait_for(ipl, b < 0 ? b : disp_take(b));
}
/* The end of a trap whose write started a long blit (go 1, chip.c blit_start), or the Line-A word of a program that waits for its rows (go 2,
 * blit_back), code at ipl: the bit of a handler to enter between two rows, or -1 when all are moved. Rows are moved between
 * any two handlers, so the blit gets on. BLIT stays for the tick: it is a blit's before this one, and its handler would find
 * the program at a write whose next instruction may tell it more (chip.c blt.hold). */
static __attribute__((noinline, optimize("Os"))) int blit_gaps(int ipl)
{
	struct blt *b = BLT;
	int r, g = b->go;
	b->go = 0;
	for (;; g = 2) {
		if (b->on == 3 && g > 1) blit_step();
		if (b->on != 3) return -1;
		b->go = -1;                         /* the Mac's interrupts above ipl; a tick here dispatches nothing (cart.S FIRSTINSN) */
		__asm__ volatile("move.w %0, %%sr\n\tnop\n\tmove.w #0x2700, %%sr" :: "d"((u16)(ipl << 8 | 0x2000)) : "memory");
		b->go = 0;
		if ((r = due_at(ipl, irq_due() & 0x3FBF)) < 0) continue;
		if (b->on == 3) blit_park();
		return r;
	}
}
/* A program's own write: the chips' request reaches the CPU only after the write has ended (WinUAE 6.1.0 custom.cpp doint_delay_intena: the
 * IPL lines change half a colour clock after it, and a 68000 needs one clock more; a 68040 wants them for two clocks, UM 7.5, and goes on
 * with the next instructions before a write is over, UM 7.7), so the instruction behind the write is still carried out. Agony counts on it:
 * DMACON is written there, and its handler, entered with a vertical blank that was pending, does not go back there while fire is held.
 * That instruction is let through as one of a trap is (chip.c trace_one); at its end (trace_c, or a Line-A site's end) the interrupt comes, also when the
 * instruction took the bits away: irq_late, the INTREQ bits due at the write. At once, as before, where the trace would show or could go astray:
 * before an instruction with SR or CCR, TRAP, STOP, RTE, CHK, a division, the FPU's, one in another page, in the ROM, and in a program that traces. */
extern void trace_late(u32 frame);
static __attribute__((noinline, optimize("Os"))) int late_set(u16 *f, int ipl, u16 p)
{
	u32 pc = *(u32 *)(f + 1);
	u16 op;
	if (in_tick || in_render || f[0] & 0xC000 || f[3] == 0x0024 || pc - 0x00F00000u < 0x100000u || !(pc & 0xFFE) || pc & 1) return 0;
	if (!(intena & 0x4000) || due_bit(ipl, p) < 0) return 0;
	op = *(volatile u16 *)pc;
	switch (op >> 12) {
	case 0: if ((op & 0x3F) == 0x3C) return 0; break;
	case 4:
		if ((op & 0xF9C0) == 0x40C0 || (op & 0xF140) == 0x4100 || (op & 0xFFC0) == 0x4C40) return 0;
		if (op - 0x4E40u < 0x40 && op != 0x4E71 && op != 0x4E75) return 0;
		break;
	case 5: if ((op & 0xF8) == 0xF8) return 0; break;
	case 8: case 15: return 0;
	}
	late_pc = pc;
	irq_late = p;
	if (op >> 12 != 10) { irq_late |= LATE_T1; trace_late((u32)f); }  /* a Line-A site looks at irq_new itself */
	irq_new = -1;
	return 1;
}
int vecs_enable(u16 *f)
{
	int ipl = f[0] >> 8 & 7, wr = irq_new == -128;
	u16 p, l = irq_late;
	if (l & LATE_T1) return -1;                                     /* that instruction is not over */
	irq_new = 0;
	irq_late = 0;
	if (blt.go > 0) return blit_gaps(ipl);
	if (intena & 0x3FFF & ~ev_ie && !in_tick && !in_render) {       /* a source enabled now: when it interrupts */
		u16 s;
		__asm__ volatile("move.w %%sr,%0\n\tori.w #0x0700,%%sr" : "=d"(s) :: "memory");
		ev_next();
		__asm__ volatile("move.w %0,%%sr" :: "d"(s) : "memory");
	}
	if (l && !in_tick && !in_render) {
		int b = due_bit(ipl, l | irq_due());
		return wait_for(ipl, b < 0 ? b : disp_take(b));
	}
	p = irq_due();
	if (!(p | wait_on)) return -1;
	if (wr && p && late_set(f, ipl, p)) return -1;
	return due_at(ipl, p);
}
/* the end of a handler entered as exec enters it (cart.S .Lexit), of code at ipl: the bit to dispatch of those a write set */
__attribute__((optimize("Os"))) int vecs_exit(int ipl)
{
	u8 on = wait_on;
	int b = due_at(ipl, (u16)(irq_due() & irq_soft));
	if (b < 0) wait_set(on);                    /* the handler runs on to its RTE */
	return b;
}
/* VIA2's timer flag came through (above, "An interrupt that waits"), over code at pc, at ipl (7: cart.S FIRSTINSN): the bit to dispatch, or -1. BLIT not
 * where a program waits for its rows (blit_gaps) */
static __attribute__((noinline, optimize("Os"))) int wait_take(int ipl, u32 pc)
{
	int b;
	wait_set(0);
	if (ipl > 1 || (irq_late && pc == late_pc)) return -1;       /* the latter: it comes behind this instruction (vecs_enable) */
	if (pc != wait_pc) { wait_pc = pc; wait_did = 0; }
	b = due_at(ipl, (u16)(irq_due() & (~wait_did | irq_soft) & (blt.on == 3 ? 0x3FBF : 0x3FFF)));
	if (b >= 0) wait_did |= (u16)(1u << b);
	return b;
}
/* at the start: timer 1 free-running, so that a read of its counter (HWProbe's REGS) takes the flag for 84 ms at the most */
static COLD __attribute__((noinline, optimize("Os"))) void wait_init(void)
{
	volatile u8 *v = have_hw ? (volatile u8 *)HWINFO[10] : (volatile u8 *)0x50F02000;
	u16 t;
	if (!v) return;
	v[vIER] = 0x7F;
	v[vACR] = (u8)((v[vACR] & 0x3F) | 0x40);
	v[vT1LL] = 50; v[vT1CH] = 0; v[vT1LL] = 0xFF; v[vT1LH] = 0xFF;
	for (t = t2_now(); !(v[vIFR] & 0x40); ) if ((u16)(t - t2_now()) > 7834) { puts_("[vecs] VIA2 timer 1 silent: waiting interrupts by the tick\n"); return; }
	via2 = v;
}

/* ---- load-time ROM rewrite (D4 idea): the Kickstart's own CIA reads without a trap ---- */
extern u32 icr_stubs_a[8], icr_stubs_b[8];
extern void eclk_rd(void), icr_rd_x_d1(void);
/* The words w[0...] are the n words of p */
static COLD int words_are(volatile u16 *w, const u16 *p, int n) { while (n--) if (*w++ != *p++) return 0; return 1; }
/* ICR reads -> read-clear stubs, their number returned (0: the image is patched already, a warm reboot). "move.b", "tst.b" and "btst" on a
 * register that no clock changes (PRA to DDRB, SDR) at its absolute address: the same through the cells' alias page (chip.c
 * mmu_enable; memmap.h). timer.device's reads of CIA-A's timer B and TOD, (a1) = $BFE001 ([V40] kickstart/timer micro.asm
 * ReadEClockTime, vblank.asm ReadTOD): the three of the timer in a stub (cart.S), the cells as clk_eclock's count
 * left them or the last tick; the TOD's from its count, which no latch holds. cia.resource's SetICR, (a0) = either CIA,
 * which timer.device calls at each ReadEClock: a stub too. A reader not found here traps. */
static COLD int patch_cia_reads(void)
{
	static const u16 tb[] = { 0x1629, 0x0700, 0x1829, 0x0600, 0x1429, 0x0700 };                          /* move.b $700(a1),d3; $600(a1),d4; $700(a1),d2 */
	static const u16 td[] = { 0x1029, 0x0A00, 0xE148, 0x1029, 0x0900, 0xE188, 0x1029, 0x0800 };          /* TODHI, TODMID, TODLO into d0 */
	static const u16 si[] = { 0x1228, 0x0D00, 0x0881, 0x0007 };                                          /* move.b $D00(a0),d1; bclr #7,d1 */
	volatile u16 *w = (volatile u16 *)0x00F80000;
	int n = 0;
	for (; w < (volatile u16 *)0x00FFFFE0; w++) {
		u16 op = w[0], o = op & 0xF1FF;
		volatile u16 *x = w + 1 + (op == 0x0839);                /* btst #n,abs.l: the address after the number */
		if (o == 0x1039 || o == 0x0139 || op == 0x0839 || op == 0x4A39) {
			u32 a = (u32)x[0] << 16 | x[1], r = a >> 8 & 15, s = 0;
			if (o == 0x1039) s = a == 0x00BFED01 ? icr_stubs_a[op >> 9 & 7] : a == 0x00BFDD00 ? icr_stubs_b[op >> 9 & 7] : 0;
			if (s) {
				w[0] = 0x4EB9; w[1] = (u16)(s >> 16); w[2] = (u16)s;   /* jsr stub.l */
				n++;
			} else if ((a >> 12 == 0xBFE || a >> 12 == 0xBFD) && (r < 4 || r == 12)) {
				x[0] = 0x00DF; x[1] = (u16)(x[1] - 0x1000);
			}
		} else if (op == tb[0] && words_are(w, tb, 6)) {
			w[0] = 0x4EB9; *(volatile u32 *)&w[1] = (u32)eclk_rd; w[3] = 0x6004;      /* jsr; bra.s past the rest */
		} else if (op == td[0] && words_are(w, td, 8)) {
			w[0] = 0x2039; *(volatile u32 *)&w[1] = (u32)&tod[0].cnt; w[3] = 0x6008;  /* move.l cnt,d0; bra.s */
		} else if (op == si[0] && words_are(w, si, 4)) {
			w[0] = 0x4EB9; *(volatile u32 *)&w[1] = (u32)icr_rd_x_d1; w[3] = 0x4E71;  /* jsr; nop */
		}
	}
	return n;
}

/* DISABLE and ENABLE (exec/ables.i: "move.w #$4000,$DFF09A" 33FC 4000 00DF F09A, "move.w #$C000,$DFF09A"
 * 33FC C000 00DF F09A; 75 and 86 sites in Kickstart 40.068 A1200 and in 40.063, 63 and 72 in 40.068 A4000, docs/loader.md "Principles") -> "jsr intena_off.l" or
 * "jsr intena_on.l" (cart.S) and a NOP: the write trap costs an access fault and a trace exception
 * per site (on qemu, whose 68040 restarts the faulting instruction, about 550 instructions), and
 * these two make up nearly all trapped writes of a running system (HWProbe SPEED, a count by
 * register). Returns the sites rewritten; 0 when the image is patched already (a warm reboot). */
extern void intena_off(void), intena_on(void);
static COLD int patch_intena(u32 lo, u32 hi)
{
	volatile u16 *w = (volatile u16 *)lo;
	int n = 0;
	u32 i;
	for (i = 0; i + 4 < (hi - lo) / 2; i++)
		if (w[i] == 0x33FC && (w[i + 1] == 0x4000 || w[i + 1] == 0xC000) && w[i + 2] == 0x00DF && w[i + 3] == 0xF09A) {
			u32 s = w[i + 1] == 0x4000 ? (u32)intena_off : (u32)intena_on;
			w[i] = 0x4EB9; w[i + 1] = (u16)(s >> 16); w[i + 2] = (u16)s; w[i + 3] = 0x4E71;   /* jsr stub.l; nop */
			n++;
			i += 3;
		}
	return n;
}

/* The ROM data (link.ld ks_data; cart.S ks_data_slot): made at image time from the ROM the image is made with
 * (mkimage.py rom_data), so that the cartridge itself holds nothing of a ROM; stage 2 copies them with the cartridge.
 * tf, data, mod: topaz 8's TextFont, tf_CharData and tf_Modulo (fontgen.py location; ovl_draw). site_sum, site_n: the
 * image's checksum longword and the sites of patch_plain, in tab from 0. al_sum, al_n: the hash of the Line-A sites'
 * original words and their count for ks_aline, in tab from al_off. The encodings: kssites.py tables.
 * All zeros, an image without the data, change nothing. */
struct ks_data { u32 tf, data, mod, site_sum, al_sum; u16 site_n, al_n, al_off, pad; u8 tab[]; };
extern const struct ks_data ks_data;

/* Kickstart's writes to plain custom registers (vecs.h CUS_PLAIN: only their cell counts; those of the display stay on the
 * trap, cart.S cpu_write) -> the same write through the cells' writable alias $DFE000: the cell is the whole write, so the
 * access fault and, on qemu, the trace exception of the trapped write go (on qemu 15.7-18.6 us a write). The sites
 * (ks_data ks_site, from kssites.py at image time): "move/clr ...,$00DFFxxx", whose address word $Fxxx
 * becomes $Exxx, and "move/clr ...,d16(An)" with An the custom base on every path to it (graphics.library's blitter,
 * line and vertical blank code), whose displacement becomes d16 - $1000: one word each, the instruction's length and
 * flags kept, no stub. Only at the first start of a Mac boot (restart: a ColdReboot finds them rewritten) and only for
 * the image they were found in: its checksum longword at $FFFFE8 as the ROM the image was made with has it
 * (ks_checksum refits it after the patches). A site whose register is not plain (any more) is kept. Returns the sites
 * rewritten, -1 for another image. */
static COLD int patch_plain(int restart)
{
	volatile u16 *w = (volatile u16 *)0x00F80000;
	const u8 *p = ks_data.tab;
	u32 i, k = 0, b, r, m = ks_data.site_n;
	int n = 0;
	if (restart) return 0;
	if (*(volatile u32 *)0x00FFFFE8 != ks_data.site_sum) return -1;
	for (i = 0; i < m; i++) {
		b = *p++;
		if (b < 4) {        /* far: the distance in two bytes, b 2 + long in three */
			r = b & 2 ? *p++ : 0;
			b = (b & 1) | (r << 16 | (u32)p[0] << 8 | p[1]) << 1;
			p += 2;
		}
		k += b >> 1;
		r = w[k] & 0x0FFE;
		if (CUS_PLAIN(r) && CUS_PLAIN(r + ((b & 1) << 1))) { w[k] = (u16)(w[k] - 0x1000); n++; }
	}
	return n;
}

/* The checksum longword ($FFFFE8, ks_checksum below) after one long of the image changed from o to v: the sum of the
 * other longs, ~slot, takes o out and v in (one's complement: end-around carry, -o = ~o). */
static u32 eac(u32 a, u32 b) { u32 t = a + b; return t + (t < a); }
static void ks_sum_fix(u32 o, u32 v)
{
	volatile u32 *slot = (volatile u32 *)0x00FFFFE8;
	*slot = ~eac(eac(~*slot, ~o), v);
}

/* Kickstart's writes to the custom page that the alias rewrite leaves on the trap, as Line-A sites
 * (ks_data ks_al, from kssites.py at image time; vbr.c al_word, cart.S aline_hook): "move.w/move.l
 * Dn/An/#imm/d16(As),$00DFFxxx" to a register with side effects (INTREQ, INTENA but DISABLE and ENABLE, DMACON, BLTSIZE,
 * BLTSIZH, ADKCON, SERDAT, SERPER, DSKLEN, COLOR00), and "...,d16(An)" with An the custom base (graphics.library's
 * blitter code) or loaded from a structure (graphics.library's display and sprite setup,
 * a blitter loop whose A4 a call may leave unset): the handler takes the address at each write and completes one
 * elsewhere too. They have no entry in the site set: aline_hook takes an A-line word in the image as a site (Kickstart
 * holds none of its own), so the set stays for programs. make 1 (vecs_init, at every start once the handler, its slot
 * on VBR 0 and the trap are in place, before the VIA1 tick; supervisor mode, super_fn): each opcode word becomes its
 * A-line word, both caches pushed. make 0 (vecs_early, at every start): the original words back where a start before
 * left A-line words (ColdReboot, CrashReset, a jump to ColdStart): exec runs on VBR 0 with its own Line-A handler until
 * vecs_init. Only in the image the sites were found in: the original words, read back through vbr.c al_orig where an
 * A-line word stands, hash to ks_data.al_sum. The checksum longword follows each changed long. Returns the words changed,
 * ~0 for another image. */
static COLD u32 ks_aline(u32 make)
{
	const u8 *p, *t = ks_data.tab + ks_data.al_off;
	u32 i, k, a, d, h = 0, v, n = 0, m = ks_data.al_n;
	volatile u16 *w;
	for (k = 0; k < 2; k++) {
		if (k && h != ks_data.al_sum) return ~0u;
		for (p = t, a = MM_KS, i = 0; i < m; i++) {
			if (!(d = *p++)) { d = (u32)p[0] << 16 | (u32)p[1] << 8 | p[2]; p += 3; }
			a += d * 2;
			w = (volatile u16 *)a;
			d = (*w & 0xF800) == 0xA000 ? al_orig(*w) : *w;       /* the original word */
			if (!k) { h = h * 31 + d; continue; }
			if (make) d = al_word((u16)d);
			if (!d || *w == d) continue;
			v = *(volatile u32 *)(a & ~3u);
			*w = (u16)d;
			ks_sum_fix(v, *(volatile u32 *)(a & ~3u));
			n++;
		}
	}
	if (make) __asm__ volatile("nop\n\tcpusha %%bc\n\tnop" ::: "memory");
	return n;
}

/* exec's coldstart check ($F800DA, tested at $F801A6 in 40.063 and 40.068 A1200, $F80180 in A4000): the end-around-carry sum of the 512K Kickstart
 * must be $FFFFFFFF, or exec shows the red screen and resets. The cold boot passes it with the image
 * the loader copied; the patches above then change that image in RAM, so every warm reboot
 * (ColdReboot, Ctrl-Amiga-Amiga, an Alert dead end) failed it and reset again: a reboot loop. Refit
 * the checksum longword at $FFFFE8 after patching. */
static void ks_checksum(void)
{
	volatile u32 *ks = (volatile u32 *)0x00F80000, *slot = (volatile u32 *)0x00FFFFE8;
	u32 s = 0, i;
	*slot = 0;
	for (i = 0; i < 0x80000 / 4; i++) { u32 t = s + ks[i]; s = t + (t < s); }
	*slot = ~s;
}

/* The first place in [lo, hi) that holds the len words of pat, its first n words pat's or rep's (rep: put there by a
 * start before, a ColdReboot); with put, rep's n words are put there. Address, 0 = none. */
static COLD u32 ks_find(u32 lo, u32 hi, const u16 *pat, u32 len, const u16 *rep, u32 n, int put)
{
	volatile u16 *p;
	u32 i;
	for (p = (volatile u16 *)lo; p < (volatile u16 *)hi; p++) {
		for (i = 0; i < len && (p[i] == pat[i] || (i < n && p[i] == rep[i])); i++) ;
		if (i == len) {
			if (put) for (i = 0; i < n; i++) p[i] = rep[i];
			return (u32)p;
		}
	}
	return 0;
}

#define KS_END 0x00FFFFE8             /* the Kickstart's end for a search: its checksum longword */

/* The patches of exec's cold start and reset code (patch_goaway, patch_extmem, patch_locmem, patch_ttregs; DISABLE and
 * ENABLE: patch_intena) take the range [lo, hi) that holds the exec: the Kickstart, or a module kept in RAM (kept_exec). */

/* exec's ColdReboot and CrashReset end in GoAway (exceptions.asm, MagicResetCode: "lea $1000000,a0; suba.l -$14(a0),a0;
 * movea.l 4(a0),a0; subq.l #2,a0; reset; jmp (a0)"): RESET, then a jump
 * to ColdStart, at the interrupt level of the caller. RESET does not quiet the Mac's interrupt sources
 * (qemu: the VIAs keep running), so the cartridge's VIA1 tick went on interrupting exec's ColdStart
 * (its 1 KB TEMP_SUP_STACK at $400, the MMU still on) up to the early hook. GoAway becomes a JMP to
 * cart.S goaway: IPL 7, as the loader enters a cold boot, the data cache pushed and off (copyback
 * RAM), then RESET and the jump to the ColdStart address from the Kickstart header ($F80004). Found by its last four words;
 * the longword at +8 (the end of the SUBA, the start of the MOVEA) is run no more: KEPT_FIT.
 * Its address (CNOP 0,4), + 1 when it was unpatched; 0 = none. */
#define KEPT_FIT 8
u32 cold_pc;                            /* the ROM's ColdStart (cart.S goaway): its header names goaway (vecs_early) */
extern void goaway(void);
static COLD u32 patch_goaway(u32 lo, u32 hi)
{
	static const u16 pat[4] = { 0x0004, 0x5588, 0x4E70, 0x4ED0 };
	u32 p = ks_find(lo, hi, pat, 4, pat, 0, 0), w;
	if (!p) return 0;
	p -= 12;
	w = *(volatile u32 *)p;
	if (w >> 16 == 0x4EF9) return p;
	if (w != 0x41F90100) return 0;
	*(volatile u16 *)p = 0x4EF9; *(volatile u32 *)(p + 2) = (u32)goaway;   /* jmp goaway.l */
	return p + 1;
}

/* Boot setting fast RAM limit (HWINFO[18]; 0 = Chip Only). Exec's cold start sizes the A500-style
 * "$C00000" memory itself (coldstart.asm sizeExtMem, $C00000-$DC0000 in 256 KB blocks:
 * romconstants.i EXT_MEM_LOWER/UPPER, EXT_MEM_BLOCK) before any module runs, and on the Mac that range
 * is RAM, so it found all 1792 KB there whatever the setting. The call becomes "lea the end,a4": $C00000 + the limit in
 * whole 256 KB blocks (at most $DC0000), what sizeExtMem found there; with no whole block (Chip Only) "suba.l a4,a4"
 * (A4 = 0: MaxExtMem 0, cs_NoExtMem). sizeExtMem itself looks for the custom chips' mirror with writes of INTENA at
 * $F09A from each block's end: at every ColdReboot it left $7FFF at $DBF09A, inside the modules a program had put on
 * KickMemPtr there (OS 3.9's "AmigaOS ROM Update", filesystem 45.9; SetPatch 44.38 sums them: Alert $01000003). The
 * limit counts that memory first (add_fast_ram). Same length, so the patch is found again at a ColdReboot; checksum
 * refit by ks_checksum. The call is a BSR.S (Kickstart) or a BSR.W (exec.library 45.20). 1 = done.
 * The AROS ROM ([AROS] arch/m68k-amiga/boot/rom_init.S; $F801C2 in the build of 2026-12-10) tests from $C00000 to a bound in A1,
 * $D80000 or $DC0000, and stops at the first block that keeps nothing or is the first one's mirror. Where the layout has no RAM there (8 MB)
 * the boot tables have the zero page, writable, which keeps what is written: 256 KB were found, ExecBase went into them, double fault.
 * Both bounds become the end; at $C00000 itself nothing is tested or written. */
#define EXT_LO    0x00C00000
#define EXT_HI    0x00DC0000
#define EXT_BLOCK 0x00040000
static COLD int patch_extmem(u32 lo, u32 limit)
{
	/* lea $C00000,a0; lea $DC0000,a1; bsr sizeExtMem; move.l a4,MaxExtMem(a6). Patched: lea the end,a4; nop, or
	 * suba.l a4,a4 for the call */
	static const u16 pat[4] = { 0x41F9, 0x00C0, 0x0000, 0x43F9 }, rep[4] = { 0x41F9, 0x00C0, 0x0000, 0x49F9 };
	/* movea.l #$C00000,a0; movea.l #$D80000,a1; btst #16,d6; bne.s over movea.l #$DC0000,a1 */
	static const u16 ar[4] = { 0x207C, 0x00C0, 0x0000, 0x227C };
	u32 blocks = limit / EXT_BLOCK;
	volatile u16 *p = (volatile u16 *)ks_find(lo, lo + 0x800, pat, 4, rep, 4, 0);
	if (blocks > (EXT_HI - EXT_LO) / EXT_BLOCK) blocks = (EXT_HI - EXT_LO) / EXT_BLOCK;
	if (!p && (p = (volatile u16 *)ks_find(lo, lo + 0x800, ar, 4, ar, 0, 0)) != 0 && p[8] == 0x6606 && p[9] == 0x227C) {
		p[10] = (u16)((EXT_LO + blocks * EXT_BLOCK) >> 16);
		p[4] = p[10] < 0x00D8 ? p[10] : 0x00D8;
		return 1;
	}
	if (!p || (p[7] != 0x2D4C && p[8] != 0x2D4C)) return 0;
	if (blocks) { p[3] = 0x49F9; p[4] = (u16)((EXT_LO + blocks * EXT_BLOCK) >> 16); }
	p[6] = blocks ? 0x4E71 : 0x99CC;
	if (p[7] != 0x2D4C) p[7] = 0x4E71;
	return 1;
}

/* Kickstart 40.068 A1200 (and the CD32 ROM): diag init (expansion.library, after the autoconfig pass,
 * A1200 $F8395E) probes 32-bit RAM at $08000000 with no AttnFlags or board test before it: suba.l a2,a2;
 * movea.l #$08000000,a0; it inverts that longword (not.l (a0)), returns to the mirror path (bne.s to the
 * board list walk at +$66) when location 0 changed, else sizes RAM up in 1 MB steps and gives it to
 * AddMemList. On the Mac that address is the cartridge's or
 * nothing's, never RAM for exec: the first word becomes bra.s to where the mirror path goes, so nothing is
 * read or written there and no memory is added. Same words but the first, so the patch is found again at a
 * ColdReboot; checksum refit by ks_checksum. 40.063 has no such probe. Address of the probe, 0 = none. */
static u32 patch_ramprobe(void)
{
	static const u16 pat[10] = { 0x95CA, 0x207C, 0x0800, 0x0000, 0x2412, 0x4690, 0x2212, 0x2482, 0xB282, 0x6652 };
	static const u16 rep[1] = { 0x6064 };                    /* bra.s +$66: the mirror path's target */
	return ks_find(0x00F80000, 0x00FFFFE8, pat, 10, rep, 1, 1);
}

/* Kickstart 40.068 A4000, built with A3000_ROMS (3.1 source: exec/coldstart.asm 594-688, expansion/config.asm 117-119,
 * 234-239, 330-484): three places
 * that reach for A3000/A4000 hardware or a 68020/68030 frame, each found by its words and made to do nothing; the
 * patched words are taken as found, so a ColdReboot finds them again; checksum refit by ks_checksum. The other ROMs
 * hold none of them. a[0..2]: the addresses, 0 = not found.
 * 0 exec's move.l #$F80820,$8 (A4000 $F8064E): that bus error handler reads +$0A and clears +$2C of the frame, which in
 *   the 68040's access error frame (format $7, UM 8.4.6) are the low word of the address and write-back data, so
 *   vector 2 keeps the handler exec put there just before (as 063 and the A1200 have it), which the cartridge's
 *   access fault handler passes on to (cart.S acc_orig). The first word becomes bra.s over it.
 * 1 expansion.library's ConfigChain($FF000000) ($FC9F44): Zorro III configuration space first, then Zorro II at
 *   $E80000 (config.asm ConfigChain); on the Mac $FF000000 is not mapped, and the read there faulted again and again.
 *   The address becomes $E80000, as 063 and the A1200 call it: Zorro II only.
 * 2 diag init's RAM sizing ($FC9FAA): down and up from $08000000 in 1 MB steps, AddMemList of what answers, a test of
 *   $07F80000 against $F80000 and move.b #$80,$DE0000 (bus timeout mode); on the Mac nothing is there (the read at
 *   $07F00004 faulted again and again, 64 and 128 MB) or the cartridge's fast RAM, which exec has already. The first
 *   two words become bra.w past that move (its words checked), where the code goes on as with no memory found.
 * Left as they are: exec's cold start after the early hook ($F80146-$F8017B) writes 0 to $DE0000 and $DE0001, reads
 *   $DE0002 and clears its bit 7, all in the zero page the boot tables map there (memmap.h: it reads 0, so $0 and $4
 *   are not cleared), and its movec #9,cacr is followed by TypeOfCPU's own CACR setting (coldstart.asm 845,
 *   exceptions.asm 507-549) and then cart.S mmu_on's. */
static void patch_a4000(u32 *a)
{
	static const u16 be[4] = { 0x21FC, 0x00F8, 0x0820, 0x0008 };
	static const u16 cc[5] = { 0x41F9, 0xFF00, 0x0000, 0x4EAE, 0xFFBE };   /* lea $FF000000,a0; jsr -66(a6) */
	static const u16 rp[10] = { 0x207C, 0x0800, 0x0000, 0x2008, 0x243C, 0x0010, 0x0000, 0x95CA, 0x2612, 0x91C2 };
	static const u16 rep[6] = { 0x6006, 0x41F9, 0x00E8, 0x0000, 0x6000, 0x0080 };   /* bra.s +8; lea $E80000,a0; bra.w +$82 */
	static const u16 de[4] = { 0x13FC, 0x0080, 0x00DE, 0x0000 };     /* move.b #$80,$DE0000, the last before +$82 */
	volatile u16 *p;
	u32 i;
	a[0] = ks_find(0x00F80000, 0x00F80800, be, 4, rep, 1, 1);
	a[2] = ks_find(0x00F80000, 0x00FFFFE8, rp, 10, rep + 4, 2, 0);
	if ((p = (volatile u16 *)a[2]) != 0) {
		for (i = 0; i < 4 && p[0x3D + i] == de[i]; i++) ;
		if (i < 4) a[2] = 0;
		else { p[0] = rep[4]; p[1] = rep[5]; }
	}
	/* patched, the words are 063's and the A1200's own ConfigChain($E80000): taken as found only in an image where 0 or
	 * 2 was found (the A4000's) */
	if ((p = (volatile u16 *)(a[1] = ks_find(0x00F80000, 0x00FFFFE8, cc, 5, rep + 1, a[0] || a[2] ? 3 : 0, 0))) != 0) {
		p[1] = rep[2]; p[2] = rep[3];
	}
}

/* ECS super-hires colours under Kickstart 40.068's graphics.library. DefaultPokeColors (the 3.1 source,
 * graphics/a/newcolorstuff.asm 728-797; SetRGB4, LoadRGB4, SetRGB32 and MakeVPort's colours reach it through
 * _pokecolors) loads the colour registers of a super-hires ViewPort in ECS Denise's encoding when Lisa is absent:
 * "btst #5,d5" (SUPERHIRES), "beq.s", "btst #4,d4" (GFXB_AA_MLISA of gb_ChipRevBits0), "bne.s", then 64 bytes of its
 * stack frame (lea 8(a7),a1) filled by _scramble_colors from pens 0-3 (move.l a6,a0; bsr.w) and 16-19 (lea 32(a6),a0;
 * bsr.w), from which the copper lists' colour moves are loaded; the renderer decodes the encoding (ecs_shres_line).
 * 40.063, the general build, has the routine (bsr.w at $F89816 to $F89F7A, its loop at $F89F82). 40.068's AA build
 * (graphics/lmkfile 91, graphics_aa.ld: newcolorstuff.aa, AA_ONLY; newcolorstuff.asm 1853-1898) keeps the calls but
 * the routine is a bare rts (A1200: bsr.w at $F85870 to $F85EDE, rts; A4000: $FA4DC8 to $FA5436), so on ECS the lists got 32 words of an
 * uninitialised stack area instead of the pens. Found by the calls' words and the first word of their target: in the AA
 * build "move.l a6,a0" and the two calls (7 words) become "jsr shr_scramble.l" (cart.S: the same 32 registers as
 * _scramble_colors) and 4 NOPs. MakeVPort (graphics/c/buildvp.c 1352-1353), which writes the colours into the list it
 * makes, calls the routine twice itself with "jsr" to its address (40.063 $F92648, $F92656; A1200 $F91D5C, $F91D6A;
 * A4000 $FB12B4, $FB12C2), behind DefaultPokeColors in every ROM: those go to shr_half, the routine for 16 registers.
 * 40.063 stays as it is. The first jsr is found again at a ColdReboot, with all of them in place; checksum refit by
 * ks_checksum. Returns 1 when the calls go to the cartridge. */
extern void shr_scramble(void), shr_half(void);
static COLD int patch_shrpoke(void)
{
	static const u16 pat[9] = { 0x0805, 0x0005, 0x6722, 0x0804, 0x0004, 0x661C, 0x2F09, 0x43EF, 0x0008 };
	volatile u16 *p;
	u32 t;
	int i;
	for (p = (volatile u16 *)0x00F80000; p < (volatile u16 *)0x00FFFFE8; p++) {
		for (i = 0; i < 9 && p[i] == pat[i]; i++) ;
		if (i < 9) continue;
		if (p[9] == 0x4EB9) return 1;                                    /* after a ColdReboot */
		t = (u32)(p + 11) + (u32)(s32)(s16)p[11];                        /* _scramble_colors */
		if (p[9] != 0x204E || p[10] != 0x6100 || p[12] != 0x41EE || p[13] != 0x0020 || p[14] != 0x6100
		    || *(volatile u16 *)t != 0x4E75) return 0;
		p[9] = 0x4EB9; *(volatile u32 *)(p + 10) = (u32)shr_scramble;    /* jsr shr_scramble.l */
		for (i = 12; i < 16; i++) p[i] = 0x4E71;
		for (; p < (volatile u16 *)0x00FFFFE8; p++)                      /* MakeVPort's jsr t.l, twice */
			if (*p == 0x4EB9 && *(volatile u32 *)(p + 1) == t) *(volatile u32 *)(p + 1) = (u32)shr_half;
		return 1;
	}
	return 0;
}

/* ---- hooks ---- */
/* Mac-native replacements for Kickstart modules (cart/devices/): disable the ROM module of the same
 * name in the RAM copy of Kickstart before exec scans for RomTags. Weak: absent until implemented. */
extern void romdev_patch(u32 *pages) __attribute__((weak));

/* ColdReboot: the cartridge rebuilds its writable state on every exec cold start. The first start
 * of a Mac boot keeps a copy of its initial .data (link.ld cart_data..cart_data_end, including
 * cart.S .cartbss) at cart_copy and marks HWINFO[63]; a later start (a ColdReboot) copies it back
 * and clears .bss, so the cartridge starts as it did on the first boot; every start clears .hibss. Runs before
 * anything writes a cartridge variable. */
#define DATA_COPY_MAGIC 0x41435044   /* 'ACPD' */
#define DATA_COPY_KICK  0x4143504B   /* 'ACPK' (kickfile/kickfile.c): the copy is there, and the Kickstart in RAM is another
                                      * one, as the loader puts it there: this start counts as the first (cart_restart 0) */
extern u32 cart_data[], cart_data_end[], cart_bss_end[], cart_copy[], hibss[], hibss_end[];
static int cart_restart;              /* this start is a ColdReboot of the same Mac boot */
static void cart_state(void)
{
	volatile u32 *d = cart_data, *c = cart_copy, *p;
	u32 i, n = (u32)(cart_data_end - cart_data);
	u8 ml, mr;
	for (p = hibss; p < hibss_end; p++) *p = 0;      /* .hibss (vecs.h HIBSS): not in the image */
	u32 m = HWINFO[63];
	HWINFO[63] = DATA_COPY_MAGIC;
	if (m != DATA_COPY_MAGIC && m != DATA_COPY_KICK) {
		for (i = 0; i < n; i++) c[i] = d[i];
		return;
	}
	/* The mouse buttons are physical state, not cartridge state: an ADB mouse reports a button only
	 * when it changes, so one held through the reboot is never reported again. Keep what the last
	 * reports said (a real Amiga reads the button lines live at every reset: bootmenu's check of
	 * PRA bit 6 then sees it held and opens the Early Startup Control again). */
	ml = mouse_left; mr = mouse_right;
	for (i = 0; i < n; i++) d[i] = c[i];
	for (p = cart_data_end; p < cart_bss_end; p++) *p = 0;
	mouse_left = ml; mouse_right = mr;
	cart_restart = m == DATA_COPY_MAGIC;
}

/* qemu -kernel bench, first start: qemu loaded the block at $F00000 and runs with the MMU off. The
 * bootinfo goes into the handoff page (its RAM at $1000000 becomes fast RAM), the layout keeps the
 * block where it is (memmap.h MMP_FIXED), and the boot tables at $F53000 map it at its own address.
 * Chip RAM: 2 MB, or the size of "chipram=<MB>" in the command line (bi_arg; 1, 2, 4 or 8, memmap.h
 * mm_chip_bytes), the bench's counterpart of the boot settings' chip RAM size. Picasso96 Memory:
 * "p96mem=<MB>" (1, 2, 4 or 8: the board memory in system RAM, that size and the video RAM's share, as the Memory
 * Options setting "+ n MB" on a Mac; the share as Mac.card's board memory without it, p96/card.c find_card: the frame
 * buffer up to the next 512 KB). */
static COLD void kernel_layout(void)
{
	struct mm_par par;
	struct mm_tab t;
	u32 c[16], i, chip = 0x00200000u, p96 = 0, row = 0, h = 0;
	int n = 0;
	const u8 *p = (const u8 *)MM_BOOTINFO, *a;
	for (i = 0; i < 128; i++) {                     /* through a register: chkautoinc.py, memmap.h mm_slot */
		u32 v = ((volatile u32 *)0x01000000)[i];
		__asm__ volatile("" : "+d"(v));
		((volatile u32 *)MM_BOOTINFO)[i] = v;
	}
	for (i = 0; i < 64 && p < (const u8 *)MM_BOOTINFO + 512; i++) {
		u16 tag = (u16)((p[0] << 8) | p[1]), size = (u16)((p[2] << 8) | p[3]);
		if (tag == 0 || size < 4) break;
		if (tag == 0x0005 && n < 8) { c[2 * n] = be32(p + 4); c[2 * n + 1] = be32(p + 8); n++; }   /* BI_MEMCHUNK */
		if (tag == 0x0007 && (a = bi_arg(p, "chipram=")) != 0 && a[1] < '0') {
			chip = (u32)(a[0] - '0') << 20;
			if (!mm_chip_code(chip)) chip = 0x00200000u;
		}
		if (tag == 0x0007 && (a = bi_arg(p, "p96mem=")) != 0 && a[1] < '0' && (a[0] == '1' || a[0] == '2' || a[0] == '4' || a[0] == '8'))
			p96 = (u32)(a[0] - '0') << 20;
		if (tag == 0x8003) row = be32(p + 4);                                       /* frame buffer row bytes */
		if (tag == 0x8004) h = be32(p + 4) >> 16;                                   /* its height */
		p += size;
	}
	if (p96) p96 += (row * h + 0x7FFFFu) & ~0x7FFFFu;
	par.chip = chip; par.place = MMP_FIXED; par.arg = MM_BLOCK; par.rlo = 0; par.rhi = 0xFFFFFFFFu;
	par.fb_lo = par.fb_hi = 0; par.p96 = p96; par.romx = 0;
	i = (u32)mm_layout(MREC, c, n, &par);
	if (i && chip != 0x00200000u) {
		puts_("[vecs] chip RAM size does not fit this RAM: 2 MB\n");
		par.chip = 0x00200000u;
		i = (u32)mm_layout(MREC, c, n, &par);
	}
	if (i) { puts_("[vecs] no memory layout for this RAM\n"); return; }
	for (i = MM_CUSTOM_CELLS; i < MM_BOOT_TAB; i += 4) *(volatile u32 *)i = 0;
	MREC->boot_root = MM_BOOT_TAB;
	mm_tab_init(&t, MM_BOOT_TAB, MM_BOOT_TAB, MM_FULL_TAB - MM_BOOT_TAB);
	if (mm_build(&t, MREC, 0, 0, MM_CB)) { MREC->magic = 0; puts_("[vecs] boot tables do not fit\n"); return; }
	mmu_boot(MM_BOOT_TAB);
}

/* the full tables, for chip.c: memmap.h's mm_build is in the cartridge once */
COLD int mm_full(struct mm_tab *t, const struct mm_rec *r, u32 *mapped, u32 ram) { return mm_build(t, r, 1, mapped, ram); }
/* The boot tables of layout r built and switched to: first in the full tables' area, which nothing uses before
 * resident init, then in their own: the tables in use are never written. 1: no room (the tables in use stay). */
static COLD int boot_tables(struct mm_rec *r)
{
	struct mm_tab t;
	u32 k, at, root = 0;
	for (k = 0; k < 2; k++) {
		at = k ? MM_BOOT_TAB : MM_FULL_TAB;
		root = MM_BPHYS(r, at);
		mm_tab_init(&t, at, root, k ? MM_FULL_TAB - MM_BOOT_TAB : MM_TAB_END - MM_FULL_TAB);
		if (mm_build(&t, r, 0, 0, MM_CB) && !k) return 1;
		mmu_boot(root);
	}
	r->boot_root = root;
	return 0;
}

/* Pages of the block given to fast RAM at the first start of a Mac boot (memmap.h mm_give, give[]): the cartridge's idle
 * pages (idle_pages), the Kickstart pages of the modules romdev.c switches off (romdev_patch's pages) and the boot tables, lent when exec's GoAway, the end of
 * ColdReboot and of CrashReset (a dead-end Alert()), is cart.S goaway (patch_goaway; not the AROS ROM), which builds
 * them again first (boot_rebuild). The layout record takes them, from which resident init builds the full tables and
 * fast RAM (add_fast_ram) and a relayout its boot tables; the boot tables are built again from it at once, with the
 * zero page at the Kickstart pages, so that a ColdReboot, which goes back to them, reads zeros there and not the fast
 * RAM. The record keeps them across a ColdReboot. Kickstart's checksum (ks_checksum) and exec's sum at a ColdReboot
 * read those zeros: the zero page is clear then (stage 2 clears the block, mmu_enable the page, which the full tables
 * keep read only up to the reset; exec's writes to a page with nothing behind it come after the sum and after this
 * hook). */
static const char give_noroom[] = "[vecs] no extent left: pages kept";
/* The cartridge's idle pages, given beside them: the whole pages from the end of vbr_tab's page up to .hibss ($F4D000),
 * which hold nothing (cart/link.ld: below them the image, the data copy, the RAM log ring (none in a RELEASE=1 build),
 * the crash record and the pages of $BFF000 and vbr_tab, which keep their places). Taken from the link.ld symbols, so
 * the count follows the cartridge's size; the link-time room (cart_room, make layouttest's floor) stays the
 * cartridge's, given back at run time only. Under the AROS ROM too: nothing in them at a ColdReboot either. */
static COLD void idle_pages(u32 *pages)
{
	u32 i = ((u32)vbr_tab + 0x1000 - MM_BLOCK) >> 12, e = ((u32)hibss - MM_BLOCK) >> 12;
	for (; i < e; i++) pages[i >> 5] |= 1u << (i & 31);
}
static COLD void give_pages(const u32 *pages)
{
	struct mm_rec *r = MREC;
	u32 i, n;
	for (i = 0; i < 8; i++) r->give[i] = pages[i];
	if (!(n = mm_give(r))) return;
	if (n == MM_GIVEFULL) {
		for (i = 0; i < 8; i++) r->give[i] = 0;
		puts_(give_noroom); puts_("\n");
		return;
	}
	boot_tables(r);          /* fits: stage 2 built this layout's boot tables but for these pages, in the smaller area */
	logf_("[vecs] pages given to fast RAM: \017\n", n);
}

/* cart.S goaway (ColdReboot, CrashReset): IPL 7, the data cache pushed and off, on istack (the stack of the caller may
 * lie in the lent pages). The boot tables lent to fast RAM (memmap.h mm_give, MMX_LENT) built again in their pages,
 * through the full tables (their root loaded: a program may have put tables of its own in, which map goaway's code but
 * need not map the lent pages); the record's root (boot_root) is theirs. The tables in use are never written.
 * lent_w: their fast RAM address, set by add_fast_ram once the full tables map them (0 before: the boot tables are as
 * built). A floppy image kept across the ColdReboot never lies there: it (901,120 bytes) does not fit in their 16 KB. */
static u32 lent_w;
COLD void boot_rebuild(void)
{
	struct mm_rec *r = MREC;
	struct mm_tab t;
	if (!lent_w) return;
	__asm__ volatile("movec %0, %%srp\n\tpflusha\n\tnop" :: "d"(MM_BPHYS(r, MM_FULL_TAB)) : "memory");
	mm_tab_init(&t, lent_w, MM_BPHYS(r, MM_BOOT_TAB), MM_FULL_TAB - MM_BOOT_TAB);
	mm_build(&t, r, 0, 0, MM_CB);    /* fits: this layout's boot tables were built there before */
}

/* A ColdReboot after the chip RAM size or the Picasso96 memory changed (Memory Options, HWINFO[17]
 * bits 29-31, HWX[7] bits 0-2): the same
 * RAM laid out again around the block where it is (memmap.h MMP_FIXED), the pages given to fast RAM
 * given again. The new boot tables are
 * first built in the full tables' area, which nothing uses before resident init, and switched to;
 * then in their own area, and switched to again: the tables in use are never written. Fast RAM moves,
 * so floppy images kept across the ColdReboot are not kept (they come back from their SCSI disks). */
/* the RAM layout's word of HWX (memmap.h MM_HWX7; 0 without HWX: the -kernel bench) */
static u32 hwx7(void) { return *MM_HWX_MAGIC == 0x414F5358 ? *MM_HWX7 : 0; }
#define relaid (*(struct mm_rec *)crash_sec)       /* crash.c's sector buffers: a crash here is one before exec runs */
_Static_assert(sizeof(struct mm_rec) <= 1024, "crash_sec");
static COLD void relayout(u32 chip, u32 p96)
{
	struct mm_rec *r = MREC;
	struct mm_par par;
	u32 i;
	if (p96) p96 += HWINFO[1] >= 4 && HWINFO[43] > HWINFO[3] ? HWINFO[43] - HWINFO[3] : MM_BLOCK_SIZE;   /* with the video RAM's share */
	if (chip == r->chip && p96 == r->p96) return;
	par.chip = chip; par.p96 = p96; par.place = MMP_FIXED; par.arg = r->block; par.rlo = r->rlo; par.rhi = r->rhi;
	par.fb_lo = r->fb_lo; par.fb_hi = r->fb_hi; par.romx = (r->flags & MMF_ROMX) != 0;
	if (mm_layout(&relaid, r->ck, (int)r->nck, &par)) { puts_("[vecs] chip RAM size does not fit this RAM: layout kept\n"); return; }
	for (i = 0; i < 8; i++) relaid.give[i] = r->give[i];        /* the pages given to fast RAM stay given */
	if (mm_give(&relaid) == MM_GIVEFULL) { puts_(give_noroom); puts_(": layout kept\n"); return; }
	if (boot_tables(&relaid)) return;
	for (i = 0; i < sizeof relaid / 4; i++) {        /* through a register: chkautoinc.py */
		u32 v = ((u32 *)&relaid)[i];
		__asm__ volatile("" : "+d"(v));
		((volatile u32 *)r)[i] = v;
	}
	*(volatile u32 *)0x00F7F400 = 0;                 /* floppy/drive.c FDINFO: no kept images */
	if (!r->p96 && *MM_HWX_MAGIC == 0x414F5358) *MM_HWX7 &= ~MM_X7_P96;   /* no Picasso96 memory laid out: the setting with it */
	logf_("[vecs] chip RAM \017 KB, Picasso96 memory \017 KB: memory laid out again\n", chip >> 10, relaid.p96 >> 10);
}

/* exec's cold start sizes chip RAM up to LOC_MEM_UPPER, 2 MB (coldstart.asm 862-879: a 16 KB step,
 * "cmp.l #LOC_MEM_UPPER,a3"); above 2 MB the bound becomes the layout's chip RAM size. Below 2 MB the
 * mirror ends the sizing (memmap.h). The AROS ROM tests chip RAM from 0 to 2 MB in 256 KB steps after
 * it has called the cartridge at $F00000 (arch/m68k-amiga/boot/rom_init.S: "move.l #0x00200000,%a1",
 * "move.l #0x00040000,%d0", "jsr __MemoryTest"; at $F801F8 in the AROS ROM): the same bound.
 * Found again patched at a ColdReboot. */
static COLD int patch_locmem(u32 lo, u32 chip)
{
	static const u16 ks[3] = { 0x47EB, 0x4000, 0xB7FC }, ar[4] = { 0x0000, 0x203C, 0x0004, 0x0000 };
	u32 p = ks_find(lo, lo + 0x2000, ks, 3, ks, 0, 0);
	if (p) p += 6;
	else for (p = lo; ; p += 4) {        /* AROS sizes $C00000 with the same words before (its bound 00DC) */
		if (!(p = ks_find(p, lo + 0x2000, ar, 4, ar, 0, 0))) return 0;
		p -= 2;
		if (*(volatile u16 *)(p - 2) == 0x227C && *(volatile u16 *)p - 0x20u <= 0x60) break;
	}
	*(volatile u16 *)p = (u16)((chip > 0x00200000u ? chip : 0x00200000u) >> 16);
	return 1;
}

/* exec's TypeOfCPU sets DTT0 = $0000C040, DTT1 = ITT0 = ITT1 = $00FFC000 on a 68040 ("effectively
 * turns off the MMU": exceptions.asm 518-530), which would leave the block at $F00000 and every
 * other mapping of memmap.h behind: the four MOVECs become NOPs, so the TT registers stay as the
 * boot tables set them. Runs before TypeOfCPU (the cartridge hook precedes it in ColdStart,
 * coldstart.asm 437 and 845). The words are found again patched at a ColdReboot. Their address, 0 = none. */
static COLD u32 patch_ttregs(u32 lo, u32 hi)
{
	static const u16 pat[14] = { 0x223C, 0x0000, 0xC040, 0x4E7B, 0x1006, 0x223C, 0x00FF, 0xC000,
	                             0x4E7B, 0x1007, 0x4E7B, 0x1004, 0x4E7B, 0x1005 };
	static const u16 rep[14] = { 0x223C, 0x0000, 0xC040, 0x4E71, 0x4E71, 0x223C, 0x00FF, 0xC000,
	                             0x4E71, 0x4E71, 0x4E71, 0x4E71, 0x4E71, 0x4E71 };
	return ks_find(lo, hi - 28, pat, 14, rep, 14, 1);
}

/* An exec.library kept in RAM. A program can put modules on ExecBase's KickMemPtr list, which exec keeps across a
 * ColdReboot (SetPatch with DEVS:"AmigaOS ROM Update"), and an exec among them starts through ColdCapture: Kickstart's
 * exec calls the cartridge's early hook, then ColdCapture, and that one jumps into the kept exec's own cold start,
 * behind its call of $F00000 (exec.library 45.20). So the early hook gives it what Kickstart's exec gets: the TT registers stay, GoAway to the cartridge, the $C00000 and chip RAM sizes of the layout,
 * DISABLE and ENABLE to the stubs. An exec is known by TypeOfCPU's words (patch_ttregs), not by a name or a version;
 * one patched at a start before is found again. SetPatch sums the longwords of the modules (Alert $01000003 when one
 * changed): the difference goes into the longword behind GoAway's JMP (KEPT_FIT); m68k.c exec_reads does the same.
 * ExecBase is taken as exec takes it (ChkBase, startexec.asm: even, its complement at +38), and every address must
 * lie in the layout's RAM: after a crash or a new layout the list may be anything. */
struct kept_exec kept_x;
u32 kept_sum(void)
{
	u32 a, s = 0;
	for (a = kept_x.lo; a < kept_x.hi; a += 4) s += *(volatile u32 *)a;
	return s;
}
void kept_fit(u32 s) { if (kept_x.fit) *(volatile u32 *)kept_x.fit += s - kept_sum(); }
static COLD int early_ram(u32 a)            /* a longword at a in the layout's RAM; the boot tables map it */
{
	u32 i;
	for (i = 0; i < MREC->n; i++) if (!(a & 1) && a < MM_LOW16 && a - MREC->x[i].log < MREC->x[i].len - 3) return 1;
	return 0;
}
static COLD void kept_exec(u32 lim)
{
	u32 eb = *(volatile u32 *)4, m, k, i = 0, s;
	/* a program wrote over it: exec looks at (4)+38, and the boot tables have no memory from 16 MB on, where an Amiga reads
	 * anything: the access fault starts exec anew, without end */
	if (!early_ram(eb)) { *(volatile u32 *)4 = 0; return; }
	if (*(volatile u32 *)(eb + 38) != ~eb) return;
	for (m = *(volatile u32 *)(eb + 546); m && early_ram(m) && ++i < 256; m = *(volatile u32 *)m)      /* struct MemList */
		for (k = 0; k < *(volatile u16 *)(m + 14) && early_ram(m + 20 + 8 * k); k++) {
			kept_x.lo = *(volatile u32 *)(m + 16 + 8 * k);
			kept_x.hi = kept_x.lo + (*(volatile u32 *)(m + 20 + 8 * k) & ~3u);
			if (kept_x.hi - kept_x.lo - 0x800 > 0x20000 || !early_ram(kept_x.lo) || !early_ram(kept_x.hi - 4)) continue;
			s = kept_sum();
			if (!patch_ttregs(kept_x.lo, kept_x.hi)) continue;
			patch_locmem(kept_x.lo, MREC->chip);
			patch_extmem(kept_x.lo, lim);
			logf_("[vecs] exec kept in RAM at $\010: patched as Kickstart's, DISABLE/ENABLE to stubs: \002", kept_x.lo, (u32)patch_intena(kept_x.lo, kept_x.hi));
			if ((kept_x.fit = patch_goaway(kept_x.lo, kept_x.hi) & ~1u) != 0) kept_x.fit += KEPT_FIT;
			else puts_(", GoAway not found");
			puts_("\n");
			kept_fit(s);
			return;
		}
	kept_x.lo = kept_x.hi = 0;
}

COLD void vecs_early(void)
{
	/* the boot tables (memmap.h) and VBR 0 before anything else: cart_state rewrites the cartridge's
	 * data, whose private vector table page (vbr.c) is write protected under the full tables. At a
	 * cold start from the loader they are on already; the -kernel bench's first start runs with the
	 * MMU off (kernel_layout, below). */
	if (MREC->magic == MM_MAGIC) mmu_boot(MREC->boot_root);
	__asm__ volatile("cpusha %%bc\n\tmoveq #0, %%d0\n\tmovec %%d0, %%vbr" ::: "d0", "memory");
	cart_state();
	istack_fill();                   /* vbr.c: the interrupt stack's pattern and canary, before a handler uses it */
	if (HWINFO[0] == HW_MAGIC) {     /* real Mac: the loader set up the SCC (9600 8N1, both ports) */
		have_hw = 1;
		cons_off = (HWINFO[48] & 3) == 1;
		scc = HWINFO[8];
		dual_scc = (HWINFO[2] & 2) != 0;
		HWINFO[13]++;
		logf_("\r\n[vecs] cartridge early hook (exec coldstart), boot #\002\n", HWINFO[13]);
	} else {
		scc = 0x5000C020;        /* bootinfo not parsed yet; q800 value (qemu q800.c SCC_BASE) */
		scc_init();
		puts_("\n[vecs] cartridge early hook (exec coldstart)\n");
	}
	{
		int n, ni, np, aros = *(volatile u32 *)(MM_KS + 0x18) == 0x41524F53u;   /* the AROS ROM ("AROS" at $F80018) */
		u32 na, pr, i4, pg[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };
		/* exec sizes no more of $C00000 than the layout put RAM behind (memmap.h), nor more than
		 * the boot settings' fast RAM limit */
		u32 lim = have_hw && HWINFO[1] >= 3 ? HWINFO[18] : 0xFFFFFFFFu;
		/* Kickstart's exec writes "move.b #1,$DA8000" (a PCMCIA register of the A600 and A1200) right after this hook:
		 * here RAM that a module kept across the ColdReboot may lie in (KickMemPtr; SetPatch sums them: Alert
		 * $01000003), so NOPs */
		static const u16 pcm[4] = { 0x13FC, 0x0001, 0x00DA, 0x8000 }, nops[4] = { 0x4E71, 0x4E71, 0x4E71, 0x4E71 };
		/* Start exec the way a cold boot does: on the boot tables (no write protection: custom-chip
		 * writes are trapped only from vecs_init's mmu_enable), VBR 0 (above). ColdReboot's RESET
		 * instruction leaves the MMU and VBR as they were; with the full tables exec's first
		 * INTENA/DMACON writes would fault through vector 2 before exec has set any vector, and the
		 * VBR would point at a RAM copy of the table (startup moves it there, with 68040.library's FPU
		 * handlers). After a crash that wrote over low memory or that RAM, each such fault went
		 * through garbage: a reboot loop, or a double fault that halts the CPU. */
		if (MREC->magic != MM_MAGIC) kernel_layout();
		else if (have_hw) relayout(mm_chip_bytes(HWINFO[17] >> MM_CHIP_SHIFT), mm_p96_bytes(hwx7() & MM_X7_P96));
		if (!patch_locmem(MM_KS, MREC->chip)) puts_("[vecs] chip RAM sizing not found\n");
		/* and the VIAs quiet, as the loader hands them over: else the cartridge's VIA1 tick (level 6)
		 * keeps interrupting exec's own level-6 handler, which cannot clear it, before vecs_init */
		{
			volatile u8 *v1 = (volatile u8 *)0x50F00000, *v2 = (volatile u8 *)0x50F02000;
			v1[0x1C00] = 0x7F; v1[0x1A00] = 0x7F; v2[0x1C00] = 0x7F; v2[0x1A00] = 0x7F;
		}
		/* and the SCC's interrupt off: Paula's serial port or serial.device (devices/serial.c) leaves WR1's
		 * interrupt enables and WR9's master enable (MIE, bit 3; serial.c writes $0A) on across a reset, and
		 * exec's level 4 handler (audio) cannot clear an SCC interrupt: from exec's first lowered IPL on it came
		 * again at every RTE (seen after a dead-end Alert() whose SERPER write had set up Paula's serial port,
		 * test crash). serial.c sets them again (cart_state has cleared its state). A control register read
		 * first points the register pointer at WR0. Control: channel A at scc + 2, B at scc + 0. */
		if (have_hw && scc) {
			volatile u8 *ca = (volatile u8 *)(scc + 2), *cb = (volatile u8 *)scc;
			(void)*ca; (void)*cb;
			*ca = 9; *ca = 0x00;
			*ca = 1; *ca = 0x00; *cb = 1; *cb = 0x00;
		}
		n = patch_cia_reads();
		ni = patch_intena(MM_KS, MM_KS + 0x80000);
		np = patch_plain(cart_restart);
		na = ks_aline(0);        /* Line-A words a start before left: exec's own Line-A handler is in place until vecs_init */
		asc_quiet();             /* IPL 7 here: nothing the Mac left in the sound chip may interrupt later */
		if (n == 0) {
			/* Kickstart already patched: a warm reboot after audio.device ran. FIFO mode off, as
			 * the Mac ROM leaves it at a cold boot (mode 00); else the FIFO interrupt (level 5)
			 * keeps hitting exec's handler before vecs_init installs macirq_hook */
			ASC[0x801] = 0;
			(void)ASC[0x804];
		}
		if (romdev_patch) romdev_patch(cart_restart || aros || MREC->magic != MM_MAGIC ? 0 : pg + MM_KS_PG / 32);
		if (lim > MREC->ext) lim = MREC->ext;
		kept_exec(lim);
		cpu_rom_restore();       /* CPU Options: exec's AttnFlags reads as Kickstart has them (m68k.c) */
		pr = patch_goaway(MM_KS, KS_END);
		if (pr) {    /* a program's own RESET code jumps by the header, with the traps and the MMU on */
			u32 *h = (u32 *)(MM_KS + 4), *k = (u32 *)((pr & ~1u) + KEPT_FIT);
			if (*h != (u32)goaway) { *k = *h; *h = (u32)goaway; }
			cold_pc = *k;
		}
		if (pr & 1) {    /* found unpatched: the first start (give_pages) */
			puts_("[vecs] ColdReboot/CrashReset: IPL 7, data cache pushed and off before RESET\n");
			pg[MM_LENT_PG / 32] |= MM_LENT_BITS;
		}
		if (!cart_restart && MREC->magic == MM_MAGIC) { idle_pages(pg); give_pages(pg); }
		/* the AROS ROM ("AROS" at $F80018; stage 2 changed its code, stage2.c aros_fix): SERDATR with TBE and TSRE (Paula
		 * at rest), as its DebugPutChar polls TBE before each character from its first line on */
		if (aros) *(volatile u16 *)0x00DFF018 = 0x3800;
		else if (!patch_ttregs(MM_KS, KS_END)) puts_("[vecs] TypeOfCPU's TT register setup not found\n");
		if (!patch_extmem(MM_KS, lim)) puts_("[vecs] $C00000 memory sizing not found: the fast RAM limit cannot cover it\n");
		else if (lim == 0) puts_("[vecs] no $C00000 memory: exec's sizing skipped\n");
		else if (lim < EXT_HI - EXT_LO) { logf_("[vecs] exec's $C00000 memory sizing up to $\010\n", EXT_LO + lim / EXT_BLOCK * EXT_BLOCK); }
		ks_find(MM_KS, MM_KS + 0x800, pcm, 4, nops, 4, 1);
		if ((pr = patch_ramprobe()) != 0) { logf_("[vecs] diag init's RAM probe at $08000000 skipped ($\010)\n", pr); }
		{
			static const char *const what[3] = { "bus error vector kept", "Zorro III configuration skipped",
				"RAM sizing at $08000000 skipped" };
			u32 a4[3];
			patch_a4000(a4);
			for (i4 = 0; i4 < 3; i4++)
				if (a4[i4]) { puts_("[vecs] A4000 "); puts_(what[i4]); puts_(" ($"); hex(a4[i4], 8); puts_(")\n"); }
		}
		if (patch_shrpoke()) puts_("[vecs] super-hires colours encoded by the cartridge\n");
		ks_checksum();
		__asm__ volatile("cpusha %%bc" ::: "memory");
		puts_("[vecs] ICR reads rewritten to read-clear stubs: "); hex((u32)n, 2);
		puts_(", DISABLE/ENABLE to stubs: "); hex((u32)ni, 2);
		puts_(", plain-register writes to the alias: ");
		if (np < 0) puts_("--"); else hex((u32)np, 2);
		puts_(", Line-A words put back: ");
		if (na == ~0u) puts_("--"); else hex(na, 2);
		puts_("\n");
	}
}

/* ---- diagnostics: exceptions, Alert(), Mac interrupts, heartbeat ---- */
extern void exc_hook(void), exc_hook2(void), alert_hook(void), macirq_hook(void), scc_irq(void), super_flush(void), super_vbr(u32 v);
extern void aline_hook(void);
u32 super_fn(u32 (*fn)(u32), u32 arg);   /* cart.S: fn(arg) in supervisor mode */
extern u32 alert_orig, super_orig, sstate_orig, super_probe_c, ires_orig;
extern void super_hook(void), sstate_hook(void), ires_hook(void);
static u32 exc_count, macirq_count[8], ires_refused_c;

/* exec InitResident() hook (cart.S ires_hook), for a module loaded from disk (res its Resident, seg its
 * seglist): 1 = refused. Refused is a module whose code writes TC, URP, SRP, ITT0/1 or DTT0/1 by MOVEC
 * ($4E7B, control register $003-$007, $806, $807: M68000 Family Programmer's Reference Manual, MOVEC,
 * page 6-24) and has no copy of the probe super_hook answers (4E7A 1007 C23C 009F):
 * the MMU tables, the TT registers and with them the Mac I/O mapping are the cartridge's. Found so:
 * MMULib's 68040.library 47.1 and mmu.library, Phase 5's 68040new.library 43.1 (no probe); 68040.library
 * 37.30 and 44.2 carry the probe and pass. Segments (LoadSeg): the length at -4, the next BPTR at 0,
 * the hunk's bytes from 4. The message: a recoverable alert for 10 s (intuition TimedDisplayAlert,
 * LVO -822: 3.1 NDK intuition_lib.fd; time in display frames) naming the module. */
extern u32 lvo_call(u32 base, s32 lvo, u32 *regs);        /* cart.S: regs d0, d1, a0, a1, a2, a3 */
/* the alert's lines after the module's own (DisplayAlert: x word, y byte, text, 0, 1 = another line); the last one
   ends with its 0 and the continuation byte 0 (3.1 intuition alert.c 174-188), since AllocMem does not clear the buffer */
static const char ires_txt[] = "\0\x10\x1c" "takes over the MMU and was not started: the Mac's I/O needs the MMU." "\0\1"
                               "\0\x10\x2a" "Needed: a 68040.library that leaves the MMU as it is." "\0";
#define IRES_ID 76                                      /* the module's line: at most 76 characters */
_Static_assert(5 + IRES_ID + sizeof ires_txt <= 256, "ires_check: the alert text exceeds its 256-byte buffer");
COLD int ires_check(u32 res, u32 seg)
{
	u32 s, a, end, hits = 0, probe = 0, r[6], ib, eb = *(volatile u32 *)4, i;
	const char *id;
	char *m;
	for (s = seg << 2; s && ram_addr(s); s = *(volatile u32 *)s << 2) {
		end = s + *(volatile u32 *)(s - 4) - 8;
		for (a = s + 4; a < end; a += 2) {
			u16 w = *(volatile u16 *)a, x = *(volatile u16 *)(a + 2) & 0xFFF;
			if (w == 0x4E7B && ((x >= 0x003 && x <= 0x007) || x == 0x806 || x == 0x807)) hits++;
			if (w == 0x4E7A && *(volatile u32 *)(a + 2) == 0x1007C23Cu && *(volatile u16 *)(a + 6) == 0x009F) probe++;
		}
	}
	if (!hits || probe) return 0;
	ires_refused_c++;
	id = *(const char **)(res + 18);                    /* rt_IdString (exec/resident.h) */
	if (!id) id = *(const char **)(res + 14);           /* rt_Name */
	logf_("[mmu] not started, writes the MMU registers: \016\n", id);
	r[0] = 256; r[1] = 1; r[2] = r[3] = r[4] = r[5] = 0;   /* MEMF_PUBLIC */
	m = (char *)lvo_call(eb, -198, r);                  /* AllocMem */
	r[3] = (u32)"intuition.library"; r[0] = 39;         /* a1 name, d0 version */
	ib = lvo_call(eb, -552, r);                         /* OpenLibrary */
	if (m && ib) {
		m[0] = 0; m[1] = 0x10; m[2] = 0x0E;
		for (i = 0; i < IRES_ID && id[i] >= ' '; ) {    /* name, version and date: up to the first ')', kept */
			char c = id[i];
			m[3 + i] = c;
			i++;
			if (c == ')') break;
		}
		m[3 + i] = 0; m[4 + i] = 1;
		for (a = 0; a < sizeof ires_txt; a++) m[5 + i + a] = ires_txt[a];
		r[0] = 0; r[1] = 52; r[2] = (u32)m; r[3] = 500;   /* RECOVERY_ALERT, height, display frames */
		lvo_call(ib, -822, r);                          /* TimedDisplayAlert */
	}
	if (ib) { r[3] = ib; lvo_call(eb, -414, r); }       /* CloseLibrary */
	if (m) { r[0] = 256; r[3] = (u32)m; lvo_call(eb, -210, r); }   /* FreeMem */
	return 1;
}

static void put_name(u32 task)
{
	u32 nm, i __attribute__((unused));
	if (!task || !ram_addr(task)) { puts_("-"); return; }
	nm = *(volatile u32 *)(task + 10);           /* ln_Name (exec/nodes.i) */
	if (!nm || !ram_addr(nm)) { puts_("?"); return; }
#ifndef RELEASE
	for (i = 0; i < 24 && ((volatile char *)nm)[i]; i++) putc_(((volatile char *)nm)[i]);
#endif
}

u8 exc_old;                             /* cart.S: entered at exc_hook, not at exc_hook2 */
/* An exception of the cartridge's own code in a handler: its frame lies on the handlers' stack (vbr.c istack). The tick, trap
 * or redraw is never finished, and a program's handler knows nothing of it: it is reported and recorded as one that comes to
 * exec's, and the reset follows with exec's alert (cart.S goaway). One that comes on the way there goes to the reset at once */
u32 own_alert[2];                       /* the alert's number (0 none), the frame */
extern u32 m68k_regs[];                 /* m68k.c: d0-d7, a0-a6 of the program */
#define EXC_ROOM 60                     /* cart.S */
extern u32 m68k_sp, trace_give(u32 frame, u32 at);  /* m68k.c, chip.c */
extern int tracing; extern void trace_off(u32 frame);       /* chip.c */
/* An access fault that comes to exec's handler, at an address with nothing behind it: done without an exception (chip.c nothing_take).
 * A handler of a program's own in the vector gets the fault (WHDLoad, MMU tools). A trap code of its own (tc_TrapCode) does not: the
 * machine raises none there, and the run-time code of a compiler ends the program with it. But the one with TRAP_MARK in the long before
 * it, which probes for bus errors: HWProbe (bench/hwprobe/rt.S), macether.device (net/macether.S).
 * Development builds: an access in user mode below a call from the cartridge (its devices call the system: devices/romdev.c ex) stays an
 * exception, recorded; in handlers exc_report has seen it before (the frame on istack) */
#define TRAP_MARK 0x42455252u                 /* "BERR" */
extern int nothing_take(u32 frame);
extern u32 nothing_c;
#ifndef RELEASE
/* a is a return address into the cartridge's code: right behind a JSR or BSR. A long of the stack read across two values is none (the
 * coordinates $00F4 and $0000: $00F40000). The code ends at cart_data (link.ld) */
static COLD int cart_ret(u32 a)
{
	const volatile u16 *p = (const volatile u16 *)a;
	if (a & 1 || a - (MM_BLOCK + 6) >= (u32)cart_data - (MM_BLOCK + 6)) return 0;
	if ((p[-1] & 0xFFF8) == 0x4E90 || ((p[-1] & 0xFF00) == 0x6100 && p[-1] & 0xFF && p[-1] != 0x61FF)) return 1;     /* JSR (An), BSR.B */
	if ((p[-2] & 0xFFF8) == 0x4EA8 || ((p[-2] & 0xFFF8) == 0x4EB0) || p[-2] == 0x4EB8 || p[-2] == 0x4EBA || p[-2] == 0x4EBB || p[-2] == 0x6100) return 1;
	return p[-3] == 0x4EB9 || p[-3] == 0x61FF;                /* JSR xxx.L, BSR.L */
}
#endif
static COLD __attribute__((noinline)) int nothing_there(u32 frame)
{
	u32 eb = *(volatile u32 *)4, t, tc;
	if (crash_loop_n) return 0;
	if (!(*(volatile u16 *)frame & 0x2000)) {
#ifndef RELEASE
		u32 sp, i;
		__asm__ volatile("move.l %%usp, %0" : "=a"(sp));
		for (i = 0; i < 48; i++, sp += 2) if (!(sp & 1) && ram_addr(sp) && cart_ret(*(volatile u32 *)sp)) return 0;
#endif
		if (ram_addr(eb) && (t = *(volatile u32 *)(eb + 0x114)) && ram_addr(t)) {
			tc = *(volatile u32 *)(t + 50);
			if (!(tc & 1) && ram_addr(tc) && ram_addr(tc - 4) && *(volatile u32 *)(tc - 4) == TRAP_MARK) return 0;
		}
	}
	if (nothing_c < 16) {                        /* before it: the serial port is behind DTT0 */
		logf_("[mmu] nothing at \010: pc \010 ssw \004 task ", *(volatile u32 *)(frame + 0x14), *(volatile u32 *)(frame + 2), *(volatile u16 *)(frame + 0x0C));
		if (ram_addr(eb)) put_name(*(volatile u32 *)(eb + 0x114));
		puts_("\n");
	}
	return nothing_take(frame);
}
/* An exception in user mode that the ROM's trap code (tc_TrapCode 50: dos.library's for a process, exec's for a task) is to report: dos.library's saves 15
 * registers below the program's stack pointer first. Sound Editor runs into a CHK with $7 there: the registers went to $FFFFFFCB to $6, over
 * ExecBase's address at 4, and the processor halted some instructions later. 1: there is no such room above the vectors */
static COLD __attribute__((noinline)) int trap_lost(void)
{
	u32 eb = *(volatile u32 *)4, t, sp;
	__asm__ volatile("move.l %%usp, %0" : "=a"(sp));
	sp -= 64;
	if (sp - 0x400u < 0xFFFFFC00u && vecs_prog_ram(sp)) return 0;
	return !ram_addr(eb) || !ram_addr(t = *(volatile u32 *)(eb + 276)) || *(volatile u32 *)(t + 50) >> 19 == 0xF80000 >> 19;
}
/* An exception in user mode, outside the ROM and the cartridge, of a task with TRAP_ALL in the long before its tc_TrapCode: the task's own, every one: no
 * instruction carried out for it, no address without memory, no report (docs/cartridge.md "A task's own exceptions"). Its next ones of vectors 4, 8 and
 * 10 do not come here (own_on) */
#define TRAP_ALL 0x54524150u                  /* "TRAP" */
extern void own_on(u32 eb, u32 t, u32 tc);
static COLD __attribute__((noinline)) int own_take(u32 pc, u32 v)
{
	u32 eb = *(volatile u32 *)4, t, tc;
	if (v > 63 || pc - 0xF00000u < 0x100000u || !ram_addr(eb) || !ram_addr(t = *(volatile u32 *)(eb + 0x114))) return 0;
	tc = *(volatile u32 *)(t + 50);
	if (tc & 1 || !ram_addr(tc) || !ram_addr(tc - 4) || *(volatile u32 *)(tc - 4) != TRAP_ALL) return 0;
	if (v == 4 || v == 8 || v == 10) own_on(eb, t, tc);
	return 1;
}
__attribute__((optimize("Os"))) u32 exc_report(u32 frame)
{
	u16 sr, fv = *(volatile u16 *)(frame + 6);
	u32 pc = *(volatile u32 *)(frame + 2), v = (fv & 0xfff) >> 2, h;
	if (tracing) trace_off(frame);
	else if (stop_n && *(volatile u16 *)frame & 0x8000) stop_trace(frame);
	sr = *(volatile u16 *)frame;
	/* the level 7 autovector (the interrupt button, or a source without a documented level): counted, passed on */
	if (v == 31) { irq_unexp[7]++; return m68k_handler(31); }
	if (v == 24) irq_unexp[0]++;
	if (v < 16 && frame - (u32)istack < IST_SIZE) {
		if (own_alert[0]) goaway();
		goto own;
	}
	if (!(*(volatile u8 *)frame & 0x20) && own_take(pc, v)) return vbr_exec_tab[v];     /* user mode */
	{
		int c;
		/* a MOVEC whose control register vbr.c vbr_search set to $FF0-$FFF (VBR, the MMU's registers; the ROM's reset code) */
		if (v == 4 && (*(volatile u16 *)pc & 0xFFFE) == 0x4E7A && (*(volatile u16 *)(pc + 2) & 0x0FF0) == 0x0FF0) { vbr_movec(m68k_regs, frame); c = 0; goto did; }
		h = v < 32 && exc_old && vbr_tab[v] == (u32)exc_hook2 ? vbr_chain[v] : m68k_handler((int)(v & 255));   /* called by a program's handler: the one before it */
		c = m68k_compat(frame, v);                     /* 68000 compatibility (m68k.c) */
did:
		if (!c && sr & 0x8000) {                       /* carried out, and the program traces it (T1) */
			m68k_sp = trace_give(frame, pc);
			if (m68k_sp == 1) goto own;
			return 1;
		}
		if (c >= 0) return (u32)c;
	}
	if (v == 2 && h == vbr_exec_tab[2] && nothing_there(frame)) return 0;
	/* exec Supervisor() raises a privilege violation on purpose at "ori.w #$2000,sr" (007C 2000) */
	if (v == 8 && ram_addr(pc) && *(volatile u32 *)pc == 0x007C2000) return h;
	/* A handler that cannot run: its first instruction raises the handler's own exception (the access fault's at an address with
	 * no memory: SSW TM 2 or 6, UM 8.4.6; an illegal, line A or line F word there; the address error's at an odd address), again
	 * and again, each frame below the one before, through all the program's memory; or no RAM is left below the frame for the
	 * largest one the CPU stacks, where the handler's first chip write would halt the CPU (cart.S EXC_ROOM). Taken as an
	 * exception of the cartridge's own */
	if ((pc == h && v < 12 && (0xC14 >> v & 1) && (v != 2 || (*(volatile u16 *)(frame + 12) & 3) == 2)) || (v == 3 && (h & 1)) || !ram_addr(frame - EXC_ROOM)
	    || (h == vbr_exec_tab[v & 255] && !(sr & 0x2000) && trap_lost())) {
own:
		own_alert[0] = 0x80000000u | v; own_alert[1] = frame;
		h = vbr_exec_tab[v & 255];
	}
	/* reported while the Amiga table holds exec's handler: a program's own handler expects it */
	if (h == vbr_exec_tab[v & 255] && (exc_count++ < 32 || own_alert[0])) {
		u32 eb = *(volatile u32 *)4;
		logf_("[exc] vector \002 sr \004 pc \010 fmt \001", v, sr, pc, fv >> 12);
		if ((fv >> 12) == 7) { logf_(" addr \010 ssw \004", *(volatile u32 *)(frame + 0x14), *(volatile u16 *)(frame + 0x0C)); }
		if (eb && ram_addr(eb)) { puts_(" task "); put_name(*(volatile u32 *)(eb + 0x114)); }
		puts_("\n");
	}
	if (h == vbr_exec_tab[v & 255] || crash_loop_n) crash_exc(frame, v);   /* crash.c: the crash report */
	if (own_alert[0]) goaway();                        /* does not return */
	return h;                                          /* the Amiga table's, or a 68000 program's at 0 (m68k.c) */
}

void alert_report(u32 num, u32 caller)
{
	logf_("[alert] Alert(\010) from \010\n", num, caller);
	crash_alert(num, caller);
}

/* Level 3 (GLUE A/UX mapping) is the on-board Ethernet, a DP83932 SONIC at $50F0A000 (qemu q800.c
 * SONIC_BASE, it_shift 2: 16-bit registers at 4-byte steps; Linux macsonic.c: "All onboard cards are
 * at offset 2 with 32 bit DMA", i.e. register n at +4n+2). net/macether.c uses it with every interrupt masked; whatever the Mac left running is silenced at the source the
 * first time it interrupts (only then: a machine without the chip never interrupts at level 3):
 * IMR (reg 4) = 0 masks every source, ISR (reg 5) bits are cleared by writing 1s, CR (reg 0) RST
 * (bit 7) puts the chip into software reset, which halts transmit, receive and their DMA
 * (DP83932 data sheet: CR, IMR, ISR). Its interrupt line then stays low. */
#define SONIC_REG(n) (*(volatile u16 *)(0x50F0A000 + (n) * 4 + 2))
static void sonic_quiet(void)
{
	SONIC_REG(4) = 0;                    /* IMR: all sources masked */
	SONIC_REG(5) = 0x7FFF;               /* ISR: acknowledge everything pending */
	SONIC_REG(0) = 0x0080;               /* CR: RST, the chip halts */
}

__attribute__((optimize("Os"))) int macirq_report(int ipl, u32 pc, u32 fv)
{
	u32 lvl = ((fv & 0xfff) - 0x60) >> 2;
	lvl &= 7;
	if (lvl == 5) { l5_service(); return -1; }
	/* off already: a tick came in before macirq_hook's first instruction and took what waited */
	if (lvl == 2 && via2 && (wait_on || !(via2[vIFR] & 0x80))) return wait_take(ipl, pc);
	irq_unexp[lvl]++;
	if (macirq_count[lvl]++ == 0) { logf_("[vecs] Mac interrupt at level \001\016", lvl, lvl == 3 ? " (first; Ethernet: quieted)\n" : " (first)\n"); }
	if (lvl == 2) { volatile u8 *v2 = via2 ? via2 : (volatile u8 *)HWINFO[10]; v2[0x1C00] = 0x7f; v2[0x1A00] = 0x3f; }   /* T1's flag stands: wait_init */
	if (lvl == 3) sonic_quiet();
	if (lvl == 4) { volatile u8 *c = (volatile u8 *)(scc + 2); *c = 9; *c = 0; *c = 0; *c = 0x38; }  /* MIE off, reset IUS */
	return -1;
}

/* Mac level 4, the SCC (cart.S scc_irq, IPL 7; ipl = the interrupted code's): serial.device's receive
 * interrupt; without it, silenced as the other Mac levels. Returns an INTREQ bit to dispatch, or -1. */
extern int macser_irq(int ipl) __attribute__((weak));
int scc_service(int ipl)
{
	if (macirq_count[4]++ == 0) puts_("[vecs] Mac interrupt at level 4 (first; SCC)\n");
	if (macser_irq) return macser_irq(ipl);
	irq_unexp[4]++;
	{ volatile u8 *c = (volatile u8 *)(scc + 2); *c = 9; *c = 0; *c = 0; *c = 0x38; }  /* MIE off, reset IUS */
	return -1;
}

/* the heartbeat's counters that are shown when they are not 0: those from i up to e */
static COLD __attribute__((noinline)) void hb_some(int i, int e)
{
	static const struct { const char *f; const volatile u32 *v; } c[11] = {
		{ " snd \006", &l5_c }, { " exc \004", &exc_count },
		{ " aund \004", &paula_under_c }, { " movem \004", &cmfaults_c }, { " traced \006", &trfaults_c }, { " low \006", &lowfaults_c },
		{ " rd \006", &rdfaults_c }, { " ciard \006", &ciardfaults_c }, { " mmuprobe \002", &super_probe_c }, { " mmuref \002", &ires_refused_c },
		{ " isover \002", &ist_over_c },
	};
	for (; i < e; i++) if (*c[i].v) logf_(c[i].f, *c[i].v);
}
static COLD __attribute__((noinline)) void heartbeat(u32 pc, u32 ipl)
{
	volatile u8 *v = (volatile u8 *)0x50F00000;
	u32 eb = *(volatile u32 *)4, i;
#ifndef RELEASE
	if (con_pos == con_end) con_pos = blog_pos;      /* else the one before still goes out */
	con_late = 1;
#endif
	logf_("[hb] t \010 frame \006 pc \010 ipl \001",
	      ticks_c, frames_c, pc, ipl);
	if (eb && ram_addr(eb)) {
		logf_(" idn \002 task ", *(volatile u8 *)(eb + 0x126)); put_name(*(volatile u32 *)(eb + 0x114));
	}
	for (i = 2; i < 6; i++) if (macirq_count[i]) logf_(" irq\001=\006", i, macirq_count[i]);
	hb_some(0, 2);
	logf_(" wr \006 ciaw \006 blit \005 big \005 aud \005 dma \004",
	      wfaults_c, ciafaults_c, blits_c, bigblits_c, aud_irqs_c, dmacon);
	hb_some(2, 10);
	logf_(" is \004", ist_deep);         /* vbr.c: the interrupt stack's deepest use, bytes */
	hb_some(10, 11);
	{ u32 cacr; __asm__ volatile("movec %%cacr, %0" : "=d"(cacr)); puts_(" cacr "); hex(cacr, 8); }   /* tick: supervisor */
	logf_(" adb \006/\004 st \002\001 keys \004 mouse \004 btn \003 kd \003 ma \002 mb \002 pra \002 ddra \002 pot \004 via ier \002 ifr \002 acr \002 b \002 ie \004 ir \004 rnd \010/\006/\004/\004",
	      adb_sr_c, adb_replies_c, adb_last_status, adb_last_state, adb_keys_c, adb_mouse_c, adb_btn_c, keys_delivered, mask_a, mask_b, CIAA(0), CIAA(2), CR(0x016), v[0x1C00], v[0x1A00], v[0x1600], v[0], intena, intreq, rnd_clk, rnd_rows, rnd_full, rnd_max);
	puts_("\n");
#ifndef RELEASE
	con_late = 0;
	con_end = scc && !cons_off ? blog_pos : con_pos;
#endif
}

/* The CPU's vector table becomes vbr_tab (vbr.c) with the cartridge's slots; the Amiga table at 0
 * keeps exec's handlers. */
static COLD void install_diag(void)
{
	static const u8 vecs[] = { 2, 3, 4, 5, 6, 7, 8, 10, 11, 14, 24, 31 };
	u32 i, eb = *(volatile u32 *)4;
	vbr_init();
	ivec_ks = *(volatile u32 *)(MM_KS + 0x18) != 0x41524F53u;   /* not "AROS" (disp_set) */
	for (i = 0; i < sizeof vecs; i++) vbr_set(vecs[i], (u32)exc_hook);
	vbr_set(10, (u32)aline_hook);    /* Line-A: the sites of vbr.c aline_site first, any other A-line word to exc_hook */
	vbr_set(26, (u32)macirq_hook);   /* level 2: VIA2 (wait_init) */
	if (have_hw) vbr_set(27, (u32)macirq_hook);   /* levels 2-4 are Mac devices here; Amiga levels come from l6_handler */
	vbr_set(28, (u32)scc_irq);       /* level 4: the SCC (both boot paths; serial.device) */
	vbr_set(29, (u32)macirq_hook);    /* level 5: the sound chip (both boot paths) */
	if (eb && ram_addr(eb) && *(volatile u16 *)(eb - 108) == 0x4EF9) {   /* Alert LVO -108: JMP abs.l */
		alert_orig = *(volatile u32 *)(eb - 106);
		*(volatile u32 *)(eb - 106) = (u32)alert_hook;
	}
	if (eb && ram_addr(eb) && *(volatile u16 *)(eb - 30) == 0x4EF9) {    /* Supervisor LVO -30 */
		super_orig = *(volatile u32 *)(eb - 28);
		*(volatile u32 *)(eb - 28) = (u32)super_hook;
	}
	if (eb && ram_addr(eb) && *(volatile u16 *)(eb - 150) == 0x4EF9) {   /* SuperState LVO -150 */
		sstate_orig = *(volatile u32 *)(eb - 148);
		*(volatile u32 *)(eb - 148) = (u32)sstate_hook;
	}
	if (eb && ram_addr(eb) && *(volatile u16 *)(eb - 102) == 0x4EF9) {   /* InitResident LVO -102 */
		ires_orig = *(volatile u32 *)(eb - 100);
		*(volatile u32 *)(eb - 100) = (u32)ires_hook;
	}
	if (eb && ram_addr(eb)) cpu_apply(eb);   /* CPU Options: AttnFlags, CacheControl (m68k.c) */
	super_flush();
	super_vbr((u32)vbr_tab);
}


/* ---- fast RAM ----
 * A real Amiga gets memory beyond chip RAM from autoconfig boards; the Mac has none, so exec only
 * finds the chip RAM at 0 (and the layout's $C00000 memory as "slow" RAM). Every fast RAM range of
 * the layout (memmap.h, as far as the full tables map it: chip.c mmu_mapped) minus the reserved
 * ranges goes on exec's list as MEMF_FAST|MEMF_PUBLIC, priority 0 (above chip -10), one AddMemList
 * (LVO -618: d0 size, d1 attributes, d2 pri, a0 base, a1 name) per contiguous range. Reserved: every
 * MemHeader exec already has (header through mh_Upper) and the floppy images kept across a
 * ColdReboot. The boot tables lent to fast RAM (memmap.h MMX_LENT, the last extent) get a list of
 * their own at priority -6, below every other fast RAM list (exec's $C00000 memory: -5), above chip
 * RAM (-10): taken last of the fast RAM, and before chip RAM for MEMF_ANY. */
static const char fast_name[] = "Fast Memory";
#define MAXRES 24
static u32 res_lo[MAXRES], res_hi[MAXRES];
static int res_n;
static void res_add(u32 lo, u32 hi) { if (hi > lo && res_n < MAXRES) { res_lo[res_n] = lo; res_hi[res_n] = hi; res_n++; } }
/* contiguous logical fast RAM ranges (merged extents of the layout, as mapped) */
#define MAXFR 8
static u32 fr_lo[MAXFR], fr_hi[MAXFR];
static int fr_n;
static int ram_mapped(u32 lo, u32 hi)            /* [lo, hi) lies in one mapped fast RAM range */
{
	int i;
	for (i = 0; i < fr_n; i++) if (lo >= fr_lo[i] && hi <= fr_hi[i] && hi > lo) return 1;
	return 0;
}
#ifndef RELEASE
void dec_(u32 v) { char b[12]; int i = 0; do { b[i++] = (char)('0' + v % 10); v /= 10; } while (v); while (i--) putc_(b[i]); }
#endif
static void add_mem(u32 lo, u32 size, u32 pri)
{
	register u32 d0 __asm__("d0") = size;
	register u32 d1 __asm__("d1") = 0x0005;          /* MEMF_PUBLIC | MEMF_FAST */
	register u32 d2 __asm__("d2") = pri;
	register u32 a0 __asm__("a0") = lo;
	register u32 a1 __asm__("a1") = (u32)fast_name;
	register u32 a6 __asm__("a6") = *(volatile u32 *)4;
	__asm__ volatile("jsr -618(%%a6)" : "+d"(d0), "+d"(d1), "+a"(a0), "+a"(a1) : "d"(d2), "a"(a6) : "memory", "cc");
}
/* Memory figures for the Early Startup Control's Memory Options page (cart/bootmenu/bootmenu.c reads
 * them in the same layout): the RAM ranges the Mac reported and the part of each the MMU maps, the
 * framebuffer if it lies in RAM, every range fast RAM may take (lo, hi; logical) with the bytes added
 * from lo under the boot settings' limit (entry 0 is exec's $C00000 memory), and the parts of the
 * physical RAM by address (part_lo, part_hi, part_kind MI_*). */
#define MI_MAX 16
#define MI_PARTS 32
enum { MI_CHIP = 1, MI_FAST, MI_NOTUSED, MI_EXTENSION, MI_MMU, MI_HANDOFF, MI_KICKSTART, MI_FB, MI_NOTMAPPED, MI_P96 };
struct mem_info {
	u32 ram_n, ram_lo[MAXCK], ram_sz[MAXCK], ram_map[MAXCK];
	u32 fb_lo, fb_hi;
	u32 n, lo[MI_MAX], hi[MI_MAX], used[MI_MAX];
	u32 fast_max, fast_used;
	u32 part_n, part_lo[MI_PARTS], part_hi[MI_PARTS], part_kind[MI_PARTS];
};
struct mem_info mem_info;
static COLD void mi_add(u32 lo, u32 hi, u32 used)
{
	struct mem_info *m = &mem_info;
	if (m->n < MI_MAX) { m->lo[m->n] = lo; m->hi[m->n] = hi; m->used[m->n] = used; m->n++; }
	m->fast_max += hi - lo;
	m->fast_used += used;
}
static COLD void mi_part(u32 lo, u32 hi, u32 kind)
{
	struct mem_info *m = &mem_info;
	if (hi > lo && m->part_n < MI_PARTS) { m->part_lo[m->part_n] = lo; m->part_hi[m->part_n] = hi; m->part_kind[m->part_n] = kind; m->part_n++; }
}
/* logical [lo, hi) of fast RAM: its physical pieces as parts of kind k */
static COLD void mi_phys(u32 lo, u32 hi, u32 k)
{
	u32 i;
	for (i = 0; i < MREC->n; i++) {
		const struct mm_ext *x = &MREC->x[i];
		u32 s = x->log, e = x->log + mmu_mapped[i];
		if ((x->kind != MMX_FAST && x->kind != MMX_EXT && x->kind != MMX_LENT) || e <= lo || s >= hi) continue;
		if (s < lo) s = lo;
		if (e > hi) e = hi;
		mi_part(x->phys + (s - x->log), x->phys + (e - x->log), k);
	}
}
/* the physical parts that are not chip, block, frame buffer or fast RAM: RAM the layout leaves alone
 * (outside the region, or past the table room) */
static COLD void mi_unmapped(void)
{
	struct mem_info *m = &mem_info;
	u32 c, n = m->part_n, i, a, e;
	for (c = 0; c < m->ram_n; c++) {
		a = m->ram_lo[c]; e = a + m->ram_sz[c];
		while (a < e) {
			u32 next = e;
			int in = 0;
			for (i = 0; i < n; i++) {
				if (a >= m->part_lo[i] && a < m->part_hi[i]) { a = m->part_hi[i]; in = 1; break; }
				if (m->part_lo[i] > a && m->part_lo[i] < next) next = m->part_lo[i];
			}
			if (in) continue;
			mi_part(a, next, MI_NOTMAPPED);
			a = next;
		}
	}
}
/* exec's header of its $C00000 memory lies at $C00000 itself (coldstart.asm). In a list of memory headers one there means the internal
 * expansion of an A500, which an ECS Agnus shows as chip RAM at $80000 too: programs look for it and play samples out of it
 * (QuadraComposer "Fake Chipmem"). No machine with a 68040 has that memory, and here Paula finds nothing at $80000. So the header moves
 * into a piece of its own memory; exec goes by mh_Lower and mh_Upper, wherever a header lies */
static COLD void move_ext_header(u32 h)
{
	u32 r[6] = { 32, 0, h, 0, 0, 0 }, n = lvo_call(*(volatile u32 *)4, -186, r), i, s, p;      /* Allocate */
	if (!n) return;
	for (i = 0; i < 32; i += 4) { u32 v = *(volatile u32 *)(h + i); __asm__ volatile("" : "+d"(v)); *(volatile u32 *)(n + i) = v; }
	s = *(volatile u32 *)h; p = *(volatile u32 *)(h + 4);
	*(volatile u32 *)(s + 4) = n; *(volatile u32 *)p = n;
}
static COLD void add_fast_ram(void)
{
	const struct mm_rec *r = MREC;
	u32 eb = *(volatile u32 *)4, n, total = 0, ext, a, i, b = r->block;
	int k, ranges = 0;
	ext = *(volatile u32 *)(eb + 0x4E);              /* MaxExtMem: end of exec's own $C00000 memory, 0 = none */
	ext = ext > EXT_LO ? ext - EXT_LO : 0;
	total = ext;                                     /* the boot settings' limit counts it (patch_extmem) */
	mem_info.n = 0; mem_info.fast_max = 0; mem_info.fast_used = 0; mem_info.part_n = 0;
	if (r->ext || ext) mi_add(EXT_LO, EXT_LO + (r->ext > ext ? r->ext : ext), ext);
	/* the logical fast RAM ranges: extents merged where their logical addresses meet */
	fr_n = 0; lent_w = 0;
	for (i = 0; i < r->n; i++) {
		const struct mm_ext *x = &r->x[i];
		if (x->kind == MMX_LENT) {                   /* mapped first above 16 MB (memmap.h mm_build): whole */
			if (mmu_mapped[i] < x->len || fr_n == MAXFR) continue;
			lent_w = x->log;
		} else if (x->kind != MMX_FAST || !mmu_mapped[i]) continue;
		if (fr_n && fr_hi[fr_n - 1] == x->log && !lent_w) fr_hi[fr_n - 1] += mmu_mapped[i];
		else if (fr_n < MAXFR) { fr_lo[fr_n] = x->log; fr_hi[fr_n] = x->log + mmu_mapped[i]; fr_n++; }
	}
	res_n = 0;
	for (n = *(volatile u32 *)(eb + 322); n && *(volatile u32 *)n; n = *(volatile u32 *)n) {   /* MemList */
		u32 lo = *(volatile u32 *)(n + 20), hi = *(volatile u32 *)(n + 24);                /* mh_Lower, mh_Upper */
		res_add(lo - n <= 0x1000 ? n : lo, hi);      /* its header in front of it. The AROS ROM lists its two ROM areas too, their headers in
		                                              * chip RAM without $C00000 memory: from there on no fast RAM would be left */
		if (n == EXT_LO) move_ext_header(n);
	}
	if (fd_reserve) fd_reserve(ram_mapped, res_add);      /* floppy images kept across a ColdReboot */
	for (k = 0; k < fr_n; k++) {
		u32 e = fr_hi[k];
		a = fr_lo[k];
		while (a < e) {
			u32 end = e, lo, hi, take;
			int in = 0, j;
			for (j = 0; j < res_n; j++) {
				if (a >= res_lo[j] && a < res_hi[j]) { a = res_hi[j]; in = 1; break; }
				if (res_lo[j] > a && res_lo[j] < end) end = res_lo[j];
			}
			if (in) continue;
			lo = (a + 15) & ~15u; hi = end & ~15u;
			if (hi > lo && hi - lo >= 0x1000) {
				take = hi - lo;
				/* The first start: the Mac ROM's pattern goes out of the whole range, with what the limit below leaves out (a
				 * later start may give it); chip RAM and $C00000: stage2.S mmu_switch. Later starts leave the memory alone:
				 * modules exec keeps lie in it, also at the start of a Kickstart file (boot 2). */
				if (have_hw && HWINFO[13] == 1 && !(mmu_a24 && lo >= MM_LOW16)) m16_fill(lo, 0, hi - lo, 1, 0);
				if (total >= fast_limit || (mmu_a24 && lo >= MM_LOW16)) take = 0;   /* 24-bit: user mode cannot reach it */
				else if (take > fast_limit - total) take = (fast_limit - total) & ~0xFFFu;   /* boot settings cap */
				if (take < 0x1000) take = 0;
				mi_add(lo, hi, take);
				mi_phys(lo, lo + take, MI_FAST);
				mi_phys(lo + take, hi, MI_NOTUSED);
				if (take) {
					add_mem(lo, take, lent_w && k == fr_n - 1 ? (u32)-6 : 0);   /* the lent boot tables: the last range */
					logf_("[vecs] fast RAM $\010-$\010 (\017 KB)\n", lo, lo + take - 1, take >> 10);
					total += take; ranges++;
				}
			}
			a = end;
		}
	}
	/* the physical parts: chip RAM, the block, the frame buffer, exec's $C00000 memory */
	for (i = 0; i < r->n; i++)
		if (r->x[i].kind == MMX_CHIP) mi_part(r->x[i].phys, r->x[i].phys + r->x[i].len, MI_CHIP);
		else if (r->x[i].kind == MMX_FB) mi_part(r->x[i].phys, r->x[i].phys + r->x[i].len, MI_FB);
		else if (r->x[i].kind == MMX_P96) mi_part(r->x[i].phys, r->x[i].phys + mmu_mapped[i], MI_P96);
		else if (r->x[i].kind == MMX_BLOCK && r->x[i].log + r->x[i].len > MM_KS) {      /* Kickstart, but the pages given to fast RAM */
			u32 s = r->x[i].log > MM_KS ? r->x[i].log : MM_KS;
			mi_part(r->x[i].phys + (s - r->x[i].log), r->x[i].phys + r->x[i].len, MI_KICKSTART);
		}
	for (i = 0; i < r->n; i++)                       /* the extension: the block below the boot tables, but its pages given */
		if (r->x[i].kind == MMX_BLOCK && r->x[i].log < MM_BOOT_TAB) {
			u32 e = r->x[i].log + r->x[i].len;
			mi_part(r->x[i].phys, r->x[i].phys + ((e < MM_BOOT_TAB ? e : MM_BOOT_TAB) - r->x[i].log), MI_EXTENSION);
		}
	mi_part(MM_BPHYS(r, lent_w ? MM_FULL_TAB : MM_BOOT_TAB), MM_BPHYS(r, MM_HANDOFF), MI_MMU);
	mi_part(MM_BPHYS(r, MM_HANDOFF), MM_BPHYS(r, MM_KS), MI_HANDOFF);
	mi_phys(EXT_LO, EXT_LO + ext, MI_FAST);
	mi_phys(EXT_LO + ext, EXT_HI, MI_NOTUSED);
	mi_unmapped();
	for (i = 0; i < mem_info.ram_n; i++) {           /* bytes of each RAM range the tables map */
		u32 lo = mem_info.ram_lo[i], hi = lo + mem_info.ram_sz[i], j, m = 0;
		for (j = 0; j < mem_info.part_n; j++) {
			u32 s = mem_info.part_lo[j], e = mem_info.part_hi[j];
			if (mem_info.part_kind[j] == MI_NOTMAPPED) continue;
			if (s < lo) s = lo;
			if (e > hi) e = hi;
			if (e > s) m += e - s;
		}
		mem_info.ram_map[i] = m;
	}
	logf_("[vecs] RAM summary: \017 range(s), \017 MB; block at $\010, chip RAM \017 KB (exec: \017 KB); \017 fast range(s) added, fast RAM total \017 KB", (u32)ck_n, ram_size >> 20, b, r->chip >> 10, *(volatile u32 *)(eb + 0x3E) >> 10, (u32)ranges, total >> 10);
	if (ext) { logf_(" (with exec's $C00000 memory, \017 KB)", ext >> 10); }
	if (fast_limit != 0xFFFFFFFF) { logf_(" (boot settings: at most \017 KB)", fast_limit >> 10); }
	logf_("; available \017 KB\n", mem_info.fast_max >> 10);
}

/* Boot settings (HWINFO format 3, written by the boot selector in stage 2; bootsel.h):
 * [17] bits 0-1 chip set (0 = this build's, 1 OCS, 2 ECS, 3 AGA, with bit 3 CD32, with bit 4 Chunky), bit 8 P96 Mac.card off, bit 9 game
 * pad layer on at startup, bits 12-13 layout (0 joystick 1 button, 1 joystick 2 buttons, 2 CD32),
 * bits 16-17 source (0 built-in defaults, 1 saved on the boot disk, 2 chosen in the selector);
 * bits 10-11 the pad's place (0 port 2, 1 port 1, 2 and 3 the sticks 3 and 4), bits 14-15 the second keys' (0 none);
 * [18] fast RAM limit in bytes ($FFFFFFFF = all); [19..21] pad keys (raw ADB codes, MSB first:
 * up down left right / red blue green yellow / play forward reverse -; $FF = none). */
static const char *const cs_name[5] = { "OCS", "ECS", "AGA", "CD32", "Chunky" };
static COLD void boot_settings(void)
{
	u32 f = HWINFO[17], i;
	static const char *const src_name[4] = { "built-in defaults", "saved on the boot disk", "boot selector", "?" };
	if (!have_hw || HWINFO[1] < 3) return;
	if (f & 3) chip_select(f & 16 ? 4 : f & 8 ? 3 : (int)(f & 3) - 1);
	if (f & 4) chip_ntsc = 1;                 /* Agnus NTSC (vecs_init: agnus_boot) */
	fast_limit = HWINFO[18];
	mmu_a24 = (hwx7() & MM_A24) != 0;
	rtg_off = (f >> 8) & 1;
	for (i = 0; i < JOY_N; i++) joy_keys[i] = (u8)(HWINFO[19 + i / 4] >> (24 - 8 * (i % 4)));
	joy_layout = (u8)((f >> 12) & 3);
	if (joy_layout > 2) joy_layout = 2;
	joy_on = (f >> 9) & 1;
	joy2_port = (f >> 14) & 3;
	/* the loader's reading of the Mac mouse button holds for the takeover only; after a ColdReboot the
	 * live ADB state carried over by cart_state counts */
	if (!cart_restart && (HWINFO[22] & 2)) { mouse_left = 1; puts_("[vecs] Mac mouse button held at takeover\n"); }   /* its release is an ADB change */
	if (cart_restart && (mouse_left | mouse_right)) puts_("[vecs] mouse button held through the reboot\n");
	puts_("[vecs] boot settings ("); puts_(src_name[(f >> 16) & 3]); puts_("): chip set "); puts_(cs_name[chip_set]);
	puts_(chip_ntsc ? ", Agnus NTSC" : ", Agnus PAL");
	puts_(", fast RAM "); if (fast_limit == 0xFFFFFFFF) puts_("all"); else { dec_(fast_limit >> 10); puts_(" KB max"); }
	logf_("\016, joystick layer \016, layout \016\016", rtg_off ? ", P96 Mac.card off" : ", P96 Mac.card on", joy_on ? "on" : "off", joy_layout == 2 ? "CD32" : joy_layout == 1 ? "2 Buttons" : "1 Button", render_div == UPD_AUTO ? ", display updates automatic" : render_div == 2 ? ", display every second frame" : ", display every frame");
	/* Paula level (HWX, autocfg.h), handed over by stage 2 and set by the Early Startup Control */
	{
		static const char *const pl_name[4] = { "Disabled", "Minimum", "Standard", "Maximum" };
		volatile u32 *x = (volatile u32 *)(0x00F7F000 + HWX_OFF);
		if (x[0] == HWX_MAGIC && x[3] < PAULA_LEVELS) paula_level = (u8)x[3];
		logf_(", Paula \016\n", pl_name[paula_level & 3]);
	}
	cpu_settings(f);
}

/* chip set changed while programs run (vbr.c rec_take: a program record's Chip Set at the takeover, the boot's at the
 * return): what a start derives from the chip set follows (vecs_init): the beam (beam_set), DENISEID, Lisa's BPLCON3/BPLCON4 when AGA comes in */
COLD void chip_live(int set)
{
	int was = chip_aga;
	u16 sr;
	/* CD32 and Chunky named by a record: their module is loaded at the program's start (rec_cmd_start). Akiko, where it is
	 * loaded, answers under AGA too */
	chip_select((set == 3 && !ak) || (set == 4 && !sg) ? 2 : set);
	if (ak) ak->on((chip_set & ~1) == 2);
	if (sg) { sg->on(chip_set == 4); sg_p = chip_set == 4 ? sg : 0; }
	/* the beam: OCS has no BEAMCON0 (PAL), ECS and AGA take the BEAMCON0 written last (the Workbench's may be NTSC) */
	__asm__ volatile("move.w %%sr,%0\n\tori.w #0x0700,%%sr" : "=d"(sr) :: "memory");
	beam_set();
	__asm__ volatile("move.w %0,%%sr" :: "d"(sr) : "memory");
	CW(0x07C) = chip_aga ? 0x00F8 : chip_ecs ? 0xFFFC : 0x0009;
	if (chip_aga && !was) { CW(0x106) = 0x0C00; CW(0x10C) = 0x0011; }
}

/* Agnus PAL or NTSC (boot settings HWINFO[17] bit 2, the bench's "agnus=ntsc", a program record's Agnus at the
 * takeover: vbr.c cell_put): an NTSC Agnus's crystal gives the colour clock 3,579,545 Hz (PAL 3,546,895 Hz; HRM
 * hard_2 "One horizontal count") and the E-clock .715909 MHz (PAL .709379 MHz; hard_f, 8520 "E" clock): the beam's
 * line time (beam_set), Paula's periods (paula.c and devices/audio.c paula_k, devices/serial.c SERPER cclk_hz), the
 * CIA timers (cia_count eclk_k) and CIA-A TOD at 60 Hz (hard_f "50/60 Hz event counter"; WinUAE custom.cpp 3619 takes
 * 60 Hz for NTSC); VPOSR's id $10 more (vecs_service1). graphics takes NTSC from that id (ECS, AGA) or from the beam's
 * 262/263 lines (OCS) and sets VBlankFrequency 60 ([V40] graphics/c/cpwrup.c get_pal 1076, 819-820); timer.device then
 * keeps its NTSC E-clock, 715909, in EClockFrequency (kickstart/timer/main.asm 410-414, 439, 658). */
static void agnus_clocks(int ntsc)
{
	chip_ntsc = (u8)(ntsc != 0);
	cclk_hz = chip_ntsc ? 3579545u : 3546895u;
	paula_k = chip_ntsc ? PAULA_K_NTSC : PAULA_K_PAL;
	eclk_k = chip_ntsc ? 59893 : 59347;
	eclk_hz = chip_ntsc ? 715909 : 709379;
	tod_k = chip_ntsc ? 60 : 50;
}
static u16 agnus_bc;                /* BEAMCON0 before a program record's Agnus, back at the return */
static u8 agnus_bc_kept;
COLD void agnus_live(int ntsc)
{
	u16 sr;
	agnus_clocks(ntsc);
	/* ECS and AGA: BEAMCON0's PAL bit follows, as WinUAE sets BEAMCON0 $0000 or $0020 when its NTSC choice changes
	 * (custom.cpp 8949-8957); the value before comes back with the record's return (vbr.c rec_take) */
	if (chip_ecs) {
		if (!agnus_bc_kept) { agnus_bc = CR(0x1DC); agnus_bc_kept = 1; CW(0x1DC) = ntsc ? agnus_bc & ~0x20 : agnus_bc | 0x20; }
		else { CW(0x1DC) = agnus_bc; agnus_bc_kept = 0; }
	}
	__asm__ volatile("move.w %%sr,%0\n\tori.w #0x0700,%%sr" : "=d"(sr) :: "memory");
	beam_set();
	__asm__ volatile("move.w %0,%%sr" :: "d"(sr) : "memory");
}
/* an NTSC Agnus from the start (vecs_init, in user mode: SR not touched, no tick yet): BEAMCON0 as it resets ($0000,
 * WinUAE custom.cpp 6953), before graphics starts */
static COLD void agnus_boot(void)
{
	CW(0x1DC) = 0x0000;
	agnus_clocks(1);
	beam_set();
}

COLD void vecs_init(void)
{
	u32 i;
	if (have_hw) {
		fb = HWINFO[3]; fbrow = HWINFO[4]; fbw = HWINFO[5]; fbh = HWINFO[6]; fbdepth = HWINFO[7];
		render_div = HWINFO[14] == 2 || HWINFO[14] == UPD_AUTO ? HWINFO[14] : 1; clut_mode = (int)HWINFO[15];   /* Display Updates (bootcfg.h) */
		ram_size = HWINFO[12];
		if (HWINFO[24] >= 1 && HWINFO[24] <= MAXCK)
			for (i = 0; i < HWINFO[24]; i++) ck_add(HWINFO[25 + 2 * i], HWINFO[26 + 2 * i]);
		else
			ck_add(0, ram_size);           /* format-1 loader: RAM contiguous from 0 */
		boot_settings();
	} else {
		bootinfo();
		logf_("[vecs] chip set \016\016", cs_name[chip_set], chip_ntsc ? ", Agnus NTSC\n" : "\n");
	}
	logf_("[vecs] resident init: fb \010 \004x\004 depth \002 row \004 scc \010\n", fb, fbw, fbh, fbdepth, fbrow, scc);
	/* 8-bit built-in video (DAFB: qemu q800, Quadra 700/800/900/950, Centris/Quadra 610/650 by Gestalt
	 * machine type): the CLUT is set to RGB332 here, for what is drawn before the renderer loads it itself (clut_own,
	 * clut_load()): after a ColdReboot the DAFB still holds the last session's palette. */
	if ((fb >> 24) == 0xF9) {
		u32 m = have_hw ? HWINFO[11] : 35;
		if (m == 20 || m == 22 || m == 26 || m == 30 || m == 35 || m == 36 || m == 52 || m == 53) {
			/* DAFB video base back at the frame buffer base: Mac.card's SetPanning moves it to the
			 * bitmap in front (p96/card.c dafb_base), and a ColdReboot leaves it there. Byte offset
			 * from the video RAM at $F9000000, bits 20:9 at $F9800000, bits 8:5 at $F9800004 (Apple
			 * HardwarePrivateEqu.a DAFB_VidBaseHi/Lo). */
			*(volatile u32 *)0xF9800000 = ((fb - 0xF9000000u) >> 9) & 0xFFF;
			*(volatile u32 *)0xF9800004 = ((fb - 0xF9000000u) >> 5) & 15;
			if (fbdepth == 8) { clut_own = 1; clut_mode = 1; clut_rgb332(); }
		}
	}
	RTGINFO[1] = fb; RTGINFO[2] = fbrow; RTGINFO[3] = fbw; RTGINFO[4] = fbh; RTGINFO[5] = fbdepth;   /* P96 Mac.card */
	RTGINFO[6] = 0; RTGINFO[7] = (u32)clut_mode;
#ifdef RELEASE
	RTGINFO[8] = 0; RTGINFO[9] = 0;
#else
	RTGINFO[8] = (u32)puts_; RTGINFO[9] = (u32)hex;
#endif
	RTGINFO[10] = have_hw && HWINFO[1] >= 4 ? HWINFO[43] : 0;
	/* Picasso96 board memory in system RAM (memmap.h MM_P96_WIN; not with 24-bit addressing, whose
	 * user mode cannot reach it): [11] its address, [12] its size; Mac.card then sets [13] to the
	 * bitmap in front and [14] to its row pitch times the display's rows; chip.c rtg_shadow copies it into the video RAM */
	RTGINFO[11] = MREC->p96 && !mmu_a24 ? MM_P96_WIN : 0;
	RTGINFO[12] = RTGINFO[11] ? MREC->p96 : 0;
	RTGINFO[13] = 0; RTGINFO[14] = 0;
	RTGINFO[VS_SLOT] = 0;                 /* Mac.card's virtual hardware sprite: none until its InitCard (../vsprite.h) */
	RTGINFO[VS_CLUT] = 0;                 /* Mac.card's CLUT: none until its InitCard (status overlay, ovl_rtg) */
	RTGINFO[19] = 0;                      /* no CD audio track played (../cd32/cdda.h CDDA_SLOT) */
	RTGINFO[RF_SLOT] = 0;                 /* Mac.card's switch of the picture shown (../p96/front.h): none until its InitCard */
	RTGINFO[RF_PTE] = (u32)rtg_pte; RTGINFO[RF_WIN] = !mmu_a24 ? MM_P96_WIN + (fb & 0xFFFu) : fb >> 24 == 0xF9 ? fb : 0;
	M16_OFF = 0;                          /* RTGINFO[16]: MOVE16 on (move16.h; diag.h D_MOVE16) */
	dx_fill();
	RTGINFO[DX_SLOT] = (u32)&dx_tab;      /* diagnostic table (diag.h) */
	RTGINFO[0] = rtg_off ? 0 : RTG_MAGIC;   /* boot settings "P96 off": Mac.card's FindCard finds no card */
	if (rtg_off) puts_("[vecs] P96 Mac.card disabled by the boot settings: Workbench uses the chip set display\n");
	fill_screen(0x024);
	for (i = 0; i < 16; i++) { CIAA(i) = 0; CIAB(i) = 0; }
	par_write(0, 1, 0);                          /* the parallel port's lines, nothing on it: high */
	install_diag();
	/* DENISEID ($DFF07C): an OCS Denise has no ID register; the read returns the floating bus,
	 * which graphics' get_denise_id() (graphics/c/misc.asm) primes with an INTENA write of $0009 and
	 * then rejects (low nibble 9 = no id). A constant 0 here would read as ECS-hires + AGA Lisa
	 * (graphics/c/cpwrup.c), so present the OCS answer. Agnus: VPOSR id 0 (PAL OCS), $10 with an NTSC Agnus.
	 * AGA build: Lisa $00F8 (A1200; MemType 3 = 4x bandwidth) and Alice id $23 in VPOSR (vecs_service),
	 * the values WinUAE presents (custom.cpp DENISEID/VPOSR). BPLCON3/BPLCON4 get Lisa's reset
	 * meaning for programs that never write them (sprite colours from 16). */
	CW(0x07C) = chip_aga ? 0x00F8 : chip_ecs ? 0xFFFC : 0x0009;     /* ECS Denise 8373: $FC (WinUAE DENISEID) */
	if (chip_aga) { CW(0x106) = 0x0C00; CW(0x10C) = 0x0011; }
	chip_init();
	if (chip_ntsc) agnus_boot();
	mem_info.ram_n = (u32)ck_n;      /* the physical RAM ranges as reported */
	for (i = 0; i < (u32)ck_n; i++) { mem_info.ram_lo[i] = ck[2 * i]; mem_info.ram_sz[i] = ck[2 * i + 1]; }
	if (MREC->chip > 0x00200000u) chip_mask = MREC->chip - 2;
	mmu_enable();                  /* full tables: custom page read-only from here; writes trap into custom_write() */
	puts_("[vecs] MMU on: custom-chip writes trapped (D2), blitter emulated\n");
	add_fast_ram();                /* fast RAM is mapped now */
	rnd_alloc();                   /* room for the copper's moves of a frame, the renderer's tables */
	sig_alloc();                   /* the renderer's row signatures */
	mb_alloc();                    /* the M-bit collector's regions (chip.c mb_take) */
	joy_hook();                    /* joystick layer: lowlevel.library ReadJoyPort (adb.c) */
	rec_hook();                    /* program records at a program's start under the OS (vbr.c) */
	vbr_set(30, (u32)l6_handler);            /* level-6 autovector (VIA1 in GLUE A/UX mode) */
	if (have_hw) vbr_set(25, (u32)l6_handler);   /* level 1: VIA1 if GLUE stayed in classic mode */
	vbr_guard_low((volatile u32 *)0x00DFA000);   /* page 0 through its writable alias (chip.c) */
	{
		u32 na = super_fn(ks_aline, 1);   /* Kickstart's Line-A sites: the handler and its slot $28 on VBR 0 are in place */
		puts_("[vecs] Kickstart writes made Line-A sites: ");
		if (na == ~0u) puts_("--"); else hex(na, 2);
		puts_("\n");
	}
	super_fn(prot_set, 0);                   /* the last writes into the Kickstart and the code are done */
	VIA1[vIER] = 0x7f;
	VIA1[vIFR] = 0x7f;
	VIA1[vACR] = (u8)((VIA1[vACR] & 0x1f) | 0x40);   /* T1 free-running; T2 one-shot (keeps counting) */
	VIA1[vT2CL] = 0xff;            /* T2: free-running wall clock for via_elapsed() */
	VIA1[vT2CH] = 0xff;
	VIA1[vT1LL] = T1_LATCH;
	VIA1[vT1LH] = 0;
	VIA1[vT1CL] = T1_LATCH;
	VIA1[vT1CH] = 0;
	/* Starts the first Talk before any VIA1 interrupt is on (this runs in user mode at IPL 0). With T1 on first, a tick
	 * came inside adb_start, after astate and before the state lines; l6_handler goes by the shift register's flag,
	 * which qemu's autopoll had set, so adb_sr_int took the command as sent, moved the lines to ST_CMD itself, and
	 * adb_start's own ST_CMD was then no change: no transfer, no interrupt, ADB dead (seen in qemu under load). */
	adb_init();
	wait_init();
	VIA1[vIER] = 0xc4;             /* T1, shift register (ADB) */
	puts_("[vecs] level-6 vector installed, VIA1 T1 running; diagnostics hooks in\n");
}

/* ---- renderer ---- */
/* Device pixel for a 24-bit colour. Depth 24 (qemu bootinfo) and 32 are 32-bit xRGB; 16 is x1555;
 * 8 uses the RGB332 CLUT (clut_mode 1: set by the loader, or by clut_rgb332() here) else the Mac
 * standard CLUT (6x6x6 cube at 0..214 from white, black at 255); 4/2 use the loader's gray ramp
 * (clut_mode 2, 0 = black) else the Mac default (0 = white); 1 is Mac mono (1 = black). clut_inv: the entries of the
 * chips' module's own palette by colours of 5 bits a gun, while that is in the CLUT (chips/chips.c "colours on 8-bit video"), else 0. */
static const u8 *clut_inv;
static __attribute__((noinline, optimize("Os"))) u32 px16(u32 c) { return ((c >> 19 & 31) << 10) | ((c >> 11 & 31) << 5) | (c >> 3 & 31); }
u32 pix24(u32 c)
{
	u32 r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255, l;
	switch (fbdepth) {
	case 32: case 24: return c & 0x00FFFFFF;
	case 16: return px16(c);
	case 8:
		if (clut_inv) return clut_inv[px16(c)];
		if (clut_mode == 1) return (r >> 5) << 5 | (g >> 5) << 2 | (b >> 6);
		{       /* Mac standard 8-bit CLUT: cube 0..214 (no black), ramps 215..254, black 255 */
			u32 i = (5 - (r * 5 + 127) / 255) * 36 + (5 - (g * 5 + 127) / 255) * 6 + (5 - (b * 5 + 127) / 255);
			return i == 215 ? 255 : i;
		}
	}
	l = (r * 3 + g * 6 + b + 85) / 170;                    /* 0..15 */
	if (fbdepth == 4) return clut_mode == 2 ? l : 15 - l;
	if (fbdepth == 2) return clut_mode == 2 ? l >> 2 : 3 - (l >> 2);
	return l < 8;
}
static u32 pix(u16 c)                                      /* 12-bit Amiga colour */
{
	u32 hi = ((u32)(c & 0xF00) << 12) | ((u32)(c & 0x0F0) << 8) | ((u32)(c & 0x00F) << 4);
	return pix24(hi | (hi >> 4));
}

/* CLUT of the built-in video in 8-bit mode (clut_own). DAFB: write 0 to $F9800200 to
 * reset the index, then R,G,B bytes per entry to $F9800213 (Linux drivers/video/fbdev/macfb.c
 * dafb_setpalette; qemu hw/display/macfb.c); the index only restarts from 0, so entries 0..last
 * changed are written. Two states, chosen per frame in vecs_render:
 *   direct: the CLUT holds the Amiga palette and a framebuffer byte is the colour index. Exact
 *     24-bit colours for up to 256 colours, no palette lookup per pixel, and a palette change
 *     (LoadRGB, fades, colour cycling) costs 768 register writes instead of a redraw;
 *   frame CLUT: a frame whose palette changes below its first display line
 *     (copper gradients and splits, a second screen dragged into view) with at most 256 distinct
 *     colours in its shown indexes: the frame's first palette at its own indexes, each other colour
 *     in an index no line shows (xm_build), a line whose palette differs from the first maps its
 *     pixels through xm->map (only the changed indexes differ from their own) before the copy;
 *   mapped: 256 colours made from the frame's and the nearest entry per pixel, for what one CLUT cannot show:
 *     HAM, and frames whose palette changes take more colours than the CLUT has (chips/chips.c "colours on
 *     8-bit video"). Without the chips' module RGB332: 8 levels red and green, 4 blue. */
#define DAFB_RESET (*(volatile u32 *)0xF9800200)
#define DAFB_LUT   (*(volatile u8 *)0xF9800213)
static u32 *clut_cur;                   /* the CLUT's colours, in rtab; none (0) before rnd_alloc: each load is then a whole one */
static int clut_valid, clut_direct;
static u8 clut_332;                     /* clut_cur holds RGB332 (clut_load(0)) */
static __attribute__((noinline)) u32 rgb332(u32 i) { return ((i >> 5) * 255 / 7) << 16 | (((i >> 2) & 7) * 255 / 7) << 8 | ((i & 3) * 85); }
/* rgb: the 256 colours; 0: RGB332, made here (clut_rgb332 runs before rtab exists, vecs_init) */
static void clut_load(const u32 *rgb)
{
	u32 i, n = 256;
	clut_332 = !rgb;
	if (clut_valid) while (n && clut_cur[n - 1] == (rgb ? rgb[n - 1] : rgb332(n - 1))) n--;
	if (!n) return;
	DAFB_RESET = 0;
	for (i = 0; i < n; i++) {
		u32 c = rgb ? rgb[i] : rgb332(i);
		DAFB_LUT = (u8)(c >> 16); DAFB_LUT = (u8)(c >> 8); DAFB_LUT = (u8)c;
		if (clut_cur) clut_cur[i] = c;
	}
	clut_valid = clut_cur != 0;
}
/* the Chunky module's colours (chunky/chunky.c), whatever the CLUT holds: rgb the pixels' own, 0 RGB332 */
COLD void clut_set(const u32 *rgb) { clut_inv = 0; clut_valid = 0; clut_direct = rgb != 0; clut_load(rgb); }
static void clut_rgb332(void) { clut_inv = 0; if (!clut_valid || !clut_332) clut_load(0); }

/* The frame CLUT (above): clut its entries, ht a hash from a colour to its entry + 1 (0: none), m0 the index -> entry
 * map at the first display line, map the one of the line being drawn (xm_nd: its indexes that differ from their own;
 * 0: the line's indexes are its pixels), fl the free entries (xm_build), dl the xm_dn indexes the moves changed since
 * map was made (db: as bits), made when a line is drawn (xm_line; xm_fresh: map made this frame); with two playfields
 * fl then holds dpf_map's table and map in one for the first xm_two pixel values (xm_dpf; 0: not made); xum the indexes the
 * frame's lines can show (xm_used) */
static struct xmt *xm;                  /* behind rtab (rnd_alloc) */
static u8 xum[32];
static u32 xum_h, xum_p;                 /* of the indexes 32-63: those shown as half colours, those shown as their own (by line) */
static int xm_nd, xm_nd0, xm_ehb, xm_eh, xm_dn, xm_fresh, xm_two;      /* xm_ehb: the first display line has half colours; xm_eh: the line of map */
static u32 xm_key;                      /* xm_used: the setup of the line before (~0: none) */
static __attribute__((noinline, optimize("Os"))) u16 *xm_at(u32 v)
{
	struct xmt *x = xm;
	u32 h = (v * 2654435761u) >> 23;
	while (x->ht[h] && x->clut[x->ht[h] - 1] != v) h = (h + 1) & 511;
	return &x->ht[h];
}

/* an entry of the CLUT c with the border's colour v (black for a blanked one): the one shown last while it has it, 0 when there
 * is none. In the frame CLUT entry 0, COLOR00 of the first display line with the moves in it, need not be the border's:
 * Shadow of the Beast III sets a sky colour inside each line and black behind the window. With one palette for all lines entry 0
 * is it: Dungeons of Avalon II's COLOR00 is black at line $20 and brown from the window's top to its end. */
static __attribute__((noinline, optimize("Os"))) u32 bord_px(const u32 *c, u32 k, u32 v)
{
	u32 n = 1u << fbdepth;
	if (k < n && c[k] == v) return k;
	for (k = 0; k < n; k++) if (c[k] == v) return k;
	return 0;
}
static void put_px(u32 row, u32 x, u32 v)
{
	switch (fbdepth) {
	case 32: case 24: ((volatile u32 *)row)[x] = v; break;
	case 16: ((volatile u16 *)row)[x] = (u16)v; break;
	case 8: ((volatile u8 *)row)[x] = (u8)v; break;
	case 4: { volatile u8 *p = (volatile u8 *)row + (x >> 1); u32 s = (x & 1) ? 0 : 4; *p = (u8)((*p & ~(15 << s)) | (v << s)); break; }
	case 2: { volatile u8 *p = (volatile u8 *)row + (x >> 2); u32 s = 6 - 2 * (x & 3); *p = (u8)((*p & ~(3 << s)) | (v << s)); break; }
	default: { volatile u8 *p = (volatile u8 *)row + (x >> 3); u32 s = 7 - (x & 7); *p = (u8)((*p & ~(1 << s)) | (v << s)); break; }
	}
}
/* The renderer's tables (chips/chips.h struct rtab), in exec memory (rnd_alloc at resident init, cleared; the cartridge has no room for them).
 * None before that, at every start (cart_state clears rtab), and none when there is no memory: the renderer then
 * draws nothing (vecs_render). Behind them the frame CLUT (struct xmt, xm). Users with a per-pixel loop take a table's address
 * into a local first (a global pointer is loaded again after every byte store). */
static struct rtab *rtab;
const struct ch_ops *co;                /* the chips' module (chips/chips.c; bm_stub.c dv_stub_init), or 0 */
/* row_x0/row_x1: the columns of each row of the Mac screen that hold a display line. A line drawn narrower than
 * the one before in its row (a display window that shrinks, the screen behind a dragged one) gets the background
 * beside it, not what the wider line left there: with the chips' module what the row has there (chips/chips.c The
 * border), else bg. */
static void fill_span(u32 row, u32 xa, u32 xb, u32 v)
{
	u32 x;
	if (fbdepth == 8) { volatile u8 *d = (volatile u8 *)row; for (x = xa; x < xb; x++) d[x] = (u8)v; }
	else if (fbdepth >= 24) { volatile u32 *d = (volatile u32 *)row; for (x = xa; x < xb; x++) d[x] = v; }
	else for (x = xa; x < xb; x++) put_px(row, x, v);
}
static __attribute__((noinline)) void row_span(u32 rr, u32 row, u32 xa, u32 xb, u32 bg)   /* rr < MAXROWS; rtab */
{
	struct rtab *const T = rtab;
	u32 a, b;
	a = T->row_x0[rr]; b = T->row_x1[rr];
	if (a < xa) fill_span(row, a, xa < b ? xa : b, co ? co->row[rr][0] : bg);
	if (b > xb) fill_span(row, xb > a ? xb : a, b, co ? co->row[rr][1] : bg);
	T->row_x0[rr] = (u16)xa; T->row_x1[rr] = (u16)xb;
}
static u8 ovl_dirty;                    /* the status overlay's rows were filled: drawn whole again (ovl_draw) */
static __attribute__((optimize("Os"))) void fill_rows(u32 y0, u32 y1, u32 v)
{
	struct rtab *const T = rtab;                     /* none before rnd_alloc (vecs_init's fill): its rows clear */
	u32 y, b = fbdepth >> 3;                          /* bytes a pixel (24 bits: 4), 0 below 8 bits */
	if (!fb || !fbrow) return;
	ovl_dirty = 1;
	if (y1 > fbh) y1 = fbh;
	if (b == 3) b = 4;
	if (b == 1) v = (v & 0xFF) * 0x01010101u;          /* v as a long of whole pixels (fill_span takes its low pixel) */
	if (b == 2) v = (v & 0xFFFF) * 0x10001u;
	if (T) for (y = y0; y < y1 && y < MAXROWS; y++) T->row_x0[y] = T->row_x1[y] = 0;
	if (co) co->bd_rows(y0, y1, v);
	/* whole rows by MOVE16 lines (move16.h), else pixel by pixel */
	if (y0 < y1 && b && m16_fb(fb) && m16_fill(fb + y0 * fbrow, v, fbw * b, y1 - y0, fbrow)) return;
	for (y = y0; y < y1; y++) fill_span(fb + y * fbrow, 0, fbw, v);
}
/* rows of the Mac screen a frame of the renderer wrote (vecs_render): a full redraw puts the
 * background into the rows the frame before wrote and this one does not (a display that drops its
 * bitplanes or shrinks its window shows colour 0 there, not the last picture) */
static u32 rows_shown[MAXROWS / 32], rows_now[MAXROWS / 32];
static u32 *fld_sv;                     /* fld_take: the other field's values, last_sig first; none: 0 */
static void fill_px(u32 v)
{
	u32 i;
	if (fld_sv) *fld_sv = 0;                /* its rows are gone too */
	fill_rows(0, fbh, v);
	for (i = 0; i < MAXROWS / 32; i++) rows_shown[i] = 0;
}
static void fill_screen(u16 c12) { fill_px(pix(c12)); }

static int nplanes(u16 c0, u16 fm);
#define PL_DMA(c0, n) ((n) == 6 && ((c0) & 0x1000) ? 4 : (n))      /* the planes fetched of the n shown (nplanes): six of BPU 7 */
static const u8 bwsh[4] = { 0, 1, 1, 2 };        /* FMODE bits 1-0: bitplane fetches of 16 << n bits */
/* Copper interpreter (HRM: MOVE = IR1 bit 0 clear; WAIT = IR1 bit 0 set, IR2 bit 0 clear; SKIP
 * otherwise; COPJMP1 $088 / COPJMP2 $08A restart at COP1LC / COP2LC; the list ends with WAIT
 * $FFFF,$FFFE). The frame is executed once: every MOVE is recorded with the line it takes effect on,
 * then the renderer replays them line by line. A WAIT compares the low 8 bits of the beam's line
 * with its VP (HRM "Copper": the comparison is "greater than or equal"; V8 is not compared; with enable bits clear, cop_meet): a VP
 * at or below the line the copper is on is passed at once, as Turrican 3's WAIT $FE after its WAIT
 * $FF07 (its status panel below line 255 then starts on time). A WAIT that holds the copper until late
 * in a line (HP $D8 and up, after the last bitplane fetch) leaves it at the next line for the WAIT
 * after it: WAIT $FF,$DF and the like are how lists reach the lines past 255 (graphics
 * coppermover.asm do_wait, the extra WAIT(255, hwait)). A WAIT passed at once leaves the beam where
 * it was. Every instruction moves the beam on by its time (cop_lines): a list without WAITs (copper
 * chunky) reaches the line each of its moves is made on, and an instruction loop ends at the frame's last line
 * (frame_lines: 313 PAL, up to 2049 with VARBEAMEN; lines past 255 and 511 keep V8-V10 across a WAIT). */
/* The room for the moves and for those that act (struct cim), of both lists kept (below), taken at the start: a PAL or NTSC frame has
 * time for 17,684 instructions (113 words' cycles a line, 313 lines), so no list is cut off, and of its moves 4,092 can be ones that
 * act. Without fast RAM less, 61 KB with what lies behind them (rnd_alloc) */
#define CI_BIG 4096
#define EV_CHIP 4096
#define CI_CHIP 512
static struct cev *ev_buf;            /* read into a local (ev) by its users: a global pointer is loaded again at every use */
static u32 ev_max;                    /* none (0) before rnd_alloc */
/* Copper list reuse: copper_run reads a list again only when it may give other moves.
 * A list's moves and ci moves are kept (struct cslot) with the key they were read under: its address (cop_lc), COP2LC, the line it was started on and the cells
 * copper_run starts from (BPLCON0, FMODE, DDFSTRT/STOP, DIWSTRT/STOP, DMACON's bitplane DMA bits, the chip set: the
 * copper's beam time, cop_lines; COPCON's CDANG: where it halts, cop_low), and the frame's lines and colour clocks (frame_lines, beam_hcc: BEAMCON0 and the
 * totals, beam_set). The bytes the copper read (cl_range: up to CL_RN runs, from each start and jump) are watched by
 * the M-bit collector (chip.c mb_take, user MBU_COP; below 2 MB of chip RAM also the mirrors, which have descriptors
 * of their own; cl_pick looks at the pages of the list with the key at hand only): a page written since the last look drops
 * every kept list that reads it (cl_look: the look takes the page's bit for all of them at once), and so does a write found by the look right after a list was read (the list
 * may have been read before it). A list with the same key and no page written gives its moves again, with the
 * renderer's signatures of them (vecs_render: sig and esig, scr_sig's part; sok); the ci moves stay and are carried
 * out each frame as before (ci_apply reads their words when the beam reaches them). Two lists are kept, for programs
 * that switch between two every frame (graphics.library's interlaced views: COP2LC on the long and the short field's
 * list); the one not used last is replaced. They share the room of rnd_alloc: the first list's moves from its start, the
 * second's from its half on (ev_half, ci_half). A list with more than that (big) is always the first: read as the second one it is
 * read again as the first (copper_run), and the second is dropped (cl_kept) and not used while such a list is the
 * last one read (cl_pick). Without
 * the collector, without M bits (chip.c mbit_self) or with bit 2 of the diagnostic cell D_RND_BAND set, every
 * frame reads the list as before; so does a list that reads page 0, whose writes go through an alias while it is
 * write-protected (chip.c low_open, vbr.c vbr_guard_low), which leaves its own M bit clear. */
/* the renderer's line of 24-bit pixels (vecs_render, MAXW + 16 longs) and its line's sprite pixel colours (spc, MAXSP
 * bytes): behind the moves (rnd_alloc); none before that */
#define RGBL_N 2064
static u32 *rgbl;
static u8 *spc;

/* The copper's moves of a frame and the renderer's tables (rtab). A list that races the beam without WAITs (copper
 * chunky: Alien Breed 3D's view, 8438 moves a frame) needs more room than the cartridge has: fast RAM (exec
 * AllocMem, LVO -198: d0 size, d1 MEMF_PUBLIC | MEMF_FAST), else less of chip RAM (Memory Options Chip Only). The tables
 * (MEMF_PUBLIC | MEMF_CLEAR: fast RAM first, else chip RAM, as rsig) with the frame CLUT behind them. */
static u32 exec_alloc(u32 size, u32 req)
{
	register u32 d0 __asm__("d0") = size;
	register u32 d1 __asm__("d1") = req;
	register u32 a6 __asm__("a6") = *(volatile u32 *)4;
	__asm__ volatile("jsr -198(%%a6)" : "+d"(d0), "+d"(d1) : "a"(a6) : "a0", "a1", "memory", "cc");
	own_add(d0, size);                       /* the cartridge's own: in no save state (sav.c) */
	return d0;
}
static COLD void rnd_alloc(void)
{
	u32 m, t, n = sizeof(struct rtab) + sizeof(struct xmt);
#ifdef BLITCHECK
	{
		extern u32 bc_buf, bc_size;                      /* chip.c blit_check: the cross-check build's copies of D */
		bc_buf = exec_alloc(0x00100000u, 0x0001); bc_size = bc_buf ? 0x00100000u : 0;
		logf_("[blitcheck] cross-check build: \017 bytes for the copies at $\010\n", bc_size, bc_buf);
	}
#endif
#define ROOM(e, c) ((e) * sizeof(struct cev) + (c) * sizeof(struct cim) + RGBL_N * 4 + MAXSP + 2 * sizeof(struct cslot) + SPR_CQ)
	ev_half = EV_BIG / 2; ci_half = CI_BIG / 2;
	m = exec_alloc(ROOM(EV_BIG, CI_BIG), 0x0005);
	if (!m) { ev_half = EV_CHIP / 2; ci_half = CI_CHIP / 2; m = exec_alloc(ROOM(EV_CHIP, CI_CHIP), 0x0001); }
	t = exec_alloc(n, 0x10001);
	if (m) {
		cl_s = (struct cslot *)m; cl_s[0].ok = cl_s[1].ok = 0; cl_s[0].nr = cl_s[1].nr = 0; cl_s[0].big = 0;
		m += 2 * sizeof(struct cslot);
		ci = cl_s[0].ci = (struct cim *)m; m += 2 * ci_half * sizeof(struct cim); cl_s[1].ci = ci + ci_half;
		ev_buf = cl_s[0].ev = (struct cev *)m; m += 2 * ev_half * sizeof(struct cev); cl_s[1].ev = ev_buf + ev_half;
		ev_max = 2 * ev_half; ci_max = 2 * (int)ci_half - 5;
	}
	if (!t || !m) { puts_("[vecs] no memory for the renderer's tables: nothing drawn\n"); return; }      /* the moves of copper interrupts stay */
	logf_("[vecs] renderer's tables: \017 bytes at $\010, room for \017 moves at $\010\n", n, t, ev_max, ev_buf);
	rtab = (struct rtab *)t; clut_cur = rtab->clut; spr_sv = rtab->sv; spr_ent = rtab->ent; paula_mem(rtab->mq);
	xm = (struct xmt *)(rtab + 1);
	spr_cq = (u8 *)m; spr_cqm = SPR_CQ; m += SPR_CQ;           /* the lines kept for CLXDAT (sprite.c) */
	rgbl = (u32 *)m; spc = (u8 *)(m + RGBL_N * 4);
}

/* The words fetched a plane and line: one more than the units begun from DDFSTRT to DDFSTOP, a unit being 8 colour clocks (1 << res words), or one
 * fetch of 1 << bw words that takes more (HRM "Data Fetch"; WinUAE custom.cpp; Minimig agnus_bitplanedma.v). d: the start and the stop that count.
 * Bits 7-1 of the registers do, on OCS bits 7-2. A stop that the beam does not meet after the start, or past $D8, leaves the fetch to the hard stop at
 * $D8. Aladdin's $0100 is $00: six fetches of 64 pixels, not eight. From ECS on the start sets a flag that only a stop met on the line clears,
 * and the hard start is $18: a start below it, one at the stop, and a stop past the line's end ($E4 on: Super Street Fighter II, $30 to $F0, 7 fetches
 * of 64 pixels, scroll 0-63) fetch from there. VARBEAMEN, HARDDIS and super-hires switch the limits off. The photographs of
 * vAmigaTS Agnus/DDF/DDF hwstop1-5 show all of it, and an OCS start below $18: vecs_render, bsc */
static __attribute__((noinline, optimize("Os"))) int ddf_n(int *d, u16 ds, u16 de, u16 c0, int res, int bw)
{
	int m = chip_ecs ? 0xFE : 0xFC, s = ds & m, e = de & m, k = bw > res ? bw : res;
	if (!chip_ecs || !((CR(0x1DC) & 0x4080) || (c0 & 0x0040))) {
		if (chip_ecs && s <= 0xE2 && (s < 0x18 || s == e || e > 0xE2)) s = 0x18;
		if (e <= s || e > 0xD8) e = 0xD8;
	}
	d[0] = s; d[1] = e;
	return e < s ? 0 : (((e - s - 1) >> (3 + k - res)) + 2) << k;
}
/* Beam time of the copper (WinUAE custom.cpp generate_copper): it reads a word in each cycle of one
 * parity whose slot is free, 113 of the 227 colour clocks of a PAL line (half the beam's beam_hcc), so an instruction takes 4
 * colour clocks on a free bus. Bitplane fetches (create_cycle_diagram_table: per fetch block of
 * fetchstart cycles the order 8,4,6,2,7,3,5,1, 4,2,3,1 or 2,1 of the block's plane slots) take the
 * cycles of the even places, planes above half the slots: per block max(0, planes - slots / 2). Alien
 * Breed 3D's list (7 planes, FMODE 3, DDF $48-$88: 3 blocks, 9 cycles a line) has 104 instructions
 * per two lines, 113 - 9 = 104 copper cycles a line. cop_lines sets, for the lines outside ([0]) and
 * inside ([1]) the display window: the copper cycles of the line (ns), where they lie (a before the fetches, which start at
 * colour clock ds; nb blocks of blk clocks with f free cycles each) and the cycle from which a move shows only from the next
 * line (8 colour clocks, 16 lores pixels, before the window's right edge, DIWSTOP H / 2, the line's end when that is not met, as the
 * line began and not as a move within it sets it: a line has one value of each
 * register but the sprites' and a few colours (Moves within a line), and a move this late changes less of its line than it
 * leaves. Shadow of the Beast's sky: COLOR00 $678 at HP $40, 0 at HP $D0 of each line, DIWSTOP H $B0); plm likewise for the
 * registers of the planes and DMACON, from the start of the line's last fetch on, which they come too late for (Guardian's and
 * Project-X's plane pointers for the next line, moved before the window's right edge).
 * cop_at: the colour clock of the line's copper cycle s; cop_ix: the first cycle at or after colour clock h. Measured
 * in WinUAE 6.1.0 with lores of 4 to 6 planes and hires of 2 and 3, 32 WAITs each (bench/sprtest_winuae.py checks lores of 4 and
 * 5 planes): a MOVE whose second word is read
 * at colour clock c shows from lores pixel 2 c of Denise's counter, the one that DIWSTRT and SPRxPOS count in; a WAIT for HP h
 * takes two free cycles before the next instruction is read, the second from h - 2 on. */
static __attribute__((noinline, optimize("Os"))) u32 dma_set(u32 d, u32 v) { return (v & 0x8000 ? d | v : d & ~v) & 0x7FFF; }
/* DMACON as the frame begins: as the list's own moves left it in the frame before; with the copper's DMA off now or when the
 * list was read (ci_off) it made none. Shadow of the Beast III loads over its list so: a word there read as a move to DMACON
 * had the copper's DMA on, and the registers that garbage set were kept (BPLCON4: wrong sprite colours from then on). */
static __attribute__((noinline, optimize("Os"))) u32 dma_start(void)
{
	u32 d = dmacon;
	int i;
	if (!ci_off && (d & 0x0280) == 0x0280) for (i = 0; i < ci_n; i++) if (CI_REG(ci[i]) == 0x096) d = dma_set(d, *(volatile u16 *)ci[i].at);
	return d;
}
struct cop_ln { u32 ns, lim, plm; int a, ds, nb, blk, f; };
static struct cop_ln cop_l[3];                  /* [2]: a line that the CPU's next start ends (copper_run) */
/* the display window that DIWSTRT ds and DIWSTOP with DIWHIGH in bits 31-16 (DIW_E) give: lines, and lores pixels of Denise's counter;
 * he: a stop that the line does not meet after the start is its end */
struct diw { int vs, ve, hs, he; };
#define DIW_E(dh, de) ((u32)(dh) << 16 | (de))
static __attribute__((noinline, optimize("Os"))) void diw_at(struct diw *d, u16 ds, u32 e)
{
	int vs = ds >> 8, ve = (int)(e >> 8 & 0xFF), hs = ds & 0xFF, he = (int)(e & 0xFF);
	if (e >> 16 & DIWH_ON) { const u32 h = e >> 16; vs |= (h & 7) << 8; ve |= h & 0x700; hs |= h << 3 & 0x100; he |= h >> 5 & 0x100; }
	else { he |= 0x100; if (!(e & 0x8000)) ve |= 0x100; }
	if (he <= hs || he > 455) he = 456;
	d->vs = vs; d->ve = ve; d->hs = hs; d->he = he;
}
static struct diw cop_w;
static u32 cop_key;                             /* the registers cop_l is made from (line_cop); 0: copper_run's */
static __attribute__((noinline, optimize("Os"))) int cop_at(const struct cop_ln *l, int s)
{
	int q = s - l->a, n, w = l->blk > 8 ? l->blk - 8 : 0;      /* a wide block: its slots lie in the first 8 clocks */
	if (q < 0) return 2 * s;
	n = l->f ? q / l->f : l->nb;
	if (n < l->nb) {
		const int f = l->f - (w >> 1);
		q -= n * l->f;
		return l->ds + n * l->blk + (q < f ? (q * (l->blk - w) / f) & ~1 : l->blk - w + 2 * (q - f));
	}
	return l->ds + l->nb * l->blk + 2 * (q - l->nb * l->f);
}
static __attribute__((noinline, optimize("Os"))) u32 cop_ix(const struct cop_ln *l, int h)
{
	int q = h - l->ds, n, w = l->blk > 8 ? l->blk - 8 : 0;
	if (q < 0) return (u32)(h + 1) >> 1;
	n = q / l->blk;
	if (n < l->nb) {
		const int f = l->f - (w >> 1), b = l->blk - w;
		q -= n * l->blk;
		return (u32)(l->a + n * l->f + (q < b ? (q * f + b - 1) / b : f + ((q - b + 1) >> 1)));
	}
	return (u32)(l->a + l->nb * l->f + ((q - l->nb * l->blk + 1) >> 1));
}
static __attribute__((noinline, optimize("Os"))) void cop_lines(u16 c0, u16 fm, u16 ds, u16 de, u16 ws, u32 we, u16 dm)
{
	int res = (chip_ecs && (c0 & 0x0040)) ? 2 : (c0 & 0x8000) ? 1 : 0, bw = chip_aga ? bwsh[fm & 3] : 0;
	int fs = (16 << bw) >> (res + 1), np = PL_DMA(c0, nplanes(c0, fm)) - (fs < 8 ? fs : 8) / 2, d[2], i, nc = beam_hcc >> 1, nb = ddf_n(d, ds, de, c0, res, bw) >> bw;
	cop_key = 0;
	diw_at(&cop_w, ws, we);
	for (i = 0; i < 2; i++) {
		struct cop_ln *l = &cop_l[i];
		l->ds = d[0]; l->a = (d[0] + 1) >> 1; l->blk = fs; l->nb = 0; l->f = fs >> 1;
		if (i && (dm & 0x0300) == 0x0300 && nb && np > 0) { l->nb = nb; l->f -= np; }
		l->ns = (u32)(nc - l->nb * ((fs >> 1) - l->f));
		if ((int)l->ns < 4) l->ns = 4;
		l->lim = l->plm = cop_ix(l, (cop_w.he >> 1) - 8);
		if (d[1] > d[0]) l->plm = cop_ix(l, d[1]);
	}
}

static u32 cl_rs;                               /* copper_run: where the copper's run began (its start, the last jump) */
static __attribute__((noinline, optimize("Os"))) u32 cl_range(struct cslot *s, u32 hi, u32 to)
{
	u32 j, lo = cl_rs;
	cl_rs = to;
	if (!s || hi <= lo || s->nr > CL_RN) return to;
	if (lo < 0x1000) { s->nr = CL_RN + 1; return to; }            /* page 0: written through an alias while protected */
	for (j = 0; j < s->nr; j++)
		if (lo <= s->hi[j] && hi >= s->lo[j]) { if (lo < s->lo[j]) s->lo[j] = lo; if (hi > s->hi[j]) s->hi[j] = hi; return to; }
	if (s->nr == CL_RN) s->nr = CL_RN + 1;
	else { s->lo[s->nr] = lo; s->hi[s->nr++] = hi; }
	return to;
}
/* the pages of [lo, hi) taken (and their mirrors below 2 MB); a written one drops every kept list that reads a page of
 * the range; returns 1 then */
static __attribute__((noinline, optimize("Os"))) int cl_look(u32 lo, u32 hi)
{
	u32 cs = MREC->chip, top = cs < 0x00200000u ? 0x00200000u : cs, a, b, n = 0, j;
	int i;
	for (a = lo, b = hi; a < top; a += cs, b += cs) n += mb_take(MBU_COP, a, b, 0);
	if (!n) return 0;
	lo &= ~0xFFFu; hi = (hi + 0xFFFu) & ~0xFFFu;
	for (i = 0; i < 2; i++)
		for (j = 0; j < cl_s[i].nr && j < CL_RN; j++) if (cl_s[i].lo[j] < hi && cl_s[i].hi[j] > lo) cl_s[i].ok = 0;
	return 1;
}
/* the list for the key of these cells (cl_k): its pages looked at (both kept lists' when it is to be read), the kept
 * list with key k made the one in use (ev_buf, ci, ci_n; with the frame's progress as copper_run keeps it); without one
 * the list not used last is to be read (ok 0, its runs and signatures emptied); 0: no reuse */
static struct cop_s cop_sk[CJ_N];               /* the starts as the key has them */
static u8 cl_hit;                               /* cl_pick gave a kept list: copper_run reads none (vecs_render "Idle frames") */
static __attribute__((noinline, optimize("Os"))) struct cslot *cl_pick(u32 lc, u16 c0, u16 fm, u16 ds, u16 de, u16 ws, u32 we, u16 dm)
{
	struct cslot *s = 0;
	u32 *const k = cl_k;
	int i, j;
	u16 sr;
	cl_hit = 0;
	k[0] = lc; k[1] = cop_2lc(); k[2] = (u32)c0 << 16 | fm; k[3] = (u32)ds << 16 | de; k[4] = (u32)ws << 16 | (u16)we;
	k[5] = (u32)(dm & 0x0300) | (CR(0x02E) & 2) | (u32)chip_set << 2 | (we & 0xFFFF0000u); k[6] = (u32)frame_lines << 16 | beam_hcc; k[7] = 0;
	sr = sr_raise();                             /* a tick may begin a frame */
	for (k[8] = cop_sn, i = 0; i < (int)k[8]; i++) { cop_sk[i] = cop_s[i]; k[7] = ((k[7] ^ cop_s[i].lc) * 0x01000193u ^ ((u32)cop_s[i].line << 16 | cop_s[i].at)) * 0x01000193u; }
	sr_restore(sr);
	if (!mb_set || mbit_self != 1 || (rnd_band & 4)) {           /* the whole room for this list */
		cl_s[0].ok = cl_s[1].ok = cl_s[0].sok = 0; cl_s[0].bw = 1; ev_buf = cl_s[0].ev; cl_cur = 0; ev_max = 2 * ev_half; ci_max = 2 * (int)ci_half - 5;
		cl_s[0].top = 0;
		return 0;
	}
	for (i = 0; i < 2 && !s; i++) {             /* the one used last first: in a frame that does not change it is that */
		struct cslot *const c = i ^ cl_cur ? cl_s + 1 : cl_s;
		const u32 *a = c->key, *b = k;
		for (j = CL_K; *a++ == *b++; ) if (!--j) { s = c; break; }
	}
	/* the other list's pages wait until its key comes: what is written there meanwhile stays marked (chip.c mb_take) */
	for (i = 0; i < 2; i++) {
		struct cslot *const c = cl_s + i;
		if (!s || !s->ok || s == c) for (j = 0; c->ok && j < (int)c->nr; j++) cl_look(c->lo[j], c->hi[j]);
	}
	if (!s || (cl_rd != 0xFF && !s->ok)) { s = &cl_s[1 - (cl_rd != 0xFF ? cl_rd : cl_cur)]; s->ok = 0; s->top = 0; }     /* not a render's */
	if (!s->ok) {
		if (cl_s[0].big && s != cl_s) { s = cl_s; s->ok = 0; s->top = 0; }     /* the last one read took the second's room */
		s->nr = 0; s->sok = s->bw = 0;
	}
	__asm__ volatile("move.w %%sr,%0\n\tori.w #0x0700,%%sr" : "=d"(sr) :: "memory");   /* the tick's ci_apply */
	ev_buf = s->ev; ci = s->ci; cl_cur = s != cl_s; i = !cl_cur && cl_rd == 0xFF; ev_max = ev_half << i; ci_max = ((int)ci_half << i) - 5;
	if ((cl_hit = s->ok)) {
		if (ci_lc != k[0]) ci_done = 0;
		ci_lc = k[0]; ci_n = (int)s->cin; cop_c2 = s->c2;
		ci_go();
	} else ci_n = 0;
	__asm__ volatile("move.w %0,%%sr" :: "d"(sr) : "memory");
	return s;
}
static u8 cop_halt;                      /* the last list read ended at a move the copper may not make (cslot ok 2) */
/* The copper's waits with BFD 0 ([HRM] hard_2 "The Blitter Finished Disable Bit": it waits "until the beam counter comparison is
 * true and the blitter has finished"). For a blit of the list's own its end is worked out as the list is read (ci_put; cop_meet):
 * cop_be: line << 16 | colour clock, cop_b: $040-$05E as the list leaves them. For the CPU's: ci_w, a move behind such a WAIT has
 * bit 0 set in its reg (ci_apply), and the WAIT itself stands among the moves as one of BFD_V to BFD_R (chips/chips.c bf_hold) */
static HIBSS u16 cop_b[16];
static u32 cop_be;
static u8 ci_w;
/* a list read into s (n moves, its last run ending at pc): kept with its key when its runs were few enough and no page
 * of them was written meanwhile; the empty one of a copper that stands (pc 0: cop_idle) as well */
static __attribute__((noinline, optimize("Os"))) void cl_kept(struct cslot *s, u32 pc, u32 n)
{
	int ok;
	u32 j;
	cl_range(s, pc, 0);
	ok = (s->nr || !pc) && s->nr <= CL_RN && !cop_be;             /* its blits may go by registers of the program's */
	for (j = 0; j < CL_K; j++) s->key[j] = cl_k[j];
	s->n = n; s->cin = (u32)ci_n; s->c2 = cop_c2;
	for (j = 0; ok && j < s->nr; j++) if (cl_look(s->lo[j], s->hi[j])) ok = 0;
	s->ok = (u8)(ok ? 1 + cop_halt : 0);
	if (s == cl_s && (s->big = n >= ev_half || (u32)ci_n >= ci_half)) cl_s[1].ok = 0;     /* its moves lie over the second list's */
}

/* The first place of the beam from line, colour clock h on (line << 16 | h; line fl: none) that meets the comparison of a
 * WAIT or SKIP a, b with its enable bits VE (V7 always compared) and HE (HRM "Copper"); BFD 0: from
 * the end of the list's blit on.
 * A position past the line's end (WAIT $FF,$DE on a programmed beam of 114 colour clocks) counts as met there. */
static __attribute__((noinline, optimize("Os"))) u32 cop_meet(u32 a, u32 b, u32 line, u32 h, u32 fl)
{
	if (!(b & 0x8000)) {
		if (!(b & 1)) ci_w = 1;
		if (cop_be > (line << 16 | h)) { line = cop_be >> 16; h = (u16)cop_be; }
	}
	b |= 0x8000; a &= b;
	for (; line < fl; line++, h = 0) {
		u32 v = line << 8 & b & 0xFF00;
		if (v > a) break;
		if (v != (a & 0xFF00)) continue;
		if ((a & 0xFE) >= beam_hcc && beam_hcc > 0xE2) continue;       /* no such place on a line: met as the next one begins */
		if (h < (a & 0xFE)) h = a & 0xFE;
		do { if ((h & b) >= (a & 0xFE)) goto met; } while ((h += 2) < beam_hcc);
	}
met:
	return line << 16 | h;
}

/* the lowest register the copper may write, by the chip set and COPCON's CDANG (the comment above struct cim); a MOVE
 * below it halts the copper until the next frame */
static __attribute__((noinline, optimize("Os"))) u32 cop_low(void)
{
	if (CR(0x02E) & 2) return chip_ecs ? 0 : 0x040;
	return chip_ecs ? 0x03E : 0x080;
}
static u32 cop_n;                        /* the moves of the list read last (ev_buf) */
/* What the list in ev_buf wrote to the display registers and the colours up to line v, into the cells: for a list that no
 * render has kept (vecs_render's end), at its frame's end or when the copper stops. Else a list that ran between two renders
 * was lost: WHDLoad puts all registers back at a game's start and end by a list that runs once, the copper's DMA on for
 * a few lines (Ghouls 'n Ghosts, which leaves DDFSTRT, DDFSTOP and the modulos to it, had its planes slanted).
 * With them BPLxPT while BPLEN is off and SPRxPT to SPRxDATB while SPREN is off (when the list ends or stops): they hold what
 * was written last then, an armed sprite its bar on every line ([HRM] hard_4 "Manual Mode"). With the DMA on they do not: it moves
 * the pointers on ([HRM] hard_3: "once the data fetch begins, the pointers are continuously incremented") and writes SPRxPOS to
 * SPRxDATB itself; the list's values in the cells, where every frame begins, would show a picture no Amiga has. Not at the
 * frame's end either when the same list runs again, it writes them itself: they are left as they are with one a render kept */
static __attribute__((noinline, optimize("Os"))) void cop_keep(u32 v)
{
	const struct cev *e = ev_buf, *const end = e + cop_n;
	const u32 on = v == ~1u && ci_lc == CRL(0x080) ? ~0u : dmacon, d = cop_new & 1;
	u16 c3 = CR(0x106);
	if (!cop_new || ci_off || in_render) return;
	cop_new = 0;
	if (!d && (on & 0x0120) == 0x0120) return;
	while (e < end && e->line < cop_kl) e++;
	/* a move the beam's line put on to the next (copper_run: no place on it) was made */
	for (; e < end && (e->line <= v || (e->line == v + 1 && EV_LATE(*e))); e++) {
		u32 k = e->reg & 0x1FE;
		u16 w = e->val;
		if (k == 0x100) w = (u16)((w & ~2) | (CR(0x100) & 2));
		if (k - 0x0E0 < 0x20 ? !(on & 0x0100) : k - 0x120 < 0x60 ? !(on & 0x0020)
		    : d && (k - 0x08E < 8 || k == 0x098 || k - 0x100 < 0x10 || k - 0x180 < 0x40 || k == 0x1E4 || k == 0x1FC)) {
			if (k == 0x106) CW(0x106) = w; else custom_write(k, w);
		}
	}
	CW(0x106) = CON3_KEPT(c3, CR(0x106));       /* the colours' bank for these moves only: con3_see */
}
/* A move for ci_apply, at line, s cycles into it; at: its second word's address */
static __attribute__((noinline, optimize("Os"))) void ci_put(u32 line, u32 reg, u32 at, const struct cop_ln *l, u32 s)
{
	struct cim *m = &ci[ci_n];
	u32 v = *(volatile u16 *)at;
	if (ci_n < ci_max) { m->line = (u16)line; m->reg = (u16)(reg | ci_w | s << 9); m->at = at; ci_n++; ci_w = 0; }
	if (reg < 0x060) cop_b[(reg - 0x040) >> 1] = (u16)v;
	if ((v = blit_size(reg, v, cop_b[14]))) {
		v = blit_cc(cop_b[0], cop_b[1], v) + (u32)cop_at(l, (int)s);
		line += v / beam_hcc;
		if (line > frame_lines) line = frame_lines;                    /* behind the frame's last: a WAIT for it is not met */
		cop_be = line << 16 | ((v % beam_hcc + 1) & ~1u);
	}
}
static u32 copper_run(void)
{
	u32 lc = COP_LC(), pc = lc & chip_mask, c1 = cop_1 & chip_mask, c2 = cop_2lc() & chip_mask, n = 0, top = 0, sl = 0, fl, x, k;
	const struct cop_s *st, *st_e;              /* the CPU's next start in the frame, their end */
	u16 line, c0 = CR(0x100), fm = CR(0x1FC), ds = CR(0x092), de = CR(0x094), ws = CR(0x08E), dm = (u16)dma_start();     /* before cl_pick: the last list's moves */
	u32 we = DIW_E(CR(0x1E4), CR(0x090)), wlim = 0;
	int wl = -1;                                /* the line on which the window was moved, its lim */
	const struct cop_ln *L;
	struct cev *ev;
	struct cslot *s = 0;
	struct cim c1m[4], c3m;
	int n1, old = 0;
	const int new = ci_lc != lc;
	const u32 low = cop_low();
	for (k = 0; k < 4; k++) c1m[k].at = 0;
	c3m.at = 0;
	if (!ev_buf) return 0;                      /* before rnd_alloc */
	if (cl_rd != 0xFF && !cl_room()) { if (new) ci_n = 0; return 0; }      /* a render's list has all the room */
	if (ci_off || new) cop_new |= ci_off ? 3 : 1;
	ci_off = (dmacon & 0x0280) != 0x0280;
	if ((s = cl_pick(lc, c0, fm, ds, de, ws, we, dm))) {
		if (s->ok) { cop_halt = (u8)(s->ok - 1); n = s->n; goto out; }     /* the list kept (Copper list reuse) */
		top = s->top;
	}
	line = 0;
	st = cop_sk; st_e = st + cl_k[8];
	fl = st < st_e ? st->line + 1u : frame_lines;    /* the first line that this list does not come to; on the one of a start it runs to its place */
	cop_halt = 0;
	cl_rs = pc;
	ev = ev_buf;
	/* sl: copper cycles of the line gone; L: the line's figures (cop_lines) */
#define COP_L() (L = &cop_l[line >= cop_w.vs && line < cop_w.ve], L = line + 1u == fl && st < st_e ? cop_l[2] = *L, cop_l[2].ns = st->at, &cop_l[2] : L)
	cop_lines(c0, fm, ds, de, ws, we, dm);
	COP_L();
	/* the same list as before keeps the frame's progress (its earlier moves were applied already) */
	if (new) ci_done = 0;
	ci_rd |= 1; ci_next = 2 * (int)ci_half; ci_n = 0; ci_lc = lc;     /* a tick meanwhile carries out none */
	ci_w = 0; cop_be = 0; cop_b[0] = CR(0x040); cop_b[1] = CR(0x042); cop_b[14] = CR(0x05C);
again:
	while (n < ev_max && pc && pc <= chip_mask) {
		u16 a = *(volatile u16 *)pc, b = *(volatile u16 *)(pc + 2);
		pc += 4;
		sl += 2;
		if (sl > L->ns) { sl -= L->ns; if (++line >= fl) break; COP_L(); }      /* the second word may take the line's last cycle: still this line's */
		if (!(a & 1)) {
			u16 reg = (u16)(a & 0x1FE);
			if (reg < low) { cop_halt = 1; break; }     /* the copper halts (cop_low) */
			/* a plane register or DMACON behind the line's last fetch, any other but a sprite's from lim on: the next line's */
			x = (u32)(reg - 0x140) < 0x40 ? 0 : sl >= (line == wl ? wlim : L->lim) || (sl >= L->plm && (((u32)(reg - 0x0E0) < 0x2C && reg != 0x106) || reg == 0x096));
			if (n < top && !((ev[n].reg ^ reg) & 0x1FE) && b != ev[n].val) { b = ev[n].val; old = 1; }     /* made as the frame began, before the program changed it */
			for (k = n; k && ev[k - 1].line > line + x; k--) ev[k] = ev[k - 1];      /* in the order of the lines */
			ev[k].line = (u16)(line + x); ev[k].reg = (u16)(reg | x | sl << 9); ev[k].val = b;
			/* colours, pointers and the rest of $0A0 up: recorded only (most of a list) */
			if (reg >= 0x0DC && reg != 0x100 && reg != 0x1FC && reg != 0x1E4) {
				if (reg == 0x106) { c3m.line = line; c3m.reg = reg; c3m.at = pc - 2; }
				n++; continue;
			}
			if (reg >= 0x0A0 && reg < 0x0DC) {                                  /* audio: kept for ci_apply as well */
				ci_put(line, reg, pc - 2, L, sl);
				n++; continue;
			}
			/* a jump: the fetch under way is dropped and the pointer loaded, two cycles (WinUAE custom.cpp process_copper,
			 * Minimig agnus_copper.v RESET) */
			if (reg == 0x088 || reg == 0x08A) { pc = cl_range(s, pc, reg == 0x088 ? c1 : c2); sl += 2; continue; }
			n++;
			if (reg == 0x080) c1 = (c1 & 0xFFFF) | ((u32)b << 16);
			if (reg == 0x082) c1 = (c1 & 0xFFFF0000) | b;
			if (reg == 0x084) c2 = (c2 & 0xFFFF) | ((u32)b << 16);
			if (reg == 0x086) c2 = (c2 & 0xFFFF0000) | b;
			/* COP1LC and COP2LC as well: the registers keep what the list wrote, COP1LC for the next frame's start. Only the
			 * list's last move of each counts (its own COPJMP1, COPJMP2 use c1, c2 here) and is kept after the other moves:
			 * Brian the Lion moves COP1LC on every line and back to the start at the end */
			if ((u32)(reg - 0x080) < 8) { struct cim *m = &c1m[reg >> 1 & 3]; m->line = line; m->reg = reg; m->at = pc - 2; }
			else if (reg == 0x09C || reg == 0x09A || reg == 0x096 || reg == 0x09E || (reg >= 0x040 && reg < 0x080)) ci_put(line, reg, pc - 2, L, sl);
			if (reg == 0x100) c0 = b;
			else if (reg == 0x1FC) fm = b;
			else if (reg == 0x092) ds = b;
			else if (reg == 0x094) de = b;
			else if (reg == 0x08E || reg == 0x090 || reg == 0x1E4) {
				if (wl != line) { wl = line; wlim = L->lim; }
				if (reg == 0x08E) ws = b;
				we = reg == 0x1E4 ? DIW_E(DIWH(b), (u16)we) : reg == 0x090 ? b : (u16)we;
			}
			else if (reg == 0x096) dm = (u16)dma_set(dm, b);
			else continue;
			x = (u32)cop_at(L, (int)sl);         /* the line's cycles again with the new registers */
			cop_lines(c0, fm, ds, de, ws, we, dm);
			COP_L();
			sl = cop_ix(L, (int)x);
		} else {
			u32 h = (u32)cop_at(L, (int)sl);
			if (a == 0xFFFF && b == 0xFFFE) break;
			if (b & 1) {                                        /* SKIP: past the next instruction when met */
				if (cop_meet(a, b, line, h, line + 1) == (line << 16 | h)) pc += 4;
				continue;
			}
			if (h >= 0xD8) { line++; h = 0; sl = 0; COP_L(); }  /* the beam is on the next line by now */
			x = cop_meet(a, b, line, h, fl);
			if (x >> 16 != line) { line = (u16)(x >> 16); h = 0; sl = ~0u; COP_L(); }
			x = (u16)x > h ? cop_ix(L, (u16)x - 2) : 0;
			sl = (x > sl + 1 ? x : sl + 1) + 1;                 /* a WAIT's two cycles (cop_ix) */
			if (line >= fl) break;
			if (!(b & 0x8000)) {
				ev[n].line = line; ev[n].reg = (u16)(BFD_R | sl << 9); ev[n++].val = BFD_V;
				if (s) s->bw = 1;
			}
		}
	}
	if (st < st_e) {                            /* the CPU's next start */
		for (n1 = 0; n1 < 4; n1++) if (c1m[n1].at) { if (ci_n < ci_max) ci[ci_n++] = c1m[n1]; c1m[n1].at = 0; }
		if (ci_n < ci_max) { ci[ci_n].line = st->line; ci[ci_n].reg = CI_ST; ci[ci_n++].at = (u32)(st - cop_sk); }
		pc = cl_range(s, pc, st->lc & chip_mask & ~1u);
		if (st->lc & 1) c2 = pc; else c1 = pc;
		line = st->line; sl = st->at; cop_halt = 0;
		fl = ++st < st_e ? st->line + 1u : frame_lines;
		COP_L();
		goto again;
	}
#undef COP_L
	if (n >= ev_max || ci_n >= ci_max) {
		if (cl_rd != 0xFF) old = 1;           /* cut off beside a render's: read again behind it */
		else if (cl_cur) { cl_s[0].big = 1; return copper_run(); }     /* too long for the second: read as the first (cl_pick) */
	}
	for (n1 = 0; n1 < 4; n1++) if (c1m[n1].at) {               /* ci_max leaves room for them */
		if (ci_n && c1m[n1].line < ci[ci_n - 1].line) c1m[n1].line = ci[ci_n - 1].line;
		ci[ci_n++] = c1m[n1];
	}
	if (c3m.at && chip_aga) {                    /* BPLCON3's last move: con3_see */
		for (n1 = ci_n++; n1 && ci[n1 - 1].line > c3m.line; n1--) ci[n1] = ci[n1 - 1];
		ci[n1] = c3m;
	}
	cop_c2 = c2;
	if (s) cl_kept(s, pc, n);
	if (old) s->ok = 0;                         /* its next frame has the new ones */
	{
		const u16 sr = sr_raise();
		const int turn = ci_rd & 2;
		ci_rd = 0;
		if (!ci_off) ci_go();
		if (turn) ci_turn();
		sr_restore(sr);
	}
out:
	ev_new |= 1 << EV_BEAM;
	/* read as it begins to run: the moves the beam has passed are made with these values, whatever the program writes there from now on */
	if (new && s) for (s->top = 0, x = ci_frame == vbl_n ? vpos_c : 0; s->top < n && ev_buf[s->top].line <= x; ) s->top++;
	return cop_n = n;
}

/* Fast line writer for the common framebuffer depths: idx[] holds Amiga colour indexes for w
 * pixels, each drawn xs pixels wide. pal 0 (the Amiga palette in the CLUT, clut_direct; a HAM line made by
 * ham_line): idx[] holds the pixels, copied a long at a time. */
static void out_line(u32 rowa, int X0, int w, int xs, const u8 *idx, const u32 *pal)
{
	int x;
	rnd_rows++;
	if (fbdepth == 8) {
		volatile u8 *d = (volatile u8 *)rowa + X0;
		if (!pal) {
			if (xs == 2) for (x = 0; x < w; x++) { u16 c = idx[x]; *(volatile u16 *)d = (u16)(c | (c << 8)); d += 2; }
			else {
				/* the empty asm keeps each load apart from its store: GCC 16 fuses the plain copy into
				 * "move.l (a0)+,(0,a0,d4.l)", whose destination the 68k addresses with the already
				 * incremented a0 (the picture lands 4 pixels to the right) */
				const u32 *s = (const u32 *)(const void *)idx;
				volatile u32 *dl = (volatile u32 *)d;
				for (x = 0; x + 4 <= w; x += 4) { u32 v = *s++; __asm__("" : "+d"(v)); *dl++ = v; }
				for (; x < w; x++) { u32 v = idx[x]; __asm__("" : "+d"(v)); d[x] = (u8)v; }
			}
		}
		else if (xs == 2) for (x = 0; x < w; x++) { u8 c = (u8)pal[idx[x]]; d[0] = c; d[1] = c; d += 2; }
		else for (x = 0; x < w; x++) d[x] = (u8)pal[idx[x]];
	} else if (fbdepth == 32 || fbdepth == 24) {
		volatile u32 *d = (volatile u32 *)rowa + X0;
		if (xs == 2) for (x = 0; x < w; x++) { u32 c = pal[idx[x]]; d[0] = c; d[1] = c; d += 2; }
		else for (x = 0; x < w; x++) d[x] = pal[idx[x]];
	} else {
		for (x = 0; x < w; x++) { put_px(rowa, (u32)(X0 + x * xs), pal[idx[x]]); if (xs == 2) put_px(rowa, (u32)(X0 + x * xs + 1), pal[idx[x]]); }
	}
}

/* HAM lines are held in the framebuffer's own pixels, except where pix24 is no plain cut of each gun (the Mac's
 * standard CLUT, 4 bits a pixel and less): there in 24 bits, and converted on output. */
#define HAM_OS __attribute__((noinline, optimize("Os", "no-auto-inc-dec")))
static inline int ham_nat(void) { return fbdepth >= 16 || (fbdepth == 8 && clut_mode == 1); }
static HAM_OS u32 ham_px(u32 c) { return clut_inv ? px16(c) : ham_nat() ? pix24(c) : c; }      /* clut_inv: keys, to entries by hp_ham */
/* The same for a line of ham_px pixels, at any depth but 8 bits in the RGB332 CLUT (out_line). */
static HAM_OS void out_rgb(u32 rowa, int X0, int w, int xs, const u32 *c)
{
	int x, k;
	rnd_rows++;
	if (fbdepth == 32 || fbdepth == 24) {
		volatile u32 *d = (volatile u32 *)rowa + X0;
		for (x = 0; x < w; x++) for (k = 0; k < xs; k++) *d++ = c[x];
	} else if (fbdepth == 16) {
		volatile u16 *d = (volatile u16 *)rowa + X0;
		for (x = 0; x < w; x++) for (k = 0; k < xs; k++) *d++ = (u16)c[x];
	} else {
		for (x = 0; x < w; x++) for (k = 0; k < xs; k++) put_px(rowa, (u32)(X0 + x * xs + k), pix24(c[x]));
	}
}

/* Lines shown on more than one row (a 256-line display on 480 rows): the line's output pixels are
 * made once in RAM (line_px), then each row is a copy of them (row_put). Depths 8, 16 and 32 bits;
 * cap = room in buf. wd pixels from idx (through pal; pal 0: out_line) or rgb (HAM, ham_px), each xs
 * pixels wide. Returns the bytes, 0 when not done here. */
static __attribute__((noinline)) int line_px(u8 *buf, int cap, int wd, int xs, const u8 *idx, const u32 *rgb, const u32 *pal)
{
	int x, n = wd * xs, b = fbdepth == 8 ? 1 : fbdepth == 16 ? 2 : (fbdepth == 32 || fbdepth == 24) ? 4 : 0;
	if (!b || n * b > cap || (rgb && b == 1)) return 0;
	if (b == 1) {
		if (xs == 2) {
			u16 *d = (u16 *)(void *)buf;
			if (!pal) {
				/* four pixels a long: ABCD -> AABB CCDD (a long at any address: M68040 UM 7.3) */
				for (x = 0; x + 4 <= wd; x += 4) {
					u32 v = *(const u32 *)(const void *)(idx + x), h = v >> 16, l = v & 0xFFFFu;
					h = (h | h << 8) & 0x00FF00FFu; l = (l | l << 8) & 0x00FF00FFu;
					((u32 *)(void *)(d + x))[0] = h | h << 8; ((u32 *)(void *)(d + x))[1] = l | l << 8;
				}
				for (; x < wd; x++) { u32 c = idx[x]; d[x] = (u16)(c | c << 8); }
			}
			else for (x = 0; x < wd; x++) { u32 c = (u8)pal[idx[x]]; d[x] = (u16)(c | c << 8); }
		} else for (x = 0; x < wd; x++) buf[x] = (u8)pal[idx[x]];
		return n;
	}
	for (x = 0; x < wd; x++) {
		u32 v = rgb ? rgb[x] : pal[idx[x]];
		if (b == 2) {
			*(u16 *)(void *)buf = (u16)v; buf += 2; if (xs == 2) { *(u16 *)(void *)buf = (u16)v; buf += 2; }
			continue;
		}
		*(u32 *)(void *)buf = v; buf += 4; if (xs == 2) { *(u32 *)(void *)buf = v; buf += 4; }
	}
	return n * b;
}
/* super-hires shown 2:1: every other pixel of a line, n kept (8-bit video with the chips' module: mixed in pairs, chips/chips.c mx_dec) */
static __attribute__((noinline)) void dec8(u8 *L, int n) { const u8 *s = L; for (; n > 0; n--) { *L++ = *s; s += 2; } }
static __attribute__((noinline)) void dec32(u32 *L, int n) { const u32 *s = L; for (; n > 0; n--) { *L++ = *s; s += 2; } }
/* n bytes to the framebuffer at dst (row_move, below; vecs.h) */
static void row_put(u32 dst, const u8 *src, int n) { row_move(dst, (u32)src, (u32)n); }

/* Hold-and-modify (HRM "Hold-And-Modify Mode"; AGA: WinUAE drawing.cpp decode_ham_pixel_aga_fast).
 * HAM6: planes 5,6 are the control bits (00 palette 0-15, 01 blue, 10 red, 11 green), the 4 data
 * bits go to both nibbles of the gun. HAM8: planes 1,2 are the control bits, the 6 data bits (planes
 * 3-8) index colours 0-63 or replace the gun's top 6 bits. The colour is held along the line from
 * its first fetched pixel, starting at the border colour. idx[] is after the BPLAM XOR.
 * As in Minimig's denise_hamgenerator.v a pixel keeps the guns it does not name and sets the one it does: an AND and
 * an OR by the pixel's value, from two tables in ham_px pixels. rtab's pal is the OR (control 00: the palette, the AND
 * 0), t4 the AND; t4[0] is 0, so ecs_shres_line makes its own table again. all 0: only the palette changed. */
static HAM_OS void ham_tab(const u32 *p24, int ham8, int all)
{
	u32 *const set = rtab->pal, *const keep = rtab->t4;
	u32 i, j, v;
	if (all) for (i = 0; i < 256; i++) {
		u32 k = ham8 ? i & 3 : (i >> 4) & 3, sh = k == 1 ? 0 : k == 2 ? 16 : 8;
		set[i] = ham_px((ham8 ? i & 0xFC : (i & 15) * 17) << sh);
		keep[i] = k ? ham_px(0xFFFFFF & ~((ham8 ? 0xFCu : 0xFFu) << sh)) : 0;
	}
	if (ham8) for (i = 0; i < 64; i++) set[i << 2] = ham_px(p24[i]);
	else for (i = 0; i < 16; i++) for (v = ham_px(p24[i]), j = i; j < 256; j += 64) set[j] = v;
}
/* n pixels to out, or with out 0 to idx itself, a byte each (RGB332) */
static __attribute__((noinline)) void ham_line(u8 *idx, int n, u32 *out)
{
	const u32 *const set = rtab->pal, *const keep = rtab->t4;
	u32 c = set[0], v;
	if (out) for (; n > 0; n--) { v = *idx++; c = (c & keep[v]) | set[v]; *out++ = c; }
	else for (; n > 0; n--) { v = *idx; c = (c & keep[v]) | set[v]; *idx++ = (u8)c; }
}

_Static_assert(RGBL_N == MAXW + 16 && (EV_CHIP * 6) % 4 == 0 && sizeof(struct cslot) % 4 == 0 && sizeof(struct rtab) % 4 == 0,
               "rgbl, xm, the tables behind one another (rnd_alloc)");

/* Planar -> chunky, 32 pixels at a time: a long of each plane (from planes on: 0), transposed as a bit matrix by 5 rounds of merges. A merge swaps a bit of
 * the long's number with a bit of the bit position: plane bits 0, 1, 2 with position bits 0, 1, 2
 * (the pixel in its byte), then the pixel's bits 1, 0 (now in the long's number) with position
 * bits 4, 3 (its byte). Longs that start as 0 (above the planes taken: up to 2 planes 2-7, up to
 * 4 planes 4-7) stay 0 through the rounds before the one that copies into them. n8 bytes from each base, rounded up to 4 (the line buffers
 * have room for it). */
#define C2P_MRG(a, b, s, m) do { u32 t_ = (((a) >> (s)) ^ (b)) & (m); (b) ^= t_; (a) ^= t_ << (s); } while (0)
#define C2P_SPL(a, b, s, m) do { (b) = ((a) >> (s)) & (m); (a) &= ~((m) << (s)); } while (0)
#define c2p_zero ((const volatile u32 *)MM_ZERO_PAGE)     /* the planes not taken: 64 longs of 0 */
static __attribute__((noinline)) void c2p_line(u32 *out, const u32 *base, int planes, int n8, u32 x32)
{
	const volatile u32 *q[8];
	int i, p, n = (n8 + 3) >> 2;
	for (p = 0; p < 8; p++) q[p] = c2p_zero;
	for (p = 0; p < planes; p++) q[p] = (const volatile u32 *)base[p];
	for (i = 0; i < n; i++) {
		u32 a0 = q[0][i], a1 = q[1][i], a2, a3, a4, a5, a6, a7;
		C2P_MRG(a0, a1, 1, 0x55555555u);
		if (planes <= 2) { C2P_SPL(a0, a2, 2, 0x33333333u); C2P_SPL(a1, a3, 2, 0x33333333u); }
		else {
			a2 = q[2][i]; a3 = q[3][i];
			C2P_MRG(a2, a3, 1, 0x55555555u);
			C2P_MRG(a0, a2, 2, 0x33333333u); C2P_MRG(a1, a3, 2, 0x33333333u);
		}
		if (planes <= 4) {
			C2P_SPL(a0, a4, 4, 0x0F0F0F0Fu); C2P_SPL(a1, a5, 4, 0x0F0F0F0Fu); C2P_SPL(a2, a6, 4, 0x0F0F0F0Fu); C2P_SPL(a3, a7, 4, 0x0F0F0F0Fu);
		} else {
			a4 = q[4][i]; a5 = q[5][i]; a6 = q[6][i]; a7 = q[7][i];
			C2P_MRG(a4, a5, 1, 0x55555555u); C2P_MRG(a6, a7, 1, 0x55555555u);
			C2P_MRG(a4, a6, 2, 0x33333333u); C2P_MRG(a5, a7, 2, 0x33333333u);
			C2P_MRG(a0, a4, 4, 0x0F0F0F0Fu); C2P_MRG(a1, a5, 4, 0x0F0F0F0Fu); C2P_MRG(a2, a6, 4, 0x0F0F0F0Fu); C2P_MRG(a3, a7, 4, 0x0F0F0F0Fu);
		}
		C2P_MRG(a0, a2, 16, 0x0000FFFFu); C2P_MRG(a1, a3, 16, 0x0000FFFFu); C2P_MRG(a4, a6, 16, 0x0000FFFFu); C2P_MRG(a5, a7, 16, 0x0000FFFFu);
		C2P_MRG(a0, a1, 8, 0x00FF00FFu); C2P_MRG(a2, a3, 8, 0x00FF00FFu); C2P_MRG(a4, a5, 8, 0x00FF00FFu); C2P_MRG(a6, a7, 8, 0x00FF00FFu);
		out[0] = a7 ^ x32; out[1] = a3 ^ x32; out[2] = a6 ^ x32; out[3] = a2 ^ x32;
		out[4] = a5 ^ x32; out[5] = a1 ^ x32; out[6] = a4 ^ x32; out[7] = a0 ^ x32;
		out += 8;
	}
}

/* A plane's row moved by whole pixels: the longs o[0, m), bit i of them bit i + d of the words s (nw 16-bit words),
 * 0 outside of these; o[-1] is written too. Returns o. */
static __attribute__((noinline)) u32 pl_shift(u32 *o, const volatile u32 *s, int nw, int d, int m)
{
	int i, x = d >> 5, n = (nw - 1) >> 1, l = d & 31, r = 31 - l;
	u32 a = 0, b, last = s[n];
	if (nw & 1) last &= 0xFFFF0000u;
	for (i = -1; i < m; i++, x++) {
		b = (u32)x < (u32)n ? s[x] : x == n ? last : 0;
		o[i] = a << l | (b >> 1) >> r;
		a = b;
	}
	return (u32)o;
}

/* The c2p shortcut (diag.h struct dx_c2p, docs/cartridge.md "c2p shortcut"): a program's
 * chunky-to-planar routine made a Line-A site ($A800, cart.S aline_hook) hands its chunky buffer here instead of
 * writing the planes. c2p_call copies it into the record of the planes it was given (the oldest record when none has
 * them) at the interrupted IPL, then numbers the copy; the renderer takes a line's pixels from the copy of the record
 * whose planes the line's plane pointers lie in at one offset (c2p_at), and draws such a line when the copy is newer
 * than the one it drew. The planes keep what they held: a program that draws into them after the routine is not
 * for this (the lines of the copy show the copy). */
static struct dx_c2p *c2p_t;
static u32 c2p_gen, c2p_n, c2p_x0;
static u8 c2p_fresh;
COLD u32 c2p_site(u32 pc, struct dx_c2p *t)
{
	c2p_t = 0;
	if ((t && ((u8)(t->depth - 1) > 7 || (u8)(t->nrec - 1) >= DX_C2P_REC)) || !aline_site(pc, t ? 0xA800 : 0)) return 0;
	c2p_t = t;
	return 1;
}
static u32 c2p_pl(const struct dx_c2p *t, u32 s, u32 p, u32 po) { return ((t->pstep ? s + p * t->pstep : ((const u32 *)s)[p]) + po) & chip_mask; }
/* a value of the context at x (struct dx_c2p_val), or v when the table names none */
static u32 c2p_val(const struct dx_c2p_val *f, u32 x, u32 v)
{
	x += (u32)(s32)f->off;
	return !f->size ? v : (f->size == 2 ? *(const volatile u16 *)x : *(const volatile u32 *)x) << f->shl;
}
/* cart.S aline_hook: a call of the routine at pc (its entry); 0 taken (the caller goes on at the routine's RTS), else
 * the address the routine goes on at, every register as at its entry (t->tramp: the context's test failed, or the
 * copy it names is larger than a record holds) */
__attribute__((optimize("Os"))) u32 c2p_call(u32 sr, const u32 *r, u32 pc)
{
	struct dx_c2p *t = c2p_t;
	struct dx_c2p_rec *q, *o;
	u32 s, d, y, p, w, h, ck, po = 0, x, m, xf = 0, yf = 0;
	if (!t) return 0;
	w = t->w; h = t->h; ck = r[t->rck];
	if (t->cbase) {
		x = (t->cbase > 16 ? pc : r[t->cbase - 1]) + (u32)t->cofs;
		m = *(const volatile u8 *)(x + (u32)(s32)t->cif);
		if ((m & t->cmask) != t->cval) goto no;
		xf = (m & t->cxm) != 0; yf = (m & t->cym) != 0;
		ck = c2p_val(&t->ck, x, ck); w = c2p_val(&t->cw, x, w); h = c2p_val(&t->ch, x, h); po = c2p_val(&t->cpo, x, 0);
		if (!w || !h || w > t->w || h << yf > t->h || (w & 15)) goto no;
	}
	s = r[t->rpl]; d = c2p_pl(t, s, 0, po);
	for (q = o = t->rec; q < t->rec + t->nrec && q->pl[0] != d; q++) if (q->gen < o->gen) o = q;
	if (q == t->rec + t->nrec) q = o;
	for (p = 0; p < t->depth; p++) q->pl[p] = c2p_pl(t, s, p, po);
	q->w = (u16)w; q->h = (u16)(h << yf);
	__asm__ volatile("move.w %0, %%sr" :: "d"((u16)((sr & 0x0700) | 0x2000)) : "memory");
	for (y = 0, s = ck, d = (u32)q->buf; y < h; y++, s += t->cmod ? t->cmod : w >> xf, d += w) {
		if (xf) for (p = 0; p < w; p += 4) {                  /* each pixel twice */
			u32 v = *(const volatile u16 *)(s + p / 2);
			*(volatile u32 *)(d + p) = (v & 0xFF00) * 0x10100u | (v & 0xFF) * 0x101u;
		}
		else if (!m16_copy(d, s, w)) for (p = 0; p < w; p += 4) *(volatile u32 *)(d + p) = *(const volatile u32 *)(s + p);
		if (yf) { d += w; if (!m16_copy(d, d - w, w)) for (p = 0; p < w; p += 4) *(volatile u32 *)(d + p) = *(const volatile u32 *)(d - w + p); }
	}
	q->gen = ++c2p_gen;
	t->calls++;
	return 0;
no:
	t->skipped++;
	return t->tramp;
}
/* the copy's pixels from its first one on a line (c2p_n bytes up to the row's end; c2p_x0: line pixels before it,
 * those left of the record's first byte on its row), 0: no record holds the line */
static __attribute__((noinline, optimize("Os"))) const u8 *c2p_at(const u32 *pt, int planes)
{
	const struct dx_c2p *t = c2p_t;
	const struct dx_c2p_rec *q;
	s32 o, r, b = t ? (s32)t->bpr : 0;
	u32 c;
	int p;
	if (!t || planes != t->depth) return 0;
	for (q = t->rec; q < t->rec + t->nrec; q++) {
		o = (s32)((pt[0] & chip_mask) - q->pl[0]);
		for (p = 1; p < planes && (s32)((pt[p] & chip_mask) - q->pl[p]) == o; p++) ;
		if (p < planes || !q->w || o < -b) continue;
		r = o < 0 ? -1 : o / b;
		c = (u32)(o - r * b) * 8; c2p_x0 = 0;
		if (c >= q->w) { r++; c2p_x0 = (u32)b * 8 - c; c = 0; }      /* the line starts left of the row's copy */
		if (r < 0 || r >= q->h) continue;
		c2p_fresh = q->gen != q->shown;
		c2p_n = q->w - c;
		return q->buf + (u32)r * q->w + c;
	}
	return 0;
}
/* the fetch's longs i0 on of a line from a c2p copy: line pixels [c2p_x0, c2p_x0 + c2p_n) from cl (c2p_at), the
 * 32-pixel groups either side that it does not cover from the planes (c2p_line) */
static __attribute__((noinline)) void c2p_cl(u32 *raw32, const u32 *base, int planes, int n8, int i0, const u8 *cl, u32 x32)
{
	u32 nb = (u32)((n8 + 3) >> 2) * 32, o = (u32)i0 * 32, lo = c2p_x0, hi = lo + c2p_n, b2[8], k;
	u32 g = (lo + 31) >> 5, gh = hi >> 5, ge = (o + nb) >> 5;
	if (hi <= o || lo >= o + nb) { c2p_line(raw32 + 8 * i0, base, planes, n8, x32); return; }
	if (g > (u32)i0) c2p_line(raw32 + 8 * i0, base, planes, (int)(g - (u32)i0) * 4, x32);
	if (gh < ge) {
		for (k = 0; k < (u32)planes; k++) b2[k] = base[k] + (gh - (u32)i0) * 4;
		c2p_line(raw32 + 8 * gh, b2, planes, (int)(ge - gh) * 4, x32);
	}
	for (k = lo > o ? lo : o, nb = hi < o + nb ? hi : o + nb; k < nb; k += 4) raw32[k >> 2] = *(const u32 *)(cl + k - lo) ^ x32;
}
/* A program record's c2p routine (diag.h struct rc_c2p; docs/bootmenu.md "Program records"): from the takeover on
 * (vbr.c rec_take: c2p_rec) the tick looks for its first bytes in the program's RAM around the code it runs: the
 * 32 KB block of the interrupted PC and the two on each side, one block a tick, each again after 2 s while the
 * routine is not found (code loaded later), so a copy of the file in a loader's buffer, far from the code that runs,
 * is not taken. The first match becomes the site (c2p_site), with its first instructions and a jump to the rest as
 * the place a call not taken goes on at; the return (c2p_rec(0)) takes the site back. */
#define CS_BLK 0x8000u
#define CS_N   16
static struct rc_c2p *c2p_rc;
static u32 c2p_rc_at, cs_blk[CS_N], cs_when[CS_N];
static u8 cs_i;
COLD void c2p_rec(struct rc_c2p *c)
{
	u32 i;
	if (c2p_rc_at) {
		c2p_site(c2p_rc_at, 0);
		logf_("[vecs] c2p routine at $\010: the site taken back, \017 calls taken, \017 not\n", c2p_rc_at, c2p_rc->t.calls, c2p_rc->t.skipped);
	}
	c2p_rc = c; c2p_rc_at = 0;
	for (i = 0; i < CS_N; i++) cs_blk[i] = 0;
}
static COLD void c2p_place(u32 a)
{
	struct rc_c2p *c = c2p_rc;
	u32 i, j = a + c->tlen;
	c->t.tramp = 0;
	if (c->tlen) {
		for (i = 0; i < c->tlen / 2u; i++) c->tramp[i] = (u16)(c->sig[2 * i] << 8 | c->sig[2 * i + 1]);
		c->tramp[i++] = 0x4EF9; c->tramp[i++] = (u16)(j >> 16); c->tramp[i] = (u16)j;
		c->t.tramp = (u32)c->tramp;
	}
	if (!c2p_site(a, &c->t)) { logf_("[vecs] c2p routine at $\010: no site there\n", a); c2p_rc = 0; return; }
	c2p_rc_at = a;
	logf_("[vecs] c2p routine of the program record at $\010: a site\n", a);
}
COLD void c2p_seek(u32 pc)
{
	static const signed char near[5] = { 0, -1, 1, -2, 2 };
	struct rc_c2p *c = c2p_rc;
	u32 b, a, e, i, k, s0, n = c->nsig;
	if (c2p_rc_at || !vecs_prog_ram(pc)) return;
	s0 = (u32)c->sig[0] << 24 | (u32)c->sig[1] << 16 | (u32)c->sig[2] << 8 | c->sig[3];
	for (k = 0; k < 5; k++) {
		b = (pc & ~(CS_BLK - 1)) + (u32)(near[k] * (s32)CS_BLK);
		if (!vecs_exec_ram(b) || !vecs_exec_ram(b + CS_BLK - 1)) continue;
		for (i = 0; i < CS_N && (cs_blk[i] != b || frames_c - cs_when[i] > 100); i++) ;
		if (i < CS_N) continue;
		cs_blk[cs_i] = b; cs_when[cs_i] = frames_c; cs_i = (u8)((cs_i + 1) % CS_N);
		for (a = b, e = b + CS_BLK - (vecs_exec_ram(b + CS_BLK + 3) ? 0 : 4); a < e; a += 2) {
			if (*(const volatile u32 *)a != s0 || !vecs_prog_ram(a) || !vecs_prog_ram(a + n - 1)) continue;
			for (i = 4; i < n && *(const volatile u8 *)(a + i) == c->sig[i]; i++) ;
			if (i == n) { c2p_place(a); return; }
		}
		return;
	}
}

/* Dual playfield (HRM "Dual-Playfield Mode"; AGA: BPLCON3 PF2OF; WinUAE drawing.cpp gen_pfield_tables,
 * decode_denise_specials): playfield 1 = planes 1, 3, 5, 7 (colours 0-7, AGA 0-15), playfield 2 =
 * planes 2, 4, 6, 8 (colours 8-15; AGA: + PF2OF, BPLCON3 bits 12-10: 0, 2, 4, 8, 16, 32, 64, 128),
 * playfield 1 in front unless PF2PRI (BPLCON2 bit 6), a zero pixel transparent. OCS/ECS: where the
 * playfield in front has priority code PFxP 5-7, its non-zero pixels show colour 0. AGA: BPLCON4 BPLAM is applied to
 * both last, the pixels of colour 0 too (WinUAE drawing.cpp decode_pixel_aga; Minimig denise.v clut_data). Fetched pixel ->
 * colour register, for the line's BPLCON2 to BPLCON4. */
static const u8 *dpf_map(u16 c2, u16 c3, u16 c4)
{
	u8 *const t = rtab->dpf;
	static u32 key = 0xFFFFFFFF;
	static const u8 ofs[8] = { 0, 2, 4, 8, 16, 32, 64, 128 };
	u32 k = (u32)(c2 & 0x7F) | (c4 & 0xFF00u) | ((u32)(c3 & 0x1C00) << 8) | ((u32)chip_set << 24), i;
	if (k == key) return t;
	key = k; xm_two = 0;
	for (i = 0; i < 256; i++) {
		u32 a = (i & 1) | ((i >> 1) & 2) | ((i >> 2) & 4) | ((i >> 3) & 8);
		u32 b = ((i >> 1) & 1) | ((i >> 2) & 2) | ((i >> 3) & 4) | ((i >> 4) & 8), v, code;
		int f2 = (c2 & 0x40) ? b != 0 : (a == 0 && b != 0);
		if (f2) { v = b + (chip_aga ? ofs[(c3 >> 10) & 7] : 8u); code = (c2 >> 3) & 7; }
		else { v = a; code = c2 & 7; }
		if (!chip_aga && (f2 ? b : a) && code >= 5) v = 0;
		t[i] = (u8)(chip_aga ? v ^ (c4 >> 8) : v);
	}
	return t;
}

/* Render policy (dirty lines): a full redraw when the display setup changes (copper moves or the
 * display/colour registers), but for a new buffer (line_f); otherwise only the rows under the pointer's old and new position, and the lines whose bitplane
 * bytes the CPU or a blit changed: the 68040 sets M in a page descriptor at the
 * first write through the page (M68040 UM 3.2.2.3), so each frame the M bits of the chip RAM pages
 * under the displayed plane rows are taken through the M-bit collector (chip.c mb_take, user MBU_RND, every page once
 * a frame, and its mirrors below 2 MB), and a line with a plane row in a written page is drawn when
 * that row's signature (struct rsig, 32 bits per line and plane) changed: a page of a 40-byte plane
 * holds 102 lines, one CPU-drawn byte redraws one. A line drawn for another reason, or in a full
 * frame, takes no signature: its signatures are marked unknown (rsig ok) when its page was
 * written, and the next write into it draws the line once. A new line layout (sig, the field:
 * map_key) makes every signature unknown. Without room for the frame's lines in struct rsig every line is drawn
 * each frame. Without M bits (the start's self-check failed: chip.c mbit_self not 1), or with the diagnostic cell D_RND_BAND
 * set (A/B on the Quadra): the lines in the ranges the blits wrote (dr_lo/dr_hi from chip.c: 32, further ones
 * joined into the last, which then spans much that no blit wrote) and a rolling band of every 64th line instead (CPU writes to bitplanes
 * show within 64 frames), not a whole-screen redraw once a second, which stalled everything for
 * one long frame. */
static u32 last_sig, roll;
#define FLD_N (27u + MAXROWS / 32)              /* longs of fld_v */
u32 rnd_band;                                   /* diag.h D_RND_BAND: bit 0 the rolling band, also with M bits; bit 1 no reuse for scrolling; bit 2 no copper list reuse;
                                                * bit 3 no idle frames; bit 4 a new buffer drawn whole (line_f); bit 5 the blits' ranges with M bits too;
                                                * bit 6 a render is not left for an interrupt (A render beside the program) */
u32 rnd_mpages, rnd_mlines;                     /* diag.h D_RND_MPAGES, D_RND_MLINES: written pages found, lines they drew */
u32 rnd_scroll, rnd_scrrows;                    /* diag.h D_RND_SCROLL, D_RND_SCRROWS: frames reused for scrolling, rows moved */
#define PG_BITS 2048                            /* chip RAM pages (8 MB) */
#define PL_MAX 256                              /* pages a line layout shows, listed (struct rsig pl) */
/* a displayed line of a frame whose display changed, for the next frame's reuse (scr_move, "Scrolling") */
struct lrec {
	u32 o, k;                                   /* first shown pixel: plane 0's bit address (8 x byte + skip); the mapping's key */
	u32 kn;                                     /* the key without where the planes lie to each other (line_f) */
	s32 a;                                      /* bits plane 0's rows move on per line */
	u16 ox, wm;                                 /* first Mac column, Mac columns */
	u8 f, pad;                                  /* LF_* */
	u16 sk;                                     /* the first shown pixel in the line's buffer; from bit 12 the blank longs before the fetch */
};
#define VF_NONE  (-0x8000)                     /* vecs_render vfirst: no display line yet (the mapping's first line can lie above 0) */
#define LF_X2    1                              /* lores pixels doubled (xs 2) */
#define LF_DEC   2                              /* super-hires shown 2:1 */
#define LF_ONE   4                              /* one fetch for all planes (skip = skip2), no HAM, no ECS super-hires: may shift */
#define LF_BLANK 8                              /* blank pixels beside the fetch: moved in place only */
#define LF_SHOWN 0x80
#define SA_MOVE  1                              /* struct rsig act: the rows moved from line src, */
#define SA_DRAW  2                              /* drawn, */
#define SA_STRIP 3                              /* moved sideways by sh shown pixels, the exposed strip drawn; */
#define SA_WR    0x10                           /* rows written in the first round */
/* in exec memory (ln_set; the cartridge has no room for it): none, every line drawn each frame. Behind it the tables
 * with an entry a line, for ln_n lines: LN_PAL from the start (sig_alloc), more from the first beam that has more or the first interlaced
 * picture, which takes them for each field (ln_fit) to the next start, a takeover's to its end */
struct rsig {
	/* the pointers to them, in the order of ln_set's sizes */
	u32 (*sig)[8];                              /* row signature per line and plane */
	u32 (*tsig)[8];                             /* the signatures before the moves */
	struct lrec *lr[2];                         /* lr[lr_cur]: this frame's lines (recorded when its display changed), the other the last recorded */
	u32 *ls, *osp;                              /* what the sprites show on it (spr_sig); the same before the moves */
	s16 *src, *sh;                              /* per line (scr_move): the line it takes its rows from, their shift sideways in shown pixels */
	u8 *act;                                    /* SA_* | SA_WR (0: nothing to do) */
	u8 *ok;                                     /* the line's signatures are those of its bytes */
	u8 *tok;
	u32 chk[PG_BITS / 32], mod[PG_BITS / 32];   /* this frame: pages looked at, found written */
	u16 pl[PL_MAX];                             /* the pages the line layout map_key shows (chip RAM page numbers) */
	u32 pl_n, pl_ok, rec;                       /* listed; the list is whole for map_key; listing this frame */
	u32 sv[FLD_N];                              /* fld_take (the first one's) */
};
#define LN_T 11
static const u8 ln_k[LN_T] = { 32, 32, sizeof(struct lrec), sizeof(struct lrec), 4, 4, 2, 2, 1, 1, 1 };   /* bytes a line */
#define LN_SZ (32u + 32 + 2 * sizeof(struct lrec) + 4 + 4 + 2 + 2 + 1 + 1 + 1)     /* their sum */
#define LN_MEM(n) ((2 * sizeof(struct rsig) + (n) * LN_SZ + 3) & ~3u)
static struct rsig *rsm, *rsg;                  /* the memory; the frame's: rsm, an interlaced picture's short field rsm + 1 with the second half
                                                * of the lines, while there is room for the frame's lines, else 0 */
static u32 rnd_bk;                              /* the beam for the display setup's signature: the row and pixel mapping go by it */
static u32 rnd_nl = LN_PAL;                     /* the lines vecs_render goes through this frame (beam_nl) */
static u32 map_key;
static u32 exec_alloc(u32 size, u32 req);
static u32 ln_x;                                /* ExecBase at the start */
/* the memory m for n lines (0: none) made the renderer's per-line tables, all unknown */
static __attribute__((noinline, optimize("Os"))) void ln_set(u32 m, u32 n)
{
	u32 i;
	rsm = (struct rsig *)m; ln_n = 0; ln_due = 0; fld_sv = 0;
	if (!m) return;
	for (i = 0; i < LN_MEM(n); i += 4) *(u32 *)(m + i) = 0;
	ln_n = n; fld_sv = rsm->sv; m += 2 * sizeof(struct rsig);
	for (i = 0; i < LN_T; i++) { ((u32 *)rsm)[i] = m; ((u32 *)(rsm + 1))[i] = m + n / 2 * ln_k[i]; m += n * ln_k[i]; }
	last_sig = map_key = 0;                       /* the next frame is drawn whole */
}
/* exec's memory lists looked through (nothing may be at work on them), region by region up to the first that does not
 * stand: a program that has the machine for itself may use chip RAM from address 0 on, where the header of its region
 * lies. The region (of fast RAM then, else any; fast RAM lies higher) with the piece of sz bytes that lies highest, its MemHeader; without one 1 when all of them
 * stand, else 0. ExecBase +38 ChkBase, +322 MemList; mh_Attributes +14, mh_First +16, mh_Lower +20, mh_Upper +24, mh_Free
 * +28; mc_Next +0, mc_Bytes +4 */
static __attribute__((noinline, optimize("Os"))) u32 ln_lists(u32 sz)
{
	u32 h = *(u32 *)(ln_x + 322), c, p, e, n, k, b, at = 0, r = 0;
	if (*(u32 *)(ln_x + 38) != ~ln_x) return 0;
	for (k = 64; k; k--, h = *(u32 *)h) {
		if ((h & 1) || !ram_addr(h)) break;
		if (!*(u32 *)h) return r ? r : 1;            /* the list's end */
		p = *(u32 *)(h + 20); e = *(u32 *)(h + 24); n = *(u32 *)(h + 28); b = 0;
		for (c = *(u32 *)(h + 16); c; c = *(u32 *)c) {
			if ((c & 7) || c < p || c >= e || !ram_addr(c) || *(u32 *)(c + 4) - 1 >= e - c) return r;
			p = c + *(u32 *)(c + 4); n -= p - c;
			if (p - c >= sz) b = c;
		}
		if (n) break;
		if (b > at && (*(u16 *)(h + 14) & 4 || !rec_on)) { at = b; r = h; }
	}
	return r;
}
/* the tables in use back to exec, whose lists stand */
static __attribute__((noinline, optimize("Os"))) void ln_give(void)
{
	u32 h, r[6];
	own_del(r[3] = (u32)rsm);
	r[0] = LN_MEM(ln_n);
	for (h = *(u32 *)(ln_x + 322); *(u32 *)h; h = *(u32 *)h)
		if (r[3] >= *(u32 *)(h + 20) && r[3] < *(u32 *)(h + 24)) { r[2] = h; lvo_call(ln_x, -192, r); return; }
}
static u32 ln_s, ln_sn;                         /* a takeover has tables of its own (ln_fit): the ones before, their lines */
static __attribute__((noinline, optimize("Os"))) void ln_back(void) { ln_give(); ln_set(ln_s, ln_sn); ln_s = 0; }
/* A beam or an interlaced picture with more lines than the tables have room for (ln_due, beam_set, fld_take; asked again at every
 * frame drawn without them): larger ones from exec's fast RAM (without fast RAM from chip RAM, but not while a program has the machine), the ones before given back. Nothing may be at work on exec's memory lists: it is
 * called with pc 0 from the write trap of a program in user mode (chip.c loop_probe, trace_c: the program that sets the beam
 * is at that write, whatever it has forbidden), and from a tick (pc: where it interrupted, sr: the SR there) that interrupted
 * a task or exec's idle loop with neither Forbid nor Disable in effect (graphics' vertical blank server sets the beam of some
 * monitors, in supervisor mode). Allocate and Deallocate (LVO -186, -192: a0 the MemHeader, a1 the block, d0 its size), not
 * AllocMem, whose Permit could switch tasks here.
 * While a program has the machine (rec_on; Forbid or Disable stay in effect, address 4 may be its own) a tick that
 * interrupted a program's code in user mode does as well, or 256 ticks in a row (some three frames) that interrupted a
 * program's code in supervisor mode or an interrupt's: under a single one of these exec's code could lie interrupted. exec's lists are
 * taken as they lie behind the start's ExecBase, as far as they stand. These tables are the takeover's: the ones before
 * stay allocated, and they are in use again when the program gives the machine back (vbr.c rec_take asks), the larger ones with
 * exec again, and before a save or load (sav_c2p: a state holds exec's lists as they were at the takeover).
 * None without memory or lists that stand: the frame's lines are then drawn each time (vecs_render: rsg 0). */
__attribute__((noinline, optimize("Os"))) void ln_fit(u32 sr, u32 pc)
{
	static u8 tk;
	u32 x = ln_x, n = beam_nl() << !!fld_c, h, r[6];
	if (in_render || rnd_on) return;
	if ((sr & 0x700) || ((sr & 0x2000) && (!pc || !in_stop(pc))) || (pc && *(volatile u16 *)(x + 0x126) != 0xFFFF)) {     /* IDNestCnt, TDNestCnt */
		if (!rec_on || !pc) return;
		if (!vecs_prog_ram(pc)) { tk = 0; return; }
		if ((sr & 0x2700) && ++tk) return;
	}
	if (!rec_on && *(volatile u32 *)4 != x) return;
	ln_due = 0;
	if (!ln_n || (ln_n >= n && (rec_on || !ln_s)) || !(h = ln_lists(LN_MEM(n)))) return;
	if (ln_s) ln_back();
	if (ln_n >= n || h == 1) return;
	r[0] = LN_MEM(n); r[2] = h;
	if (!(h = lvo_call(x, -186, r))) return;
	if (rec_on) { ln_s = (u32)rsm; ln_sn = ln_n; } else ln_give();
	own_add(h, LN_MEM(n));
	ln_set(h, n);
	logf_("[vecs] per-line tables: \017 lines\n", n);
}
static COLD void sig_alloc(void)
{
#ifdef RNDCHECK
	rnd_copy = (u8 *)exec_alloc(fbw * fbdepth / 8 * fbh + 1024, 0x0001);
#endif
	ln_x = *(volatile u32 *)4;
	ln_set(exec_alloc(LN_MEM(LN_PAL), 0x0001), LN_PAL);      /* MEMF_PUBLIC: fast RAM first */
	if (!rsm) puts_("[vecs] no memory for the row signatures: every line drawn\n");
}
/* The M-bit collector's regions (chip.c mb_take): a byte per page, a bit per user, in
 * exec memory (MEMF_PUBLIC | MEMF_CLEAR; the cartridge has no room for it): chip RAM with its mirrors below 2 MB (512
 * bytes at 2 MB of chip RAM, 2048 at 8 MB) and the Picasso96 board memory in system RAM (RTGINFO[11], [12]: a byte
 * per 4 KB), and the chip RAM's page tables (a pointer per 256 KB). Without it every user reads and clears M alone,
 * as before the collector. */
static COLD void mb_alloc(void)
{
	u32 top = MREC->chip < 0x00200000u ? 0x00200000u : MREC->chip, t, nr = RTGINFO[11] ? (RTGINFO[12] + 0xFFFu) >> 12 : 0;
	struct mb_set *s;
	mb_set = 0;
	u32 sz = sizeof(struct mb_set) + (top >> 18) * 4 + (top >> 12) + nr;
	t = exec_alloc(sz, 0x10001);
	if (!t) { puts_("[vecs] no memory for the M-bit collector: each user clears M alone\n"); return; }
	s = (struct mb_set *)t;
	s->pt = (volatile u32 **)(s + 1);
	s->r[0].lo = 0; s->r[0].n = top >> 12; s->r[0].b = (u8 *)(s->pt + (top >> 18)); s->cend = top;
	s->r[1].lo = RTGINFO[11]; s->r[1].n = nr; s->r[1].b = s->r[0].b + s->r[0].n;
	mb_tables(s);
	mb_set = s;
	logf_("[vecs] M-bit collector: \017 bytes at $\010\n", sz, t);
}
/* chip RAM page k (a page number below the chip RAM size) written since the renderer looked at it last: it and its
 * mirrors (chip RAM below 2 MB, memmap.h: separate descriptors) taken through the M-bit collector (chip.c mb_take,
 * user MBU_RND, the short field's MBU_RND2: each field looks for itself); noted in chk and mod, listed while g->rec */
static __attribute__((optimize("Os"))) void pg_look(struct rsig *g, u32 k, u32 cs)
{
	u32 b = 1u << (k & 31), top = cs < 0x00200000u ? 0x00200000u : cs, al;
	g->chk[k >> 5] |= b;
	for (al = k << 12; al < top; al += cs)
		if (mb_take(g == rsm ? MBU_RND : MBU_RND2, al, al + 1, 0)) g->mod[k >> 5] |= b;
	if (g->mod[k >> 5] & b) rnd_mpages++;
	if (g->rec) { if (g->pl_n < PL_MAX) g->pl[g->pl_n] = (u16)k; g->pl_n++; }
}
/* 1: a page of the chip RAM bytes [a, a + n) was written since the renderer looked at it last (n > 0); each page
 * looked at once a frame */
static __attribute__((optimize("Os"))) int pg_written(struct rsig *g, u32 a, u32 n, u32 cs)
{
	u32 pg = a >> 12, pe = (a + n - 1) >> 12, np = cs >> 12, top = cs < 0x00200000u ? 0x00200000u : cs, k, b;
	int w = 0;
	for (; pg <= pe; pg++) {
		k = pg & (np - 1);                      /* chip RAM sizes are powers of two (memmap.h mm_chip_bytes) */
		if (pg >= (top >> 12) || k >= PG_BITS) continue;
		b = 1u << (k & 31);
		if (!(g->chk[k >> 5] & b)) pg_look(g, k, cs);
		if (g->mod[k >> 5] & b) w = 1;
	}
	return w;
}
/* the planes of a line (bit p) whose row lies in a written page. A plane's rows move on by adv1 (odd planes adv2) bytes a line, so the answer holds until a row
 * reaches another page: lm_next, the first line at which one can (a line outside the window does not move the rows
 * on, which only makes it early); a copper move sets lm_next 0 (vecs_render). */
static int lm_next;
/* lines until byte b, moving on by adv bytes a line, is in another page */
static __attribute__((optimize("Os"))) u32 pg_steps(u32 b, s32 adv)
{
	return adv > 0 ? ((((b >> 12) + 1) << 12) - b + (u32)adv - 1) / (u32)adv : ((b & 0xFFFu) + (u32)-adv) / (u32)-adv;
}
static __attribute__((noinline, optimize("Os"))) u32 line_mod(struct rsig *g, const u32 *pt, int planes, int words, s32 adv1, s32 adv2, u32 cs, int y)
{
	u32 mp = 0, nb = (u32)words * 2, p, a, k, nx = 0x7FFFFFFFu;
	for (p = 0; p < (u32)planes; p++) {
		s32 adv = (p & 1) ? adv2 : adv1;
		a = pt[p] & chip_mask;
		if (pg_written(g, a, nb, cs)) mp |= 1u << p;
		if (!adv) continue;
		k = pg_steps(a, adv); if (k < nx) nx = k;
		k = pg_steps(a + nb - 1, adv); if (k < nx) nx = k;
	}
	lm_next = nx > 0x7FFFu ? 0x7FFF : y + (int)nx;
	return mp;
}
static u32 row_sig(u32 a, u32 n, u32 h);
/* line y of a frame that looks at its pages (vecs_render): 1 to draw it. A line drawn anyway (draw) with a plane row
 * in a written page takes no signature: unknown from here; one not drawn compares the signatures of those rows (of
 * every plane when they were unknown: drawn) */
static __attribute__((noinline, optimize("Os"))) int line_m(struct rsig *g, int y, int draw, const u32 *pt, int planes, int words, s32 adv1, s32 adv2, u32 cs)
{
	static u32 lmp;                             /* the planes of the line before (line_mod) */
	u32 mp, nb = (u32)words * 2, a, p, h;
	if (y >= lm_next) lmp = line_mod(g, pt, planes, words, adv1, adv2, cs, y);
	mp = lmp;
	if (!mp) return draw;
	if (draw) { g->ok[y] = 0; return 1; }
	if (!g->ok[y]) { mp = (1u << planes) - 1; g->ok[y] = 1; draw = 1; }
	for (p = 0; p < (u32)planes; p++) if (mp & (1u << p)) {
		a = pt[p] & chip_mask;
		h = row_sig(a, nb, 2166136261u);
		if (h != g->sig[y][p]) { g->sig[y][p] = h; draw = 1; }
	}
	if (draw) rnd_mlines++;
	return draw;
}
/* A new buffer (vecs_render flip): a frame that differs from the last drawn one in the plane pointers and BPLCON1 alone, of
 * which no row can be moved (Scrolling): a program that draws one bitmap while it shows another. Its lines look at
 * their pages, whose M bits are cleared before their bytes are read, so that the next frame with the same pointers draws
 * what was written since and not the whole buffer again; and with fl_sig a line whose signatures and place in the fetch
 * are those of the line shown there (its key and sk the same) is not drawn. fl_sig costs a look at every byte: where a
 * new buffer comes with every frame and less than an eighth of the lines stay, the next FL_OFF of them go without, and
 * where a new buffer comes with every frame its pages are not looked at either (fl_gap 0). */
#define FL_OFF 60
static u8 fl_sig;
static u32 fl_gap, fl_was, fl_off;                  /* a frame between the last two new buffers; signatures (fl_sig: now) at the last one; to go without */
static u32 fl_hit, fl_n;
u32 rnd_flip, rnd_fliphit;                      /* new buffers with signatures, lines not drawn in them */
static __attribute__((noinline, optimize("Os"))) int line_f(struct rsig *g, int y, const u32 *pt, int planes, int words, s32 adv1, s32 adv2, u32 cs,
                                                           const struct lrec *n, const struct lrec *o)
{
	u32 p, h, a, nb = (u32)words * 2;
	int same = g->ok[y] && n->kn && n->kn == o->kn && n->sk == o->sk && ((n->f & o->f) & LF_SHOWN) && !((n->f ^ o->f) & LF_BLANK);
	if (fl_gap && y >= lm_next) (void)line_mod(g, pt, planes, words, adv1, adv2, cs, y);
	if (!fl_sig) { g->ok[y] = 0; return 1; }
	for (p = 0; p < (u32)planes; p++) {
		a = pt[p] & chip_mask;
		h = row_sig(a, nb, 2166136261u);
		if (h != g->sig[y][p]) { g->sig[y][p] = h; same = 0; }
	}
	g->ok[y] = 1;
	fl_n++;
	if (same) fl_hit++;
	return !same;
}
/* at the first displayed line: a new line layout (mk, map_key) makes every signature unknown and its page list
 * unknown; a frame that is not a full redraw then lists the pages anew, looking at them line by line (1). The same
 * layout with its page list whole looks at the listed pages at once: 1 when one was written (the lines then look at
 * the bitmap only), 0 when none was (no line needs a look). A full redraw draws every line anyway: no line looks at
 * its pages (0), the listed ones (of the old layout when it is new) are looked at, their M bits cleared, and a
 * written one makes every signature unknown; with no list the M bits stay for the next frame that is not a full
 * redraw (a program that shows a new buffer each frame pays nothing for the M bits). */
static __attribute__((optimize("Os"))) u32 pg_list(struct rsig *g, u32 cs)
{
	u32 i, k, any = 0;
	for (i = 0; i < g->pl_n; i++) {
		k = g->pl[i];
		if (!(g->chk[k >> 5] & (1u << (k & 31)))) pg_look(g, k, cs);
		any |= g->mod[k >> 5] & (1u << (k & 31));
	}
	return any;
}
static __attribute__((optimize("Os"))) int pg_frame(struct rsig *g, u32 mk, u32 cs, int full)
{
	u32 i;
	g->rec = 0;
	if (mk != map_key) {
		/* a full redraw shows the pages of the old layout's list as they are now (a moved screen shows mostly the
		 * same pages): their M bits cleared, so that the list made at the next frame finds only later writes */
		if (full && g->pl_ok) (void)pg_list(g, cs);
		map_key = mk; for (i = 0; i < rnd_nl; i++) g->ok[i] = 0; g->pl_ok = 0;
	}
	if (!g->pl_ok) { if (full) return 0; g->pl_n = 0; g->rec = 1; return 1; }
	if (!pg_list(g, cs)) return 0;
	if (full) { for (i = 0; i < rnd_nl; i++) g->ok[i] = 0; return 0; }
	return 1;
}
/* signature of n bytes at a (even; n even): rotate and xor, so that one changed long always changes it */
static __attribute__((noinline)) u32 row_sig(u32 a, u32 n, u32 h)
{
	const volatile u32 *q = (const volatile u32 *)a;
	u32 s = 0, k = n >> 2, v;
	/* two running values: bits that move by the 5 places of the rotation from one long to the next leave h as it was, not s */
	if (k) __asm__ volatile("1:	rol.l	#5,%0\n	move.l	(%2)+,%3\n	eor.l	%3,%0\n	add.l	%0,%1\n	subq.l	#1,%4\n	bne.s	1b"
	                        : "+d"(h), "+d"(s), "+a"(q), "=&d"(v), "+d"(k) : : "cc", "memory");
	if (n & 2) { h = ((h << 5) | (h >> 27)) ^ *(const volatile u16 *)q; s += h; }
	return h ^ ((s << 13) | (s >> 19));
}

static u32 sig_add(u32 h, u32 v) { return (h ^ v) * 16777619u; }


/* Planes shown: BPLCON0 BPU; AGA: BPU3 (bit 4) alone = 8 planes. With more planes than the resolution
 * has bitplane DMA slots Agnus fetches none and Denise shows none: 4 slots in hires and 2 in
 * super-hires with 16-bit fetches (FMODE c1 bits 1-0 = 0), 4 in super-hires with 32-bit fetches (HRM
 * Appendix C "SuperHires Mode": 2 bitplanes at most; WinUAE custom.cpp create_cycle_diagram_table,
 * drawing.cpp update_fmode). Seven in lores on OCS and ECS: Denise shows six, Agnus fetches four (PL_DMA), and planes 5 and 6 are the
 * words in BPL5DAT and BPL6DAT over and over (WinUAE custom.cpp; the photographs of vAmigaTS Denise/Registers/BPLCON0 invplanes1). */
static int nplanes(u16 c0, u16 fm)
{
	int n = (c0 >> 12) & 7, res = (chip_ecs && (c0 & 0x0040)) ? 2 : (c0 & 0x8000) ? 1 : 0, bw = chip_aga ? bwsh[fm & 3] : 0;
	if (!chip_aga) { if (n == 7) n = 6; }
	else if (c0 & 0x0010) n = n ? 0 : 8;
	if (res > bw && n > (8 >> (res - bw))) n = 0;
	return n;
}
/* Extra Half-Brite (HRM: 6 planes, not HAM BPLCON0 bit 11, not dual playfield bit 10; ECS KILLEHB =
 * BPLCON2 bit 9): colour 32+n = colour n with each gun halved. */
static __attribute__((noinline, optimize("Os"))) int is_ehb(u16 c0, u16 c2, int planes) { return planes == 6 && !(c0 & 0x0C00) && !(c2 & 0x0200); }
static int is_ham(u16 c0, int planes) { return (c0 & 0x0C00) == 0x0800 && (planes == 5 || planes == 6 || planes == 8); }
static __attribute__((noinline, optimize("Os"))) u32 half24(u32 c)
{
	if (chip_aga) return (c >> 1) & 0x7F7F7F;
	c = (c >> 5) & 0x070707;                        /* OCS: the 4-bit gun halved */
	return c | (c << 4);
}

/* ECS Denise super-hires (ECS chip set only; Lisa shows super-hires colours as they are). Two bits
 * a gun, and one colour register read for two pixels (HRM Appendix C "SuperHires Mode and Denise Color
 * Registers"): of the 4 pixels p0-p3 in a lores pixel, p0 and p2 read register (p2 << 2) | p0, p1 and
 * p3 register (p3 << 2) | p1; p0 and p1 show the upper 2 bits of each gun of their register, p2 and
 * p3 the lower 2 bits, each widened to 4 bits (WinUAE drawing.cpp get_shres_pix: (rgb & 0xccc) | >> 2,
 * (rgb & 0x333) << 2; linetoscr_ecs_shres.cpp lts_ecs_shres_dshres). graphics.library loads the
 * registers in that encoding on ECS (newcolorstuff.asm scramble_table: register (b << 2) | a = upper
 * bits of pen a, lower bits of pen b), so each pen shows its own colour at 2 bits a gun. Sprites the
 * same with registers 16-31 (sprite.c spr_ecs_shres); the border in the lower bits of COLOR00
 * (vecs_render's frame scan). Such lines use the colour indexes 64-127, whose colours ecs_shres_pal
 * puts into the palette: 64 + n upper and 80 + n lower bits of register n, 96 + n and 112 + n the
 * same of register 16 + n. 40.068's AA build has no encoder; the cartridge's takes its place (patch_shrpoke). */
static u32 ecs_shres24(u32 c, int lo)
{
	u32 r = 0, s, n;
	for (s = 0; s < 24; s += 8) {
		n = (c >> (s + 4)) & 15;                 /* the register's 4-bit gun */
		n = lo ? (n & 3) << 2 : n & 12;
		n |= n >> 2;
		r |= (n * 17) << s;
	}
	return r;
}
static void ecs_shres_pal(u32 *d, const u32 *s)  /* d[64..127] from the colour registers s[0..31] */
{
	u32 i;
	for (i = 0; i < 16; i++) {
		d[64 + i] = ecs_shres24(s[i], 0); d[80 + i] = ecs_shres24(s[i], 1);
		d[96 + i] = ecs_shres24(s[16 + i], 0); d[112 + i] = ecs_shres24(s[16 + i], 1);
	}
}
/* A line of playfield pixels (0-3; w a multiple of 4, L long aligned) to those colour indexes, a lores
 * pixel (4 bytes) at a time through a table of its 256 pixel combinations. half: the line is shown
 * 2:1 and only the pixels p0 and p2 are made, w / 2 of them (bytes 0 and 2 of the table's long). */
static __attribute__((noinline)) void ecs_shres_line(u8 *L, int w, int half)
{
	u32 *const t4 = rtab->t4;
	const u32 *s = (const u32 *)(const void *)L;
	u32 i, v;
	if (!t4[0]) for (i = 0; i < 256; i++) {
		u32 a = 64 + (((i >> 4) & 3) << 2 | (i & 3)), b = 64 + ((i >> 6) << 2 | ((i >> 2) & 3));
		t4[i] = a << 24 | b << 16 | (a + 16) << 8 | (b + 16);
	}
	if (half) {
		u16 *d = (u16 *)(void *)L;
		for (; w > 0; w -= 4) { v = *s++; v = t4[(v >> 24 & 0x03) | (v >> 14 & 0x0C) | (v >> 4 & 0x30) | (v << 6 & 0xC0)]; *d++ = (u16)((v >> 16 & 0xFF00) | (v >> 8 & 0xFF)); }
	} else {
		u32 *d = (u32 *)(void *)L;
		for (; w > 0; w -= 4) { v = *s; *d++ = t4[(v >> 24 & 0x03) | (v >> 14 & 0x0C) | (v >> 4 & 0x30) | (v << 6 & 0xC0)]; s++; }
	}
}

/* AGA additions (active in the AGA build only; WinUAE custom.cpp/drawing.cpp, AGA guide):
 *   planes     BPLCON0 BPU3; BPL7PT/BPL8PT ($F8-$FE).
 *   palette    256 x 24 bit through BPLCON3 bank/LOCT (aga_setcol), replayed per line like OCS colours.
 *   BPLCON4    BPLAM (bits 15-8) is XORed into the pixel's colour index, with two playfields too; ESPRM (bits 7-4) x 16 is the
 *              colour base of sprite 0.
 *   FMODE      bits 1-0: 16/32/32/64-bit bitplane fetches. A fetch unit is max(8, (16 << bw) / pixels
 *              per colour clock) colour clocks and holds unit x pixels-per-clock / 16 words per plane;
 *              a line has ceil((DDFSTOP - DDFSTRT) / unit) + 1 units (ddf_n; lores FMODE 3, $38-$D0: 6 x 64
 *              pixels, hence the modulo of -8 such screens use). The first pixel appears
 *              16/8/4 lores pixels (+1) after DDFSTRT for a fetch period of >= 8 / 4 / 2 colour clocks
 *              (graphics CalcScroll's model). Bits 3-2: sprite width 16/32/32/64.
 *   BPLCON1    8-bit scroll in 35 ns units (bits 9-8, 3-0, 11-10), limited to the fetch width.
 *   BPLCON0    SHRES (bit 6): 4 pixels per lores pixel; shown 2:1 when wider than the Mac screen.
 *   DIWHIGH    ($1E4, when written after DIWSTRT/DIWSTOP): V8-V10 and H8 of the window edges.
 *   HAM8       see ham_line. Sprites (sprite.c): SPRES (BPLCON3 bits 7-6), SPRxCTL bits 4-3 (70/35 ns),
 *              ESPRM/OSPRM colour banks.
 *   PF2OF      dual playfield colour offset (dpf_map).
 *   FMODE      BSCAN2 (bit 14): scan-doubled bitplanes: every plane moves on by BPL1MOD after a line whose V0 is
 *              DIWSTRT's, by BPL2MOD after the others (Commodore's AA specification of 06/07/91 p. 3 and 16; as WinUAE
 *              custom.cpp bitplane_rga_ptmod, Minimig agnus_bitplanedma.v bpl1mod_bscan); graphics
 *              puts the way back to the row's start into BPL1MOD, so each row shows twice (the 3.1 monitors'
 *              DOUBLESCAN modes). SSCAN2 (bit 15): sprite.c.
 *   border     BPLCON3 BRDRBLNK with BPLCON0 ECSENA (ECS too): black in place of COLOR00 outside the window
 *              (Commodore's AA specification of 06/07/91 p. 4 and 18; Rise of the Robots). */
/* renderer decisions of the last frame (file scope for the diagnostic table, diag.h) */
static u32 lastcop, lastc2, lastcon, lastn, lastcop_b, lastcop_c;   /* the lists before lastcop */
/* the display registers the list moves before the first line with bitplanes (frame scan), a bit each: DIWSTRT, DIWSTOP, DDFSTRT,
 * DDFSTOP, BPLCON0-4, the modulos. Their values at the frame's top show nowhere and are left out of sig and ssig:
 * they are what the last frame's list left (vecs_render's end), so each new list was two full redraws. DIWHIGH's goes with
 * DIWSTRT's or DIWSTOP's (DIWH_TOP), which end it. (The sprites' first control words go by them: spr_dma's own; BPLCON2's
 * RDRAM and BPLCON3's bank and LOCT act on the colour moves above that line, its BRDRBLNK and BRDSPRT on the border there) */
#define EARLY_BIT(reg) ((reg) >= 0x8E && (reg) <= 0x94 ? 1u << (((reg) - 0x8E) >> 1) : (reg) >= 0x100 && (reg) <= 0x10C ? 16u << (((reg) - 0x100) >> 1) : 0u)
#define TOPREG(i) (s_early & EARLY_BIT((i) * 2) ? r[i] & ((i) == 0x104 >> 1 ? 0x0100 : (i) == 0x106 >> 1 ? 0xE222 : 0) : r[i])
#define DIWH_TOP() (s_early & 3 ? 0 : r[0x1E4 >> 1])
static u32 s_early;
static u32 dsig;                            /* the colours the frame shows */
static int last_direct = -1, s_firstp, s_lastp, s_ham, s_multi, s_xm, pal_ehb;
/* the first and the last line that shows colours: one with bitplanes, or in the range of the lines without that show sprites
 * (sp_r, by chips/chips.c sp_line); BPLCON0 at s_firstp */
static struct sp_lines sp_r;
static int s_c0, s_c1;
static u16 s_fc0;
static u32 xm_k0;                           /* the frame scan: the first move after the first of these lines, */
static u16 xm_c[2];                         /* BPLCON2 and BPLCON3 there (xm_build) */
static u16 s_sfm;

#define ROW_MARK(r) do { if ((u32)(r) < MAXROWS) rows_now[(u32)(r) >> 5] |= 1u << ((r) & 31); } while (0)

/* Scrolling (frame reuse; the row "Frame reuse for scrolling"): a frame whose display differs from the last drawn one
 * only in the plane pointers and BPLCON1 (vecs_render: ssig, the signature without their values) keeps the rows it
 * can instead of a full redraw. Each frame whose display changed records its displayed lines (struct lrec): plane
 * 0's bit address of the first shown pixel, a key of the line's mapping (mode, BPLCON2-4, FMODE, fetch, modulos,
 * window, output columns, the other planes' bit offsets from plane 0) and its row advance. A line of the new
 * frame takes the rows of the line before with the same key whose
 * address lies a whole number of lines away from its own (rounded: up to half a line off): the same address moves the rows in the frame buffer (vertical scroll), another
 * shifts them sideways by the difference in shown pixels (horizontal scroll; only with one fetch for all planes, no
 * HAM, no ECS super-hires, no sprite on the line before, 8 bits a pixel or more, and an even difference when shown
 * 2:1), and only the exposed strip is drawn from the bitplanes. A line with no such line before, or whose source
 * rows are gone, is drawn; a line in a written page, under a blit or with changed sprites as in any frame. The rows
 * are moved before any line is drawn (vecs_render's first pass works out the lines, its second draws): first the
 * lines that take a line below or their own, top down, then those that take one above, bottom up, where one whose
 * source was written in the first round is drawn instead. The moved lines take the sprite signatures of the lines
 * they show. A frame buffer base move (Mac.card's SetPanning) was not taken: the rows of a line differ in number
 * (256 lines on 480 rows), so a scroll by one line is no whole number of rows. Needs the M bits (with the rolling
 * band a CPU write into a moved line would not show) and the records of the frame before; a new row mapping
 * (vfirst, hfirst, interlace, centring), no line kept, or bit 1 of D_RND_BAND (the A/B) makes it a full redraw. */
/* n bytes from s to d in the frame buffer, which may overlap (a row shifted in place): into the frame buffer by MOVE16
 * lines (m16_fb) when d and s lie a multiple of 16 bytes apart and the copy may go upward (move16.h m16_copy); else MOVEM.L of
 * 32 bytes at a time (one instruction for eight longs; on the 68040 misaligned operands are allowed), from the start
 * when d lies below s or apart, else from the end */
__attribute__((noinline)) void row_move(u32 d, u32 s, u32 n)
{
	register u32 a0 __asm__("a0"), a1 __asm__("a1"), d0 __asm__("d0");
	if (d == s || !n) return;
	if (fb && d >= fb && m16_fb(fb) && m16_copy(d, s, n)) return;
	if (d < s || d >= s + n) {
		a0 = s; a1 = d; d0 = n >> 5;
		if (d0) __asm__ volatile("1:\tmovem.l (%%a0)+,%%d1-%%d6/%%a2-%%a3\n\tmovem.l %%d1-%%d6/%%a2-%%a3,(%%a1)\n\tlea 32(%%a1),%%a1\n\tsubq.l #1,%%d0\n\tbne.s 1b"
		                         : "+a"(a0), "+a"(a1), "+d"(d0) : : "d1", "d2", "d3", "d4", "d5", "d6", "a2", "a3", "memory", "cc");
		for (n &= 31; n >= 4; n -= 4) { *(volatile u32 *)a1 = *(const volatile u32 *)a0; a0 += 4; a1 += 4; }
		for (; n; n--) *(volatile u8 *)a1++ = *(const volatile u8 *)a0++;
	} else {
		a0 = s + n; a1 = d + n;
		for (; n & 3; n--) *(volatile u8 *)--a1 = *(const volatile u8 *)--a0;
		for (; n & 31; n -= 4) { a0 -= 4; a1 -= 4; *(volatile u32 *)a1 = *(const volatile u32 *)a0; }
		d0 = n >> 5;
		if (d0) __asm__ volatile("1:\tlea -32(%%a0),%%a0\n\tmovem.l (%%a0),%%d1-%%d6/%%a2-%%a3\n\tmovem.l %%d1-%%d6/%%a2-%%a3,-(%%a1)\n\tsubq.l #1,%%d0\n\tbne.s 1b"
		                         : "+a"(a0), "+a"(a1), "+d"(d0) : : "d1", "d2", "d3", "d4", "d5", "d6", "a2", "a3", "memory", "cc");
	}
}
/* the Mac rows the picture may write: fbh, or the rows above the status overlay (ovl_draw) */
static u32 rlim;
/* the Mac rows [*a, *b) of line y under the mapping m (vecs_render: vfirst, hfirst, hl, oy, fields, the short one),
 * below rlim */
static __attribute__((noinline, optimize("Os"))) void line_rows(const int *m, int y, int *a, int *b)
{
	int d = y - m[0], r0, r1;
	if (m[3] >= 0) { r0 = m[3] + m[4] * d + m[5]; r1 = r0 + 1; }
	else if (m[4] == 2) { d = 2 * d + m[5]; r0 = d * (int)fbh / (2 * m[2]); r1 = (d + 1) * (int)fbh / (2 * m[2]); }
	else { r0 = d * (int)fbh / m[1]; r1 = (d + 1) * (int)fbh / m[1]; }
	if (r1 > (int)rlim) r1 = (int)rlim;
	*a = r0; *b = r0 < 0 || r1 < r0 ? r0 : r1;
}
/* vecs_render's sig without the values of the plane pointers and BPLCON1 (Scrolling): made only when sig changed; the
 * moves' part kept with the list c (Copper list reuse) */
static __attribute__((noinline, optimize("Os"))) u32 scr_sig(const struct cev *ev, u32 nev, const u16 *r, struct cslot *c)
{
	u32 h = 2166136261u, i, reg, v, k;
	if (c && (c->sok & 2)) h = c->ssg;
	else {
		for (i = 0; i < nev; i++) {
			reg = EV_REG(ev[i]); v = ev[i].val; k = EV_KEY(ev[i]);
			if ((reg >= 0x180 && reg < 0x1C0) || (reg ^ 0x080) < 8) continue;
			if (reg == 0x106) v &= 0x1DFF;
			h = sig_add(h, (reg >= 0xE0 && reg < 0x100) || reg == 0x102 ? k : k ^ v);
		}
		if (c) { c->ssg = h; c->sok |= 2; }
	}
	for (i = 0x8E >> 1; i <= (0x94 >> 1); i++) h = sig_add(h, TOPREG(i));
	for (i = 0x100 >> 1; i <= (0x10C >> 1); i++) if (i != (0x102 >> 1)) h = sig_add(h, TOPREG(i));
	return sig_add(sig_add(sig_add(h, DIWH_TOP()), r[0x1FC >> 1]), rnd_bk);
}
/* the plan and the moves of a reused frame (Scrolling, above). lr[nw] holds this frame's lines, lr[nw ^ 1] the last drawn
 * frame's (of an interlaced picture: field's); m the row mapping, bg the background pixel. Then each line's act (SA_MOVE, SA_STRIP or
 * SA_DRAW for the second pass, which draws a line whole or its strip); it takes the sprite signature of its source line, and with keep (the
 * M-bit signatures belong to the frame before, map_key) its row signatures, when it moved as it was. Returns the rows moved, ~0 when no line
 * could be kept (a full redraw then). */
static __attribute__((noinline, optimize("Os"))) u32 scr_move(struct rsig *g, int nw, const int *m, u32 bg, int keep)
{
	const struct lrec *ln = g->lr[nw], *lo = g->lr[nw ^ 1], *n;
	int y, yy, k, h, a, b, c, rr, q0, q1, sx, kept = 0, bpp = fbdepth == 8 ? 1 : fbdepth == 16 ? 2 : (fbdepth == 32 || fbdepth == 24) ? 4 : 0;
	u32 rows = 0, da, sa, *const ls = g->ls;
	s32 q, t, an, au;
	for (y = 0; y < (int)rnd_nl; y++) {
		u8 act = 0;
		n = &ln[y];
		yy = y; g->sh[y] = 0;
		if (n->f & LF_SHOWN) {
			act = SA_DRAW;
			au = n->a;                                  /* bits a line lies from the next */
			if (n->k && au && (lo[y].f & LF_SHOWN)) {
				/* the line before at a whole number of lines from this one's address, rounded */
				q = (s32)(n->o - lo[y].o); an = au < 0 ? -au : au;
				k = q / au; t = q - k * au;
				if (2 * (t < 0 ? -t : t) > an) k += (t < 0) == (au < 0) ? 1 : -1;
				yy = y + k;
			}
			if (n->k && yy >= 0 && yy < (int)rnd_nl && lo[yy].k == n->k && (lo[yy].f & LF_SHOWN) && (!((n->f | lo[yy].f) & LF_BLANK) || n->o == lo[yy].o)) {
				q = (s32)(n->o - lo[yy].o);
				if (!q) act = yy == y ? 0 : SA_MOVE;
				else if ((n->f & lo[yy].f & LF_ONE) && bpp && !ls[yy] && !((n->f & LF_DEC) && (q & 1))) {
					t = (n->f & LF_DEC) ? q / 2 : q;
					if ((t < 0 ? -t : t) * ((n->f & LF_X2) ? 2 : 1) < (s32)n->wm) { act = SA_STRIP; g->sh[y] = (s16)t; }
				}
			}
			if (act != SA_DRAW) kept = 1;
		}
		g->act[y] = act; g->src[y] = (s16)yy;
	}
	if (!kept) return ~0u;
	/* the moves: first the lines that take one below or their own, top down, then those that take one above,
	 * bottom up; one whose source was written in the first round is drawn */
	for (c = 0; c < 2; c++)
		for (y = c ? (int)rnd_nl - 1 : 0; c ? y >= 0 : y < (int)rnd_nl; y += c ? -1 : 1) {
			k = g->act[y]; yy = g->src[y];
			if ((k != SA_MOVE && k != SA_STRIP) || (yy < y) != c) continue;
			if (c && (g->act[yy] & SA_WR)) { g->act[y] = SA_DRAW; continue; }
			n = &ln[y];
			sx = g->sh[y] * ((n->f & LF_X2) ? 2 : 1);
			if (!c) g->act[y] = (u8)(k | SA_WR);
			line_rows(m, y, &a, &b);
			if (a >= b) continue;
			line_rows(m, yy, &q0, &q1);
			if (q0 >= q1) { g->act[y] = (u8)(SA_DRAW | (c ? 0 : SA_WR)); continue; }
			/* every row from the source's first; that row itself (shifted in place) last */
			for (rr = a; rr <= b; rr++) {
				int r = rr < b ? (rr == q0 ? -1 : rr) : (q0 >= a && q0 < b ? q0 : -1);
				if (r < 0) continue;
				da = fb + (u32)r * fbrow; sa = fb + (u32)q0 * fbrow;
				if (!bpp) { row_move(da, sa, fbrow); if (co) co->bd_rows((u32)r, (u32)r + 1, BD_NONE); }     /* its border with it */
				else if (sx >= 0) row_move(da + n->ox * (u32)bpp, sa + (n->ox + (u32)sx) * (u32)bpp, (n->wm - (u32)sx) * (u32)bpp);
				else row_move(da + (n->ox - (u32)sx) * (u32)bpp, sa + n->ox * (u32)bpp, (n->wm + (u32)sx) * (u32)bpp);
				if ((u32)r < MAXROWS) { row_span((u32)r, da, n->ox, (u32)n->ox + n->wm, bg); ROW_MARK(r); }
				rows++;
			}
		}
	/* per line: its source line's sprites and signatures */
	if (keep) { row_move((u32)g->tsig, (u32)g->sig, rnd_nl * sizeof g->sig[0]); row_move((u32)g->tok, (u32)g->ok, rnd_nl); }
	row_move((u32)g->osp, (u32)ls, rnd_nl * 4);
	for (y = 0; y < (int)rnd_nl; y++) {
		k = g->act[y] & 15; yy = g->src[y];
		if (!k) continue;
		if (k != SA_DRAW) ls[y] = g->osp[yy];
		if (keep) {
			g->ok[y] = k == SA_MOVE ? g->tok[yy] : 0;
			if (g->ok[y]) for (h = 0; h < 8; h++) g->sig[y][h] = g->tsig[yy][h];
		}
	}
	return rows;
}
/* the window's pixels without a fetched one in a line's raw: [0, a) and [b, e) (whole longs) */
static __attribute__((noinline, optimize("Os"))) void pf_blank(u32 *raw32, int a, int b, int e, u32 x32)
{
	int k;
	for (k = 0; k < e; k += 4) if (k < a || k >= b) raw32[k >> 2] = x32;
}
/* a plane's row b of nothing but the data register's word v */
static __attribute__((noinline, optimize("Os"))) u32 pl_dat(u32 *b, u16 v)
{
	int k;
	for (k = 0; k < 64; k++) ((u16 *)b)[k] = v;
	return (u32)b;
}
/* The indexes a line can show into xum (the frame CLUT): its playfield's (after BPLAM, or through dpf_map), the
 * sprites' two colour banks (BPLCON4 ESPRM, OSPRM; sprite.c) and colour 0 (the border, a closed window part) */
static __attribute__((noinline, optimize("Os"))) void xm_used(u16 c0, u16 c2, u16 c3, u16 c4, int np)
{
	const u8 *t;
	const u32 eh = (u32)is_ehb(c0, c2, np);
	if (!chip_aga) {
		c4 = 0x11;
		if (chip_ecs && (c0 & 0x0040)) for (int i = 8; i < 16; i++) xum[i] = 0xFF;        /* ecs_shres_pal's */
	}
	u32 n = 1u << np, k, v, kx = (u32)c4 << 16 | (c3 & 0x1C00) << 3 | ((u32)np | eh << 3) << 9 | (c0 & 0x0C00) >> 3 | (c2 & 0x7F);
	if (kx == xm_key) return;                      /* the line before's setup */
	xm_key = kx;
	t = (c0 & 0x0C00) == 0x0400 ? dpf_map(c2, c3, c4) : 0;
	for (k = 0; k < n + 32; k++) {
		v = k >= n ? ((k - n < 16 ? (u32)c4 >> 4 : c4) & 15) * 16 + ((k - n) & 15) : t ? t[k] : k ^ ((u32)c4 >> 8);
		xum[v >> 3] |= (u8)(1 << (v & 7));
		if (v - 32 < 32) *(eh ? &xum_h : &xum_p) |= 1u << (v & 31);
	}
	xum[0] |= 1;
}
/* The frame CLUT of a frame whose palette changes (vecs_render's frame scan): the first palette p (refpal) at its own
 * indexes, then the colours the moves from xm_k0 up to the last shown line (BPLCON2 and BPLCON3 there: xm_c;
 * replayed in f, fpal) give a shown index, each in a free entry: an index no line shows, then one whose colour an
 * index before it has (that index then shows through the other: m0). On lines with half colours index n + 32 shows half of
 * n's colour (xum_h), on the others its own (xum_p); clut and m0 are those of the first line (xm_ehb). 0 when the colours do not fit. Last the border's colour bg, when an entry
 * is left for it (bord_px). */
static __attribute__((noinline, optimize("Os"))) u32 xm_col(const u32 *f, u32 n, int eh) { return eh && n - 32 < 32 ? half24(f[n - 32]) : f[n]; }     /* index n's colour */
static __attribute__((noinline, optimize("Os"))) int xm_new(u32 *nf, u32 v)     /* an entry for v; nf[0], nf[1]: the free ones */
{
	struct xmt *x = xm;
	u16 *h = xm_at(v);
	u32 s;
	if (*h) return 1;
	if (nf[0]) s = x->fl[--nf[0]];
	else if (nf[1]) { s = x->fl[256 - nf[1]--]; x->m0[s] = (u8)(*xm_at(x->clut[s]) - 1); }
	else return 0;
	x->clut[s] = v; *h = (u16)(s + 1);
	return 1;
}
static __attribute__((noinline, optimize("Os"))) int xm_build(const struct cev *ev, u32 nev, u32 bg)
{
	struct xmt *x = xm;
	const u32 *p = rtab->refpal;
	u32 *f = rtab->fpal, n, nf[2] = { 0, 0 }, k = xm_k0;
	u16 c2 = xm_c[0], c3 = xm_c[1];
	int last = s_c1;
	u16 *h;
	for (n = 0; n < 512; n++) x->ht[n] = 0;
	/* free entries: from the front of fl the indexes not shown, from its back those of a colour shown before */
	for (n = 0; n < 256; n++) {
		f[n] = p[n]; x->clut[n] = xm_col(p, n, xm_ehb); x->m0[n] = (u8)n;
		if (!(xum[n >> 3] >> (n & 7) & 1)) x->fl[nf[0]++] = (u8)n;
		else if (*(h = xm_at(x->clut[n]))) x->fl[255 - nf[1]++] = (u8)n;
		else *h = (u16)(n + 1);
	}
	for (n = 0; n < 32; n++) if ((xum_h >> n & 1 && !xm_new(nf, half24(p[n]))) || (xum_p >> n & 1 && !xm_new(nf, p[32 + n]))) return 0;
	for (; k < nev && (int)(ev[k].line - EV_LATE(ev[k])) <= last; k++) {
		u32 r = EV_REG(ev[k]), v = ev[k].val;
		if (r == 0x104) c2 = (u16)v;
		else if (r == 0x106) c3 = (u16)v;
		else if (r >= 0x180 && r < 0x1C0 && aga_setcol(f, (r - 0x180) >> 1, (u16)v, c3, c2)) {
			n = ((r - 0x180) >> 1) + ((u32)(c3 >> 13) & 7) * 32;
			if (xum[8] && !chip_aga) return 0;      /* a register of ECS super-hires: two colours for each other one */
			if ((n - 32 < 32 ? xum_p >> (n - 32) : (u32)xum[n >> 3] >> (n & 7)) & 1 && !xm_new(nf, f[n])) return 0;
			if (n < 32 && xum_h >> n & 1 && !xm_new(nf, half24(f[n]))) return 0;
		}
	}
	xm_new(nf, bg);
	for (n = 0, xm_nd0 = 0; n < 256; n++) xm_nd0 += x->m0[n] != n;
	return 1;
}
/* a move to colour register reg (BPLCON3 c3) changed the line palette: its index noted (dl, db) */
static __attribute__((noinline, optimize("Os"))) void xm_mark(u32 reg, u16 c3)
{
	struct xmt *x = xm;
	u32 n = ((reg - 0x180) >> 1) + ((u32)(c3 >> 13) & 7) * 32;
	if (!(x->db[n >> 3] >> (n & 7) & 1)) { x->db[n >> 3] |= (u8)(1 << (n & 7)); x->dl[xm_dn++] = (u8)n; }
}
static void xm_set(u32 n, u8 t)
{
	u8 *m = &xm->map[n];
	if (*m != t) xm_two = 0;
	xm_nd += (t != n) - (*m != n); *m = t;
}
/* before a line is drawn: map made from m0 once a frame, then each noted index to its colour's entry in the line
 * palette f, else (a colour of the lines past the last shown one) to the first palette's; ehb: the line has half colours;
 * frame 1: a new frame */
static __attribute__((noinline, optimize("Os"))) void xm_line(const u32 *f, int ehb, int frame)
{
	struct xmt *x = xm;
	u32 n;
	if (frame || !xm_fresh) {
		for (n = 0; n < 32; n++) x->db[n] = 0;
		if (frame) { xm_dn = 0; xm_fresh = 0; return; }
		for (n = 0; n < 256; n++) x->map[n] = x->m0[n];
		xm_nd = xm_nd0; xm_fresh = 1; xm_two = 0; xm_eh = xm_ehb;
	}
	if (ehb != xm_eh) { xm_eh = ehb; for (n = 0x180; n < 0x1C0; n += 2) xm_mark(n, 0x2000); }
	while (xm_dn) {
		n = x->dl[--xm_dn];
		x->db[n >> 3] &= (u8)~(1 << (n & 7));
		for (;; n += 32) {
			u16 s = *xm_at(xm_col(f, n, ehb));
			xm_set(n, s ? (u8)(s - 1) : x->m0[n]);
			if (!ehb || n >= 32) break;
		}
	}
}
/* dpf_map's table t and the line's map in one, for lines of n pixel values */
static __attribute__((noinline, optimize("Os"))) const u8 *xm_dpf(const u8 *t, int n)
{
	u8 *d = xm->fl;
	if (xm_two < n) for (xm_two = n; --n >= 0; ) d[n] = xm->map[t[n]];
	return d;
}
/* n pixels, rounded up to 4, through the table t: 9 instructions for 4 */
static __attribute__((noinline)) void map8(u8 *p, int n, const u8 *t)
{
	u32 v = 0;
#define MAP1 "move.b (%0),%1; move.b (%2,%1.l),(%0)+; "
	for (n = (n + 3) >> 2; n > 0; n--) __asm__ volatile(MAP1 MAP1 MAP1 MAP1 : "+a"(p), "+d"(v) : "a"(t) : "cc", "memory");
#undef MAP1
}

/* Status overlay (adb.c: Command + Control + O): one line of text in the bottom OVL_H rows of
 * the Mac screen, which the picture leaves to it while it is shown (rlim: the renderer and the scrolling moves write
 * only the rows above; switching it on or off fills the screen and redraws the frame whole). Per second: VIA1 ticks
 * lost (ticks_lost_c), renders and their mean time (rnd_clk), trapped custom-chip writes (chip.c wfaults_c, as HWProbe
 * SPEED's "Trapped writes per second"); per render: the floppy drive whose motor runs and its cylinder
 * (floppy/drive.c fd_lamp), the target ID of a SCSI bus command in the last quarter second (scsi.c scsi_act); "-"
 * for none. Characters of
 * Kickstart's topaz 8, read from the ROM where fontgen.py found them (ks_data tf, data, mod; none with another image
 * or without the data); background
 * the frame's colour 0, text the colour farthest from it (the CLUT's when it holds the Amiga palette). Only the cells
 * whose character changed are drawn, all of them after a fill of the rows. On an RTG display: ovl_rtg. */
#define OVL_H 10
volatile u8 ovl_on;
static const char ovl_tpl[] = "Lost ticks #####  Render ##/s ##### us  Traps ######/s  DF# ##  SCSI #";
static char ovl_txt[sizeof ovl_tpl];
extern volatile u32 scsi_act;
u32 fd_lamp(void) __attribute__((weak));
static u32 lum(u32 c) { return ((c >> 16) & 255) + ((c >> 8) & 255) + (c & 255); }
/* the line into the OVL_H rows from ra: background bg, text fg (pixels) */
static __attribute__((noinline, optimize("Os"))) void ovl_put(u32 ra, u32 bg, u32 fg)
{
	static u32 t_fr, t_lost, t_clk, t_rn, t_wf, t_scsi, s_till, last_fg, last_bg, v[7];
	u32 i, j, m, x, r, g, fl = fd_lamp ? fd_lamp() : 0;
	char t[sizeof ovl_tpl];
	const u8 *fd = (const u8 *)ks_data.data;
	if (!fd || *(volatile u32 *)(ks_data.tf + 34) != (u32)fd) return;   /* tf_CharData: another Kickstart image */
	if ((x = frames_c - t_fr) >= 50) {                   /* a window of a second or a little more (none after a pause) */
		u32 n = renders - t_rn;
		if (x < 100) {
			v[0] = (ticks_lost_c - t_lost) * 50 / x; v[1] = n * 50 / x; v[3] = (wfaults_c - t_wf) * 50 / x;
			v[2] = n ? (rnd_clk - t_clk) / n * 1307 >> 10 : 0;       /* VIA clocks of 1307/1024 us */
		}
		t_fr = frames_c; t_lost = ticks_lost_c; t_clk = rnd_clk; t_rn = renders; t_wf = wfaults_c;
	}
	v[4] = fl ? (fl >> 8) - 1 : ~0u; v[5] = fl ? fl & 255 : ~0u;
	if (scsi_act != t_scsi) { t_scsi = scsi_act; s_till = frames_c + 12; }
	v[6] = (s32)(s_till - frames_c) > 0 ? t_scsi & 7 : ~0u;
	/* the text: each run of '#' takes the next value, right-aligned, capped at its width; ~0 shows as dashes */
	for (i = j = 0; (x = (u8)ovl_tpl[i]); i++) {
		t[i] = (char)x;
		if (x != '#') continue;
		for (r = i, m = 1; ovl_tpl[r] == '#'; r++) m *= 10;
		x = v[j++];
		if (x != ~0u && x >= m) x = m - 1;
		for (m = r; m-- > i; ) {
			t[m] = x == ~0u ? '-' : (m == r - 1 || x) ? (char)('0' + x % 10) : ' ';
			if (x != ~0u) x /= 10;
		}
		i = r - 1;
	}
	t[i] = 0;
	if (fg != last_fg || bg != last_bg) { last_fg = fg; last_bg = bg; ovl_dirty = 1; }
	for (i = 0; t[i] && i < fbw / 8 - 1; i++) {
		if (!ovl_dirty && t[i] == ovl_txt[i]) continue;
		ovl_txt[i] = t[i];
		for (r = 0; r < OVL_H; r++) {
			g = r - 1 < 8 ? *(const volatile u8 *)(fd + (r - 1) * ks_data.mod + (u8)t[i] - 32) : 0;
			for (x = 0; x < 8; x++, g <<= 1) put_px(ra + r * fbrow, 8 + i * 8 + x, g & 0x80 ? fg : bg);
		}
	}
	ovl_dirty = 0;
}
static __attribute__((noinline, optimize("Os"))) void ovl_draw(u32 bg, u32 bg24)
{
	u32 i, x, fg;
	if ((clut_direct || clut_inv) && clut_cur) {         /* pixels are CLUT entries: the one farthest from the background's */
		u32 b = lum(clut_cur[(u8)bg]), best = 0;
		for (i = fg = 0; i < 256; i++) { x = lum(clut_cur[i]); x = x > b ? x - b : b - x; if (x > best) { best = x; fg = i; } }
	} else fg = pix24(lum(bg24) > 383 ? 0 : 0xFFFFFF);
	ovl_put(fb + rlim * fbrow, bg, fg);
}
/* On an RTG display with the board memory in system RAM (chip.c rtg_shadow copies the bitmap in front into the video
 * RAM): the line drawn into the video RAM's bottom OVL_H rows after the copy, those rows filled and the line drawn
 * whole when the overlay comes, the copy or the pointer wrote into them (top: the end of the bitmap bytes it wrote,
 * rtg_shadow) or the background changed; put back from the bitmap (chip.c rtg_rows, the pointer with it) when it
 * goes. Background the screen's colour 0 (Mac.card's CLUT, RTGINFO[VS_CLUT]): at 8 bits index 0 and the text the
 * entry farthest from it, at 16 and 32 bits black or white against it. full: the RTG display switched in. With the
 * video RAM alone, where the bitmap is the video RAM, none. */
static __attribute__((noinline, optimize("Os"))) void ovl_rtg(u32 top, int full)
{
	static u8 shown;
	static u32 lbg;
	const u8 *c = (const u8 *)RTGINFO[VS_CLUT];
	u32 y0 = fbh - OVL_H, src = RTGINFO[13], i, x, b, bg, fg;
	if (full) shown = 0;
	if (!ovl_on) { if (shown) { rtg_rows(y0, fbh); shown = 0; } return; }
	if (!RTGINFO[11] || !src || !c) return;
	b = (u32)c[0] << 16 | (u32)c[1] << 8 | c[2];
	if (fbdepth == 8) {
		u32 l0 = c[0] + c[1] + c[2], best = 0;
		for (i = bg = fg = 0; i < 256; i++) { x = c[3 * i] + c[3 * i + 1] + c[3 * i + 2]; x = x > l0 ? x - l0 : l0 - x; if (x > best) { best = x; fg = i; } }
	} else { bg = pix24(b); fg = pix24(lum(b) > 383 ? 0 : 0xFFFFFF); }
	if (!shown || bg != lbg || top > src + y0 * (RTGINFO[14] / fbh)) {
		for (i = y0; i < fbh; i++) fill_span(fb + i * fbrow, 0, fbw, bg);
		ovl_dirty = 1; shown = 1; lbg = bg;
	}
	ovl_put(fb + y0 * fbrow, bg, fg);
}

#ifndef RELEASE
/* scsi.c netlog_tick: the counters behind the status overlay (ovl_draw) as they stand, for the network console's
 * 'ACNT' record: frames_c, ticks_c, ticks_lost_c, renders, rnd_clk, wfaults_c, fd_lamp(), scsi_act */
void ovl_counts(u32 *v)
{
	v[0] = frames_c; v[1] = ticks_c; v[2] = ticks_lost_c; v[3] = renders; v[4] = rnd_clk; v[5] = wfaults_c;
	v[6] = fd_lamp ? fd_lamp() : 0; v[7] = scsi_act;
}
#endif

/* Idle frames (the idle-frame short-circuit): a render that finds the last drawn frame
 * again draws nothing and goes through no line; it keeps that frame's collisions (CLXDAT) and draws the status overlay.
 * The frame is the same when the renderer is on the M bits (mb) and: the copper list was reused (copper_run: cl_hit),
 * the kept list of the last drawn frame; no full redraw is due (the display setup's signature, the CLUT, the colours
 * the frame shows and the background as before: sig, direct, dsig, bgpx); the other cells the lines read are as then:
 * the sprites' (SPRxPT, SPRxPOS, SPRxCTL, SPRxDATA, SPRxDATB and the CPU's arming, spr_arm; VBSTOP and BEAMCON0, the end
 * of a programmed vertical blank), CLXCON, CLXCON2 and DMACON
 * (idl_sig); no c2p copy newer than the one drawn; of an interlaced picture the last drawn frame of the same field (fld_take), and no program
 * reads CLXDAT there, which has one field's collisions; and no chip RAM page the frame reads was written since: its plane rows' pages (struct rsig pl, whole
 * for this line layout: pl_ok; taken by pg_list, as a frame that is not redrawn takes them) and the pages the sprite
 * DMA read in the last drawn frame (sprite.c spr_pg, at most SPR_PGN; looked at as the planes' are). A page found written that the frame does not show costs one render. Bit 3 of the diagnostic
 * cell D_RND_BAND (A/B) draws every frame as before. */
static u32 idl_key;                     /* the last drawn frame's idl_sig (0: none may follow it idle) */
static int idl_left;                    /* so many idle frames from now one goes through its lines all the same (0: none; chips/chips.c dw_end) */
u32 rnd_idle;                           /* diag.h D_RND_IDLE: renders that drew nothing */
static __attribute__((noinline, optimize("Os"))) u32 idl_sig(const u16 *r, u32 sig, u32 slot, u32 ad)
{
	u32 i, h = sig_add(sig_add(sig_add(sig, slot), ad), (u32)r[0x098 >> 1] << 16 | r[0x10E >> 1]);
	for (i = 0x120 >> 1; i < (0x180 >> 1); i++) h = sig_add(h, r[i]);
	h = sig_add(h, (u32)r[0x1CE >> 1] << 16 | r[0x1DC >> 1]);   /* VBSTOP, BEAMCON0: the sprites' first line */
	return h | 1;
}
static __attribute__((noinline, optimize("Os"))) int idl_same(u32 cs)
{
	u32 i, k, n = 0;
	if ((dr_n && (rnd_band & 0x20)) || !rsg->pl_ok || (fld_c && clx_rd)) return 0;
	if (c2p_t) for (i = 0; i < c2p_t->nrec; i++) if (c2p_t->rec[i].gen != c2p_t->rec[i].shown) return 0;
	rsg->rec = 0;                                         /* the look lists no page (pg_frame sets it again) */
	for (i = 0; i < (u32)spr_pgn && i < SPR_PGN; i++) {
		k = spr_pg[i] & ((cs >> 12) - 1);
		if (!(rsg->chk[k >> 5] & (1u << (k & 31)))) pg_look(rsg, k, cs);
		n |= rsg->mod[k >> 5] & (1u << (k & 31));
	}
	return !n && spr_pgn <= SPR_PGN && !pg_list(rsg, cs);
}

/* Moves within a line. The copper's moves of SPRxPOS, SPRxCTL, SPRxDATA and SPRxDATB behind the channel's DMA slots (colour
 * clocks $15 + 4 x and $17 + 4 x; before the first fetches, where copper cycle s is colour clock 2 s) act where the beam is:
 * the sprite as it stood shows when its position was met before (sprite.c spr_cut), as in Battle Squadron's score panel,
 * sprites 0 and 1 moved up to 12 times along each line. Moves of the display's registers: chips/chips.c "registers within a line". */
#define SPR_LATE(reg) (12u + (((reg) >> 2) & 14u))            /* EV_AT from which the move is behind them */
/* the copper's cycles on line y with the line's registers */
static __attribute__((noinline, optimize("Os"))) const struct cop_ln *line_cop(const u16 *r, u16 dm, u32 y)
{
	u32 k = sig_add(sig_add(sig_add(sig_add(1, (u32)r[0x100 >> 1] << 16 | r[0x1FC >> 1]), (u32)r[0x92 >> 1] << 16 | r[0x94 >> 1]), (u32)r[0x8E >> 1] << 16 | r[0x90 >> 1]), (u32)r[0x1E4 >> 1] << 16 | dm);
	if (k != cop_key) { cop_lines(r[0x100 >> 1], r[0x1FC >> 1], r[0x92 >> 1], r[0x94 >> 1], r[0x8E >> 1], DIW_E(r[0x1E4 >> 1], r[0x90 >> 1]), dm); cop_key = k; }
	return &cop_l[(int)y >= cop_w.vs && (int)y < cop_w.ve];
}
/* Colours: vecs_render notes the colour that each move within a line replaces (lcol), and the chips' module gives such a line its
 * colours from one move to the next (chips/chips.c "colours within a line"). Without the module a line has its last ones. */
/* a move of reg that the module draws at its place: a display register's, from old to v (BPLCON3: the bits that Denise's pixels go by). BPLxDAT with
 * the value it has as well: the planes' DMA writes there in between */
static __attribute__((noinline, optimize("Os"))) int rg_reg(u32 reg, u16 old, u16 v)
{
	return reg - 0x100 < 0x20 ? reg != 0x106 || ((old ^ v) & 0x1CC0) : reg == 0x1FC || reg - 0x092 < 4 || reg == 0x098;
}
/* the moves of the line behind y that are made at the end of line y: one of them among those */
static __attribute__((noinline, optimize("Os"))) int rg_late(const struct cev *q, const struct cev *end, const u16 *r)
{
	const u32 l = q->line;
	for (; q < end && q->line == l && EV_LATE(*q); q++) if (r[EV_REG(*q) >> 1] != q->val && rg_reg(EV_REG(*q), r[EV_REG(*q) >> 1], q->val)) return 1;
	return 0;
}
/* the pixels of L[0, w) outside [a, b): the border of a line with BRDSPRT; with a > b [b, a): the closed part of a window */
static __attribute__((noinline, optimize("Os"))) void bs_edge(u8 *L, int a, int b, int w, u8 v)
{
	int k;
	if (a > b) { L += b; a -= b; w = 0; }
	for (k = 0; k < a; k++) L[k] = v;
	for (k = b; k < w; k++) L[k] = v;
}
/* the first w pixels of L twice each */
static __attribute__((noinline, optimize("Os"))) void dbl8(u8 *L, int w) { while (--w >= 0) L[2 * w] = L[2 * w + 1] = L[w]; }
/* the line's sprite moves of [q, e), its DMA done: what it shows. l 0: the module knows their places, q the k-th move */
static __attribute__((noinline, optimize("Os"))) int line_spr(const struct cop_ln *l, const struct cev *q, const struct cev *e, u32 k)
{
	for (; q < e; q++, k++) {
		u32 reg = EV_REG(*q);
		if (reg >= 0x140 && reg < 0x180 && EV_PL(*q) >= SPR_LATE(reg)) spr_cut((u16)reg, q->val, 2 * (l ? cop_at(l, (int)EV_PL(*q) - 1) : co->rg_at(k, EV_PL(*q))));
	}
	return spr_cut_end();
}

/* Interlace. With LACE and LOF in turn a line shows on every other row of the picture: a long field's (LOF 1) on the upper row of each two, a
 * short one's on the lower ([HRM] hard_3 "Interlaced Mode": the pointers are set anew for each field, the modulos skip the other's
 * rows). A render draws its frame's field alone, from its own list, with its own sprites and colours; the other's rows stand as on the monitor. What the next
 * render of a field compares with is therefore that field's: its tables (rsg), its M bits (MBU_RND2) and the values of fld_v, which are
 * exchanged with those in the tables' head when the field changes; the picture beginning or ending to be interlaced, all are 0 and
 * the screen is filled. While LOF stands (VPOSW written in each frame) all fields lie on the same rows: drawn as without LACE. */
static u32 last_ssig, last_dsig, lastbg = 0xffffffff, last_ck;
static int rec_ok, lr_cur, lmap[6], fl_last;        /* Scrolling (scr_move): records of the last recorded frame, which; its row mapping */
static const struct { void *p; u32 n; } fld_v[] = {
	{ &last_sig, 1 }, { &last_ck, 1 }, { &last_ssig, 1 }, { &last_dsig, 1 }, { &map_key, 1 }, { &idl_key, 1 }, { &rec_ok, 1 }, { &lr_cur, 1 }, { lmap, 6 },
	{ &fl_last, 1 }, { &fl_gap, 1 }, { &fl_was, 1 }, { &fl_off, 1 }, { &spr_pgn, 1 }, { spr_pg, SPR_PGN / 2 }, { rows_shown, 0 } };      /* 0: the screen's rows */
_Static_assert(FLD_N == 19 + SPR_PGN / 2 + MAXROWS / 32, "fld_v");
/* the picture is f (fld_c): its values and tables are the ones in use from here; f */
static __attribute__((noinline, optimize("Os"))) int fld_take(int f)
{
	u32 i, k, *s = fld_sv, *p, t, n = rnd_nl << !!f;
	if (f != fld_c) {
		if (s && !last_sig) *s = 0;                 /* unknown since it was drawn (chips/chips.c, sav_follow): so is the other one */
		for (k = 0; k < sizeof fld_v / sizeof *fld_v; k++)
			for (p = fld_v[k].p, i = fld_v[k].n ? fld_v[k].n : (fbh + 31) >> 5; i; i--) {
				t = *p; *p++ = f && fld_c && s ? *s : 0;
				if (s) *s++ = f && fld_c ? t : 0;
			}
		if (!f || !fld_c) lastbg = ~0u;
		fld_c = (u8)f;
	}
	rsg = ln_n >= n ? rsm + (f == 2) : 0;
	if (!rsg) ln_due = 1;                           /* larger ones asked for again (ln_fit) */
	return f;
}
/* the way to the pixels (vecs_render: direct) when both fields' colours are in one CLUT: 0 from the time on that a field has the colours
 * it had before and the other one has others, until they are the same. A fade, which gives each field new ones, stays as it is */
static __attribute__((noinline, optimize("Os"))) int fld_clut(int d)
{
	static u8 two;
	u32 k = sig_add(dsig, (u32)d), o = fld_sv ? fld_sv[1] : 0;
	if (!o || k == o) two = 0; else if (k == last_ck) two = 1;
	last_ck = k;
	return two ? 0 : d;
}

/* the display registers keep what the list wrote last, for the next frame's top, until the CPU writes them: Slam Tilt's
 * intro sets its display up below the picture, at line 300, for the frame after. DIWHIGH with its valid bit. Not BPLCON3's bank
 * and LOCT (con3_see) and BPLCON0's ERSY (beam_live); LACE, by which the tick turns LOF, is. Not from a list read with the copper's
 * DMA off, which need not be one (Agony, Zool 2). r: the registers as the moves before q left them; own: the frame has the CPU's writes among the
 * moves (cw_back wrote the cells). Once for a render: behind its last line, or as it is left the first time */
static __attribute__((noinline, optimize("Os"))) void rnd_keep(const u16 *r, const struct cev *q, const struct cev *end, int own)
{
	static const u8 kept[] = { 0x8E, 0x90, 0x92, 0x94, 0x02, 0x04, 0x08, 0x0A, 0x0C, 0x18, 0x1A, 0xE4, 0xFC, 0x98, 0x0E, 0x00 };
	const u16 c3 = CR(0x106), c0 = CR(0x100) & 2;
	u16 b3 = r[0x106 >> 1];
	u32 i, k;
	if (ci_off || rnd_left) return;
	cop_new &= 2;
	if (own) return;
	for (i = 0; i < sizeof kept; i++) { k = kept[i] >= 0x80 && kept[i] < 0xA0 ? kept[i] : 0x100u + kept[i]; CW(k) = r[k >> 1]; }
	for (; q < end; q++) {
		k = EV_REG(*q);
		if (k == 0x106) b3 = q->val;
		else if ((k - 0x08E < 0x0C && k != 0x096) || k - 0x100 < 0x10 || k - 0x118 < 4 || k == 0x1E4 || k == 0x1FC) custom_write(k, q->val);
	}
	CW(0x100) = (u16)((CR(0x100) & ~2) | c0);
	CW(0x106) = CON3_KEPT(c3, b3);
}
/* The rest of a render's work is not done: the next one draws the whole frame. IPL 6 or 7 */
static __attribute__((noinline, optimize("Os"))) void rnd_lost(void)
{
	int i;
	last_sig = map_key = idl_key = 0;
	for (i = 0; i < MAXROWS / 32; i++) { rows_shown[i] |= rows_now[i]; rows_now[i] = 0; }
}
void rnd_drop(void) { if (rnd_on && !in_render) { rnd_on = rnd_left = 0; cl_rd = 0xFF; rnd_lost(); } }
/* vecs_render, before a line: left for the program (A render beside the program), whose code runs until a tick goes on with it. Returns 1 when
 * the screen has gone to a card's display meanwhile: nothing more to draw */
static __attribute__((noinline, optimize("Os"))) int rnd_park(int y, const u16 *r, const struct cev *q, const struct cev *end, int own)
{
	rnd_keep(r, q, end, own);
	__asm__ volatile ("move.w #0x2600,%%sr" ::: "memory", "cc");
	rnd_left = 1; rnd_y = y;
	const u32 n = rnd_rows, d = y != 0;             /* a program that reads the counters finds this render in none of them yet */
	rnd_rows = rnd_rows0; renders -= d;
	co_sw(&rnd_sp);
	rnd_rows = n; renders += d;
	spr_clxp = &spr_clx;                            /* a read of CLXDAT turned it (chips/chips.c cx_add) */
	__asm__ volatile ("move.w #0x2300,%%sr" ::: "memory", "cc");
	if (!RTGINFO[6]) return 0;
	rnd_lost();
	return 1;
}
static void rnd_co(void)
{
	__asm__ volatile ("move.w #0x2300,%%sr" ::: "memory", "cc");
	vecs_render();
#ifdef RNDCHECK
	if (!rnd_left) rnd_check();
#endif
	__asm__ volatile ("move.w #0x2600,%%sr" ::: "memory", "cc");
	rnd_on = rnd_left = 0; cl_rd = 0xFF;
}

/* vecs_render is built for size (the cartridge's room); its per-pixel loops are in the functions it
 * calls, built for speed */
__attribute__((optimize("Os"))) void vecs_render(void)
{
	u16 *const r = rtab->r;
	static u32 last_esig, last_gen, s_bg24, s_bb, pal_key;
	static int pal_valid, clut_chk;
	u32 *const raw32 = rtab->raw32;         /* one line of chunky pixels */
	u8 *raw = (u8 *)raw32;
	static u32 scan_ssig;
	const u16 lofs = lof;                   /* LOF as this frame's list, cop, was taken */
	u32 nev, e = 0, nxe = 0, nsl = 0, y, p, i, cop = COP_LC(), pt[8], sig = 2166136261u, esig = 2166136261u, ssig, kk = 0, kn = 0;
	u32 dlo[32], dhi[32], bgpx;
	const u32 *lp;
	struct lrec *lw;
	u16 *cxr;
	struct cx *bq;
	int flip, nd, palok, vfirst = VF_NONE, ys = 1, oy = 0, hfirst = 0, full, direct, vb, mb, mq = 0, sc, pass, kd, recd = 0, scx, b0, look, vw;
	u32 cs = MREC->chip;
	int lace_frame = 0, shf = 0, firstp, lastp, hl = 1, bd;
	/* the line layout (worked out again after a copper write; lay 0), kept from line to line: lay 1
	 * bitplanes, lay 2 none */
	u16 bplcon0 = 0, ddfstrt = 0, c1;
	struct diw win;
	int lay, planes = 0, res = 0, mult, bw, words = 0, w = 0, wd = 0, cx = 0, xs = 1, ox = 0;
	int skip = 0, skip2 = 0, cut = 0, ham = 0, ehb = 0, dec = 0, hg0 = 0, hg1 = 0, bsc = 0, dbl = 0, wo = 0, over = 0, nf = 0, lf = 0, po = 0;
	int bs = 0, bs0 = 0, bs1 = 0, pad = 0;             /* sprites in the border (BRDSPRT) */
	const struct dw_run *dwq = 0;               /* the window of the line (chips/chips.c dw_scan) */
	int npl;                                    /* a line without bitplanes that is drawn all the same (chips/chips.c sp_line) */
	int nlc;                                    /* moves of colours on the line (lcol) */
	u32 lcm = 0x200;                            /* the least reg of a move that can lie within the line */
	u32 pgn = 0;                                /* the line palette's changes in the frame */
	u32 rgy = ~0u;                              /* the next line that is looked at for them */
	int nrg = 0, rgk = 0;                       /* moves of other registers on the line (rg_note); 1: it is drawn by its parts all the same */
	s32 adv1 = 0, adv2 = 0;
	s16 mod1 = 0, mod2 = 0;
	u32 tc = clk_now(), tb = 0;
	u32 dmac, dma0;

	lap_t = tc; lap_nest = rnd_part[RP_NEST];
	/* P96 Mac.card: while its RTG screen is switched in, the framebuffer (and the CLUT) is not ours;
	 * when it is switched back out, force one full redraw (background fill and CLUT included). The chunky plane of the
	 * chip set Chunky (chunky/chunky.c; rtg_was 2) lies in front of both. */
	{
		static u32 rtg_was;
		u32 r = 0;
		if (co && co->rf_look(dmacon)) rtg_was = 2;
		if (sg_p && (r = sg_p->render(rlim = ovl_on ? fbh - OVL_H : fbh))) {
			ovl_dirty |= (r >> 1) & 1;
			if (ovl_on) ovl_draw(r >> 8, 0);
			renders++; rtg_was = 2;
		} else if (RTGINFO[6]) { r = rtg_was != 1; ovl_rtg(rtg_shadow((int)r), (int)r); r = rtg_was = 1; }
		if (r) { rec_ok = 0; render_line = 0; return; }
		if (rtg_was) { rtg_was = 0; last_sig = 0; lastbg = 0xffffffff; clut_valid = 0; }   /* new signature -> full redraw */
	}
	/* the status overlay switched on or off: the screen filled with the background (also rows the picture leaves, which
	 * the overlay may have used) and drawn whole */
	{
		static u8 ovl_was;
		if (ovl_on != ovl_was) { ovl_was = ovl_on; last_sig = 0; lastbg = 0xffffffff; }
		rlim = ovl_on ? fbh - OVL_H : fbh;
	}

#ifdef RNDCHECK
	if (rnd_force) last_sig = 0;
#endif
	if (!rtab) { rec_ok = 0; return; }                /* no tables: nothing drawn (rnd_alloc) */
	struct rtab *const T = rtab;
	rnd_nl = beam_nl();
	/* the first line that shows a picture: "No data can be displayed in the vertical blanking area", which ends at $1D (PAL)
	 * or $15 (NTSC) ([HRM] hard_3 "Maximum Display Window Size", Table 3-13). A program's own beam: any line. The planes are fetched
	 * there as elsewhere, the pointers move on */
	vb = beam_var ? 0 : beam_pal ? 0x1D : 0x15;
	rnd_bk = beam_var ? (u32)beam_hcc << 16 | beam_lines : (u32)vb;
	for (i = 0; i < 256; i++) r[i] = CR(i * 2);
	cl_rd = 0xFF;
	nev = copper_run();
	/* graphics' server came too late to name the list (VERTB_LATE): COP2LC can still name one that a program has freed since. Its first words
	 * are a free chunk's header, a MOVE to $000 or so, and the copper halts. An Amiga's copper is through the list by then: the picture
	 * stays for this frame, not twice in a row */
	{
		static u8 kept;
		if ((kept = !kept && cop_halt && VERTB_LATE())) return;
	}
	/* the CPU's writes at their line among the copper's moves (chips/chips.c "CPU writes at their line"): such a frame has
	 * no rows moved and is no idle one, and cw_back writes the cells */
	const u32 ncop = nev;
	const struct cev *ev = ev_buf;
	const struct evl *const bfw = co ? co->bf_hold(ev, nev) : 0;       /* behind a WAIT for the CPU's blit: at its end */
	if (bfw) { ev = bfw->e; nev = bfw->n; }
	const struct evl *const cpw = co ? co->cw_merge(ev, nev, r) : 0;
	if (cpw) { ev = cpw->e; nev = cpw->n; }
	cl_rd = (u8)cl_cur;
	rnd_lap(RP_COPPER);
	rnd_gen = c2p_gen; rnd_rows0 = rnd_rows;
	const u8 arm = spr_arm, hit = cl_hit;                   /* the scan may be left for the program */
	const u32 slot = (u32)cl_cur, dmaw = dmacon;
	for (p = 0; p < 8; p++) pt[p] = ((u32)r[(0xE0 >> 1) + 2 * p] << 16) | r[(0xE2 >> 1) + 2 * p];
	/* signatures: sig = the display setup, esig = the colour moves (with pal_gen: the palette), ssig = sig without the
	 * values of the plane pointers and BPLCON1 (Scrolling) */
	struct cslot *const cc = cl_s ? &cl_s[cl_cur] : 0;            /* the kept list's signatures (Copper list reuse) */
	if (cc && (cc->sok & 1)) { sig = cc->sig; esig = cc->esig; }
	else {
		for (i = 0; i < nev; i++) {
			u32 reg = EV_REG(ev[i]), v = ev[i].val, k = EV_KEY(ev[i]);
			if (reg >= 0x180 && reg < 0x1C0) { esig = sig_add(esig, k ^ v); continue; }
			if ((reg ^ 0x080) < 8) continue;         /* COP1LC, COP2LC: a field's list names the other's */
			if (reg == 0x106) { esig = sig_add(esig, k ^ v); v &= 0x1DFF; }          /* bank/LOCT: colours only */
			sig = sig_add(sig, k ^ v);
		}
		if (cc) { cc->sig = sig; cc->esig = esig; cc->sok |= 1; }
	}
	for (i = 0x8E >> 1; i <= (0x94 >> 1); i++) sig = sig_add(sig, TOPREG(i));
	for (i = 0xE0 >> 1; i < (0x100 >> 1); i++) sig = sig_add(sig, r[i]);
	for (i = (0x10C >> 1) + sp_r.dat; i >= (0x100 >> 1); i--) sig = sig_add(sig, TOPREG(i));
	sig = sig_add(sig, DIWH_TOP()); sig = sig_add(sig, r[0x1FC >> 1]); sig = sig_add(sig, rnd_bk);
	dmac = dma0 = dma_start();
	/* bitplane DMA switched, planes 5 and 6 of an OCS or ECS picture of seven (BPL5DAT, BPL6DAT): drawn anew */
	const u32 dsg = sig_add(dma0 & 0x0300, (u32)r[0x118 >> 1] << 16 | r[0x11A >> 1]);
	sig = sig_add(sig, dsg);
	ssig = sig == last_sig ? last_ssig : sig_add(scr_sig(ev, nev, r, cc), dsg);   /* the same display setup: the same ssig */
	/* top-of-frame state for the log line */
	{
		u32 k = 0;
		u16 t[256];
		for (i = 0; i < 256; i++) t[i] = r[i];
		while (k < nev && ev[k].line < 0x20) { t[EV_REG(ev[k]) >> 1] = ev[k].val; k++; }
		{
			u16 bplcon0 = t[0x100 >> 1], bg = t[0x180 >> 1];
			/* two or three lists in turn (each a frame, a list's MOVE COP1LC to the other: Turrican 2 in play; Virocop's
			 * three) said once each */
			if ((cop != lastcop && cop != lastcop_b && cop != lastcop_c) || (cop == lastcop && cop_c2 != lastc2 && !fld_c) || bplcon0 != lastcon || (ncop != lastn && !fld_c && (renders & 63) == 0)) {
				logf_("[vecs] frame \006 cop \010 cop2 \010 moves \003 bplcon0 \004 diw \004/\004/\004 col0 \004 blits \005\n",
				      frames_c, cop, cop_c2, ncop, bplcon0, t[0x8E >> 1], t[0x90 >> 1], t[0x1E4 >> 1], bg, blits_c);
			}
			if (cop != lastcop) { if (cop != lastcop_b) lastcop_c = lastcop_b; lastcop_b = lastcop; }
			lastcop = cop; lastc2 = cop_c2; lastcon = bplcon0; lastn = ncop;
		}
	}
	/* Frame scan, only when the copper moves, the registers or the palette changed: the lines that
	 * show bitplanes (inside the display window, BPU > 0, BPLEN on: Worms opens its window over the whole frame
	 * and has the bitplane DMA on lines $2C-$12B only; bp: DMACON, from dma_start on: an interlaced view's window spans the whole
	 * field, e.g. 256 lines, while the screen may use fewer, WB 640x400 = 200), the palette at the
	 * first of them (refpal), whether it changes further down or HAM is used (then one CLUT cannot
	 * show the frame), and the palette the frame leaves behind: like the registers of the chips, the
	 * palette keeps what the copper wrote. dsig = signature of the colours the frame shows. Plane pointers and BPLCON1
	 * take no part in it (ssig). */
	if (ssig != scan_ssig || !last_sig || esig != last_esig || pal_gen != last_gen) {
		u16 c0 = r[0x100 >> 1], c2 = r[0x104 >> 1], c3 = r[0x106 >> 1], c4 = r[0x10C >> 1], ds = r[0x8E >> 1], de = r[0x90 >> 1], d2 = r[0x1E4 >> 1];
		int yy, chg = -1, ehb0 = 0, ehbm = 0, colev = 0, shr0 = 0, vw = 0;
		u32 k = 0, bp = dma0, wk = ~0u, wn = 0;       /* the first and the last move of the window */
		struct diw dv;
		for (i = 0; i < 32; i++) xum[i] = 0;
		xum_h = xum_p = 0;
		xm_key = ~0u;
		last_esig = esig; scan_ssig = ssig; last_gen = pal_gen;
		s_firstp = s_lastp = s_c0 = s_c1 = -1; s_early = s_fc0 = 0; s_ham = 0; s_sfm = r[0x1FC >> 1]; s_bg24 = aga_pal[0];
		dsig = 2166136261u;
		for (i = 0; i < 256; i++) T->fpal[i] = T->pal0[i] = aga_pal[i];
		diw_at(&dv, ds, DIW_E(d2, de));
		for (yy = 0; yy < (int)rnd_nl; yy++) {
			int vs, np, n0 = 0;                     /* n0: planes shown on a part of the line */
			if (rnd_want && !cpw && rnd_park(0, r, ev, ev + nev, 0)) return;
			if (yy == 0x20) { s_bb = chip_ecs && (c0 & 1) && (c3 & 0x20); s_bg24 = s_bb ? 0 : T->fpal[0]; }
			while (k < nev && ev[k].line <= (u16)yy) {
				u16 reg = (u16)EV_REG(ev[k]), v = ev[k].val;
				if (s_c0 < 0) s_early |= EARLY_BIT(reg);
				if (reg >= 0x180 && reg < 0x1C0) {
					colev = 1;
					if (aga_setcol(T->fpal, (u32)(reg - 0x180) >> 1, v, c3, c2) && s_c0 >= 0 && chg < 0) chg = yy;
					if (s_c0 >= 0) { dsig = sig_add(dsig, ((u32)yy << 16) ^ ev[k].reg); dsig = sig_add(dsig, ((u32)c3 << 16) ^ v); }
				}
				else if (reg - 0x100u < 0x10) {
					/* moved within the line: what its part before the move shows counts too */
					if (co && ev[k].reg >= (0x1Cu << 9) && ev[k].line == (u16)yy && vw && !EV_LATE(ev[k]) && (np = nplanes(c0, s_sfm))) {
						if (np > n0) n0 = np;
						if (is_ham(c0, np)) s_ham = 1;
						if (s_firstp >= 0 && is_ehb(c0, c2, np) != ehb0) ehbm = 1;
						if (xm) xm_used(c0, c2, c3, c4, np);
					}
					if (reg == 0x100) c0 = v; else if (reg == 0x104) c2 = v; else if (reg == 0x106) c3 = v; else if (reg == 0x10C) c4 = v;
				}
				else if (reg == 0x8E || reg == 0x90 || reg == 0x1E4) {
					if (wk > k) wk = k;
					wn = k + 1;
					if (reg == 0x8E) ds = v; else if (reg == 0x90) de = v;
					d2 = reg == 0x1E4 ? DIWH(v) : 0;
					diw_at(&dv, ds, DIW_E(d2, de));
				}
				else if (reg == 0x1FC) s_sfm = v;
				else if (reg == 0x096) bp = dma_set(bp, v);
				k++;
			}
			np = nplanes(c0, s_sfm);
			if (n0 > np) np = n0;
			/* The vertical window is a flip-flop, not a range: set on the line that equals the start, cleared on the
			 * one that equals the stop (the stop first when both are equal) and at the frame's start (Minimig 375e344
			 * rtl/agnus_bitplanedma.v vdiwena: "if vdiwstrt>vdiwstop : display from vdiwstrt till screen bottom"; WinUAE
			 * custom.cpp check_bpl_vdiw). A stop moved above the beam by the copper leaves the window open to the
			 * frame's end: vAmigaTS Denise/DIW/DIWH/diwsub writes DIWHIGH $2000 from line $30 under DIWSTOP $2C80, the
			 * stop becomes $02C, and its A1200 photograph shows its bands. The draw pass below
			 * keeps the same flip-flop. */
			if (yy == dv.ve) vw = 0; else if (yy == dv.vs) vw = 1;
			vs = vw && np && yy >= vb && (bp & 0x0300) == 0x0300;
			if (vs) {
				int eh = is_ehb(c0, c2, np);
				if (s_firstp < 0) { s_firstp = yy; ehb0 = eh; shr0 = (c0 & 0x0040) != 0; s_fc0 = c0; }
				else if (eh != ehb0) ehbm = 1;
				s_lastp = yy;
				if (is_ham(c0, np)) s_ham = 1;
			}
			if (vs || (u32)(yy - sp_r.y) < (u32)sp_r.n) {
				if (s_c0 < 0) { s_c0 = yy; for (i = 0; i < 256; i++) T->refpal[i] = T->fpal[i]; xm_k0 = k; xm_c[0] = c2; xm_c[1] = c3;
					/* colours changed within this first line: its palette is the one it begins with (chips/chips.c lc_top) */
					if (co && k && ev[k - 1].line == (u16)yy && (i = co->lc_top(ev, k, r, ds & 0xFF, xm_c))) { xm_k0 = i - 1; chg = yy; dsig = sig_add(dsig, esig); }
				}
				s_c1 = yy;
				if (xm) xm_used(c0, c2, c3, c4, np);           /* the frame CLUT's shown indexes */
			}
		}
		if (co) co->dw_scan(ev, wn ? wk : 0, wn, r, dma0);
		if (s_c0 < 0) { s_early = 0; for (i = 0; i < 256; i++) T->refpal[i] = T->fpal[i]; }
		s_multi = ehbm || (chg >= 0 && chg <= s_c1);
		for (i = 0; i < 256; i++) dsig = sig_add(dsig, T->refpal[i]);
		/* ECS Denise shows the border of a super-hires display in the lower two bits of each gun of
		 * COLOR00 (WinUAE drawing.cpp update_bordercolor, lts_ecs_shres_dshres) */
		if (shr0 && chip_ecs && !chip_aga) s_bg24 = ecs_shres24(s_bg24, 1);
		dsig = sig_add(dsig, s_bg24);
		if (ehb0 && !ehbm) for (i = 0; i < 32; i++) T->refpal[32 + i] = half24(T->refpal[i]);    /* for the CLUT */
		if (chip_ecs && !chip_aga) ecs_shres_pal(T->refpal, T->refpal);                                  /* ECS super-hires */
		/* the frame's own last colours, which the next one begins with (pal0): a change behind last_gen. One the CPU has written meanwhile stands */
		if (colev) for (i = 0; i < 256; i++) if (aga_pal[i] != T->fpal[i] && aga_pal[i] == T->pal0[i]) { aga_pal[i] = T->fpal[i]; pal_gen++; }
		/* a palette that changes down the frame: the frame CLUT when its colours fit, half colours on some lines too (fpal free from here) */
		xm_ehb = ehb0;
		s_xm = clut_own && xm && s_multi && !s_ham && xm_build(ev, nev, s_bg24);
		clut_chk = 1;
	}
	firstp = s_firstp; lastp = s_lastp;
	lace_frame = (s_fc0 & 4) && lof_w < LOF_ST;
	shf = fld_take(lace_frame ? 1 + !lofs : 0) == 2;
	ys = 1 + lace_frame;
	/* the tick's wait for the copper's display start; on a scaled beam as long as with the Amiga's colour clock, so that
	 * programs have that time between two long renders */
	render_line = firstp > 0 ? (u32)firstp * beam_own / beam_lq : 0;
	if (render_line > frame_lines * 2 / 3) render_line = frame_lines * 2 / 3;      /* there are that many lines behind the taking of VERTB: a picture from line 299 on held every later render back */
	renders++;
	rnd_lap(RP_SIG);
	if (!fb || !rgbl) { rec_ok = 0; return; }
	direct = !clut_own || s_ham ? 0 : !s_multi ? 1 : s_xm ? 2 : 0;          /* 2: the frame CLUT */
	if (lace_frame) direct = fld_clut(direct);
	clut_inv = co && clut_own && !direct ? co->hp_inv : 0;
	clut_chk |= direct != last_direct;
	bd = co && clut_chk ? co->bd_runs(ev, nev, r, direct, dma0) : 0;      /* the frame's own palette; the border's colours, their CLUT entries with them */
	if (clut_own && (clut_chk || !clut_valid)) {
		if (direct == 2) clut_load(xm->clut); else if (direct) clut_load(T->refpal); else if (clut_inv) { pal_valid = 0; clut_load(co->hp_clut); } else clut_rgb332();
	}
	clut_chk = 0;
	clut_direct = direct;
	bgpx = direct == 1 && !s_bb ? 0 : direct ? bord_px(direct == 2 ? xm->clut : T->refpal, lastbg, s_bg24) : pix24(s_bg24);
	full = sig != last_sig || direct != last_direct || (direct != 1 && dsig != last_dsig);
	/* only the plane pointers or BPLCON1 changed: the rows are reused (Scrolling, scr_move) */
	sc = full && last_sig && ssig == last_ssig && direct == last_direct && (direct || dsig == last_dsig) && !s_multi && rec_ok;
	/* the same with a palette that changes down the frame: no rows moved, but lines that stay (line_f) */
	flip = full && last_sig && ssig == last_ssig && direct == last_direct && (direct == 1 || dsig == last_dsig) && rec_ok;
	/* another border colour: with the chips' module bd_fill's (below), but under the overlay */
	if (direct != last_direct || lastbg == ~0u || (bgpx != lastbg && (!co || ovl_on))) { fill_px(bgpx); full = 1; sc = flip = 0; }
	lastbg = bgpx;
	last_direct = direct; last_dsig = dsig; last_ssig = ssig;
#ifdef RNDCHECK
	rnd_dsig = dsig;
#endif
	if (full) last_sig = sig;
	roll = (roll + 1) & 63;
	/* modified pages or the rolling band (Render policy, above) */
	mb = mbit_self == 1 && !(rnd_band & 1) && rsg;
	{
		static int last_mb = -1;
		if (mb != last_mb) { last_mb = mb; map_key = 0; puts_(mb ? "[vecs] renderer: modified pages (M bits)\n" : "[vecs] renderer: rolling band\n"); }
	}
	if (!mb || cpw || (rnd_band & 2)) sc = 0;
	if (!mb || (rnd_band & 0x10)) flip = 0;
	if (!mb && lace_frame) full = 1;                  /* the blits' ranges are looked at by one field alone */
	if (sc) full = 0; else if (full) rnd_full++;
	if (mb) for (i = 0; i < PG_BITS / 32; i++) { rsg->chk[i] = 0; rsg->mod[i] = 0; }
	/* the last drawn frame again: nothing drawn (Idle frames, above) */
	{
		u32 ik = mb && cc && cc->ok && !(rnd_band & 8) ? idl_sig(r, sig, slot, (u32)arm << 16 | dmaw) : 0, c0 = clk_since(tc);
		if (ik && ik == idl_key && hit && !full && !bd && idl_same(cs) && (!idl_left || --idl_left)) {
			rnd_idle++;
			if (fl_last) { fl_gap = 1; fl_last = 0; }
			rnd_copclk += c0;                                    /* up to the look at the pages, */
			rnd_lap(RP_SETUP);                                   /* which is this frame's setup */
			if (ovl_on) ovl_draw(bgpx, s_bg24);
			CW(0x00E) = (u16)(spr_clx | 0x8000);
			rnd_lap(RP_END);
			return;
		}
		idl_key = ik;
	}
	lm_next = 0;
	/* take the blitter's dirty ranges (we run inside the VIA tick, where no Amiga code and so no
	 * blit runs; chip.c adds them at IPL 7) */
	nd = mb && !(rnd_band & 0x20) ? 0 : dr_n;        /* a blit's writes set the M bits as the program's do */
	if (nd > 32) nd = 32;
	for (i = 0; i < (u32)nd; i++) { dlo[i] = dr_lo[i] - 2; dhi[i] = dr_hi[i] + 2; }
	dr_n = 0;
	/* sprites (sprite.c): the registers as the CPU left them; the DMA and the copper's moves follow
	 * line by line */
	cxr = co ? co->cx_new() : 0;               /* a program that reads CLXDAT: a word for each line's collisions (chips/chips.c) */
	spr_frame(r, arm);
	if (cpw) co->cw_back();
	/* line palette: one for the frame (refpal), or replayed from the frame's start when it changes */
	lp = T->refpal;
	if (s_multi) { for (i = 0; i < 256; i++) T->fpal[i] = T->pal0[i]; lp = T->fpal; pal_valid = 0; }
	if (direct == 2) xm_line(T->fpal, 0, 1);
	palok = !s_multi && pal_valid && pal_key == dsig;
	lay = 0;
	rnd_copclk += clk_since(tc);
	rnd_lap(RP_SETUP);
	tc = clk_now();
	/* a reused frame (sc) goes through its lines twice: the first pass records them, scr_move moves their rows, the
	 * second draws what is left */
	for (pass = sc ? 0 : 1; pass < 2; pass++) {
	lw = rsg && (!pass || full) ? rsg->lr[lr_cur] : 0;          /* the lines recorded: a reused frame, a full redraw */
	if (lw) { recd = 1; for (y = 0; y < rnd_nl; y++) lw[y].f = 0; }
	kd = 1; scx = lw || sc; b0 = look = pass; bq = 0; nxe = 0; vw = lf = 0; if (co) dwq = co->dw_run;
	for (y = 0; y < rnd_nl; y++) {
		int row, rowe, draw, dpf, swiv, sm, out, band, sp, st;
		const u8 *cl;                                    /* the line's pixels from a c2p copy (c2p_at) */
		const u32 *lpal;
		int hk, hb, mix;                                 /* hb: a HAM line held in bytes; mix: super-hires pixels mixed in pairs */
		u32 lsig;
		if (rnd_want && pass) {                          /* an interrupt is due: it is let in between two lines */
			if (rnd_park((int)y, r, ev + e, ev + nev, cpw != 0)) return;
			bq = 0;
		}
		nlc = 0;
		if (y >= nxe) {                                  /* the copper's moves of this line (nxe: the next one's line, or that of another window) */
		while (e < nev && ev[e].line <= y) {
			lay = 0; lm_next = 0;
			u16 reg = (u16)EV_REG(ev[e]);
			if (ev[e].reg >= lcm && reg - 0x120u >= 0xA0 && (r[reg >> 1] != ev[e].val || reg - 0x110u < 0x10) && co && !EV_LATE(ev[e]) && nrg < RG_N && rg_reg(reg, r[reg >> 1], ev[e].val)) {
				co->rg_note[nrg].e = e; co->rg_note[nrg++].old = r[reg >> 1];
			}
			r[reg >> 1] = ev[e].val;
			if (reg >= 0xE0 && reg < 0x100) { p = (reg - 0xE0) >> 2; pt[p] = ((u32)r[(0xE0 >> 1) + 2 * p] << 16) | r[(0xE2 >> 1) + 2 * p]; }
			else if (reg >= 0x180 && reg < 0x1C0) {
				if (s_multi) {
					const u32 n = ((reg - 0x180) >> 1) + (chip_aga ? r[0x106 >> 1] >> 8 & 0xE0 : 0), o = T->fpal[n];
					if (aga_setcol(T->fpal, (u32)(reg - 0x180) >> 1, ev[e].val, r[0x106 >> 1], r[0x104 >> 1])) {
						palok = 0; pgn++;
						if (ev[e].reg >= lcm) {
							if (co && !EV_LATE(ev[e]) && nlc < LCOL_N) { struct lcol *const q = &co->lcol[nlc++]; q->rgb = o; q->nw = T->fpal[n]; q->at = EV_PL(ev[e]); q->n = n; q->e = e; }
						}
						else if (ev[e].reg < 0x200) nlc = 0;  /* the CPU's: from the line's start, and the moves before it too */
						if (direct == 2 && e >= xm_k0) xm_mark(reg, r[0x106 >> 1]);     /* the frame CLUT's map */
					}
				}
			}
			else if (reg == 0x8E || reg == 0x90) { r[0x1E4 >> 1] &= ~DIWH_ON; lcm = 0x200; }
			else if (reg == 0x1E4) r[0x1E4 >> 1] = DIWH(ev[e].val);
			else if (reg == 0x098 && chip_aga) r[0x10E >> 1] = 0;     /* CLXCON resets CLXCON2 (AA p. 18; chip.c custom_write) */
			else if (reg >= 0x120 && reg < 0x180) {
				spr_ln = (int)y;
				if (!pass) ;
				else if (EV_AT(ev[e]) < SPR_LATE(reg < 0x140 ? reg * 2u : reg)) spr_move(reg, ev[e].val);
				else if (reg < 0x140) spr_move(reg | 1, ev[e].val);     /* a pointer behind its first slot: the next line's */
				else {
					if (co && spr_attd(reg, ev[e].val)) rgk = 1;
					if (!nsl) nsl = e + 1;
				}
			}
			else if (reg == 0x1FC) { if (pass) spr_fmode(ev[e].val); }
			else if (reg == 0x096) dmac = dma_set(dmac, ev[e].val);
			e++;
		}
		nxe = e < nev ? ev[e].line : 0xFFFF;
		if (dwq) {                                       /* another window, from this line on or later */
			while ((int)y >= dwq[1].line) { dwq++; lay = 0; }
			if (nxe > (u32)dwq[1].line) nxe = (u32)dwq[1].line;
		}
		rgy = nrg | rgk || (dwq && dwq->n) ? y : e < nev && EV_LATE(ev[e]) ? ev[e].line - 1u : ~0u;
		}
		LLAP(RP_LEND);
		/* registers moved within the line, or more than one closed part of its window: laid out from what the module says, drawn by it */
		if (y >= rgy) {
			const int lt = e < nev && EV_LATE(ev[e]), n = dwq && dwq->n;
			if ((lt && ev[e].line == y + 1 && rg_late(&ev[e], &ev[nev], r)) || n) rgk = 1;
			if (nrg | rgk) {
				diw_at(&win, r[0x8E >> 1], DIW_E(r[0x1E4 >> 1], r[0x90 >> 1]));
				nrg = co && (y == (u32)win.vs || vw) && y != (u32)win.ve ? co->rg_line(nrg, y, e, r, dmac, pt, win.hs, win.he, dwq, rgk) : 0;
				if (nrg) lay = 0;
				rgk = 0;
			}
			rgy = n ? y + 1 : lt && ev[e].line > y + 1 ? ev[e].line - 1u : ~0u;
		}
		if (!lay) {
			npl = 0;
		relay:
			/* the line's layout from the registers: it holds until the copper's next write */
			diw_at(&win, r[0x8E >> 1], DIW_E(r[0x1E4 >> 1], r[0x90 >> 1]));
			bplcon0 = r[0x100 >> 1];
			/* DMACON BPLEN off: no fetch, the plane pointers stand (Guardian: its list switches it off for two lines) */
			planes = nrg ? co->rg_out->planes : !npl && (dmac & 0x0300) == 0x0300 ? nplanes(bplcon0, r[0x1FC >> 1]) : 0;
			res = (chip_ecs && (bplcon0 & 0x0040)) ? 2 : (bplcon0 & 0x8000) ? 1 : 0;     /* SHRES: ECS Denise and later */
			mult = 1 << res;
			bw = chip_aga ? bwsh[r[0x1FC >> 1] & 3] : 0;
			{ int d[2]; words = ddf_n(d, r[0x92 >> 1], r[0x94 >> 1], bplcon0, res, bw); ddfstrt = (u16)d[0]; }
			nf = PL_DMA(bplcon0, planes);                      /* the planes fetched */
			mod1 = (s16)r[0x108 >> 1]; mod2 = (s16)r[0x10A >> 1];
			/* no even step from line to line: 1 BSCAN2; 2 an OCS start below $18, which the end of a line's fetch leaves shut until the
			 * beam is at $18 again, so that every second line is fetched */
			bsc = chip_aga ? r[0x1FC >> 1] >> 14 & 1 : !chip_ecs && ddfstrt < 0x18 ? 2 : 0;
			if (npl && words <= 0) { ddfstrt = 0x38; words = 20 << res; }     /* no fetch: any place */
			lay = !npl && (planes == 0 || words <= 0 || words > MAXW / 16 - 2 || (!chip_aga && words > (res == 2 ? 128 : 64))) ? 2 : 1;
			if (lay == 1) {
				/* all in 35 ns units (1/4 lores pixel), then playfield pixels. BPLCON1: PF1H scrolls the odd
				 * planes (playfield 1), PF2H the even planes (playfield 2); HRM "Playfield Horizontal Scrolling".
				 * The first write to BPL1DAT opens the display, planes and sprites (Minimig denise.v display_ena): the window's cut pixels
				 * left of the unscrolled fetch are the border, black with BRDRBLNK (the photographs of vAmigaTS Agnus/DDF/AGADDF
				 * agaddf1, 5, 7, 12). From there on the window is shown whole: the scroll delay's pixels
				 * and those after the last fetched one are colour 0 of the playfield. A window that fits the screen (lores doubled) has its
				 * place by its own width; one that is wider, or open to the line's end, by what it has of the fetch (a delay of whole
				 * words and the wait for the grid kept), so that a scroll moves the pixels and not the picture (wo, over: the pixels
				 * behind that). Those right of the Mac's screen are left out. A programmed beam's window, and one without the chips'
				 * module, ends there. The sprites show over the delay's pixels: Cannon Fodder's side panel is sprites at H $80 in a
				 * window from $81 with DDFSTRT $38 and scroll 15. po: blank pixels put before the fetch in raw, whole longs
				 * of the planes. wo: the width that the scale goes by. */
				int m = 2 - res + bw, lead = m >= 2 ? 16 : m == 1 ? 8 : 4, dl, dl2, b0;
				c1 = r[0x102 >> 1];
				dl = (c1 & 15) << 2; dl2 = ((c1 >> 4) & 15) << 2;
				if (chip_aga) {                                   /* 16/32/64 lores px */
					dl |= ((c1 >> 8) & 3) | (((c1 >> 10) & 3) << 6);
					dl2 |= ((c1 >> 12) & 3) | (((c1 >> 14) & 3) << 6);
				}
				/* The shifters load at places a fetch width (64 << bw >> res) apart that the line's colour clocks
				 * give (the fetch grid from $18), not DDFSTRT: after a start off the grid the pixels wait for the
				 * next place of the scroll value (WinUAE drawing.cpp delayoffset, Minimig denise_bitplanes.v
				 * extra_delay). Banshee's 256 pixels from DDFSTRT $48 with FMODE 3, scroll 32-63. */
				m = ((64 << bw) >> res) - 1; b0 = ((int)ddfstrt - 0x18) * 8;
				dl = (dl - b0) & m; dl2 = (dl2 - b0) & m;
				/* The window's edges on this line: [hs, he) without [hg0, hg1), where it is closed (chips/chips.c dw_scan). A screen
				 * wider than its display has a stop that the line does not meet (DIWSTOP past $1FF, its H8 cleared by DIWHIGH): open to the
				 * line's end and from the next one's start on to the stop. That first part left out when it ends before the fetch; else
				 * the closed part is shown as colour 0 without sprites. */
				{
					int hs = win.hs, he = win.he, sb, fit;
					hg0 = hg1 = over = 0;
					if (nrg) { hs = co->rg_out->hs; he = co->rg_out->he; }
					else if (dwq) {
						hs = dwq->hs; he = dwq->he; hg0 = dwq->g0; hg1 = dwq->g1;
						if (!npl && hg1 > hg0 && hg0 <= 2 * (int)ddfstrt + lead + 1) { hs = hg1; hg1 = hg0; }
					}
					hg0 = (hg0 - hs) * mult; hg1 = (hg1 - hs) * mult;
					fit = he < 456 && hg1 <= hg0;
					/* BPLCON3 BRDSPRT without BRDRBLNK, BPLCON0 ECSENA (WinUAE drawing.cpp bordersprite): sprites show in
					 * the border, too (Banshee's score panel). The line is then the normal display's 320 pixels from $81,
					 * wider for a wider window: colour 0 outside the window [bs0, bs1) and the fetch, whose first pixel
					 * lies at pad of the line's buffer */
					bs = chip_aga && (bplcon0 & 1) && (r[0x106 >> 1] & 0x22) == 2 && !beam_var && hg1 <= hg0;
					pad = 0;
					if (bs) {
						bs0 = hs; bs1 = he;
						if (hs > 0x81) hs = 0x81;
						if (he < 0x81 + 320) he = 0x81 + 320;
						bs0 = (bs0 - hs) * mult; bs1 = (bs1 - hs) * mult;
					}
					b0 = (hs - 2 * (int)ddfstrt - lead - 1) * 4;
					sb = b0 / (4 >> res);
					w = (he - hs) * mult;
					cut = po = 0; wo = w;
					if (bs) { if (!npl && bs0 < -sb) bs0 = -sb; if (bs0 > bs1) bs0 = bs1; }
					else {
						if (w << !res > (int)fbw) fit = 0;
						if (sb < 0 && !npl) { cut = -sb; w -= cut; b0 = sb = 0; }
						if (!fit) {
							int g = -(((int)ddfstrt - 0x18) * 8) & m;
							g += (dl - g) & ~63;
							wo = words * 16 + (g > 0 ? g / (4 >> res) : 0) - sb;
							if (wo > w || w <= 0) wo = w;
							if (beam_var || !dwq) w = wo;
							over = w - wo;
						}
					}
					skip = (b0 - dl) / (4 >> res); skip2 = (b0 - dl2) / (4 >> res);
					if (bs) {
						int s = skip < skip2 ? skip : skip2;
						if (s < 0) pad = (31 - s) & ~31;
						skip += pad; skip2 += pad;
						if (pad + words * 16 > MAXW || skip + w > MAXW) w = 0;
					} else {
						if (skip < 0) { po = (31 - skip) & ~31; skip += po; skip2 += po; }
						if (w > MAXW - skip) { over -= w - (MAXW - skip); w = MAXW - skip; }
					}
					hg0 -= cut; hg1 -= cut;                                   /* from the first shown pixel (L[0]) */
					win.hs = hs;                                              /* the sprites' x0 below */
					/* a move before these places (cop_at: up to the fetch copper cycle s is colour clock 2 s) shows from the line's first pixel on */
					lcm = (u32)hs >> 1 < ddfstrt ? (u32)hs >> 1 : ddfstrt;
					lcm = ((lcm >> 1) + 1) << 9;
				}
				ham = is_ham(bplcon0, planes); ehb = is_ehb(bplcon0, r[0x104 >> 1], planes);
				/* output: super-hires wider than the screen is shown 2:1; lores is doubled when it fits, or when the
				 * normal 320 pixels would: an overscan window (Sensible World of Soccer, 336) keeps its pixels' shape */
				dec = res == 2 && wo > (int)fbw;
				/* a programmed beam's screens are laid out in super-hires pixels (3.1 workbench/monitors/<driver>.h
				 * PIX_RES_X at 35 ns): a hires pixel is doubled too when it fits, a lores one shown on four (dbl: the
				 * line's pixels doubled first; Multiscan's Low Res and Extra-Low Res fill the width) */
				dbl = beam_var && res == 0 && wo * 4 <= (int)fbw;
				wd = dec ? w >> 1 : w << dbl;
				xs = ((res == 0 || (beam_var && res == 1)) && ((wo << dbl) * 2 <= (int)fbw || (!beam_var && fbw >= 640))) ? 2 : 1;
				adv1 = words * 2 + mod1; adv2 = words * 2 + mod2;
				kd = 1; bq = 0;
			}
			if (npl) { lay = 0; goto byhand; }
		}
		/* DMACON DMAEN + SPREN: the sprites with DMA. A line's bitplane fetch takes the cycles of those whose slots it reaches
		 * (sprite n's at $15 + 4n and two behind; WinUAE custom.cpp bprun). Worms: from DDFSTRT $28 sprites 5-7 have none. */
		if ((int)y == win.ve) vw = 0; else if ((int)y == win.vs) vw = 1;
		if (lay == 2 || (bsc == 2 && lf)) lf = 0; else lf = vw;      /* the line is fetched */
		sm = !pass ? 0 : spr_dmaq(y, (dmac & 0x0220) != 0x0220 ? 0 : lf && ddfstrt < 0x34 ? (ddfstrt - 0x14) >> 2 : 8);
		if (nsl) { sm = line_spr(nrg ? 0 : line_cop(r, dmac, y), &ev[nsl - 1], &ev[e], nsl - 1); nsl = 0; }
		LLAP(RP_LSPR);
		LLAP(RP_LLAY);
		if (!lf) {
			/* without bitplanes: drawn for the border's sprites, or a playfield that the copper writes (sprite.c, its end) */
			if (nrg) goto next;
			if (!pass || !sp_r.on || (int)y < vb || !(npl = co->sp_line((int)y, sm, e, r, dmac, vw))) continue;
			goto relay;
		}
	byhand:
		if (w <= 0) goto next;
		if (lay == 1 || npl) {
			if ((int)y < vb) goto next;
			/* the line's place on the Mac screen, once per layout and only for a line that shows: where its window starts, as on
			 * the Amiga's monitor (chips/chips.c dw_line). Without the module: centred by its width */
			if (!npl) lay = 3;
			if (co) {
				const int o = dec ? over >> 1 : over << dbl, n = wd - o;
				const int *g = co->dw_line(win.hs * 4 + cut * (4 >> res), wd, xs, dec ? 1 : 2 - res, o);
				ox = g[0]; cx = g[1]; wd = g[2];
				if (over > 0 && !cxr && cx + wd <= n) w -= over;      /* what lies behind the fetch is not on the screen */
			} else {
				cx = 0;
				if (wd * xs > (int)fbw) { cx = (wd - (int)fbw / xs) / 2; wd = (int)fbw / xs; }
				ox = ((int)fbw + (((wo - w) << dbl) - wd) * xs) / 2;
			}
		}
		if (vfirst == VF_NONE) {
			LLAP(RP_LMAP);
			/* Non-interlaced: the lines at the height of the normal display's lines, the normal display (PAL lines
			 * $2C-$12B, NTSC $2C-$F3: HRM hard_3 "Display window", normal DIWSTRT $2C81, DIWSTOP $2CC1 or $F4C1) on
			 * the full Mac screen height (PAL 256 -> 480 rows: also the right aspect for 1:2 hires pixels on a 4:3
			 * screen), widened to a window that reaches outside it; a shorter window is a band at its own place,
			 * the rest of the screen the border colour (an intuition alert of 52 lines at $2C: the top 97 rows), as
			 * on the Amiga's monitor. A variable beam (VARBEAMEN, a programmed frame): the window 1:1 and centred
			 * when its lines fit the Mac screen's height (Multiscan's 480 on 480 rows), else on the full height; each line
			 * on two rows when they fit and a line is about as high as two of the shown pixels are wide (Euro36's 200 lines
			 * of hires pixels: PIX_RES 22 x 44). On a 4:3 monitor a line is 6 C / L super-hires pixels high with C colour
			 * clocks a line and L lines; Multiscan's square pixels (22 x 22) come to 1.45 (122, 506; the blanking), so twice
			 * the width, less a quarter, is C / L >= 7 / 5 of a quarter pixel (m4: Mac pixels on four of them). Interlaced: 2 x the
			 * field lines; 1:1 and centred when they fit (NTSC 400 in 480), else scaled. */
			int f = !npl ? (int)y : firstp < 0 ? 0x2C : firstp;       /* the picture's first line, whichever comes first */
			vfirst = f; hfirst = win.ve - win.vs;
			/* the Amiga's beam: the span of the lines that show bitplanes, not the window's (Gloom: a 5-line bar whose
			 * DIWHIGH ends it at line $23, then its view from line $2A; Monkey Island: a window on lines $05-$13F, its
			 * planes on from $2C by BPLCON0) */
			if (!beam_var || !(dma0 & 0x0100) || lastp + 1 - f > hfirst) hfirst = lastp + 1 - f;
			if (hfirst <= 0) hfirst = 1;
			hl = (firstp >= 0 && lastp >= firstp) ? lastp - firstp + 1 : hfirst;
			oy = (lace_frame && 2 * hl <= (int)fbh) ? ((int)fbh - 2 * hl) / 2 : -1;
			if (!lace_frame && beam_var && hfirst <= (int)fbh) {
				int m4 = dec ? 2 : xs << (res + dbl);
				oy = ((int)fbh - hfirst) / 2;
				if (2 * hfirst <= (int)fbh && beam_hcc * m4 * 5 >= beam_lines * 7) {      /* the scaled rows, two a line */
					oy = -1; vfirst -= ((int)fbh / 2 - hfirst) / 2; hfirst = (int)fbh / 2;
				}
			}
			if (!lace_frame && !beam_var) {
				int nh = 0x2C + (beam_pal ? 256 : 200), lo = vfirst < 0x2C ? vfirst : 0x2C;
				if (vfirst + hfirst > nh) nh = vfirst + hfirst;
				vfirst = lo; hfirst = nh - lo;
			}
			if (pass) {
			{ static int last_oy = -2; if (oy != last_oy) { last_oy = oy; fill_px(bgpx); full = 1; } }   /* bars: no leftovers */
			if (!full || lmap[0] != vfirst || lmap[1] != hfirst || lmap[2] != hl || lmap[3] != oy || lmap[4] != ys || lmap[5] != shf) flip = 0;
			if (flip) {
				fl_sig = !fl_off; fl_hit = fl_n = 0;
				if (fl_off) fl_off--;
				flip = fl_sig || fl_gap;
			}
			if (flip) {
				rsg->pl_n = 0; rsg->rec = fl_gap; rsg->pl_ok = 0; map_key = sig_add(sig, fld_c);
			} else
			if (mb) mq = pg_frame(rsg, sig_add(sig, fld_c), cs, full);    /* the lines look at their pages (mq) */
			if (chip_aga && !npl) { /* the fetch layout of the first display line, when it changes */
				static u32 lastlay;
				u32 lay = sig_add(sig_add(sig_add(sig_add(bplcon0, r[0x1FC >> 1]), ((u32)ddfstrt << 16) | r[0x94 >> 1]), ((u32)words << 16) | (u16)mod1), ((u32)skip << 16) | (u32)w);
				if (lay != lastlay) {
					lastlay = lay;
					logf_("[vecs] aga line \003 bplcon0 \004 fmode \004 ddf \004/\004 words \002 mod \004 skip \003 w \003 diw \004/\004 diwh \004 con1 \004 con3 \004 con4 \004",
					      y, bplcon0, r[0x1FC >> 1], ddfstrt, r[0x94 >> 1], words, (u16)mod1, skip, w, r[0x8E >> 1], r[0x90 >> 1], r[0x1E4 >> 1] & DIWH_ON ? r[0x1E4 >> 1] : 0xffff, c1, r[0x106 >> 1], r[0x10C >> 1]);
					puts_(direct ? " clut direct\n" : clut_own ? " clut rgb332\n" : "\n");
				}
			}
			}
			LLAP(RP_LFIRST);
		}
		if (wd <= 0) {                                   /* beside the screen: its collisions alone */
			if (!pass || !cxr) goto next;
			cl = 0; st = sp = out = band = row = rowe = 0;
			goto hidden;
		}
		row = (((int)y - vfirst) * (int)fbh) / hfirst;
		rowe = (((int)y - vfirst + 1) * (int)fbh) / hfirst;
		if (oy >= 0) { row = oy + ys * ((int)y - vfirst) + shf; rowe = row + 1; }
		else if (lace_frame) { int s = 2 * ((int)y - vfirst) + shf; row = s * (int)fbh / (2 * hl); rowe = (s + 1) * (int)fbh / (2 * hl); }
		draw = full; st = 0;
		if (npl) { cl = raw; if (flip) draw = 0; if ((npl & 4) || ((npl & 2) && sc)) draw = 1; goto bysprite; }
		if (scx) {
		if (lw) {
			/* the line's record (Scrolling); its key once per layout: the planes' offsets from plane 0 hold along it
			 * when all planes move on alike (else no key: not reused) */
			struct lrec *q = &lw[y];
			if (kd) {
				u32 h = sig_add(sig_add(sig_add(sig_add(sig_add(2166136261u, bplcon0 | (u32)r[0x1FC >> 1] << 16), ((u32)r[0x104 >> 1] << 16) | r[0x106 >> 1]),
				                                ((u32)r[0x10C >> 1] << 16) | (u16)words), ((u32)(u16)mod1 << 16) | (u16)mod2), ((u32)w << 16) | (u16)cut);
				h = sig_add(sig_add(h, ((u32)cx << 16) | (u16)wd), ((u32)ox << 16) | ((u32)xs << 8) | ((u32)dec << 1) | (u32)ham);
				if (ham) h = sig_add(h, (u32)skip);
				if (hg1 > hg0) h = sig_add(h, (u32)hg0 << 16 | (u16)hg1);
				kn = bsc || dbl || bs || nrg ? 0 : sig_add(h, (u32)skip2 - (u32)skip) | 1;
				for (p = 1; p < (u32)nf; p++) h = sig_add(h, (((pt[p] & chip_mask) - (pt[0] & chip_mask)) << 3) + (u32)((p & 1) ? skip2 : skip) - (u32)skip);
				kk = bsc || dbl || bs || nrg || (planes > 1 && adv1 != adv2) ? 0 : h | 1;
				kd = 0;
			}
			q->o = ((pt[0] & chip_mask) << 3) + (u32)(skip - po);
			/* blank pixels: only in place */
			q->k = kk; q->kn = kn; q->a = adv1 * 8; q->ox = (u16)ox; q->wm = (u16)(wd * xs);
			q->sk = (u16)(skip | po << 7);
			q->f = (u8)(LF_SHOWN | (po || skip + w > words * 16 ? LF_BLANK : 0) | (xs == 2 ? LF_X2 : 0) | (dec ? LF_DEC : 0)
			            | ((skip == skip2 || planes < 2) && !ham && !(res == 2 && chip_ecs && !chip_aga) ? LF_ONE : 0));
		}
		if (!pass) goto next;
		if (sc) { int a = rsg->act[y] & 15; if (a == SA_DRAW) draw = 1; else if (a == SA_STRIP) st = 1; }
		}
		LLAP(RP_LMAP);
		if (bsc) lm_next = 0;                            /* no even step from line to line: each line looked at */
		if (flip) draw = line_f(rsg, (int)y, pt, nf, words, adv1, adv2, cs, &lw[y], &rsg->lr[lr_cur ^ 1][y]);
		else if (!draw && nd)
			for (p = 0; p < (u32)nf && !draw; p++) {
				u32 a = pt[p] & chip_mask, b = a + (u32)words * 2, k;
				for (k = 0; k < (u32)nd; k++) if (a < dhi[k] && b > dlo[k]) { draw = 1; break; }
			}
		if (mq) draw = line_m(rsg, (int)y, draw, pt, nf, words, adv1, adv2, cs);
		cl = c2p_t && !nrg ? c2p_at(pt, planes) : 0;
		LLAP(RP_LDIRTY);
		if (cl && (c2p_fresh || flip)) draw = 1;                   /* a newer copy than the one drawn */
	bysprite:
		lsig = sm ? spr_sig(sm) : 0;                     /* what the sprites show on this line */
		sp = !rsg || lsig != rsg->ls[y];                 /* no tables for the beam's lines: each one drawn */
		if (sp && rsg) rsg->ls[y] = lsig;
		LLAP(RP_LSSIG);
		band = !mb && !draw && !sp && (y & 63) == roll;  /* the rolling band alone */
		sp = sp && !draw;                                /* the sprites alone */
		draw = draw || sp || band;
		if (st) { if (draw) st = 0; else draw = 1; }     /* the exposed strip alone (Scrolling) */
		if (rowe > (int)rlim) rowe = (int)rlim;
		out = draw && row >= 0 && rowe > row;
		/* CLXDAT (sprite.c "Collisions on demand"): the collisions of every shown line, also of the lines not drawn. Bit 0
		 * (b0: looked for): with no plane enabled in CLXCON every pixel matches */
	hidden:
		if (look) {
			if (cxr) { spr_clxp = cxr + y; b0 = 1; }       /* on every line, each for itself */
			if (!(r[0x098 >> 1] & 0x0FC0) && !(chip_aga && (r[0x10E >> 1] & 0xC0))) *spr_clxp |= 1;
			if (*spr_clxp & 1) { b0 = 0; if (!cxr) look = 0; }     /* found: no more looking this frame */
		}
		if ((out && sp) || (!out && sm)) rnd_sprlines++;
		if (band && out) tb = clk_now();
		LLAP(RP_LSEL);
		if (out || sm || b0) {
			int eshr = res == 2 && chip_ecs && !chip_aga;     /* ECS Denise super-hires (ecs_shres_line) */
			int rr, nh = 1, pw, x0, en, cxp, nb, bpp = fbdepth == 8 ? 1 : fbdepth == 16 ? 2 : 4;
			/* the window's closed part [g0, g1): playfield colour 0, no sprite pixel (sprite.c spr_pixels) */
			int g0 = 0, g1 = 0, e0 = bs0, e1 = bs1, ed = bs;  /* what is closed: outside [e0, e1), or [e1, e0) */
			if (hg1 > hg0) {
				g0 = hg0; g1 = hg1;
				if (g0 < 0) g0 = 0;
				if (g1 > w) g1 = w;
				if (g0 < g1) { e0 = g1; e1 = g0; ed = 1; }
			}
			/* the shown pixels [jx, jx + jn) drawn, from the fetched pixels [pa, pb) after skip: the line, or the
			 * exposed strip of a line moved sideways (Scrolling) */
			int jx = 0, jn, pa = 0, pb, fs = 0;
			u16 c2 = r[0x104 >> 1], c3 = r[0x106 >> 1], c4 = r[0x10C >> 1], clx = r[0x098 >> 1], clx2 = r[0x10E >> 1];
			u8 am;
			dpf = (bplcon0 & 0x0C00) == 0x0400 && !eshr;  /* BPLCON0 DBLPF; without effect in ECS super-hires (WinUAE drawing.cpp setbplmode) */
			am = chip_aga && !dpf ? (u8)(c4 >> 8) : 0;       /* BPLAM (two playfields: dpf_map) */
			u32 x32 = am * 0x01010101u;
			/* sprite pixel width (AGA BPLCON3 SPRES: 0 ECS rule, 1 lores, 2 hires, 3 super-hires) */
			int sres = chip_aga ? (c3 >> 6) & 3 : 0;
			pw = sres == 3 ? 1 : (sres == 2 || (sres == 0 && res == 2)) ? 2 : 4;
			/* a sprite with the horizontal position H is shown one lores pixel right of the display
			 * window position H (HRM "Sprite Hardware", "Horizontal Position": the window from DIWSTRT
			 * $81 starts at sprite pixel 64 = SPRxPOS bits 7-0 $40, position $80; WinUAE drawing.cpp
			 * spr_arms "Sprite start always has 1 lores pixel delay") */
			x0 = (win.hs - 1) * 4 + cut * (4 >> res);
			if (npl) {
				/* its pixels; the sprites show from the first BPL1DAT on, with BRDSPRT everywhere */
				e0 = bs0 = co->sp_fill(raw + skip, bs ? bs0 : g1, bs1, w, x0, res, am, bs);
				if (!bs) e1 = w;
				g0 = 0; ed = 1;
				if (!(npl & 1)) g1 = e0;
			}
			en = ((clx >> 6) & 63) | (chip_aga ? (clx2 & 0xC0) : 0);
			/* its collisions: from its pixels, made below (cxp), or kept for later with its planes */
			cxp = en && (nf != planes || (eshr ? sm != 0 : cl && clx_rd && !bs && (skip2 == skip || planes < 2)));
			if (nrg) {                                       /* its parts' collisions at once (rg_draw), for a program that reads them */
				cxp = st = 0; bq = 0;
				if (!out && !(cxr || clx_rd)) nh = 0;
			}
			else if (cxp) st = 0;                            /* the whole line, not a strip */
			else {
				int o = bs ? pad : po;
				if (bq && !sm && b0 && bq->y + bq->n == (int)y) bq->n++;     /* as the line above it */
				else if (sm || b0) {
					bq = spr_later(sm, w, g0, g1, x0, res, pw, (u32)clx << 16 | clx2, (dpf ? CX_DPF : 0) | (b0 ? CX_B0 : 0) | (eshr ? CX_ES : 0), 0, 0,
					               pt, planes, bs ? bs0 : 0, bs ? bs1 : w, skip - o, skip2 - o, words * 16, (int)y);
					if (!cxr || bsc || g1 > g0) bq = 0;
					if (bq) { bq->v[0] = adv1; bq->v[1] = adv2; }
				}
				if (!out) nh = 0;
			}
			/* OCS/ECS, single playfield, 5 or more planes, PF2P 5-7: a pixel with plane 5 set shows
			 * colour 16 (WinUAE drawing.cpp decode_denise_specials, "SWIV" scoreboard) */
			swiv = !chip_aga && !dpf && !ham && planes >= 5 && ((c2 >> 3) & 7) >= 5;
			/* sprites finer than the playfield where a lores pixel is two of the Mac's, or colours changed within the line on AGA, which
			 * shows them half a lores pixel later (chips/chips.c "colours within a line"): from here on a line of twice the pixels */
			u32 k2;
			int lcl = 0;                                     /* a colour that shows from the line's last pixels on (EV_LATE) */
			if (out && s_multi && nxe == y + 1) for (k2 = e; k2 < nev && ev[k2].line == nxe && EV_LATE(ev[k2]); k2++) if (EV_REG(ev[k2]) - 0x180 < 0x40) { lcl = 1; break; }
			if (out && xs == 2 && !dbl && ((sm && (pw < (4 >> res) || (spr_fr & (0x10 >> res)))) || ((nlc || lcl || (nrg && co->rg_out->fine)) && chip_aga))) {
				fs = 1; st = lay = 0; xs = 1; res++;
				w *= 2; wd *= 2; cut *= 2; cx *= 2; g0 *= 2; g1 *= 2; e0 *= 2; e1 *= 2;
			}
			jn = wd; pb = w;
			if (st) {
				int s = rsg->sh[y];
				jx = s > 0 ? wd - s : 0; jn = s > 0 ? s : -s;
				pa = dec ? 2 * (cx + jx) : cx + jx; pb = dec ? 2 * (cx + jx + jn) : cx + jx + jn;
			}
			hk = ham ? 2 + (planes == 8) : ehb;                        /* what T->pal holds: pal_ehb */
			hb = ham && fbdepth == 8 && clut_mode == 1; mix = dec && co && clut_own;
			/* colours changed within the line's pixels */
			int lc = out && s_multi && (nlc || lcl) && co ?
				co->lc_set(nlc, y, e, dmac, w, (win.hs << res) + cut, res, hk | (hb ? LC_HB : 0) | (eshr ? LC_ES : 0) | (dec && !mix ? LC_DEC : 0)) : 0;
			lpal = clut_direct || hb || lc || nrg ? 0 : T->pal;
			if (nrg) ;
			else if (out && ham) {
				if (!palok || pal_ehb != hk) {
					ham_tab(lp, planes == 8, pal_ehb != hk);
					palok = 1; pal_ehb = hk;
					if (!s_multi) { pal_valid = 1; pal_key = dsig; }
				}
			} else if (out && !direct && (!palok || pal_ehb != hk)) {
				for (i = 0; i < 256; i++) T->pal[i] = pix24(lp[i]);
				if (ehb) for (i = 0; i < 32; i++) T->pal[32 + i] = pix24(half24(lp[i]));
				if (chip_ecs && !chip_aga)                  /* ECS super-hires (ecs_shres_pal) */
					for (i = 0; i < 16; i++) {
						T->pal[64 + i] = pix24(ecs_shres24(lp[i], 0)); T->pal[80 + i] = pix24(ecs_shres24(lp[i], 1));
						T->pal[96 + i] = pix24(ecs_shres24(lp[16 + i], 0)); T->pal[112 + i] = pix24(ecs_shres24(lp[16 + i], 1));
					}
				palok = 1; pal_ehb = hk;
				if (!s_multi) { pal_valid = 1; pal_key = dsig; }
			}
			for (; nh; nh--) {
				u32 base[8];
				int r0 = row, r1 = rowe, nsp = 0, k;
				const u8 *src, *Li = 0;
				u32 *Lh = 0;
				u8 *const L = raw + skip;
				if (nrg) {
					struct rg_in g;
					if (direct == 2) xm_line(T->fpal, ehb, 0);
					g.raw = raw; g.skip = skip; g.w = w; g.x0 = x0 + 4; g.res = res; g.hs = win.hs; g.sm = sm; g.clx = cxr || clx_rd; g.b0 = b0; g.out = out;
					g.bs = bs; g.e0 = e0; g.e1 = e1; g.nlc = lc; g.hb = fbdepth == 8 && clut_mode == 1; g.lp = lp; g.pg = pgn;
					if (co->rg_draw(&g)) Lh = rgbl + skip;
					if (co->rg_out->pal) { palok = pal_valid = 0; pal_ehb = -1; }
					goto drawn;
				}
				/* the playfield pixels: for the display, or for collisions (cxp) */
				if (!npl) {
					int we = skip + (w >> fs), n8 = (we - po + 7) >> 3, i0 = st ? (skip + pa) >> 5 : 0;      /* a strip: its longs only */
					u32 *ro = raw32 + (po >> 2);
					if (n8 > words * 2) n8 = words * 2;
					if (n8 < 0) n8 = 0;
					if (st) n8 = ((skip + pb + 31) >> 5) * 4 - i0 * 4;
					for (p = 0; p < (u32)nf; p++) {
						base[p] = (pt[p] + (u32)i0 * 4) & chip_mask;
					}
					/* BPL5DAT, BPL6DAT: in the rows of planes 7 and 8 (pl_shift, below) */
					for (; p < (u32)planes; p++) base[p] = pl_dat(rgbl + 1 + (p + 2) * (MAXW / 32 + 2), r[(0x110 >> 1) + p]);
					if (bs || (skip2 != skip && planes >= 2)) {
						/* PF1H != PF2H, the even planes shifted against the odd ones, or a line with the border's
						 * sprites: the planes' rows laid in line first (pl_shift; rgbl is free until ham_line),
						 * plane bits 0 outside the fetch, then converted once */
						int o = bs ? pad : po, m = (we + 31) >> 5;
						for (p = 0; p < (u32)planes; p++)
							if (((p & 1) && skip2 != skip) || o || we > words * 16)
								base[p] = pl_shift(rgbl + 1 + p * (MAXW / 32 + 2), (const volatile u32 *)base[p], words, ((p & 1) ? skip2 - skip : 0) - o, m);
						c2p_line(raw32, base, planes, m * 4, x32);
					} else {
						/* from a c2p copy: the line pixels it has of the fetch (c2p_cl), else the planes */
						if (cl) c2p_cl(ro, base, planes, n8, i0, cl, x32);
						else c2p_line(ro + 8 * i0, base, planes, n8, x32);
						if (po || we > words * 16) pf_blank(raw32, po, po + words * 16, we, x32);
					}
				}
				if (fs) dbl8(raw + skip, w >> 1);
				if (ed && !npl) bs_edge(raw + skip, e0, e1, w, am);
				LLAP(RP_LPF);
				if (cxp) spr_later(sm, w, g0, g1, x0, res, pw, (u32)clx << 16 | clx2, (dpf ? CX_DPF : 0) | (eshr ? CX_ES : b0 ? CX_B0 : 0), raw + skip, am, 0, 0, 0, 0, 0, 0, 0, 0);
				if (eshr) {
					/* the sprites first: they clear playfield pixels, which then count as 0 in CLXDAT bit 0 */
					if (sm) nsp = spr_ecs_shres(sm, raw + skip, w, g0, g1, x0, c2, T->spx, spc, MAXSP);
					if (cxp) spr_bplcol(raw + skip, w, clx);
				} else {
					if (sm) nsp = spr_pixels(sm, raw + skip, w, g0, g1, x0, res, pw, c2, c4, dpf, am, T->spx, spc, MAXSP);
					if (ed && am) bs_edge(raw + skip, e0, e1, w, 0);
				}
			drawn:
				LLAP(RP_LSP);
				if (!out) break;
				nb = 0;
				src = (const u8 *)rgbl;
				/* the line's output pixels made at the offset in buf that the first row's destination has in its
				 * 16-byte line, so that row_put copies them by MOVE16 lines (move16.h; the other rows too when
				 * fbrow is a multiple of 16) */
#define M16_AT(buf) ((fb + (u32)r0 * fbrow + (u32)((ox + jx * xs) * bpp) - (u32)(buf)) & 15)
				const u8 *m = 0;                                /* playfields and frame CLUT in one table */
				if (nrg) goto shown;
				if (direct == 2) xm_line(T->fpal, ehb, 0);
				if (clut_inv && !ham && !eshr) co->hp_see(L, w, lp, ehb);
				if (eshr) {
					ecs_shres_line(L, w, dec && !mix);
					if (!dec || mix) for (k = 0; k < nsp; k++) L[T->spx[k]] = spc[k];
					else for (k = 0; k < nsp; k++) if (!(T->spx[k] & 1)) L[T->spx[k] >> 1] = spc[k];
				} else if (ham) {
					if (!lc && clut_inv) co->hp_ham(raw, skip, w, nsp, lp, planes == 8);
					else if (!lc) {
						if (!hb) Lh = rgbl + skip;
						ham_line(raw, skip + w, hb ? 0 : rgbl);
						for (k = 0; k < nsp; k++) { u32 v = ham_px(lp[spc[k]]); if (hb) L[T->spx[k]] = (u8)v; else Lh[T->spx[k]] = v; }
					}
				} else {
					if (dpf) {
						const u8 *t = dpf_map(c2, c3, c4);
						u8 z = 0;                               /* COLOR00, without BPLAM: the closed part, the border */
						if (direct == 2 && xm_nd && !lc) { m = xm->map; z = m[0]; t = xm_dpf(t, npl ? 256 : 1 << planes); }
						map8(L + pa, pb - pa, t);
						if (ed) bs_edge(L, e0, e1, w, z);
					}
					else if (swiv) for (k = pa; k < pb; k++) if (L[k] & 0x10) L[k] = 0x10;
					for (k = 0; k < nsp; k++) L[T->spx[k]] = m ? m[spc[k]] : spc[k];
				}
				if (lc) { if (co->lc_draw(raw, skip, nsp)) Lh = rgbl + skip; }
				else if (direct == 2 && xm_nd && !m) map8(L + pa, pb - pa, xm->map);     /* the frame CLUT: the line's colours */
			shown:
				if (Lh) {
					if (dec && !eshr) dec32(Lh, w >> 1);
					if (dbl) for (k = w - 1; k >= 0; k--) Lh[2 * k] = Lh[2 * k + 1] = Lh[k];
					Lh += cx;
					src = raw;                                              /* done with: its pixels are in rgbl */
					if (r1 - r0 >= 2) {
						u32 o = M16_AT(raw);
						src = raw + o;
						nb = line_px(raw + o, (int)sizeof T->raw32 - 16, wd, xs, 0, Lh, 0);
					}
				} else {
					if (mix) { co->mx_dec(L, w >> 1, lpal); lpal = 0; }
					else if (dec && !eshr) dec8(L, w >> 1);
					if (dbl) dbl8(L, w);
					Li = L + cx + jx;
					if (r1 - r0 >= 2) {                                     /* rgbl: free where the pixels are bytes */
						if (fbdepth == 8 && !lpal && xs == 1) { src = Li; nb = jn; }
						else { src = (const u8 *)rgbl + M16_AT(rgbl); nb = line_px((u8 *)src, RGBL_N * 4 - 16, jn, xs, Li, 0, lpal); }
					}
				}
				for (rr = r0; rr < r1; rr++) {
					u32 ra = fb + (u32)rr * fbrow;
					if ((u32)rr < MAXROWS && (T->row_x0[rr] != (u16)ox || T->row_x1[rr] != (u16)(ox + wd * xs)))
						row_span((u32)rr, ra, (u32)ox, (u32)(ox + wd * xs), bgpx);
					if (nb) { row_put(ra + (u32)((ox + jx * xs) * bpp), src, nb); rnd_rows++; }
					else if (Lh) out_rgb(ra, ox, wd, xs, Lh);
					else out_line(ra, ox + jx * xs, jn, xs, Li, lpal);
					ROW_MARK(rr);
				}
#undef M16_AT
			}
			LLAP(RP_LPIX);
		}
		if (band && out) { rnd_bandclk += clk_since(tb); rnd_bandrows += (u32)(rowe - row); }
	next:
		if (nrg) {
			for (p = 0; p < 8; p++) pt[p] = co->rg_out->pt[p];
			co->rg_end(r);
			nrg = lay = 0; lm_next = 0;
			continue;
		}
		/* the plane pointers moved on by a line: the odd planes (pt[0], pt[2], ...) by adv1, the even ones by adv2;
		 * scan-doubled (BSCAN2) all by the one the line's V0 chooses */
		{
		s32 o = adv1, v = adv2;
		if (bsc == 1) o = v = ((int)y ^ win.vs) & 1 ? adv2 : adv1;
		switch (nf) {
		case 8: pt[7] += v; /* fall through */
		case 7: pt[6] += o; /* fall through */
		case 6: pt[5] += v; /* fall through */
		case 5: pt[4] += o; /* fall through */
		case 4: pt[3] += v; /* fall through */
		case 3: pt[2] += o; /* fall through */
		case 2: pt[1] += v; /* fall through */
		case 1: pt[0] += o; /* fall through */
		default: break;
		}
		}
	}
	if (!pass) {
		/* the rows moved under the same row mapping (else a full redraw), then the second pass from the frame's start */
		int mp[6];

		mp[0] = vfirst; mp[1] = hfirst; mp[2] = hl; mp[3] = oy; mp[4] = ys; mp[5] = shf;
		for (i = 0; i < 6 && mp[i] == lmap[i]; i++) ;
		/* the moved lines keep their row signatures (scr_move): the new layout's pages listed anew, its signatures
		 * not made unknown (pg_frame) */
		if (i < 6 || vfirst == VF_NONE || (kk = scr_move(rsg, lr_cur, mp, bgpx, map_key != 0)) == ~0u) { sc = 0; full = 1; rnd_full++; }
		else {
			rnd_scrrows += kk;
			if (map_key) { map_key = sig_add(sig, fld_c); rsg->pl_ok = 0; }
			rnd_scroll++;
		}

		for (i = 0; i < 256; i++) r[i] = CR(i * 2);
		for (p = 0; p < 8; p++) pt[p] = ((u32)r[(0xE0 >> 1) + 2 * p] << 16) | r[(0xE2 >> 1) + 2 * p];
		e = 0; lay = 0; lm_next = 0; vfirst = VF_NONE; dmac = dma0; rgy = ~0u;
	}
	}
	rnd_keep(r, ev + e, ev + e, cpw != 0);
	rnd_lineclk += clk_since(tc);
	rnd_lap(RP_LOOP);
	if (c2p_t && !lace_frame) for (i = 0; i < c2p_t->nrec; i++) if ((s32)(c2p_t->rec[i].gen - rnd_gen) <= 0) c2p_t->rec[i].shown = c2p_t->rec[i].gen;    /* the copies drawn: those there at its beginning */
	if (mb && rsg->rec) rsg->pl_ok = rsg->pl_n <= PL_MAX;       /* the layout's pages listed */
	/* new buffers: did a frame come between this one and the last; are the signatures worth it */
	if (vfirst == VF_NONE) flip = 0;
	if (flip) {
		full = 0;                                    /* the rows not drawn stand */
		if (fl_sig) {
			rnd_flip++; rnd_fliphit += fl_hit;
			if (fl_was && fl_hit * 8 < fl_n) fl_off = FL_OFF;
		}
	}
	if (fl_last) fl_gap = !recd;
	fl_was = flip && fl_sig;
	fl_last = recd;
	if (recd) lr_cur ^= 1;
	rec_ok = recd || (!full && rec_ok);
	lmap[0] = vfirst; lmap[1] = hfirst; lmap[2] = hl; lmap[3] = oy; lmap[4] = ys; lmap[5] = shf;
	if (co) co->bd_fill(lmap, full | (sc | flip) << 1);        /* the rows left as well: none is gone below */
	for (i = 0; i < MAXROWS / 32; i++) {
		u32 gone = full ? rows_shown[i] & ~rows_now[i] : 0, k;
		for (k = 0; gone; k++, gone >>= 1) if (gone & 1) fill_rows(i * 32 + k, i * 32 + k + 1, bgpx);
		rows_shown[i] = full ? rows_now[i] : rows_shown[i] | rows_now[i];
		rows_now[i] = 0;
	}
	if (ovl_on) ovl_draw(bgpx, s_bg24);
	if (clx_rd && spr_cqp) spr_late();               /* CLXDAT: a program that reads it, with planes enabled (sprite.c) */
	CW(0x00E) = (u16)(spr_clx | 0x8000);
	rnd_lap(RP_END);
}
#include "floppy/fd.h"
/* what the chips' module takes from here (chips/chips.h: an entry stands under its subject's heading) */
const struct ch_cart ch_cart = {
	.size = sizeof(struct ch_cart), .ops = sizeof(struct ch_ops),
	/* the frame and its tables */
	.rtab = &rtab, .xm = &xm, .xum = xum, .rows_shown = rows_shown, .rows_now = rows_now, .rlim = &rlim, .rnd_nl = &rnd_nl,
	.last_sig = &last_sig, .beam_var = &beam_var, .beam_pal = &beam_pal, .chip_ecs = &chip_ecs, .chip_aga = &chip_aga,
	.fill_span = fill_span, .m16_fill = m16_fill, .aga_setcol = aga_setcol, .ecs_shres24 = ecs_shres24,
	/* the border */

	/* the display window */
	.idl_left = &idl_left,

	/* the board's picture or the chips' */
	.cop_st = &cop_st,

	/* colours within a line */
	.clut_inv = &clut_inv,
	.rgbl = &rgbl, .spc = &spc,

	/* CPU writes at their line */
	.beam_live = beam_live, .trap_fr = &trap_fr, .s_firstp = &s_firstp, .s_lastp = &s_lastp, .vbr_virt0 = &vbr_virt0, .cop_ln = &cop_ln, .cop_j = cop_j, .ci_off = &ci_off,
	.aga_pal = aga_pal, .pal_gen = &pal_gen, .spr_arm = &spr_arm, .cl_s = &cl_s,

	/* moves behind a WAIT for the blitter */
	.blt = &blt, .clk_c = &clk_c, .vpos_c = &vpos_c, .t2_acc = &t2_acc, .beam_lq = &beam_lq, .beam_hcc = &beam_hcc,

	/* sprites */
	.sp_r = &sp_r, .line_cop = line_cop, .cop_at = cop_at, .spr_pixels = spr_pixels, .spr_attach = spr_attach, .spr_at = spr_at, .spr_atn = &spr_atn, .spr_atm = &spr_atm,

	/* registers within a line */
	.chip_mask = &chip_mask, .ddf_n = ddf_n, .c2p_line = c2p_line, .dpf_map = dpf_map, .ham_tab = ham_tab,

	/* collisions */
	.spr_clx = &spr_clx, .spr_clxp = &spr_clxp, .spr_cq = &spr_cq, .spr_cqm = &spr_cqm, .spr_cqp = &spr_cqp, .clx_rd = &clx_rd,
	.cx_work = cx_work, .spr_later = spr_later, .ci_frame = &ci_frame, .rnd_on = &rnd_on, .rnd_y = &rnd_y,

	/* the floppy disk's tracks */
	.fd_hw = &fd_hw, .fd = fd, .adkcon = &adkcon, .dev_lock = &dev_lock, .dev_enter = dev_enter, .dev_leave = dev_leave,
	.mfm_encode_track = mfm_encode_track, .fd_handoff_write = fd_handoff_write,
};

/* ---- diagnostic table (diag.h): cells of this file and the parts the other files export ---- */
_Static_assert(sizeof(struct ciat) == sizeof(struct dx_ciat) && __builtin_offsetof(struct ciat, last) == __builtin_offsetof(struct dx_ciat, last)
               && __builtin_offsetof(struct ciat, lat) == __builtin_offsetof(struct dx_ciat, lat), "struct ciat layout (diag.h)");
#ifndef RELEASE
static const u32 blog_size = BLOG_SIZE;          /* the RAM log exists in development builds only */
#endif
extern volatile u8 dev_lock;
static const struct dx_ent dx_vecs[] = {
	DX_V(D_FRAMES, frames_c, DG_RENDER), DX_V(D_TICKS, ticks_c, DG_RENDER), DX_V(D_RENDERS, renders, DG_RENDER),
	DX_V(D_RND_CLK, rnd_clk, DG_RENDER), DX_V(D_RND_ROWS, rnd_rows, DG_RENDER), DX_V(D_RND_FULL, rnd_full, DG_RENDER),
	DX_V(D_RND_MAX, rnd_max, DG_RENDER), DX_V(D_RND_COPCLK, rnd_copclk, DG_RENDER), DX_V(D_RND_LINECLK, rnd_lineclk, DG_RENDER),
	DX_V(D_RND_BANDROWS, rnd_bandrows, DG_RENDER), DX_V(D_RND_BANDCLK, rnd_bandclk, DG_RENDER), DX_V(D_RND_SPRLINES, rnd_sprlines, DG_RENDER),
	DX_V(D_RND_BAND, rnd_band, DG_RENDER), DX_V(D_RND_MPAGES, rnd_mpages, DG_RENDER), DX_V(D_RND_MLINES, rnd_mlines, DG_RENDER),
	DX_V(D_RND_SCROLL, rnd_scroll, DG_RENDER), DX_V(D_RND_SCRROWS, rnd_scrrows, DG_RENDER),
	DX_A(D_RND_PART, rnd_part, DG_RENDER), DX_A(D_RND_PARTN, rnd_partn, DG_RENDER), DX_V(D_RND_IDLE, rnd_idle, DG_RENDER),
#ifdef RNDLAPS
	DX_V(D_RND_LPARTS, rnd_lparts, DG_RENDER),
#endif
	{ D_MOVE16, 4, 1, (unsigned int)&M16_OFF, 0, DG_RENDER }, DX_V(D_RENDER_DIV, render_div, DG_RENDER), DX_V(D_RENDER_CUR, render_cur, DG_RENDER), DX_V(D_CLUT_MODE, clut_mode, DG_RENDER),
	DX_V(D_CLUT_OWN, clut_own, DG_RENDER), DX_V(D_CLUT_DIRECT, clut_direct, DG_RENDER), DX_V(D_FB, fb, DG_RENDER),
	DX_V(D_FBROW, fbrow, DG_RENDER), DX_V(D_FBW, fbw, DG_RENDER), DX_V(D_FBH, fbh, DG_RENDER), DX_V(D_FBDEPTH, fbdepth, DG_RENDER),
	DX_V(D_COP_C2, cop_c2, DG_RENDER), DX_V(D_LASTCOP, lastcop, DG_RENDER), DX_V(D_LASTC2, lastc2, DG_RENDER),
	DX_V(D_LASTCON, lastcon, DG_RENDER), DX_V(D_LASTN, lastn, DG_RENDER), DX_V(D_FIRSTP, s_firstp, DG_RENDER),
	DX_V(D_LASTP, s_lastp, DG_RENDER), DX_V(D_HAM, s_ham, DG_RENDER), DX_V(D_MULTI, s_multi, DG_RENDER), DX_V(D_SFM, s_sfm, DG_RENDER),
	DX_V(D_DIRECT, last_direct, DG_RENDER), DX_V(D_EHB, pal_ehb, DG_RENDER),
	DX_V(D_VPOS, vpos_c, DG_RENDER), DX_V(D_DISP_SR, disp_sr, DG_RENDER), DX_V(D_RTG_OFF, rtg_off, DG_RENDER),
	DX_V(D_HAVE_HW, have_hw, DG_SYS), DX_V(D_DUAL_SCC, dual_scc, DG_SYS), DX_V(D_CONS_OFF, cons_off, DG_SYS),
	DX_V(D_SCC_BASE, scc, DG_SYS), DX_V(D_RAM_SIZE, ram_size, DG_SYS), DX_V(D_FAST_LIMIT, fast_limit, DG_SYS),
	DX_V(D_EXC_COUNT, exc_count, DG_SYS), DX_A(D_MACIRQ, macirq_count, DG_SYS), DX_V(D_L5, l5_c, DG_SYS),
	DX_A(D_IRQ_UNEXP, irq_unexp, DG_SYS), DX_V(D_VBR_AMIGA, vbr_amiga, DG_SYS), DX_V(D_RECORDS, rec_tab, DG_SYS),
	DX_P(D_ISTACK, istack, DG_SYS), DX_V(D_ISTACK_DEEP, ist_deep, DG_SYS), DX_V(D_ISTACK_OVER, ist_over_c, DG_SYS),
	DX_V(D_ALINE_N, aline_n, DG_SYS), DX_V(D_ALINE_SITES, aline_sites, DG_SYS), DX_P(D_FN_ALINE, aline_site, DG_FUNC),
	DX_P(D_FN_C2P, c2p_site, DG_FUNC),
#ifndef RELEASE
	DX_A(D_ISTACKM_REENT, ist_reent, DG_SYS),
#endif
	DX_V(D_ASC_IRQ_ST, asc_irq_st, DG_SYS), DX_V(D_ASC_DEAD, asc_dead, DG_SYS), DX_V(D_DEV_LOCK, dev_lock, DG_SYS),
	DX_A(D_CK, ck, DG_MEM), DX_V(D_CK_N, ck_n, DG_MEM), DX_A(D_RES_LO, res_lo, DG_MEM), DX_A(D_RES_HI, res_hi, DG_MEM),
	DX_V(D_RES_N, res_n, DG_MEM),
	DX_S(D_CIA_TA_A, ta_a, DG_CIA), DX_S(D_CIA_TB_A, tb_a, DG_CIA), DX_S(D_CIA_TA_B, ta_b, DG_CIA), DX_S(D_CIA_TB_B, tb_b, DG_CIA),
	DX_V(D_CIA_MASK_A, mask_a, DG_CIA), DX_V(D_CIA_MASK_B, mask_b, DG_CIA), DX_V(D_CIA_PEND_A, pend_a, DG_CIA),
	DX_V(D_CIA_PEND_B, pend_b, DG_CIA), DX_V(D_CIA_DELIV_A, deliv_a, DG_CIA), DX_V(D_CIA_DELIV_B, deliv_b, DG_CIA),
	DX_V(D_KEYS_DELIVERED, keys_delivered, DG_CIA), DX_V(D_T2_ACC, t2_acc, DG_CIA), DX_V(D_CIA_ACC, cia_acc, DG_CIA),
#ifndef RELEASE
	DX_P(D_BLOG_BUF, blog_buf, DG_LOG), DX_V(D_BLOG_POS, blog_pos, DG_LOG), DX_V(D_BLOG_SIZE, blog_size, DG_LOG),
#endif
};
extern const struct dx_part dx_part_chip, dx_part_paula, dx_part_audio, dx_part_serial, dx_part_adb, dx_part_scsi;
struct dx_tab dx_tab;
static void dx_fill(void)
{
	dx_tab.part[0].ent = dx_vecs; dx_tab.part[0].n = DX_N(dx_vecs);
	dx_tab.part[1] = dx_part_chip; dx_tab.part[2] = dx_part_paula; dx_tab.part[3] = dx_part_audio;
	dx_tab.part[4] = dx_part_serial; dx_tab.part[5] = dx_part_adb; dx_tab.part[6] = dx_part_scsi;
	dx_tab.nparts = 7; dx_tab.version = DX_VERSION; dx_tab.magic = DX_MAGIC;
}

/* save states (sav.c; docs/cartridge.md "Save states"): the CIAs' state beside their cells (timers' latches and counts,
 * TODs and their read latch, the pending and masked ICR flags and their delivery), the beam and the copper's place in
 * the frame (the parsed moves are not kept: ci_lc tells which list they came from) */
#define SV(id, f, v) { id, f, sizeof(v), (const void *)&(v) }
const struct sv_ent sv_vecs[] = {
	SV(0x30, SVF_LIVE, ta_a), SV(0x31, SVF_LIVE, tb_a), SV(0x32, SVF_LIVE, ta_b), SV(0x33, SVF_LIVE, tb_b),
	SV(0x34, SVF_LIVE, tod), SV(0x35, SVF_LIVE, tod_lat), SV(0x36, SVF_LIVE, toda_acc), SV(0x37, SVF_LIVE, pend_a),
	SV(0x38, SVF_LIVE, pend_b), SV(0x39, 0, mask_a), SV(0x3A, 0, mask_b),
	SV(0x3D, SVF_LIVE, deliv_a), SV(0x3E, SVF_LIVE, deliv_b), SV(0x3F, SVF_LIVE, icr_taken_a), SV(0x40, SVF_LIVE, icr_taken_b),
	SV(0x41, SVF_LIVE, cia_acc), SV(0x42, SVF_LIVE, cia_owed),
	SV(0x48, SVF_LIVE, vpos_c), SV(0x49, SVF_LIVE, t2_acc), SV(0x4A, 0, beam_lq), SV(0x4B, 0, beam_hcc), SV(0x4C, 0, beam_lines),
	SV(0x4D, SVF_LIVE, frame_lines), SV(0x4E, 0, beam_pal), SV(0x4F, 0, beam_var),
	SV(0x51, SVF_LIVE, vbl_n), SV(0x52, SVF_LIVE, vbl_pend), SV(0x53, SVF_LIVE, lof),
	SV(0x54, 0, ci_lc), SV(0x55, 0, ci_n), SV(0x56, SVF_LIVE, ci_next), SV(0x57, SVF_LIVE, ci_frame), SV(0x58, SVF_LIVE, cop_st), SV(0x59, SVF_LIVE, ci_done), SV(0x5E, SVF_LIVE, cop_s),
	SV(0x5A, SVF_LIVE, cop_sn), SV(0x5F, SVF_LIVE, cop_sd),
	SV(0x5B, SVF_LIVE, cop_1), SV(0x5C, SVF_LIVE, cop_2), SV(0x5D, SVF_LIVE, cop_idle),
	{ 0 }
};
/* before a save or a load: the site of a record's c2p routine taken out of the program's code and looked for again from
 * the next tick on, so that a state holds the program's own code and a load leaves no site without its word. A takeover's
 * per-line tables go back to exec (ln_fit), whose lists the state holds and the load puts back */
COLD void sav_c2p(void) { if (c2p_rc) c2p_rec(c2p_rc); if (ln_s && ln_lists(0)) { ln_back(); ln_due = 1; } }
/* after a load (savestate.c sv_load, at the tick, IPL 6): what is worked out from the cells and the memory put back. The
 * time of the load counts for nothing (t2_last); the port pins, the drive lines; a program's interrupt
 * handlers looked at again (m68k.c: their code may be from before the rewrite); the copper's moves of the list the frame
 * runs, with the line reached in it (ci_done); the picture drawn whole, the palette with it */
COLD void sav_follow(void)
{
	int i;
	clk_c += via_elapsed();
	paula_follow(clk_c);
	ev_new = (1 << EV_N) - 1;
	pra_apply();
	cia_write(1, 1, CIAB(1));
	par_write(1, 0, CIAB(0)); par_write(0, 1, CIAA(1));
	for (i = 0; i < 8; i++) disp_said[i] = 0;
	for (i = 0; i < CJ_N; i++) cop_j[i].s.line = cop_j[i].n = 0;      /* a strobe is expected again when it has come twice */
	if (cop_sd > cop_sn) cop_sd = cop_sn;
	cop_sn = cop_sd;
	stop_x = 0; stop_n = 255;                       /* the program's frames may have T1 set (stop_wake) */
	copper_run();
	last_sig = 0; pal_gen++;
}
