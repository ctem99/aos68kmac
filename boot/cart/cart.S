/* aos68kmac Mac cartridge: "virtual ECS v0" (docs/cartridge.md "Principles").
 * In RAM at $F00000 = CART_LOWER; stock Kickstart 3.1 (40.068 A1200; 40.068 A4000 or 40.063) at $F80000.
 * File-grounded constants:
 *  - DIAG_CART $1111, INITOFFSET 2, CART bounds: exec/romconstants.i, constants.i
 *  - struct Resident layout, RTC_MATCHWORD $4AFC, RTF_COLDSTART 1: exec/resident.h
 *  - REGSAVE = movem.l d0/d1/a0/a1/a5/a6,-(sp); IFINT = movem.l IV(a6),a1/a5; move.l a6,-(sp);
 *    pea _LVOExitIntr(a6); jmp (a5): exec/interrupts.asm 190-235
 *  - _LVOExitIntr = -36 (exec_lib.sfd via sfd_lvo.py); IntVects at ExecBase+$54, IV_SIZE 12
 *    (exec/execbase.i, interrupts.i); INTB_PORTS 3, INTB_VERTB 5, INTB_EXTER 13 (hardware/intbits.i)
 *  - VIA1 $50F00000, regs every $200: T1CL $800, IFR $1A00 (Linux asm/mac_via.h)
 *  - qemu q800 after reset is in GLUE "A/UX mode": VIA1 -> IPL 6 (hw/m68k/q800-glue.c)
 */
	.equ	VIA1,     0x50F00000
	.equ	vT1CL,    0x0800
	.equ	vIFR,     0x1A00
	.equ	CUSTOM,   0x00DFF000
	.equ	LVOExitIntr, -36

	.section .cart, "awx"
	.globl	cart_start
cart_start:
	.word	0x1111
	jmp	cart_early
	.org	cart_start + 8
aros_putc_slot:				/* $F00008: the AROS ROM's DebugPutChar jumps here (stage2.c aros_fix) */
	jmp	aros_putc
icr_stubs_slot:				/* $F0000E: the ICR read-clear stubs (icr_stubs_a, icr_stubs_b behind it) for the */
	.long	icr_stubs_a		/* AROS ROM's two ICR reads (stage2.S aicr_d0, aicr_d1) */
ks_data_slot:				/* $F00012: the ROM data area, zeros in cart.bin, filled at image time from the ROM */
	.long	ks_data, ks_data_end	/* (mkimage.py cart_rom_data; vecs.c struct ks_data; link.ld) */

	.even
romtag:
	.word	0x4AFC
	.long	romtag
	.long	romtag_end		/* exec resumes its ROM scan here, so the next RomTag is found */
	.byte	1		/* RTF_COLDSTART */
	.byte	40
	.byte	0		/* NT_UNKNOWN */
	.byte	90		/* after exec setup, before graphics (65) */
	.long	rt_name
	.long	rt_id
	.long	rt_init

romtag_end:

	.even
scsitag:
	.word	0x4AFC
	.long	scsitag
	.long	scsitag_end
	.byte	1		/* RTF_COLDSTART */
	.byte	40
	.byte	3		/* NT_DEVICE */
	.byte	10		/* like Kickstart's scsi.device: after expansion (110), before strap (-60) */
	.long	scsi_name
	.long	scsi_id
	.long	scsi_rtinit
scsitag_end:
scsi_name: .asciz "macscsi.device"
scsi_id:   .asciz "macscsi.device 40.2 (30.11.2026)\r\n"
	.even
scsi_rtinit:
	movem.l	%d2-%d7/%a2-%a6, -(%sp)
	jsr	scsi_init
	movem.l	(%sp)+, %d2-%d7/%a2-%a6
	moveq	#0, %d0
	rts

rt_name: .asciz	"machw"
rt_id:	 .asciz	"machw 0.3 (30.11.2026)\r\n"
	.even

cart_early:
	move.w	#0x2700, %sr		/* IPL 7, as the loader enters for a cold boot: a ColdReboot gets here at
					 * its caller's level, and a VIA1 tick inside vecs_early ran on half-reset
					 * cartridge state (cart_state) and exec's 1 KB TEMP_SUP_STACK */
	movem.l	%d0-%d1/%a0-%a1, -(%sp)
	jsr	vecs_early
	movem.l	(%sp)+, %d0-%d1/%a0-%a1
	jmp	(%a5)

rt_init:
	movem.l	%d2-%d7/%a2-%a6, -(%sp)
	jsr	vecs_init
	movem.l	(%sp)+, %d2-%d7/%a2-%a6
	moveq	#0, %d0
	rts

/* Own interrupt stack: the handlers below run their C code on istack (vbr.c), not on the stack of
 * the interrupted code. A program that took the machine over keeps its supervisor stack where it
 * wants (Laser Squad: at $690, below its own code at $400); the C code of a VIA1 tick (renderer,
 * floppy DMA, diagnostics) needs hundreds of bytes and wrote over that program. ISTACKM tmp: sp moves to
 * istack unless it is there already (nested), the old sp is pushed there; "move.l (%sp), %sp" goes back. The old sp
 * goes through the long tmp, one per handler or for several that enter at IPL 7 alike (a handler of another level may
 * take over only before the handler's first instruction). The handlers keep their saved registers on istack, so that only
 * the exception frame goes on the interrupted stack: a program that points sp at its data (Turrican 3's sound mixer
 * at IPL 4: sp on a volume table, its saved sp 148 bytes below the table, its level 6 handler
 * using 80 of them) has room for no more than the hardware would put there. The access fault
 * frame (format 7, 60 bytes; M68040 User's Manual 8.4.6) is already more than a 68000 stacks. */
.macro ISTACKM tmp, slot
#ifndef RELEASE
	bset	#0, ist_busy + \slot
	beq.s	6f
	addq.l	#1, ist_reent + 4 * \slot
6:
#endif
	move.l	%sp, \tmp
	cmp.l	#istack, %sp
	blo.s	8f
	cmp.l	#istack + ISTACK_SIZE, %sp
	bls.s	9f
8:	lea	istack + ISTACK_SIZE, %sp
9:	move.l	\tmp, -(%sp)
#ifndef RELEASE
	bclr	#0, ist_busy + \slot
#endif
.endm
/* Nesting counter per ISTACKM slot (development builds): ist_busy[slot] is set from
 * before the save into the slot to after the push of its value, ist_reent[slot] counts the entries that found it
 * set, that is a nested entry of the same handler that overwrote the slot before the outer one pushed it (slots:
 * 0 l6_sp, 1 acc_sp, 2 trace_sp, 3 scc_sp, 4 al_sp, 5 exc_sp of exc_hook and macirq_hook). The handlers below
 * cannot do that: each raises the IPL to 7 at its first instruction or is entered at its level, and no instruction of the window faults; the counter is
 * for new handlers on the shared stack (vbr.c istack_check reports a change, docs/cartridge.md "Interrupt
 * stack"). Below the frame the stack is filled with a pattern and its lowest 64 bytes are a canary (vbr.c). */
	.equ	ISTACK_SIZE, 16384
/* The RAM a program's handler needs below its frame: a chip write in it is an access fault, whose frame is the largest
 * the CPU stacks (format 7, 60 bytes; UM 8.4.6). With less the CPU halts there (UM 7.6.3), so vecs.c exc_report, which
 * has the same number, ends the program with the crash report and the restart instead of entering its handler. Here
 * the end at address 0 alone is looked for */
	.equ	EXC_ROOM, 60
/* FIRSTINSN pc, ipl: an interrupt taken before the first instruction of acc_fault or trace_hook (an
 * exception leaves the IPL where it was, and the CPU takes a pending interrupt at that instruction
 * boundary) counts as IPL 7, the level that instruction sets. Nothing is dispatched into the Amiga
 * level there. Dispatched code would run on the interrupted stack under the 60-byte access fault
 * frame, and its own custom writes would fault before the pending one is emulated. The next tick
 * dispatches what is pending. */
.macro FIRSTINSN pc, ipl
	cmp.l	#acc_fault, \pc
	beq.s	7f
	cmp.l	#trace_hook, \pc
	beq.s	7f
	tst.b	blt + 29			/* a long blit's gap (vecs.c blit_gaps): the program is in its write still */
	bpl.s	8f
7:	moveq	#7, \ipl
8:
.endm

	.globl	l6_handler
l6_handler:
	btst	#0, 7(%sp)			/* a frame of .Lprog */
	bne.w	.Lchain
	ISTACKM	l6_sp, 0			/* interrupted stack: the frame alone (SR 0, PC 2, format/vector 6) */
	movem.l	%d0-%d1/%a0-%a1, -(%sp)		/* istack: 16 | the interrupted sp */
	lea	VIA1, %a0
	move.b	vIFR(%a0), %d0
	btst	#2, %d0			/* VIA1 shift register: ADB byte done */
	beq.s	1f
	movem.l	%d2-%d7/%a2-%a6, -(%sp)
	jsr	adb_sr_int
	movem.l	(%sp)+, %d2-%d7/%a2-%a6
	lea	VIA1, %a0
	move.b	vIFR(%a0), %d0
	btst	#6, %d0
	beq.w	.Lheld
1:	btst	#6, %d0
	beq.w	.Lother
	move.b	vT1CL(%a0), %d1		/* reading T1C-L clears the T1 flag */
	move.l	16(%sp), %a1
	movem.l	%d2-%d7/%a2-%a6, -(%sp)
	move.w	(%a1), %d2			/* fv: the interrupted SR, the format and vector offset */
	swap	%d2
	move.w	6(%a1), %d2
	move.l	2(%a1), %d3
	moveq	#0, %d4
	move.w	(%a1), %d4
	lsr.w	#8, %d4
	and.l	#7, %d4				/* IPL of the interrupted code */
	FIRSTINSN %d3, %d4
	move.l	%d2, -(%sp)
	move.l	%d3, -(%sp)
	move.l	%d4, -(%sp)
	jsr	vecs_service		/* (ipl, pc, fv): d0 = INTREQ bit to dispatch, or -1 */
	lea	12(%sp), %sp
	movem.l	(%sp)+, %d2-%d7/%a2-%a6
	tst.b	sav_req			/* the save key: a save state at this tick (sav.c sav_take) */
	bne.w	.Lsav
.Lsav_back:
	tst.l	%d0
	bmi.w	.Lheld
/* dispatch of INTREQ bit d0 into the Amiga level (disp_sr, disp_vec, disp_prog set): on istack, the
 * saved d0-d1/a0-a1 on top of the interrupted sp, the interrupt frame alone on the interrupted
 * stack; also entered from scc_irq */
	.globl	l6_disp
