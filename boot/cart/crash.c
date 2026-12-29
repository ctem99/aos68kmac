/* Crash capture (level 2 of the machine reports; docs/diagnostics.md "Machine reports"). Every exception that
 * reaches exec's handler and ends a program or the system, and every dead-end Alert(), is recorded
 * with registers, exception frame, stack, code bytes, task or process, the loaded segment holding the
 * PC, the places of the registers and of the addresses on the stack, and the tail of the RAM log (RELEASE: the events, events.h), into "Crash report.txt" (text, one 8 KB slot per entry) and "Crash
 * report.bin" (binary records, the same slot) on the HFS partition of the boot disk. The blocks are
 * written through the 53C96 directly (scsi.c scsi_raw), not through DOS or the device task, so the
 * report is written while DOS or the system is dead; the slot LBAs come from the report table
 * (report.h). The record waits in crash_rec (link.ld: outside the image, kept by a ColdReboot) while
 * the SCSI bus is in use, and the VIA1 tick writes it once the bus is free, at the latest 10 s later
 * (the request that holds the bus is then taken as dead), or at the next start after a reset.
 * Which exceptions end a program: exec's exception handler (exceptions.asm) calls the task's
 * tc_TrapCode; exec's default (ExecBase TaskTrapCode, alert.asm DfltTaskTrap: dead-end alert) and
 * dos.library's AbortHandler for processes (doslib.asm 1306: "Software Failure" requester, Suspend or
 * Reboot) are in the Kickstart ROM. A trap code elsewhere is a program's own handler, which may
 * resume: not recorded. Exceptions in supervisor mode always end the system. DfltTaskTrap enters
 * Alert's code directly (alert.asm 190-192), not through the library vector, so such a crash is the
 * exception record alone; Alert() through its vector (alert_hook) is recorded when AT_DeadEnd
 * (bit 31) is set, unless it follows a recorded exception of the same vector within 2 s. An access fault that the
 * extension's fault-loop guard gave up (chip.c acc_fault_c) is recorded whoever handles it, with a "Fault loop" line.
 * Writes that were dropped at a protected page (chip.c prot_set, low_judge) are no crash: the program goes on. They share one entry
 * for each start, a line for each place, which crash_tick writes again when a line has come (crash_prot).
 * Structures: exec/execbase.i (ThisTask $114, TaskTrapCode $130, ResModules $12C, IDNestCnt $126,
 * TDNestCnt $127, TaskReady $196, TaskWait $1A4), exec/tasks.i (tc_State 15, tc_SPReg 54,
 * tc_SPLower 58, tc_SPUpper 62, tc_TrapCode 50), dos/dosextens.h (pr_SegList 128, pr_CLI 172;
 * cli_CommandName 16, cli_Module 60), dos/doshunks.h and the LoadSeg segment layout (size long at -4,
 * next BPTR at 0, code from +4), exec/resident.h (rt_EndSkip 6, rt_Name 14, rt_IdString 18). */
#include "vecs.h"
#include "../report.h"

/* report strings: the crash report's string table */
#define C_TITLE    "Crash report 000000 (level 2: Kickstart extension, independent of AmigaOS DOS)"
#define C_H_EVENT  "== Event =="
#define C_H_TASK   "== Task =="
#define C_H_REGS   "== Registers =="
#define C_H_SEG    "== Segment =="
#define C_H_CODE   "== Code =="
#define C_H_STACK  "== Stack =="
#define C_H_MACH   "== Machine =="
#define C_H_LOG    "== RAM log =="
#define C_H_END    "== End =="
#define C_EXC      "Exception: vector "
#define C_SR       ", SR "
#define C_PC       ", PC "
#define C_FMT      ", frame format "
#define C_ACCESS   "Access: address "
#define C_SSW      ", SSW "
#define C_LOOP     "Fault loop: the same access fault "
#define C_LOOP2    " times in a row without its instruction completing; given up by the Kickstart extension"
#define C_ISTK     "Interrupt stack overflow: the canary at the bottom of the Kickstart extension's interrupt stack ("
#define C_ISTK2    ", 64 bytes) overwritten"
#define C_ISTK3    "Found by the VIA1 tick at PC "
#define C_ISTK4    "; deepest use "
#define C_ISTK5    " of 16384 bytes; the bytes below the stack were written over (vbr.c)"
#define C_NOREGS   "Not recorded: registers (the overflow is found by the tick, not at an instruction)"
#define C_ALERT    "Alert: "
#define C_DEADEND  " (dead end)"
#define C_FROM     " from "
#define C_MODE_S   "Mode: supervisor"
#define C_MODE_U   "Mode: user"
#define C_BOOT     "Boot: "
#define C_TICKS    ", time since the Kickstart start: "
#define C_SECS     " s"
#define C_TASK     "Task: "
#define C_PROC     " (process)"
#define C_TASKT    " (task)"
#define C_NOTASK   "Not read: task (ExecBase or ThisTask outside RAM)"
#define C_CMD      "Command: "
#define C_STATE    "State "
#define C_PRI      ", priority "
#define C_STACKR   "Stack: "
#define C_SP       ", stack pointer "
#define C_TRAP     "Trap code: "
#define C_TRAPEX   " (exec default: dead-end alert)"
#define C_TRAPROM  " (in the Kickstart ROM: dos.library requester)"
#define C_NEST     "Disable nesting "
#define C_FORBID   ", Forbid nesting "
#define C_USP      "USP "
#define C_SSP      ", SSP "
#define C_SEGPROG  "PC in program \""
#define C_HUNK     "\", hunk "
#define C_OTHER    " (code of another process)"
#define C_SEGAT    ", segment "
#define C_ROMMOD   "PC in Kickstart module \""
#define C_ROMAT    "\" at RomTag "
#define C_PLUS     " + "
#define C_EXT      "PC in the Kickstart extension at + "
#define C_NEARLIB  "PC not in a loaded segment; nearest library base below: \""
#define C_NOSEG    "Not found: segment holding the PC (not in a program, the Kickstart ROM or a library)"
#define C_NOMEM    "Not read: bytes at "
#define C_NOMEMR   " (no RAM there)"
#define C_VBR      "VBR "
#define C_CACR     ", CACR "
#define C_TC       ", TC "
#define C_AMIGAV   "Amiga table handler for the vector: "
#define C_DROPPED  "Events not recorded while this one waited: "
#define C_H_PLACE  "== Places =="
#define C_H_EVLOG  "== Events =="
#define C_P_PORT   "port + "
#define C_P_KICK   "Kickstart + "
#define C_P_KEXT   "Kickstart extension + "
#define C_P_SEG    "segment "
#define C_P_BYTES  " bytes) + "
#define C_P_STACK  "stack + "
#define C_P_TASK   "task + "
#define C_P_REG    "chip register "
#define C_P_RAM    "RAM"
#define C_P_NORAM  "no RAM"
#define C_P_ODD    ", odd address"
#define C_P_PC     "PC "
#define C_P_ACCESS "Access "
#define C_P_WORD   "Instruction word "
#define C_P_NOWORD "Instruction word: not shown (two characters)"
#define C_P_SIZE   "Stack size "
#define C_P_USED   " bytes, in use "
#define C_P_BADST  "Stack size: not plausible"
#define C_P_AT     "Stack + "
#define C_P_NOSP   "Stack pointer: points nowhere (no RAM there); the stack is not read"
#define C_P_MORE   "Not listed: further addresses on the stack"
#define C_WAITED   "Written after the SCSI bus was free again"
#define C_FORCED   "Written after 10 s with the SCSI bus still held (its request taken as dead)"
#define C_LATER    "Written at the next start (after a reset)"
#define C_H_WRITES "== Writes =="
#define C_PROT     "Dropped writes into protected memory (Kickstart, Kickstart extension, vectors at address 0)"
#define C_AT       " s: address "
#define C_SIZE     ", size "
#define C_FULL     "Not recorded: further places"

