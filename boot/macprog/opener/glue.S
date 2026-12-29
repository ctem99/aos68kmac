/* The opener's entry and the Mac's calls as C calls them. The code is one segment that runs where it is loaded; a5: the globals the Mac OS
 * has made, QuickDraw's below it. Names, order of the parameters, trap words and selectors: Inside Macintosh, the summaries of the chapters named. */
	.section .text.entry,"ax"
	.globl	_start
_start:
	pea	-4(%a5)
	.word	0xA86E				/* InitGraf */
	.word	0xA8FE				/* InitFonts */
	.word	0xA912				/* InitWindows */
	.word	0xA930				/* InitMenus */
	.word	0xA850				/* InitCursor */
	bsr.l	opener
	.word	0xA9F4				/* ExitToShell */

	.text
/* PAS name, trap, sel, res, parameters: a call by Pascal's rules: the result's place, the parameters from the first to the last, a selector on the
 * stack (s) or in d0 (d) or none (0). res, parameters: l a long, w a word, b a byte in a word's upper half, n none. d2 is kept for C */
	.macro	PAS name, trap, how, sel, res, args:vararg
	.globl	\name
\name:	link	%a6, #0
	move.l	%d2, -(%sp)
	.ifc	\res,l
	subq.l	#4, %sp
	.endif
	.ifc	\res,w
	subq.l	#2, %sp
	.endif
	.set	off, 8
	.irp	a, \args
	.ifc	\a,l
	move.l	off(%a6), -(%sp)
	.endif
	.ifc	\a,w
	move.w	off+2(%a6), -(%sp)
	.endif
	.ifc	\a,b
	move.b	off+3(%a6), -(%sp)
	.endif
	.set	off, off+4
	.endr
	.ifc	\how,s
	move.w	#\sel, -(%sp)
	.endif
	.ifc	\how,d
	move.l	#\sel, %d0
	.endif
	.word	\trap
	moveq	#0, %d0
	.ifc	\res,l
	move.l	(%sp)+, %d0
	.endif
	.ifc	\res,w
	move.w	(%sp)+, %d0
	ext.l	%d0
	.endif
	move.l	-4(%a6), %d2
	unlk	%a6
	rts
	.endm
/* Event Manager, Resource Manager, File Manager (FSSpec), Alias Manager */
	PAS	WaitNextEvent, 0xA860, 0, 0, w, w, l, l, l
	PAS	FSpOpenResFile, 0xAA52, d, 0x0D, w, l, b
	PAS	CloseResFile, 0xA99A, 0, 0, n, w
	PAS	ResError, 0xA9AF, 0, 0, w
	PAS	Count1Resources, 0xA80D, 0, 0, w, l
	PAS	NewAliasMinimal, 0xA823, d, 0x08, w, l, l
/* Window Manager */
	PAS	NewWindow, 0xA913, 0, 0, l, l, l, l, b, w, l, b, l
	PAS	CloseWindow, 0xA92D, 0, 0, n, l
/* Process Manager */
	PAS	GetCurrentProcess, 0xA88F, s, 0x37, w, l
	PAS	GetNextProcess, 0xA88F, s, 0x38, w, l
	PAS	GetFrontProcess2, 0xA88F, s, 0x39, w, l, l
	PAS	GetProcessInformation, 0xA88F, s, 0x3A, w, l, l
	PAS	SetFrontProcess, 0xA88F, s, 0x3B, w, l
/* Apple Event Manager */
	PAS	AEInstallEventHandler, 0xA816, d, 0x091F, w, l, l, l, l, b
	PAS	AEProcessAppleEvent, 0xA816, d, 0x021B, w, l
	PAS	AECreateDesc, 0xA816, d, 0x0825, w, l, l, l, l
	PAS	AEDisposeDesc, 0xA816, d, 0x0204, w, l
	PAS	AECoerceDesc, 0xA816, d, 0x0603, w, l, l, l
	PAS	AECreateList, 0xA816, d, 0x0706, w, l, l, b, l
	PAS	AEPutPtr, 0xA816, d, 0x0A08, w, l, l, l, l, l
	PAS	AECreateAppleEvent, 0xA816, d, 0x0B14, w, l, l, l, w, l, l
	PAS	AEPutParamDesc, 0xA816, d, 0x0610, w, l, l, l
	PAS	AESend, 0xA816, d, 0x0D17, w, l, l, l, w, l, l, l
	PAS	AEGetAttributePtr, 0xA816, d, 0x0E15, w, l, l, l, l, l, l, l
	PAS	AEGetParamPtr, 0xA816, d, 0x0E11, w, l, l, l, l, l, l, l
	PAS	AEGetParamDesc, 0xA816, d, 0x0812, w, l, l, l, l
	PAS	AECountItems, 0xA816, d, 0x0407, w, l, l
	PAS	AEGetNthPtr, 0xA816, d, 0x100A, w, l, l, l, l, l, l, l, l

/* OS name, trap, sel: a call of the Operating System: a0 the parameter block, d0 the selector; the result in d0 */
	.macro	OS name, trap, sel
	.globl	\name
\name:	move.l	4(%sp), %a0
	movem.l	%d2/%a2, -(%sp)
	moveq	#\sel, %d0
	.word	\trap
	movem.l	(%sp)+, %d2/%a2
	ext.l	%d0
	rts
	.endm
	OS	PBGetCatInfo, 0xA260, 0x09
	OS	PBCatSearch, 0xA260, 0x18
	OS	PBDTGetPath, 0xA260, 0x20
	OS	PBDTGetAPPL, 0xA260, 0x27
	OS	PBHGetVInfo, 0xA207, 0
	OS	PBMountVol, 0xA00F, 0
	OS	PBFlushVol, 0xA013, 0
	OS	PBUnmountVol, 0xA00E, 0
	OS	Launch, 0xA9F2, 0
	OS	HLock, 0xA029, 0
	OS	DisposeHandle, 0xA023, 0
	.globl	GetHandleSize
GetHandleSize:
	move.l	4(%sp), %a0
	movem.l	%d2/%a2, -(%sp)
	.word	0xA025
	movem.l	(%sp)+, %d2/%a2
	rts

/* the handler of every Apple event: pascal OSErr (event, reply, reference) */
	.globl	ae_entry
ae_entry:
	link	%a6, #0
	movem.l	%d2-%d7/%a2-%a4, -(%sp)
	move.l	12(%a6), -(%sp)
	move.l	16(%a6), -(%sp)
	bsr.l	apple_event
	addq.l	#8, %sp
	movem.l	(%sp)+, %d2-%d7/%a2-%a4
	move.w	%d0, 20(%a6)
	unlk	%a6
	move.l	(%sp)+, %a0
	lea	12(%sp), %sp
	jmp	(%a0)

/* s32 gate_NAME(d0, a0, a1): the words of ../shell.c */
	.macro	GATE name, n
	.globl	\name
\name:	move.l	4(%sp), %d0
	move.l	8(%sp), %a0
	move.l	12(%sp), %a1
	.word	0x7180+\n
	rts
	.endm
	GATE	gate_ready, 0
	GATE	gate_next, 1
	GATE	gate_result, 2
	GATE	gate_none, 3
	GATE	gate_same, 4
	GATE	gate_idle, 5
	GATE	gate_end, 6
	GATE	gate_alive, 7
	GATE	gate_def, 8
	GATE	gate_amiga, 9
