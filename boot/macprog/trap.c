/* The Mac task's traps. The Mac's ROM and programs take themselves to be in supervisor mode; the task runs in user mode, and what
 * the CPU does not let it do there is carried out here: the status register's upper byte (mp_srh), RTE from the frames that
 * low.S and this file push on the Mac's stack, the control registers, the cache instructions. Exceptions go to the Mac's own vectors.
 * Runs in supervisor mode: the system's page 0 is at 0 there, so addresses of the Mac's go through ha(); what they name is looked at first (mine),
 * because the map protects nothing in supervisor mode. UM: M68040 User's Manual. */
#include "macprog.h"
u8 gate_code;
struct frame { u16 sr; u32 pc; u16 fv; } __attribute__((packed));
#define R mp_regs
#define SP mp_regs[15]
u32 trap_n[8];                            /* handled: privileged, gates, reflected, interrupts, RTE */
volatile u8 mp_go;
static u8 lent_wr;                        /* an instruction runs with a spare page lent to it (map.c map_lend), traced; how often it has faulted */
u32 berr_n, trap_last[8], ctl[16], dead[4];
u32 ha(u32 a)
{
	if (a < LOW_SIZE) return a + mp_low;
	if (a - ROM_AT < ROM_SIZE) return a - ROM_AT + rom_copy;
	if (a - IO_AT < IO_SIZE) return ((a - IO_AT) & 0x1FFFF) + io_cells;
	return a;
}
/* the Mac's own memory, which its code writes: low memory, RAM with the picture, the chips' cells */
static int mine(u32 a) { return a < LOW_SIZE || a - ram_base < ram_blocks << 18 || a - IO_AT < IO_SIZE; }
static int in_rom(u32 a) { return a - ROM_AT < ROM_SIZE; }
/* a write there changes nothing, and no bus error comes on a Mac: the ROM, and where a Mac with this much memory has RAM and AmigaOS has its own here
 * (Kid Pix: the File Manager writes a name through a pointer that the program has never set) */
static int away(u32 a) { return in_rom(a) || (a - LOW_SIZE < ram_base + (ram_blocks << 18) - LOW_SIZE && a - ram_base >= ram_blocks << 18); }
static int room(u32 sp, u32 n) { return (sp - 64 < LOW_SIZE - 64 && sp - n < LOW_SIZE) || (sp - mp_rlo <= ram_base + ram_size - mp_rlo && sp - n >= ram_base); }
/* n bytes on the Mac's stack; 0: nothing goes on a stack that has left the Mac's memory */
static int down(u32 n, u32 pc, u32 fv)
{
	u32 top = L(mp_low + 0x108);
	/* the System's start code puts its stack at three quarters of MemTop, in A1 and SP: right for RAM that begins at 0, below ours when that is small or lies high */
	if (SP == R[9] && SP == top - (top >> 2) && SP - ram_base >= ram_size) SP = R[9] = ram_base + ((ram_size - (ram_size >> 2)) & ~3u);
	if (!room(SP, n)) { dead[0] = SP; dead[1] = pc; dead[2] = fv; dead[3]++; return 0; }
	SP -= n;
	return 1;
}
static int push(u16 sr, u32 pc, u16 fv)
{
	if (!down(8, pc, fv)) return 0;
	W(ha(SP)) = sr; W(ha(SP + 2)) = pc >> 16; W(ha(SP + 4)) = pc; W(ha(SP + 6)) = fv;
	return 1;
}
static u16 macsr(struct frame *f) { return (f->sr & 0xFF) | mp_srh << 8; }
static void setsr(struct frame *f, u16 sr) { f->sr = (f->sr & 0x3F00) | (sr & 0xFF); mp_srh = (sr >> 8 & 0x27) | 0x20; }
/* the effective address of a word's or long's operand; *pc behind its extension words */
static u32 ea(u32 mode, u32 reg, u32 size, u32 *pc)
{
	u32 a = R[8 + reg], x;
	switch (mode) {
	case 2: return a;
	case 3: R[8 + reg] = a + size; return a;
	case 4: R[8 + reg] = a - size; return a - size;
	case 5: x = (s32)(s16)W(ha(*pc)); *pc += 2; return a + x;
	case 6:
		x = W(ha(*pc)); *pc += 2;
		a += (s32)(s8)x + ((x & 0x800 ? R[x >> 12] : (u32)(s32)(s16)R[x >> 12]) << (x >> 9 & 3));
		return a;                     /* brief format only */
	default:
		if (reg == 0) { a = (s32)(s16)W(ha(*pc)); *pc += 2; return a; }
		if (reg == 1) { a = (u32)W(ha(*pc)) << 16 | W(ha(*pc + 2)); *pc += 4; return a; }
		if (reg == 2) { a = *pc + (s32)(s16)W(ha(*pc)); *pc += 2; return a; }
		a = *pc; *pc += size; return a;                /* immediate */
	}
}
static void gate_dead(void);
static u32 again_n, again_pc, again_r[16];
static void stop(struct frame *f) { mp_host = 1; SP = mp_hsp; f->pc = (u32)gate_dead; map_load(&mp_sys); }
static const u8 flen[16] = { 8, 8, 12, 12, 16, 8, 8, 60, 58, 20, 32, 92, 24, 8, 8, 8 };      /* a frame's length by its format */
/* the exception goes to the Mac's own handler, with the frame that the CPU has made; vec is the vector's number.
 * Of an access fault's frame the RTE of this task's must not go on with what was pending (UM 8.4.6.7): that is in the Mac's copy */
