/* OpenMacProgram REMOVE [ALL]: takes Macintosh Software Support off the system that runs, as it came by the extra (install.py):
 * the line of MacProgramNames in S:User-Startup, the files of the support and what it has kept (KEPT, ENVARC:Macintosh). The volume Documents holds the user's own
 * files: it stays, with its journal and its mount entry, and is named, unless ALL is given. In the place of the program comes the one that says what is
 * missing (missing.c), which L:MacFileSystem's icons need; without that handler nothing.
 * The program itself goes last: after a failure it is there for another run.
 * s32 mac_remove(sys, dos, all): 0, 5 where Documents stays, 10 where something could not be removed; each such file is named in the output. */
#include "macprog.h"
#include "macbin.h"
#define KEPT "SYS:Macintosh"
#define PROGRAM "C:OpenMacProgram"
#define STARTUP "S:User-Startup"
#define LINE "C:MacProgramNames"
#define DOS(o, d1, d2, d3) lc(dosb, o, 0, (u32)(d1), (u32)(d2), (u32)(d3), 0, 0, 0, 0)
#define EXEC(o, d0, d1, a0, a1) lc(sysb, o, d0, d1, 0, 0, (u32)(a0), (u32)(a1), 0, 0)
extern const u8 missing_prog[], missing_end[];              /* opener/embed.S */
static void *sysb, *dosb;
static s32 rc;

static void bad(const char *name, u32 err) { DOS(-474, err, name, 0); rc = 10; }      /* PrintFault */
/* a file in use gives no lock and is there all the same (DOC0: has the image of Documents open): only "object not found" and "directory not found" are none */
static int there(const char *name) { u32 l = DOS(-84, name, -2, 0), e; if (l) { DOS(-90, l, 0, 0); return 1; } e = DOS(-132, 0, 0, 0); return e != 205 && e != 204; }
/* deleted, a protected one too; one that is not there is none */
static void del(const char *name)
{
	u32 e;
	if (!there(name)) return;
	DOS(-186, name, 0, 0);
	if (!DOS(-72, name, 0, 0)) { e = DOS(-132, 0, 0, 0); bad(name, e); }
}
/* file name in the drawer dir, into to */
static void join(char *to, const char *dir, const char *name) { while (*dir) *to++ = *dir++; *to++ = '/'; while ((*to++ = *name++)) ; }