l6_disp:
	move.w	%d0, disp_bit
	move.l	16(%sp), %a0
	btst	#5, (%a0)			/* supervisor code: in STOP (vecs.c stop_wake)? */
	beq.s	1f
	move.l	%a0, -(%sp)
	jsr	stop_wake
	addq.l	#4, %sp
1:	movem.l	(%sp)+, %d0-%d1/%a0-%a1
	move.l	(%sp), %sp
.Ldisp:
	cmp.w	#EXC_ROOM, %sp			/* no room for the handler: vecs.c exc_report, the restart */
	blo.w	exc_hook
	tst.l	disp_prog
	bne.w	.Lprog
	/* enter exec's dispatch for that bit exactly as exec's DOINT/IFINT would */
	movem.l	%d0/%d1/%a0/%a1/%a5/%a6, -(%sp)	/* REGSAVE */
	move.l	4.w, %a6
	move.w	disp_bit, %d1
	move.w	%d1, %d0
	mulu.w	#12, %d0
	lea	0x54(%a6), %a0
	add.w	%d0, %a0			/* &IntVects[bit] */
	movem.l	(%a0), %a1/%a5			/* IV_DATA, IV_CODE */
	moveq	#1, %d0
	lsl.l	%d1, %d0
	move.l	%d0, %d1			/* d1 = INTF mask, as DOINT leaves it */
	lea	CUSTOM, %a0
	move.l	%a5, %d0
	beq.w	.Lnoserver
	move.l	%a6, -(%sp)
	pea	.Lexit(%pc)
	move.w	disp_sr, %sr			/* run the Amiga handler at its own level, so ticks nest */
	jmp	(%a5)
/* The handler has returned. An interrupt it raised itself by INTREQ (chip.c irq_soft), enabled and above the interrupted
 * code's IPL, is taken now, as the CPU takes it at the RTE, not at the next tick: graphics' blitter interrupt starts the
 * last blit of a queue's node, finds it done and sets BLIT for its end, and the task whose WaitBlit returns gives the
 * node's memory back (bench/copdma queue_phase). Else exec's ExitIntr, at the handler's level */
.Lexit:
	tst.w	irq_soft
	bne.s	.Lexit_soft
.Lexit_go:
	move.l	(%sp), %a6
	jmp	LVOExitIntr(%a6)
.Lexit_soft:
	move.w	%sr, -(%sp)
	move.w	#0x2700, %sr
	moveq	#7, %d0
	and.b	30(%sp), %d0			/* the stacked SR above the SR here, a6 and REGSAVE */
	move.l	%d0, -(%sp)
	jsr	vecs_exit			/* d0 = the bit, or -1 */
	addq.l	#4, %sp
	tst.l	%d0
	bpl.s	.Lexit_disp
	move.w	(%sp)+, %sr
	bra.s	.Lexit_go
.Lexit_disp:
	move.w	%d0, disp_bit
	addq.l	#6, %sp
	movem.l	(%sp)+, %d0/%d1/%a0/%a1/%a5/%a6
	bra.w	.Ldisp
.Lnoserver:
	movem.l	(%sp)+, %d0/%d1/%a0/%a1/%a5/%a6
	rte
/* a program's own handler in the Amiga vector table for this level (vbr.c): entered as the CPU
 * enters an autovector, on the VIA1 frame with its vector offset rewritten ($60 + 4n, format 0),
 * at the level's IPL */
.Lprog:
	move.w	disp_vec, 6(%sp)
	move.l	disp_prog, -(%sp)
	/* a key waits under WHDLoad: its own handler (vecs.c disp_set), which takes the program's stack only ("Bad stack
	 * pointer on entering WHDLoad"). sp is the interrupted one here, whichever handler came: on istack the cartridge
	 * itself was interrupted at the program's IPL (vecs.c c2p_call), and the program's handler is entered as ever */
	tst.l	disp_whd
	beq.s	1f
	cmp.l	#istack, %sp
	blo.s	2f
	cmp.l	#istack + ISTACK_SIZE, %sp
	bls.s	1f
2:	move.l	disp_whd, (%sp)
1:	move.w	disp_sr, %sr
	rts
/* A program's handler that goes on to the vector it read in its level's slot of page 0 before it put itself there: what it
 * read is one of the three entries of the Mac's interrupts (l6_handler, scc_irq, macirq_hook), so it comes there,
 * and means the handler the ROM had in the slot. Its frame tells: .Lprog makes the vector offset odd (vecs.c disp_set), an
 * interrupt of the Mac's writes its own, and RTE does not look at it (M68040 UM 8.4.1) */
.Lchain:
	bclr	#0, 7(%sp)
	subq.l	#4, %sp
	movem.l	%d0/%a0, -(%sp)
	move.w	18(%sp), %d0
	lea	vbr_tab + 4 * 768, %a0		/* vbr_exec_tab (vecs.h) */
	move.l	(%a0, %d0.w), 8(%sp)
	movem.l	(%sp)+, %d0/%a0
	rts
/* sav.c sav_take(r): r = d0-d7/a0-a6 here, d2-d7/a2-a6 the interrupted program's again (vecs_service keeps them),
 * then its d0, d1, a0, a1 and the interrupted sp from above */
.Lsav:
	movem.l	%d0-%d7/%a0-%a6, -(%sp)
	pea	(%sp)
	jsr	sav_take
	addq.l	#4, %sp
	movem.l	(%sp)+, %d0-%d7/%a0-%a6
	bra.w	.Lsav_back
.Lother:
	and.b	#0x7f, %d0
	move.b	%d0, vIFR(%a0)		/* clear any other VIA1 flag (1 bits clear) */
	move.l	16(%sp), %a1		/* counted as unexpected at its level, 1 or 6 (vecs.c irq_unexp) */
	move.w	6(%a1), %d1
	and.w	#0x1c, %d1			/* vector offset $64 or $78: 4 x level */
	lea	irq_unexp, %a1
	addq.l	#1, (%a1, %d1.w)
.Lheld:					/* the end of an interrupt of the Mac's that gave none to the program: in STOP */
	move.l	16(%sp), %a0			/* it goes on standing there (vecs.c stop_hold) */
	btst	#5, (%a0)
	beq.s	.Ldone
	move.l	2(%a0), %a1
	move.w	%a1, %d0
	and.w	#0x0FFC, %d0
	beq.s	1f				/* the word before it lies in another page */
	cmp.w	#0x4E72, -4(%a1)
	bne.s	.Ldone
1:
	move.l	%a0, -(%sp)
	jsr	stop_hold
	addq.l	#4, %sp
.Ldone:
	movem.l	(%sp)+, %d0-%d1/%a0-%a1
	move.l	(%sp), %sp
	rte

/* ICR read-clear stubs (8520 ICR reads clear the flags; RAM cells cannot).
 * The early hook rewrites every "move.b $BFED01.l,Dn" / "move.b $BFDD00.l,Dn" (6 bytes) in the
 * Kickstart image in RAM into "jsr icr_rd_{a,b}_dn.l" (6 bytes). Each stub: read, clear, set CCR
 * like the original MOVE (tst.b), return. */
	.macro	ICRSTUB cia, n
	.globl	icr_rd_\cia\()_d\n
icr_rd_\cia\()_d\n:
	move.l	%a0, -(%sp)
	move.l	cia\cia\()_p, %a0	/* the cell through the cartridge's window (chip.c): with the MMU on */
	move.b	0xD00(%a0), %d\n		/* an access to the CIA pages traps */
	or.b	%d\n, icr_taken_\cia	/* tell vecs.c icr_gone() which flags were consumed */
	clr.b	0xD00(%a0)
	move.l	(%sp)+, %a0
	tst.b	%d\n
	rts
	.endm
	.irp	n, 0,1,2,3,4,5,6,7
	ICRSTUB	a, \n
	.endr
	.irp	n, 0,1,2,3,4,5,6,7
	ICRSTUB	b, \n
	.endr
/* cia.resource's SetICR (vecs.c patch_cia_reads): "move.b $D00(a0),d1; bclr #7,d1", a0 the base of the CIA it asks */
	.globl	icr_rd_x_d1
icr_rd_x_d1:
	cmpa.l	#0x00BFE001, %a0
	beq.s	1f
	jsr	icr_rd_b_d1
	bra.s	2f
1:	jsr	icr_rd_a_d1
2:	bclr	#7, %d1
	rts
/* timer.device's three reads of CIA-A's timer B in d3, d4, d2 (vecs.c patch_cia_reads), the cells' alias page */
	.globl	eclk_rd
eclk_rd:
	move.b	0x00DFD701, %d3
	move.b	0x00DFD601, %d4
	move.b	0x00DFD701, %d2
	rts
/* DISABLE and ENABLE without the write trap (vecs.c patch_intena): Kickstart's "move.w #$4000,$DFF09A"
 * and "move.w #$C000,$DFF09A" (exec/ables.i DISABLE and ENABLE, 8 bytes) become "jsr intena_off.l" or
 * "jsr intena_on.l" and a NOP. The stub clears or sets INTEN in chip.c's intena with one
 * read-modify-write instruction (an interrupt comes before or after it, in user mode too), puts
 * intena into the INTENAR cell and the value into the INTENA cell as custom_write does, and leaves
 * the condition codes as the MOVE does (N = bit 15 of the value, Z, V and C clear, X kept).
 * Interrupts pending at an ENABLE are taken at once, as on an Amiga, where the CPU takes a pending enabled
 * interrupt after the write: the stub's A-line word intena_al takes it into aline_hook, which dispatches it
 * (vecs.c vecs_enable). Left to the next VIA1 tick, a caller that sat in Disable() most of the time was
 * found disabled by nearly every tick: ReadEClock called back to back (its own DISABLE and ENABLE,
 * [V40] kickstart/timer/micro.asm ReadEClockTime) left CIA-A timer B's interrupt pending past the next
 * underflow, timer.device's E-clock count (EClock_Int) missed the period, and the E-clock went back. */
	.globl	intena_off, intena_on
intena_off:
	andi.w	#0xBFFF, intena
	move.l	%a0, -(%sp)
	move.l	cw, %a0
	move.w	intena, 0x1C(%a0)
	move.w	#0x4000, 0x9A(%a0)
	move.l	(%sp)+, %a0
	andi.b	#0xF0, %ccr
	rts
intena_on:
	ori.w	#0x4000, intena
	move.l	%a0, -(%sp)
	move.l	cw, %a0
	move.w	intena, 0x1C(%a0)
	move.w	#0xC000, 0x9A(%a0)
	move.w	intena, %a0
	exg	%d0, %a0
	and.w	intreq, %d0
	and.w	#0x3FFF, %d0			/* an interrupt pending and enabled: Z clear */
	exg	%d0, %a0			/* EXG leaves the condition codes */
	beq.s	1f
	.globl	intena_al