static void reflect(struct frame *f, u32 vec)
{
	u32 n = flen[f->fv >> 12], i;
	if (!down(n, f->pc, vec * 4)) { stop(f); return; }
	for (i = 0; i < n; i += 2) W(ha(SP + i)) = W((u32)f + i);
	W(ha(SP)) = macsr(f); W(ha(SP + 6)) = (f->fv & 0xF000) | vec * 4;
	if (n == 60) W((u32)f + 12) &= 0x0FFF;
	f->pc = L(mp_low + vec * 4);
}
static void interrupt(struct frame *f)
{
	u32 lv = irq_level();
	if (!room(SP, 8)) return;                              /* it waits until the stack is one again */
	mp_pend = 0; clock_ask();
	if (!lv) return;
	trap_n[3]++;
	if (!push(macsr(f), f->pc, 0x60 + lv * 4)) { stop(f); return; }
	mp_srh = 0x20 | lv; f->pc = L(mp_low + 0x60 + lv * 4); irq_taken(lv);
	if (trap_n[3] < 4) mlog("interrupt at %x: to %x; 192.. %x %x %x, VBL queue %x %x, a7 %x\n", L(ha(SP + 2)), f->pc, ML(0x192), ML(0x196), ML(0x19A), ML(0x160), ML(0x164), SP);
}
/* tc_Launch, supervisor mode: an interrupt waits (clock.c sets mp_pend, and the host process has made exec switch tasks by its own waking). The Mac's interrupt
 * is put between the task's kept registers (exec Switch: below the user stack pointer d0-a6, SR, PC and the FPU's state down to tc_SPReg)
 * and its stack, as if the CPU had taken it there. While the Mac masks it or a gate runs it waits for trap_c. exec's own
 * exceptions (tc_ExceptCode) are no way: they come back through ExecBase at address 4, which is the Mac's */
void launch_c(u32 task)
{
	u32 sp = L(task + 54), end = mp_usp, a, sr, pc, lv = irq_level();
	if (!mp_go || mp_host || (mp_srh & 7) || !lv || lent_wr || chip_open) return;
	if (sp - 1024 - ram_base >= ram_size - 1024 || end - sp >= 512) return;
	sr = W(end - 62); pc = L(end - 66);
	for (a = sp; a < end; a += 2) W(a - 8) = W(a);
	L(task + 54) = sp - 8;
	W(end - 8) = (sr & 0xFF) | mp_srh << 8; W(end - 6) = pc >> 16; W(end - 4) = pc; W(end - 2) = 0x60 + lv * 4;
	L(end - 8 - 66) = L(mp_low + 0x60 + lv * 4);
	mp_srh = 0x20 | lv; irq_taken(lv); trap_n[3]++; trap_n[5]++;
}
static int control(u32 op, u32 x)
{
	u32 r = x >> 12, c = x & 0xFFF, i = c & 0x800 ? 8 + (c & 7) : c & 7;
	if (op & 1) { ctl[i] = R[r]; if (c == 2) cache_push(0); } else R[r] = c == 0x801 ? 0 : c == 3 ? 0x8000 : ctl[i];      /* TC: low.S mp_quick */
	return 1;
}
static u8 fbuf[128] __attribute__((aligned(4))), fver;             /* fver: the version byte of this FPU's frames */
/* FSAVE's frames (UM 9.8): null 4 bytes, idle 4, an unimplemented instruction 52 (44 with version $40), busy 100. FRESTORE of any other is a format
 * error, and would be one in supervisor mode here */