#define HWINFO ((volatile u32 *)0x00F7F000)
#define HW_MAGIC 0x414F5348
#define L32(a) (*(volatile u32 *)(a))
#define W16(a) (*(volatile u16 *)(a))
#define B8(a)  (*(volatile u8 *)(a))

extern volatile u32 ticks_c, frames_c, blog_pos;     /* frames_c: 50 Hz from VIA1 T2, real time */
extern u8 blog_buf[];
int vecs_ram_addr(u32 a), vecs_prog_ram(u32 a);
int scsi_raw(int id, int write, u32 lba, u32 n, u8 *buf, int force);

u32 crash_regs[16];                       /* cart.S exc_hook / alert_hook: d0-d7, a0-a6 at entry */
extern u32 own_alert[];                   /* vecs.c */
extern u8 crash_buf[];                    /* link.ld: the record, outside the image (kept by a ColdReboot) */
#define REC_PENDING 0x43525348            /* 'CRSH' */
#define REC_WRITTEN 0x43525357            /* 'CRSW' */
struct crec {
	u32 magic, tick, boot, vec, alert, how, dropped, tn, dn, prot, entry, pad[5];     /* prot: the entry of dropped writes; its number once written */
	char text[RPT_SLOT_BYTES];
	u8 dump[RPT_SLOT_BYTES];
};
#define R ((struct crec *)crash_buf)

static volatile u8 busy;
static u32 last_vec, last_tick, boot_now;
/* chip.c acc_fault_c: a fault loop given up (crash_loop_n faults in a row), its frame passed on to the old vector
 * with this PC; recorded whoever handles the access fault (vecs.c exc_report), once per 2 s for the same PC */
u32 crash_loop_pc, crash_loop_n;
static u32 rec_loop, loop_last_pc, loop_last_tick, rec_deep;

/* a is read without a fault and without an effect: RAM that a program can own, page 0, the block (cartridge, Kickstart) or the
 * ROM's extension. The custom chips' and the CIAs' pages are mapped too, but a read there traps or changes a chip. Every address
 * that comes from a register, a frame or a structure of the crashed system goes through this first */
static int can_read(u32 a) { return vecs_ram_addr(a) && (a < 0x1000 || a - 0x00E00000u < 0x00200000u || vecs_prog_ram(a)); }

/* ---- text and dump builders ---- */
static void ps(const char *s) { while (*s && R->tn < RPT_SLOT_BYTES - 128) R->text[R->tn++] = *s++; }
static void pc(char c) { if (R->tn < RPT_SLOT_BYTES - 128) R->text[R->tn++] = c; }
static void nl(void) { pc('\r'); }
static void line(const char *s) { ps(s); nl(); }
static void pd(u32 v) { char b[12]; int i = 0; do { b[i++] = (char)('0' + v % 10); v /= 10; } while (v); while (i--) pc(b[i]); }
static void psd(s32 v) { if (v < 0) { pc('-'); v = -v; } pd((u32)v); }
static void ph(u32 v, int n) { static const char h[] = "0123456789ABCDEF"; pc('$'); while (n--) pc(h[(v >> (4 * n)) & 15]); }
/* a line's pieces in one call, which takes less room than a call for each: \001 a decimal number, \002 \003 \004 \006 \010 a hexadecimal
 * one of so many digits, \005 a text, \007 a signed byte; a text ends with \r where the line does */
