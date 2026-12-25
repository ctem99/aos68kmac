/* Private vector table (68040 VBR) of the cartridge.
 *
 * The Mac's interrupts reach the CPU through the same autovectors as the Amiga levels (GLUE A/UX
 * mapping: VIA1 level 6, sound chip 5, SONIC 3, SCC 4, VIA2 2), and an access fault and a trace
 * carry the custom-chip and CIA write trap (chip.c). A program that takes the machine over writes
 * its own handlers into the vectors ($6C for its vertical blank, $78 for CIA-B, ...); a handler of
 * its own at $78 took the VIA1 tick, never acknowledged it, and the machine hung (Laser Squad).
 * So the CPU runs on a table of its own, vbr_tab, and programs see "the Amiga table":
 *  - vbr_amiga: the Amiga table, address 0 (what VBR is on a 68000), or the table a program moved
 *    VBR to (adopted, below). Programs write their vectors there.
 *  - vbr_tab: the CPU's table. Slots of the cartridge (vecs.c install_diag, chip.c mmu_enable,
 *    vecs_init): access fault (2) and trace (9) for the write trap, Line-A (10) for the Line-A sites
 *    (cart.S aline_hook, below), the diagnostics hook on the
 *    error vectors (3-8, 10 through aline_hook, 11, 14, 24; it reports an exception only when the Amiga table still
 *    holds exec's handler for it, then goes on to that slot), the Mac interrupt levels (4, the
 *    SCC; 5; 6; and, on the real Mac, 1-3). Every other slot is a stub that jumps to the same slot of the Amiga
 *    table, with the exception frame as the CPU made it.
 *  - Amiga interrupt level n (vecs_service, cart.S l6_handler): while the Amiga table holds at
 *    $60 + 4n the handler it had at start (exec's) and the ROM is Kickstart, the interrupt goes into
 *    exec's IntVects as exec's handler would take it; when a program put its own handler there (or the
 *    ROM is AROS's, whose level handlers clear INTREQ: vecs.c disp_set), that handler is
 *    entered as the CPU would enter it: the exception frame with vector offset $60 + 4n, the SR of
 *    the interrupted code stacked, the IPL of the level.
 *  - Writes into vbr_tab (a program that reads VBR with MOVEC and writes $6C(VBR)): the page is
 *    write protected (chip.c), and every long written goes into the same slot of the Amiga table;
 *    vbr_tab keeps its value. A value written back that is the cartridge's own for that slot (a
 *    program restoring what it read) puts back the handler the Amiga table had at start; one that is
 *    the cartridge's and a difference is the program's own handler and that difference (vbr_own).
 *  - A program that moves VBR to a table of its own (MOVEC to VBR; 68040.library does it with a
 *    copy of the table it found): the next VIA1 tick (vecs_service1) adopts that table as the Amiga
 *    table and sets VBR back to vbr_tab; slots of the new table that hold the cartridge's values
 *    get the previous Amiga table's handlers. The tick needs the program's table to send level 6
 *    to the cartridge (a copy does); a new table with a handler of its own at $78 is not caught
 *    (MOVEC cannot be trapped).
 *  - The slot holds the cartridge's value while a program's handler is in the Amiga table, so putting back what was
 *    read there changes no cell. chip.c vbr_took knows it by the words that the access wrote, and takes it for a
 *    handler put back only in a slot that got a program's value through vbr_tab before: a program that saves the
 *    whole table and writes it back leaves a handler that another one wrote into the Amiga table itself.
 * Hooks for programs that manage vectors themselves (vecs.h): vbr_amiga (the Amiga table),
 * vbr_adopt(table), vbr_ours(slot, value), vbr_get/vbr_put (slot n of the Amiga table).
 *
 * VBR 0 (a program running on the table at address 0 itself: WHDLoad with NoVBRMove sets VBR to 0
 * for the installed program, and checks at every resload call that it stays 0, so it cannot be moved
 * back): the CPU then takes every exception through page 0. The slots the cartridge needs there
 * (access fault 2, trace 9, Line-A 10, the Mac interrupt levels) are guarded (vbr_guard_low): page 0 is write
 * protected while VBR is 0 (chip.c custom_rmode), those cells keep the cartridge's handlers, and a long a program writes into one
 * of them goes into vbr_low, the Amiga view of the slot, for the state it was written in ([0] VBR on
 * vbr_tab, [1] VBR at 0). A write of the cartridge's own value changes nothing: WHDLoad swaps the low
 * chip memory between the operating system and the installed program (both directions, after
 * loading VBR), and writes back what it read, which in guarded cells is the cartridge's handler;
 * each state keeps its own handlers that way. A value that is the cartridge's handler and a difference is the program's
 * own handler and that difference (vbr_own). Other cells of page 0 take writes as they come. A tick
 * that finds VBR at 0 leaves it there (vecs_service1).
 * Cost in normal use: none. Kickstart 40.063 puts the chip RAM MemHeader at $1000 and ExecBase into
 * the $C00000 memory, so page 0 holds the vectors only; the test suite's runs (Workbench, MultiView,
 * serial transfer, HWProbe) take one fault there, exec's clear of $0 at boot. */
#include "vecs.h"
#include "diag.h"
extern struct dx_tab dx_tab;

/* vbr_tab: a page placed by cart/link.ld (outside .bss), write protected as a whole, filled by vbr_init at each
 * cold start: the 256 slots (bytes 0-1023), the Line-A site set (AL_SET, 2 KB, below) and vbr_exec_tab (VBR_EXEC,
 * the last 1 KB), so that nothing but the cartridge, through vbr_w, writes them */
volatile u32 *vbr_w = vbr_tab;          /* writable view: vbr_tab, or its alias once the MMU is on (chip.c) */
volatile u32 *vbr_amiga = 0;            /* the Amiga table */
volatile u32 rec_tab;                   /* program records (diag.h D_RECORDS, struct rc_tab): C:LoadRecords sets it */
u32 vbr_init_tab[256];                  /* the Amiga table's handlers at start, then at adoption */
u32 vbr_fault_c;
u32 istack[IST_SIZE / 4] __attribute__((aligned(16)));   /* the handlers' own stack (cart.S ISTACK) */
extern u8 vbr_stubs[];                  /* cart.S: 10 bytes per slot */

static u32 stub(int n) { return (u32)vbr_stubs + 10 * (u32)n; }
extern void exc_hook(void), exc_hook2(void);
u32 vbr_chain[32];                      /* the handler that a program which saved exc_hook from slot n means by it */
int vbr_ours(int n, u32 v) { return v == stub(n) || v == vbr_w[n] || (v == (u32)exc_hook && n < 32 && vbr_chain[n]); }
/* A program has read slot n of vbr_tab and put a handler of its own before what it found (68040.library: a Line-F word that it does
 * not emulate goes to the handler it saved). The CPU enters exc_hook2 from now on, so that an entry at exc_hook is that
 * program's call, and goes to the handler the Amiga table had then; the program's own again would be a loop without end. One such
 * program a slot: a second one would save exc_hook2 */
