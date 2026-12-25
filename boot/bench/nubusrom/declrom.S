/* Video driver of the test declaration ROM (mkrom.py): Mac OS DRVR for qemu's nubus-macfb, 640x480 with 8 bits
 * (mode $80) and, with NMODES 2, 32 bits (mode $81). Position independent; mkrom.py takes its .text as it is.
 *
 * Register offsets, slot base + $800000 (qemu hw/display/macfb.c): CTRL1 8, CTRL2 $C, colour index $200, colour
 * data $210 (R, G, B in turn). The picture begins $1000 bytes into the slot's video RAM. Calls and records: Inside
 * Macintosh V, "The Video Driver Routines" (Video.a cscSetMode ..., VDPageInfo, VDSetEntryRecord).
 *
 * Left out, since no caller here needs it: a vertical blanking interrupt (SetInterrupt is accepted, the card never
 * raises one), gamma correction (SetGamma is accepted, the colours are written as given), more than one page. */
#ifndef NMODES
#define NMODES 2
#endif
#define FIRST_MODE 0x80
#define VIDBASE    0x1000
#define REGS       0x800000
/* parameter block (Devices.a CntrlParam) and AuxDCE */
#define ioTrap      6
#define csCode      26
#define csParam     28
#define dCtlStorage 20		/* a long of our own, not a handle: the mode */
#define dCtlSlot    40
#define jIODone     0x8FC
#define controlErr  -17
#define statusErr   -18

	.text
drvr:	.short	0x4C00, 0, 0, 0		/* dNeedLock, dStatEnable, dCtlEnable; no delay, events, menu */
	.short	open-drvr, 0, control-drvr, status-drvr, close-drvr
	.byte	2f-1f
1:	.ascii	".Display_Video_Test"
2:	.balign	2
	.short	1			/* driver version */

/* a0 parameter block, a1 AuxDCE */
open:	tst.l	dCtlStorage(%a1)
	bne.s	close
	move.l	#FIRST_MODE, dCtlStorage(%a1)
close:	moveq	#0, %d0
	rts

/* while a call runs: d5 slot base, a2 the call's record, a4 registers */
control:
	movem.l	%d1-%d6/%a0-%a4, -(%sp)
	bsr	setup
	moveq	#controlErr, %d6
	move.w	csCode(%a0), %d0
	cmp.w	#7, %d0
	bhi.s	done
	add.w	%d0, %d0
	move.w	ctab(%pc, %d0.w), %d0
	jmp	ctab(%pc, %d0.w)
ctab:	.short	reset-ctab, done-ctab, setmode-ctab, setentries-ctab
	.short	good-ctab, gray-ctab, done-ctab, good-ctab	/* SetGamma, GrayPage, SetGray (not offered), SetInterrupt */

status:	movem.l	%d1-%d6/%a0-%a4, -(%sp)
	bsr	setup
	moveq	#statusErr, %d6
	move.w	csCode(%a0), %d0
	cmp.w	#2, %d0
	beq.s	getmode
	cmp.w	#5, %d0
	bne.s	done
	tst.w	6(%a2)				/* GetBaseAddr: csPage */
	bne.s	done
	bra.s	retbase

getmode:
	move.w	dCtlStorage+2(%a1), (%a2)	/* csMode, csPage */
	clr.w	6(%a2)
retbase:
	move.l	%d5, %d0
	add.l	#VIDBASE, %d0
	move.l	%d0, 8(%a2)			/* csBaseAddr */
good:	moveq	#0, %d6
/* An immediate call returns to its caller, any other ends through jIODone with a1 the DCE (Inside Macintosh II,
 * "The Device Manager") */
done:	move.w	%d6, %d0
	ext.l	%d0
	movem.l	(%sp)+, %d1-%d6/%a0-%a4
	btst	#1, ioTrap(%a0)			/* noQueue, bit 9 of the trap word */
	bne.s	1f
	move.l	jIODone, -(%sp)
1:	rts

reset:	move.w	#FIRST_MODE, (%a2)
	clr.w	6(%a2)
	move.l	%d5, %d0
	add.l	#VIDBASE, %d0
	move.l	%d0, 8(%a2)			/* csBaseAddr */
	bsr.s	mode
	bra.s	gray