static __attribute__((noinline)) void pf(const char *f, ...)
{
	__builtin_va_list a;
	char c;
	__builtin_va_start(a, f);
	while ((c = *f++)) {
		u32 v;
		if (c > 8) { pc(c); continue; }
		v = __builtin_va_arg(a, u32);
		if (c == 1) pd(v);
		else if (c == 5) ps((const char *)v);
		else if (c == 7) psd((signed char)v);
		else ph(v, c);
	}
	__builtin_va_end(a);
}
static void pstr(u32 s, u32 max)
{
	u32 i;
	if (!s || !can_read(s)) { pc('?'); return; }
	for (i = 0; i < max && B8(s + i); i++) pc(B8(s + i) >= 32 && B8(s + i) < 127 ? (char)B8(s + i) : '.');
}
static void pbstr(u32 b)                  /* BCPL string at BPTR b */
{
	u32 s = b << 2, n, i;
	if (!b || !can_read(s)) { pc('?'); return; }
	n = B8(s);
	for (i = 1; i <= n && i < 64; i++) pc(B8(s + i) >= 32 && B8(s + i) < 127 ? (char)B8(s + i) : '.');
}
static void hexrows(u32 a, u32 n)
{
	u32 r, i;
	for (r = 0; r < n; r += 16) {
		ps("  "); ph(a + r, 8); pc(':');
		if (!can_read(a + r) || !can_read(a + r + 15)) { ps(" "); ps(C_NOMEM); ph(a + r, 8); ps(C_NOMEMR); nl(); continue; }
		for (i = 0; i < 16; i += 2) { pc(' '); ph(W16(a + r + i), 4); }
		nl();
	}
}
static void drec(u32 tag, u32 src, u32 n, int mem)     /* mem: src is an address to read guarded */
{
	u8 *d = R->dump;
	u32 i, m = (n + 3) & ~3u;
	if (R->dn + 8 + m > RPT_SLOT_BYTES) return;
	*(u32 *)(d + R->dn) = tag; *(u32 *)(d + R->dn + 4) = n;
	for (i = 0; i < m; i++) {
		u8 v = 0;
		if (i < n) v = mem ? (can_read(src + i) ? B8(src + i) : 0) : ((const u8 *)src)[i];
		d[R->dn + 8 + i] = v;
	}
	R->dn += 8 + m;
}

static void head_(const char *s) { line(s); }
static const char *vec_name(u32 v)
{
	switch (v) {
	case 2: return "access fault"; case 3: return "address error"; case 4: return "illegal instruction";
	case 5: return "zero divide"; case 6: return "CHK"; case 7: return "TRAPV"; case 8: return "privilege violation";
	case 10: return "line 1010 emulator"; case 11: return "line 1111 emulator"; case 14: return "format error";
	case 24: return "spurious interrupt"; default: return "other";
	}
}

/* ---- segment search ---- */
static int in_seglist(u32 bptr, u32 pc_, u32 *hunk, u32 *off, u32 *start)
{
	u32 n;
	for (n = 0; bptr && n < 256; n++) {
		u32 s = bptr << 2, size;
		if (!can_read(s) || !can_read(s - 4)) return 0;
		size = L32(s - 4);
		if (size < 8 || size > 0x1000000 || !can_read(s + size - 5)) return 0;     /* no segment: a list of the ROM's */
		if (pc_ >= s + 4 && pc_ < s - 4 + size) { *hunk = n; *off = pc_ - (s + 4); *start = s + 4; return 1; }
		bptr = L32(s);
	}
	return 0;
}
/* the program of a process: its CLI command (cli_Module) or the seglist array (pr_SegList, entries 1-3) */
static int proc_seg(u32 t, u32 pc_, u32 *hunk, u32 *off, u32 *start, u32 *name_bstr)
{
	u32 cli, arr, k;
	if (B8(t + 8) != 13) return 0;
	cli = L32(t + 172) << 2;
	*name_bstr = 0;
	if (cli && can_read(cli)) {
		*name_bstr = L32(cli + 16);
		if (in_seglist(L32(cli + 60), pc_, hunk, off, start)) return 1;
	}
	arr = L32(t + 128) << 2;
	if (arr && can_read(arr))
		for (k = 1; k <= 3; k++) if (in_seglist(L32(arr + 4 * k), pc_, hunk, off, start)) { if (!*name_bstr) *name_bstr = 0; return 1; }
	return 0;
}
static void segment(u32 eb, u32 task, u32 pc_)
{
	u32 hunk, off, start, nb, l;
	if (eb && task && can_read(task) && proc_seg(task, pc_, &hunk, &off, &start, &nb)) {
		ps(C_SEGPROG); if (nb) pbstr(nb); else pstr(L32(task + 10), 32); pf(C_HUNK "\001" C_PLUS "\006" C_SEGAT "\010\r", hunk, off, start);
		return;
	}
	if (eb) {
		static const u16 lists[2] = { 0x196, 0x1A4 };
		for (l = 0; l < 2; l++) {
			u32 n = L32(eb + lists[l]), k;
			for (k = 0; n && can_read(n) && L32(n) && k < 128; k++, n = L32(n))
				if (proc_seg(n, pc_, &hunk, &off, &start, &nb)) {
					ps(C_SEGPROG); if (nb) pbstr(nb); else pstr(L32(n + 10), 32); pf(C_HUNK "\001" C_PLUS "\006" C_SEGAT "\010" C_OTHER "\r", hunk, off, start);
					return;
				}
		}
	}
	if (pc_ >= 0x00F80000 && pc_ < 0x01000000 && eb) {
		u32 a = L32(eb + 0x12C), best = 0, k;
		for (k = 0; a && can_read(a) && k < 512; k++, a += 4) {
			u32 rt = L32(a);
			if (!rt) break;
			if (rt & 0x80000000) { a = (rt & 0x7FFFFFFF) - 4; continue; }
			if (can_read(rt) && rt <= pc_ && rt > best && pc_ < L32(rt + 6)) best = rt;
		}
		if (best) { ps(C_ROMMOD); pstr(L32(best + 18), 48); pf(C_ROMAT "\010" C_PLUS "\006\r", best, pc_ - best); return; }
	}
	if (pc_ >= 0x00F00000 && pc_ < 0x00F80000) { pf(C_EXT "\006\r", pc_ - 0x00F00000); return; }
	if (eb) {
		u32 n = L32(eb + 378), best = 0, k;                    /* LibList */
		for (k = 0; n && can_read(n) && L32(n) && k < 256; k++, n = L32(n))
			if (n <= pc_ && n > best && pc_ - n < 0x40000 && n < 0x00F00000) best = n;
		if (best) { ps(C_NEARLIB); pstr(L32(best + 10), 32); pf("\" \010" C_PLUS "\006\r", best, pc_ - best); return; }
	}
	line(C_NOSEG);
}

