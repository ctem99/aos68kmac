/* The Mac task's traps. The Mac's ROM and programs take themselves to be in supervisor mode; the task runs in user mode, and what
 * the CPU does not let it do there is carried out here: the status register's upper byte (mr_srh), RTE from the frames that
 * low.S and this file push on the Mac's stack, the control registers, the cache instructions. Exceptions go to the Mac's own vectors.
 * Runs in supervisor mode: the system's page 0 is at 0 there, so addresses of the Mac's go through ha(). */
#include "macrun.h"
struct frame { u16 sr; u32 pc; u16 fv; } __attribute__((packed));
#define R mr_regs
#define SP mr_regs[15]
u32 trap_n[8];                            /* handled: privileged, gates, reflected, interrupts, RTE */
u32 trap_last[8], ctl[16];
static u32 ha(u32 a)
{
	if (a < LOW_SIZE) return a + mr_low;
	if (a - ROM_AT < ROM_SIZE) return a - ROM_AT + rom_copy;
	if (a - IO_AT < IO_SIZE) return ((a - IO_AT) & 0x1FFFF) + io_cells;
	return a;
}
static void push(u16 sr, u32 pc, u16 fv)
{
	SP -= 8;
	W(ha(SP)) = sr; W(ha(SP + 2)) = pc >> 16; W(ha(SP + 4)) = pc; W(ha(SP + 6)) = fv;
}
static u16 macsr(struct frame *f) { return (f->sr & 0xFF) | mr_srh << 8; }
static void setsr(struct frame *f, u16 sr) { f->sr = (f->sr & 0x3F00) | (sr & 0xFF); mr_srh = (sr >> 8 & 0x27) | 0x20; }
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
static void interrupt(struct frame *f)
{
	mr_pend = 0; trap_n[3]++;
	B(io_cells + 0x1A00) = 2; B(io_cells + 0x1C00) = 0x82;   /* VIA1: the vertical blank's bit (CA1) flagged and enabled */
	push(macsr(f), f->pc, 0x64);
	mr_srh = 0x21; f->pc = L(mr_low + 0x64);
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
void trap_c(u32 vec, struct frame *f)
{
	u32 op = 0;
	f->sr &= 0x3FFF;
	if (vec == 8 && privileged(f)) goto out;
	if (vec == 4) {
		op = W(ha(f->pc));
		if (op == 0x71FF) {                            /* the end of a gate: the registers, the flags and the place behind the word */
			u32 a = SP, i;
			for (i = 0; i < 15; i++) R[i] = L(a + i * 4);
			f->sr = (f->sr & 0x3F00) | (W(ha(a + 60)) & 0xFF);
			f->pc = L(ha(a + 64)); SP = a + 68; mr_host = 0;
			goto out;
		}
		if (op == 0x71FE) { f->pc += 2; interrupt(f); return; }
		if ((op & 0xFF00) == 0x7100) {
			SP -= 8;
			W(ha(SP)) = f->sr & 0xFF; W(ha(SP + 2)) = op;
			L(ha(SP + 4)) = f->pc + 2;
			f->pc = (u32)mr_gate; mr_host = 1; trap_n[1]++;
			return;
		}
	}
	trap_n[2]++;
	if (vec != 10) { trap_last[0] = vec; trap_last[1] = f->pc; trap_last[2] = op ? op : W(ha(f->pc)); trap_last[3] = f->fv; trap_last[4] = SP; }
	push(macsr(f), f->pc, vec * 4);
	f->pc = L(mr_low + vec * 4);
	return;
out:	if (mr_pend && !mr_host && !(mr_srh & 7)) interrupt(f);
}
