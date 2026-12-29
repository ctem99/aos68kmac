/* this program, the parts below C: entry, calls of AmigaOS, the Mac task's traps, its address map, the way between the Mac's
 * code and this program's.
 * The Mac task runs in user mode; what a Mac program and the Mac's ROM do in supervisor mode is carried out by trap_c
 * (trap.c). exec enters tc_TrapCode in supervisor mode with the vector's number as a long on the exception frame
 * (exec autodoc "Trap handlers"). */
	.section .text.entry,"ax"
	.globl	_start
_start:
	movem.l	%d2-%d7/%a2-%a6, -(%sp)
	move.l	%d0, -(%sp)
	move.l	%a0, -(%sp)
	jsr	mp_main
	addq.l	#8, %sp
	movem.l	(%sp)+, %d2-%d7/%a2-%a6
	rts

	.text
/* u32 lc(base, lvo, d0, d1, d2, d3, a0, a1, a2, a3): a library call */
	.globl	lc
lc:
	movem.l	%d2-%d7/%a2-%a6, -(%sp)
	move.l	48(%sp), %a6
	move.l	52(%sp), %d7
	movem.l	56(%sp), %d0-%d3/%a0-%a3
	jsr	0(%a6, %d7.l)
	movem.l	(%sp)+, %d2-%d7/%a2-%a6
	rts

/* u32 super(u32 (*fn)(u32), u32 arg): fn(arg) in supervisor mode (exec Supervisor, LVO -30) */
	.globl	super
super:
	movem.l	%d2/%a2/%a5-%a6, -(%sp)
	move.l	20(%sp), %a2
	move.l	24(%sp), %d2
	move.l	4.w, %a6
	lea	1f(%pc), %a5
	jsr	-30(%a6)
	movem.l	(%sp)+, %d2/%a2/%a5-%a6
	rts
1:	move.l	%d2, -(%sp)
	jsr	(%a2)
	addq.l	#4, %sp
	rte

/* u32 vbr_get(u32): the vector table as this system's programs have it */
	.globl	vbr_get
vbr_get:
	movec	%vbr, %d0
	rts

/* exec's Switch (LVO -54) goes through here while the Mac task is there (trap.c trap_open): supervisor mode, every register the task's, its exception frame on
 * the stack. A stack pointer outside the Mac's RAM is kept (mp_gsp) with the place it goes on at, and the task switched away from standing at mp_back with
 * this program's stack; trap_c takes both back */
	.globl	mp_sw, mp_back
mp_sw:
	move.l	%a0, -(%sp)
	move.l	4.w, %a0
	move.l	0x114(%a0), %a0			/* ThisTask */
	cmp.l	#mac_task, %a0
	bne.s	9f
	addq.l	#1, mp_gn
	tst.b	mp_host
	bne.s	9f
	move.l	%usp, %a0
	cmp.l	mp_rlo, %a0
	bcs.s	1f
	cmp.l	fb_base, %a0
	bls.s	9f
1:	cmp.l	#mp_back, 6(%sp)		/* it stands there already */
	beq.s	9f
	addq.l	#1, mp_gs
	move.l	%a0, mp_gsp
	move.l	6(%sp), mp_gpc
	move.l	#mp_back, 6(%sp)
	move.l	mp_hsp, %a0
	move.l	%a0, %usp
9:	move.l	(%sp)+, %a0
	move.l	mp_swo, -(%sp)
	rts
mp_back:
	.word	0x71FA

/* Vectors 49 to 55 (trap.c trap_open). A format 3 frame is that of an FMOVE to memory, with its address: when that is not in the Mac's RAM the exception goes
 * to the Mac's own handler, its FPU package, which runs in user mode and writes by the task's map. Everything else as before */
	.globl	mp_fpv
mp_fpv:
	btst	#5, (%sp)
	bne.s	2f
	movem.l	%d0/%a0, -(%sp)			/* the frame: 8(sp) SR, 10(sp) PC, 14(sp) format and offset, 16(sp) address */
	move.l	4.w, %a0
	move.l	0x114(%a0), %a0
	cmp.l	#mac_task, %a0
	bne.s	1f
	tst.b	mp_host
	bne.s	1f
	move.b	14(%sp), %d0
	and.b	#0xF0, %d0
	cmp.b	#0x30, %d0
	bne.s	1f
	move.l	16(%sp), %d0
	sub.l	ram_base, %d0
	cmp.l	ram_size, %d0
	bcs.s	1f
	moveq	#0, %d0
	move.w	14(%sp), %d0
	and.w	#0x0FFF, %d0
	lsr.w	#2, %d0
	move.l	4(%sp), %a0			/* the vector's number in its place: as exec enters tc_TrapCode */
	move.l	%d0, 4(%sp)
	move.l	(%sp)+, %d0
	bra.w	mp_slow
