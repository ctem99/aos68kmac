/* fault: takes the place of a measurement in the test of the card's script (tests/quadra1.py; never on the card).
 *   fault fail    return code 20
 *   fault hang    writes T:Fault.txt and leaves it open, as a measurement its report, then stops the CPU's work at IPL 7
 *                 for good
 *   fault crash   ILLEGAL: the system's requester, the caller does not go on
 * Says what it does on the debug console (RTGINFO[8]). One hunk, position independent, as bench/reboot.c. LVOs: exec
 * Supervisor -30, OpenLibrary -552; dos Open -30, Write -48. */
typedef unsigned int u32;
#define RTGINFO ((volatile u32 *)0x00F7F100)
static void say(const char *s) { if (RTGINFO[8]) ((void (*)(const char *))RTGINFO[8])(s); }
u32 lvo(u32 base, int off, u32 d0, u32 d1, u32 d2, u32 d3, u32 a1);
void stop(u32 sys);
int _start(void) __attribute__((section(".text.entry")));
int _start(void)
{
	register const char *a0 __asm__("a0");           /* the command line */
	const char *arg;
	u32 sys, dos, fh, i;
	__asm__ volatile("move.l %1, %0" : "=d"(arg) : "a"(a0));
	sys = *(volatile u32 *)4;
	if (arg[0] == 'f') { say("[fault] fail\n"); return 20; }
	if (arg[0] == 'c') { say("[fault] crash\n"); __asm__ volatile(".short 0x4AFC"); return 0; }
	dos = lvo(sys, -552, 37, 0, 0, 0, (u32)"dos.library");
	fh = dos ? lvo(dos, -30, 0, (u32)"T:Fault.txt", 1006, 0, 0) : 0;
	if (fh) for (i = 0; i < 40; i++) lvo(dos, -48, 0, fh, 0x00F80000, 1000, 0);
	say(fh ? "[fault] hang\n" : "[fault] no file\n");
	stop(sys);
	return 0;
}
__asm__(
"	.globl	lvo\n"
"lvo:	movem.l	%d2-%d7/%a2-%a6, -(%sp)\n"
"	move.l	48(%sp), %a6\n"
"	move.l	52(%sp), %d4\n"
"	move.l	56(%sp), %d0\n"
"	move.l	60(%sp), %d1\n"
"	move.l	64(%sp), %d2\n"
"	move.l	68(%sp), %d3\n"
"	move.l	72(%sp), %a1\n"
"	jsr	0(%a6, %d4.l)\n"
"	movem.l	(%sp)+, %d2-%d7/%a2-%a6\n"
"	rts\n"
"	.globl	stop\n"
"stop:	move.l	4(%sp), %a6\n"
"	lea	1f(%pc), %a5\n"
"	jmp	-30(%a6)\n"
"1:	move.w	#0x2700, %sr\n"
"2:	bra.s	2b\n");
