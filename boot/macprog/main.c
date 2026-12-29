/* This program's host process: a Mac OS in a task of its own beside AmigaOS's programs. The Mac's code runs on the CPU as it is, in user
 * mode (trap.c); this process does what needs AmigaOS. Here: the start, the memory, the two tasks, the tick, the end, the log; the rest is in the parts (macprog.h).
 * Usage: OpenMacProgram FILE ...: programs and documents of the Mac volumes; for tests before them UNIT [SECONDS [UNIT2 [KEEP]]]: the units of macscsi.device */
#include <exec/types.h>
#include <exec/tasks.h>
#include <devices/timer.h>
#include "macprog.h"
#define RAM_MB 16
void *SysBase, *DOSBase, *IntuitionBase, *GfxBase;
u32 ram_base, ram_size, ram_blocks;
#define Signal(t, s)    exec(-324, s, 0, 0, (u32)(t))
#define Wait(s)         exec(-318, s, 0, 0, 0)
#define FindTask(n)     exec(-294, 0, 0, 0, n)
#define CTRL_C  0x1000
#define S_DONE  0x20000
static struct Task *me;
u8 mac_task[92 + 8] __attribute__((aligned(4)));
#define MT ((u32)mac_task)
extern u32 trap_n[8], trap_last[8];
static u32 my_req, stack0[8192];
static struct { s32 (*volatile fn)(u32 *a); u32 *volatile a; volatile s32 err; const char *volatile stop; } rq;
/* the order of the opening; the closing goes backwards */
static const struct part *const parts[] = { &shell_part, &find_part, &disk_part, &clock_part, &screen_part, &input_part, &image_part };
#define PARTS (sizeof parts / sizeof *parts)