static void chained(int n)
{
	if (n < 32 && vbr_w[n] == (u32)exc_hook) { vbr_chain[n] = vbr_get(n); vbr_w[n] = (u32)exc_hook2; }
}

u8 vbr_guard[256];                      /* guarded slot of page 0: its index in vbr_low + 1 (cart.S vbr_common) */
u32 vbr_low[2][16];                     /* Amiga view of the guarded slots: [0] VBR on vbr_tab, [1] VBR 0 */
volatile u32 *vbr_low_w;                /* writable alias of page 0 once it is guarded (chip.c) */
static u8 low_slot[16], low_n;
static int vbr_at0(void) { u32 v; __asm__ volatile("movec %%vbr, %0" : "=d"(v)); return v == 0; }

/* The handler a program means by the value v it left in slot n, where its own is h. A vector is plain memory (UM 8.1)
 * that a program may also change in place (a replayer adds 48 to its level 6 vector: Naughty Ones), and what it read
 * there may have been the cartridge's handler. So a value in the cartridge's range is that handler and a difference,
 * and the program's own is h and the same difference; the handler itself is h. A stub is a vector copied from its
 * slot, and so is another slot's handler while h is still the ROM's: the handlers lie as close to each other as a
 * program's own, so where h is the program's the value is a difference. */
extern u8 cart_end[];                   /* cart/link.ld */
__attribute__((noinline)) static u32 vbr_own(int n, u32 v, u32 h)
{
	u32 s = v - (u32)vbr_stubs;
	int m;
	if (v < 0x00F00000 || v >= (u32)cart_end) return v;
	if (vbr_ours(n, v)) return h;
	if (s < 2560 && !(s % 10)) return v;
	if (h >= 0x00F00000) for (m = 0; m < 32; m++) if (v == vbr_w[m]) return stub(m);
	return h + v - vbr_w[n];
}
/* slot n of the Amiga table */
/* page 0 is write protected only on VBR 0 (chip.c custom_rmode) and before a program writes there; else a guarded cell
 * takes a program's write itself, and reads as vbr_low[0] while it holds the cartridge's handler; with a difference
 * added to that it gets the program's value */
u32 vbr_get(int n)
{
	int i = vbr_guard[n] - 1, s;
	u32 c, v, h;
	if (vbr_amiga || i < 0) return vbr_amiga[n];
	s = vbr_at0();
	h = vbr_low[s][i];
	if (s || !vbr_low_w) return h;
	c = vbr_low_w[n];
	v = vbr_own(n, c, h);
	if (v != c && v != h) vbr_low_w[n] = v;
	return v;
}
/* a guarded cell that holds the cartridge's handler keeps it: page 0 may be the CPU's table again without a tick */
void vbr_put(int n, u32 v)
{
	int i = vbr_guard[n] - 1, s = vbr_at0();
	if (!vbr_amiga && i >= 0 && (s || !vbr_low_w || vbr_ours(n, vbr_low_w[n]))) {
		if (!s) vbr_low[0][i] = v;
		vbr_low[1][i] = v;
	} else (vbr_amiga || !vbr_low_w ? vbr_amiga : vbr_low_w)[n] = v;
}

/* Guard the cartridge's slots of page 0 (after they are set in vbr_tab and the MMU is on): their
 * cells get the cartridge's handlers, the values they held (exec's) become the Amiga view of both
 * states. alias = writable view of page 0. */
void vbr_guard_low(volatile u32 *alias)
{
	static const u8 own[] = { 2, 9, 10, 25, 26, 27, 28, 29, 30 };
	u32 i;
	for (i = 0; i < sizeof own; i++) {
		int n = own[i];
		if (vbr_w[n] == stub(n)) continue;
		vbr_low[0][low_n] = vbr_low[1][low_n] = alias[n];
		low_slot[low_n++] = (u8)n;
		vbr_guard[n] = (u8)low_n;
		alias[n] = vbr_w[n];
	}
	vbr_low_w = alias;
}

/* The guarded cells of page 0 get the cartridge's handlers, what programs left in them becomes the Amiga view: of both
 * states for a write with VBR on vbr_tab (s 0: page 0 holds it when the program loads VBR with 0), else of VBR 0 alone.
 * s 0: also when page 0 is write protected again (chip.c custom_rmode) */
void vbr_low_enter(int s)
{
	int i;
	for (i = 0; i < low_n; i++) {
		int n = low_slot[i];
		u32 v = vbr_low_w[n];
		if (vbr_ours(n, v)) continue;            /* WHDLoad's swap writes back what it read */
		v = vbr_own(n, v, vbr_low[s][i]);
		if (!s) vbr_low[0][i] = v;
		vbr_low[1][i] = v;
		vbr_low_w[n] = vbr_w[n];
	}
}
/* A program starts (rec_cmd_start, rec_task_start): page 0 that the one before had written is write protected again, so
 * that its first write there is seen; what that one left for VBR 0 is no handler of this one */
extern int rmode;                                /* chip.c: a program runs on VBR 0 */
COLD static void low_start(void)
{
	int i;
	if (rmode) return;
	low_shut();
	for (i = 0; i < low_n; i++) vbr_low[1][i] = vbr_low[0][i];
}
/* The program's values of the guarded cells of page 0, from state s of vbr_low, where they hold the cartridge's */
static void low_own(int s)
{
	int i;
	for (i = 0; i < low_n; i++)
		if (vbr_ours(low_slot[i], vbr_low_w[low_slot[i]])) vbr_low_w[low_slot[i]] = vbr_low[s][i];
}
/* Around a write into the protected page 0 (chip.c): before it the guarded cells get the program's values, so that a
 * word or a sum written there meets them; after it (1) vbr_low_enter. Returns 1 when VBR is 0. */
int vbr_low_fix(int after)
{
	int s = vbr_at0();
	if (after) vbr_low_enter(s);
	else low_own(s);
	return s;
}

/* A program that takes the machine over may set VBR 0 (WHDLoad with NoVBRMove does for the installed program, and reads
 * it back at every resload call). On VBR 0 the CPU takes every exception through page 0, so the cartridge's slots there
 * must be guarded by write protection, and an exception frame stacked into page 0 (a supervisor stack at $400: boot
 * blocks, WHDLoad's Kickstart emulation) then faults while it is stacked and halts the CPU. So VBR 0 is virtual, whoever
 * sets it: at a program's first write into page 0, or when the cartridge finds VBR 0 (the tick, or a write there on
 * VBR 0), the MOVEC to and from VBR around that code (+-96 KB: $4E7A/$4E7B with control register $801)
 * become MOVEC with control register $FFF, which a 68040 rejects as an illegal instruction (M68040 UM
 * MOVEC: unimplemented control registers); cart.S movec_hook carries them out on vbr_virt (vbr_movec).
 * The CPU stays on vbr_tab, the program sees VBR 0 and page 0 as its vector table (vbr_amiga 0, the
 * cells writable, chip.c low_open), the custom page traps reads as for VBR 0 (chip.c custom_rmode). A
 * MOVEC of another value to VBR ends it: the Amiga table the system had (vbr_os) again. */