intena_al:
	.word	0xA000				/* aline_hook: dispatched at once when its level is above the IPL */
1:	move.l	(%sp)+, %a0
	andi.b	#0xF0, %ccr
	ori.b	#0x08, %ccr
	rts

/* shr_half: graphics.library's _scramble_colors for a build without it (Kickstart 40.068's AA build; vecs.c
 * patch_shrpoke), called as that routine is: A0 = the words of 4 pens, A1 = 16 words of registers: register (b << 2) | a
 * holds the upper two bits of each gun of pen a and, below them, those of pen b (HRM Appendix C "SuperHires Mode and
 * Denise Color Registers"; newcolorstuff.asm scramble_table gives the same words). A1 goes on by 32 bytes, D0 and D1 are
 * changed, as there. shr_scramble: in place of DefaultPokeColors' two calls: registers 0-15 from pens 0-3 of A6 = the
 * ColorMap's ColorTable, then 16-31 from pens 16-19 (32 bytes on); A0 changes too (the caller sets it after them). */
	.globl	shr_scramble, shr_half
shr_scramble:
	move.l	%a6, %a0
	bsr.s	shr_half
	lea	32(%a6), %a0
shr_half:
	move.l	%d2, -(%sp)
	moveq	#0, %d0				/* register 0-15 */
1:	moveq	#3, %d1
	and.w	%d0, %d1
	move.w	(%a0,%d1.w*2), %d2		/* pen a = n & 3 */
	and.w	#0x0CCC, %d2
	move.w	%d0, %d1
	lsr.w	#2, %d1
	move.w	(%a0,%d1.w*2), %d1		/* pen b = n >> 2 */
	and.w	#0x0CCC, %d1
	lsr.w	#2, %d1
	or.w	%d1, %d2
	move.w	%d2, (%a1)+
	addq.w	#1, %d0
	cmp.w	#16, %d0
	bne.s	1b
	move.l	(%sp)+, %d2
	rts

	.globl	icr_stubs_a, icr_stubs_b
	.even
icr_stubs_a:	.long icr_rd_a_d0, icr_rd_a_d1, icr_rd_a_d2, icr_rd_a_d3, icr_rd_a_d4, icr_rd_a_d5, icr_rd_a_d6, icr_rd_a_d7
icr_stubs_b:	.long icr_rd_b_d0, icr_rd_b_d1, icr_rd_b_d2, icr_rd_b_d3, icr_rd_b_d4, icr_rd_b_d5, icr_rd_b_d6, icr_rd_b_d7

/* Private vector table (vbr.c): slot n of vbr_tab holds vbr_stubs + 10n until the cartridge puts a
 * handler of its own there. A stub jumps to slot n of the Amiga table (vbr_amiga) with the
 * exception frame untouched: a0 is kept, the slot offset is replaced by the handler on the stack. */
	.globl	vbr_stubs
	.even
vbr_stubs:
	.set	vn, 0
	.rept	256
	move.l	#(vn * 4), -(%sp)
	bra.w	vbr_common
	.set	vn, vn + 1
	.endr
vbr_common:
	move.l	%a0, -(%sp)		/* these three first, as they are: bench/hwprobe/snap.c reads the */
	move.l	4(%sp), %a0		/* Amiga table's address from the add */
	add.l	vbr_amiga, %a0
	tst.b	stop_n
	bne.w	6f			/* T1 in the frame of a TRAP behind a STOP (vecs.c stop_wake) */
7:	cmp.w	#EXC_ROOM - 8, %sp	/* no room for the handler (the slot offset and a0 are on the stack): vecs.c */
	blo.s	5f			/* exc_report, the restart */
	tst.l	vbr_amiga
	bne.s	2f
	move.l	%d0, -(%sp)		/* the Amiga table is page 0: a guarded slot has its value in */
	move.l	%a0, %d0		/* vbr_low, at the index vbr_guard[slot] - 1 (vbr.c); a program's */
	lsr.l	#2, %d0			/* own handler stands in the cell itself */
	lea	vbr_guard, %a0
	move.b	(%a0, %d0.l), %d0
	beq.s	1f
	and.l	#0xFF, %d0
	lea	vbr_low - 4, %a0
	move.l	(%a0, %d0.l*4), %d0
	move.l	8(%sp), %a0
	move.l	%d0, 8(%sp)
	move.l	(%a0), %a0		/* the cell: in the cartridge's range its own handler */
	move.l	%a0, %d0
	sub.l	#0x00F00000, %d0
	cmp.l	#cart_end - 0x00F00000, %d0
	bcs.s	4f
	move.l	%a0, 8(%sp)
4:	move.l	(%sp)+, %d0
	move.l	(%sp)+, %a0
	rts
/* Page 0's slot 2 (vbr.c low_cell): an access fault that comes through it comes on a VBR 0 which no search found and no
 * tick has seen; the program's own $78 may keep the ticks away. The CPU goes back to vbr_tab, the tick does the rest */
	.globl	acc_low
acc_low:
	move.l	%d0, -(%sp)
	move.l	#vbr_tab, %d0
	movec	%d0, %vbr
	st	vbr_lost
	move.l	(%sp)+, %d0
	bra.w	acc_fault
1:	move.l	(%sp)+, %d0
	move.l	4(%sp), %a0		/* the slot offset (the Amiga table is at 0) */
2:	move.l	(%a0), 4(%sp)
	move.l	(%sp)+, %a0
	rts
5:	move.l	(%sp)+, %a0
	addq.l	#4, %sp
	bra.w	exc_hook
6:	tst.b	8(%sp)
	bpl.w	7b
	movem.l	%d0-%d1/%a0-%a1, -(%sp)
	pea	24(%sp)
	jsr	stop_trace
	addq.l	#4, %sp
	movem.l	(%sp)+, %d0-%d1/%a0-%a1
	bra.w	7b

/* Privileged helpers for code exec runs in user mode (resident init runs in the exec task, user mode):
 * exec Supervisor() (LVO -30) runs a5 in supervisor mode, d0-d7/a0-a4 pass through, ends with RTE. */
	.globl	super_vbr
super_vbr:			/* void super_vbr(u32 table) */
	move.l	4(%sp), %d0
	movem.l	%a5-%a6, -(%sp)
	move.l	4.w, %a6
	lea	1f(%pc), %a5
	jsr	-30(%a6)
	movem.l	(%sp)+, %a5-%a6
	rts
1:	movec	%d0, %vbr
	rte
	.globl	super_fn
super_fn:			/* u32 super_fn(u32 (*fn)(u32), u32 arg): fn(arg) in supervisor mode */
	move.l	4(%sp), %a0
	move.l	8(%sp), %d0
	movem.l	%a5-%a6, -(%sp)
	move.l	4.w, %a6
	lea	1f(%pc), %a5
	jsr	-30(%a6)
	movem.l	(%sp)+, %a5-%a6
	rts
1:	move.l	%d0, -(%sp)
	jsr	(%a0)
	addq.l	#4, %sp
	rte
	.globl	super_flush
super_flush:			/* void super_flush(void): push and invalidate both caches */
	movem.l	%a5-%a6, -(%sp)
	move.l	4.w, %a6
	lea	1f(%pc), %a5
	jsr	-30(%a6)
	movem.l	(%sp)+, %a5-%a6
	rts
1:	cpusha	%bc
	rte

/* 68040 MMU on (through Supervisor, since resident init runs in user mode):
 * void mmu_on(u32 srp, u32 urp, u32 tt0, u32 tt1): SRP=srp, URP=urp, DTT0=ITT0=tt0, DTT1=ITT1=tt1,
 * TC=$8000 (E, 4K) */
	.globl	mmu_on
mmu_on:
	movem.l	%d2-%d4/%a5-%a6, -(%sp)
	move.l	24(%sp), %d0
	move.l	28(%sp), %d4
	move.l	32(%sp), %d2
	move.l	36(%sp), %d3
	move.l	4.w, %a6
	lea	1f(%pc), %a5
	jsr	-30(%a6)
	movem.l	(%sp)+, %d2-%d4/%a5-%a6
	rts
1:	ori.w	#0x0700, %sr
	cpusha	%bc
	pflusha
	movec	%d4, %urp
	movec	%d0, %srp
	movec	%d2, %dtt0
	movec	%d2, %itt0
	movec	%d3, %dtt1
	movec	%d3, %itt1
	move.l	#0x8000, %d0
	movec	%d0, %tc
	pflusha
	cpusha	%bc		/* push, not only invalidate: DE may already be on (exec CacheControl) */
	nop
	movec	%cacr, %d0	/* data cache on (DE, bit 31) besides the instruction cache (IE, bit 15): */
	and.l	mmu_cacr_and, %d0	/* exec's TypeOfCPU leaves DE off (exceptions.asm 545-549); RAM */
	or.l	mmu_cacr_or, %d0	/* pages copyback or write-through, caches as CPU Caches says */
	movec	%d0, %cacr	/* (chip.c mmu_enable) */
	nop
	rte

/* void mmu_boot(u32 root): translation on the boot tables (../memmap.h: no write protection), the TT
 * registers as memmap.h MM_TT0/MM_TT1. Supervisor mode, IPL 7 (vecs_early). Both table sets map the
 * block alike, and the -kernel bench's first start (MMU off) has the block at its own address, so
 * the code here runs on. */
	.globl	mmu_boot
mmu_boot:
	move.l	4(%sp), %d0
	cpusha	%bc
	nop
	pflusha
	movec	%d0, %urp
	movec	%d0, %srp
	move.l	#0x403FC040, %d1
	movec	%d1, %itt0
	movec	%d1, %dtt0
	move.l	#0x807FC040, %d1
	movec	%d1, %itt1
	movec	%d1, %dtt1
	move.l	#0x8000, %d1
	movec	%d1, %tc
	pflusha
	nop
	rts