void *memcpy(void *d, const void *s, unsigned long n) { u8 *a = d; const u8 *b = s; while (n--) *a++ = *b++; return d; }
/* the log: from both tasks into a buffer, out of it by the host process alone */
static char lbuf[16384];
static volatile u32 lin, lout;
static void lch(char c) { lbuf[lin & 16383] = c; lin++; }
void mlog(const char *f, ...)
{
	__builtin_va_list v;
	__builtin_va_start(v, f);
	for (; *f; f++) {
		if (*f != '%') { lch(*f); continue; }
		f++;
		if (*f == 's') { const char *s = __builtin_va_arg(v, const char *); while (*s) lch(*s++); }
		else {
			u32 x = __builtin_va_arg(v, u32), b = *f == 'x' ? 16 : 10; char t[12]; int n = 0;
			if (b == 10 && (s32)x < 0) { lch('-'); x = -x; }
			do { t[n++] = "0123456789abcdef"[x % b]; x /= b; } while (x);
			while (n) lch(t[--n]);
		}
	}
}
static void lflush(void)
{
	static char line[256]; u32 n = 0;
	while (lout != lin) {
		line[n++] = lbuf[lout++ & 16383];
		if (n == 200 || line[n - 1] == '\n') {
			line[n] = 0;
			if (((volatile u32 *)0x00F7F100)[8]) { ((void (*)(const char *))((volatile u32 *)0x00F7F100)[8])("[macprog] "); ((void (*)(const char *))((volatile u32 *)0x00F7F100)[8])(line); }
			n = 0;
		}
	}
}
s32 host_call(s32 (*fn)(u32 *a), u32 *a)
{
	rq.a = a; rq.fn = fn;
	Signal(me, my_req);
	Wait(S_DONE);
	return rq.err;
}
volatile u8 mp_sleep;
void host_idle(void) { mp_sleep = 1; if (in_t == in_h) Wait(S_DONE); mp_sleep = 0; }
void mac_stop(const char *why)
{
	rq.stop = why;
	Signal(me, my_req);
	for (;;) Wait(S_DONE);
}
static struct MsgPort *port;
static struct timerequest *tr;
static u32 mem, memsz;
static void tick(void) { tr->tr_node.io_Command = TR_ADDREQUEST; tr->tr_time.tv_secs = 0; tr->tr_time.tv_micro = 16667; exec(-462, 0, 0, 0, (u32)tr); }
#ifdef SHARE
/* make CDEF=-DSHARE: a counting task below the Mac task's priority: what it reaches in two seconds beside it, against alone, is what the Mac leaves over */
static volatile u32 cnt; static u8 ct[92] __attribute__((aligned(4))); static u32 cstk[512];
static void count(void) { for (;;) cnt++; }
static void share_start(void)
{
	u32 c0;
	ct[8] = 1; ct[9] = -3; L((u32)ct + 10) = (u32)"count"; L((u32)ct + 54) = L((u32)ct + 62) = (u32)(cstk + 512); L((u32)ct + 58) = (u32)cstk;
	lc(SysBase, -282, 0, 0, 0, 0, 0, (u32)ct, (u32)count, 0);
	dos(-198, 10, 0, 0); c0 = cnt; dos(-198, 100, 0, 0);
	mlog("share: alone %d in 2 s\n", cnt - c0); cnt = 0;
}
#endif
static void parse(struct args *a, const char *arg)
{
	u32 *const n[] = { &a->unit, &a->secs, &a->unit2, &a->keep }, i, x;
	a->unit = 1; a->secs = a->unit2 = a->keep = 0; a->files = 0;
	while (*arg == ' ') arg++;
	if (*arg && *arg != '\n' && (*arg < '0' || *arg > '9')) { a->files = arg; return; }
	for (i = 0; i < 4 && *arg >= '0' && *arg <= '9'; i++) {
		for (x = 0; *arg >= '0' && *arg <= '9'; arg++) x = x * 10 + *arg - '0';
		*n[i] = x;
		while (*arg == ' ') arg++;
	}
	if (*arg && *arg != '\n') a->files = arg;
}
/* one piece of memory: the Mac's RAM from a page's start with the picture at its end, its low memory, the ROM's copy, the chips' cells, the map's tables */
static const char *memory(void)
{
	u32 i, top, pic = (fb_bpr * fb_h + 0xFFFF) & ~0xFFFFu;
	ram_size = RAM_MB << 20; memsz = ram_size + LOW_SIZE + ROM_SIZE + IO_SIZE / 2 + 0x3000 + 0x40000;
	if (!(mem = AllocMem(memsz, 0x10001))) return "no memory";
	ram_base = (mem + 0x3FFFF) & ~0x3FFFFu; ram_blocks = ram_size >> 18; top = ram_base + ram_size;
	mp_low = top; rom_copy = mp_low + LOW_SIZE; io_cells = rom_copy + ROM_SIZE; tab_mem = io_cells + IO_SIZE / 2; rom_spare = tab_mem + 0x2000;
	ram_size -= pic; fb_base = ram_base + ram_size;
	for (i = 0; i < ROM_SIZE; i += 4) L(rom_copy + i) = L(rom_from + i);
	if (!rom_prepare() || !map_make()) return "the ROM or the address map";
	mp_hsp = (u32)(stack0 + 8192); mp_srh = 0x27; mp_host = 0; mp_cur = &mp_mac;
	mlog("ram %x size %x low %x rom %x; ROMBase copy %x\n", ram_base, ram_size, mp_low, rom_copy, L(rom_copy));
	return 0;
}
static void task(void)
{
	int img;
	B(MT + 8) = 1; B(MT + 9) = -2; L(MT + 10) = (u32)"Mac OS";
	L(MT + 18) = 0x3FFFF; L(MT + 50) = (u32)mp_trap;
	L(MT + 54) = (u32)(stack0 + 1024); L(MT + 58) = ram_base; L(MT + 62) = ram_base + ram_size; L(MT + 66) = (u32)mp_switch; L(MT + 70) = (u32)mp_launch;
	img = image_load();
	lflush();
	lc(SysBase, -282, 0, 0, 0, 0, 0, MT, (u32)mac_entry, 0);
	B(MT + 14) |= 0xC0;                /* TF_SWITCH, TF_LAUNCH: AddTask clears them; the task has a lower priority and has not run yet */
	if (img) image_resume();
	mlog("switches %d; vars low %x regs %x ring %x mac %x task %x\n", mp_nsw, mp_low, (u32)mp_regs, (u32)mp_ring, (u32)&mp_mac, MT); lflush();
}
static void status(u32 n)
{
	mlog("%d s: A-lines %d at %x, switches %d, Ticks %d, SR %x, privileged %d gates %d other %d interrupts %d RTE %d; last %d at %x word %x; read %d in %d, layer %d, waits %d\n", n / 60, mp_nal, mp_ring[mp_ri / 4],
	     mp_nsw, L(mp_low + 0x16A), mp_srh, trap_n[0], trap_n[1], trap_n[2], trap_n[3], trap_n[4], trap_last[0], trap_last[1], trap_last[2], disk_bytes, disk_n, layer_n, trap_n[7]);
}
static void run(u32 secs)                 /* until the end; the Mac task runs while this process waits */
{
	u32 i, n = 0, sig, more = 0;
	tick();
	for (;;) {
		sig = Wait(CTRL_C | my_req | 1u << port->mp_SigBit);
		if (sig & CTRL_C) { mlog("ended by break\n"); break; }
		if (sig & my_req) {
			if (rq.stop) { mlog("stopped: %s\n", rq.stop); break; }
			rq.err = rq.fn(rq.a);
			Signal(MT, S_DONE);
		}
		if (!exec(-468, 0, 0, 0, (u32)tr)) continue;
		exec(-474, 0, 0, 0, (u32)tr); tick(); n++;
		mp_pend = mp_go;                   /* taken when exec launches the task again, right after this (trap.c launch_c) */
		mp_polls = 0;
		if (mp_sleep) Signal(MT, S_DONE);
		for (i = 0; i < PARTS; i++) if (parts[i]->tick) parts[i]->tick(n);
#ifdef SHARE
		if (n % 120 == 0) { mlog("share: beside %d\n", cnt); cnt = 0; }
#endif
		if (n % 120 == 0 && more++ < 400) status(n);
		lflush();
		if (secs && n / 60 >= secs) { last_traps(); mlog("time over\n"); break; }
	}
	exec(-480, 0, 0, 0, (u32)tr); exec(-474, 0, 0, 0, (u32)tr);
}
int mp_main(const char *arg, u32 len)
{
	u32 i; const char *no = 0; struct args a;
	(void)len;
	SysBase = *(void **)4;
	arg = shell_first(arg); parse(&a, arg); if (shell_files()) a.files = "";
	me = (struct Task *)FindTask(0); my_req = 1u << lc(SysBase, -330, -1, 0, 0, 0, 0, 0, 0, 0);
	DOSBase = (void *)exec(-552, 36, 0, 0, (u32)"dos.library"); IntuitionBase = (void *)exec(-552, 37, 0, 0, (u32)"intuition.library"); GfxBase = (void *)exec(-552, 37, 0, 0, (u32)"graphics.library");
	port = (void *)exec(-666, 0, 0, 0, 0); tr = (void *)exec(-654, sizeof *tr, 0, (u32)port, 0);
	if (lc(SysBase, -444, 0, 0, 0, 0, (u32)"timer.device", (u32)tr, 0, 0)) return 20;
	for (i = 0; i < PARTS && !no; i++) if (parts[i]->open) no = parts[i]->open(&a);
	if (!no) no = memory();
	for (i = 0; i < PARTS && !no; i++) if (parts[i]->start) no = parts[i]->start();
	if (no) { if (*no) mlog("not started: %s\n", no); }
	else {
#ifdef SHARE
		share_start();
#endif
		task();
		run(a.secs);
		mlog("vars: low %x regs %x ring %x fb %x\n", mp_low, (u32)mp_regs, (u32)mp_ring, fb_base);
#ifdef SHARE
		exec(-288, 0, 0, 0, (u32)ct);
#endif
		exec(-288, 0, 0, 0, MT);           /* RemTask: it is not running, so the system's map is in place */
	}
	for (i = PARTS; i--;) if (parts[i]->close) parts[i]->close();
	exec(-450, 0, 0, 0, (u32)tr);
	if (mem) FreeMem(mem, memsz);
	mlog("program ended\n"); lflush(); shell_last();
	return no && *no ? 20 : 0;
}