static u32 rd_cacr(void) { u32 v; __asm__ volatile("movec %%cacr, %0" : "=d"(v)); return v; }
static u32 rd_tc(void) { u32 v; __asm__ volatile("movec %%tc, %0" : "=d"(v)); return v; }
static u32 rd_vbr(void) { u32 v; __asm__ volatile("movec %%vbr, %0" : "=d"(v)); return v; }
static u32 rd_usp(void) { u32 v; __asm__ volatile("move.l %%usp, %0" : "=a"(v)); return v; }

/* ExecBase, 0 outside RAM, and its running task, 0 likewise */
static __attribute__((noinline)) u32 exec_task(u32 *t)
{
	u32 eb = L32(4), k;
	*t = 0;
	if (!can_read(eb) || (eb & 1)) return 0;
	k = L32(eb + 0x114);
	if (can_read(k) && !(k & 1)) *t = k;
	return eb;
}
static __attribute__((noinline)) void who(u32 task)
{
	pf(C_TASK "\010 \"", task); pstr(L32(task + 10), 40); pc('"'); ps(B8(task + 8) == 13 ? C_PROC : C_TASKT); nl();
	if (B8(task + 8) == 13 && L32(task + 172) && can_read(L32(task + 172) << 2)) { ps(C_CMD); pc('"'); pbstr(L32((L32(task + 172) << 2) + 16)); pc('"'); nl(); }
}
/* the entry begins: version, header's length (report.h) and the title */
static __attribute__((noinline)) void begin(void)
{
	R->tn = 0; R->dn = RPT_BIN_HEAD; R->how = R->dropped = R->prot = R->entry = R->vec = R->alert = 0;
	R->boot = boot_now; R->tick = frames_c;
	*(u32 *)R->dump = 0x43525344; *(u32 *)(R->dump + 4) = RPT_BIN_VERSION;   /* 'CRSD', version, */
	*(u32 *)(R->dump + 12) = RPT_BIN_HEAD;                              /* header length (report.h) */
	line(C_TITLE); nl();
	head_(C_H_EVENT);
}

/* The Places part: what the one report file for testers (reportfile.h) takes of the registers and the stack. A value is
 * given as a place: an offset in the cartridge, Kickstart, a segment of the task's program (its number and size; its
 * address is not named), the task's stack or its structure; a chip register; a number below 4096 either side of 0.
 * Any other value is only said to be RAM or no RAM, as it may be four characters of a text.
 * place_of: 1 written (or, with quiet, to be written) as cartridge, Kickstart or segment, else 0 */
static u32 st_lo, st_up;
static int place_of(u32 v, u32 task, int quiet)
{
	u32 h, o, st, nb;
	const char *n = v - 0x00F00000u < 0x80000u ? C_P_PORT : v - 0x00F80000u < 0x80000u ? C_P_KICK : v - 0x00E00000u < 0x80000u ? C_P_KEXT : 0;
	if (n) { if (!quiet) pf("\005\006", n, v & 0x7FFFF); return 1; }
	if (!task || !can_read(v) || !proc_seg(task, v, &h, &o, &st, &nb)) return 0;
	if (!quiet) pf(C_P_SEG "\001 (\001" C_P_BYTES "\006", h, L32(st - 8) - 8, o);
	return 1;
}
static void place(u32 v, u32 task)
{
	if (v + 0x1000 < 0x2000) ph(v, 8);
	else if (place_of(v, task, 0)) ;
	else if (v - st_lo < st_up - st_lo) pf(C_P_STACK "\006", v - st_lo);
	else if (task && v - task < 232) pf(C_P_TASK "\002", v - task);
	else if (v - 0x00DFF000u < 0x1000 || v - 0x00BF0000u < 0x10000) pf(C_P_REG "\006", v);
	else { ps(can_read(v) ? C_P_RAM : C_P_NORAM); if (v & 1) ps(C_P_ODD); }
	nl();
}
#define P_MOST 40                          /* addresses of the stack in the text */
static void places(int kind, u32 task, u32 pc_, u32 frame, u32 sp, const u32 *regs)
{
	u32 i, n = 0, end;
	head_(C_H_PLACE);
	st_lo = st_up = 0;
	if (task) { st_lo = L32(task + 58); st_up = L32(task + 62); if (st_up - st_lo > 0x1000000) st_up = st_lo; }
	ps(C_P_PC); place(pc_, task);
	if (can_read(pc_) && !(pc_ & 1)) {
		u32 w = W16(pc_), a = w >> 8, b = w & 255;
		if (a - 32 < 95 && b - 32 < 95) line(C_P_NOWORD);      /* it may be text: a wild PC */
		else pf(C_P_WORD "\004\r", w);
	}
	if (kind == 1 && W16(frame + 6) >> 12 == 7) { ps(C_P_ACCESS); place(L32(frame + 0x14), task); }
	if (kind != 3) for (i = 0; i < 16; i++) { pc(i < 8 ? 'D' : 'A'); pc((char)('0' + (i & 7))); pc(' '); place(regs[i], task); }
	if (st_up == st_lo) line(C_P_BADST);
	else {
		pf(C_P_SIZE "\001", st_up - st_lo);
		if (sp - st_lo < st_up - st_lo) pf(C_P_USED "\001", st_up - sp);
		nl();
	}
	if (!can_read(sp)) { line(C_P_NOSP); nl(); return; }
	sp &= ~1u;
	end = sp - st_lo < st_up - st_lo && st_up - sp < 4096 ? st_up : sp + 4096;
	for (i = sp; i + 4 <= end && can_read(i) && can_read(i + 3); i += 2)
		if (place_of(L32(i), task, 1)) {
			if (n++ == P_MOST) { line(C_P_MORE); break; }
			pf(C_P_AT "\003 ", i - sp); place_of(L32(i), task, 0); nl();
		}
	nl();
}