/* new contents: written whole under another name, then the names change places. protection: as the file had, 0 (rwed) for one that is new */
static int put(const char *name, const char *tmp, const char *old, const u8 *data, u32 n, u32 bits)
{
	u32 f = DOS(-30, tmp, 1006, 0), e;
	int good = f && DOS(-48, f, data, n) == n;
	if (!good) e = DOS(-132, 0, 0, 0);
	if (f && !DOS(-36, f, 0, 0) && good) { good = 0; e = DOS(-132, 0, 0, 0); }
	if (good) {
		DOS(-186, tmp, bits, 0);
		DOS(-72, old, 0, 0);
		if (there(name) && !DOS(-78, name, old, 0)) { good = 0; e = DOS(-132, 0, 0, 0); }
		else if (!DOS(-78, tmp, name, 0)) { good = 0; e = DOS(-132, 0, 0, 0); DOS(-78, old, name, 0); }
	}
	if (good) del(old); else { DOS(-72, tmp, 0, 0); bad(name, e); }
	return good;
}
static u8 low(u8 c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
/* S:User-Startup without each line that has the command LINE as its first word */
static void startup(void)
{
	static u32 fib[65];
	static const char cmd[] = LINE;
	u32 l = DOS(-84, STARTUP, -2, 0), f, n = 0, i, k, s, e, m = 0; u8 *b = 0;
	if (!l) return;
	if (DOS(-102, l, fib, 0)) n = fib[31];                    /* fib_Size at 124, fib_Protection at 116 */
	DOS(-90, l, 0, 0);
	if (n && !(b = (u8 *)EXEC(-684, n, 1, 0, 0))) { bad(STARTUP, 103); return; }
	if (!n) return;
	if (!(f = DOS(-30, STARTUP, 1005, 0)) || DOS(-42, f, b, n) != n) { e = DOS(-132, 0, 0, 0); if (f) DOS(-36, f, 0, 0); bad(STARTUP, e); EXEC(-690, 0, 0, 0, b); return; }
	DOS(-36, f, 0, 0);
	for (s = 0; s < n; s = e) {
		for (e = s; e < n && b[e] != '\n'; e++) ;
		if (e < n) e++;
		for (i = s; i < e && (b[i] == ' ' || b[i] == '\t'); i++) ;
		for (k = 0; cmd[k] && i + k < e && low(b[i + k]) == low(cmd[k]); k++) ;
		if (!cmd[k] && (i + k == e || b[i + k] <= ' ' || b[i + k] == ';')) continue;
		for (i = s; i < e; i++) b[m++] = b[i];
	}
	if (m != n) put(STARTUP, STARTUP ".new", STARTUP ".old", b, m, fib[29]);
	EXEC(-690, 0, 0, 0, b);
}
/* the layers of changes, whatever their numbers: each is looked for from the start again, as the drawer has changed */
static void layers(void)
{
	static u32 fib[65]; static const char head[] = "Changes-"; char path[140]; const char *n; u32 l, k; s32 was;
	for (;;) {
		int found = 0;
		if (!(l = DOS(-84, KEPT, -2, 0))) return;
		if (DOS(-102, l, fib, 0)) while (!found && DOS(-108, l, fib, 0)) {
			n = (const char *)fib + 8;
			for (k = 0; head[k] && n[k] == head[k]; k++) ;
			if (!head[k]) { join(path, KEPT, n); found = 1; }
		}
		DOS(-90, l, 0, 0);
		was = rc; rc = 0;
		if (found) del(path);
		if (!found || rc) { if (!rc) rc = was; return; }
		rc = was;
	}
}

s32 mac_remove(void *sys, void *dos, int all)
{
	static const char *const files[] = { LINE, "ENVARC:Macintosh/Macintosh.prefs", "ENVARC:Macintosh", "ENV:Macintosh/Macintosh.prefs", "ENV:Macintosh",
		"SYS:Prefs/Macintosh Compatibility", "SYS:Prefs/Macintosh Compatibility.info", KEPT "/ParameterRAM", KEPT "/Extensions" };
	static char at[4][DOCS_NAME + 9]; const char *const docs[] = { at[0], at[1], at[2], "SYS:Devs/DOSDrivers/DOC0", "SYS:Devs/DOSDrivers/DOC0.info", KEPT };
	u32 i, busy, *win; int stays;
	sysb = sys; dosb = dos; rc = 0;
	EXEC(-132, 0, 0, 0, 0); busy = EXEC(-390, 0, 0, 0, "OpenMacProgram"); EXEC(-138, 0, 0, 0, 0);      /* FindPort: a Mac OS runs */
	if (busy) { bad(PROGRAM, 202); return rc; }
	win = (u32 *)(EXEC(-294, 0, 0, 0, 0) + 184); i = *win; *win = ~0u; busy = i;                        /* pr_WindowPtr: no requester */
	docs_where(at[3]);                                      /* the image where its mount entry says (kept.c) */
	for (i = 0; i < 3; i++) { char *d = at[i]; const char *p = at[3]; while (*p) *d++ = *p++; for (p = i == 1 ? ".new" : i ? ".journal" : ""; (*d++ = *p++); ) ; }
	startup();
	for (i = 0; i < sizeof files / sizeof *files; i++) del(files[i]);
	layers();
	stays = !all && there(docs[0]);
	if (!stays) {
		DOS(-726, "DOC0:", -1, 0);                              /* Inhibit: the handler gives the image back */
		for (i = 0; i < sizeof docs / sizeof *docs; i++) del(docs[i]);
	}
	if (!rc) {
		if (there("L:MacFileSystem")) put(PROGRAM, PROGRAM ".new", PROGRAM ".old", missing_prog, (u32)(missing_end - missing_prog), 0);
		else del(PROGRAM);
	}
	*win = busy;
	if (!rc && stays) { DOS(-948, "Kept: SYS:Devs/DOSDrivers/DOC0, ", 0, 0); DOS(-948, at[0], 0, 0); DOS(-948, "\n", 0, 0); rc = 5; }      /* PutStr */
	else if (!rc) DOS(-948, "Removed: Macintosh Software Support\n", 0, 0);
	return rc;
}