/* exec GoAway (MagicResetCode, exceptions.asm 893-899: RESET, JMP to ColdStart), redirected here by
 * vecs.c patch_goaway. IPL 7 first (the Mac's interrupt sources survive RESET), then the data cache
 * pushed and switched off: exec's ColdStart writes its stack before TypeOfCPU (exceptions.asm 507-536)
 * clears CACR and runs CINVA without a push, so with copyback pages a dirty line, a stacked return
 * address included, would be lost. ColdReboot has pushed already (CacheControl(0,-1), exceptions.asm
 * 880-883); CrashReset (Alert dead end) reaches GoAway without it (exceptions.asm 877). RESET and
 * JMP share a longword, as in MagicResetCode. The boot tables (../memmap.h, root in the layout
 * record at $F7FC18) replace the full tables before RESET: exec's ColdStart puts its stack in page 0
 * (TEMP_SUP_STACK) before the cartridge's early hook, and page 0 is write protected in the full
 * tables (chip.c, vbr.c vbr_guard_low). Both map the block alike, so the code here runs on. The
 * boot tables lent to fast RAM are built again first (vecs.c boot_rebuild), on istack: the stack of
 * the caller may lie in the lent pages, and nothing returns here. The Ethernet chip is put into software reset
 * before; whether the RESET instruction resets it on the Quadra is unverified, and qemu's resets nothing
 * (target/m68k/helper.c). The VIA1 tick comes here too, for Ctrl-Amiga-Amiga (adb.c adb_tick). */
	.globl	goaway
	.balignw 4, 0x4E71
	nop				/* the ROM header's start address is goaway (vecs.c vecs_early): RESET code that a program */
	nop				/* has of its own jumps there less 2, onto the ROM's RESET (HRM, MagicResetCode) */
goaway:
	move.w	#0x2700, %sr
	nop
	cpusha	%bc
	nop
	moveq	#0, %d0
	movec	%d0, %cacr
	nop
	lea	istack + ISTACK_SIZE, %sp
goaway_eth:
	move.w	#0x0080, 0x50F0A002	/* SONIC CR = RST: macether.device's receiver writes no more to the RAM */
	nop
goaway_eth_end:
	tst.b	esp_on			/* a SCSI command cut off (scsi.c) left its target on the bus: "Reset SCSI Bus" ($03, NCR */
	beq.s	3f			/* 53C96 data sheet), then 500 ms for the drives as the Mac ROM waits (SCSIMgrNew.a ResetBus): */
	move.b	#3, 0x50F10030		/* 1536 steps of VIA1's T2C-H, each 256 of its clocks (783360 a second) */
	move.w	#1535, %d1
1:	move.b	0x50F01200, %d0
2:	cmp.b	0x50F01200, %d0
	beq.s	2b
	dbf	%d1, 1b
3:
	jsr	boot_rebuild
	move.l	0x00F7FC18, %d0		/* struct mm_rec boot_root */
	movec	%d0, %urp
	movec	%d0, %srp
	pflusha
	nop
	move.l	own_alert, %d0		/* the alert of an exception in the cartridge's handlers (vecs.c exc_report), left as */
	beq.s	1f			/* exec's Alert leaves it for ColdStart: 'HELP' at 0, number and stack pointer at $100 */
	clr.l	own_alert
	move.l	#0x48454C50, 0.w
	move.l	%d0, 0x100.w
	move.l	own_alert + 4, 0x104.w
1:
	jsr	cpu_rom_reset	/* exec's AttnFlags reads as Kickstart has them (m68k.c, CPU Options); on the boot
				 * tables: they map an exec kept in RAM, a program's own need not */
	movea.l	0x00F80004, %a0
	cmp.l	#goaway, %a0
	bne.s	2f			/* a Kickstart image just put there (kickfile/) */
	movea.l	cold_pc, %a0
2:	cmp.w	#0x4E70, -2(%a0)	/* the ROM's RESET, 2 bytes before its start address; the AROS ROM has none there: its start */
	bne.s	4f
	subq.l	#2, %a0
4:
	.balignw 4, 0x4E71
	reset
	jmp	(%a0)

/* access fault (vector 2): custom-page and CIA-page writes are emulated, everything else goes on to
 * the old vector. IPL 7 first: an access fault leaves the IPL where the faulting code had it, and a
 * VIA tick taken inside the handler dispatched Amiga interrupt code (level 3) whose own custom/CIA
 * writes faulted in turn and overwrote the pending trace state (chip.c tracing): the first
 * instruction's trace then arrived unclaimed and exec raised Alert $80000009. RTE restores the SR. */
	.globl	acc_fault, acc_orig
acc_fault:
	ori.w	#0x0700, %sr
	ISTACKM	acc_sp, 1
	movem.l	%d0-%d1/%a0-%a1, -(%sp)
.Lacc_frame:
	move.l	16(%sp), -(%sp)			/* the frame; once a program has touched Akiko's page "bra.w .Lacc_ak" (ak_hook) */
.Lacc_c:
	jsr	acc_fault_c
	addq.l	#4, %sp
	tst.l	%d0
	beq.s	2f
	tst.b	irq_new
	bmi.w	trap_irq
	moveq	#1, %d0
2:
	movem.l	(%sp)+, %d0-%d1/%a0-%a1
	move.l	(%sp), %sp
	beq.s	1f
	rte
1:	jmp	([acc_orig])			/* no push: the frame may end at the last RAM */
	/* a program uses Akiko */
.Lacc_ak:
	move.l	16(%sp), %a0			/* Akiko's page (cd32/akiko.c)? */
	move.l	%a0, trap_fr
	move.l	0x14(%a0), %d0			/* the fault address */
	sub.l	#0x00B80000, %d0
	cmp.l	#0x1000, %d0
	bhs.s	5f
	movem.l	%d2-%d7/%a2-%a6, -(%sp)
	move.l	%sp, %a1
	move.l	%a0, -(%sp)
	move.l	%a1, -(%sp)
	move.l	ak_acc, %a1
	jsr	(%a1)
	addq.l	#8, %sp
	movem.l	(%sp)+, %d2-%d7/%a2-%a6
	tst.l	%d0
	beq.s	5f
	tst.b	irq_new				/* a write-back to INTENA or INTREQ beside Akiko's */
	bmi.w	trap_irq
	movem.l	(%sp)+, %d0-%d1/%a0-%a1
	move.l	(%sp), %sp
	rte
5:	move.l	16(%sp), -(%sp)
	bra.s	.Lacc_c

/* the instruction in acc_fault that sends the faults past Akiko: its address, its long from the first access to Akiko's page
 * on (cd32/akiko.c ak_seen writes it), its long else (chip.c mmu_enable, at every start); then what the module needs to see
 * that first access: acc_orig's address and acc_fault. Where no program touches Akiko, no instruction runs for it */
	.pushsection .data
	.balign	4
	.globl	ak_hook
ak_hook:
	.long	.Lacc_frame
	.word	0x6000, .Lacc_ak - .Lacc_frame - 2
	.long	0x2F2F0010
	.long	acc_orig, acc_fault, prot_w		/* the page of .Lacc_frame is write protected: chip.c prot_w writes there */
	/* An instruction that writes the scratch page in place of a protected one (chip.c void_fault): the protected page may be
	 * one that the handlers lie in, so its descriptor is changed here, before the RTE to the instruction (prot_go), and put
	 * back at its trace or next access fault before trace_hook or acc_fault runs. The sp: the access fault's frame */
prot_go:
	movem.l	%d0/%a0, -(%sp)
	move.l	void_tr, %a0
	move.l	prot_pte, (%a0)
	move.l	void_tr2, %d0
	beq.s	1f
	move.l	%d0, %a0
	move.l	prot_pte, (%a0)
1:	clr.l	prot_pte
	nop
	pflusha
	move.l	#prot_v2, 0x00DFB008
	move.l	#prot_v9, 0x00DFB024
	movem.l	(%sp)+, %d0/%a0
	rte
prot_v2:
	move.l	#acc_fault, -(%sp)
	bra.s	1f
prot_v9:
	move.l	#trace_hook, -(%sp)
1:	ori.w	#0x0700, %sr
	movem.l	%d0/%a0, -(%sp)
	move.l	void_tr, %a0
	move.l	void_old, (%a0)
	move.l	void_tr2, %d0
	beq.s	2f
	move.l	%d0, %a0
	move.l	void_old2, (%a0)
2:	nop
	pflusha
	move.l	#acc_fault, 0x00DFB008
	move.l	#trace_hook, 0x00DFB024
	movem.l	(%sp)+, %d0/%a0
	rts
	.popsection

/* Bus errors that code expects (Linux __ex_table): fix_tab lists {first, end, resume}:
 * a bus error (TEA, SSW ATC = 0) whose stacked PC lies in [first, end) resumes at resume, with the registers as
 * they were at the fault (chip.c fix_fault, which counts it in fix_tea_c). The stacked PC of a read fault is the
 * reading instruction, which has changed no register (RTE would restart it; a read of a serialized page is aborted
 * only by a bus error on that read, M68040 UM 7.7); that of a write fault is the instruction executing when the
 * bus error came, a later one (UM 8.2.1), so a range with writes to a device ends with a NOP, which waits for every
 * pending bus cycle (UM 7.7). Terminated by 0.
 *
 * Pseudo-DMA moves of scsi.c esp_blind through the 53C96's port at $50F10100 (Quadra 800: Linux
 * drivers/scsi/mac_esp.c; qemu hw/m68k/q800.c ESP_PDMA). The port answers with a bus error when the chip has no
 * data (read) or no room (write) within the bus timeout (NetBSD sys/arch/mac68k/obio/esp.c, the comment before
 * esp_quick_dma_go): a target that pauses or changes phase inside a 512-byte block.
 * u8 *pdma_in_l(u8 *dst, u32 n), pdma_in_w: n bytes (a multiple of 4, of 2) from the port into dst by long, word
 * moves; return dst + the bytes moved, all n or those read before the faulted read (a0 as it was before it, as
 * Linux mac_esp.c MAC_ESP_PDMA_LOOP counts them).
 * pdma_out_l(const u8 *src, u32 n), pdma_out_w: n bytes from src to the port; after a bus error the bytes the chip
 * took are its transfer counter's (esp_blind, as mac_esp_send_pdma_cmd does after the FIFO has emptied). */
	.globl	pdma_in_l, pdma_in_w, pdma_out_l, pdma_out_w, fix_tab
	.macro	PDMA_X8 insn
	\insn
	\insn
	\insn
	\insn
	\insn
	\insn
	\insn
	\insn
	.endm
	.macro	PDMA_FN name, sh, insn, sync
\name:
	move.l	4(%sp), %a0
	move.l	8(%sp), %d0
	lea	0x50F10100, %a1
	lsr.l	#\sh, %d0			/* moves */
	moveq	#7, %d1
	and.l	%d0, %d1			/* single moves after the groups */
	lsr.l	#3, %d0				/* groups of 8 */
	bra.s	2f
\name\()_first:
1:	PDMA_X8	"\insn"
2:	dbra	%d0, 1b
	bra.s	4f
3:	\insn
4:	dbra	%d1, 3b
	.ifnb	\sync
	\sync
	.endif
\name\()_end:
	move.l	%a0, %d0
	rts
	.endm
	PDMA_FN	pdma_in_l, 2, "move.l (%a1), (%a0)+"
	PDMA_FN	pdma_in_w, 1, "move.w (%a1), (%a0)+"
	PDMA_FN	pdma_out_l, 2, "move.l (%a0)+, (%a1)", nop
	PDMA_FN	pdma_out_w, 1, "move.w (%a0)+, (%a1)", nop
	.even
