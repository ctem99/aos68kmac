/* uaecon: the cartridge's console for the test programs of bench/ in WinUAE (bench/winref.py). They print through the two
 * functions in RTGINFO[8] (a string) and [9] (a hex number, digits) at $F7F100; this puts both, on Paula's serial port at 9600
 * baud, into 64 KB of memory at $F70000 (WinUAE's addmem1), so the programs run there as they are. Position independent, one
 * hunk; "make uaecon". */
typedef unsigned int u32;
typedef unsigned short u16;
#define RTGINFO ((volatile u32 *)0x00F7F100)
#define CODE ((volatile u16 *)0x00F70000)
__asm__(
"	.globl con_a, con_b, con_z\n"
"con_a:	move.l 4(%sp),%a0\n"
"1:	moveq #0,%d0\n	move.b (%a0)+,%d0\n	beq.s 3f\n	bsr.s con_c\n	bra.s 1b\n"
"3:	rts\n"
"con_c:	btst #5,0xDFF018\n	beq.s con_c\n	or.w #0x100,%d0\n	move.w %d0,0xDFF030\n	rts\n"
"con_b:	move.l 8(%sp),%d1\n	move.l 4(%sp),%a0\n"
"4:	subq.l #1,%d1\n	bmi.s 3b\n	move.l %d1,%a1\n	lsl.l #2,%d1\n	move.l %a0,%d0\n	lsr.l %d1,%d0\n	move.l %a1,%d1\n"
"	and.w #15,%d0\n	cmp.w #10,%d0\n	bcs.s 5f\n	addq.w #7,%d0\n	add.w #32,%d0\n"
"5:	add.w #48,%d0\n	bsr.s con_c\n	bra.s 4b\n"
"con_z:\n	.even\n");
extern const u16 con_a[], con_b[], con_z[];
__attribute__((section(".text.entry"))) int _start(void)
{
	const u16 *s = con_a;
	volatile u16 *d = CODE;
	while (s < con_z) *d++ = *s++;
	*(volatile u16 *)0xDFF032 = 368;
	RTGINFO[8] = (u32)CODE; RTGINFO[9] = (u32)CODE + ((u32)con_b - (u32)con_a);
	return 0;
}
