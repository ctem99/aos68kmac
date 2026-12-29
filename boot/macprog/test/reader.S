/* A Mac program that measures how fast the start volume is read: 8 MB from its disk driver in pieces of 4 KB, one behind the other, and again; then 4 MB in pieces of
 * 32 KB further on. The three times in Ticks go into the file Speed on Documents (drive 20). mkapp.py makes the application of it.
 * Inside Macintosh: Files, "Volume Control Blocks" (vcbDRefNum, vcbDrvNum); Devices, "Low-Level Device Manager Routines". */
	.text
	.globl	start
start:
	pea	-4(%a5)
	.word	0xA86E, 0xA8FE, 0xA912, 0xA930, 0xA9CC, 0xA850
	move.l	#32768, %d0
	.word	0xA11E				/* NewPtr */
	move.l	%a0, %a4
	lea	-400(%a5), %a3
	move.w	#180, %d5
0:	bsr.w	event
	dbra	%d5, 0b
	move.l	0x358.w, %a2			/* VCBQHdr: the first volume is the start volume */
	lea	-300(%a5), %a1
	move.l	#4096, %d3
	moveq	#0, %d6
	move.l	#8388608, %d7
	bsr.w	run
	move.l	%d0, (%a1)+
	moveq	#0, %d6
	move.l	#8388608, %d7
	bsr.w	run
	move.l	%d0, (%a1)+
	move.l	#32768, %d3
	move.l	#16777216, %d6
	move.l	#20971520, %d7
	bsr.w	run
	move.l	%d0, (%a1)+
	bsr.w	block
	.word	0xA008				/* Create */
	bsr.w	block
	move.b	#3, 27(%a0)
	.word	0xA000				/* Open */
	lea	-300(%a5), %a1
	move.l	%a1, 32(%a3)
	move.l	#12, 36(%a3)
	clr.w	44(%a3)
	clr.l	46(%a3)
	move.l	%a3, %a0
	.word	0xA003				/* Write */
	.word	0xA001				/* Close */
2:	bsr.w	event
	bra.s	2b
/* from d6 up to d7 in pieces of d3: d0 the Ticks */
run:	move.l	0x16A.w, %d4
1:	move.l	%a3, %a0
	clr.l	12(%a0)
	move.w	72(%a2), 22(%a0)
	move.w	74(%a2), 24(%a0)
	move.l	%a4, 32(%a0)
	move.l	%d3, 36(%a0)
	move.w	#1, 44(%a0)			/* fsFromStart */
	move.l	%d6, 46(%a0)
	.word	0xA002				/* Read */
	add.l	%d3, %d6
	cmp.l	%d7, %d6
	bcs.s	1b
	move.l	0x16A.w, %d0
	sub.l	%d4, %d0
	rts
block:	move.l	%a3, %a0
	moveq	#19, %d0
3:	clr.l	(%a0)+
	dbra	%d0, 3b
	move.l	%a3, %a0
	lea	name(%pc), %a1
	move.l	%a1, 18(%a0)
	move.w	#20, 22(%a0)
	rts
event:	subq.l	#2, %sp
	move.w	#-1, -(%sp)
	pea	-200(%a5)
	.word	0xA970				/* GetNextEvent */
	addq.l	#2, %sp
	rts
name:	.byte	5
	.ascii	"Speed"
	.balign	2