fix_tab:
	.long	pdma_in_l_first, pdma_in_l_end, pdma_in_l_end
	.long	pdma_in_w_first, pdma_in_w_end, pdma_in_w_end
	.long	pdma_out_l_first, pdma_out_l_end, pdma_out_l_end
	.long	pdma_out_w_first, pdma_out_w_end, pdma_out_w_end
	.long	goaway_eth, goaway_eth_end, goaway_eth_end	/* a Mac without Ethernet */
	.long	0

/* trace (vector 9): end of a traced write to the custom page or a CIA page (IPL 7 as above). An instruction that the program
 * traces, trapped or not, goes on to its own vector 9 */
	.globl	trace_hook
trace_hook:
	ori.w	#0x0700, %sr
	ISTACKM	trace_sp, 2
	movem.l	%d0-%d1/%a0-%a1, -(%sp)
	move.l	16(%sp), -(%sp)			/* the frame */
	jsr	trace_c
	addq.l	#4, %sp
	cmp.w	#0x0800, trace_ipl		/* T1 or T0: the program traces, too, or alone */
	bhs.s	2f
1:	tst.b	irq_new
	bmi.s	trap_irq
	movem.l	(%sp)+, %d0-%d1/%a0-%a1
	move.l	(%sp), %sp
	rte
2:	clr.l	-(%sp)
	move.l	20(%sp), -(%sp)			/* the frame */
	jsr	trace_give			/* chip.c: the frame that enters the program's vector 9 */
	addq.l	#8, %sp
	subq.l	#1, %d0
	bcs.s	1b
	beq.s	3f
	addq.l	#1, %d0
	move.l	%d0, 16(%sp)
	tst.b	irq_new
	bpl.w	.Ldone
	move.l	%d0, %a0
	move.l	%d0, %a1			/* a frame of format 0 already */
	bra.s	.Ltrap_a1
3:	movem.l	(%sp)+, %d0-%d1/%a0-%a1
	move.l	(%sp), %sp			/* no room for the handler: vecs.c exc_report, the restart */
	bra.w	exc_hook
/* the write of a trap just completed set INTENA or INTREQ bits (chip.c irq_new), or it is the one behind such a write: the interrupt
 * that is due now (vecs.c vecs_enable) is dispatched, its level's frame (format 0, which l6_disp's handlers return with) made of the trap's at that one's end:
 * format 2 (the trace, 12 bytes) or 7 (the access fault, 60) */
trap_irq:
	tst.l	prot_pte
	bne.s	.Lprot
	move.l	16(%sp), %a0			/* the frame */
	lea	4(%a0), %a1
	btst	#6, 6(%a0)
	beq.s	1f
	lea	52(%a0), %a1
	move.b	12(%a0), %d0			/* SSW CP, CU, CT, CM: RTE has more to do with it, the next tick dispatches */
	and.b	#0xF0, %d0
	bne.w	.Ldone
1:
.Ltrap_a1:
	move.l	%a1, -(%sp)
	move.l	%a0, -(%sp)			/* the SR's IPL is 7 while an instruction is let through and traced (chip.c tracing) */
	jsr	vecs_enable
	addq.l	#4, %sp
	move.l	(%sp)+, %a1
	tst.l	%d0
	bmi.w	.Ldone
	move.l	16(%sp), %a0
	move.w	4(%a0), 4(%a1)
	move.l	(%a0), (%a1)
	clr.w	6(%a1)
	move.l	%a1, 16(%sp)
	bra.w	l6_disp
.Lprot:
	movem.l	(%sp)+, %d0-%d1/%a0-%a1
	move.l	(%sp), %sp
	jmp	prot_go

/* Line-A sites (vector 10, docs/cartridge.md "Line-A sites"): a write "move.w/move.l
 * Dn/An/#imm/d16(As),d16(Am)" or "...,abs.l" whose opcode word vbr.c aline_site replaced by an A-line word ($A000-$A7FF;
 * bits 2-0 Am, 6-3 the source register (D0-D7 0-7, A0-A7 8-15), 7 an immediate source, 8 long, 9 abs.l, 10 a d16(As)
 * source with As in bits 5-3, read here in supervisor mode), its
 * extension words kept, is carried out here instead of through the write trap: a format 0 frame of 8 bytes on the
 * interrupted stack instead of the access fault's 60. The stacked PC, the A-line word's address (as
 * bench/hwprobe/speed.c aline_h has it), is looked up in the site set (vbr.c: {pc, A-line word << 16 | the original word} per site in vbr_tab's page, hashed
 * (pc >> 1 ^ pc >> 9) & (AL_N - 1), probed onwards; 0 ends a search, 1 is a removed site); the word at the PC must be
 * the entry's. The operands: the source register from the registers saved here (a7: USP, or the sp before the frame),
 * the immediate and the address from the extension words; the frame's PC steps past them, and N and Z of the
 * stacked SR are set as the MOVE sets them, V and C cleared, X kept. A PC in the Kickstart image ($F80000-$FFFFFF) needs
 * no entry: an A-line word $A000-$A7FF there is one of vecs.c ks_aline's sites. A plain register (chip.c cus_plain) at an even
 * address of the custom page is written through the cells' alias $DFE000, the whole write; one with side effects
 * or of the display goes to cpu_write (a long as two words); any other write to chip.c aline_wb, which completes it as the trap
 * completes a write-back. A site whose word is $A800 (bit 11) is the entry of a program's chunky-to-planar routine
 * (vecs.c c2p_site): vecs.c c2p_call takes the call, then the routine's RTS is carried out
 * here (the return address popped from the program's stack; from supervisor mode the frame moves up by its 4 bytes),
 * every register as it was; a call it does not take goes on at the address it returns (the routine's first
 * instructions elsewhere, then its rest), every register as at the entry. An A-line word that is not a site goes on to exc_hook as it came, at the IPL it came with. IPL 7 from
 * the first instruction, as acc_fault; the registers on istack (ISTACKM, slot 4). */
	.equ	AL_SET, 1024			/* vbr.c AL_SET: the site set's byte offset in vbr_tab */
	.equ	AL_N, 256			/* vbr.c AL_N: entries of 8 bytes */
	.globl	aline_hook
aline_hook:
	ori.w	#0x0700, %sr
	ISTACKM	al_sp, 4
	move.l	(%sp), -(%sp)			/* r[15], the program's a7: set below */
	movem.l	%d0-%d7/%a0-%a6, -(%sp)		/* r[0-14]; 64(sp): the interrupted sp, where the frame is */
	move.l	64(%sp), %a0
	move.l	2(%a0), %d0			/* PC: the A-line word */
	move.l	%d0, %a2
	cmp.l	#intena_al, %d0
	beq.w	.Lal_en
	cmp.l	#0x00F80000, %d0
	bhs.s	.Lal_hi
.Lal_hash:
	cmp.l	#clk_al, %d0
	beq.w	.Lal_clk
	move.l	%d0, %d1
	lsr.l	#1, %d1
	move.l	%d1, %d2
	lsr.l	#8, %d2
	eor.l	%d2, %d1
	lea	vbr_tab + AL_SET, %a1
.Lal_find:
	and.l	#AL_N - 1, %d1
	cmp.l	(%a1, %d1.l*8), %d0
	beq.s	.Lal_hit
	tst.l	(%a1, %d1.l*8)
	beq.w	.Lal_blt
	addq.l	#1, %d1
	bra.s	.Lal_find
.Lal_hi:
	cmp.l	#0x01000000, %d0
	bhs.s	.Lal_hash
	move.w	(%a2)+, %d1			/* Kickstart's sites (vecs.c ks_aline): no entry, any A-line word $A000-$A7FF */
	move.w	%d1, %d2			/* in the image is one (it has none of its own) */
	and.w	#0xF800, %d2
	cmp.w	#0xA000, %d2
	bne.w	.Lal_pass
	bra.s	.Lal_take
.Lal_hit:
	lea	(%a1, %d1.l*8), %a1		/* the entry */
	move.w	(%a2)+, %d1			/* the A-line word; a2: the extension words */
	cmp.w	4(%a1), %d1
	bne.w	.Lal_pass
	btst	#11, %d1			/* $A800: a c2p routine's entry (vecs.c c2p_site; a program's site only) */
	bne.w	.Lal_c2p
.Lal_take:
	btst	#5, (%a0)			/* S of the stacked SR */
	bne.s	1f
	move.l	%usp, %a3
	move.l	%a3, 60(%sp)
	bra.s	2f
1:	addq.l	#8, 60(%sp)			/* the sp before the frame (format 0: 8 bytes) */
2:	btst	#10, %d1
	bne.s	.Lal_mem
	btst	#7, %d1
	bne.s	3f
	move.w	%d1, %d2
	lsr.w	#3, %d2
	and.w	#15, %d2
	move.l	(%sp, %d2.w*4), %d2		/* the source register */
	bra.s	.Lal_dst
3:	btst	#8, %d1
	bne.s	4f
	move.w	(%a2)+, %d2			/* #imm, word */
	bra.s	.Lal_dst
4:	move.l	(%a2)+, %d2			/* #imm, long */
	bra.s	.Lal_dst
.Lal_mem:					/* d16(As), As in bits 5-3: read here, in supervisor mode */
	move.w	%d1, %d2
	lsr.w	#3, %d2
	and.w	#7, %d2
	move.l	32(%sp, %d2.w*4), %a3		/* As */
	adda.w	(%a2)+, %a3			/* + d16 */
	tst.l	mmu_a24				/* from user mode with 24-bit addressing: the low 24 bits (chip.c aline_wb) */
	beq.s	1f
	btst	#5, (%a0)
	bne.s	1f
	move.l	%a3, %d2
	and.l	#0x00FFFFFF, %d2
	move.l	%d2, %a3
1:	btst	#8, %d1
	bne.s	2f
	move.w	(%a3), %d2
	bra.s	.Lal_dst
2:	move.l	(%a3), %d2
.Lal_dst:
	btst	#9, %d1
	bne.s	6f
	moveq	#7, %d3
	and.w	%d1, %d3
	move.l	32(%sp, %d3.w*4), %a1		/* Am */
	adda.w	(%a2)+, %a1			/* + d16 */
	bra.s	7f
6:	move.l	(%a2)+, %a1			/* abs.l */
7:	move.l	%a2, 2(%a0)			/* PC: the next instruction */
	btst	#8, %d1
	bne.s	1f
	tst.w	%d2
	bra.s	2f