setmode:
	move.w	(%a2), %d0
	sub.w	#FIRST_MODE, %d0
	cmp.w	#NMODES, %d0
	bcc.s	done
	tst.w	6(%a2)
	bne.s	done
	bsr.s	mode
	bra.s	retbase

/* the mode of the record at a2 into the card */
mode:	moveq	#0, %d2
	move.w	(%a2), %d2
	move.l	%d2, dCtlStorage(%a1)
	move.l	#0x702, %d3			/* CTRL2: 8 bits */
	btst	#0, %d2
	beq.s	1f
	move.l	#0x7FF, %d3			/* 32 bits */
1:	bsr	enter32
	move.l	#0x100, 8(%a4)			/* CTRL1: both */
	move.l	%d3, 0xC(%a4)
	bra	leave32

/* GrayPage: every second pixel, offset by one from row to row: colours 0 and 255, or white and black */
gray:	tst.w	6(%a2)
	bne.s	done
	bsr	enter32
	move.l	%d5, %a3
	add.l	#VIDBASE, %a3
	move.w	#480-1, %d2
	btst	#0, dCtlStorage+3(%a1)
	bne.s	gray32
	move.l	#0xFF00FF00, %d0
1:	move.w	#0x400/4-1, %d3
2:	move.l	%d0, (%a3)+
	dbra	%d3, 2b
	not.l	%d0
	dbra	%d2, 1b
	bra.s	graydone
gray32:	move.l	#0x00FFFFFF, %d0
	moveq	#0, %d1
1:	move.w	#0x1000/8-1, %d3
2:	move.l	%d0, (%a3)+
	move.l	%d1, (%a3)+
	dbra	%d3, 2b
	exg	%d0, %d1
	dbra	%d2, 1b
graydone:
	bsr	leave32
	bra	good

/* csTable (a), csStart, csCount (entries - 1); csStart -1: each entry names its own index. An entry: value.w, R.w, G.w, B.w */
setentries:
	btst	#0, dCtlStorage+3(%a1)
	bne	done				/* 32 bits: no colour table */
	move.l	(%a2), %d0
	beq	done
	.short	0xA055				/* _StripAddress */
	move.l	%d0, %a3
	move.w	4(%a2), %d2
	move.w	6(%a2), %d3
	cmp.w	#255, %d3
	bhi	done
	cmp.w	#-1, %d2
	beq.s	1f
	cmp.w	#255, %d2
	bhi	done
1:	bsr.s	enter32
2:	moveq	#0, %d0
	move.w	(%a3)+, %d0
	cmp.w	#-1, %d2
	beq.s	3f
	move.w	%d2, %d0
	addq.w	#1, %d2
3:	and.l	#0xFF, %d0
	move.l	%d0, 0x200(%a4)
	moveq	#3-1, %d1
4:	moveq	#0, %d0
	move.b	(%a3), %d0
	addq.l	#2, %a3
	move.l	%d0, 0x210(%a4)
	dbra	%d1, 4b
	dbra	%d3, 2b
	bsr.s	leave32
	bra	good

setup:	moveq	#0, %d5
	move.b	dCtlSlot(%a1), %d5
	or.b	#0xF0, %d5
	ror.l	#8, %d5				/* $Fs000000 */
	move.l	%d5, %a4
	add.l	#REGS, %a4
	move.l	%a1, %d0
	.short	0xA055
	move.l	%d0, %a1
	move.l	csParam(%a0), %d0
	.short	0xA055				/* _StripAddress */
	move.l	%d0, %a2
	rts

/* 32-bit addressing for the slot's addresses, the program counter free of a handle's flag bits; d4 the former mode.
 * d0 and a0 are lost */
enter32:
	move.l	(%sp)+, %d0
	.short	0xA055
	move.l	%d0, %a0
	moveq	#1, %d0
	.short	0xA05D				/* _SwapMMUMode: d0.b, the former mode comes back in it */
	move.b	%d0, %d4
	jmp	(%a0)
leave32:
	move.b	%d4, %d0
	.short	0xA05D
	rts
	.balign	4
