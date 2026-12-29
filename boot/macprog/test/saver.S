/* A Mac program that saves without an end: files F0 to F? on the drive DRV, each thrown away and written anew, 10 to 50 KB, every long of a file its count. For
 * checks that a stop at any moment leaves whole files (Inside Macintosh: Files, "Low-Level File Access Routines"). Every fourth file no event is asked for.
 * mkapp.py makes the application of it. */
#ifndef DRV
#define DRV 20
#endif
	.text
	.globl	start
start:
	pea	-4(%a5)
	.word	0xA86E, 0xA8FE, 0xA912, 0xA930, 0xA9CC, 0xA850
	move.l	#52000, %d0
	.word	0xA11E				/* NewPtr */
	move.l	%a0, %a4
	lea	-400(%a5), %a3			/* the parameter block */
	lea	-300(%a5), %a2			/* the name */
	moveq	#0, %d6
	moveq	#120, %d5			/* two seconds of events first: the volumes are mounted meanwhile */
0:	bsr.w	event
	dbra	%d5, 0b
1:	move.w	#0x0246, (%a2)			/* the name: a length and "F?" */
	moveq	#15, %d0
	and.l	%d6, %d0
	add.b	#'A', %d0
	move.b	%d0, 2(%a2)
	move.l	%d6, %d0
	divu	#5, %d0
	swap	%d0
	addq.w	#1, %d0
	mulu	#10240, %d0
	move.l	%d0, %d4			/* the size */
	move.l	%a4, %a0
	lsr.l	#2, %d0
2:	move.l	%d6, (%a0)+
	subq.l	#1, %d0
	bne.s	2b
	bsr.w	block
	.word	0xA009				/* Delete */
	bsr.w	block
	.word	0xA008				/* Create */
	bsr.w	block
	move.b	#3, 27(%a0)
	.word	0xA000				/* Open */
	tst.w	%d0
	bne.s	4f
	move.w	24(%a3), %d7
	move.l	%a4, 32(%a3)
	move.l	%d4, 36(%a3)
	clr.w	44(%a3)
	clr.l	46(%a3)
	.word	0xA003				/* Write */
	.word	0xA001				/* Close */
4:	moveq	#3, %d0
	and.l	%d6, %d0
	addq.l	#1, %d6
	cmp.l	#3, %d0
	beq.s	1b
	moveq	#40, %d5
5:	bsr.w	event
	dbra	%d5, 5b
	bra.s	1b
block:	move.l	%a3, %a0
	moveq	#19, %d0
3:	clr.l	(%a0)+
	dbra	%d0, 3b
	move.l	%a3, %a0
	move.l	%a2, 18(%a0)
	move.w	#DRV, 22(%a0)
	rts
event:	subq.l	#2, %sp
	move.w	#-1, -(%sp)
	pea	-200(%a5)
	.word	0xA970				/* GetNextEvent */
	addq.l	#2, %sp
	rts