1:	movem.l	(%sp)+, %d0/%a0
2:	subq.l	#4, %sp
	movem.l	%d0/%a0, -(%sp)
	move.w	18(%sp), %d0
	and.w	#0x0FFF, %d0
	lea	mp_fpo-196, %a0
	move.l	0(%a0, %d0.w), 8(%sp)
	movem.l	(%sp)+, %d0/%a0
	rts

/* u32 mmu_read(u32 *v): v[0..6] = TC, SRP, URP, ITT0, ITT1, DTT0, DTT1; supervisor mode */
	.long	0x4D4D554B			/* "MMUK": the MOVECs behind it are left as they are (boot/cart/vbr.c vbr_search) */
	.globl	mmu_read
mmu_read:
	move.l	4(%sp), %a0
	movec	%tc, %d0
	move.l	%d0, (%a0)+
	movec	%srp, %d0
	move.l	%d0, (%a0)+
	movec	%urp, %d0
	move.l	%d0, (%a0)+
	movec	%itt0, %d0
	move.l	%d0, (%a0)+
	movec	%itt1, %d0
	move.l	%d0, (%a0)+
	movec	%dtt0, %d0
	move.l	%d0, (%a0)+
	movec	%dtt1, %d0
	move.l	%d0, (%a0)+
	rts

/* tc_Launch, tc_Switch (exec Switch and Dispatch call them in supervisor mode; a3, a4, a6, d2 are kept for them): user mode's
 * address map is the task's while it runs (mp_cur: the Mac's code or the gates), the system's as soon as it does not. Supervisor mode
 * keeps the system's tables, so interrupts and exec's own code see AmigaOS's page 0 at any time.
 * map_load(struct map *) in a0: trap_c changes between the Mac's code and the gates by it. */
	.globl	mp_launch, mp_switch, map_load
mp_launch:
	addq.l	#1, mp_nsw
	cmp.l	#1, mp_nsw			/* the first time: what the host process has put into the Mac's memory may be code */
	bne.s	3f
	cpusha	%bc
	nop
3:	tst.b	mp_pend
	beq.s	2f
	movem.l	%d0-%d2/%a0-%a1, -(%sp)
	move.l	%a3, -(%sp)
	jsr	launch_c			/* the Mac's interrupt */
	addq.l	#4, %sp
	movem.l	(%sp)+, %d0-%d2/%a0-%a1
2:	move.l	%a0, -(%sp)
	move.l	mp_cur, %a0
	bra.s	1f
mp_switch:
	move.l	%a0, -(%sp)
	move.l	%usp, %a0			/* exec has put the registers below it (tc_SPReg) */
	move.l	%a0, mp_usp
	lea	mp_sys, %a0
	bra.s	1f
	.long	0x4D4D554B
map_load:
	move.l	4(%sp), %d0
	move.l	%a0, -(%sp)
	move.l	%d0, mp_cur
	move.l	%d0, %a0
1:	move.l	%d0, -(%sp)
	move.l	(%a0)+, %d0
	movec	%d0, %urp
	move.l	(%a0)+, %d0
	movec	%d0, %itt0
	move.l	(%a0)+, %d0
	movec	%d0, %itt1
	move.l	(%a0)+, %d0
	movec	%d0, %dtt0
	move.l	(%a0)+, %d0
	movec	%d0, %dtt1
	pflusha
	nop
	move.l	(%sp)+, %d0
	move.l	(%sp)+, %a0
	rts

	.globl	cache_push
cache_push:			/* u32 cache_push(u32): supervisor mode */
	cpusha	%bc
	nop
	rts

/* tc_TrapCode. An A-line word goes to the Mac's dispatcher: the frame a 68040 would have pushed goes on the Mac's stack, the
 * status register with the Mac's own upper byte, and the CPU goes on in user mode at the Mac's vector $28. */
	.long	0x54524150			/* "TRAP": the port's cartridge hands every exception of the task on at once (boot/cart/cart.S TRAPALL) */
	.globl	mp_trap