u8 vbr_virt0;                           /* a program runs on the virtual VBR 0 */
static char kept_k[RC_KEY];             /* WHDLoad's Slave as whd_kept found it, for kept_a's run */
static u32 kept_a;
volatile u32 *vbr_os;                   /* the Amiga table before VBR 0 */
u32 vbr_movec_c, vbr_patched_c;
#define MOVEC_VIRT 0x0FFF
int vecs_ram_addr(u32 a);
/* the running task is WHDLoad: its name or, for a CLI process, its command name ends in "WHDLoad"
 * (exec/tasks.i ln_Name 10, dos/dosextens.h pr_CLI 172, cli_CommandName 16) */
static int ends_whd(const volatile u8 *s, u32 n)
{
	static const char w[] = "whdload";
	u32 i;
	if (n < 7) return 0;
	for (i = 0; i < 7; i++) if ((s[n - 7 + i] | 0x20) != w[i]) return 0;
	return 1;
}
/* exec's running task (ExecBase ThisTask, exec/execbase.i $114), 0 when ExecBase or the task lies outside RAM */
static u32 this_task(void)
{
	u32 eb = *(volatile u32 *)4, t;
	if (!vecs_ram_addr(eb)) return 0;
	t = *(volatile u32 *)(eb + 0x114);
	return vecs_ram_addr(t) ? t : 0;
}
static int task_whd(u32 t)
{
	u32 s, n, cli;
	if (!t) return 0;
	s = *(volatile u32 *)(t + 10);
	if (vecs_ram_addr(s)) { for (n = 0; n < 64 && *(volatile u8 *)(s + n); n++) ; if (ends_whd((volatile u8 *)s, n)) return 1; }
	if (*(volatile u8 *)(t + 8) != 13) return 0;
	cli = *(volatile u32 *)(t + 172) << 2;
	if (!cli || !vecs_ram_addr(cli)) return 0;
	s = *(volatile u32 *)(cli + 16) << 2;
	return s && vecs_ram_addr(s) && ends_whd((volatile u8 *)(s + 1), *(volatile u8 *)s);
}
static int is_whdload(void) { return task_whd(this_task()); }
/* WHDLoad's own handler of the Amiga interrupt levels, 0: not found. With its vector table moved WHDLoad enters every
 * level there: a key waiting in CIA-A is compared with its QuitKey, DebugKey and RestartKey, then the program's handler is
 * entered from the vector at the frame's vector offset. With NoVBRMove it is in memory unused, and a Slave without key
 * code of its own (Sensible World of Soccer 1.7) could not be quit; disp_set (vecs.c) enters it while a key waits. Found
 * by its start (WHDLoad 20.1, $9F1210 under that game): subq.l #8,sp; move sr,(sp); ori #$700,sr; movem.l d0/a0-a1,-(sp);
 * movea.l d16(pc),a0 (the entries of single levels test their INTREQ bit there). */
u32 whd_keys;
int vbr_whd_patch(u32 anchor)
{
	u32 a, lo, hi, ok = 0;
	int n = 0, whd;
	if (anchor < 0x1000 || anchor >= 0x00F00000 || !vecs_prog_ram(anchor)) return 0;
	lo = (anchor > 0x19000 ? anchor - 0x18000 : 0x1000) & ~1u;
	hi = anchor + 0x18000 < 0x00F00000 ? anchor + 0x18000 : 0x00F00000;
	whd_keys = 0;
	whd = is_whdload();                              /* its quit key alone */
	for (a = lo; a + 4 <= hi; a += 2) {
		u16 w;
		/* a page of a program's RAM: the block's read-only view (memmap.h MMX_VIEW, 1 MB above the
		 * start of fast RAM) holds the cartridge's own MOVEC to VBR, and a write there faults
		 * (WHDLoad loaded at the top of the fast RAM below it, Alien Breed 3D) */
		if (a == lo || !(a & 0xFFF)) ok = vecs_prog_ram(a) && vecs_prog_ram(a | 0xFFF);
		if (!ok) continue;
		w = *(volatile u16 *)a;
		if (whd && *(volatile u32 *)a == 0x007C0700 && *(volatile u32 *)(a + 6) == 0x80C0207A) whd_keys = a - 4;
		if ((w & 0xFFFE) == 0x4E7A && (*(volatile u16 *)(a + 2) & 0x0FFF) == 0x0801) {
			*(volatile u16 *)(a + 2) |= MOVEC_VIRT;
			n++;
		}
	}
	if (n) __asm__ volatile("nop\n\tcpusha %%bc\n\tnop" ::: "memory");
	vbr_patched_c += (u32)n;
	return n;
}
/* The vectors no 68040 takes on a Mac or an Amiga (16-23 reserved, 64-255 for devices that give their own number) and
 * those of exceptions a program has to enable first (48-63: FPU) are zero in a program's page 0, as when WHDLoad moves
 * the VBR and clears the memory (flag WHDLF_ClearMem, WHDLoad's autodoc): with NoVBRMove it puts its own handler's
 * address into all of them, and a program that keeps its variables there finds them set. Brian the Lion's loader takes
 * $40-$4C for the addresses of disks held in memory; its boot block clears them, its Slave does not. WHDLoad copies
 * the program's low memory into place after the MOVEC, so the tick looks (vecs_service1) until that handler (res_a: near
 * WHDLoad's MOVEC) stands in the first and last of them; once for each WHDLoad run. */
u32 vbr_res_a;
void vbr_res_clear(void)
{
	u32 h = vbr_low_w[16], i;
	if (h != vbr_low_w[23] || h != vbr_low_w[255] || h - vbr_res_a + 0x18000 >= 0x30000) return;
	vbr_res_a = 0;
	for (i = 16; i < 256; i++) if (i < 24 || i >= 48) vbr_low_w[i] = 0;
}
COLD static void virt_on(u32 anchor)
{
	if (vbr_amiga) vbr_os = vbr_amiga;
	vbr_amiga = 0;
	vbr_virt0 = 1;
	low_open();
	custom_rmode(1);
	rec_take(1, anchor);
	sav_base();                                      /* the save states' baseline (sav.c) */
}
COLD static void virt_off(u32 pc) { vbr_virt0 = 0; vbr_amiga = vbr_os; custom_rmode(0); rec_take(0, pc); sav_end(); }
/* on: a program at pc that took the machine over with its vectors in page 0 while the Amiga table is elsewhere (68040.library's),
 * seen by cd32/akiko.c: the virtual VBR 0 as under WHDLoad (the CD32's own VBR is 0), when its $6C is no longer in the
 * ROM; else the end, the system's handlers in the guarded cells' views again. 1: done */
COLD int vbr_virtual(int on, u32 pc)
{
	int i;
	if (on) {
		if (!vbr_low_w || vbr_own(27, vbr_low_w[27], vbr_low[0][vbr_guard[27] - 1]) >= 0x00E00000) return 0;
		low_own(0);
		virt_on(pc);
	} else {
		virt_off(pc);
		for (i = 0; i < low_n; i++) vbr_low[0][i] = vbr_init_tab[low_slot[i]];
	}
	return 1;
}
/* VBR is 0 (a MOVEC not patched yet); anchor: an address in the code that set it. 1 when the
 * program now runs on the virtual VBR 0, with VBR on vbr_tab; 0, no MOVEC found near it (code that is unpacked later):
 * the real VBR 0 until the program ends it. */
