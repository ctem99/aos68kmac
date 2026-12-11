/* vbrtest: the virtual VBR 0 of WHDLoad (cart/vbr.c vbr_movec), run as C:WHDLoad on a test volume (the
 * cartridge reroutes MOVEC VBR only in a task of that name). In supervisor mode through exec
 * Supervisor() (LVO -30): a write into page 0 above the vectors ($800), as WHDLoad clears the program's
 * memory, makes the cartridge reroute this program's MOVEC to and from VBR; MOVEC D0,VBR with 0, then
 * MOVEC VBR,D1 reads 0 while the CPU stays on the cartridge's table; a TRAP #0 with its handler written
 * at $80 and the supervisor stack at $600, in page 0 (WHDLoad's Kickstart emulation keeps its stack at
 * $400: a frame stacked into a write-protected page 0 halts the CPU); an A-line word with its handler written at $28
 * (the extension's Line-A dispatcher, cart/cart.S aline_hook, passes a word that is no site on to the program's
 * handler; analysis/gap-plan.md G5a); MOVEC of the old value back.
 * Program records at the takeover (cart/vbr.c rec_take; docs/bootmenu.md "Program records"): the cells a record can
 * set (Display Updates, Paula, Chip Set, MOVE16: diag.h D_RENDER_DIV, D_PAULA_LEVEL, D_CHIPSET, D_MOVE16) read through
 * the diagnostic table before, during VBR 0 and after the return; before each read in supervisor mode the interrupts
 * are let in (IPL 0) until the VIA1 tick has come 8 times, so that the cartridge's tick also sees a VBR 0 it did not
 * reroute (run under another name than WHDLoad: the MOVEC is not rerouted, VBR is 0 for the CPU, and the trap and the
 * A-line word on page 0 are left out). Result on the debug console (RTGINFO[8]). Built by "make vbrtest", position
 * independent, one hunk. */
typedef unsigned int u32;
typedef unsigned short u16;
typedef unsigned char u8;
#include "../cart/diag.h"
#define RTGINFO ((volatile u32 *)0x00F7F100)
static void say(const char *s) { if (RTGINFO[8]) ((void (*)(const char *))RTGINFO[8])(s); }

static const struct dx_ent *cell(u32 id)                 /* the diagnostic table's entry of a cell, or 0 */
{
	const struct dx_tab *t = (const struct dx_tab *)RTGINFO[DX_SLOT];
	u32 p, i;
	if (!t || t->magic != DX_MAGIC) return 0;
	for (p = 0; p < t->nparts && p < 8; p++)
		for (i = 0; i < t->part[p].n; i++) if (t->part[p].ent[i].id == id) return &t->part[p].ent[i];
	return 0;
}
static u32 value(u32 id)
{
	const struct dx_ent *e = cell(id);
	if (!e) return 0xFFFFFFFF;
	return e->size == 1 ? *(volatile u8 *)e->addr : e->size == 2 ? *(volatile u16 *)e->addr : *(volatile u32 *)e->addr;
}
static const u16 rec_ids[4] = { D_RENDER_DIV, D_PAULA_LEVEL, D_CHIPSET, D_MOVE16 };
u32 rec_cells[3][4] = { { 1 } };                         /* before, during VBR 0, after the return (.data: in the hunk) */
/* supervisor mode, from vtest: IPL 0 until 8 VIA1 ticks have gone by (at most 2^24 loops), IPL 7 again, the cells into
 * rec_cells[k] */
void rec_read(u32 k)
{
	u32 t0 = value(D_TICKS), n = 0, i;
	__asm__ volatile("move.w #0x2000, %%sr" ::: "memory");
	while (value(D_TICKS) - t0 < 8 && ++n < 0x1000000) ;
	__asm__ volatile("ori.w #0x0700, %%sr" ::: "memory");
	for (i = 0; i < 4; i++) rec_cells[k][i] = value(rec_ids[i]);
}

