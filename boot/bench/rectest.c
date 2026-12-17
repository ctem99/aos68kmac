/* rectest: program records applied at a program's start under the OS (cart/vbr.c rec_cmd_start, rec_task_start;
 * docs/bootmenu.md "Program records"), installed under several names on a test volume (tests/run.py t_records), each
 * name a record's key or none. It reads the cells a record can set through the extension's diagnostic table
 * (RTGINFO[15], cart/diag.h: D_RENDER_DIV, D_PAULA_LEVEL, D_CHIPSET, D_MOVE16, D_JOY_ON, D_JOY_LAYOUT, in this order)
 * and writes them to the extension's console (RTGINFO[8]) as "[rectest] <name> start 1 1 2 0 0 2", <name> its command
 * name (cli_CommandName) or, started from Workbench, its task name, without path. Its command line:
 *  - a number n: after n seconds (dos Delay) the cells once more, "... end ...";
 *  - "w" and a number n: watch, every tenth of a second (dos Delay 5), a line "... cells ..." each time a cell
 *    changed, until n changes were seen (at most 1200 looks), then "... end ...".
 * Started from Workbench (no pr_CLI): the cells, 2 seconds, the cells, then the WBStartup message replied (Workbench
 * waits 5 seconds for a WBStartup program before it asks, v40_src/kickstart/wb/startup.c STARTDELAY 300).
 * Library calls: register arguments per the AmigaOS 3.1 autodocs, through lc(); one HUNK_CODE with RELOC32
 * (p96/elf2hunk.py). Built by "make rectest". */
#include <exec/types.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include "../cart/diag.h"

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef int s32;

#define RTGINFO ((volatile u32 *)0x00F7F100)
#define NCELL 6

s32 rt_main(const char *args, u32 len);
__asm__(
	"\t.section .text.entry,\"ax\"\n"
	"\t.globl\t_start\n"
	"_start:\n"
	"\tmovem.l\t%d2-%d7/%a2-%a6, -(%sp)\n"
	"\tmove.l\t%d0, -(%sp)\n"
	"\tmove.l\t%a0, -(%sp)\n"
	"\tjsr\trt_main\n"
	"\taddq.l\t#8, %sp\n"
	"\tmovem.l\t(%sp)+, %d2-%d7/%a2-%a6\n"
	"\trts\n"
	"\t.text\n"
	/* u32 lc(base, lvo, d0, d1, a0, a1) */
	"\t.globl\tlc\n"
	"lc:\n"
	"\tmovem.l\t%d2-%d7/%a2-%a6, -(%sp)\n"
	"\tmove.l\t48(%sp), %a6\n"
	"\tmove.l\t52(%sp), %d7\n"
	"\tmovem.l\t56(%sp), %d0-%d1/%a0-%a1\n"
	"\tjsr\t0(%a6, %d7.l)\n"
	"\tmovem.l\t(%sp)+, %d2-%d7/%a2-%a6\n"
	"\trts\n");
u32 lc(void *base, s32 lvo, u32 d0, u32 d1, u32 a0, u32 a1);
static void *SysBase, *DOSBase;
#define Forbid()          lc(SysBase, -132, 0, 0, 0, 0)
#define FindTask(n)       lc(SysBase, -294, 0, 0, 0, (u32)(n))
#define GetMsg(p)         lc(SysBase, -372, 0, 0, (u32)(p), 0)
#define ReplyMsg(m)       lc(SysBase, -378, 0, 0, 0, (u32)(m))
#define WaitPort(p)       lc(SysBase, -384, 0, 0, (u32)(p), 0)
#define CloseLibrary(b)   lc(SysBase, -414, 0, 0, 0, (u32)(b))
#define OpenLibrary(n, v) lc(SysBase, -552, v, 0, 0, (u32)(n))
#define Delay(t)          lc(DOSBase, -198, 0, (u32)(t), 0, 0)

static const u16 ids[NCELL] = { D_RENDER_DIV, D_PAULA_LEVEL, D_CHIPSET, D_MOVE16, D_JOY_ON, D_JOY_LAYOUT };
static char name[40];

