/* adbtest: a lost ADB interrupt on purpose (cart/adb.c adb_tick, ADB_WAIT; tests/run.py test adblost). Run from
 * S:User-Startup, its Input() the Shell window. Every line read there goes to the extension's console as
 * "[adbtest] line <text>". A line "1" or "2" then, 1 s later (the Return key let go), sets the extension's test cell
 * (cart/diag.h D_ADB_DROP, development builds) to that number: the next interrupt in A_SENDING or A_READING is taken as
 * not come; "[adbtest] drop <n>: taken <0 or 1>, lost <before> <after>" gives the cell cleared within 2 s and
 * D_ADB_LOST before and 0.5 s after. A line "0" does the same with nothing dropped, "q" ends the program. Built by
 * "make adbtest", one hunk. LVOs: exec OpenLibrary -552; dos Read -42, Input -54, Delay -198. */
typedef unsigned char u8;
typedef unsigned int u32;
#include "../cart/diag.h"

#define RTGINFO ((volatile u32 *)0x00F7F100)
static void say(const char *s) { if (RTGINFO[8]) ((void (*)(const char *))RTGINFO[8])(s); }

/* library calls: a6 saved and loaded inside the asm (as bench/eclocktest.c lib) */
static __attribute__((noinline)) u32 lib(void *base, int lvo, u32 d0v, u32 d1v, u32 d2v, u32 d3v, void *a1v)
{
	register u32 d0 __asm__("d0") = d0v;
	register u32 d1 __asm__("d1") = d1v;
	register u32 d2 __asm__("d2") = d2v;
	register u32 d3 __asm__("d3") = d3v;
	register void *a1 __asm__("a1") = a1v;
	__asm__ volatile("move.l %%a6,-(%%sp)\n\tmove.l %[b],%%a6\n\tjsr (%%a6,%[o].l)\n\tmove.l (%%sp)+,%%a6"
	                 : "+d"(d0), "+d"(d1), "+a"(a1) : "d"(d2), "d"(d3), [b] "r"(base), [o] "d"(lvo) : "a0", "memory", "cc");
	return d0;
}
/* a cell of the extension's diagnostic table (diag.h): its address, 0 when absent */
static u32 dx_addr(unsigned id)
{
	const struct dx_tab *t = (const struct dx_tab *)RTGINFO[DX_SLOT];
	u32 p, i;
	if (!t || t->magic != DX_MAGIC) return 0;
	for (p = 0; p < t->nparts && p < 8; p++)
		for (i = 0; i < t->part[p].n; i++) if (t->part[p].ent[i].id == id) return t->part[p].ent[i].addr;
	return 0;
}
static __attribute__((noinline)) char *dec(char *p, u32 v)
{
	char t[12];
	int n = 0;
	do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
	while (n) *p++ = t[--n];
	return p;
}
static __attribute__((noinline)) char *str(char *p, const char *s) { while (*s) *p++ = *s++; return p; }

__attribute__((section(".text.entry"))) int _start(void)
{
	void *dos = (void *)lib(*(void **)4, -552, 37, 0, 0, 0, (void *)"dos.library");
	volatile u32 *lost = (volatile u32 *)dx_addr(D_ADB_LOST);
	volatile u8 *drop = (volatile u8 *)dx_addr(D_ADB_DROP);
	char in[82], b[160], *p;
	u32 fh, i, l0;
	int n;
	if (!dos) return 20;
	if (!lost || !drop) { say("[adbtest] no test cells\n"); return 20; }
	fh = lib(dos, -54, 0, 0, 0, 0, 0);
	p = str(b, "[adbtest] start, lost "); p = dec(p, *lost); p = str(p, "\n"); *p = 0; say(b);
	for (;;) {
		n = (int)lib(dos, -42, 0, fh, (u32)in, 80, 0);
		if (n <= 0) { say("[adbtest] no input\n"); return 20; }
		if (in[n - 1] == '\n') n--;
		in[n] = 0;
		p = str(b, "[adbtest] line "); p = str(p, in); p = str(p, "\n"); *p = 0; say(b);
		if (n != 1) continue;
		if (in[0] == 'q') break;
		if (in[0] < '0' || in[0] > '2') continue;
		lib(dos, -198, 0, 50, 0, 0, 0);
		l0 = *lost;
		*drop = (u8)(in[0] - '0');
		for (i = 0; i < 100 && *drop; i++) lib(dos, -198, 0, 1, 0, 0, 0);
		n = *drop == 0;
		lib(dos, -198, 0, 25, 0, 0, 0);
		p = str(b, "[adbtest] drop "); p = str(p, in); p = str(p, ": taken "); p = dec(p, (u32)n);
		p = str(p, ", lost "); p = dec(p, l0); p = str(p, " "); p = dec(p, *lost); p = str(p, "\n"); *p = 0; say(b);
	}
	say("[adbtest] done\n");
	return 0;
}
