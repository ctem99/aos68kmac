/* Names of Mac programs in the Shell. Run once, in the startup: it leads LoadSeg (dos.library, by exec's SetFunction) through the code below, and stays.
 *
 * The Shell looks at a typed name itself first (Kickstart 3.1's source, shell.c testscript): the file is there, it is no drawer, its bit s is
 * not set and its bit e is. A program on a Mac volume passes: the filesystem handler shows it with the bits rwed. The Shell calls
 * LoadSeg then, which finds no Amiga program and fails. Only then this looks at the file: one of the type APPL with a resource fork
 * (macfs/vfs.c: the comment "APPL/CCCC" and the file "name.rsrc"), or a MacBinary file of that type, gives a small segment, which runs
 * C:OpenMacProgram with the file's whole path and the rest of the line. UnLoadSeg frees it as any other. A program that LoadSeg does load costs
 * nothing more, and a process without a Shell (a program that Workbench starts) gets LoadSeg's own answer: Workbench goes by the icon. */
#include "macbin.h"

__asm__("\t.section .text.entry,\"ax\"\n"
	"\t.globl\t_start\n"
	"_start:\tmovem.l\t%d2-%d7/%a2-%a6, -(%sp)\n"
	"\tjsr\thook_main\n"
	"\tmovem.l\t(%sp)+, %d2-%d7/%a2-%a6\n"
	"\trts\n"
	"\t.text\n"
	/* u32 lc(base, lvo, d0, d1, d2, d3, a0, a1, a2, a3), as low.S has it */
	"\t.globl\tlc\n"
	"lc:\tmovem.l\t%d2-%d7/%a2-%a6, -(%sp)\n"
	"\tmovem.l\t48(%sp), %d6/%d7\n"
	"\tmovem.l\t56(%sp), %d0-%d3/%a0-%a3\n"
	"\tmove.l\t%d6, %a6\n"
	"\tjsr\t0(%a6, %d7.l)\n"
	"\tmovem.l\t(%sp)+, %d2-%d7/%a2-%a6\n"
	"\trts\n"
	/* s32 run_command(dos, seg, stack, args, len): RunCommand takes d1 to d4 */
	"run_command:\tmovem.l\t%d2-%d7/%a2-%a6, -(%sp)\n"
	"\tmove.l\t48(%sp), %a6\n"
	"\tmovem.l\t52(%sp), %d1-%d4\n"
	"\tjsr\t-504(%a6)\n"
	"\tmovem.l\t(%sp)+, %d2-%d7/%a2-%a6\n"
	"\trts\n"
	/* LoadSeg: d1 = name, a6 = dos.library */
	"new_loadseg:\tmove.l\t%d1, -(%sp)\n"
	"\tmove.l\told_loadseg, %a0\n"
	"\tjsr\t(%a0)\n"
	"\ttst.l\t%d0\n"
	"\tbne.s\t1f\n"
	"\tjsr\tseg_for\n"                       /* its argument: the name on the stack */
	"1:\taddq.l\t#4, %sp\n"
	"\ttst.l\t%d0\n"
	"\trts\n"
	/* where a segment jumps: d0, a0 = the line as for any command, a1 = the path in the segment */
	"seg_run:\tmovem.l\t%d2-%d7/%a2-%a6, -(%sp)\n"
	"\tmovem.l\t%d0/%a0-%a1, -(%sp)\n"
	"\tjsr\tprogram_run\n"
	"\tlea\t12(%sp), %sp\n"
	"\tmovem.l\t(%sp)+, %d2-%d7/%a2-%a6\n"
	"\trts\n");
s32 run_command(void *dos, u32 seg, u32 stack, const char *args, u32 len);
extern u8 new_loadseg[], seg_run[];
u32 old_loadseg;

static void *SysBase, *DOSBase;
#define exec(o, d0, d1, a0, a1) lc(SysBase, o, d0, d1, 0, 0, (u32)(a0), (u32)(a1), 0, 0)
#define dos(o, d1, d2, d3)      lc(DOSBase, o, 0, (u32)(d1), (u32)(d2), (u32)(d3), 0, 0, 0, 0)
#define AllocVec(n)   ((void *)exec(-684, n, 1, 0, 0))
#define FreeVec(p)    exec(-690, 0, 0, 0, p)
#define Lock(n)       dos(-84, n, -2, 0)
#define UnLock(l)     dos(-90, l, 0, 0)
#define IoErr()       dos(-132, 0, 0, 0)
#define SetIoErr(e)   dos(-462, e, 0, 0)
#define NOT_FOUND 205
#define PATH 300

struct look { u8 fib[260]; u8 head[MB_HEAD]; char path[PATH + 8]; };

