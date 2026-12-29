/* The Mac's side of MacProgramCheck (check.c), below C */
	.text
	.globl	ck_main, ck_exc, ck_fix, ck_tick, ck_try, ck_frest, ck_sin, ck_pack, ck_rom_sin, ck_sp, ck_loop
ck_main:
	jsr	ck_cases
/* any vector: the frame into struct exc (its address at $B00), then on at back_pc with back_sp */
	.balign	4
ck_exc:
	move.l	0xB00.w, %a0
	move.l	%sp, (%a0)
	addq.l	#1, 4(%a0)
	lea	16(%a0), %a1
	moveq	#14, %d0
1:	move.l	(%sp)+, (%a1)+
	dbra	%d0, 1b
	move.l	8(%a0), %sp
	move.l	12(%a0), %a1
	jmp	(%a1)
/* a bus error's handler that goes back: with CM the address in the frame is put right, else the register A0 (D0 is $1000) */
	.balign	4
ck_fix:
	move.l	%d1, -(%sp)
	move.l	%a1, -(%sp)
	move.l	0xB00.w, %a1
	addq.l	#1, 4(%a1)
	move.l	108(%a1), %d1			/* struct exc: good */
	btst	#4, 8+12(%sp)
	beq.s	1f
	move.l	%d1, 8+8(%sp)
	bra.s	2f
1:	move.l	%d1, %a0
	sub.l	%d0, %a0
2:	move.l	(%sp)+, %a1
	move.l	(%sp)+, %d1
	rte
/* the tick (struct sh ticks); two bytes on: an A-line word of the speed case returns */
	.balign	4
ck_tick:
	bra.s	1f
	addq.l	#2, 2(%sp)
	rte
1:	move.l	%a0, -(%sp)
	move.l	ram_base, %a0
	add.l	#0x40000+44, %a0
	addq.l	#1, (%a0)
	move.l	(%sp)+, %a0
	rte
/* u32 ck_try(fn, arg): 1 when fn(arg) comes back, 0 when an exception ends it */
ck_try:
	movem.l	%d2-%d7/%a2-%a6, -(%sp)
	move.l	0xB00.w, %a0
	move.l	48(%sp), %a1
	move.l	52(%sp), %d0
	move.l	%sp, 8(%a0)
	move.l	#1f, 12(%a0)
	move.l	%d0, -(%sp)
	jsr	(%a1)
	addq.l	#4, %sp
	moveq	#1, %d0
	bra.s	2f
1:	moveq	#0, %d0
2:	movem.l	(%sp)+, %d2-%d7/%a2-%a6
	rts
ck_frest:
	move.l	4(%sp), %a0
	frestore (%a0)
	rts
ck_sin:						/* the double at arg, its sine behind it */
	move.l	4(%sp), %a0
	fmove.d	(%a0), %fp0
	fsin.x	%fp0
	fmove.d	%fp0, 8(%a0)
	fnop
	rts
ck_pack:					/* 1.5 packed, to arg */
	move.l	4(%sp), %a0
	fmove.w	#3, %fp0
	fdiv.w	#2, %fp0
	fmove.p	%fp0, (%a0){#5}
	fnop
	rts
/* FSIN of the double at arg by the ROM's package alone, as if this were the exception: a format 2 frame, the unimplemented instruction's state frame made up
 * (a gate word in the place of the package's FSAVE takes it from $B04; UM table 9-16: the command word and the source operand in extended precision) */
ck_rom_sin:
	move.l	4(%sp), %a0
	fmove.d	(%a0), %fp0
	lea	0x800.w, %a1
	moveq	#12, %d0
1:	clr.l	(%a1)+
	dbra	%d0, 1b
	lea	0x800.w, %a1
	move.l	%a1, 0xB04.w
	move.l	#0x41300000, (%a1)
	move.w	#0x000E, 16(%a1)		/* FSIN.X FP0, FP0 */
	fmove.x	%fp0, 40(%a1)
	fmove.l	#2f, %fpiar
	move.l	%a0, -(%sp)
	clr.l	-(%sp)				/* the frame: address, format 2 and vector 11, PC, SR */
	move.w	#0x202C, -(%sp)
	move.l	#3f, -(%sp)
	move.w	#0x2000, -(%sp)
	jmp	0x4088D9FE
2:	fsin.x	%fp0
3:	move.l	(%sp)+, %a0
	fmove.d	%fp0, 8(%a0)
	rts
/* u32 ck_sp(sp, ticks): 12 ticks with the stack pointer at sp and the Mac's interrupts masked; the stack pointer after it, 0 when a register has changed */
ck_sp:
	movem.l	%d2-%d7/%a2-%a6, -(%sp)
	move.l	48(%sp), %a2
	move.l	52(%sp), %a3
	ori.w	#0x0700, %sr
	move.l	%sp, %a4
	move.l	%a2, %sp
	move.l	#0x12345678, %d3
	move.l	#0x9ABCDEF0, %d4
	move.l	(%a3), %d2
	add.l	#12, %d2
1:	cmp.l	#0x12345678, %d3
	bne.s	2f
	cmp.l	#0x9ABCDEF0, %d4
	bne.s	2f
	cmp.l	%sp, %a2
	bne.s	2f
	move.l	(%a3), %d1
	cmp.l	%d2, %d1
	bcs.s	1b
	move.l	%sp, %d0
	bra.s	3f
2:	moveq	#0, %d0
3:	move.l	%a4, %sp
	andi.w	#0xF8FF, %sr
	movem.l	(%sp)+, %d2-%d7/%a2-%a6
	rts
/* u32 ck_loop(which, ticks, most): rounds of one thing within 30 ticks, no more than most */
ck_loop:
	movem.l	%d2-%d4/%a2-%a4, -(%sp)
	move.l	28(%sp), %d3
	move.l	32(%sp), %a3
	lea	0x40881000, %a2
	move.l	#berr_quick, 8.w
	moveq	#0, %d4
	move.l	(%a3), %d2
1:	cmp.l	(%a3), %d2
	beq.s	1b
	add.l	#31, %d2
	lea	jt, %a0
	move.l	0(%a0, %d3.l*4), %a4
2:	jmp	(%a4)
	.balign	4
jt:	.long	l9, l1, l2, l3, l4, l5, l6, l7
l1:	move.w	%sr, -(%sp)
	move.w	(%sp)+, %sr
	bra.s	l9
l2:	.word	0xA0FF
	bra.s	l9
l3:	lea	0x900.w, %a0
	.word	0x71C0
	bra.s	l9
l4:	move.l	%d0, (%a2)
	bra.s	l9
l5:	movem.l	%d0-%d3, (%a2)
	bra.s	l9
l6:	tst.l	0x3A000010
	bra.s	l9
l7:	cpusha	%bc
l9:	addq.l	#1, %d4
	cmp.l	36(%sp), %d4
	bcc.s	3f
	cmp.l	(%a3), %d2
	bhi.s	2b
3:	move.l	#ck_exc, 8.w
	move.l	%d4, %d0
	movem.l	(%sp)+, %d2-%d4/%a2-%a4
	rts
	.balign	4
berr_quick:					/* TST.L of an absolute address is stepped over */
	addq.l	#6, 2(%sp)
	and.b	#0x0F, 12(%sp)
	rte