#ifdef RELEASE
/* The events (events.h): a ring of numbers in place of the RAM log. An entry: the time in 1/50 s (frames_c) shifted up
 * by 8 bits with the event's number, and its value. An interrupt between the count's read and its write puts its event
 * into the same entry: one of the two is lost */
static u32 ev_ring[EVT_N][2], ev_pos;
void ev_put(u32 id, u32 val)
{
	u32 *e = ev_ring[ev_pos++ % EVT_N];
	e[0] = frames_c << 8 | id; e[1] = val;
}
static void events(void)
{
	u32 p = ev_pos, k = p > EVT_TEXT_N ? p - EVT_TEXT_N : 0, n = p < EVT_N ? p : EVT_N, i;
	u32 *d = (u32 *)(R->dump + R->dn);
	head_(C_H_EVLOG);
	for (; k < p; k++) {
		const u32 *e = ev_ring[k % EVT_N];
		u32 t = e[0] >> 8;
		pf("\001.\001 \001 \010\r", t / 50, t % 50 / 5, e[0] & 255, e[1]);
	}
	if (R->dn + 8 + n * 8 > RPT_SLOT_BYTES) return;
	*d++ = 0x45564E54; *d++ = n * 8;                           /* 'EVNT': the whole ring, oldest first */
	for (k = p - n, i = 0; i < n; i++, k++) { *d++ = ev_ring[k % EVT_N][0]; *d++ = ev_ring[k % EVT_N][1]; }
	R->dn += 8 + n * 8;
}
#endif

/* the record for one event; supervisor, IPL 7. kind 1 exception (frame), 2 alert */
static void build(int kind, u32 frame, u32 vec, u32 alert, u32 caller)
{
	u32 task, eb = exec_task(&task), sr = 0, pc_ = caller, sp, i, ssp;
	u32 regs[16];
	for (i = 0; i < 15; i++) regs[i] = crash_regs[i];
	begin();
	R->vec = vec; R->alert = alert;
	if (kind == 1) {
		u16 fv = W16(frame + 6);
		u32 fmt = fv >> 12;
		static const u8 fsz[16] = { 8, 8, 12, 12, 16, 0, 0, 60, 0, 0, 0, 0, 0, 0, 0, 0 };
		sr = W16(frame); pc_ = L32(frame + 2);
		ssp = frame + (fsz[fmt] ? fsz[fmt] : 8);
		pf(C_EXC "\001 (\005)" C_SR "\004" C_PC "\010" C_FMT "\001\r", vec, vec_name(vec), sr, pc_, fmt);
		if (fmt == 7) pf(C_ACCESS "\010" C_SSW "\004\r", L32(frame + 0x14), (u32)W16(frame + 0x0C));
		if (rec_loop) pf(C_LOOP "\001" C_LOOP2 "\r", rec_loop);
		line(sr & 0x2000 ? C_MODE_S : C_MODE_U);
		sp = (sr & 0x2000) ? ssp : rd_usp();
		regs[15] = sp;
		drec(0x4652414D, frame, fsz[fmt] ? fsz[fmt] : 8, 1);   /* 'FRAM' */
	} else if (kind == 3) {                                   /* crash_istack: caller = the tick's PC, alert = istack */
		__asm__ volatile("move.w %%sr, %0" : "=d"(sr));
		pf(C_ISTK "\010" C_ISTK2 "\r" C_ISTK3 "\010" C_ISTK4 "\001" C_ISTK5 "\r", alert, caller, rec_deep);
		ssp = 0;
		sp = alert - 128;                                      /* the Stack part: 128 bytes below it, then the canary */
		regs[15] = sp;
	} else {
		__asm__ volatile("move.w %%sr, %0" : "=d"(sr));
		pf(C_ALERT "\010\005" C_FROM "\010\r", alert, alert & 0x80000000 ? C_DEADEND : "", caller);
		ssp = 0;
		sp = crash_regs[15];
		regs[15] = sp;
	}
	pf(C_BOOT "\001" C_TICKS "\001" C_SECS "\r\r", boot_now, frames_c / 50);
	head_(C_H_TASK);
	if (!task) line(C_NOTASK);
	else {
		who(task);
		pf(C_STATE "\001" C_PRI "\007\r" C_STACKR "\010-\010" C_SP "\010\r" C_TRAP "\010", (u32)B8(task + 15), (u32)B8(task + 9), L32(task + 58), L32(task + 62), sp, L32(task + 50));
		if (eb && L32(task + 50) == L32(eb + 0x130)) ps(C_TRAPEX); else if (L32(task + 50) >= 0x00F80000 && L32(task + 50) < 0x01000000) ps(C_TRAPROM);
		nl();
		drec(0x5441534B, task, 232, 1);                         /* 'TASK' */
	}
	if (eb) pf(C_NEST "\007" C_FORBID "\007\r", (u32)B8(eb + 0x126), (u32)B8(eb + 0x127));
	nl();
	head_(C_H_REGS);
	if (kind == 3) line(C_NOREGS);
	else for (i = 0; i < 16; i++) {
		static const char rn[] = "D0D1D2D3D4D5D6D7A0A1A2A3A4A5A6A7";
		pc(rn[2 * i]); pc(rn[2 * i + 1]); pc(' '); ph(regs[i], 8); pc(i % 8 == 7 ? '\r' : ' ');
	}
	pf(C_USP "\010" C_SSP "\010\r", rd_usp(), ssp);
	{ u32 h[8]; h[0] = 0; h[1] = (u32)kind; h[2] = kind == 1 ? vec : alert; h[3] = pc_; h[4] = sr; h[5] = boot_now; h[6] = frames_c; h[7] = task;
	  drec(0x48454144, (u32)h, 32, 0); }                         /* 'HEAD' (entry number set at write) */
	if (kind != 3) drec(0x52454753, (u32)regs, 64, 0);            /* 'REGS' */
	nl();
	head_(C_H_SEG); segment(eb, task, pc_);
	nl();
	head_(C_H_CODE);
	hexrows((pc_ & ~15u) - 32, 80);
	drec(0x434F4445, pc_ - 256, 512, 1);                          /* 'CODE': PC - 256 .. PC + 256 */
	nl();
	head_(C_H_STACK);
	if (!can_read(sp)) line(C_P_NOSP);                        /* a program that lost it: nothing is read there */
	else {
		hexrows(sp & ~1u, 256);
		drec(0x5354414B, sp & ~1u, 4096, 1);                  /* 'STAK': 4 KB from the stack pointer */
	}
	nl();
	head_(C_H_MACH);
	pf(C_VBR "\010" C_CACR "\010" C_TC "\010\r", rd_vbr(), rd_cacr(), rd_tc());
	if (kind == 1) pf(C_AMIGAV "\010\r", vbr_get((int)(vec & 255)));
	nl();
	places(kind, task, pc_, frame, sp, regs);
#ifdef RELEASE
	events();
#else
	head_(C_H_LOG);
	{
		u32 p = blog_pos, n = p < 1536 ? p : 1536, k;
		k = p - n;
		if (k) while (k < p && blog_buf[k++ & (BLOG_SIZE - 1)] != '\n') ;     /* from the first whole line */
		for (; k < p; k++) { char c = (char)blog_buf[k & (BLOG_SIZE - 1)]; pc(c == '\n' ? '\r' : c); }
		if (n && blog_buf[(p - 1) & (BLOG_SIZE - 1)] != '\n') nl();
		n = p < 2048 ? p : 2048;
		if (R->dn + 8 + ((n + 3) & ~3u) <= RPT_SLOT_BYTES) {    /* 'BLOG': drec's layout, read from the ring */
			u8 *d = R->dump + R->dn;
			*(u32 *)d = 0x424C4F47; *(u32 *)(d + 4) = n;
			for (k = 0; k < ((n + 3) & ~3u); k++) d[8 + k] = k < n ? blog_buf[(p - n + k) & (BLOG_SIZE - 1)] : 0;
			R->dn += 8 + ((n + 3) & ~3u);
		}
	}
#endif
	nl();
	R->magic = REC_PENDING;
	last_vec = kind == 1 ? vec : 0; last_tick = frames_c;
}

