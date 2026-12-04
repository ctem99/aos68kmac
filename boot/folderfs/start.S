| Folder filesystem: entry and the library call glue.
| The file is one hunk. As a handler of a mount entry (GlobVec = -1) dos.library starts the process at
| its first byte; as a module of the boot disk (cart/bootmenu/bm_calls.h BMOD_FOLDER) the hunk itself is
| the segment: its first long is the BPTR to the next segment (none), and the process starts behind it.
| As code the zero long is "ori.b #0,d0".
	.section .text.entry,"ax"
	.globl	_start
_start:
	.long	0
	movem.l	%d2-%d7/%a2-%a6,-(%sp)
	jsr	handler_entry
	movem.l	(%sp)+,%d2-%d7/%a2-%a6
	moveq	#0,%d0
	rts

	.text
| u32 lcall(void *base, s32 lvo, struct regs *r): d0-d4 and a0-a3 from r, jsr lvo(base), result d0
	.globl	lcall
lcall:
	movem.l	%d2-%d7/%a2-%a6,-(%sp)		| 11 registers, 44 bytes
	move.l	48(%sp),%a6
	move.l	52(%sp),%d7
	move.l	56(%sp),%a5
	lea	0(%a6,%d7.l),%a4
	movem.l	(%a5),%d0-%d4
	movem.l	20(%a5),%a0-%a3
	jsr	(%a4)
	movem.l	(%sp)+,%d2-%d7/%a2-%a6
	rts
