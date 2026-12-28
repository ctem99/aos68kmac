/* Boot blocks of our own for a volume without a System: the Mac's ROM reads them as any others and, as the version says so, calls the code
 * at 2 before it looks for a System file (ROM of the Quadra 800, $1D24-$1D38). The program named below is started by the ROM's own
 * Launch. a6: these blocks. */
	.text
	.word	0x4C4B
	bra.w	run				/* at 2 */
	.byte	0x44, 0x18			/* at 6: the version: the code is to be run */
	.word	0
	.space	0x80
run:	moveq	#20, %d0
	.word	0xA06D				/* InitEvents */
	moveq	#10, %d0
	.word	0xA06C				/* InitFS */
	lea	-80(%sp), %sp
	move.l	%sp, %a0
	moveq	#19, %d0
1:	clr.l	(%a0)+
	dbra	%d0, 1b
	move.l	%sp, %a0
	move.w	0x210.w, 22(%a0)		/* ioVRefNum: BootDrive */
	.word	0xA00F				/* MountVol */
	bne.s	2f
	subq.l	#2, %sp
	.word	0xA995				/* InitResources */
	addq.l	#2, %sp
	lea	name(%pc), %a1
	clr.l	-(%sp)
	move.l	%a1, -(%sp)
	move.l	%sp, %a0
	.word	0xA9F2				/* Launch */
2:	lea	80(%sp), %sp
	rts
name:	.byte	5
	.ascii	"Hello"
	.balign	2
	.org	1024
