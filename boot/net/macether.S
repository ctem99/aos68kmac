/* macether.device: the device skeleton (device.S) of the driver for the Mac's own Ethernet port (macether.c), and the
 * read of a register that may not be there */
#define VERSION 1
#define DEVNAME "macether.device"
#define IDSTRING "macether.device 1.0 (19.12.2026) Ethernet port of the Quadra 800 (DP83932)\r\n"
#include "device.S"

/* u32 safe_rd(u32 addr, u32 size): a byte (1) or long read; safe_fault = 1 after an access fault. trap_code is the
 * task's tc_TrapCode meanwhile, old_trap the one before (as bench/hwprobe/rt.S; M68040 UM 8.4: the access error frame,
 * format 7, is 60 bytes): the frame goes, one of format 0 returns behind the read */
	.globl	safe_rd, safe_fault, trap_code, old_trap
safe_rd:
	move.l	4(%sp), %a0
	clr.l	safe_fault
	move.l	%sp, safe_sp
	lea	8f(%pc), %a1
	move.l	%a1, safe_pc
	moveq	#0, %d0
	cmp.l	#1, 8(%sp)
	bne.s	3f
	move.b	(%a0), %d0
	bra.s	4f
3:	move.l	(%a0), %d0
4:	nop
	clr.l	safe_pc
	rts
8:	move.l	safe_sp, %sp
	clr.l	safe_pc
	moveq	#1, %d0
	move.l	%d0, safe_fault
	moveq	#0, %d0
	rts
	.long	0x42455252			/* cart/vecs.c TRAP_MARK: an address with nothing behind it gives the access fault */
trap_code:
	cmp.l	#2, (%sp)
	bne.s	9f
	tst.l	safe_pc
	beq.s	9f
	cmp.b	#0x70, 10(%sp)			/* format 7, vector offset $008 */
	bne.s	9f
	lea	4 + 60 - 8(%sp), %a0
	move.w	4(%sp), (%a0)
	move.l	safe_pc, 2(%a0)
	move.w	#0x0008, 6(%a0)
	move.l	%a0, %sp
	rte
9:	move.l	old_trap, -(%sp)
	rts
	.even
safe_fault:	.long	0
safe_sp:	.long	0
safe_pc:	.long	0
old_trap:	.long	0