/* ---- writing (scsi.c scsi_raw: 0 done, -1 bus in use, other: error) ---- */
u32 crash_sec[256];                    /* two sectors; vecs.c relayout has them at a start (relaid) */
#define tab crash_sec
#define blkbuf (crash_sec + 128)
static int tab_ok;
static int load_table(int force)
{
	u32 i, s = 0;
	int r;
	if (tab_ok) return 0;
	if (HWINFO[0] != HW_MAGIC || HWINFO[1] < 3 || !HWINFO[23]) return 2;
	r = scsi_raw((int)HWINFO[16], 0, HWINFO[23] - 1, 1, (u8 *)tab, force);
	if (r == -1) return 1;
	if (r || tab[0] != RPT_MAGIC) return 2;
	for (i = 0; i < 127; i++) s += tab[i];
	if (tab[127] != ~s) return 2;
	tab_ok = 1;
	return 0;
}

/* the text's last lines and its padding to the slot (R->tn kept: a later try adds them again), the dump's length in
 * its header; the text's length up to "== End ==" in crash_net[1] */
#ifndef RELEASE
u32 crash_net[3];                         /* netlog (scsi.c): records finished, the last one's text bytes and entry */
#endif
static void finish(void)
{
	u32 tn = R->tn, i;
	if (R->how) line(R->how == 1 ? C_WAITED : R->how == 2 ? C_FORCED : C_LATER);
	if (R->dropped) { ps(C_DROPPED); pd(R->dropped); nl(); }
	line(C_H_END);
#ifndef RELEASE
	crash_net[1] = R->tn;
#endif
	for (i = R->tn; i < RPT_SLOT_BYTES - 1; i++) R->text[i] = ' ';
	R->text[RPT_SLOT_BYTES - 1] = '\r';
	R->tn = tn;
	*(u32 *)(R->dump + 8) = R->dn;
}