int vbr_whd_enter(u32 anchor)
{
	int n;
	if (!vbr_low_w || (rec_on && !vbr_virt0)) return 0;  /* looked for once in a takeover: two times 192 KB */
	n = vbr_whd_patch(anchor);
	if (!n) n = vbr_whd_patch(*(volatile u32 *)0x10);   /* its illegal-instruction handler (vector 4) */
	if (!n && !vbr_virt0) { rec_take(1, anchor); return 0; }   /* the real VBR 0 */
	vbr_res_a = is_whdload() ? anchor : 0;
	kept_a = 0;                                      /* a new WHDLoad run: its Slave not known yet (whd_kept) */
	low_own(1);
	__asm__ volatile("movec %0, %%vbr" :: "d"((u32)vbr_tab));
	virt_on(anchor);
	puts_("[vecs] VBR 0 virtual: "); dec_((u32)n); puts_(" MOVEC to/from VBR rerouted near $"); hex(anchor, 8); puts_("\n");
	return 1;
}
/* cart.S movec_hook: regs = d0-d7/a0-a6 of the program, the exception frame (format 0) behind them */
void vbr_movec(u32 *regs)
{
	u32 frame = (u32)regs + 60, pc = *(volatile u32 *)(frame + 2), v;
	u16 op = *(volatile u16 *)pc;
	int rn = *(volatile u16 *)(pc + 2) >> 12;
	vbr_movec_c++;
	if (op == 0x4E7A) {                              /* MOVEC VBR,Rn */
		__asm__ volatile("movec %%vbr, %0" : "=d"(v));
		if (rn < 15) regs[rn] = vbr_virt0 ? 0 : v;
	} else {                                         /* MOVEC Rn,VBR */
		v = rn < 15 ? regs[rn] : frame + 8;
		if (!v) { if (!vbr_virt0) virt_on(pc); }
		else {
			if (vbr_virt0) virt_off(pc);
			if (v != (u32)vbr_tab) __asm__ volatile("movec %0, %%vbr" :: "d"(v));   /* adopted by the next tick */
		}
	}
	*(volatile u32 *)(frame + 2) = pc + 4;
}

/* Program records at the takeover (docs/bootmenu.md "Program records"; diag.h struct rc_tab). The takeover: a program
 * starts running on VBR 0, the virtual one (virt_on: WHDLoad) or the real one (the tick finds VBR 0: vecs.c on0); its
 * return: VBR set back from 0 (vbr_movec; the tick). At the takeover the running task's key is found (rec_key) and
 * the record with that key in the table at rec_tab (C:LoadRecords) is applied: each setting's cell (its entry of the
 * diagnostic table, diag.h) written with the size of the entry, the value it had kept in rec_old; at the return the
 * kept values go back, the last set first. A ColdReboot builds every cell again from the first start's .data and the
 * boot settings (vecs.c cart_state, vecs_init), so the boot's values hold after it with no step here. The table is
 * read at the takeover only: nothing here points into it afterwards (a second LoadRecords frees it). */
static struct { u32 addr, old; u16 id; u8 size; } rec_old[RC_SETS];
static u8 rec_n;
u8 rec_on;                              /* a takeover is going on (vecs.c checks it at every tick) */
static u8 fold(u8 c) { return (c >= 'a' && c <= 'z') || (c >= 0xE0 && c <= 0xFE && c != 0xF7) ? (u8)(c - 32) : c; }
/* name [s, s + n) without its path (up to the last ':' or '/') and without double quotes into k: 0 when it is empty
 * or longer than a key can be (diag.h RC_KEY) */
static COLD u32 put_key(char *k, const volatile u8 *s, u32 n)
{
	u32 i, b = 0, m = 0;
	for (i = 0; i < n; i++) if (s[i] == ':' || s[i] == '/') b = i + 1;
	for (i = b; i < n; i++) {
		if (s[i] == '"') continue;
		if (m == RC_KEY - 1) return 0;
		k[m++] = (char)s[i];
	}
	k[m] = 0;
	return m;
}
/* WHDLoad's Slave from its command line (pr_Arguments, dos/dosextens.h $CC: the line after the command name, ending
 * in a line feed; dos RunCommand sets it, v40_src/kickstart/dos/doslib.asm 2649-2652): the value of the keyword
 * SLAVE (SLAVE=x or SLAVE x), else the first argument ending in ".slave", else the first argument (the Slave's place
 * in WHDLoad's usage: "WHDLoad SuperGame.Slave Preload", WHDLoad docs/en/opt.html) */
#define ARGS_MAX 256
static int is_w(const volatile u8 *a, const char *w)      /* a starts with w (lower case), case aside */
{
	while (*w) if ((*a++ | 0x20) != (u8)*w++) return 0;
	return 1;
}
static COLD u32 whd_slave(char *k, u32 args)
{
	const volatile u8 *a = (const volatile u8 *)args;
	u32 i = 0, s, e, n, kw = 0, fs = 0, fe = 0;
	if (!args || !vecs_ram_addr(args)) return 0;
	for (;;) {
		int q = 0;
		while (i < ARGS_MAX && (a[i] == ' ' || a[i] == '\t')) i++;
		if (i == ARGS_MAX || a[i] < ' ') break;
		for (s = i; i < ARGS_MAX && a[i] >= ' ' && (q || a[i] != ' '); i++) if (a[i] == '"') q ^= 1;
		e = i;
		n = e - s;
		if (kw) return put_key(k, a + s, n);
		if (n == 5 && is_w(a + s, "slave")) { kw = 1; continue; }
		if (n > 6 && is_w(a + s, "slave=")) return put_key(k, a + s + 6, n - 6);
		if (a[e - 1] == '"') e--;
		if (e >= s + 6 && is_w(a + e - 6, ".slave")) return put_key(k, a + s, n);
		if (!fe) { fs = s; fe = s + n; }
	}
	return fe ? put_key(k, a + fs, fe - fs) : 0;
}
/* WHDLoad started from Workbench has no command line: its Slave comes from the icon's Slave tooltype, and WHDLoad keeps
 * a copy of the name in its resident part, the memory its MOVEC to VBR lies in (WHDLoad 20.1 on the test volume, the
 * Turrican 2 install of the WHDownload archive started from WBStartup: the MOVEC at $9EF7BA, "Turrican2.slave" with a
 * 0 byte on each side at $9F75B0, the long at $9F745C pointing to it as the first of WHDLoad's option values: the
 * QuitKey default $59 at $9F74E4, the SplashDelay default 200 at $9F7584; started from a Shell the same place holds the
 * name as typed). Found by that form: in the window vbr_whd_patch searches around the anchor, a name ending in
 * ".slave" (any case) between 0 bytes, with a long pointing to it in the 4 KB below it. */
