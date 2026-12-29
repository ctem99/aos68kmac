/* This program's host process: a Mac OS in a task of its own beside AmigaOS's programs. The Mac's code runs on the CPU as it is, in user
 * mode (trap.c); this process does what needs AmigaOS. Here: the start, the memory, the two tasks, the tick, the end, the log; the rest is in the parts (macprog.h).
 * Usage: OpenMacProgram FILE ...: programs and documents of the Mac volumes, from the Shell or an icon; for tests alone or before them UNIT [SECONDS [UNIT2 [KEEP]]]:
 * the units of macscsi.device that hold the Mac volumes. OpenMacProgram COPY FILE TO: copy.c, without the Mac OS; so is OpenMacProgram REMOVE [ALL]: remove.c. OpenMacProgram DISCARDCHANGES: what Mac
 * programs have changed on Mac volumes is thrown away (disk.c).
 * Ends: by the last program (shell.c), Ctrl-C, Ctrl Amiga Esc (input.c), the Mac's shutting down, restart or system error (gate.c), a fault that comes back (trap.c). */
#include <exec/types.h>
#include <dos/dosextens.h>
#include <devices/timer.h>
#include <intuition/intuition.h>
#include <workbench/startup.h>
#include "macprog.h"
#include "settings.h"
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
static struct { s32 (*volatile fn)(u32 *a); u32 *volatile a; volatile s32 err; } rq;
static volatile struct { u32 how, n; const char *why; } over;            /* the end: E_... */
volatile u32 host_ticks;
/* the order of the opening; the closing goes backwards */
static const struct part *const parts[] = { &settings_part, &shell_part, &find_part, &disk_part, &drives_part, &ext_part, &clock_part, &screen_part, &input_part, &requester_part, &image_part };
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
void lflush(void)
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
	do Wait(S_DONE); while (rq.fn);      /* the tick's signal to host_idle may come late */
	return rq.err;
}
volatile u8 mp_sleep;
void host_idle(void) { mp_sleep = 1; if (in_t == in_h && !mp_pend) Wait(S_DONE); mp_sleep = 0; }
void mac_end(u32 how, u32 n)
{
	if (!over.how) { over.n = n; over.how = how; }
	if (FindTask(0) != MT) return;
	Signal(me, my_req);
	for (;;) Wait(S_DONE);
}
void mac_stop(const char *why) { if (!over.how) over.why = why; mac_end(E_FAULT, 0); }
u32 mac_how(void) { return over.how; }
static struct MsgPort *port;
static struct timerequest *tr;
static u32 mem, mem2, memsz, timer;
static u32 bit(u32 m) { u32 n = 0; while (m >>= 1) n++; return n; }
static void tick(void) { tr->tr_node.io_Command = TR_ADDREQUEST; tr->tr_time.tv_secs = 0; tr->tr_time.tv_micro = clock_next(); exec(-462, 0, 0, 0, (u32)tr); }
#ifdef SHARE
/* make CDEF=-DSHARE=-3: a counting task of that priority, here below the Mac task's (-2): what it reaches in two seconds beside it, against alone, is what the Mac leaves over */
static volatile u32 cnt; static u8 ct[92] __attribute__((aligned(4))); static u32 cstk[512];
static void count(void) { for (;;) cnt++; }
static void share_start(void)
{
	u32 c0;
	ct[8] = 1; ct[9] = SHARE; L((u32)ct + 10) = (u32)"count"; L((u32)ct + 54) = L((u32)ct + 62) = (u32)(cstk + 512); L((u32)ct + 58) = (u32)cstk;
	lc(SysBase, -282, 0, 0, 0, 0, 0, (u32)ct, (u32)count, 0);
	dos(-198, 10, 0, 0); c0 = cnt; dos(-198, 100, 0, 0);
	mlog("share: alone %d in 2 s\n", cnt - c0); cnt = 0;
}
#endif
static u32 rdargs, wbmsg; static struct { char *files[33]; char names[32][256]; } *wb;
static void parse(struct args *a, const char *arg)
{
	u32 *const n[] = { &a->unit, &a->secs, &a->unit2, &a->keep }, i, x, l; static u32 res[2]; struct WBStartup *w = (void *)wbmsg;
	a->unit = 1; a->secs = a->unit2 = a->keep = a->test = a->discard = 0; a->files = 0;
	if (w) {
		if (w->sm_NumArgs < 2 || !(wb = (void *)AllocMem(sizeof *wb, 0x10001))) return;
		for (i = 1, x = 0; i < w->sm_NumArgs && x < 32; i++) {       /* 0 is this program */
			if (!dos(-402, w->sm_ArgList[i].wa_Lock, (u32)wb->names[x], 256) || !dos(-882, (u32)wb->names[x], (u32)w->sm_ArgList[i].wa_Name, 256)) continue;     /* NameFromLock, AddPart */
			/* the file's own name: an icon can have a shortened one (macfs/icons.c) */
			if ((l = dos(-84, (u32)wb->names[x], -2, 0))) { dos(-402, l, (u32)wb->names[x], 256); dos(-90, l, 0, 0); }      /* Lock, NameFromLock, UnLock */
			wb->files[x] = wb->names[x]; x++;
		}
		if (x) a->files = wb->files;
		return;
	}
	if ((rdargs = dos(-798, (u32)"FILE/M,DISCARDCHANGES/S", (u32)res, 0))) { a->files = (char **)res[0]; a->discard = res[1]; }        /* ReadArgs */
	while (*arg == ' ') arg++;
	if (*arg >= '0' && *arg <= '9') {
		a->test = 1;
		for (i = 0; i < 4 && *arg >= '0' && *arg <= '9'; i++) {
			for (x = 0; *arg >= '0' && *arg <= '9'; arg++) x = x * 10 + *arg - '0';
			*n[i] = x;
			while (*arg == ' ') arg++;
		}
		if (a->files && !*(a->files += i)) a->files = 0;               /* the numbers are the first of the names */
	}
}
static void parse_end(void)
{
	if (rdargs) dos(-858, rdargs, 0, 0);                         /* FreeArgs */
	if (wb) FreeMem(wb, sizeof *wb);
}
/* two pieces of memory: the Mac's RAM from a multiple of 256 KB with the picture at its end and its low memory; the ROM's copy, the chips' cells, the map's tables.
 * The Mac's RAM is 16 MB, 8 or 4, the most that leaves AmigaOS SPARE, or no more than the settings say */
