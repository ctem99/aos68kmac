/* reboot: ColdReboot test (exec LVO -726). On the first boot of a session (HWINFO[13], the
 * cartridge's boot count, = 1) it logs and calls ColdReboot(); on later boots it only logs.
 * Before the ColdReboot it takes all free memory of the memory list at priority -6, the boot tables
 * lent to fast RAM (cart/vecs.c add_fast_ram), and writes $FFFFFFFF over it: a valid page descriptor
 * of every level there, so that the next start runs only if goaway built them again (vecs.c
 * boot_rebuild). "reboot 2" does so on the second boot instead (test kickfile: the first is the built-in Kickstart's).
 * Run it from S:User-Startup. Built by "make reboot" (bench/), position independent,
 * one hunk. */
typedef unsigned int u32;
#define HWINFO ((volatile u32 *)0x00F7F000)
#define RTGINFO ((volatile u32 *)0x00F7F100)
static void say(const char *s) { if (RTGINFO[8]) ((void (*)(const char *))RTGINFO[8])(s); }
static void hex8(char *p, u32 v) { int i; for (i = 7; i >= 0; i--, v >>= 4) p[i] = "0123456789ABCDEF"[v & 15]; }
int _start(void)
{
	register const char *a0 __asm__("a0");         /* the command line */
	const char *arg;
	__asm__ volatile("move.l %1, %0" : "=d"(arg) : "a"(a0));
	register void *a6 __asm__("a6") = *(void **)4;
	u32 mh;
	if (HWINFO[13] != (arg[0] == '2' ? 2 : 1)) { say("[reboot] later boot: no ColdReboot\n"); return 0; }
	__asm__ volatile("jsr -132(%%a6)" : : "a"(a6) : "d0", "d1", "a0", "a1", "memory", "cc");   /* Forbid */
	for (mh = *(volatile u32 *)(*(volatile u32 *)4 + 322); mh && *(volatile u32 *)mh; mh = *(volatile u32 *)mh) {   /* MemList */
		if (*(volatile signed char *)(mh + 9) != -6) continue;                                      /* ln_Pri */
		{
			register u32 d0 __asm__("d0") = *(volatile u32 *)(mh + 28);                             /* mh_Free */
			register u32 a0 __asm__("a0") = mh;
			u32 n = d0, *p, i;
			static char m[] = "[reboot] lent boot tables' memory overwritten: $00000000, $00000000 bytes\n";
			__asm__ volatile("jsr -186(%%a6)" : "+d"(d0), "+a"(a0) : "a"(a6) : "d1", "a1", "memory", "cc");   /* Allocate */
			if (!d0) break;
			for (p = (u32 *)d0, i = 0; i < n / 4; i++) p[i] = 0xFFFFFFFFu;
			hex8(m + 48, d0); hex8(m + 59, n);
			say(m);
		}
		break;
	}
	say("[reboot] calling ColdReboot()\n");
	__asm__ volatile("jsr -726(%%a6)" : : "a"(a6) : "d0", "d1", "a0", "a1", "memory", "cc");
	return 0;
}
