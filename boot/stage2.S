/* aos68kmac stage 2 entry + takeover (position independent; loaded anywhere by stage 1).
 * Header layout is read by stage1.S (magic at +4) and filled by mkimage.py.
 * Entered with JSR from the boot blocks: a0 = base, d0 = SCSI ID, d1 = 1 when only stage 2 was read,
 * d2 = stage 1's error then. gate.c (68000 code) decides first; s2_exit returns to the boot blocks,
 * which return to the ROM (the Mac then starts from its next startup device). Until gate() has
 * found a 68040, only 68000 instructions run here. */
	.section .text.entry, "ax"
	.globl	_start
_start:
	bra.w	1f
	.long	0x414F5342		/* +4  'AOSB' */
hdr_alloc:	.long	0		/* +8  total bytes incl. bss (mkimage.py) */
hdr_cart_off:	.long	0		/* +12 offset of cart image in the payload */
hdr_cart_len:	.long	0		/* +16 */
hdr_ks_off:	.long	0		/* +20 offset of the 512K Kickstart */
hdr_ks_len:	.long	0		/* +24 */
hdr_file_len:	.long	0		/* +28 payload file bytes */
hdr_cfg_lba:	.long	0		/* +32 absolute LBA of the boot settings block (bootcfg.h), 0 = none */
hdr_s2_len:	.long	0		/* +36 bytes of the stage 2 file part (the copy on the HFS volume) */
hdr_alloc2:	.long	0		/* +40 bytes stage 1 allocates when only stage 2 is read */
hdr_hw_blk:	.long	0		/* +44 hardware test image: absolute LBA of its first block (0 = none) */
hdr_hw_len:	.long	0		/* +48 its bytes */
hdr_hw_off:	.long	0		/* +52 its load offset in the payload buffer */
hdr_hw_room:	.long	0		/* +56 bytes there for it (code, bss) */
hdr_font:	.long	gate_font - _start	/* +60 offset of the message font in stage 2 (gate.c gate_font; filled by mkimage.py) */
	/* +64: stage 1 calls here after each block it reads from the first on that completes stage 2, on a 68040 */
early:	cmp.l	#0x414F5342, _start+4(%pc)
	bne.s	2f
	movem.l	%d0-%d7/%a0-%a6, -(%sp)
	pea	_start(%pc)
	bsr.l	splash_early		/* (base) */
	addq.l	#4, %sp
	movem.l	(%sp)+, %d0-%d7/%a0-%a6
2:	rts
1:	lea	s2_sp(%pc), %a1
	move.l	%sp, (%a1)		/* the return address into the boot blocks is at (sp) */
	move.l	%d2, -(%sp)		/* stage 1's error when only stage 2 was read */
	move.l	%d1, -(%sp)		/* 1: only stage 2 was read */
	move.l	%d0, -(%sp)		/* SCSI ID */
	pea	_start(%pc)		/* base */
	bsr.w	gate
	tst.l	%d0
	bne.s	s2_exit
	bsr.l	stage2_main		/* (base, SCSI ID): returns only through s2_exit or the takeover */

/* void s2_exit(void): back to the boot blocks, with the stack they called stage 2 with */
	.globl	s2_exit
s2_exit:
	move.l	s2_sp(%pc), %sp
	rts
	.align	2
s2_sp:	.long	0

	.text
/* u32 ptest_r(u32 addr): 68040 PTESTR with DFC = 5 (supervisor data); returns MMUSR */
	.globl	ptest_r
ptest_r:
	move.l	4(%sp), %a0
	moveq	#5, %d1
	movec	%d1, %dfc
	ptestr	(%a0)
	movec	%mmusr, %d0
	rts

	.globl	get_tc
get_tc:	movec	%tc, %d0
	rts
	.globl	get_vbr
get_vbr: movec	%vbr, %d0
	rts
	.globl	get_cacr
get_cacr: movec	%cacr, %d0
	rts
	.globl	get_sr
get_sr:	moveq	#0, %d0
	move.w	%sr, %d0
	rts
	.globl	cache_push
cache_push:	/* void cache_push(void): both caches written back and invalidated (code was written as data) */
	cpusha	%bc
	rts