static u32 fsize(u32 w)
{
	u32 v = w >> 8, n = w & 0xFF;
	return !v ? 4 : v == fver && (n == 0 || n == 0x60 || n == (v == 0x40 ? 0x28 : 0x30)) ? n + 4 : 0;
}
static u32 bad;                           /* the operand's address that is not the Mac's */
static int rd(u32 a, u32 n) { return (mine(a) && mine(a + n - 1)) || (in_rom(a) && in_rom(a + n - 1)) ? 1 : (bad = a, 0); }
static int wr(u32 a, u32 n) { return mine(a) && mine(a + n - 1) ? 1 : (bad = a, 0); }
#ifdef HIST                               /* make CDEF=-DHIST: which privileged instructions come to trap_c, how often, the last place of each: at the end into the log */
static struct { u32 op, n, pc; } hist[64];
static void hist_op(u32 op, u32 pc)
{
	u32 i;
	for (i = 0; i < 63 && hist[i].n && hist[i].op != op; i++) ;
	hist[i].op = op; hist[i].n++; hist[i].pc = pc;
}
#endif
/* 1: carried out; 0: no such instruction; 2: its operand is not the Mac's: a bus error, the instruction not begun */
static int privileged(struct frame *f)
{
	u32 pc = f->pc, op = W(ha(pc)), m = op >> 3 & 7, r = op & 7, a, n, keep = R[8 + r];
	pc += 2;
#ifdef HIST
	hist_op(op, f->pc);
#endif
	if ((op & 0xFFC0) == 0x40C0) {                         /* MOVE SR,ea */
		if (m == 0) R[r] = (R[r] & 0xFFFF0000) | macsr(f);
		else { a = ea(m, r, 2, &pc); if (wr(a, 2)) W(ha(a)) = macsr(f); else if (!away(a)) goto no; }
	} else if ((op & 0xFFC0) == 0x46C0) {                  /* MOVE ea,SR */
		if (m == 0) n = R[r]; else { a = ea(m, r, 2, &pc); if (!rd(a, 2)) goto no; n = W(ha(a)); }
		setsr(f, n);
	} else if (op == 0x007C || op == 0x027C || op == 0x0A7C) {
		n = W(ha(pc)); pc += 2; a = macsr(f);
		setsr(f, op == 0x007C ? a | n : op == 0x027C ? a & n : a ^ n);
	} else if (op == 0x4E73) {                             /* RTE */
		if (!rd(SP, 8)) goto no;
		a = ha(SP); trap_n[4]++; n = W(a + 6) >> 12;
		if (n == 7 && rd(SP, 60) && W(a + 12) & 0xF000) {
			/* a MOVEM begun, or a trace or floating-point exception due, behind the access fault: the CPU's own RTE does the rest (UM 8.4.6.7);
			 * one bit, "if the handler sets multiple bits, operation of the RTE is undefined" */
			for (r = 0; r < 30; r++) mp_fb[r] = W(a + r * 2);
			for (r = 0x8000; !(mp_fb[6] & r); r >>= 1) ;
			mp_fb[6] = (mp_fb[6] & 0x0FFF) | r; mp_fb[3] = 0x7008; mp_fb[0] = (f->sr & 0x3F00) | (W(a) & 0xFF);
			mp_f7 = 1;
		}
		setsr(f, W(a)); pc = (u32)W(a + 2) << 16 | W(a + 4); SP += flen[n];
	} else if ((op & 0xFFFE) == 0x4E7A) {                  /* MOVEC */
		control(op, W(ha(pc))); pc += 2;
	} else if ((op & 0xFFF0) == 0x4E60) {                  /* MOVE USP: the Mac has no use of it */
		if (op & 8) R[8 + r] = ctl[15]; else ctl[15] = R[8 + r];
	} else if (op == 0x4E72) { setsr(f, W(ha(pc))); pc += 2;   /* STOP: goes on */
	} else if ((op & 0xFFD8) == 0xF548) ctl[13] = (R[8 + r] & ~0xFFFu) | 1;                      /* PTEST: every address its own */
	else if (op == 0x4E70 || (op & 0xFF00) == 0xF500) ;    /* RESET, PFLUSH */
	else if ((op & 0xFF00) == 0xF400) cache_push(0);       /* CINV too: what it would throw away of the data cache may be AmigaOS's */
	else if ((op & 0xFFC0) == 0xF300) {                    /* FSAVE: no FPU instruction has run since the Mac's last, so the state is still its own */
		do_fsave(fbuf); if (fbuf[0]) fver = fbuf[0];
		n = fbuf[0] ? fbuf[1] + 4 : 4;
		a = m == 4 ? R[8 + r] -= n : ea(m, r, n, &pc);
		if (n > 100 || !wr(a, n)) { do_frest(fbuf); goto no; }
		for (r = 0; r < n; r += 2) W(ha(a + r)) = W(fbuf + r);
	} else if ((op & 0xFFC0) == 0xF340) {                  /* FRESTORE */
		a = m == 3 ? R[8 + r] : ea(m, r, 4, &pc);
		if (!rd(a, 4)) goto no;
		if (!(n = fsize(W(ha(a))))) { reflect(f, 14); return 2; }
		if (!rd(a, n)) goto no;
		for (u32 k = 0; k < n; k += 2) W(fbuf + k) = W(ha(a + k));
		if (m == 3) R[8 + r] += n;
		do_frest(fbuf);
	} else return 0;
	f->pc = pc; trap_n[0]++;
	return 1;
no:	R[8 + r] = keep;
	if (!down(60, f->pc, 8)) { stop(f); return 2; }
	for (n = 0; n < 60; n += 2) W(ha(SP + n)) = 0;
	W(ha(SP)) = macsr(f); ML(SP + 2) = f->pc; MW(SP + 6) = 0x7008; ML(SP + 8) = ML(SP + 0x14) = bad;
	MW(SP + 12) = (op & 0xFFC0) == 0x40C0 || (op & 0xFFC0) == 0xF300 ? 0x0401 : 0x0501;                /* an ATC fault, user data (UM figure 8-7) */
	f->pc = L(mp_low + 8);
	return 2;
}
/* An access fault: 1, the CPU goes on; 0, it is the Mac's bus error, the frame made ready for its handler.
 * A 68040 has gone on behind a write that faults: the writes that are still to be made stand in the frame, and nobody but the handler makes them (UM 8.4.6.7).
 * | frame                          | what it is (UM 8.4.6, table 8-6)                      | here |
 * | a read faults (SSW RW)         | WB3 may hold a write of before                        | made; then the bus error |
 * | a write, not a MOVEM's         | WB2 the write, WB3 one behind it; the PC is behind both | each made, dropped (away) or, the first that is neither, the bus error |
 * | a MOVEM's (CM)                 | RTE begins the MOVEM again, its address from the frame | the page lent for that one instruction, traced |
 * | MOVE16's (WB2 TT = 1)          | nothing to be written; the PC is the MOVE16's         | the same |
 * | TAS, CAS, CAS2 (LK)            | the read of it faults, checked as a write              | the same |
 * | qemu                           | no write-back, the PC is the instruction's            | the same |
 * They are made in supervisor mode at the places where the task's map has them (ha): the same physical bytes, in the same caching mode (map.c page). A write
 * reported twice (addendum item 17, MC68040DE item 11) is made twice with the same data. */