static COLD u32 kept_in(char *k, u32 lo, u32 from, u32 to)
{
	u32 a, s, r, ok = 0;
	for (a = from; a + 7 <= to; a++) {
		const volatile u8 *p = (const volatile u8 *)a;
		if (a == from || !(a & 0xFFF)) ok = vecs_prog_ram(a) && vecs_prog_ram((a + 7) | 0xFFF);
		if (!ok || p[0] != '.' || p[6] || !is_w(p + 1, "slave") || !vecs_prog_ram(a - RC_KEY > lo ? a - RC_KEY : lo)) continue;
		for (s = a; s > lo && a - s < RC_KEY && *(const volatile u8 *)(s - 1) >= ' '; s--) ;
		if (s == a || s == lo || *(const volatile u8 *)(s - 1) || !vecs_prog_ram(s - 0x1000 > lo ? s - 0x1000 : lo)) continue;
		for (r = s - 4; r >= lo && r + 0x1000 >= s; r -= 2)
			if (*(const volatile u32 *)r == s) return put_key(k, (const volatile u8 *)s, a + 6 - s);
	}
	return 0;
}
/* the name found, kept for the program's later takeovers in the same WHDLoad run (WHDLoad switching to the system and
 * back: vbr_movec), since the search reads up to 192 KB at IPL 7; vbr_whd_enter, a new run, clears it */
static COLD u32 whd_kept(char *k, u32 anchor)
{
	u32 lo, hi, n, i;
	if (anchor < 0x1000 || anchor >= 0x00F00000) return 0;
	if (kept_a && anchor - kept_a + 0x18000 < 0x30000) {
		for (i = 0; i < RC_KEY; i++) k[i] = kept_k[i];
		return 1;
	}
	lo = (anchor > 0x19000 ? anchor - 0x18000 : 0x1000) & ~1u;
	hi = anchor + 0x18000 < 0x00F00000 ? anchor + 0x18000 : 0x00F00000;
	n = kept_in(k, lo, anchor & ~1u, hi);                    /* above the code first: where WHDLoad 20.1 keeps it */
	if (!n) n = kept_in(k, lo, lo, (anchor & ~1u) + 6);
	if (n) { for (i = 0; i < RC_KEY; i++) kept_k[i] = k[i]; kept_a = anchor; }
	return n;
}
/* the program's key: for WHDLoad its Slave (from its command line args, else its resident copy: whd_kept), else its
 * command name (a CLI process: pr_CLI $AC, cli_CommandName $10, a BSTR) or its task name (ln_Name; a Workbench start
 * names the process after the program); t: the task; anchor: an address in the code that set VBR 0 (0: none) */
static COLD u32 rec_key(char *k, u32 anchor, u32 t, u32 args)
{
	u32 s, cli = 0;
	if (!t) return 0;
	if (*(volatile u8 *)(t + 8) == 13) cli = *(volatile u32 *)(t + 0xAC) << 2;
	if (task_whd(t)) return (cli && whd_slave(k, args)) || whd_kept(k, anchor);
	if (cli && vecs_ram_addr(cli)) {
		s = *(volatile u32 *)(cli + 16) << 2;
		if (s && vecs_ram_addr(s) && *(volatile u8 *)s) return put_key(k, (const volatile u8 *)s + 1, *(volatile u8 *)s);
	}
	s = *(volatile u32 *)(t + 10);
	if (s && vecs_ram_addr(s)) { u32 n = 0; while (n < 64 && *(volatile u8 *)(s + n)) n++; return put_key(k, (const volatile u8 *)s, n); }
	return 0;
}
/* the record with key k in the table at rec_tab, or 0 */
static COLD const struct rc_ent *rec_find(const char *k)
{
	const struct rc_tab *t = (const struct rc_tab *)rec_tab;
	u32 i, j, n;
	if (!t || ((u32)t & 3) || !vecs_ram_addr((u32)t) || t->magic != RC_MAGIC || t->version != RC_VERSION || t->size < sizeof *t
	    || !vecs_ram_addr((u32)t + t->size - 1))
		return 0;
	n = t->n;
	if (n > (t->size - sizeof *t) / sizeof(struct rc_ent)) n = (t->size - sizeof *t) / sizeof(struct rc_ent);
	for (i = 0; i < n; i++) {
		const struct rc_ent *r = &t->ent[i];
		for (j = 0; j < RC_KEY && fold((u8)r->key[j]) == fold((u8)k[j]) && k[j]; j++) ;
		if (j == RC_KEY || fold((u8)r->key[j]) == fold((u8)k[j])) return r;
	}
	return 0;
}
static COLD void rec_said(const char *k, const struct rc_ent *r, u32 n, const char *at)
{
	puts_("[vecs] program record "); puts_(k); puts_(" (ENV:Records line "); dec_(r->line); puts_("): ");
	dec_(n); puts_(at);
}
/* a setting a record may carry: amiga/records.h's cells with their values */
static COLD int rec_ok(u32 id, u32 v)
{
	return id == D_RENDER_DIV ? v - 1 < 2 : id == D_PAULA_LEVEL ? v < 4 : id == D_CHIPSET ? v < 5 : id == D_JOY_ON ? v < 2
	       : id == D_JOY_LAYOUT ? v < 3 : id == D_NTSC ? v < 2 : id == D_MOVE16;
}
static COLD void cell_put(u32 id, u32 a, u32 size, u32 v)
{
	if (id == D_CHIPSET) chip_live((int)v);
	else if (id == D_NTSC) agnus_live((int)v);
	else if (id == D_JOY_ON) joy_set((int)v);
	else if (size == 1) *(volatile u8 *)a = (u8)v;
	else if (size == 2) *(volatile u16 *)a = (u16)v;
	else *(volatile u32 *)a = v;
}
static COLD u32 cell_get(u32 a, u32 size)
{
	return size == 1 ? *(volatile u8 *)a : size == 2 ? *(volatile u16 *)a : *(volatile u32 *)a;
}
/* the diagnostic table's entry of a cell a record can set (a single value of 1, 2 or 4 bytes), or 0 */
static COLD const struct dx_ent *dx_cell(u32 id)
{
	u32 p, i;
	for (p = 0; p < dx_tab.nparts && p < 8; p++)
		for (i = 0; i < dx_tab.part[p].n; i++) {
			const struct dx_ent *e = &dx_tab.part[p].ent[i];
			if (e->id == id) return e->count == 1 && (e->size == 1 || e->size == 2 || e->size == 4) ? e : 0;
		}
	return 0;
}
/* on = 1: the takeover, 0: the return (vbr.c virt_on and vbr_movec, vecs.c vecs_service1 with on0); anchor: an address
 * in the code that set VBR (the MOVEC, or the interrupted PC). The values kept at the takeover are the ones the
 * programs under the OS left (rec_os below): they come back at the return. */