/* u32 fsave_reset(void): FRESTORE of a null frame puts the FPU into its reset state, and FSAVE in
 * that state writes a null frame, first long 0 (M68000 Family Programmer's Reference Manual,
 * FRESTORE and FSAVE; a 68040 frame is a version byte, a size byte and size bytes more). Returns
 * the first long of the saved frame; the frame is taken off the stack. AmigaOS exec stores the FPU
 * registers at a task switch only for a frame that is not null (Kickstart 40.063 and 40.068 A1200 $F815CC, A4000 $F815D4), so a
 * non-null frame here costs every task 112 bytes of stack at each switch. The Mac OS FPU state is
 * not used after the takeover. */
	.globl	fsave_reset
fsave_reset:
	clr.l	-(%sp)
	frestore (%sp)+
	fsave	-(%sp)
	move.l	(%sp), %d0
	moveq	#0, %d1
	move.b	1(%sp), %d1
	addq.l	#4, %d1
	add.l	%d1, %sp
	rts
	.globl	get_tt
get_tt:	/* get_tt(u32 *out4): itt0 itt1 dtt0 dtt1 */
	move.l	4(%sp), %a0
	movec	%itt0, %d0
	move.l	%d0, (%a0)+
	movec	%itt1, %d0
	move.l	%d0, (%a0)+
	movec	%dtt0, %d0
	move.l	%d0, (%a0)+
	movec	%dtt1, %d0
	move.l	%d0, (%a0)+
	rts

#include "mactrap.inc"
#include "arosfix.h"

	.globl	mac_open_immed
mac_open_immed:		/* long mac_open_immed(void *pb): _Open ,IMMED, a slot driver by ioSEBlkPtr (s2video.c) */
	movem.l	%d2/%a2, -(%sp)
	move.l	12(%sp), %a0
	.short	0xA200			/* Traps.a _Open $A000, immed $200 */
	ext.l	%d0
	movem.l	(%sp)+, %d2/%a2
	rts

/* void takeover(u32 *handoff) - never returns. All addresses physical (stage2_main checked that the
 * payload buffer is identity mapped). handoff: +0 cartridge image, +4 its length, +8 Kickstart image,
 * +12 its length, +16 handoff page image (4 KB), +20 stack top, +24 block address, +28 boot tables
 * image (16 KB), +32 distance to move the payload buffer by (0: stays), +36 payload buffer, +40 its
 * length, +44 boot tables' root (memmap.h), +48 the Mac ROM's exception vectors (1 KB, physical), +52 where the extension
 * ROM image goes (512 KB after Kickstart's in the payload; 0: none). */
	.equ	BLK_TAB,   0x53000		/* memmap.h MM_BOOT_TAB - MM_BLOCK */
	.equ	BLK_HAND,  0x7F000		/* MM_HANDOFF - MM_BLOCK */
	.equ	BLK_ZERO,  0x51000		/* MM_ZERO_PAGE - MM_BLOCK */
	.equ	BLK_REC,   0x7FC00		/* MM_REC_ADDR - MM_BLOCK; stage2.c checks the offsets in struct mm_rec: */
	.equ	REC_N,     48			/* n */
	.equ	REC_X,     156			/* x[]: log, phys, len, kind */
	.equ	CLR_KINDS, 0xA2			/* 1 << MMX_CHIP | 1 << MMX_EXT | 1 << MMX_P96 */
	.equ	BLK_STUB,  0x7FF00		/* MM_STUB - MM_BLOCK */
	.equ	BLK_KS,    0x80000		/* MM_KS - MM_BLOCK */
	.equ	BLK_ROMVEC, 0x4DC00		/* MM_ROMVEC - MM_BLOCK */
	.globl	takeover
takeover:
	move.l	4(%sp), %a2
	ori.w	#0x0700, %sr
	cpusha	%bc
	moveq	#0, %d0
	movec	%d0, %cacr
	cinva	%bc
	pflusha
	movec	%d0, %tc		/* MMU off: from here on, physical addresses */
	movec	%d0, %itt0
	movec	%d0, %itt1
	movec	%d0, %dtt0
	movec	%d0, %dtt1
	pflusha
	movec	%d0, %vbr
	move.l	32(%a2), %d7		/* the payload buffer overlaps the block: copy it clear of both */
	beq.s	2f
	move.l	36(%a2), %a0
	lea	(%a0, %d7.l), %a1
	move.l	40(%a2), %d1
1:	move.l	(%a0)+, (%a1)+
	subq.l	#4, %d1
	bgt.s	1b
	add.l	%d7, %a2
	lea	2f(%pc), %a0
	jmp	(%a0, %d7.l)		/* on in the copy */
