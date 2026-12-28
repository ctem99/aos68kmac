/* MacRun's host process: a Mac OS in a task of its own beside AmigaOS's programs. The Mac's code runs on the CPU as it is, in user
 * mode (trap.c); this process does what needs AmigaOS: memory, disk, screen, the 60 Hz signal, the log. It never touches the
 * Mac's volume but by reading.
 * Usage: MacRun UNIT [SECONDS]: the unit of macscsi.device that holds the Mac volume. */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <devices/timer.h>
#include "macrun.h"
#define RAM_MB 16
u32 ram_base, ram_size, fb_base, fb_w = 640, fb_h = 400, fb_bpr = 80, vol_off, vol_blocks;
static void *SysBase, *DOSBase, *IntuitionBase;
#define exec(o, d0, d1, a0, a1)  lc(SysBase, o, d0, d1, 0, 0, a0, a1, 0, 0)
#define AllocMem(s, f)  exec(-198, s, f, 0, 0)
#define FreeMem(p, s)   exec(-210, s, 0, 0, (u32)(p))
#define Signal(t, s)    exec(-324, s, 0, 0, (u32)(t))
#define Wait(s)         exec(-318, s, 0, 0, 0)
#define FindTask(n)     exec(-294, 0, 0, 0, n)
#define CTRL_C  0x1000
#define S_TICK  0x10000
#define S_DONE  0x20000
static struct Task *me;
static u8 mact[92 + 8] __attribute__((aligned(4)));
#define MT ((u32)mact)
extern u32 trap_n[8], trap_last[8], mac_time, gate_n[64];
static u32 my_req, stack0[8192];
static struct { volatile u32 off, len, to; volatile s32 err; const char *volatile stop; } rq;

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
			if (((volatile u32 *)0x00F7F100)[8]) { ((void (*)(const char *))((volatile u32 *)0x00F7F100)[8])("[macrun] "); ((void (*)(const char *))((volatile u32 *)0x00F7F100)[8])(line); }
			n = 0;
		}
	}
}
/* the Mac task: bytes of the volume; the host process reads them */
int host_read(u32 off, u32 len, u32 to)
{
	rq.off = off; rq.len = len; rq.to = to;
	Signal(me, my_req);
	Wait(S_DONE);
	return rq.err;
}
void mac_stop(const char *why)
{
	rq.stop = why;
	Signal(me, my_req);
	for (;;) Wait(S_DONE);
}
static struct MsgPort *port;
static struct timerequest *tr;
static struct IOStdReq *dk;
static u8 blk[2048] __attribute__((aligned(16)));
static int rd(u32 off, u32 len, u32 to)
{
	dk->io_Command = 2; dk->io_Offset = off; dk->io_Length = len; dk->io_Data = (APTR)to;
	return exec(-456, 0, 0, 0, (u32)dk);
}
static int volume(void)                /* the first HFS partition of an Apple partition map, or a bare volume */
{
	u32 i, n = 1;
	if (rd(0, 1024, (u32)blk)) return 0;
	if (W(blk + 512) == 0x504D) {
		for (i = 1; i <= n; i++) {
			if (rd(i * 512, 512, (u32)blk) || W(blk) != 0x504D) return 0;
			n = L(blk + 4);
			if (L(blk + 48) == 0x4170706C && L(blk + 52) == 0x655F4846) { vol_off = L(blk + 8) * 512; vol_blocks = L(blk + 12); break; }
		}
	} else { vol_off = 0; vol_blocks = 0; }
	if (rd(vol_off, 2048, (u32)blk)) return 0;
	if (!vol_blocks) vol_blocks = W(blk + 1024 + 18) * (L(blk + 1024 + 20) / 512) + W(blk + 1024 + 28) + 2;   /* the volume header's block count and size */
	mlog("volume at %x, %d blocks, boot blocks %x, volume header %x\n", vol_off, vol_blocks, W(blk), W(blk + 1024));
	return W(blk + 1024) == 0x4244;
}
static void tick(void) { tr->tr_node.io_Command = TR_ADDREQUEST; tr->tr_time.tv_secs = 0; tr->tr_time.tv_micro = 16667; exec(-462, 0, 0, 0, (u32)tr); }
int mr_main(const char *arg, u32 len)
{
	u32 unit = 1, secs = 0, i, n = 0, mem = 0, memsz = 0, sig, top; struct Screen *scr = 0; u32 more = 0;
	(void)len;
	SysBase = *(void **)4;
	while (*arg == ' ') arg++;
	for (i = 0; *arg >= '0' && *arg <= '9'; arg++) i = i * 10 + *arg - '0', unit = i;
	while (*arg == ' ') arg++;
	for (; *arg >= '0' && *arg <= '9'; arg++) secs = secs * 10 + *arg - '0';
	me = (struct Task *)FindTask(0); my_req = 1u << lc(SysBase, -330, -1, 0, 0, 0, 0, 0, 0, 0);
	DOSBase = (void *)exec(-552, 36, 0, 0, (u32)"dos.library"); IntuitionBase = (void *)exec(-552, 37, 0, 0, (u32)"intuition.library");
	port = (void *)exec(-666, 0, 0, 0, 0); tr = (void *)exec(-654, sizeof *tr, 0, (u32)port, 0); dk = (void *)exec(-654, sizeof *dk, 0, (u32)port, 0);
	if (lc(SysBase, -444, 0, 0, 0, 0, (u32)"timer.device", (u32)tr, 0, 0)) return 20;
	if (lc(SysBase, -444, unit, 0, 0, 0, (u32)"macscsi.device", (u32)dk, 0, 0) || !volume()) { mlog("no Mac volume on unit %d\n", unit); lflush(); return 20; }
	/* one piece of memory: the Mac's RAM from a page's start, its low memory, the ROM's copy, the chips' cells, the map's tables */
	ram_size = RAM_MB << 20; memsz = ram_size + LOW_SIZE + ROM_SIZE + IO_SIZE / 2 + 0x2000 + 0x10000;
	if (!(mem = AllocMem(memsz, 0x10001))) { mlog("no memory\n"); lflush(); return 20; }
	ram_base = (mem + 0xFFFF) & ~0xFFFFu; top = ram_base + ram_size;
	mr_low = top; rom_copy = mr_low + LOW_SIZE; io_cells = rom_copy + ROM_SIZE; tab_mem = io_cells + IO_SIZE / 2;
	ram_size -= 0x10000; fb_base = ram_base + ram_size;                          /* the picture behind the Mac's RAM */
	for (i = 0; i < ROM_SIZE; i += 4) L(rom_copy + i) = L(ROM_AT + i);
	L(mr_low + 4) = L(4);                                                        /* ExecBase: exec's calls from the Mac task */
	gate_reset(); mac_time = 0xB0000000;
	if (!rom_prepare(fb_base, fb_w, fb_h, fb_bpr) || !map_make()) { lflush(); FreeMem(mem, memsz); return 20; }
	mr_hsp = (u32)(stack0 + 8192); mr_srh = 0x27; mr_host = 0;
	{
		struct TagItem t[] = { { SA_Width, 640 }, { SA_Height, 400 }, { SA_Depth, 1 }, { SA_DisplayID, 0x8004 }, { SA_Quiet, 1 }, { SA_ShowTitle, 0 }, { SA_Title, (u32)"MacRun" }, { TAG_DONE, 0 } };
		if (IntuitionBase) scr = (void *)lc(IntuitionBase, -612, 0, 0, 0, 0, 0, (u32)t, 0, 0);
	}
	mlog("ram %x size %x low %x rom %x screen %x; ROMBase copy %x\n", ram_base, ram_size, mr_low, rom_copy, (u32)scr, L(rom_copy));
	B(MT + 8) = 1; B(MT + 9) = -2; L(MT + 10) = (u32)"MacRun: Mac OS";
	L(MT + 18) = 0x3FFFF; L(MT + 30) = S_TICK; L(MT + 42) = (u32)mr_except; L(MT + 50) = (u32)mr_trap;
	L(MT + 54) = (u32)(stack0 + 1024); L(MT + 58) = ram_base; L(MT + 62) = ram_base + ram_size; L(MT + 66) = (u32)mr_switch; L(MT + 70) = (u32)mr_launch;
	lflush();
	lc(SysBase, -282, 0, 0, 0, 0, 0, MT, (u32)mac_entry, 0);
	/* AddTask clears both; the task has a lower priority than this process and has not run yet */
	L(MT + 30) = S_TICK; B(MT + 14) |= 0xC0;                                     /* tc_SigExcept; TF_SWITCH, TF_LAUNCH */
	mlog("switches %d; vars low %x regs %x ring %x mac %x task %x\n", mr_nsw, mr_low, (u32)mr_regs, (u32)mr_ring, (u32)&mr_mac, MT); lflush();
	tick();
	for (;;) {
		sig = Wait(CTRL_C | my_req | 1u << port->mp_SigBit);
		if (sig & CTRL_C) { mlog("ended by break\n"); break; }
		if (sig & my_req) {
			if (rq.stop) { mlog("stopped: %s\n", rq.stop); break; }
			rq.err = rd(vol_off + rq.off, rq.len, rq.to) ? -36 : 0;
			gate_n[60]++; gate_n[61] += rq.len;
			Signal(MT, S_DONE);
		}
		if (exec(-468, 0, 0, 0, (u32)tr)) {
			exec(-474, 0, 0, 0, (u32)tr); tick(); n++;
			Signal(MT, S_TICK);
			if (n % 60 == 0) mac_time++;
			if (scr && n % 8 == 0) {
				PLANEPTR p = scr->RastPort.BitMap->Planes[0]; u32 b = scr->RastPort.BitMap->BytesPerRow, y;
				for (y = 0; y < fb_h; y++) exec(-624, fb_bpr, 0, fb_base + y * fb_bpr, (u32)p + y * b);
			}
			if (n % 120 == 0 && more++ < 400) {
				mlog("%d s: A-lines %d at %x, switches %d, Ticks %d, SR %x, privileged %d gates %d other %d interrupts %d RTE %d; last %d at %x word %x; read %d in %d\n", n / 60, mr_nal, mr_ring[mr_ri / 4],
				     mr_nsw, L(mr_low + 0x16A), mr_srh, trap_n[0], trap_n[1], trap_n[2], trap_n[3], trap_n[4], trap_last[0], trap_last[1], trap_last[2], gate_n[61], gate_n[60]);
			}
			lflush();
			if (secs && n / 60 >= secs) { mlog("time over\n"); break; }
		}
	}
	mlog("vars: low %x regs %x ring %x fb %x\n", mr_low, (u32)mr_regs, (u32)mr_ring, fb_base);
	lflush();
	exec(-288, 0, 0, 0, MT);                                                     /* RemTask: it is not running, so the system's map is in place */
	exec(-480, 0, 0, 0, (u32)tr); exec(-474, 0, 0, 0, (u32)tr); exec(-450, 0, 0, 0, (u32)tr); exec(-450, 0, 0, 0, (u32)dk);
	if (scr) lc(IntuitionBase, -66, 0, 0, 0, 0, (u32)scr, 0, 0, 0);
	FreeMem(mem, memsz);
	return 0;
}
