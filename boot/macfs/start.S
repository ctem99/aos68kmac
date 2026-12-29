| Filesystem handler for Mac and CD volumes: entry and the pieces C cannot express.
| The file is one hunk; dos.library starts the handler process at its first byte (mount entry with
| GlobVec = -1: no BCPL environment, the startup packet waits at the process's message port). As a
| module of the boot disk (cart/bootmenu/bm_calls.h BMOD_MACFS; drives/drives.c MacNode) the hunk
| itself is the segment: its first long is the BPTR to the next segment (none), and the process starts
| behind it. As code the zero long is "ori.b #0,d0".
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
| u32 lcall(void *base, s32 lvo, struct regs *r): d0-d2 and a0-a1 from r, jsr lvo(base), result d0
	.globl	lcall
lcall:
	movem.l	%d2-%d7/%a2-%a6,-(%sp)		| 11 registers, 44 bytes
	move.l	48(%sp),%a6
	move.l	52(%sp),%d7
	move.l	56(%sp),%a5
	lea	0(%a6,%d7.l),%a4
	movem.l	(%a5),%d0-%d2
	movem.l	12(%a5),%a0-%a1
	jsr	(%a4)
	movem.l	(%sp)+,%d2-%d7/%a2-%a6
	rts

| u32 dos_read(u32 fh, void *buf, u32 len): dos.library Read (LVO -42), whose third argument is in d3
	.globl	dos_read
dos_read:
	movem.l	%d2-%d3/%a6,-(%sp)
	movem.l	16(%sp),%d1-%d3
	move.l	g_dos,%a6
	jsr	-42(%a6)
	movem.l	(%sp)+,%d2-%d3/%a6
	rts

| u32 run_on_stack(void (*fn)(void), struct StackSwapStruct *sss): fn on the stack sss describes
| (exec.library StackSwap, LVO -732, a0 = the structure; the second call swaps back)
	.globl	run_on_stack
run_on_stack:
	movem.l	%a2-%a3/%a6,-(%sp)
	move.l	16(%sp),%a3			| fn
	move.l	20(%sp),%a2			| sss
	move.l	4.w,%a6
	move.l	%a2,%a0
	jsr	-732(%a6)
	jsr	(%a3)
	move.l	%d0,%a3
	move.l	%a2,%a0
	jsr	-732(%a6)
	move.l	%a3,%d0
	movem.l	(%sp)+,%a2-%a3/%a6
	rts

| u32 hook_call(struct Hook *hook, void *object, void *message): h_Entry (offset 8) with a0 = hook,
| a2 = object, a1 = message (utility/hooks.h)
	.globl	hook_call
hook_call:
	movem.l	%d2-%d7/%a2-%a6,-(%sp)
	move.l	48(%sp),%a0
	move.l	52(%sp),%a2
	move.l	56(%sp),%a1
	move.l	8(%a0),%a3
	jsr	(%a3)
	movem.l	(%sp)+,%d2-%d7/%a2-%a6
	rts

| u32 easy_request(void *intuition, struct EasyStruct *es, const void *args): EasyRequestArgs (LVO -588, a0 = no window,
| a1 = es, a2 = no IDCMP flags, a3 = args)
	.globl	easy_request
easy_request:
	movem.l	%d2-%d7/%a2-%a6,-(%sp)
	move.l	48(%sp),%a6
	suba.l	%a0,%a0
	move.l	52(%sp),%a1
	suba.l	%a2,%a2
	move.l	56(%sp),%a3
	jsr	-588(%a6)
	movem.l	(%sp)+,%d2-%d7/%a2-%a6
	rts

| Disk change interrupt (TD_ADDCHANGEINT, a software interrupt: a1 = is_Data): is_Data points at
| { signal mask, task, changed }; changed is set (its first byte) and the handler task gets the signal
	.globl	chg_stub
chg_stub:
	move.l	%a6,-(%sp)
	st	8(%a1)
	move.l	4.w,%a6
	move.l	(%a1),%d0
	move.l	4(%a1),%a1
	jsr	-324(%a6)			| Signal
	move.l	(%sp)+,%a6
	rts
