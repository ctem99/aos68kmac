/* A small Mac program for checks: a window, text, a number out of the Mac's low memory (Ticks, $16A), five seconds, the end.
 * Written for the Mac's own calls alone (Inside Macintosh: Macintosh Toolbox Essentials, Imaging With QuickDraw); it knows nothing of AmigaOS.
 * mkapp.py makes the application of it: CODE 0 with the jump table, this as CODE 1. a5: the globals, QuickDraw's below it. */
	.text
	.globl	start
start:
	pea	-4(%a5)
	.word	0xA86E				/* InitGraf */
	.word	0xA8FE				/* InitFonts */
	.word	0xA912				/* InitWindows */
	.word	0xA930				/* InitMenus */
	.word	0xA9CC				/* TEInit */
	.word	0xA850				/* InitCursor */
	subq.l	#4, %sp				/* NewWindow: the place of its result */
	clr.l	-(%sp)
	pea	rect(%pc)
	pea	title(%pc)
	move.w	#0x0100, -(%sp)			/* visible */
	clr.w	-(%sp)				/* documentProc */
	moveq	#-1, %d0
	move.l	%d0, -(%sp)
	move.w	#0x0100, -(%sp)			/* a close box */
	clr.l	-(%sp)
	.word	0xA913				/* NewWindow */
	.word	0xA873				/* SetPort, of the pointer it has left */
	move.w	#20, -(%sp)
	move.w	#40, -(%sp)
	.word	0xA893				/* MoveTo */
	pea	text1(%pc)
	.word	0xA884				/* DrawString */
	move.w	#20, -(%sp)
	move.w	#64, -(%sp)
	.word	0xA893
	pea	text2(%pc)
	.word	0xA884
	move.l	0x16A.w, %d4
	lea	-600(%a5), %a2			/* Ticks as eight hexadecimal digits */
	move.b	#8, (%a2)
	moveq	#8, %d3
	move.l	%d4, %d0
1:	moveq	#15, %d1
	and.b	%d0, %d1
	move.b	digits(%pc, %d1.w), 0(%a2, %d3.w)
	lsr.l	#4, %d0
	subq.w	#1, %d3
	bne.s	1b
	move.l	%a2, -(%sp)
	.word	0xA884
	add.l	#300, %d4
2:	.word	0xA9B4				/* SystemTask */
	cmp.l	0x16A.w, %d4
	bhi.s	2b
	.word	0xA9F4				/* ExitToShell */
digits:	.ascii	"0123456789ABCDEF"
rect:	.word	100, 120, 200, 520
title:	.byte	5f - title - 1
	.ascii	"A Mac program"
5:
text1:	.byte	6f - text1 - 1
	.ascii	"Drawn by the ROM of this machine."
6:
text2:	.byte	7f - text2 - 1
	.ascii	"Ticks in low memory: "
7:	.balign	2