1:	tst.l	%d2
2:	move.w	%ccr, %d3			/* N, Z as the MOVE sets them, V and C clear; X kept */
	and.b	#0x0F, %d3
	and.w	#0xFFF0, (%a0)
	bmi.w	.Lal_tr				/* T1: the program traces it */
.Lal_ccr:
	or.b	%d3, 1(%a0)
	move.l	%a1, %d3
	sub.l	#0x00DFF000, %d3
	cmp.l	#0x200, %d3
	bhs.w	.Lal_slow			/* outside the custom registers */
	btst	#0, %d3
	bne.w	.Lal_slow
	move.l	%d3, %d6			/* the register's offset */
	lsr.w	#1, %d3				/* register n: bit n & 31 of cus_plain[n >> 5] */
	lea	cus_plain, %a3
	move.w	%d3, %d4
	lsr.w	#5, %d4
	move.l	(%a3, %d4.w*4), %d5
	btst	%d3, %d5
	beq.s	.Lal_cw
	btst	#8, %d1
	bne.s	1f
	move.w	%d2, -0x1000(%a1)		/* the cell through its alias $DFE000 */
	bra.s	.Lal_plain
1:	addq.w	#1, %d3				/* a long: the next register too */
	move.w	%d3, %d4
	lsr.w	#5, %d4
	cmp.w	#8, %d4
	bhs.w	.Lal_slow
	move.l	(%a3, %d4.w*4), %d5
	btst	%d3, %d5
	beq.w	.Lal_slow
	move.l	%d2, -0x1000(%a1)
.Lal_plain:					/* the instruction behind an INTENA write (vecs.c vecs_enable)? */
	tst.b	irq_new
	bpl.s	.Lal_done
	addq.l	#1, aline_n
	bra.w	.Lal_disp
.Lal_cw:					/* a register with side effects: cpu_write(offset, word), a long as two */
	move.l	%a0, trap_fr		/* the frame, for the writer's SR and PC (chips.c cw_write, chip.c blit_start) */
	btst	#8, %d1
	beq.s	1f
	cmp.w	#0x1FC, %d6
	bhi.s	.Lal_slow
	swap	%d2
	move.l	%d2, -(%sp)
	move.l	%d6, -(%sp)
	bsr.w	cpu_write
	addq.l	#8, %sp
	swap	%d2
	addq.l	#2, %d6
1:	move.l	%d2, -(%sp)
	move.l	%d6, -(%sp)
	bsr.w	cpu_write
	addq.l	#8, %sp
	tst.b	irq_new				/* INTENA or INTREQ with SET, or the write behind it (vecs.c vecs_enable) */
	bpl.s	.Lal_done
	addq.l	#1, aline_n
	bra.w	.Lal_disp
.Lal_done:
	addq.l	#1, aline_n
.Lal_ret:
	movem.l	(%sp)+, %d0-%d7/%a0-%a6
	addq.l	#4, %sp
	move.l	(%sp), %sp
	rte
.Lal_tr:					/* traced: aline_wb takes any address; the instruction's own is kept for the trace */
	tst.b	stop_n				/* or T1 is there for the instruction behind a STOP (vecs.c stop_wake) */
	beq.s	1f
	movem.l	%d0-%d1/%a0-%a1, -(%sp)
	move.l	%a0, -(%sp)
	jsr	stop_trace
	addq.l	#4, %sp
	tst.l	%d0
	movem.l	(%sp)+, %d0-%d1/%a0-%a1		/* MOVEM leaves the condition codes */
	bne.w	.Lal_ccr
1:	or.b	%d3, 1(%a0)
	move.l	%d0, %a4
.Lal_slow:
	moveq	#0, %d3
	move.w	(%a0), %d3
	move.l	%d3, -(%sp)			/* the stacked SR */
	moveq	#2, %d3				/* size as the SSW has it: 2 word, 0 long */
	btst	#8, %d1
	beq.s	1f
	moveq	#0, %d3
1:	move.l	%d3, -(%sp)
	move.l	%d2, -(%sp)
	move.l	%a1, -(%sp)
	move.l	%a0, trap_fr
	jsr	aline_wb			/* (address, value, size, sr) */
	lea	16(%sp), %sp
	move.l	64(%sp), %a0
	tst.b	(%a0)
	bmi.s	1f
	tst.b	irq_new
	bpl.s	.Lal_done
	addq.l	#1, aline_n
	bra.s	.Lal_disp
1:	addq.l	#1, aline_n			/* on to the program's vector 9: chip.c trace_give */
	move.l	%a4, -(%sp)
	move.l	68(%sp), -(%sp)			/* the frame */
	jsr	trace_give
	addq.l	#8, %sp
	subq.l	#4, 64(%sp)			/* the trace's own frame */
	subq.l	#1, %d0
	beq.w	.Lal_pass			/* no room for its handler */
	addq.l	#1, %d0
	move.l	%d0, 64(%sp)
	bra.s	.Lal_disp
.Lal_blt:					/* a program back at the rows of its blit (chip.c blit_park)? */
	sub.l	#blt_al, %d0
	lsr.l	#1, %d0
	cmp.l	#8, %d0				/* chip.c PARK_N */
	bhs.w	.Lal_pass
	move.l	%d0, -(%sp)
	move.l	%a0, -(%sp)
	jsr	blit_back			/* (frame, slot) */
	addq.l	#8, %sp
	bra.s	.Lal_disp
.Lal_clk:					/* clk_eclock's and clk_systime's A-line word: the CIAs up to now */
	jsr	cia_now
	move.l	64(%sp), %a0
.Lal_en:					/* intena_on's A-line word: on after it */
	addq.l	#2, 2(%a0)
.Lal_disp:					/* vecs.c vecs_enable(the frame): l6_disp's bit, or -1 */
	move.l	64(%sp), -(%sp)			/* the frame (cpu_write took a0) */
	jsr	vecs_enable
	addq.l	#4, %sp
	tst.l	%d0
	bmi.w	.Lal_ret
	move.l	%d0, al_bit
	movem.l	(%sp)+, %d0-%d7/%a0-%a6
	addq.l	#4, %sp
	movem.l	%d0-%d1/%a0-%a1, -(%sp)		/* as l6_handler leaves them: on istack above the interrupted sp */
	move.l	al_bit, %d0
	bra.w	l6_disp
/* void cpu_write(u32 off, u16 v): custom_write for a write of the CPU, trapped or at a Line-A site. With the chips' module a
 * write to a display register while the beam is in the picture shows from its line on (chips/chips.c "CPU writes at their
 * line"); the blitter's, the interrupts' and the sound's registers, below $08E and $096-$0DF, are told apart here. The
 * copper's own moves and a loaded state go to custom_write: they have their line, or none. The strobes $088 and $08A are the
 * CPU's alone. */
	.globl	cpu_write
cpu_write:
	move.w	6(%sp), %d0
	sub.w	#0x08E, %d0
	bcs.s	1f
	subq.w	#8, %d0
	bcs.s	2f
	sub.w	#0x04A, %d0
	bcs.s	4f
2:	move.l	co, %d0
	beq.s	4f
	move.l	%d0, %a0
	move.l	(%a0), %a0			/* struct ch_ops, the first entry: cw_write */
	jmp	(%a0)
1:	addq.w	#6, %d0				/* d0: the offset less $08E. COPJMP1, COPJMP2: vecs.c cop_go(offset) */
	beq.s	3f
	subq.w	#2, %d0
	beq.s	3f
4:	jra	custom_write
3:	jra	cop_go
.Lal_c2p:					/* vecs.c c2p_call(stacked SR, r[0-15], PC), then the routine's RTS */
	btst	#5, (%a0)			/* r[15], the program's a7, as .Lal_take sets it */
	bne.s	1f
	move.l	%usp, %a3
	move.l	%a3, 60(%sp)
	bra.s	2f
1:	addq.l	#8, 60(%sp)
2:	move.l	2(%a0), -(%sp)			/* the routine's entry */
	pea	4(%sp)
	moveq	#0, %d0
	move.w	(%a0), %d0
	move.l	%d0, -(%sp)
	jsr	c2p_call			/* lowers the IPL to the stacked one for its copy */
	lea	12(%sp), %sp
	ori.w	#0x0700, %sr
	move.l	64(%sp), %a0			/* the frame */
	tst.l	%d0
	beq.s	3f
	move.l	%d0, 2(%a0)			/* not taken: the routine goes on there, every register as at its entry */
	bra.w	.Lal_done
3:	move.l	60(%sp), %a1			/* the program's a7: the return address */
	btst	#5, (%a0)
	bne.s	1f
	move.l	(%a1)+, 2(%a0)
	move.l	%a1, %usp
	bra.w	.Lal_done
1:	move.l	(%a1), %d0			/* from supervisor mode: the frame moves up over the return address */
	move.w	(%a0), 4(%a0)
	move.l	%d0, 6(%a0)
	move.w	#0x0028, 10(%a0)		/* format 0, vector 10 */
	addq.l	#4, 64(%sp)
	bra.w	.Lal_done
.Lal_pass:
	movem.l	(%sp)+, %d0-%d7/%a0-%a6
	addq.l	#4, %sp
	move.l	(%sp), %sp			/* the frame as the CPU stacked it */
	bra.w	exc_hook

/* A task that takes its exceptions itself: "TRAP" in the long before its tc_TrapCode (../macprog/low.S; docs/cartridge.md "A task's own exceptions").
 * vecs.c exc_report finds it at its first one and vbr.c own_on puts these three into the slots of vectors 10, 4 and 8: exec's handler at once,
 * thousands of times a second. The first such exception of another task puts the usual ones back, so nothing is paid where no such task runs. The task is known by three
 * values compared (nothing is read through a pointer that a program may have written over); Kickstart's and the cartridge's own words (PC $F00000-$FFFFFF)
 * go the usual way. ExecBase ThisTask $114, tc_TrapCode 50 */
	.macro	OWNTASK name, off, next
	.globl	\name
\name:	btst	#5, (%sp)
	bne.w	\next
	move.l	%a0, -(%sp)
	tst.b	6(%sp)
	bne.s	1f
	cmp.b	#0xF0, 7(%sp)
	bcc.s	3f
1:	move.l	4.w, %a0
	cmp.l	own_eb, %a0
	bne.s	2f
	move.l	0x114(%a0), %a0
	cmp.l	own_task, %a0
	bne.s	2f
	move.l	50(%a0), %a0
	cmp.l	own_tc, %a0
	bne.s	2f
	move.l	vbr_tab+3072+\off, -(%sp)	/* vecs.h vbr_exec_tab */
	move.l	4(%sp), %a0
	move.l	(%sp)+, (%sp)
	rts
