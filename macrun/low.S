/* MacRun, the parts below C: entry, calls of AmigaOS, the Mac task's traps, its address map, the way between the Mac's
 * code and MacRun's.
 * The Mac task runs in user mode; what a Mac program and the Mac's ROM do in supervisor mode is carried out by trap_c
 * (trap.c). exec enters tc_TrapCode in supervisor mode with the vector's number as a long on the exception frame
 * (exec autodoc "Trap handlers"). */
	.section .text.entry,"ax"
	.globl	_start
_start:
	movem.l	%d2-%d7/%a2-%a6, -(%sp)
	move.l	%d0, -(%sp)
	move.l	%a0, -(%sp)
	jsr	mr_main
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

/* tc_Launch, tc_Switch (exec Switch and Dispatch call them in supervisor mode; a3, a4, a6, d2 are kept for them): the
 * Mac's address map in user mode while the Mac task runs, the system's as soon as it does not. Supervisor mode keeps the
 * system's tables, so interrupts and exec's own code see AmigaOS's page 0 at any time. */
	.long	0x4D4D554B
	.globl	mr_launch, mr_switch
mr_launch:
	move.l	%a0, -(%sp)
	lea	mr_mac, %a0
	bra.s	1f
mr_switch:
	move.l	%a0, -(%sp)
	lea	mr_sys, %a0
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
	addq.l	#1, mr_nsw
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
	.globl	mr_trap
mr_trap:
	cmp.l	#10, (%sp)
	bne.s	3f
	addq.l	#4, %sp
	movem.l	%d0/%a0-%a1, -(%sp)		/* the frame: 12(sp) SR, 14(sp) PC, 18(sp) format and offset */
	move.l	14(%sp), %a0
	move.w	mr_ri, %d0			/* the last 256 A-line words' places */
	addq.w	#4, %d0
	and.w	#1023, %d0
	move.w	%d0, mr_ri
	lea	mr_ring, %a1
	move.l	%a0, 0(%a1, %d0.w)
	addq.l	#1, mr_nal
	move.l	%usp, %a1
	cmp.l	#0x2100, %a1
	bcs.s	2f
	move.w	#0x0028, -(%a1)
	move.l	%a0, -(%a1)
	move.w	12(%sp), -(%a1)
	move.b	mr_srh, (%a1)
	move.l	%a1, %usp
	move.l	mr_low, %a1
	move.l	0x28(%a1), 14(%sp)
	and.b	#0x3F, 12(%sp)
	movem.l	(%sp)+, %d0/%a0-%a1
	rte
2:	movem.l	(%sp)+, %d0/%a0-%a1		/* a stack in low memory: trap_c */
	pea	10.w
3:	movem.l	%d0-%d7/%a0-%a6, mr_regs
	move.l	%usp, %a0
	move.l	%a0, mr_regs+60
	lea	4(%sp), %a0
	move.l	%a0, -(%sp)
	move.l	4(%sp), -(%sp)
	jsr	trap_c
	addq.l	#8, %sp
	move.l	mr_regs+60, %a0
	move.l	%a0, %usp
	movem.l	mr_regs, %d0-%d7/%a0-%a6
	addq.l	#4, %sp
	rte

/* tc_ExceptCode: the signal of the tick. exec enters it in user mode on the Mac task's stack with the task's registers put
 * away below. The Mac's interrupt is taken here when its interrupt mask lets it in and the task is in the Mac's code,
 * else at the end of what holds it (trap_c). d0: the signals that may raise it again. */
	.globl	mr_except
mr_except:
	move.l	%d0, -(%sp)
	st	mr_pend
	tst.b	mr_host
	bne.s	1f
	move.b	mr_srh, %d0
	and.b	#7, %d0
	bne.s	1f
	.word	0x71FE				/* trap_c: the interrupt's frame; its RTE comes back here */
1:	move.l	(%sp)+, %d0
	rts

/* A gate word ($71nn in the ROM's copy or a driver): trap_c has set mr_host, put the PC behind the word and the word on the Mac's stack
 * and goes on here. gate_c runs on MacRun's stack; it may change the registers. $71FF: trap_c restores them. */
	.globl	mr_gate
mr_gate:
	movem.l	%d0-%d7/%a0-%a6, -(%sp)
	move.l	%sp, %a0
	move.l	mr_hsp, %sp
	move.l	%a0, -(%sp)
	jsr	gate_c
	move.l	(%sp)+, %sp
	.word	0x71FF

/* void mac_jsr(u32 r[16], u32 pc): from gate_c, a routine of the Mac's with d0-a6 from r, back into r; r[15] the Mac's sp */
	.globl	mac_jsr
mac_jsr:
	movem.l	%d2-%d7/%a2-%a6, -(%sp)
	move.l	48(%sp), %a0
	move.l	52(%sp), %a1
	move.l	mr_hsp, -(%sp)
	move.l	%a0, -(%sp)
	move.l	%sp, mr_hsp
	move.l	60(%a0), %sp
	pea	1f(%pc)
	move.l	%a1, -(%sp)
	movem.l	(%a0), %d0-%d7/%a0-%a6
	clr.b	mr_host
	rts
1:	st	mr_host
	movem.l	%d0-%d7/%a0-%a6, mr_jr
	move.l	mr_hsp, %sp
	move.l	(%sp)+, %a0
	move.l	(%sp)+, mr_hsp
	lea	mr_jr, %a1
	moveq	#14, %d0
2:	move.l	(%a1)+, (%a0)+
	dbra	%d0, 2b
	movem.l	(%sp)+, %d2-%d7/%a2-%a6
	rts

	.globl	do_fsave, do_frest
do_fsave:			/* do_fsave(buf), do_frest(buf): supervisor mode */
	move.l	4(%sp), %a0
	fsave	(%a0)
	rts
do_frest:
	move.l	4(%sp), %a0
	frestore (%a0)
	rts

/* the Mac task's first instructions: registers and stack from mr_first, then the ROM */
	.globl	mac_entry
mac_entry:
	move.l	mr_first+60, %sp
	move.l	mr_first+64, -(%sp)
	movem.l	mr_first, %d0-%d7/%a0-%a6
	rts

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

	DRIVER	drv_disk, 0x4F00, 0x10, ".MacRunDisk"
	DRIVER	drv_video, 0x4C00, 0x20, ".Display_MacRun"

	.bss
	.balign	4
	.globl	mr_regs, mr_sys, mr_mac, mr_low, mr_hsp, mr_first, mr_ring, mr_nal, mr_nsw, mr_jr, mr_ri, mr_srh, mr_pend, mr_host
mr_regs:	.space	64
mr_jr:		.space	64
mr_first:	.space	72
mr_sys:		.space	20
mr_mac:		.space	20
mr_low:		.space	4
mr_hsp:		.space	4
mr_nal:		.space	4
mr_nsw:		.space	4
mr_ring:	.space	1024
mr_ri:		.space	2
mr_srh:		.space	1			/* the upper byte of the Mac's status register: S and the interrupt mask */
mr_pend:	.space	1
mr_host:	.space	1
	.balign	4