COLD void rec_take(int on, u32 anchor)
{
	const struct rc_ent *r;
	u32 m, t;
	char k[RC_KEY];
	if (on == rec_on) return;
	rec_on = (u8)on;
	ln_due = 1;                                      /* a takeover's per-line tables go back (vecs.c ln_fit) */
	clx_rd = 0;                                      /* sprite.c "Collisions on demand" */
	if (!on) {
		c2p_rec(0);
		if (!rec_n) return;
		while (rec_n) { rec_n--; cell_put(rec_old[rec_n].id, rec_old[rec_n].addr, rec_old[rec_n].size, rec_old[rec_n].old); }
		puts_("[vecs] program record: the values before the takeover back at the return\n");
		return;
	}
	t = this_task();
	if (!rec_tab || !rec_key(k, anchor, t, t ? *(volatile u32 *)(t + 0xCC) : 0) || !(r = rec_find(k))) return;
	for (m = 0; m < r->n && m < RC_SETS; m++) {
		const struct dx_ent *e = dx_cell(r->set[m].id);
		if (!e || !rec_ok(r->set[m].id, r->set[m].val)) continue;
		rec_old[rec_n].id = e->id; rec_old[rec_n].addr = e->addr; rec_old[rec_n].size = e->size;
		rec_old[rec_n++].old = cell_get(e->addr, e->size);
		cell_put(e->id, e->addr, e->size, r->set[m].val);
	}
	rec_said(k, r, rec_n, " settings at the takeover\n");
	{                                    /* its c2p routine (diag.h struct rc_c2p), in the table's block */
		const struct rc_tab *tb = (const struct rc_tab *)rec_tab;
		u32 c = r->c2p;
		if (c && !(c & 3) && c >= (u32)tb && c + sizeof(struct rc_c2p) <= (u32)tb + tb->size) {
			rec_said(k, r, 1, " c2p routine looked for\n");
			c2p_rec((struct rc_c2p *)c);
		}
	}
}

/* Program records at a program's start under the OS (docs/bootmenu.md "Program records"): the program's start and end
 * are seen where every start passes, without patching its callers (SetFunction, from vecs_init and from cart.S
 * addlib_hook; the 3.1 source, [V40] v40_src/kickstart):
 *  - dos RunCommand (LVO -504, dos/dos_lib.sfd line 136; cart.S runcmd_hook): the Shell runs every command through it
 *    (shell/shell.c 1339), with cli_CommandName already set to the command (shell.c 489-558); Execute, System and
 *    Run go through a Shell. Its key: rec_key with the command line it is given (d3), before RunCommand sets
 *    pr_Arguments; the record ends when RunCommand returns (dos Exit returns there too, dos/cli.c RunCommand).
 *  - exec AddTask (LVO -282, exec/exec_lib.sfd line 65; cart.S addtask_hook): Workbench starts a program with
 *    CreateNewProc, NP_Name the program's name (wb/runtool.c 325-332), and dos CreateNewProc adds the process with
 *    exec AddTask (dos/createproc.c 244, 504). Its key: the new task's name. AddTask returns 0 when it fails
 *    (exec/tasks.asm at_MemoryError): the record ends then.
 *  - exec RemTask (LVO -288; cart.S remtask_hook): a process ends with RemTask(0) in dos's FinalPC (dos/doslib.asm
 *    _deactcode, 1504-1515), a task removed by another with RemTask(task): the records that task started end, also
 *    a RunCommand's whose Shell went away.
 * Only the settings that need no restart are taken (rs_ids: Display Updates, Paula, MOVE16, Joystick Layer and Layout;
 * not the Chip Set and Agnus, which programs started before would see change under them). Programs running at once: the one
 * started last wins for each cell it sets, the others' values come back as it ends, and a cell no program sets any
 * more gets the value it had before the first one (rs_base). A takeover on top (rec_take) keeps the values these left
 * and puts them back at its return. All under Forbid (the table, which LoadRecords swaps under Forbid too). */