2:	movem.l	%d0-%d1/%a1, -(%sp)
	jsr	own_off
	movem.l	(%sp)+, %d0-%d1/%a1
3:	move.l	(%sp)+, %a0
	bra.w	\next
	.endm
	OWNTASK	own_aline, 40, aline_hook
	OWNTASK	own_ill, 16, exc_hook
	OWNTASK	own_priv, 32, exc_hook

/* u32 lvo_call(u32 base, s32 lvo, u32 regs[6] = d0, d1, a0, a1, a2, a3) */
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

/* macscsi.device function vectors (MakeLibrary, -1 terminated): Open, Close, Expunge, Null, BeginIO, AbortIO */
	.globl	dev_vectors
	.even
dev_vectors:
	.long	dev_open, dev_close, dev_expunge, dev_null, dev_beginio, dev_abortio, -1
dev_open:			/* a6 device, a1 ioreq, d0 unit, d1 flags */
	movem.l	%d2-%d7/%a2-%a6, -(%sp)
	move.l	%d1, -(%sp)
	move.l	%d0, -(%sp)
	move.l	%a1, -(%sp)
	move.l	%a6, -(%sp)
	jsr	dev_open_c
	lea	16(%sp), %sp
	movem.l	(%sp)+, %d2-%d7/%a2-%a6
	rts
dev_close:			/* a6 device, a1 ioreq; returns seglist (0) */
	movem.l	%d2-%d7/%a2-%a6, -(%sp)
	move.l	%a1, -(%sp)
	move.l	%a6, -(%sp)
	jsr	dev_close_c
	addq.l	#8, %sp
	movem.l	(%sp)+, %d2-%d7/%a2-%a6
	rts
dev_beginio:			/* a6 device, a1 ioreq */
	movem.l	%d0-%d7/%a0-%a6, -(%sp)
	move.l	%a1, -(%sp)
	move.l	%a6, -(%sp)
	jsr	dev_beginio_c
	addq.l	#8, %sp
	movem.l	(%sp)+, %d0-%d7/%a0-%a6
	rts
	.globl	scsi_task_entry
scsi_task_entry:		/* AddTask initial PC: a C loop that never returns */
	jsr	scsi_task
	bra.s	scsi_task_entry
dev_abortio:			/* a6 device, a1 ioreq: pending TD_ADDCHANGEINT requests (scsi.c) */
	movem.l	%d1-%d7/%a0-%a6, -(%sp)
	move.l	%a1, -(%sp)
	move.l	%a6, -(%sp)
	jsr	dev_abortio_c
	addq.l	#8, %sp
	movem.l	(%sp)+, %d1-%d7/%a0-%a6
	rts
dev_expunge:
dev_null:
	moveq	#0, %d0
	rts

/* DiagArea for strap's BootPoint boot (expansion/configregs.i DiagArea; values as
 * scsidisk/init.asm DiagTable): DAC_WORDWIDE+DAC_CONFIGTIME, da_BootPoint calls dos.library's
 * RomTag init so DOS boots from the eb_MountList node strap put first. */
	.globl	diag_area
	.even
diag_area:
	.byte	0x90, 0			/* da_Config, da_Flags */
	.word	0			/* da_Size */
	.word	0			/* da_DiagPoint */
	.word	boot_point - diag_area	/* da_BootPoint */
	.word	boot_name - diag_area	/* da_Name */
	.word	0, 0
boot_point:			/* a6 = SysBase */
	lea	dos_name(%pc), %a1
	jsr	-96(%a6)		/* FindResident */
	tst.l	%d0
	beq.s	1f
	move.l	%d0, %a0
	move.l	22(%a0), %a0		/* RT_INIT */
	jsr	(%a0)
1:	rts
boot_name: .asciz "macscsi.device"
	.even
dos_name:  .asciz "dos.library"
	.even

/* Exception reporter and 68000 compatibility (vecs.c exc_report, m68k.c): exc_report returns the
 * handler to continue in, or 0: carried out, resume at the frame; 1: resume at m68k_sp (a finished
 * 68000 RTE). m68k_regs holds d0-d7/a0-a6 of the program for the emulation, which may change them. At IPL 7 (an
 * exception leaves the IPL): a tick here dispatched the program's interrupts with sp on istack, and an exception in one
 * of those handlers wrote over crash_regs and m68k_regs. The handler gone on in is entered at the IPL it came with:
 * the interrupted one, but 7 for the level 7 interrupt (vector $7C): below 7 a request that is still held comes in again before the
 * handler's first instruction, until the stack is full.
 * exc_hook2: the CPU's entry once a program has read the table and may call exc_hook as the handler
 * before its own (vbr.c chained); exc_old, set at IPL 7 too, tells exc_report which of the two it was. */
	.globl	exc_hook, exc_hook2
exc_hook:
	ori.w	#0x0700, %sr
	st	exc_old
	bra.s	1f
exc_hook2:
	ori.w	#0x0700, %sr
	sf	exc_old
1:	ISTACKM	exc_sp, 5
	movem.l	%d0-%d7/%a0-%a6, crash_regs	/* registers at the exception (crash.c) */
	movem.l	%d0-%d7/%a0-%a6, m68k_regs
	move.l	(%sp), -(%sp)			/* the frame */
	jsr	exc_report
	addq.l	#4, %sp
	move.l	(%sp), %sp
	subq.l	#1, %d0
	bcs.s	2f
	beq.s	3f
	addq.l	#1, %d0
	move.l	%d0, -(%sp)			/* the handler, for the RTS: a tick between the MOVE to SR and the RTS may */
	move.w	#0x0700, %d0			/* bring another exception here, so no cell can hold it */
	cmp.w	#0x007C, 10(%sp)
	beq.s	4f
	and.w	4(%sp), %d0
4:	or.w	#0x2000, %d0
	move.w	%d0, exc_sr
	movem.l	m68k_regs, %d0-%d7/%a0-%a6
	move.w	exc_sr, %sr
	rts
3:	move.l	m68k_sp, %sp
2:	movem.l	m68k_regs, %d0-%d7/%a0-%a6
	rte

/* exec Alert() (LVO -108) hook: print the alert number and caller, then the original */
	.globl	alert_hook
alert_hook:
	movem.l	%d0-%d1/%a0-%a1, -(%sp)
	movem.l	%d0-%d7/%a0-%a7, crash_regs	/* registers at the call (crash.c) */
	move.l	16(%sp), -(%sp)
	move.l	%d7, -(%sp)
	jsr	alert_report
	addq.l	#8, %sp
	movem.l	(%sp)+, %d0-%d1/%a0-%a1
	move.l	alert_orig, -(%sp)
	rts

/* exec CacheControl() (LVO -648) hook (m68k.c cpu_apply): cache bits the CPU Caches setting leaves
 * off are not switched on (d0 cacheBits & cc_allow; the mask d1 still clears them) */
	.globl	cc_hook
cc_hook:
	and.l	cc_allow, %d0
	move.l	cc_orig, -(%sp)
	rts

/* exec Supervisor() (LVO -30) hook. 68040.library 37.30 probes the MMU with a supervisor routine
 * starting "movec dtt1,d1; and.b #$9f,d1" (4E7A 1007 C23C 009F): it sets DTT1 copyback and returns
 * nonzero when an MMU exists, after which the library installs its own Amiga-only page tables and
 * clears all TT registers (lib offsets $5EE, $9F4A, $646). Answer that probe with 0 ("68EC040, no MMU")
 * so the MMU, the TT registers and the Mac I/O mapping stay with the cartridge. 68040.library 44.2
 * (OS 3.5 and 3.9, Extras/Libs) has the same probe ($5F8) and install routine ($650). Other modules
 * that write the MMU registers are refused when loaded (ires_hook below).
 * SetPatch 44.38 (OS 3.9, Boing Bag 2; file offset $50A8) ends its ROM update with a routine that starts
 * "move.w AttnFlags(a6),d1" (322E 0128) and, on a 68040, sets VBR 0 and DTT0 $0000C040 ("movec d1,dtt0" at 28):
 * the low 16 MB untranslated for data, right for an Amiga. Here the block at $F00000 and the memory at $C00000 lie
 * elsewhere in the Mac's RAM, so everything up to the ColdReboot that follows, and goaway, worked on the RAM of
 * other addresses. It is not run: goaway puts the boot tables and the caches in order itself. ColdReboot of
 * exec.library 45.20 (vecs.c kept_exec) runs the same routine; there the read may be of the copy of AttnFlags,
 * 322E 0264 (m68k.c exec_reads): only its first word is compared. */
	.globl	super_hook, super_orig
super_hook:
	cmp.w	#0x322E, (%a5)
	bne.s	2f
	cmp.l	#0x4E7B1006, 28(%a5)
	beq.s	3f
	cmp.l	#0x4E7B1FF6, 28(%a5)	/* rerouted by a search near it (vbr.c vbr_search) */
	bne.s	1f
3:	rts
2:	cmp.l	#0xC23C009F, 4(%a5)
	bne.s	1f
	cmp.l	#0x4E7A1007, (%a5)
	beq.s	4f
	cmp.l	#0x4E7A1FF7, (%a5)	/* rerouted: the library's own MOVEC to VBR is near */
	bne.s	1f
4:	addq.l	#1, super_probe_c
	moveq	#0, %d0
	rts
1:	cmp.w	#0x4EF9, (%a5)		/* a program's code is looked at, a library's vector not (exec's Switch at each Wait()) */
	beq.s	5f
	bsr.s	look
5:	move.l	super_orig, -(%sp)
	rts
/* exec SuperState() (LVO -150) hook: the caller goes on in supervisor mode behind its call */
	.globl	sstate_hook, sstate_orig
sstate_hook:
	move.l	%a5, -(%sp)
	move.l	4(%sp), %a5
	addq.l	#1, %a5			/* in line: no RTE will end it (vbr.c vbr_look) */
	bsr.s	look
	move.l	(%sp)+, %a5
	move.l	sstate_orig, -(%sp)
	rts
/* a program goes on at a5: its MOVEC to VBR and the MMU rerouted before it runs (vbr.c); not the ROM and the cartridge */
look:	cmp.l	#0x00F00000, %a5
	bcs.s	2f
	cmp.l	#0x01000000, %a5
	bcs.s	1f
2:	cmp.l	vbr_sa, %a5
	beq.s	1f
	move.l	%a5, vbr_sa
	movem.l	%d0-%d1/%a0-%a1, -(%sp)
	move.l	%a5, -(%sp)
	pea	vbr_look
	jsr	super_fn		/* through super_hook, with its own code as a5 */
	addq.l	#8, %sp
	movem.l	(%sp)+, %d0-%d1/%a0-%a1
1:	rts