mp_trap:
	cmp.l	#10, (%sp)
	beq.w	9f
/* the three instructions that the Mac's code uses most of all that a user may not: MOVE SR,-(SP), MOVE (SP)+,SR, ORI #,SR; the rest in trap_c */
	cmp.l	#8, (%sp)
	bne.w	3f
	movem.l	%d0-%d1/%a0-%a1, -(%sp)		/* the frame: 20(sp) SR, 22(sp) PC */
	move.l	22(%sp), %a0
	cmp.l	ram_base, %a0
	bcs.w	8f				/* code in low memory: trap_c */
	move.l	%a0, %d1
	sub.l	#0x40800000, %d1
	bcs.s	1f
	cmp.l	#0x100000, %d1
	bcc.w	8f
	move.l	rom_copy, %a0
	add.l	%d1, %a0
1:	move.l	%usp, %a1
	cmp.l	mp_rlo, %a1
	bcs.w	8f
	cmp.l	fb_base, %a1
	bhi.w	8f
	move.w	(%a0), %d0
	cmp.w	#0x40E7, %d0
	beq.s	4f
	cmp.w	#0x46DF, %d0
	beq.s	5f
	cmp.w	#0x007C, %d0
	bne.s	8f
	move.w	2(%a0), %d0
	or.b	%d0, 21(%sp)
	lsr.w	#8, %d0
	and.b	#0x27, %d0
	or.b	%d0, mp_srh
	addq.l	#4, 22(%sp)
	bra.s	7f
4:	move.b	21(%sp), -(%a1)
	move.b	mp_srh, -(%a1)
	bra.s	6f
5:	move.b	(%a1)+, %d0
	move.b	(%a1)+, 21(%sp)
	and.b	#0x27, %d0
	or.b	#0x20, %d0
	move.b	%d0, mp_srh
	tst.b	mp_pend
	beq.s	6f
	and.b	#7, %d0
	bne.s	6f
	move.l	%a1, %usp			/* an interrupt waits and is let in: trap_c takes it */
	addq.l	#2, 22(%sp)
	movem.l	(%sp)+, %d0-%d1/%a0-%a1
	move.l	#255, (%sp)
	bra.w	3f
6:	move.l	%a1, %usp
	addq.l	#2, 22(%sp)
7:	addq.l	#1, trap_n
	movem.l	(%sp)+, %d0-%d1/%a0-%a1
	addq.l	#4, %sp
	rte
8:	movem.l	(%sp)+, %d0-%d1/%a0-%a1
	bra.w	3f
9:
	addq.l	#4, %sp
	movem.l	%d0/%a0-%a1, -(%sp)		/* the frame: 12(sp) SR, 14(sp) PC, 18(sp) format and offset */
	move.l	14(%sp), %a0
	move.w	mp_ri, %d0			/* the last 256 A-line words' places */
	addq.w	#4, %d0
	and.w	#1023, %d0
	move.w	%d0, mp_ri
	lea	mp_ring, %a1
	move.l	%a0, 0(%a1, %d0.w)
	addq.l	#1, mp_nal
#ifdef NOIDLE				/* for the measurement (main.c SHARE) */
	bra.s	5f
#endif
	cmp.l	#0x40800000, %a0		/* a program asks for events: once too often within a tick, it waits for the next */
	bcc.s	5f
	move.w	(%a0), %d0
	cmp.w	#0xA030, %d0			/* OSEventAvail: the Process Manager's own waiting loop, too */
	beq.s	4f
	cmp.w	#0xA970, %d0			/* GetNextEvent */
	beq.s	4f
	cmp.w	#0xA860, %d0			/* WaitNextEvent */
	beq.s	4f
	cmp.w	#0xA9B4, %d0			/* SystemTask */
	beq.s	4f
	cmp.w	#0xA974, %d0			/* Button */
	beq.s	4f
	cmp.w	#0xA973, %d0			/* StillDown */
	bne.s	5f
4:	addq.b	#1, mp_polls
	cmp.b	#3, mp_polls
	bhi.s	2f