#define RS_MAX 8
#define RS_NONE 0xFFFFFFFFu                     /* rec_cmd_start's token for WHDLoad without a record */
COLD void rec_end(u32 tok);
#define RS_N   5
static const u16 rs_ids[RS_N] = { D_RENDER_DIV, D_PAULA_LEVEL, D_MOVE16, D_JOY_ON, D_JOY_LAYOUT };
static struct { u32 owner, tok; u8 has, val[RS_N]; } rs_p[RS_MAX];
static u32 rs_base[RS_N], rs_tok, rs_dos;
static u8 rs_n, rs_kept, rs_ak;           /* rs_ak: the chip set the record names, CD32 or SAGA, whose module is loaded now (cs_load) */
extern u32 lvo_call(u32 base, s32 lvo, u32 *regs);
static u32 rs_r[6];                     /* registers of Forbid and Permit, which take none */
static COLD void rs_forbid(int on) { lvo_call(*(volatile u32 *)4, on ? -132 : -138, rs_r); }
/* every cell to the value of the latest program that sets it, else the one before the first */
static COLD void rs_apply(void)
{
	u32 c, h, v;
	int i;
	for (c = 0; c < RS_N; c++) {
		const struct dx_ent *e = dx_cell(rs_ids[c]);
		if (!e) continue;
		for (i = rs_n - 1; i >= 0 && !(rs_p[i].has & (1u << c)); i--) ;
		h = rs_kept & (1u << c);
		if (i >= 0) v = rs_p[i].val[c];
		else if (h) { v = rs_base[c]; rs_kept &= (u8)~(1u << c); }
		else continue;
		if (cell_get(e->addr, e->size) != v) cell_put(e->id, e->addr, e->size, v);
	}
}
/* a program with key k starts, owner its task: its record's settings applied; the token for rec_end, 0 = none */
static COLD u32 rs_start(u32 owner, const char *k, const char *how)
{
	const struct rc_ent *r = rec_find(k);
	u32 m, c, tok = 0, n = 0;
	if (!r) return 0;
	for (m = 0; m < r->n && m < RC_SETS; m++) if (r->set[m].id == D_CHIPSET && r->set[m].val >= 3) rs_ak = (u8)r->set[m].val;
	if (rs_n == RS_MAX) return 0;
	rs_p[rs_n].has = 0;
	for (m = 0; m < r->n && m < RC_SETS; m++)
		for (c = 0; c < RS_N; c++)
			if (r->set[m].id == rs_ids[c] && rec_ok(r->set[m].id, r->set[m].val)) {
				const struct dx_ent *e = dx_cell(rs_ids[c]);
				if (!e) continue;
				if (!(rs_kept & (1u << c))) { rs_base[c] = cell_get(e->addr, e->size); rs_kept |= (u8)(1u << c); }
				rs_p[rs_n].has |= (u8)(1u << c);
				rs_p[rs_n].val[c] = (u8)r->set[m].val;
				n++;
			}
	if (rs_p[rs_n].has) {
		if (!++rs_tok || rs_tok == RS_NONE) rs_tok = 1;
		tok = rs_p[rs_n].tok = rs_tok;
		rs_p[rs_n++].owner = owner;
		rs_apply();
		rec_said(k, r, n, how);
	}
	return tok;
}
/* the programs of token tok (0: of task owner) end */
static COLD void rs_end(u32 tok, u32 owner)
{
	u32 i, j, n = rs_n;
	for (i = j = 0; i < n; i++)
		if (tok ? rs_p[i].tok != tok : rs_p[i].owner != owner) {
			u32 c;
			rs_p[j].owner = rs_p[i].owner; rs_p[j].tok = rs_p[i].tok; rs_p[j].has = rs_p[i].has;
			for (c = 0; c < RS_N; c++) rs_p[j].val[c] = rs_p[i].val[c];
			j++;
		}
	if (j == n) return;
	rs_n = (u8)j;
	rs_apply();
	puts_("[vecs] program record: a program ended, "); dec_(j); puts_(" with records running\n");
}
/* cart.S runcmd_hook, before RunCommand: args its command line; the token */
COLD u32 rec_cmd_start(u32 args)
{
	char k[RC_KEY];
	u32 t = this_task(), tok = 0, w = task_whd(t), m;
	low_start();
	if (w) sav_hold(t);                              /* WHDLoad: memory for the save states (sav.c) */
	if (rec_tab) {
		rs_forbid(1);
		if (rec_key(k, 0, t, args)) tok = rs_start(t, k, " settings at the command's start\n");
		rs_forbid(0);
		if (rs_ak) { m = rs_ak; rs_ak = 0; cs_load((int)m); }
	}
	return tok ? tok : w ? RS_NONE : 0;
}
/* cart.S runcmd_hook, after RunCommand when rec_cmd_start gave a token (RS_NONE: WHDLoad without a record) */
COLD void rec_cmd_end(u32 tok)
{
	sav_drop(this_task());
	if (tok != RS_NONE) rec_end(tok);
}
/* cart.S addtask_hook, before AddTask: t the new task; the token */
COLD u32 rec_task_start(u32 t)
{
	char k[RC_KEY];
	u32 s, n = 0, tok = 0, m;
	if (!vecs_ram_addr(t)) return 0;
	low_start();
	if (task_whd(t)) sav_hold(t);                    /* WHDLoad from Workbench: its process (sav.c) */
	if (!rec_tab) return 0;
	rs_forbid(1);
	s = *(volatile u32 *)(t + 10);
	if (s && vecs_ram_addr(s)) {
		while (n < 64 && *(volatile u8 *)(s + n)) n++;
		if (put_key(k, (const volatile u8 *)s, n)) tok = rs_start(t, k, " settings at the task's start\n");
	}
	rs_forbid(0);
	if (rs_ak) { m = rs_ak; rs_ak = 0; cs_load((int)m); }
	return tok;
}
/* cart.S runcmd_hook after RunCommand, addtask_hook when AddTask failed */
COLD void rec_end(u32 tok)
{
	rs_forbid(1);
	rs_end(tok, 0);
	rs_forbid(0);
}
/* cart.S remtask_hook, before RemTask: t the task (0: the running one) */
COLD void rec_task_end(u32 t)
{
	sav_drop(t ? t : this_task());
	if (!rs_n) return;
	rs_forbid(1);
	rs_end(0, t ? t : this_task());
	rs_forbid(0);
}
extern void addtask_hook(void), remtask_hook(void), runcmd_hook(void);
extern u32 addtask_orig, remtask_orig, runcmd_orig;
/* cart.S addlib_hook, after AddLibrary, and rec_hook: dos.library's RunCommand */
COLD void rec_newlib(u32 lib)
{
	u32 r[6], s;
	if (!lib || lib == rs_dos || !(s = *(volatile u32 *)(lib + 10)) || !is_w((const volatile u8 *)s, "dos.library") || *(volatile u8 *)(s + 11))
		return;
	rs_forbid(1);
	r[0] = (u32)runcmd_hook; r[2] = (u32)-504; r[3] = lib;
	runcmd_orig = lvo_call(*(volatile u32 *)4, -420, r);                            /* SetFunction */
	lvo_call(*(volatile u32 *)4, -636, r);                                          /* CacheClearU */
	rs_dos = lib;
	clk_hook();                                                                     /* timer.device (vecs.c) */
	rs_forbid(0);
	puts_("[vecs] program records: dos RunCommand patched\n");
}
/* vecs_init: exec AddTask and RemTask, and dos RunCommand when dos.library is there already */
COLD void rec_hook(void)
{
	static const char name[] = "dos.library";
	u32 eb = *(volatile u32 *)4, r[6];
	rs_forbid(1);
	r[3] = eb;
	r[0] = (u32)addtask_hook; r[2] = (u32)-282; addtask_orig = lvo_call(eb, -420, r);
	r[0] = (u32)remtask_hook; r[2] = (u32)-288; remtask_orig = lvo_call(eb, -420, r);
	lvo_call(eb, -636, r);
	r[2] = eb + 378; r[3] = (u32)name;                                              /* FindName(&LibList, name) */
	rec_newlib(lvo_call(eb, -276, r));
	rs_forbid(0);
	puts_("[vecs] program records: exec AddTask and RemTask patched\n");
}

void vbr_init(void)
{
	int n;
	vbr_amiga = 0;
	for (n = 0; n < 256; n++) { vbr_tab[n] = stub(n); vbr_init_tab[n] = vbr_exec_tab[n] = vbr_amiga[n]; }
	for (n = AL_SET / 4; n < AL_SET / 4 + 2 * AL_N; n++) vbr_tab[n] = 0;    /* no Line-A sites */
	aline_sites = 0;
}

/* Line-A sites (cart.S aline_hook, docs/cartridge.md "Line-A sites"). A site is a write
 * "move.w/move.l Dn/An/#imm/d16(As),d16(Am)" or "...,abs.l" whose opcode word became an A-line word $A000-$A7FF (bits
 * 2-0 Am, 6-3 the source register, D0-D7 0-7 and A0-A7 8-15, 7 an immediate source, 8 long, 9 abs.l, 10 a d16(As)
 * source with As in bits 5-3, G5b); its extension words stay, so the instruction keeps its length. Kickstart's sites
 * (vecs.c ks_aline) are not in the set: the handler takes an A-line word in the image as one. The set: AL_N entries of two longs in vbr_tab's page behind the
 * 256 slots (write protected like them; the cartridge writes through vbr_w), {pc, A-line word << 16 | the original
 * opcode word}, at (pc >> 1 ^ pc >> 9) & (AL_N - 1) or the next free one after it; 0 is an empty entry, AL_GONE a
 * removed site (a search goes on past it). Emptied at every cold start (vbr_init). */
