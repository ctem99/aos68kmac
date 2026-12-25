/* macsound.audio, the AHI driver for the Mac's sound chip: library skeleton (RomTag, RTF_AUTOINIT, the vectors of
 * an AHI driver) around driver.c. Order of the vectors: clib/ahi_sub_protos.h; their registers: ahi_sub.doc.
 * Layout: exec/libraries.i (struct Library), exec/resident.i (struct Resident). */
	.equ	LN_TYPE, 8
	.equ	LN_NAME, 10
	.equ	LIB_FLAGS, 14
	.equ	LIB_VERSION, 20
	.equ	LIB_REVISION, 22
	.equ	LIB_IDSTRING, 24
	.equ	LIB_OPENCNT, 32
	.equ	drv_SegList, 34
	.equ	drv_SIZEOF, 38
	.equ	_LVODisable, -120
	.equ	_LVOEnable, -126
	.equ	VERSION, 4		/* PreTimer and PostTimer are AHI 4's (ahi_sub.doc) */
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
	.byte	9			/* NT_LIBRARY */
	.byte	0
	.long	libname
	.long	idstring
	.long	inittable
libname:  .asciz "macsound.audio"
	.ascii	"$VER: "
	.globl	idstring
idstring: .asciz "macsound.audio 4.0 (25.12.2026)\r\n"
	.even
inittable:
	.long	drv_SIZEOF
	.long	functable
	.long	0
	.long	initroutine
functable:
	.long	lib_open, lib_close, lib_null, lib_null
	.long	AllocAudio, FreeAudio, AudioDisable, AudioEnable, Start, Update, Stop
	.long	unknown, unknown, unknown, unknown, unknown, unknown	/* SetVol, SetFreq, SetSound, SetEffect, LoadSound, UnloadSound */
	.long	GetAttr, HardwareControl
	.long	-1

initroutine:				/* d0 = base, a0 = segment list, a6 = exec */
	move.l	%d0, %a1
	move.b	#9, LN_TYPE(%a1)
	move.l	#libname, LN_NAME(%a1)
	move.b	#6, LIB_FLAGS(%a1)	/* LIBF_SUMUSED | LIBF_CHANGED */
	move.w	#VERSION, LIB_VERSION(%a1)
	move.w	#REVISION, LIB_REVISION(%a1)
	move.l	#idstring, LIB_IDSTRING(%a1)
	move.l	%a0, drv_SegList(%a1)
	rts

lib_open:				/* a6 library */
	addq.w	#1, LIB_OPENCNT(%a6)
	move.l	%a6, %d0
	rts
lib_close:
	subq.w	#1, LIB_OPENCNT(%a6)
lib_null:				/* Expunge: never unloaded, the mixer's slot may name it */
	moveq	#0, %d0
	rts
unknown:				/* AHIS_UNKNOWN: the mixing routines do it */
	moveq	#-1, %d0
	rts

	/* a C function with registers as its arguments, the last pushed first */
	.macro	glue name, func, bytes, args:vararg
\name:
	movem.l	%d2-%d7/%a2-%a6, -(%sp)
	.irp	r, \args
	move.l	\r, -(%sp)
	.endr
	jsr	\func
	lea	\bytes(%sp), %sp
	movem.l	(%sp)+, %d2-%d7/%a2-%a6
	rts
	.endm
	glue	AllocAudio, drv_alloc, 4, %a2
	glue	FreeAudio, drv_free, 4, %a2
	glue	Start, drv_start, 8, %a2, %d0
	glue	Stop, drv_stop, 4, %d0
	glue	GetAttr, drv_getattr, 16, %a2, %d2, %d1, %d0
	glue	HardwareControl, drv_control, 8, %d1, %d0

Update:					/* the number of samples is read at every pass */
	rts
AudioDisable:				/* all registers preserved */
	movem.l	%d0-%d1/%a0-%a1/%a6, -(%sp)
	move.l	4.w, %a6
	jsr	_LVODisable(%a6)
	bra.s	1f
AudioEnable:
	movem.l	%d0-%d1/%a0-%a1/%a6, -(%sp)
	move.l	4.w, %a6
	jsr	_LVOEnable(%a6)
1:	movem.l	(%sp)+, %d0-%d1/%a0-%a1/%a6
	rts

/* a server of the vertical blank: d2-d7/a2-a4 preserved, Z set (exec.doc AddIntServer) */
	.globl	vblank_entry
vblank_entry:
	jsr	drv_vblank
	moveq	#0, %d0
	rts

/* the timer's reply, or drv_vblank, as a software interrupt (exec.doc Cause: a6 is preserved) */
	.globl	softint_entry
softint_entry:
	movem.l	%d2-%d7/%a2-%a6, -(%sp)
	jsr	drv_pass
	movem.l	(%sp)+, %d2-%d7/%a2-%a6
	rts

/* u32 lvo_call(u32 base, s32 lvo, u32 *regs): regs = d0, d1, a0, a1 */
	.globl	lvo_call
lvo_call:
	movem.l	%d2-%d7/%a2-%a6, -(%sp)		/* 44 bytes */
	move.l	48(%sp), %a6
	move.l	52(%sp), %d2
	move.l	56(%sp), %a4
	movem.l	(%a4), %d0-%d1/%a0-%a1
	jsr	0(%a6, %d2.l)
	movem.l	(%sp)+, %d2-%d7/%a2-%a6
	rts

/* void hook_call(u32 hook, struct ctrl *c, void *msg): utility/hooks.h struct Hook, h_Entry at 8 */
	.globl	hook_call
hook_call:
	movem.l	%d2-%d7/%a2-%a6, -(%sp)
	move.l	48(%sp), %a0
	move.l	52(%sp), %a2
	move.l	56(%sp), %a1
	move.l	8(%a0), %a3
	jsr	(%a3)
	movem.l	(%sp)+, %d2-%d7/%a2-%a6
	rts

/* u32 ctrl_call(u32 func, struct ctrl *c): PreTimer, PostTimer */
	.globl	ctrl_call
ctrl_call:
	movem.l	%d2-%d7/%a2-%a6, -(%sp)
	move.l	48(%sp), %a0
	move.l	52(%sp), %a2
	jsr	(%a0)
	movem.l	(%sp)+, %d2-%d7/%a2-%a6
	rts
