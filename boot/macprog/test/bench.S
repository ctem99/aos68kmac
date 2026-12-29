/* What calls cost: each loop runs for 60 Ticks and its count is shown: TickCount (a call that does nothing), MOVE SR to and from the
 * status register, NewPtr with DisposePtr, FrameRect. The same program on a Mac and under AmigaOS gives the comparison. As hello.S. */
	.text
	.globl	start
start:
	pea	-4(%a5)
	.word	0xA86E, 0xA8FE, 0xA912, 0xA930, 0xA9CC, 0xA850
	subq.l	#4, %sp
	clr.l	-(%sp)
	pea	rect(%pc)
	pea	title(%pc)
	move.w	#0x0100, -(%sp)
	clr.w	-(%sp)
	moveq	#-1, %d0
	move.l	%d0, -(%sp)
	move.w	#0x0100, -(%sp)
	clr.l	-(%sp)
	.word	0xA913, 0xA873
	move.l	0x16A.w, %d0
	moveq	#30, %d5
	bsr	show				/* Ticks at the start */
	.macro	LOOP y
	move.l	0x16A.w, %d6
	addq.l	#1, %d6
8:	cmp.l	0x16A.w, %d6
	bhi.s	8b
	add.l	#60, %d6
	moveq	#0, %d7
9:	body
	addq.l	#1, %d7
	cmp.l	0x16A.w, %d6
	bhi.s	9b
	move.l	%d7, %d0
	moveq	#\y, %d5
	bsr	show
	.endm
	.macro	body
	subq.l	#4, %sp
	.word	0xA975
	addq.l	#4, %sp
	.endm
	LOOP	45
	.purgem	body
	.macro	body
	move.w	%sr, -(%sp)
	move.w	(%sp)+, %sr
	.endm
	LOOP	60
	.purgem	body
	.macro	body
	moveq	#64, %d0
	.word	0xA11E, 0xA01F
	.endm
	LOOP	75
	.purgem	body
	.macro	body
	pea	box(%pc)
	.word	0xA8A1
	.endm
	LOOP	90
1:	.word	0xA9B4
	bra.s	1b
show:	lea	-600(%a5), %a2			/* d0 as eight hexadecimal digits at the line d5 */
	move.l	%d0, %d4
	move.w	#20, -(%sp)
	move.w	%d5, -(%sp)
	.word	0xA893
	move.b	#8, (%a2)
	moveq	#8, %d3
2:	moveq	#15, %d1
	and.b	%d4, %d1
	move.b	digits(%pc, %d1.w), 0(%a2, %d3.w)
	lsr.l	#4, %d4
	subq.w	#1, %d3
	bne.s	2b
	move.l	%a2, -(%sp)
	.word	0xA884
	rts
digits:	.ascii	"0123456789ABCDEF"
rect:	.word	60, 120, 200, 520
box:	.word	20, 200, 80, 300
title:	.byte	5
	.ascii	"Calls"
	.balign	2