5:	move.l	%usp, %a1
	cmp.l	mp_rlo, %a1			/* a stack in low memory or beyond the Mac's: trap_c */
	bcs.s	2f
	cmp.l	fb_base, %a1
	bhi.s	2f
	move.w	#0x0028, -(%a1)
	move.l	%a0, -(%a1)
	move.w	12(%sp), -(%a1)
	move.b	mp_srh, (%a1)
	move.l	%a1, %usp
	move.l	mp_low, %a1
	move.l	0x28(%a1), 14(%sp)
	and.b	#0x3F, 12(%sp)
	movem.l	(%sp)+, %d0/%a0-%a1
	rte
2:	movem.l	(%sp)+, %d0/%a0-%a1		
	pea	10.w
mp_slow:
3:	movem.l	%d0-%d7/%a0-%a6, mp_regs
	move.l	%usp, %a0
	move.l	%a0, mp_regs+60
	lea	4(%sp), %a0
	move.l	%a0, -(%sp)
	move.l	4(%sp), -(%sp)
	jsr	trap_c
	addq.l	#8, %sp
	move.l	mp_regs+60, %a0
	move.l	%a0, %usp
	tst.b	mp_f7
	bne.s	5f
	movem.l	mp_regs, %d0-%d7/%a0-%a6
	addq.l	#4, %sp
	rte
5:	clr.b	mp_f7				/* the Mac's RTE from an access fault with something pending: the 8 bytes of its privilege violation give way */
	lea	12(%sp), %sp			/* to the Mac's frame (trap.c mp_fb) */
	lea	mp_fb+60, %a0
	moveq	#14, %d0
6:	move.l	-(%a0), -(%sp)
	dbra	%d0, 6b
	movem.l	mp_regs, %d0-%d7/%a0-%a6
	rte

	.globl	mp_gend, mp_jret, mac_jsr
mp_gend:			/* gate_c's return address: trap_c restores the Mac's registers */
	.word	0x71FF
/* void mac_jsr(u32 r[16], u32 pc), from gate_c: a routine of the Mac's with d0-a6 and sp from r, back into r */
mac_jsr:
	movem.l	%d2-%d7/%a2-%a6, -(%sp)
	move.l	48(%sp), %a0
	move.l	52(%sp), %a1
	.word	0x71FC				/* trap_c: into the Mac's code; goes on behind the word */
	movem.l	(%sp)+, %d2-%d7/%a2-%a6
	rts
mp_jret:			/* the return address of the Mac's routine */
	.word	0x71FB

	.globl	do_fsave, do_frest
do_fsave:			/* do_fsave(buf), do_frest(buf): supervisor mode */
	move.l	4(%sp), %a0
	fsave	(%a0)
	rts
do_frest:
	move.l	4(%sp), %a0
	frestore (%a0)
	rts

/* the Mac task's first instructions: registers and stack from mp_first, then the ROM */
	.globl	mac_entry
mac_entry:
	move.l	mp_first+60, %sp
	move.l	mp_first+64, -(%sp)
	movem.l	mp_first, %d0-%d7/%a0-%a6
	rts

	.bss
	.balign	4
	.globl	mp_cur, mp_usp, mp_regs, mp_sys, mp_mac, mp_low, mp_hsp, mp_first, mp_ring, mp_nal, mp_nsw, mp_ri, mp_srh, mp_pend, mp_host, mp_polls
	.globl	mp_rlo, mp_gsp, mp_gpc, mp_gn, mp_gs, mp_swo, mp_fpo, mp_fb, mp_f7
mp_rlo:		.space	4
mp_gsp:		.space	4
mp_gpc:		.space	4
mp_gn:		.space	4
mp_gs:		.space	4
mp_swo:		.space	4
mp_fpo:		.space	28
mp_fb:		.space	60
mp_regs:	.space	64
mp_first:	.space	72
mp_sys:		.space	20
mp_mac:		.space	20
mp_low:		.space	4
mp_usp:		.space	4
mp_cur:		.space	4
mp_hsp:		.space	4
mp_nal:		.space	4
mp_nsw:		.space	4
mp_ring:	.space	1024
mp_ri:		.space	2
mp_srh:		.space	1			/* the upper byte of the Mac's status register: S and the interrupt mask */
mp_pend:	.space	1
mp_host:	.space	1
mp_polls:	.space	1
mp_f7:		.space	1
	.balign	4
