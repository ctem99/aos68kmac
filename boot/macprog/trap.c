/* The Mac task's traps. The Mac's ROM and programs take themselves to be in supervisor mode; the task runs in user mode, and what
 * the CPU does not let it do there is carried out here: the status register's upper byte (mp_srh), RTE from the frames that
 * low.S and this file push on the Mac's stack, the control registers, the cache instructions. Exceptions go to the Mac's own vectors.
 * Runs in supervisor mode: the system's page 0 is at 0 there, so addresses of the Mac's go through ha(). */
#include "macprog.h"
struct frame { u16 sr; u32 pc; u16 fv; } __attribute__((packed));
#define R mp_regs
#define SP mp_regs[15]
u32 trap_n[8];                            /* handled: privileged, gates, reflected, interrupts, RTE */
volatile u8 mp_go;
static u8 rom_wr;
u32 berr_n, trap_last[8], ctl[16], dead[4];
u32 ha(u32 a)
{
	if (a < LOW_SIZE) return a + mp_low;
	if (a - ROM_AT < ROM_SIZE) return a - ROM_AT + rom_copy;
	if (a - IO_AT < IO_SIZE) return ((a - IO_AT) & 0x1FFFF) + io_cells;
	return a;
}
/* nothing goes on a stack that has left the Mac's memory: this runs in supervisor mode, where the map does not protect AmigaOS */
static int push(u16 sr, u32 pc, u16 fv)
{
	u32 top = L(mp_low + 0x108);
	/* the System's start code puts its stack at three quarters of MemTop, in A1 and SP: right for RAM that begins at 0, below ours when that is small or lies high */
	if (SP == R[9] && SP == top - (top >> 2) && SP - ram_base >= ram_size) SP = R[9] = ram_base + ((ram_size - (ram_size >> 2)) & ~3u);
	if (SP - 64 >= LOW_SIZE && SP - 512 - ram_base >= ram_size - 512) { dead[0] = SP; dead[1] = pc; dead[2] = fv; dead[3]++; return 0; }
	SP -= 8;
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
static void interrupt(struct frame *f)
{
	u32 lv = irq_level();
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
	if (!mp_go || mp_host || (mp_srh & 7) || !lv || rom_wr || chip_open) return;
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
	if (op & 1) { ctl[i] = R[r]; if (c == 2) cache_push(0); } else R[r] = c == 0x801 ? 0 : ctl[i];
	return 1;
}
static u8 fbuf[128];
static int privileged(struct frame *f)
{
	u32 pc = f->pc, op = W(ha(pc)), m = op >> 3 & 7, r = op & 7, a, n;
	pc += 2;
	if ((op & 0xFFC0) == 0x40C0) {                         /* MOVE SR,ea */
		if (m == 0) R[r] = (R[r] & 0xFFFF0000) | macsr(f); else { a = ea(m, r, 2, &pc); W(ha(a)) = macsr(f); }
	} else if ((op & 0xFFC0) == 0x46C0) {                  /* MOVE ea,SR */
		if (m == 0) n = R[r]; else { a = ea(m, r, 2, &pc); n = W(ha(a)); }
		setsr(f, n);
	} else if (op == 0x007C || op == 0x027C || op == 0x0A7C) {
		n = W(ha(pc)); pc += 2; a = macsr(f);
		setsr(f, op == 0x007C ? a | n : op == 0x027C ? a & n : a ^ n);
	} else if (op == 0x4E73) {                             /* RTE */
		static const u8 len[16] = { 8, 8, 12, 12, 16, 8, 8, 60, 58, 20, 32, 92, 24, 8, 8, 8 };
		a = ha(SP); trap_n[4]++;
		setsr(f, W(a)); pc = (u32)W(a + 2) << 16 | W(a + 4); SP += len[W(a + 6) >> 12];
	} else if ((op & 0xFFFE) == 0x4E7A) {                  /* MOVEC */
		control(op, W(ha(pc))); pc += 2;
	} else if ((op & 0xFFF0) == 0x4E60) {                  /* MOVE USP: the Mac has no use of it */
		if (op & 8) R[8 + r] = ctl[15]; else ctl[15] = R[8 + r];
	} else if (op == 0x4E72) { setsr(f, W(ha(pc))); pc += 2;   /* STOP: goes on */
	} else if (op == 0x4E70 || (op & 0xFF00) == 0xF500) ;  /* RESET, PFLUSH, PTEST */
	else if ((op & 0xFF00) == 0xF400) cache_push(0);
	else if ((op & 0xFFC0) == 0xF300) {                    /* FSAVE */
		do_fsave(fbuf); n = fbuf[0] ? fbuf[1] + 4 : 4;
		a = m == 4 ? R[8 + r] -= n : ea(m, r, n, &pc);
		for (r = 0; r < n; r += 2) W(ha(a + r)) = W(fbuf + r);
	} else if ((op & 0xFFC0) == 0xF340) {                  /* FRESTORE */
		a = m == 3 ? R[8 + r] : ea(m, r, 4, &pc);
		n = B(ha(a)) ? B(ha(a + 1)) + 4 : 4;
		for (u32 k = 0; k < n; k += 2) W(fbuf + k) = W(ha(a + k));
		if (m == 3) R[8 + r] += n;
		do_frest(fbuf);
	} else return 0;
	f->pc = pc; trap_n[0]++;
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
	u32 op = 0;
	f->sr &= 0x3FFF;
	if (vec == 255 || (vec == 8 && privileged(f))) goto out;
	if (vec == 10 && !mp_host && mp_polls > 3) {           /* low.S: a program that only asks for events: a gate that waits for the tick, then the word again */
		op = 0x7144; f->pc -= 2; gate(f, op); mp_polls = 0; trap_n[7]++;
		return;
	}
	if (vec == 4) {
		op = W(ha(f->pc));
		if (op == 0x71FF) {                            /* the end of a gate */
			struct gate *g = (struct gate *)mp_hsp;
			u32 i;
			for (i = 0; i < 16; i++) R[i] = g->r[i];
			f->sr = (f->sr & 0x3F00) | g->sr; f->pc = g->pc;
			mp_hsp = (u32)(g + 1); mp_host = 0; map_load(&mp_mac);
			goto out;
		}
		if (op == 0x71FC && mp_host) {                 /* a gate calls the Mac's code: a0 its registers, a1 the routine */
			u32 *r = (u32 *)R[8], i;
			jump[jn].hsp = mp_hsp; jump[jn].usp = SP; jump[jn].pc = f->pc + 2; jump[jn++].r = r;
			mp_hsp = SP & ~15; f->pc = R[9];
			for (i = 0; i < 16; i++) R[i] = r[i];
			SP -= 4; ML(SP) = (u32)mp_jret; mp_host = 0; map_load(&mp_mac);
			goto out;
		}
		if (op == 0x71FB && jn) {                      /* and comes back */
			u32 i;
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
	if ((vec == 2 && chip_fault((u32)f)) || (vec == 9 && chip_step())) {       /* clock.c: VIA1's timer and interrupts */
		if (vec == 9) f->sr &= 0x3FFF;
		goto out;
	}
	if (vec != 10 && trap_n[2]++ < 5) mlog("vector %d at %x, word %x, to %x; d0 %x a0 %x sp %x\n", vec, f->pc, W(ha(f->pc)), ML(vec * 4), R[0], R[8], SP);
	if (vec != 10) { trap_last[0] = vec; trap_last[1] = f->pc; trap_last[2] = op ? op : W(ha(f->pc)); trap_last[3] = f->fv; trap_last[4] = SP; }
	if (vec == 9 && rom_wr) { rom_wr = 0; rom_lend(0, 0); f->sr &= 0x3FFF; goto out; }     /* the instruction that wrote to the ROM is done */
	if (vec == 2 && !(W((u32)f + 12) & 0x0100) && L((u32)f + 0x14) - ROM_AT < ROM_SIZE) {
		/* a write to the ROM: a 68040 has gone on and holds it as a write-back (WB1S-WB3S at 12, 10, E; UM 8.4.6), which is not made;
		 * an emulator that begins the instruction again gets a spare page for it, traced */
		static const u8 so[3] = { 0x12, 0x10, 0x0E }, ao[3] = { 0x30, 0x24, 0x18 };
		u32 i, n = 0;
		for (i = 0; i < 3; i++) if (W((u32)f + so[i]) & 0x80 && L((u32)f + ao[i]) - ROM_AT < ROM_SIZE) { W((u32)f + so[i]) &= ~0x80; n++; }
		trap_n[6]++;
		if (!n) { rom_wr = 1; rom_lend(L((u32)f + 0x14), 1); f->sr |= 0x8000; }
		return;
	}
	if (vec <= 4 || vec == 8) {                             /* the same fault with the same registers, on the same stack or below its own frames: it comes back for ever */
		u32 i;
		if (again_pc != f->pc || SP > again_r[15]) again_n = 0;
		for (i = 0; i < 15 && again_r[i] == R[i]; i++) ;
		if (i < 15) again_n = 0;
		for (i = 0; i < 16; i++) again_r[i] = R[i];
		again_pc = f->pc;
		if (++again_n > 200) { stop(f); return; }
	}
	if (vec == 2) {                                         /* an access fault: the whole frame of the 68040 for the Mac's handler */
		u32 i, a = L((u32)f + 0x14);
		if (berr_n == 0) {                              /* the return addresses on its stack, by the word before each */
			last_traps();
			for (i = 0; i < 1000; i += 2) {
				u32 r = ML(SP + i), w;
				if (r & 1 || (r - ROM_AT >= ROM_SIZE && r - ram_base >= ram_size)) continue;
				w = MW(r - 2);
				if ((w & 0xFFC0) == 0x4E80 || (MW(r - 4) & 0xFFC0) == 0x4E80 || MW(r - 6) == 0x4EB9 || MW(r - 6) == 0x61FF || MW(r - 4) == 0x6100 || (w & 0xFF00) == 0x6100) mlog(" +%x: %x\n", i, r);
			}
		}
		if (berr_n++ < 2) mlog("fault at %x: pc %x ssw %x; d0 %x d1 %x a0 %x a1 %x a2 %x a4 %x sp %x: %x %x %x\n", a, f->pc, W((u32)f + 12), R[0], R[1], R[8], R[9], R[10], R[12], SP, ML(SP), ML(SP + 4), ML(SP + 8));
		SP -= 52;
		if (!push(macsr(f), f->pc, 0x7008)) { stop(f); return; }
		for (i = 8; i < 60; i += 2) W(ha(SP + i)) = W((u32)f + i);
		W((u32)f + 14) = W((u32)f + 16) = W((u32)f + 18) = 0;   /* its write-backs are not made by this task's RTE */
		f->pc = L(mp_low + 8);
		return;
	}
	if (!push(macsr(f), f->pc, vec * 4)) { stop(f); return; }
	f->pc = L(mp_low + vec * 4);
	return;
out:	if (mp_pend && !mp_host && !chip_open && !(mp_srh & 7)) interrupt(f);
}