u16 acc_last[30];                         /* the last access fault's frame, as the CPU made it (test/check.c shows it) */
static int access(struct frame *f)
{
	static const u8 so[3] = { 0x12, 0x10, 0x0E }, ao[3] = { 0x28, 0x20, 0x18 };
	u32 F = (u32)f, ssw = W(F + 12), fa = L(F + 0x14), i, k, st, a, x, n, drop = 0, line = 0, left = 0, made = 0;
	for (i = 0; i < 30; i++) acc_last[i] = W(F + i * 2);
	if (ssw & 0x0800) fa = (fa | 0xFFF) + 1;                /* MA: the second page of a misaligned access, FA its first byte */
	for (i = 0; i < 3; i++) {
		st = W(F + so[i]); a = L(F + ao[i]); x = L(F + ao[i] + 4);
		if (!(st & 0x80)) continue;
		if ((st & 0x18) == 8) { line = 1; if (i) W(F + so[i]) = 0; continue; }
		n = (st >> 5 & 3) == 1 ? 1 : (st >> 5 & 3) == 2 ? 2 : 4;
		if (!i) { k = ((n == 4 ? 0 : n == 2 ? 16 : 8) + (a & 3) * 8) & 31; if (k) x = x << k | x >> (32 - k); }     /* WB1's data stand as on the bus (UM table 8-5) */
		for (k = 0; k < n && (mine(a + k) || away(a + k)); k++) ;
		if (k < n) { if (!left) { left = i + 1; L(F + ao[i] + 4) = x; } continue; }
		for (k = 0; k < n; k++) if (!mine(a + k)) drop = 1; else if (!chip_put(a + k, x >> (n - 1 - k) * 8 & 0xFF)) B(ha(a + k)) = x >> (n - 1 - k) * 8;
		W(F + so[i]) = 0; if (a == fa) made = 1;
	}
	if ((ssw & 0x0300) == 0x0100) return 0;
	if (made && mine(fa) && !line && !left && !(ssw & 0x1200)) return 1;                        /* a register of the chips */
	if (!away(fa)) return 0;
	if (trap_n[6]++ < 4) mlog("a write to %x by %x is dropped (ssw %x, drop %d line %d)\n", fa, f->pc, ssw, drop, line);
	if (drop && !line && !(ssw & 0x1200)) {
		if (!left) return 1;
		i = left - 1; st = W(F + so[i]); a = L(F + ao[i]); x = L(F + ao[i] + 4);       /* a later write is the fault now */
		W(F + so[i]) = 0; W(F + 0x10) = st; L(F + 0x20) = a; L(F + 0x24) = x;
		L(F + 0x14) = a; W(F + 12) = (ssw & 0xE000) | 0x0400 | (st & 0x7F);
		return 0;
	}
	if (left || lent_wr > 8 || !map_lend(fa)) return 0;
	lent_wr++;
	return 1;
}
static struct { u32 hsp, usp, pc, *r; } jump[8]; static u32 jn;
static void gate_dead(void)
{
	last_traps();
	mlog("last: vector %d at %x word %x; stack %x at %x vector %x\n", trap_last[0], trap_last[1], trap_last[2], dead[0], dead[1], dead[2] >> 2);
	if (again_n > 200) mac_end(E_ERROR, trap_last[0] - 1);  /* the Mac's numbers: 1 a bus error, vector 2 */
	mac_stop(dead[3] ? "the Mac's stack has left its memory" : "a fault in a gate");
}
/* the log: the last A-line words with the places they stood at */
void last_traps(void)
{
	u32 i;
	mlog("A-lines:");
	for (i = 24; i--;) { u32 a = mp_ring[(mp_ri / 4 - i) & 255]; if (i % 8 == 7) mlog("\n  "); if (a) mlog(" %x@%x", W(ha(a)), a); }
	mlog("\n");
}
/* into gate_c on this program's stack, with the system's map; it goes on behind the word at f->pc */
static void gate(struct frame *f, u32 op)
{
	struct gate *g = (struct gate *)mp_hsp - 1;
	u32 i;
	for (i = 0; i < 16; i++) g->r[i] = R[i];
	g->sr = f->sr & 0xFF; g->op = op; g->pc = f->pc + 2;
	mp_hsp = (u32)g; SP = (u32)g - 8; L(SP) = (u32)mp_gend; L(SP + 4) = (u32)g;
	f->pc = (u32)gate_c; mp_host = 1; trap_n[1]++; map_load(&mp_sys);
}
void trap_c(u32 vec, struct frame *f)
{
	u32 op = 0, i;
	f->sr &= 0x3FFF;
	if (vec == 255) goto out;
	if (vec == 8) {
		i = privileged(f);
		if (i == 1) goto out;
		if (i) return;
	}
	if (vec == 10 && !mp_host && mp_polls > 3) {           /* low.S: a program that only asks for events: a gate that waits for the tick, then the word again */
		op = 0x7144; f->pc -= 2; gate(f, op); mp_polls = 0; trap_n[7]++;
		return;
	}
	if (vec == 10 && !mp_host && mp_ext && f->pc != (u32)mp_finfo && W(ha(f->pc)) == 0xA20C && !(MW(R[8] + 28) & 0x8000) && MW(R[8] + 28)) {      /* extensions.c */
		ext_back = f->pc + 2; f->pc = (u32)mp_finfo;
		goto out;
	}
	if (vec == 4) {
		op = W(ha(f->pc));
		if (op == 0x71FF) {                            /* the end of a gate */
			struct gate *g = (struct gate *)mp_hsp;
			for (i = 0; i < 16; i++) R[i] = g->r[i];
			f->sr = (f->sr & 0x3F00) | g->sr; f->pc = g->pc;
			if ((g->op & 0xF0) == 0x10 || (g->op & 0xF0) == 0x90 || gate_code) { gate_code = 0; cache_push(0); }     /* a disk's blocks may be code; the data cache alone has them (UM 4.5) */
			mp_hsp = (u32)(g + 1); mp_host = 0; map_load(&mp_mac);
			goto out;
		}
		if (op == 0x71FA && f->pc == (u32)mp_back) {   /* exec has switched away from a stack that is not the Mac's, and is back (low.S mp_sw) */
			SP = mp_gsp; f->pc = mp_gpc;
			if (chip_open || lent_wr) f->sr |= 0x8000;
			goto out;
		}
		if (op == 0x71FC && mp_host) {                 /* a gate calls the Mac's code: a0 its registers, a1 the routine */
			u32 *r = (u32 *)R[8];
			jump[jn].hsp = mp_hsp; jump[jn].usp = SP; jump[jn].pc = f->pc + 2; jump[jn++].r = r;
			mp_hsp = SP & ~15; f->pc = R[9];
			for (i = 0; i < 16; i++) R[i] = r[i];
			SP -= 4; ML(SP) = (u32)mp_jret; mp_host = 0; map_load(&mp_mac);
			goto out;
		}
		if (op == 0x71FB && jn) {                      /* and comes back */
			jn--;
			for (i = 0; i < 16; i++) jump[jn].r[i] = R[i];
			mp_hsp = jump[jn].hsp; SP = jump[jn].usp; f->pc = jump[jn].pc; mp_host = 1; map_load(&mp_sys);
			return;
		}
		if (op == 0x7105 && !mp_host) { f->pc = clock_set(); goto out; }      /* clock.c: no gate, for its cost */
		if ((op & 0xFF00) == 0x7100 && !mp_host) {     /* a gate: gate_c on this program's stack, with the system's map */
			gate(f, op);
			return;
		}
	}
	if (mp_host) {                                          /* a fault of this program's own */
		mlog("trap %d in a gate at %x\n", vec, f->pc); trap_last[5] = f->pc; f->pc = (u32)gate_dead; return;
	}
	if (vec == 9 && lent_wr) { lent_wr = 0; map_lend(0); goto out; }                 /* the instruction with the lent page is done */
	if (vec == 9 && chip_step()) goto out;                 /* clock.c: a register of the chips, its page open for one instruction */
	if (vec == 2 && (access(f) || chip_fault((u32)f))) {
		if (chip_open || lent_wr) f->sr |= 0x8000;      /* also behind a second fault of the instruction, or of one before it */
		goto out;
	}
	if (vec != 10) {
		if (!op && !(vec == 2 && (W((u32)f + 12) & 7) == 2)) op = W(ha(f->pc));         /* not where the fetch itself has faulted */
		if (trap_n[2]++ < 5) mlog("vector %d at %x, word %x, to %x; d0 %x a0 %x sp %x\n", vec, f->pc, op, L(mp_low + vec * 4), R[0], R[8], SP);
		trap_last[0] = vec; trap_last[1] = f->pc; trap_last[2] = op; trap_last[3] = f->fv; trap_last[4] = SP;
	}
	if (vec <= 4 || vec == 8) {                             /* the same fault with the same registers, on the same stack or below its own frames: it comes back for ever */
		if (again_pc != f->pc || SP > again_r[15]) again_n = 0;
		for (i = 0; i < 15 && again_r[i] == R[i]; i++) ;
		if (i < 15) again_n = 0;
		for (i = 0; i < 16; i++) again_r[i] = R[i];
		again_pc = f->pc;
		if (++again_n > 200) { stop(f); return; }
	}
	if (vec == 2) {
		if (berr_n == 0 && room(SP, 8)) {               /* the return addresses on its stack, by the word before each */
			last_traps();
			for (i = 0; i < 1000 && mine(SP + i + 3); i += 2) {
				u32 r = ML(SP + i), w;
				if (r & 1 || (!in_rom(r - 6) && r - 6 - ram_base >= ram_size - 6)) continue;
				w = MW(r - 2);
				if ((w & 0xFFC0) == 0x4E80 || (MW(r - 4) & 0xFFC0) == 0x4E80 || MW(r - 6) == 0x4EB9 || MW(r - 6) == 0x61FF || MW(r - 4) == 0x6100 || (w & 0xFF00) == 0x6100) mlog(" +%x: %x\n", i, r);
			}
		}
		if (berr_n++ < 2) mlog("fault at %x: pc %x ssw %x; d0 %x d1 %x a0 %x a1 %x a2 %x a4 %x sp %x\n", L((u32)f + 0x14), f->pc, W((u32)f + 12), R[0], R[1], R[8], R[9], R[10], R[12], SP);
	}
	if (mp_ext && !mp_host && (vec != 10 || W(ha(f->pc)) == 0xA9C9) && ext_error(vec)) {      /* extensions.c */
		mlog("an error in the Mac OS's start: vector %d at %x\n", vec, f->pc);
		if (vec == 10) vec = R[0] + 1;
		ext_dead = vec - 1; f->pc = (u32)mp_dead;
		goto out;
	}
	reflect(f, vec);
	return;
	/* not into what an access fault's frame holds back, a MOVEM begun or an exception due (UM 8.4.6.7): RTE goes on with that */
out:	if (mp_pend && !mp_host && !chip_open && !lent_wr && !(mp_srh & 7) && !(f->fv >> 12 == 7 && W((u32)f + 12) & 0xF000)) interrupt(f);
}
/* Put into the system for the Mac task's time:
 * - exec's Switch: it writes the task's registers below the user stack pointer, in supervisor mode, before tc_Switch is called. Where that pointer is not in the
 *   Mac's RAM (a program that uses it for something else, a stack in low memory, a program gone astray), low.S mp_sw gives it another for the switch.
 * - vectors 49 to 55: the system's 68040.library, or the FPU package of another, writes the result of an FMOVE to memory in supervisor mode (UM 9.6.2, 9.7): one that does
 *   not go to the Mac's RAM is left to the Mac's own package in its ROM (low.S mp_fpv).
 * Eight bytes of memory hold the way to mp_sw, for the case that another program has changed Switch after this one: they then stay */