/* Whether the file is a Mac program; its whole path into w->path. fib: fib_DirEntryType at 4, fib_Comment at 144 (dos/dos.h) */
static int mac_program(const char *name, struct look *w)
{
	u32 l, fh, n;
	int yes = 0;
	if (!(l = Lock(name))) return 0;
	if (dos(-102, l, w->fib, 0) && *(s32 *)(w->fib + 4) < 0 && dos(-402, l, w->path, PATH)) {
		const char *c = (const char *)w->fib + 144;
		if (c[0] == 'A' && c[1] == 'P' && c[2] == 'P' && c[3] == 'L' && c[4] == '/') {
			for (n = 0; w->path[n]; n++) ;
			w->path[n] = '.'; w->path[n + 1] = 'r'; w->path[n + 2] = 's'; w->path[n + 3] = 'r'; w->path[n + 4] = 'c'; w->path[n + 5] = 0;
			if ((fh = Lock(w->path))) { UnLock(fh); yes = 1; }
			w->path[n] = 0;
		} else if ((fh = dos(-30, name, 1005, 0))) {
			yes = dos(-42, fh, w->head, MB_HEAD) == MB_HEAD && mb_type(w->head) == 0x4150504C;      /* 'APPL' */
			dos(-36, fh, 0, 0);
		}
	}
	UnLock(l);
	return yes;
}

/* LoadSeg gave 0 for name: a segment (BPTR) for a Mac program, else 0 with LoadSeg's own error. Segment: length, next, code: lea path,a1;
 * jmp seg_run; the path */
u32 seg_for(const char *name)
{
	u32 err = IoErr(), n, seg = 0, *s;
	u8 *me = (u8 *)exec(-294, 0, 0, 0, 0);
	struct look *w;
	APTR_ win;
	if (!name || err == NOT_FOUND || me[8] != 13 || !*(u32 *)(me + 172)) return 0;      /* ln_Type NT_PROCESS; pr_CLI */
	if ((w = AllocVec(sizeof *w))) {
		win = *(APTR_ *)(me + 184);
		*(APTR_ *)(me + 184) = -1;                       /* pr_WindowPtr: no requester for what is only a look */
		if (mac_program(name, w)) {
			for (n = 0; w->path[n]; n++) ;
			if ((s = AllocVec(4 + 10 + n + 1))) {
				u8 *c = (u8 *)(s + 1);
				s[0] = 0;
				*(u32 *)c = 0x43FA0008;                    /* lea 8(pc),a1: 8 behind the word at 2 */
				*(u16 *)(c + 4) = 0x4EF9;
				*(u32 *)(c + 6) = (u32)seg_run;
				do c[10 + n] = (u8)w->path[n]; while (n--);
				exec(-636, 0, 0, 0, 0);                     /* CacheClearU */
				seg = (u32)s >> 2;
			}
		}
		*(APTR_ *)(me + 184) = win;
		FreeVec(w);
	}
	SetIoErr(seg ? 0 : err);
	return seg;
}

/* The command: C:OpenMacProgram "path" and what was typed behind the name. In quotes, * and " have a * before them (dos.library, ReadArgs) */
s32 program_run(u32 len, const char *args, const char *path)
{
	static const char tool[] = "C:OpenMacProgram";
	u32 n, k = 0, seg, err;
	s32 rc = 20;
	char *line;
	for (n = 0; path[n]; n++) ;
	if (!(line = AllocVec(2 * n + len + 8))) { dos(-474, 103, tool, 0); return rc; }
	line[k++] = '"';
	for (n = 0; path[n]; n++) { if (path[n] == '*' || path[n] == '"') line[k++] = '*'; line[k++] = path[n]; }
	line[k++] = '"'; line[k++] = ' ';
	for (n = 0; n < len && args[n] && args[n] != '\n'; n++) line[k++] = args[n];
	line[k++] = '\n'; line[k] = 0;
	if (!(seg = dos(-150, tool, 0, 0))) { err = IoErr(); dos(-474, err, tool, 0); }
	else {
		rc = run_command(DOSBase, seg, 65536, line, k);
		err = IoErr();
		dos(-156, seg, 0, 0);
	}
	FreeVec(line);
	SetIoErr(err);
	return rc;
}

/* Found by a second start: the first one's place among the public semaphores (struct SignalSemaphore: 46 bytes) */
static const char name[] = "MacProgramNames";
static u32 sem[12];

s32 hook_main(void)
{
	u8 *me;
	SysBase = *(void **)4;
	if (!(DOSBase = (void *)exec(-552, 37, 0, 0, "dos.library"))) return 20;
	me = (u8 *)exec(-294, 0, 0, 0, 0);
	if (!*(u32 *)(me + 172)) return 20;                 /* from a Shell only: its cli_Module holds this code */
	exec(-132, 0, 0, 0, 0);
	if (exec(-594, 0, 0, 0, name)) { exec(-138, 0, 0, 0, 0); return 0; }
	*(const char **)((u8 *)sem + 10) = name;             /* ln_Name */
	exec(-600, 0, 0, 0, sem);
	old_loadseg = exec(-420, new_loadseg, 0, -150, DOSBase);
	exec(-138, 0, 0, 0, 0);
	((u32 *)(*(u32 *)(me + 172) << 2))[15] = 0;           /* cli_Module: the Shell does not unload this code */
	return 0;
}