/* 0 written, 1 bus in use (later), 2 not writable (no table or files, SCSI error) */
static int write_rec(int force)
{
	struct rpt_ent *t, *b;
	u32 sb, k, maxe = 0, e, slot, i, dpos;
	int id = (int)HWINFO[16], r = load_table(force);
	if (r) return r;
	t = rpt_entry(tab, RK_CRASH); b = rpt_entry(tab, RK_CRASH_BIN);
	if (!t || !t->slots || t->blocks / t->slots * 512 < RPT_SLOT_BYTES) return 2;
	sb = t->blocks / t->slots;
	for (k = 0; k < t->slots; k++) {                           /* entry numbers in the slots' first lines */
		const char *p = (const char *)blkbuf;
		r = scsi_raw(id, 0, t->lba + k * sb, 1, (u8 *)blkbuf, force);
		if (r == -1) return 1;
		if (r) return 2;
		if (p[0] == 'C' && p[1] == 'r' && p[12] == ' ') {
			for (e = 0, i = 13; i < 19 && p[i] >= '0' && p[i] <= '9'; i++) e = e * 10 + (u32)(p[i] - '0');
			if (i == 19 && e > maxe) maxe = e;
		}
	}
	e = R->entry ? R->entry : maxe + 1;
	R->entry = e;
	slot = (e - 1) % t->slots;
	for (i = 0, k = e; i < 6; i++, k /= 10) R->text[18 - i] = (char)('0' + k % 10);
	finish();
	for (dpos = RPT_BIN_HEAD; dpos + 8 <= R->dn; dpos += 8 + ((*(u32 *)(R->dump + dpos + 4) + 3) & ~3u))
		if (*(u32 *)(R->dump + dpos) == 0x48454144) { *(u32 *)(R->dump + dpos + 8) = e; break; }   /* 'HEAD': entry number */
	for (i = R->dn; i < RPT_SLOT_BYTES; i++) R->dump[i] = 0;
	r = scsi_raw(id, 1, t->lba + slot * sb, RPT_SLOT_BYTES / 512, (u8 *)R->text, force);
	if (r == -1) return 1;
	if (r) return 2;
	if (b && b->slots == t->slots && b->blocks / b->slots * 512 >= RPT_SLOT_BYTES)
		(void)scsi_raw(id, 1, b->lba + slot * (b->blocks / b->slots), RPT_SLOT_BYTES / 512, R->dump, force);
	puts_("[crash] report "); dec_(e); puts_(" written to the crash report slot "); dec_(slot); puts_("\n");
#ifndef RELEASE
	crash_net[2] = e;
#endif
	return 0;
}

static void try_write(int force)
{
	int r;
#ifndef RELEASE
	crash_net[2] = 0;
#endif
	r = write_rec(force);
	if (r == 0) R->magic = REC_WRITTEN;
	else if (r == 2) { finish(); R->magic = 0; puts_("[crash] report not written (no report table or SCSI error)\n"); }
#ifndef RELEASE
	if (r != 1) crash_net[0]++;                                /* finished: the network console sends it */
#endif
}

#ifndef RELEASE
/* netlog_tick (scsi.c): up to max bytes of the last finished record from byte off into d, and its length in *total;
 * the record: entry number (0: not written to the disk), text bytes, dump bytes, 0 (big-endian longs), the text as
 * the slot holds it up to "== End ==", the dump as the .bin slot holds it up to its bytes used. ~0 while a newer
 * event is being recorded over it (R->magic REC_PENDING). */
u32 crash_piece(u8 *d, u32 off, u32 max, u32 *total)
{
	u32 h[4], tn = crash_net[1], n = 0, k;
	if (R->magic == REC_PENDING || busy) return ~0u;
	h[0] = crash_net[2]; h[1] = tn; h[2] = R->dn; h[3] = 0;
	*total = 16 + tn + R->dn;
	for (; n < max && off + n < *total; n++) {
		k = off + n;
		d[n] = k < 16 ? ((const u8 *)h)[k] : k < 16 + tn ? (u8)R->text[k - 16] : R->dump[k - 16 - tn];
	}
	return n;
}
#endif

static u32 boot_count(void) { return HWINFO[0] == HW_MAGIC ? HWINFO[13] : 0; }

/* 1: a crash waits in the record. An entry of dropped writes gives way, written first when the bus is free */
static int waits(void)
{
	if (R->magic != REC_PENDING) return 0;
	if (!R->prot) { R->dropped++; return 1; }
	try_write(0);
	return 0;
}

/* chip.c: a write of n bytes at a by the code at pc, dropped at a protected page (supervisor, IPL 7). A place is an instruction: a loop is
 * one, with the first address it reached. The PC is the instruction's, or on a 68040 whose write was pending that of one behind it
 * (M68040 UM 8.4.6). At most PROT_N places a start; while a crash waits in the record a place is taken at its next write */
#define PROT_N 32
static u32 prot_at[PROT_N][2], prot_n;
COLD void crash_prot(u32 pc_, u32 sr, u32 a, u32 n)
{
	u32 i, eb, task, op = can_read(pc_) ? L32(pc_) : 0;
	for (i = 0; i < prot_n; i++) if (prot_at[i][0] == pc_ && prot_at[i][1] == op) return;
	if (busy || prot_n == PROT_N || (R->magic == REC_PENDING && !R->prot)) return;
	busy = 1;
	ev_put(EVT_PROT, a < 0x1000 || a - 0x00E00000u < 0x00200000u ? a : 0);
	prot_at[prot_n][0] = pc_; prot_at[prot_n++][1] = op;
	logf_("[prot] write dropped: address $\010, pc $\010\n", a, pc_);
	eb = exec_task(&task);
	boot_now = boot_count();
	if (!R->prot || R->boot != boot_now || (R->magic != REC_PENDING && R->magic != REC_WRITTEN)) {
		u32 h[8] = { 0, 4, a, pc_, sr, boot_now, frames_c, task };
		begin();
		R->prot = 1;
		pf(C_PROT "\r" C_BOOT "\001\r\r" C_H_WRITES "\r", boot_now);
		drec(0x48454144, (u32)h, 32, 0);                       /* 'HEAD': the first write */
	}
	pf("\001" C_AT "\010" C_SIZE "\001" C_PC "\010" C_SR "\004\r", frames_c / 50, a, n, pc_, sr);
	segment(eb, task, pc_);
	ps(C_P_PC); st_lo = st_up = 0; place(pc_, task);          /* the segment by its number and size (reportfile.txt) */
	if (task) who(task);
	nl();
	if (prot_n == PROT_N) line(C_FULL);
	R->how = 0; R->tick = frames_c; R->magic = REC_PENDING;
	busy = 0;
}

