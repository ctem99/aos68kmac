/* macfloppy.device: device skeleton (RomTag, RTF_AUTOINIT, the six device vectors) around macfloppy.c, and the
 * call into supervisor mode at interrupt level 7 in which swim2.c works.
 * Layout: exec/libraries.i (struct Library), exec/resident.i (struct Resident), exec/io.i. */
	.equ	LN_TYPE, 8
	.equ	LN_NAME, 10
	.equ	LIB_FLAGS, 14
	.equ	LIB_VERSION, 20
	.equ	LIB_REVISION, 22
	.equ	LIB_IDSTRING, 24
	.equ	mf_SegList, 34
	.equ	mf_SIZEOF, 38
	.equ	VERSION, 1
	.equ	REVISION, 0

	.section .head, "ax"
	moveq	#-1, %d0		/* not an executable */
	rts
romtag:
	.word	0x4AFC
	.long	romtag
	.long	endcode
	.byte	0x80			/* RTF_AUTOINIT */
	.byte	VERSION
	.byte	3			/* NT_DEVICE */
	.byte	0
	.long	devname
	.long	idstring
	.long	inittable
	.globl	devname
devname:  .asciz "macfloppy.device"
	.ascii	"$VER: "
idstring: .asciz "macfloppy.device 1.0 (25.12.2026)\r\n"
	.even
inittable:
	.long	mf_SIZEOF
	.long	functable
	.long	0
	.long	initroutine
functable:
	.long	dev_open, dev_close, dev_expunge, dev_null, dev_beginio, dev_abortio
	.long	-1

initroutine:				/* d0 = base, a0 = segment list, a6 = exec */
	move.l	%d0, %a1
	move.b	#3, LN_TYPE(%a1)
	move.l	#devname, LN_NAME(%a1)
	move.b	#6, LIB_FLAGS(%a1)	/* LIBF_SUMUSED | LIBF_CHANGED */
	move.w	#VERSION, LIB_VERSION(%a1)
	move.w	#REVISION, LIB_REVISION(%a1)
	move.l	#idstring, LIB_IDSTRING(%a1)
	move.l	%a0, mf_SegList(%a1)
	rts

dev_open:				/* a6 device, a1 ioreq, d0 unit, d1 flags */
	movem.l	%d2-%d7/%a2-%a6, -(%sp)
	move.l	%d0, -(%sp)
	move.l	%a1, -(%sp)
	move.l	%a6, -(%sp)
	jsr	mf_open
	lea	12(%sp), %sp
	movem.l	(%sp)+, %d2-%d7/%a2-%a6
	rts
dev_close:				/* a6 device, a1 ioreq; returns 0: nothing to unload */
	movem.l	%d2-%d7/%a2-%a6, -(%sp)
	move.l	%a1, -(%sp)
	move.l	%a6, -(%sp)
	jsr	mf_close
	addq.l	#8, %sp
	movem.l	(%sp)+, %d2-%d7/%a2-%a6
	moveq	#0, %d0
	rts
dev_expunge:				/* a6 device; d0 = the segment list once it can be unloaded, else 0 */
	movem.l	%d2-%d7/%a2-%a6, -(%sp)
	move.l	%a6, -(%sp)
	jsr	mf_expunge
	addq.l	#4, %sp
	movem.l	(%sp)+, %d2-%d7/%a2-%a6
	rts
dev_null:
	moveq	#0, %d0
	rts
dev_beginio:				/* a6 device, a1 ioreq */
	movem.l	%d0-%d7/%a0-%a6, -(%sp)
	move.l	%a1, -(%sp)
	jsr	mf_beginio
	addq.l	#4, %sp
	movem.l	(%sp)+, %d0-%d7/%a0-%a6
	rts
dev_abortio:				/* a6 device, a1 ioreq; d0 = 0 when the request was found */
	movem.l	%d1-%d7/%a0-%a6, -(%sp)
	move.l	%a1, -(%sp)
	jsr	mf_abortio
	addq.l	#4, %sp
	movem.l	(%sp)+, %d1-%d7/%a0-%a6
	rts

/* u32 lvo_call(u32 base, s32 lvo, u32 *regs): regs = d0, d1, a0, a1, a2, a3 */
	.globl	lvo_call
lvo_call:
	movem.l	%d2-%d7/%a2-%a6, -(%sp)		/* 44 bytes */
	move.l	48(%sp), %a6
	move.l	52(%sp), %d2
	move.l	56(%sp), %a4
	movem.l	(%a4), %d0-%d1/%a0-%a3
	jsr	0(%a6, %d2.l)
	movem.l	(%sp)+, %d2-%d7/%a2-%a6
	rts

/* u32 super_call(u32 (*fn)(u32), u32 arg): fn(arg) in supervisor mode at interrupt level 7, called from a task
 * in user mode (exec Supervisor, LVO -30: a5 = the routine, ended by RTE, which gives the old level back) */
	.globl	super_call
super_call:
	movem.l	%d2-%d7/%a2-%a6, -(%sp)		/* 44 bytes */
	move.l	48(%sp), %a4
	move.l	52(%sp), %d5
	move.l	4.w, %a6
	lea	super_level7(%pc), %a5
	jsr	-30(%a6)
	movem.l	(%sp)+, %d2-%d7/%a2-%a6
	rts
super_level7:
	ori.w	#0x0700, %sr
	move.l	%d5, -(%sp)
	jsr	(%a4)
	addq.l	#4, %sp
	rte

/* unit task entry (AddTask initial PC); mf_task returns when it could not start, the task ends then */
	.globl	task_entry
task_entry:
	jsr	mf_task
	rts