2:	move.l	20(%a2), %sp
	add.l	%d7, %sp
	move.l	24(%a2), %a3		/* the block: zeroed, then filled */
	move.l	%a3, %a0
	move.l	#0x00100000 / 4, %d1
	moveq	#0, %d0
3:	move.l	%d0, (%a0)+
	subq.l	#1, %d1
	bne.s	3b
	move.l	0(%a2), %a0		/* cartridge -> block + 0 */
	add.l	%d7, %a0
	move.l	%a3, %a1
	move.l	4(%a2), %d1
4:	move.l	(%a0)+, (%a1)+
	subq.l	#4, %d1
	bgt.s	4b
	move.l	8(%a2), %a0		/* Kickstart -> block + $80000 */
	add.l	%d7, %a0
	lea	BLK_KS(%a3), %a1
	move.l	12(%a2), %d1
5:	move.l	(%a0)+, (%a1)+
	subq.l	#4, %d1
	bgt.s	5b
	move.l	52(%a2), %d1		/* the extension ROM image (after Kickstart in the payload) -> its RAM, if any */
	beq.s	51f
	move.l	%d1, %a1
	move.l	8(%a2), %a0
	add.l	%d7, %a0
	add.l	#0x80000, %a0
	move.l	#0x80000, %d1
50:	move.l	(%a0)+, (%a1)+
	subq.l	#4, %d1
	bgt.s	50b
51:	move.l	28(%a2), %a0		/* boot tables -> block + $53000 */
	add.l	%d7, %a0
	lea	BLK_TAB(%a3), %a1
	move.w	#0x4000 / 4 - 1, %d1
6:	move.l	(%a0)+, (%a1)+
	dbra	%d1, 6b
	move.l	16(%a2), %a0		/* handoff page -> block + $7F000 */
	add.l	%d7, %a0
	lea	BLK_HAND(%a3), %a1
	move.w	#0x1000 / 4 - 1, %d1
7:	move.l	(%a0)+, (%a1)+
	dbra	%d1, 7b
	/* the Mac ROM's exception vectors -> block + $4DC00 (memmap.h MM_ROMVEC): a Mac restart from
	 * AmigaOS (Early Startup Control, Full Check...) puts them back at $0 first */
	move.l	48(%a2), %a0
	lea	BLK_ROMVEC(%a3), %a1
	move.w	#255, %d1
7:	move.l	(%a0)+, (%a1)+
	dbra	%d1, 7b
	lea	mmu_switch(%pc), %a0	/* the switch -> block + $7FF00 */
	lea	BLK_STUB(%a3), %a1
	move.w	#(mmu_switch_end - mmu_switch) / 2 - 1, %d1
8:	move.w	(%a0)+, (%a1)+
	dbra	%d1, 8b
	move.l	44(%a2), %d2
	move.l	#0x403FC040, %d3	/* memmap.h MM_TT0, MM_TT1 */
	move.l	#0x807FC040, %d4
	move.l	#0x8000, %d5		/* TC: E, 4 KB pages */
	lea	BLK_STUB(%a3), %a0
	jmp	(%a0)

/* Runs from the handoff page at its physical address; the boot tables map that page at the same
 * logical address too (memmap.h alias), so the instructions after TC go on there (M68040 UM 3.1:
 * enabling translation from code whose logical and physical addresses agree). d2 root table,
 * d3/d4 TT registers, d5 TC, a3 the block (physical).
 * First the RAM of chip memory, of $C00000 and of the Picasso96 board memory is cleared: the Mac ROM filled it with a
 * pattern, which a program that reads memory it did not write takes for addresses. All that takeover copied is in the
 * block (or in the extension ROM's RAM) by now and nothing below uses a stack, so the payload buffer may lie in this RAM.
 * Fast RAM: cart/vecs.c add_fast_ram. A ColdReboot does not come through here. The caches are on for the clear only: with
 * the MMU off the data cache is write-through (M68040 UM 4.3), and MOVE16 reads the four lines of the zero page from it
 * but allocates none (UM 4.3.3): the reads before it do. */
mmu_switch:
	move.l	#0x80008000, %d0	/* DE, IE (UM figure 4-4); takeover invalidated both caches */
	movec	%d0, %cacr
	lea	BLK_ZERO(%a3), %a0
	tst.l	(%a0)
	tst.l	16(%a0)
	tst.l	32(%a0)
	tst.l	48(%a0)
	lea	BLK_REC(%a3), %a2
	move.l	REC_N(%a2), %d6
	lea	REC_X(%a2), %a2
	move.l	#CLR_KINDS, %d1
	nop				/* before the first MOVE16 (move16.h) */