u32 vtest(void);                        /* bit 0: VBR read 0 after MOVEC 0, bit 1: the trap taken, bit 2: the MOVEC rerouted,
                                         * bit 3: the A-line handler at $28 reached */
__asm__(
"	.globl	vtest\n"
"vtest:\n"
"	movem.l	%d2-%d6/%a2-%a6, -(%sp)\n"
"	move.l	4.w, %a6\n"
"	lea	1f(%pc), %a5\n"
"	jsr	-30(%a6)\n"
"	movem.l	(%sp)+, %d2-%d6/%a2-%a6\n"
"	rts\n"
"1:	move.w	%sr, %d6\n"
"	ori.w	#0x0700, %sr\n"
"	clr.l	0x800.w\n"
"	movec	%vbr, %d2\n"
"	moveq	#0, %d0\n"
"4:	movec	%d0, %vbr\n"
"	moveq	#-1, %d1\n"
"	movec	%vbr, %d1\n"
"	moveq	#0, %d4\n"
"	tst.l	%d1\n"
"	bne.s	6f\n"
"	moveq	#1, %d4\n"
"6:	moveq	#0, %d3\n"
"	pea	1.w\n"
"	bsr	rec_read\n"
"	addq.l	#4, %sp\n"
"	move.w	4b+2(%pc), %d0\n"
"	and.w	#0x0FFF, %d0\n"
"	cmp.w	#0x0FFF, %d0\n"
"	bne.s	8f\n"
"2:	move.l	0x80.w, %d5\n"
"	lea	3f(%pc), %a0\n"
"	move.l	%a0, 0x80.w\n"
"	move.l	%sp, %a3\n"
"	lea	0x600.w, %sp\n"
"	moveq	#0, %d3\n"
"	trap	#0\n"
"	move.l	%a3, %sp\n"
"	move.l	%d5, 0x80.w\n"
"	move.l	0x28.w, %a2\n"
"	lea	7f(%pc), %a0\n"
"	move.l	%a0, 0x28.w\n"
"	.short	0xA123\n"
"	move.l	%a2, 0x28.w\n"
"8:	movec	%d2, %vbr\n"
"	pea	2.w\n"
"	bsr	rec_read\n"
"	addq.l	#4, %sp\n"
"	or.l	%d3, %d4\n"
"	move.w	4b+2(%pc), %d0\n"
"	and.w	#0x0FFF, %d0\n"
"	cmp.w	#0x0FFF, %d0\n"
"	bne.s	5f\n"
"	addq.l	#4, %d4\n"
"5:\n"
"	move.l	%d4, %d0\n"
"	move.w	%d6, %sr\n"
"	rte\n"
"3:	moveq	#2, %d3\n"
"	rte\n"
"7:	addq.l	#8, %d4\n"
"	addq.l	#2, 2(%sp)\n"
"	rte\n");

int _start(void) __attribute__((section(".text.entry")));    /* offset 0: the load file's entry (mkhunk.py) */
int _start(void)
{
	static char msg[] = "[vbrtest] VBR read 0: ?, trap on a page-0 stack: ?, MOVEC rerouted: ?, A-line word to the handler at $28: ?\n";
	u32 r;
	char *p;
	static char cl[] = "[vbrtest] cells before ........ ........ ........ ........, during ........ ........ ........ ........, after ........ ........ ........ ........\n";
	u32 i, k, n;
	say("[vbrtest] start\n");
	for (i = 0; i < 4; i++) rec_cells[0][i] = value(rec_ids[i]);
	r = vtest();
	for (p = msg; *p; p++) if (*p == '?') { *p = (r & 1) ? 'y' : 'n'; r >>= 1; }
	say(msg);
	for (p = cl, k = 0; k < 3; k++)
		for (i = 0; i < 4; i++) {
			while (*p != '.') p++;
			for (n = 0; n < 8; n++) *p++ = "0123456789ABCDEF"[(rec_cells[k][i] >> (28 - 4 * n)) & 15];
		}
	say(cl);
	return 0;
}
