/* What the Mac's code enters of the drivers and of ADBOp; the rest is behind the gates (disk.c, video.c, adb.c). */
	.text
/* Drivers as the Mac's Device Manager calls them (Inside Macintosh: Devices, "Writing a Device Driver"): a0 the parameter block,
 * a1 the device control entry; d0 the result; a queued call ends through JIODone ($8FC). */
	.macro	DRIVER name, flags, gate, pname
	.balign	4
	.globl	\name
\name:	.word	\flags, 0, 0, 0
	.word	10f-\name, 11f-\name, 12f-\name, 13f-\name, 14f-\name
	.byte	15f-16f
16:	.ascii	"\pname"
15:	.balign	2
	.word	1
10:	.word	0x7100+\gate			/* Open */
	rts
11:	.word	0x7101+\gate			/* Prime */
	bra.s	20f
12:	.word	0x7102+\gate			/* Control */
	cmp.w	#1, 26(%a0)			/* KillIO returns at once */
	bne.s	20f
	rts
13:	.word	0x7103+\gate			/* Status */
	bra.s	20f
14:	moveq	#0, %d0				/* Close */
	rts
20:	move.w	6(%a0), %d1
	btst	#9, %d1				/* noQueueBit */
	bne.s	21f
	move.l	0x8FC.w, -(%sp)
	rts
21:	tst.w	%d0
	ble.s	22f
	clr.w	%d0
22:	move.w	%d0, 16(%a0)
	rts
	.balign	4
	.globl	\name\()_end
\name\()_end:
	.endm

/* ADBOp ($A07C; Inside Macintosh: Devices, "ADB Manager Reference"): d0 the command, a0 the address of {buffer, completion routine,
 * optional data}. The answer is there at once (the gate), so the completion routine is called before the return */
	.globl	mp_adbop
mp_adbop:
	movem.l	%d0-%d3/%a0-%a3, -(%sp)
	.word	0x7160
	move.l	%a1, %d3
	beq.s	1f
	jsr	(%a1)
1:	movem.l	(%sp)+, %d0-%d3/%a0-%a3
	moveq	#0, %d0
	rts

	DRIVER	drv_disk, 0x4F00, 0x10, ".AmigaDisk"
	DRIVER	drv_video, 0x4C00, 0x20, ".AmigaDisplay"