1:	addq.l	#4, %a2			/* an extent: its logical address, */
	move.l	(%a2)+, %a1		/* physical address, */
	move.l	(%a2)+, %d7		/* length (whole pages), */
	move.l	(%a2)+, %d0		/* kind */
	btst	%d0, %d1
	beq.s	3f
	lsr.l	#6, %d7
2:	move16	(%a0)+, (%a1)+
	move16	(%a0)+, (%a1)+
	move16	(%a0)+, (%a1)+
	move16	(%a0)+, (%a1)+
	lea	-64(%a0), %a0
	subq.l	#1, %d7
	bne.s	2b
3:	subq.l	#1, %d6
	bne.s	1b
	moveq	#0, %d0
	movec	%d0, %cacr
	cinva	%bc
	movec	%d2, %urp
	movec	%d2, %srp
	movec	%d3, %itt0
	movec	%d3, %dtt0
	movec	%d4, %itt1
	movec	%d4, %dtt1
	pflusha
	movec	%d5, %tc
	pflusha
	nop
	move.l	#0x400, %a0		/* low memory: no stale ExecBase at 4 (exec would try a warm start) */
9:	clr.l	-(%a0)
	cmp.l	#0, %a0
	bne.s	9b
	jmp	0x00F800D2		/* exec ColdStart (coldstart.asm: must be $xx00D2) */
mmu_switch_end:
	.if	mmu_switch_end - mmu_switch > 0x100
	.error	"mmu_switch exceeds MM_STUB's 256 bytes"
	.endif

/* Code for the AROS ROM (stage2.c aros_patch), copied into the free space at the end of its first 512 KB.
 * The DFn: mount (dfm_init), entered by AROS's trackdisk.device RomTag, which aros_patch makes a plain RTF_COLDSTART
 * RomTag "dfmount" (priority 4) with its rt_Init here. AROS's trackdisk.device adds DF0:-DF3: itself
 * (arch/m68k-amiga/devs/trackdisk/trackdisk_device.c TD_BootNode, rev 79f9976d5b1a), Kickstart's strap does it for its
 * trackdisk; the cartridge's trackdisk.device (cart/floppy/) replaces AROS's and relies on strap, so under the AROS
 * ROM there was no DF0: and the Startup-Sequence's "AddBuffers DF0: 15" asked for a volume DF0. This adds one for each unit disk.resource
 * finds (GetUnitID not DRT_EMPTY) with TD_BootNode's values: 2 heads, 11 blocks per track, 2 reserved, cylinders
 * 0-79, 10 buffers, boot priority 5 - 10 x unit, DosType 0. Position independent, 68000 code; LVOs from the 3.1
 * fd files (exec OpenResource -498, OpenLibrary -552, CloseLibrary -414; expansion MakeDosNode -144, AddBootNode
 * -36; disk GetUnitID -30); the packet as dos/filehandler.h (4 longs, then DosEnvec up to DE_BOOTBLOCKS 19). */
	.globl	aros_blob, dfm_init, dfm_name, dfm_id, aicr_d0, aicr_d1, aros_blob_end
	.even
aros_blob:
dfm_init:
	movem.l	%d2-%d3/%a4-%a6, -(%sp)
	move.l	4.w, %a6
	lea	dfm_disk(%pc), %a1
	jsr	-498(%a6)		/* OpenResource("disk.resource") */
	move.l	%d0, %a5
	tst.l	%d0
	beq.w	9f
	lea	dfm_exp(%pc), %a1
	moveq	#0, %d0
	jsr	-552(%a6)		/* OpenLibrary("expansion.library", 0) */
	move.l	%d0, %a4
	tst.l	%d0
	beq.w	9f
	lea	-96(%sp), %sp		/* the parameter packet: 24 longs */
	moveq	#0, %d2			/* unit */
1:	move.l	%d2, %d0
	move.l	%a5, %a6
	jsr	-30(%a6)		/* GetUnitID(unit) */
	addq.l	#1, %d0			/* DRT_EMPTY $FFFFFFFF: no drive */
	beq.s	3f
	lea	dfm_pp(%pc), %a0
	move.l	%sp, %a1
	moveq	#23, %d0