/* exc_report (vecs.c): an exception that goes on to exec's handler; supervisor, exception frame at frame */
void crash_exc(u32 frame, u32 vec)
{
	u16 sr = W16(frame), osr;
	u32 loop = vec == 2 && crash_loop_n && L32(frame + 2) == crash_loop_pc ? crash_loop_n : 0;
	crash_loop_n = 0;
	ev_put(EVT_EXC, vec << 24 | (L32(frame + 2) - 0x00F00000u < 0x100000u ? L32(frame + 2) : 0));
	if (busy) return;
	if (loop) {                                                /* a fault loop: recorded whatever handles it */
		if (L32(frame + 2) == loop_last_pc && frames_c - loop_last_tick < 100) return;
		loop_last_pc = L32(frame + 2); loop_last_tick = frames_c;
	} else if (!(sr & 0x2000) && !own_alert[0]) {              /* user mode: does the task's trap code end it? (vecs.c exc_report: the restart does) */
		u32 eb = L32(4), task = can_read(eb) ? L32(eb + 0x114) : 0, tc;
		if (task && can_read(task)) {
			tc = L32(task + 50);
			if (tc != L32(eb + 0x130) && !(tc >= 0x00F80000 && tc < 0x01000000)) return;   /* a program's own handler */
		}
	}
	__asm__ volatile("move.w %%sr, %0\n\tori.w #0x0700, %%sr" : "=d"(osr) :: "memory");
	busy = 1;
	boot_now = boot_count();
	if (!waits()) {
		puts_(loop ? "[crash] fault loop recorded\n" : "[crash] exception recorded\n");
		rec_loop = loop; build(1, frame, vec, 0, 0); rec_loop = 0;
		try_write(0);
	}
	busy = 0;
	__asm__ volatile("move.w %0, %%sr" :: "d"(osr) : "memory");
}

/* the VIA1 tick (vbr.c istack_check, IPL 6): the canary at the bottom of the interrupt stack lo found overwritten,
 * with the tick's interrupted PC and the deepest use in bytes; once per 2 s */
void crash_istack(u32 pc_, u32 lo, u32 deep)
{
	static u32 said, said_tick;
	u16 osr;
	if (busy || (said && frames_c - said_tick < 100)) return;
	said = 1; said_tick = frames_c;
	__asm__ volatile("move.w %%sr, %0\n\tori.w #0x0700, %%sr" : "=d"(osr) :: "memory");
	busy = 1;
	ev_put(EVT_ISTACK, deep);
	boot_now = boot_count();
	if (!waits()) {
		puts_("[crash] interrupt stack overflow recorded\n");
		rec_deep = deep; build(3, 0, 0, lo, pc_);
		try_write(0);
	}
	busy = 0;
	__asm__ volatile("move.w %0, %%sr" :: "d"(osr) : "memory");
}

/* alert_report (vecs.c): Alert() through its library vector, in the caller's mode */
static u32 a_num, a_caller;
static void alert_sv(void)
{
	busy = 1;
	boot_now = boot_count();
	if (!waits()) { puts_("[crash] dead-end alert recorded\n"); build(2, 0, 0, a_num, a_caller); try_write(0); }
	busy = 0;
}
void crash_alert(u32 num, u32 caller)
{
	ev_put(EVT_ALERT, num);
	if (!(num & 0x80000000) || busy) return;
	if (last_vec && (num & 0x7FFFFFFF) == last_vec && frames_c - last_tick < 100) return;   /* the exception just recorded (2 s) */
	crash_regs[15] += 20;                                      /* the caller's SP: alert_hook's 16 bytes and JSR's return address */
	a_num = num; a_caller = caller;
	crash_super(alert_sv);
}

/* VIA1 tick (vecs.c vecs_service1), IPL 6: a record still waiting is written once the bus is free */
void crash_tick(void)
{
	if (R->magic != REC_PENDING || busy || (ticks_c & 255)) return;
	boot_now = boot_count();
	if (R->prot && (vbr_virt0 || (R->boot == boot_now && frames_c - R->tick < 100))) return;      /* no takeover held up; 2 s for further places */
	busy = 1;
	if (R->boot != boot_now) R->how = 3;
	else if (R->prot) R->how = 0;
	else if (frames_c - R->tick > 500) R->how = 2;              /* 10 s (frames_c: 50 Hz) */
	else R->how = 1;
	try_write(R->how == 2);
	busy = 0;
}

/* fn in supervisor mode at IPL 7, through exec Supervisor() (exceptions.asm Supervisor010: also from
 * supervisor mode) */
void (*crash_fn)(void);
__asm__(
"	.globl	crash_super\n"
"crash_super:\n"
"	movem.l	%d2-%d7/%a2-%a6, -(%sp)\n"
"	move.l	48(%sp), crash_fn\n"
"	move.l	4.w, %a6\n"
"	lea	1f(%pc), %a5\n"
"	jsr	-30(%a6)\n"
"	movem.l	(%sp)+, %d2-%d7/%a2-%a6\n"
"	rts\n"
"1:	move.w	%sr, -(%sp)\n"
"	ori.w	#0x0700, %sr\n"
"	movem.l	%d0-%d1/%a0-%a1, -(%sp)\n"
"	move.l	crash_fn, %a0\n"
"	jsr	(%a0)\n"
"	movem.l	(%sp)+, %d0-%d1/%a0-%a1\n"
"	move.w	(%sp)+, %sr\n"
"	rte\n");