#define AL_GONE 1u
u32 aline_n, aline_sites;               /* writes carried out by cart.S aline_hook; sites in the set */
u16 al_word(u16 op)
{
	u32 w = (op >> 12) == 2 ? 0x100 : 0, dm = (op >> 6) & 7, dr = (op >> 9) & 7, sm = (op >> 3) & 7, sr = op & 7;
	if ((op >> 12) != 2 && (op >> 12) != 3) return 0;        /* MOVE.L, MOVE.W */
	if (dm == 5) w |= dr;                                      /* d16(Am) */
	else if (dm == 7 && dr == 1) w |= 0x200;                   /* abs.l */
	else return 0;
	if (sm <= 1) w |= (sm * 8 + sr) << 3;                      /* Dn, An */
	else if (sm == 5) w |= 0x400 | sr << 3;                    /* d16(As) */
	else if (sm == 7 && sr == 4) w |= 0x80;                    /* #imm */
	else return 0;
	return (u16)(0xA000 | w);
}
/* the MOVE whose A-line word w is (al_word's inverse; vecs.c ks_aline reads Kickstart's original words back) */
u16 al_orig(u16 w)
{
	u32 op = w & 0x100 ? 0x2000 : 0x3000;
	op |= w & 0x200 ? 0x03C0 : (w & 7u) << 9 | 0x140;
	op |= w & 0x400 ? 0x28 | ((w >> 3) & 7) : w & 0x80 ? 0x3C : (w >> 3) & 15;
	return (u16)op;
}
/* u32 aline_site(pc, on), supervisor mode (diag.h D_FN_ALINE): on = 1 makes the write at pc a site, 0 puts its
 * opcode word back; on above 1 is the A-line word itself, for any instruction (vecs.c c2p_site: $A800). 1 done (or
 * already so), 0 not: not a form above, not in RAM a program owns (vecs_prog_ram), the
 * opcode word the last word of a page (an A-line word there is not taken at once when the next page is not resident:
 * M68040 UM 3.5), or the set full. Both caches pushed after a change. Kickstart's
 * sites have no entry (vecs.c ks_aline; cart.S aline_hook takes an A-line word in the
 * image as one). */
COLD u32 aline_site(u32 pc, u32 on)
{
	volatile u32 *s = vbr_w + AL_SET / 4;
	volatile u16 *p = (volatile u16 *)pc;
	u32 k = ((pc >> 1) ^ (pc >> 9)) & (AL_N - 1), i, f = AL_N;
	u16 w;
	for (i = 0; i < AL_N && s[2 * k] && s[2 * k] != pc; i++, k = (k + 1) & (AL_N - 1))
		if (s[2 * k] == AL_GONE && f == AL_N) f = k;
	if (i < AL_N && s[2 * k] == pc) {
		if (on) return 1;
		if (*p == (u16)(s[2 * k + 1] >> 16)) *p = (u16)s[2 * k + 1];
		__asm__ volatile("nop\n\tcpusha %%bc\n\tnop" ::: "memory");
		s[2 * k] = AL_GONE;
		aline_sites--;
		return 1;
	}
	if (!on || (pc & 1) || (pc & 0xFFE) == 0xFFE || !vecs_prog_ram(pc) || !(w = on > 1 ? (u16)on : al_word(*p))) return 0;
	if (f == AL_N) { if (i == AL_N) return 0; f = k; }
	s[2 * f + 1] = (u32)w << 16 | *p;
	s[2 * f] = pc;
	*p = w;
	__asm__ volatile("nop\n\tcpusha %%bc\n\tnop" ::: "memory");
	aline_sites++;
	return 1;
}

void vbr_set(int n, u32 handler) { vbr_w[n] = handler; if (n < 32) vbr_chain[n] = 0; }

/* Interrupt stack checks (docs/cartridge.md "Interrupt stack"). istack is filled
 * with IST_FILL at every cold start (vecs_early), before a handler runs on it. Its lowest IST_CANARY longs are
 * the canary: every 256th VIA1 tick (vecs_service1, 65 ms) compares the highest and the lowest of them, and
 * istack_check runs when one differs and at every 4096th tick (about 1 s). istack_check compares all of them; a changed canary is an
 * overflow, which has written over the data below istack (vbr.c's tables): counted (ist_over_c), logged, the
 * crash capture records it (crash.c crash_istack) and the canary is set again, so that the next one shows. The
 * deepest use (ist_deep, bytes) reaches from the top of istack down to the lowest long that no longer holds the
 * pattern, found from the last one down, a window of IST_WIN longs (1 KB) at a time: a scan of the whole 16 KB
 * every second cost the Paula mixer and renderer values of the speed set up to 13 %. A part of a frame that
 * stays unwritten (a local array) longer than the window can hide what lies below it. No MMU guard page below: a fault while the CPU stacks an exception frame is a double
 * bus fault and halts the 68040 until reset (M68040 UM 7.6.3), with no record. Development builds also report
 * the ISTACKM slots entered while in use (cart.S ist_reent). */
#define IST_WIN 256
u32 ist_deep, ist_over_c;
void istack_fill(void)
{
	u32 i;
	for (i = 0; i < IST_SIZE / 4; i++) istack[i] = IST_FILL;
}
void istack_check(u32 pc)
{
	u32 i, over = 0;
	u32 m = (IST_SIZE - ist_deep) / 4, lo;
	for (i = 0; i < IST_CANARY; i++) if (istack[i] != IST_FILL) over = 1;
	while (m) {                          /* the deepest use: down from the last mark, IST_WIN longs at a time */
		lo = m > IST_WIN ? m - IST_WIN : 0;
		for (i = lo; i < m && istack[i] == IST_FILL; i++) ;
		if (i == m) break;               /* the window below the mark still holds the pattern */
		m = i;                           /* the lowest long in it that does not */
	}
	ist_deep = IST_SIZE - 4 * m;
	if (over) {
		ist_over_c++;
		puts_("[istack] overflow: the canary at $"); hex((u32)istack, 8); puts_(" overwritten, pc $"); hex(pc, 8); puts_("\n");
		crash_istack(pc, (u32)istack, ist_deep);
		for (i = 0; i < IST_CANARY; i++) istack[i] = IST_FILL;
	}
#ifndef RELEASE
	{
		static u32 said;
		u32 n = ist_reent[0] + ist_reent[1] + ist_reent[2] + ist_reent[3] + ist_reent[4];
		if (n != said) {
			said = n;
			puts_("[istack] ISTACKM slot entered while in use: l6 "); hex(ist_reent[0], 4); puts_(" acc "); hex(ist_reent[1], 4);
			puts_(" trace "); hex(ist_reent[2], 4); puts_(" scc "); hex(ist_reent[3], 4); puts_(" aline "); hex(ist_reent[4], 4); puts_("\n");
		}
	}
#endif
}

/* a long v written by a program into slot n of vbr_tab (the slot holds the cartridge's value again) */
void vbr_wrote(int n, u32 v)
{
	int o = vbr_ours(n, v);
	v = o ? vbr_init_tab[n] : vbr_own(n, v, vbr_get(n));
	if (!o) chained(n);
	vbr_put(n, v);
}

/* the table t becomes the Amiga table */
void vbr_adopt(u32 t)
{
	volatile u32 *nt = (volatile u32 *)t;
	int n;
	for (n = 0; n < 256; n++) {
		u32 v = vbr_own(n, nt[n], vbr_get(n));
		chained(n);
		vbr_init_tab[n] = nt[n] = v;
	}
	vbr_amiga = nt;
	puts_("[vecs] VBR moved by a program to $"); hex(t, 8); puts_(": adopted as the Amiga vector table\n");
}