static void say(const char *s) { if (RTGINFO[8]) ((void (*)(const char *))RTGINFO[8])(s); }
static u32 value(u32 id)                 /* a cell through the diagnostic table, ~0 when it is not there */
{
	const struct dx_tab *t = (const struct dx_tab *)RTGINFO[DX_SLOT];
	u32 p, i;
	if (!t || t->magic != DX_MAGIC) return ~0u;
	for (p = 0; p < t->nparts && p < 8; p++)
		for (i = 0; i < t->part[p].n; i++) {
			const struct dx_ent *e = &t->part[p].ent[i];
			if (e->id == id) return e->size == 1 ? *(volatile u8 *)e->addr : e->size == 2 ? *(volatile u16 *)e->addr : *(volatile u32 *)e->addr;
		}
	return ~0u;
}
static void cells(u32 *v) { u32 i; for (i = 0; i < NCELL; i++) v[i] = value(ids[i]); }
static void line(const char *what, const u32 *v)
{
	char b[120], *d = b;
	const char *s;
	u32 i;
	for (s = "[rectest] "; *s; ) *d++ = *s++;
	for (s = name; *s; ) *d++ = *s++;
	*d++ = ' ';
	for (s = what; *s; ) *d++ = *s++;
	for (i = 0; i < NCELL; i++) {
		char n[12];
		u32 x = v[i], k = 0;
		*d++ = ' ';
		if (x == ~0u) { *d++ = '-'; continue; }
		do { n[k++] = (char)('0' + x % 10); x /= 10; } while (x);
		while (k) *d++ = n[--k];
	}
	*d++ = '\n';
	*d = 0;
	say(b);
}
static void set_name(const u8 *s, u32 n)       /* without its path */
{
	u32 i, b = 0, m = 0;
	for (i = 0; i < n; i++) if (s[i] == ':' || s[i] == '/') b = i + 1;
	for (i = b; i < n && m < sizeof name - 1; i++) name[m++] = (char)s[i];
	name[m] = 0;
}
static u32 num(const char *a, u32 n, u32 *i)
{
	u32 v = 0;
	while (*i < n && (a[*i] == ' ' || a[*i] == '\t')) ++*i;
	while (*i < n && a[*i] >= '0' && a[*i] <= '9') v = v * 10 + (u32)(a[(*i)++] - '0');
	return v;
}

s32 rt_main(const char *args, u32 len)
{
	struct Process *me;
	struct Message *wb = 0;
	u32 v[NCELL], w[NCELL], secs, i = 0, k, watch = 0;

	SysBase = *(void **)4;
	me = (struct Process *)FindTask(0);
	if (!me->pr_CLI) {
		WaitPort(&me->pr_MsgPort);
		wb = (struct Message *)GetMsg(&me->pr_MsgPort);
		for (k = 0; k < 32 && me->pr_Task.tc_Node.ln_Name[k]; k++) ;
		set_name((const u8 *)me->pr_Task.tc_Node.ln_Name, k);
		secs = 2;
	} else {
		const u8 *c = (const u8 *)BADDR(((struct CommandLineInterface *)BADDR(me->pr_CLI))->cli_CommandName);
		set_name(c + 1, c[0]);
		while (i < len && (args[i] == ' ' || args[i] == '\t')) i++;
		if (i < len && (args[i] | 0x20) == 'w') { watch = 1; i++; }
		secs = num(args, len, &i);
	}
	DOSBase = (void *)OpenLibrary("dos.library", 37);
	cells(v);
	line(watch ? "watch" : "start", v);
	if (DOSBase && secs) {
		if (watch) {
			for (k = 0; k < 1200 && secs; k++) {
				Delay(5);
				cells(w);
				for (i = 0; i < NCELL && w[i] == v[i]; i++) ;
				if (i < NCELL) { line("cells", w); for (i = 0; i < NCELL; i++) v[i] = w[i]; secs--; }
			}
		} else Delay(secs * 50);
		cells(v);
		line("end", v);
	}
	if (DOSBase) CloseLibrary(DOSBase);
	if (wb) { Forbid(); ReplyMsg(wb); }
	return 0;
}