/* exec InitResident() (LVO -102) hook: a1 = the Resident, d1 = its seglist (0 for a ROM module). A
 * module loaded from disk is checked first (vecs.c ires_check: code that would take the MMU); a refused
 * one is not initialised: d0 = 0, as for a failed init (ramlib then unloads it: loadmod.asm
 * lmCheckLoad, lmFailUnload). */
	.globl	ires_hook, ires_orig
ires_hook:
	tst.l	%d1
	beq.s	1f
	movem.l	%d0-%d1/%a0-%a1, -(%sp)
	move.l	%d1, -(%sp)
	move.l	%a1, -(%sp)
	jsr	ires_check
	addq.l	#8, %sp
	tst.l	%d0
	movem.l	(%sp)+, %d0-%d1/%a0-%a1		/* MOVEM leaves the condition codes */
	beq.s	1f
	moveq	#0, %d0
	rts
1:	move.l	ires_orig, -(%sp)
	rts

/* Mac level 4 (GLUE A/UX mapping: the SCC): vecs.c scc_service (serial.device's receive interrupt) at
 * IPL 7. Its result is an INTREQ bit to dispatch into the Amiga level, as l6_handler does (l6_disp,
 * still at IPL 7, so no tick changes disp_* before the handler is entered), or -1. */
	.globl	scc_irq
scc_irq:
	btst	#0, 7(%sp)			/* a frame of .Lprog */
	bne.w	.Lchain
	move.w	#0x2700, %sr
	ISTACKM	scc_sp, 3
	movem.l	%d0-%d1/%a0-%a1, -(%sp)
	move.l	16(%sp), %a1
	moveq	#0, %d0
	move.w	(%a1), %d0
	lsr.w	#8, %d0
	and.l	#7, %d0				/* IPL of the interrupted code */
	move.l	2(%a1), %d1
	FIRSTINSN %d1, %d0
	move.l	%d0, -(%sp)
	jsr	scc_service
	addq.l	#4, %sp
	tst.l	%d0
	bpl.w	l6_disp
	bra.w	.Lheld

/* Mac device interrupts at levels 2-5 (GLUE A/UX mapping; vecs.c macirq_report): VIA2's (2) is the Amiga interrupt that waited behind a handler
 * (vecs.c wait_take), dispatched as scc_irq's; the sound chip's (5) acknowledged, the others counted, silenced */
	.globl	macirq_hook
macirq_hook:
	btst	#0, 7(%sp)			/* a frame of .Lprog */
	bne.w	.Lchain
	move.w	#0x2700, %sr
	ISTACKM	exc_sp, 5
	movem.l	%d0-%d1/%a0-%a1, -(%sp)
	move.l	16(%sp), %a1
	moveq	#0, %d0
	move.w	6(%a1), %d0
	move.l	%d0, -(%sp)
	moveq	#7, %d0				/* IPL of the interrupted code */
	and.b	(%a1), %d0
	move.l	2(%a1), %d1
	FIRSTINSN %d1, %d0
	move.l	%d1, -(%sp)
	move.l	%d0, -(%sp)
	jsr	macirq_report			/* (ipl, pc, vector offset): d0 = the bit, or -1 */
	lea	12(%sp), %sp
	tst.l	%d0
	bpl.w	l6_disp
	bra.w	.Lheld

/* Joystick layer (adb.c joy_hook): exec AddLibrary wrapper and lowlevel.library ReadJoyPort.
 * addlib_hook: AddLibrary(a1 = library), a6 = SysBase; runs exec's original, then joy_newlib(lib),
 * which patches ReadJoyPort when the library is lowlevel.library. Registers as exec leaves them. */
	.globl	addlib_hook, addlib_orig
addlib_hook:
	move.l	%a1, -(%sp)
	move.l	addlib_orig, %a0
	jsr	(%a0)
	move.l	(%sp)+, %a1
	movem.l	%d0-%d1/%a0-%a1, -(%sp)
	move.l	%a1, -(%sp)
	jsr	joy_newlib
	jsr	rec_newlib			/* program records: dos.library's RunCommand (vbr.c) */
	addq.l	#4, %sp
	movem.l	(%sp)+, %d0-%d1/%a0-%a1
	rts
/* ULONG ReadJoyPort(d0 = port), a6 = LowLevelBase: port 1 from the layer while it is on (joy_readport),
 * everything else from the original function */
	.globl	ll_readjoyport, ll_readjoyport_orig
ll_readjoyport:
	tst.b	joy_on
	beq.s	1f
	cmp.l	#1, %d0
	bne.s	1f
	movem.l	%d1/%a0-%a1, -(%sp)
	jsr	joy_readport
	movem.l	(%sp)+, %d1/%a0-%a1
	rts
1:	move.l	ll_readjoyport_orig, -(%sp)
	rts
/* timer.device ReadEClock (LVO -60, a0) and GetSysTime (LVO -66, a0), led here by vecs.c clk_hook: the virtual CIAs
 * counted up to now (vecs.c cia_now, in supervisor mode at IPL 7 by the A-line word), an interrupt due by that taken,
 * then the original, every register as it came */
	.globl	clk_eclock, clk_systime, clk_orig
clk_eclock:
	move.l	clk_orig, -(%sp)
	bra.s	clk_al
clk_systime:
	move.l	clk_orig + 4, -(%sp)
clk_al:	.word	0xA000
	rts
	.globl	blt_al
blt_al:	.fill	8, 2, 0xA000			/* chip.c PARK_N: where programs wait for the rows of their blits */
/* Two coroutines, each on a part of istack above its canary (vecs.h CO_*), so that a fault, a trace or a tick in there
 * stays on it (ISTACKM): the rows of a long blit (chip.c blit_gap) and a render (vecs.c rnd_co).
 * co_new(cell, fn, top) begins fn on the stack below top; co_sw(cell) goes from the one side to the other, whose sp the cell holds;
 * the end of fn returns to the side that asked last. IPL 6 or 7. */
	.globl	co_new, co_sw
co_new:
	movem.l	%d2-%d7/%a2-%a6, -(%sp)
	movem.l	48(%sp), %a0-%a2
	move.l	%sp, (%a0)
	move.l	%a2, %sp
	move.l	%a0, -(%sp)
	jsr	(%a1)
	move.l	(%sp), %a0
	move.l	(%a0), %sp
	bra.s	1f
co_sw:
	movem.l	%d2-%d7/%a2-%a6, -(%sp)
	move.l	48(%sp), %a0
	move.l	(%a0), %d0
	move.l	%sp, (%a0)
	move.l	%d0, %sp
1:	movem.l	(%sp)+, %d2-%d7/%a2-%a6
	rts
/* Program records at a program's start under the OS (vbr.c rec_hook): exec AddTask(a1 task, a2 initPC, a3 finalPC)
 * and dos RunCommand(d1 seg, d2 stack, d3 args, d4 length) with vbr.c's start before and its end after when a record
 * was applied or, for RunCommand, the command is WHDLoad (rec_cmd_end: the save states' memory, sav.c) (the token on
 * the stack: 0, none, jumps straight on); exec RemTask(a1 task, 0 = the running one) after
 * vbr.c rec_task_end. The functions' own registers and results as they leave them. */
	.globl	addtask_hook, remtask_hook, runcmd_hook
addtask_hook:
	movem.l	%d1/%a0-%a1, -(%sp)
	move.l	%a1, -(%sp)
	jsr	rec_task_start
	addq.l	#4, %sp
	movem.l	(%sp)+, %d1/%a0-%a1
	move.l	addtask_orig, -(%sp)
	tst.l	%d0
	beq.s	1f			/* no record: on to the function */
	move.l	(%sp), %a0		/* a0, d0: no arguments of AddTask or RunCommand */
	move.l	%d0, (%sp)		/* the token */
	jsr	(%a0)
	tst.l	%d0
	bne.s	2f			/* added: the record holds until its RemTask */
	jsr	rec_end
	moveq	#0, %d0
2:	addq.l	#4, %sp
1:	rts
runcmd_hook:
	movem.l	%d1/%a0-%a1, -(%sp)
	move.l	%d3, -(%sp)
	jsr	rec_cmd_start
	addq.l	#4, %sp
	movem.l	(%sp)+, %d1/%a0-%a1
	move.l	runcmd_orig, -(%sp)
	tst.l	%d0
	beq.s	1b
	move.l	(%sp), %a0
	move.l	%d0, (%sp)
	jsr	(%a0)
	move.l	%d0, -(%sp)		/* RunCommand's result */
	move.l	4(%sp), -(%sp)
	jsr	rec_cmd_end
	addq.l	#4, %sp
	move.l	(%sp)+, %d0
	addq.l	#4, %sp
	rts
remtask_hook:
	movem.l	%d0-%d1/%a0-%a1, -(%sp)
	move.l	%a1, -(%sp)
	jsr	rec_task_end
	addq.l	#4, %sp
	movem.l	(%sp)+, %d0-%d1/%a0-%a1
	move.l	remtask_orig, -(%sp)
	rts

	.section .cartbss, "aw"
	.globl	icr_taken_a, icr_taken_b
icr_taken_a:	.byte	0
icr_taken_b:	.byte	0
	.even
	.globl	alert_orig, addtask_orig, remtask_orig, runcmd_orig
alert_orig:	.long	0
addtask_orig:	.long	0
remtask_orig:	.long	0
runcmd_orig:	.long	0
acc_orig:	.long	0
super_orig:	.long	0
sstate_orig:	.long	0
ires_orig:	.long	0
clk_orig:	.long	0, 0
addlib_orig:	.long	0
ll_readjoyport_orig:	.long	0
	.globl	super_probe_c
super_probe_c:	.long	0
l6_sp:		.long	0			/* ISTACKM: the interrupted sp of each handler */
acc_sp:		.long	0
trace_sp:	.long	0
scc_sp:		.long	0
al_sp:		.long	0
exc_sp:		.long	0
exc_sr:		.word	0			/* exc_hook: the SR its handler is entered with (IPL 7) */
	.even
#ifndef RELEASE
	.globl	ist_reent
ist_reent:	.long	0, 0, 0, 0, 0, 0	/* ISTACKM: entries that found their slot in use, per slot */
ist_busy:	.byte	0, 0, 0, 0, 0, 0	/* ISTACKM: bit 0 set while the slot holds the interrupted sp */
#endif
	.globl	disp_bit, disp_vec, disp_prog
disp_bit:	.word	0
disp_vec:	.word	0
disp_prog:	.long	0
	.globl	disp_whd
disp_whd:	.long	0			/* 0, or WHDLoad's key handler (vecs.c disp_set) */
al_bit:		.long	0			/* aline_hook: the bit for l6_disp while the registers go back (IPL 7) */
	.even