#define SPARE 0x200000
#define MEM2  (ROM_SIZE + IO_SIZE / 2 + TAB_SIZE + 0x3000 + 0x1000)
static const char *memory(void)
{
	static const char few[] = "There is not enough free memory: more than 5 MB are needed, 4 MB of it in one piece.";
	u32 i, mb, top, pic = (fb_bpr * fb_h + 4 + 0xFFFF) & ~0xFFFFu;          /* QuickDraw reads the long behind the last row (ROM $2FFE6) */
	if (!(mem2 = AllocMem(MEM2, 0x10001))) return few;
	for (mb = setting(SET_MEMORY) ? 2u << setting(SET_MEMORY) : 16; mb >= 4 && !mem; mb >>= 1) {
		ram_size = mb << 20; memsz = ram_size + LOW_SIZE + 0x40000;
		if (exec(-216, 0, 0, 0, 0) >= memsz + SPARE) mem = AllocMem(memsz, 0x10001);                /* AvailMem */
	}
	if (!mem) return few;
	ram_base = (mem + 0x3FFFF) & ~0x3FFFFu; ram_blocks = ram_size >> 18; top = ram_base + ram_size;
	mp_low = top; rom_copy = (mem2 + 0xFFF) & ~0xFFFu; io_cells = rom_copy + ROM_SIZE; tab_mem = io_cells + IO_SIZE / 2; rom_spare = tab_mem + TAB_SIZE;
	ram_size -= pic; fb_base = ram_base + ram_size;
	for (i = 0; i < ROM_SIZE; i += 4) L(rom_copy + i) = L(rom_from + i);
	if (!rom_prepare() || !map_make()) return "This Macintosh ROM or this processor's address map is not known.";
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
		sig = Wait(CTRL_C | my_req | clock_sig | 1u << port->mp_SigBit);
		if (sig & CTRL_C) mac_end(E_BREAK, 0);
		if (sig & my_req && !over.how && rq.fn) { rq.err = rq.fn(rq.a); rq.fn = 0; Signal(MT, S_DONE); }
		if (sig & clock_sig) { clock_due(); if (mp_sleep && mp_pend) Signal(MT, S_DONE); }
		if (over.how) break;
		if (!exec(-468, 0, 0, 0, (u32)tr)) continue;
		exec(-474, 0, 0, 0, (u32)tr); tick(); n++; host_ticks = n;
		mp_polls = 0;
		if (mp_sleep) Signal(MT, S_DONE);
		for (i = 0; i < PARTS; i++) if (parts[i]->tick) parts[i]->tick(n);          /* clock.c: the vertical blank; taken when exec launches the task again (trap.c launch_c) */
#ifdef SHARE
		if (n % 120 == 0) { mlog("share: beside %d\n", cnt); cnt = 0; }
#endif
		if (n % 120 == 0 && more++ < 400) status(n);
		lflush();
		if (secs && n / 60 >= secs) { last_traps(); mac_end(E_TIME, 0); break; }
		if (over.how) break;
	}
	mlog("the end: %d, %d %s\n", over.how, over.n, over.why ? over.why : "");
	exec(-480, 0, 0, 0, (u32)tr); exec(-474, 0, 0, 0, (u32)tr);
}
/* a requester with one text, when there is somebody to read it */
static void say(const char *f, u32 n, const char *t)
{
	static struct EasyStruct es = { sizeof es, 0, "Macintosh Software Support", 0, "OK" };
	u32 v[2] = { n, (u32)t };
	es.es_TextFormat = (void *)f;
	if (IntuitionBase) lc(IntuitionBase, -588, 0, 0, 0, 0, 0, (u32)&es, 0, (u32)v);                  /* EasyRequestArgs */
}
const char *error_name(u32 n)      /* the names of Inside Macintosh: Operating System Utilities, "System Errors" */
{
	static const char *const t[] = { "Bus error", "Address error", "Illegal instruction", "Zero divide", "Check exception", "TrapV exception", "Privilege violation",
		"Trace exception", "A-line exception", "F-line exception", "Miscellaneous exception", "Unimplemented core routine", "Spurious interrupt", "I/O system error",
		"Segment loader error", "Floating-point error" };
	return n - 1 < sizeof t / sizeof *t ? t[n - 1] : n - 17 < 8 ? "Can't load package" : n == 25 ? "Out of memory" : n == 26 ? "Segment loader error" : n == 27 ? "File map destroyed" :
		n == 28 ? "Stack overflow" : n == 41 ? "Finder not found" : n == 100 ? "Can't mount the startup volume" : "";
}
s32 mac_copy(void *sys, void *dosb, const char *from, const char *to);        /* copy.c */
s32 mac_remove(void *sys, void *dosb, int all);                               /* remove.c */
static int word(const char *s, const char *w) { while (*w && *s == *w) { s++; w++; } return *s == *w; }
int mp_main(const char *arg, u32 len)
{
	u32 i, avail; s32 rc = 0; const char *no = 0; struct args a;
	(void)len;
	SysBase = *(void **)4;
	me = (struct Task *)FindTask(0);
	if (!((struct Process *)me)->pr_CLI) { exec(-384, 0, 0, (u32)&((struct Process *)me)->pr_MsgPort, 0); wbmsg = exec(-372, 0, 0, (u32)&((struct Process *)me)->pr_MsgPort, 0); }     /* WaitPort, GetMsg */
	avail = exec(-216, 0, 0, 0, 0);
	DOSBase = (void *)exec(-552, 36, 0, 0, (u32)"dos.library"); IntuitionBase = (void *)exec(-552, 37, 0, 0, (u32)"intuition.library"); GfxBase = (void *)exec(-552, 37, 0, 0, (u32)"graphics.library");
	if (!DOSBase || !IntuitionBase || !GfxBase) { no = ""; goto libs; }
	parse(&a, arg);
	if (!wbmsg && a.files && a.files[0] && a.files[1] && a.files[2] && !a.files[3] && L(a.files[0]) == 0x434F5059 && !a.files[0][4]) {      /* COPY file file */
		i = mac_copy(SysBase, DOSBase, a.files[1], a.files[2]);
		if (i) { dos(-474, i, (u32)"COPY", 0); no = ""; }                /* PrintFault */
		parse_end();
		goto libs;
	}
	if (!wbmsg && a.files && a.files[0] && word(a.files[0], "REMOVE") && (!a.files[1] || (word(a.files[1], "ALL") && !a.files[2]))) {      /* REMOVE [ALL] */
		rc = mac_remove(SysBase, DOSBase, a.files[1] != 0); no = "";
		parse_end();
		goto libs;
	}
	my_req = 1u << lc(SysBase, -330, -1, 0, 0, 0, 0, 0, 0, 0);
	port = (void *)exec(-666, 0, 0, 0, 0); tr = (void *)exec(-654, sizeof *tr, 0, (u32)port, 0);
	if (!tr || lc(SysBase, -444, 0, 0, 0, 0, (u32)"timer.device", (u32)tr, 0, 0)) no = "There is no timer.device."; else timer = 1;
	if (a.discard) { disk_discard(); no = ""; }
	for (i = 0; i < PARTS && !no; i++) if (parts[i]->open) no = parts[i]->open(&a);
	if (!no) no = memory();
	for (i = 0; i < PARTS && !no; i++) if (parts[i]->start) no = parts[i]->start();
	if (no) { if (*no) mlog("not started: %s\n", no); }
	else {
#ifdef SHARE
		share_start();
#endif
		trap_open();
		task();
		run(a.secs);
		mlog("vars: low %x regs %x ring %x fb %x\n", mp_low, (u32)mp_regs, (u32)mp_ring, fb_base);
#ifdef SHARE
		exec(-288, 0, 0, 0, (u32)ct);
#endif
		exec(-288, 0, 0, 0, MT);           /* RemTask: it is not running, so the system's map is in place */
		trap_close();
	}
	for (i = PARTS; i--;) if (parts[i]->close) parts[i]->close();
	if (timer) exec(-450, 0, 0, 0, (u32)tr);
	if (tr) exec(-660, 0, 0, (u32)tr, 0);
	if (port) exec(-672, 0, 0, (u32)port, 0);
	lc(SysBase, -336, bit(my_req), 0, 0, 0, 0, 0, 0, 0);
	if (mem) FreeMem(mem, memsz);
	if (mem2) FreeMem(mem2, MEM2);
	parse_end();
	lflush();
	if (!a.secs) {
		if (no && *no) say("The Macintosh program cannot be opened.\n\n%s%s", (u32)"", no);
		if (ext_told()) say("%s%s", (u32)ext_told(), "");
		else if (over.how == E_ERROR) say("The Macintosh system has stopped: system error %ld.\n%s\n\nWhat was not saved is lost.", over.n, error_name(over.n));
		else if (over.how == E_RESTART) say("A Macintosh program has restarted the Mac OS.%s\n%s", (u32)"", "It starts again with the next Macintosh program that is opened.");
		else if (over.how == E_FAULT) say("The Macintosh system has stopped%s:\n%s.\n\nWhat was not saved is lost.", (u32)"", over.why);
	}
libs:	mlog("program ended; free memory %d, before %d\n", exec(-216, 0, 0, 0, 0), avail); lflush();
	if (GfxBase) exec(-414, 0, 0, 0, (u32)GfxBase);
	if (IntuitionBase) exec(-414, 0, 0, 0, (u32)IntuitionBase);
	if (DOSBase) exec(-414, 0, 0, 0, (u32)DOSBase);
	if (wbmsg) { exec(-132, 0, 0, 0, 0); exec(-378, 0, 0, 0, wbmsg); }                               /* Forbid, ReplyMsg: the program's memory goes with it */
	return no && *no ? 20 : rc;
}