2:	move.l	(%a0)+, (%a1)+
	dbra	%d0, 2b
	lea	dfm_dfn(%pc), %a0
	move.l	%d2, %d0
	lsl.l	#2, %d0
	add.l	%d0, %a0
	move.l	%a0, (%sp)		/* "DFn" */
	lea	dfm_td(%pc), %a0
	move.l	%a0, 4(%sp)		/* "trackdisk.device" */
	move.l	%d2, 8(%sp)		/* unit */
	moveq	#5, %d3
	move.l	%d2, %d0
	mulu.w	#10, %d0
	sub.l	%d0, %d3
	move.l	%d3, (4 + 15) * 4(%sp)	/* DE_BOOTPRI */
	move.l	%sp, %a0
	move.l	%a4, %a6
	jsr	-144(%a6)		/* MakeDosNode(packet) */
	tst.l	%d0
	beq.s	3f
	move.l	%d0, %a0
	move.l	%d3, %d0
	moveq	#0, %d1
	sub.l	%a1, %a1
	jsr	-36(%a6)		/* AddBootNode(pri, 0, node, NULL) */
3:	addq.l	#1, %d2
	cmp.l	#4, %d2
	bne.s	1b
	lea	96(%sp), %sp
	move.l	%a4, %a1
	move.l	4.w, %a6
	jsr	-414(%a6)		/* CloseLibrary(expansion) */
9:	movem.l	(%sp)+, %d2-%d3/%a4-%a6
	moveq	#0, %d0
	rts
	.even
dfm_pp:	.long	0, 0, 0, 0		/* DOS name, device name, unit, flags: set per unit */
	.long	19, 128, 0, 2, 1, 11, 2, 0, 0, 0, 79, 10, 1, 0x00200000, 0x7FFFFFFE, 0, 0, 0, 0, 2
dfm_dfn:	.asciz	"DF0"
	.asciz	"DF1"
	.asciz	"DF2"
	.asciz	"DF3"
dfm_td:	.asciz	"trackdisk.device"
dfm_disk:	.asciz	"disk.resource"
dfm_exp:	.asciz	"expansion.library"
dfm_name:	.asciz	"dfmount"
dfm_id:	.asciz	"dfmount 1.0 (11.12.2026) DFn: on trackdisk.device\r\n"
	.even
/* The AROS ROM's ICR reads (stage2.c aros_patch): cia.resource reads ICR through its CIABase hw pointer, Cia_Handler
 * ("move.b $D00(a0),d0; andi.b #$1F,d0") and SetICR (the same into d1), arch/m68k-amiga/cia/cia_interrupt.c and
 * seticr.c. An 8520 clears the flags it returns; the cartridge's ICR cell is RAM, so Kickstart's reads become calls
 * of the cartridge's read-clear stubs (cart.S ICRSTUB, vecs.c patch_icr_reads), and these two do the same: "jsr
 * aicr_dN.l; nop" in place of the 8 bytes, the stub for the CIA a0 points to (CIA-A $BFE001, else CIA-B $BFD000)
 * from the table at $F0000E (cart.S icr_stubs_slot: icr_stubs_a, 8 longs, then icr_stubs_b), then the andi.b.
 * Before, the flags stayed set until the cartridge dropped them after 8 dispatches of the level-2 or level-6
 * interrupt, and each dispatch ran their handlers again: every key arrived several times, and each CIA-A timer B
 * underflow (timer.device's E-clock counter) counted several periods. */
aicr_d0:
	move.l	%a1, -(%sp)
	move.l	0x00F0000E, %a1
	cmpa.l	#0x00BFE001, %a0
	beq.s	1f
	lea	32(%a1), %a1
1:	move.l	(%a1), %a1		/* icr_rd_a_d0 or icr_rd_b_d0 */
	jsr	(%a1)
	move.l	(%sp)+, %a1
	andi.b	#0x1F, %d0
	rts
aicr_d1:
	move.l	%a1, -(%sp)
	move.l	0x00F0000E, %a1
	cmpa.l	#0x00BFE001, %a0
	beq.s	1f
	lea	32(%a1), %a1
1:	move.l	4(%a1), %a1		/* icr_rd_a_d1 or icr_rd_b_d1 */
	jsr	(%a1)
	move.l	(%sp)+, %a1
	andi.b	#0x1F, %d1
	rts
aros_blob_end:
	.if	aros_blob_end - aros_blob > AROS_ROOM
	.error	"the code for the AROS ROM is larger than arosfix.h AROS_ROOM"
	.endif