static u32 sw_at, vec_at;
static u32 vecs(u32 on)
{
	u32 i;
	if (on) vec_at = vbr_get(0) + 196;
	for (i = 0; i < 7; i++) {
		if (on) { mp_fpo[i] = L(vec_at + i * 4); L(vec_at + i * 4) = (u32)mp_fpv; }
		else if (L(vec_at + i * 4) == (u32)mp_fpv) L(vec_at + i * 4) = mp_fpo[i];
	}
	cache_push(0);
	return 0;
}
void trap_open(void)
{
	if ((sw_at = AllocMem(8, 1))) {
		W(sw_at) = 0x4EF9; W(sw_at + 2) = (u32)mp_sw >> 16; W(sw_at + 4) = (u32)mp_sw;
		mp_swo = exec(-420, sw_at, 0, (u32)-54, (u32)SysBase);         /* SetFunction(SysBase, Switch, ...) */
	}
	super(vecs, 1);
}
void trap_close(void)
{
	u32 now;
	mlog("guard: %d of %d switches, stacks elsewhere %d; writes dropped %d\n", mp_gn, mp_nsw, mp_gs, trap_n[6]);
#ifdef HIST
	for (now = 0; now < 64 && hist[now].n; now++) mlog("hist %x: %d, last at %x\n", hist[now].op, hist[now].n, hist[now].pc);
#endif
	super(vecs, 0);
	if (!sw_at) return;
	now = exec(-420, mp_swo, 0, (u32)-54, (u32)SysBase);
	if (now == sw_at) { FreeMem(sw_at, 8); return; }
	exec(-420, now, 0, (u32)-54, (u32)SysBase);
	W(sw_at + 2) = mp_swo >> 16; W(sw_at + 4) = mp_swo; super(cache_push, 0);
}
