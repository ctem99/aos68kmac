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

/* _HGetFileInfo while the Mac OS starts (extensions.c, trap.c): the call, then gate $A0, which goes on behind the word that made it */
	.globl	mp_finfo
	.balign	4
mp_finfo:
	.word	0xA20C
	.word	0x71A0

/* an error that ends the start: gate $A1 */
	.globl	mp_dead
mp_dead:
	.word	0x71A1

/* In front of the Mac's _Write (saves.c): the gate, then the routine that was there */
	.globl	mp_write, mp_oldw, mp_psn, mp_sign, mp_folder
	.balign	4
mp_write:
	.word	0x7116
	move.l	mp_oldw, -(%sp)
	rts
/* asl.library's filter hook: a1 the AnchorPath, a2 the requester */
	.globl	mp_aslhook
	.balign	4
mp_aslhook:
	move.l	%a2, -(%sp)
	move.l	%a1, -(%sp)
	jsr	requester_filter
	addq.l	#8, %sp
	tst.l	%d0
	rts
/* at ToExtFS ($3F2): the File Manager's call for a volume of drives.c; a0 the parameter block, d0 a selector, the result back in d0 */
	.globl	mp_extfs
	.balign	4
mp_extfs:
	.word	0x7190
	rts
/* GetCurrentProcess (Inside Macintosh: Processes, _OSDispatch $0037): the process's number to a0 */
mp_psn:	subq.l	#2, %sp
	move.l	%a0, -(%sp)
	move.w	#0x37, -(%sp)
	.word	0xA88F
	move.w	(%sp)+, %d0
	rts
/* the running program's signature to a0: GetCurrentProcess, then GetProcessInformation ($003A) into a record of 60 bytes on the Mac's stack, without name and file (Inside Macintosh: Processes) */
mp_sign:
	lea	-68(%sp), %sp
	subq.l	#2, %sp
	pea	62(%sp)
	move.w	#0x37, -(%sp)
	.word	0xA88F
	move.w	(%sp)+, %d0
	bne.s	1f
	moveq	#60, %d0
	move.l	%d0, (%sp)
	clr.l	4(%sp)
	clr.l	56(%sp)
	subq.l	#2, %sp
	pea	62(%sp)
	pea	6(%sp)
	move.w	#0x3A, -(%sp)
	.word	0xA88F
	move.w	(%sp)+, %d0
	move.l	20(%sp), %a0
1:	lea	68(%sp), %sp
	rts
/* FindFolder on the startup disk (Macintosh Toolbox Essentials, _AliasDispatch $0000): d0 the type; to a0 the directory's ID, behind it the volume */
mp_folder:
	subq.l	#2, %sp
	move.w	#0x8000, -(%sp)
	move.l	%d0, -(%sp)
	clr.w	-(%sp)
	pea	4(%a0)
	move.l	%a0, -(%sp)
	moveq	#0, %d0
	.word	0xA823
	move.w	(%sp)+, %d0
	rts
/* the gates in front of Toolbox calls: windows.c's $7130 to $7139, menus.c's $7170 on, a word each; the gate says where it goes on */
	.globl	mp_wins, mp_menus
	.balign	4
mp_wins:
	.irp	n, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9
	.word	0x7130+\n
	.endr
mp_menus:
	.irp	n, 0, 1
	.word	0x7170+\n
	.endr
/* menus.c's input handler: a0 the events; d0 the events for the next handler */
	.globl	mp_input
mp_input:
	move.l	%a0, -(%sp)
	jsr	menus_input
	addq.l	#4, %sp
	rts
/* Toolbox calls for gate.c's mac_tool: the parameters lie behind the return address */
	.macro	TOOL name, trap
	.globl	mt_\name
mt_\name:	move.l	(%sp)+, %a2
	.word	\trap
	jmp	(%a2)
	.endm
	TOOL	RectRgn, 0xA8DF
	TOOL	SelectWindow, 0xA91F
	TOOL	MoveWindow, 0xA91B
	TOOL	SetCursor, 0xA851
	TOOL	SystemMenu, 0xA9B5
	.bss
	.balign	4
mp_oldw:	.space	4
