/* InstallExtras: puts the extras of the install CD on an AmigaOS system (SYS:Install/InstallExtras; docs/install.md
 * "Extras" has the format of the drawers, extras.py fills them).
 *   InstallExtras TO <volume or drawer of the system> <extra> ... [FROM <drawer>]
 *   InstallExtras TO <system> LIST [FROM <drawer>]
 * FROM: the drawer of the extras, PROGDIR:Extras when left out. Its file List names the extras, one a line, in the
 * order they are installed in; the drawer of each holds the file Extra (lines of a word and its fields, separated by
 * TABs), Files (a tree copied onto the system), Spare (files that an action of Extra takes) and Block.
 *
 * An extra is made whole or not at all:
 *  1. Every file it changes is written whole into the drawer Extras.tmp on the system's volume, when it differs from
 *     what is there (contents, protection bits); nothing of the system is touched. Extras.tmp/Files lists the changes.
 *  2. The drawer becomes Extras.new, and by Rename each old file goes into it and the new one to its place.
 *  3. The drawer becomes Extras.old and is deleted (discard).
 * A failure in 1 deletes Extras.tmp; one in 2 is undone by Rename from the list. So is a run that the Mac's switch
 * ended: the next one finds Extras.new and undoes it first; Extras.tmp and Extras.old are only deleted.
 * An extra with nothing to change changes nothing.
 * Return code: 0 every extra installed or already there, 10 one or more not installed (the system as it was before
 * each of these), 20 nothing done, or a file not put back.
 * Library calls: register arguments per the AmigaOS 3.1 autodocs (v40/fd), through lc(); one HUNK_CODE with
 * RELOC32 (p96/elf2hunk.py). Runs on a stack of its own (StackSwap), the Shell's is 4 KB. */
#include <exec/types.h>
#include <exec/memory.h>
#include <exec/tasks.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/dosasl.h>

typedef unsigned char u8;
typedef unsigned int u32;
typedef int s32;

#define PATHMAX 512
#define STACK   32768
#define MAXEXTRA 32
#define MAXFIELD 8

/* ---- strings ---- */
enum {
	S_DOS, S_TEMPLATE, S_FROM, S_LIST, S_EXTRA, S_FILES, S_SPARE, S_BLOCKFILE, S_TMP, S_NEW, S_OLD, S_JOURNAL, S_NEWN, S_OLDN,
	S_USER, S_STARTUP, S_DID, S_SAME, S_NOT, S_UNDONE, S_NOTBACK, S_NOTE, S_R_ARGS, S_R_TARGET, S_R_LIST, S_R_UNKNOWN, S_R_EXTRA,
	S_R_NEEDS, S_R_WORD, S_R_MEM, S_R_FAULT, S_R_ICON, S_LINE, S_INSTALLED, S_ABSENT, S_OPEN, S_PREFS, S_WHDLOAD,
	S_WHDPREFS, S_VIEWER, S_NEWICON, S_NOENV, S_COUNT
};
static const char *const str[S_COUNT] = {
	[S_DOS] = "dos.library",
	[S_TEMPLATE] = "TO/A/K,EXTRAS/M,FROM/K,LIST/S",
	[S_FROM] = "PROGDIR:Extras",
	[S_LIST] = "List",
	[S_EXTRA] = "Extra",
	[S_FILES] = "Files",
	[S_SPARE] = "Spare",
	[S_BLOCKFILE] = "Block",
	[S_TMP] = "Extras.tmp",
	[S_NEW] = "Extras.new",
	[S_OLD] = "Extras.old",
	[S_JOURNAL] = "Files",
	[S_NEWN] = "%ldn",
	[S_OLDN] = "%ldo",
	[S_USER] = "S/User-Startup",
	[S_STARTUP] = "S/Startup-Sequence",
	[S_DID] = "Installed: %s\n",
	[S_SAME] = "No change: %s\n",
	[S_NOT] = "Not installed: %s (%s)\n",
	[S_UNDONE] = "Put back: the files of a run that was interrupted\n",
	[S_NOTBACK] = "Not put back: %s\n",
	[S_NOTE] = "Not added: the line %s (%s)\n",
	[S_R_ARGS] = "Not understood: the arguments (%s)\n",
	[S_R_TARGET] = "Not found: the Workbench partition %s\n",
	[S_R_LIST] = "Not read: the extras (%s)\n",
	[S_R_UNKNOWN] = "Not found: the extra %s\n",
	[S_R_EXTRA] = "its drawer not read: %s",
	[S_R_NEEDS] = "%s is not on the partition",
	[S_R_WORD] = "\"%s\" not understood",
	[S_R_MEM] = "no free memory",
	[S_R_FAULT] = "%s: %s",
	[S_R_ICON] = "%s: not an icon",
	[S_LINE] = "%s\t%s\t%ld\t%s\t%s\t%s\t%ld\t%s\t%s\t%s\t%s\t%s\n",
	[S_INSTALLED] = "installed",
	[S_ABSENT] = "absent",
	[S_OPEN] = "open",
	[S_PREFS] = "S/WHDLoad.prefs",
	[S_WHDLOAD] = "C/WHDLoad",
	[S_WHDPREFS] = "Storage/WHDLoad/WHDLoad.prefs",
	[S_VIEWER] = "SYS:Utilities/MultiView",
	[S_NEWICON] = "*** DON'T EDIT THE FOLLOWING LINES!! ***",
	[S_NOENV] = "no copy of ENVARC: or Assign of ENV: in S:Startup-Sequence",
};

/* ---- entry and library calls ---- */
s32 ex_main(void);
__asm__(
	"\t.section .text.entry,\"ax\"\n"
	"\t.globl\t_start\n"
	"_start:\n"
	"\tmovem.l\t%d2-%d7/%a2-%a6, -(%sp)\n"
	"\tjsr\tex_main\n"
	"\tmovem.l\t(%sp)+, %d2-%d7/%a2-%a6\n"
	"\trts\n"
	"\t.text\n"
	/* u32 lc(base, lvo, d0, d1, d2, d3, d4, a0, a1) */
	"\t.globl\tlc\n"
	"lc:\n"
	"\tmovem.l\t%d2-%d7/%a2-%a6, -(%sp)\n"
	"\tmove.l\t48(%sp), %a6\n"
	"\tmove.l\t52(%sp), %d7\n"
	"\tmovem.l\t56(%sp), %d0-%d4/%a0-%a1\n"
	"\tjsr\t0(%a6, %d7.l)\n"
	"\tmovem.l\t(%sp)+, %d2-%d7/%a2-%a6\n"
	"\trts\n"
	/* s32 on_stack(fn, struct StackSwapStruct *): fn() on that stack; exec StackSwap(a0) -732 */
	"\t.globl\ton_stack\n"
	"on_stack:\n"
	"\tmovem.l\t%d2-%d7/%a2-%a6, -(%sp)\n"
	"\tmove.l\t48(%sp), %a2\n"
	"\tmove.l\t52(%sp), %a3\n"
	"\tmove.l\t4.w, %a6\n"
	"\tmove.l\t%a3, %a0\n"
	"\tjsr\t-732(%a6)\n"
	"\tjsr\t(%a2)\n"
	"\tmove.l\t%d0, %d2\n"
	"\tmove.l\t4.w, %a6\n"
	"\tmove.l\t%a3, %a0\n"
	"\tjsr\t-732(%a6)\n"
	"\tmove.l\t%d2, %d0\n"
	"\tmovem.l\t(%sp)+, %d2-%d7/%a2-%a6\n"
	"\trts\n"
	/* exec RawDoFmt's putch: a3 the buffer */
	"\t.globl\tputch_fn\n"
	"putch_fn:\n"
	"\tmove.b\t%d0, (%a3)+\n"
	"\trts\n"
	"\t.globl\trawfmt\n"
	"rawfmt:\n"
	"\tmovem.l\t%a2-%a3/%a6, -(%sp)\n"
	"\tmove.l\t16(%sp), %a0\n"
	"\tmove.l\t20(%sp), %a1\n"
	"\tmove.l\t24(%sp), %a3\n"
	"\tlea\tputch_fn, %a2\n"
	"\tmove.l\t4.w, %a6\n"
	"\tjsr\t-522(%a6)\n"
	"\tmovem.l\t(%sp)+, %a2-%a3/%a6\n"
	"\trts\n");
u32 lc(void *base, s32 lvo, u32 d0, u32 d1, u32 d2, u32 d3, u32 d4, u32 a0, u32 a1);
s32 on_stack(s32 (*fn)(void), struct StackSwapStruct *s);
void rawfmt(const char *f, const u32 *args, char *out);
static void *SysBase, *DOSBase;
#define EX(lvo, d0, d1, a0, a1)  lc(SysBase, lvo, (u32)(d0), (u32)(d1), 0, 0, 0, (u32)(a0), (u32)(a1))
#define DS(lvo, d1, d2, d3)      lc(DOSBase, lvo, 0, (u32)(d1), (u32)(d2), (u32)(d3), 0, 0, 0)
#define FindTask(n)       (void *)EX(-294, 0, 0, 0, n)
#define CloseLibrary(b)   EX(-414, 0, 0, 0, b)
#define OpenLibrary(n, v) (void *)EX(-552, v, 0, 0, n)
#define AllocVec(n, f)    (void *)EX(-684, n, f, 0, 0)
#define FreeVec(p)        EX(-690, 0, 0, 0, p)
#define Open(n, m)        DS(-30, n, m, 0)
#define Close(f)          DS(-36, f, 0, 0)
#define Read(f, b, n)     (s32)DS(-42, f, b, n)
#define Write(f, b, n)    (s32)DS(-48, f, b, n)
#define DeleteFile(n)     (s32)DS(-72, n, 0, 0)
#define Rename(a, b)      (s32)DS(-78, a, b, 0)
#define Lock(n, m)        DS(-84, n, m, 0)
#define UnLock(l)         DS(-90, l, 0, 0)
#define Examine(l, f)     (s32)DS(-102, l, f, 0)
#define ExNext(l, f)      (s32)DS(-108, l, f, 0)
#define CreateDir(n)      DS(-120, n, 0, 0)
#define IoErr()           (s32)DS(-132, 0, 0, 0)
#define SetProtection(n, b) (s32)DS(-186, n, b, 0)
#define SetFileDate(n, d) (s32)DS(-396, n, d, 0)
#define Fault(c, b, n)    lc(DOSBase, -468, 0, (u32)(c), 0, (u32)(b), (u32)(n), 0, 0)
#define CheckSignal(m)    DS(-792, m, 0, 0)
#define ReadArgs(t, a)    DS(-798, t, a, 0)
#define FreeArgs(r)       DS(-858, r, 0, 0)
#define PutStr(s)         DS(-948, s, 0, 0)

/* ---- text ---- */
static u32 slen(const char *s) { u32 n = 0; while (s[n]) n++; return n; }
static char low(char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }
static int same(const char *a, const char *b) { while (*a && low(*a) == low(*b)) a++, b++; return !*a && !*b; }
static void copy(void *d, const void *s, u32 n) { u8 *a = d; const u8 *b = s; while (n--) *a++ = *b++; }
/* where t is in the n bytes at s, without regard to case when nocase; 0: not there */
static char *find(const char *s, u32 n, const char *t, int nocase)
{
	u32 l = slen(t), i, k;
	for (i = 0; i + l <= n; i++) {
		for (k = 0; k < l && (nocase ? low(s[i + k]) == low(t[k]) : s[i + k] == t[k]); k++) ;
		if (k == l) return (char *)s + i;
	}
	return 0;
}
/* d = a, then b with the separator a path needs; a path over PATHMAX is cut, and dos.library does not find it */
static char *join(char *d, const char *a, const char *b)
{
	u32 n = 0;
	while (*a && n < PATHMAX - 2) d[n++] = *a++;
	if (n && *b && d[n - 1] != ':' && d[n - 1] != '/') d[n++] = '/';
	while (*b && n < PATHMAX - 1) d[n++] = *b++;
	d[n] = 0;
	return d;
}
static char line[2 * PATHMAX + 256];
static void say(int id, u32 a, u32 b) { u32 v[2] = { a, b }; rawfmt(str[id], v, line); PutStr(line); }

/* ---- failures: why says what is wrong ---- */
static char why[PATHMAX + 128];
static int bad(int id, const char *a, const char *b) { u32 v[2] = { (u32)a, (u32)b }; rawfmt(str[id], v, why); return -1; }
static int fault(const char *path, s32 code)
{
	static char text[84];
	Fault(code, text, sizeof text);
	return bad(S_R_FAULT, path, text);
}

/* ---- files ---- */
static char root[PATHMAX], from[PATHMAX];
static struct FileInfoBlock fib __attribute__((aligned(4)));

/* 0: no such object, 1: a file, 2: a drawer; its FileInfoBlock in fib */
static int info(const char *path)
{
	u32 l = Lock(path, SHARED_LOCK);
	int r = 0;
	if (!l) return 0;
	if (Examine(l, &fib)) r = fib.fib_DirEntryType > 0 ? 2 : 1;
	UnLock(l);
	return r;
}

/* a file whole, in memory of its own (one byte more, 0); 0: not read (why) */
static u8 *load(const char *path, u32 *len)
{
	u32 fh, n;
	u8 *b;
	if (info(path) != 1) { s32 e = IoErr(); fault(path, e ? e : ERROR_OBJECT_WRONG_TYPE); return 0; }
	n = (u32)fib.fib_Size;
	if (!(b = AllocVec(n + 1, MEMF_PUBLIC))) { bad(S_R_MEM, 0, 0); return 0; }
	if (!(fh = Open(path, MODE_OLDFILE)) || (n && Read(fh, b, n) != (s32)n)) {
		fault(path, IoErr());
		if (fh) Close(fh);
		FreeVec(b);
		return 0;
	}
	Close(fh);
	b[n] = 0;
	*len = n;
	return b;
}

/* the changes of the extra at hand, in order: a drawer to make, or a file whose new contents are Extras.tmp/<n>n */
struct change { struct change *next, *prev; u32 n; int dir; char path[1]; };
static struct change *first, *last;
static u32 nchange;
static char p1[PATHMAX], p2[PATHMAX];

static void forget(void)
{
	while (first) { struct change *c = first; first = c->next; FreeVec(c); }
	last = 0; nchange = 0;
}
static int note(const char *rel, int dir)
{
	u32 l = slen(rel);
	struct change *c = AllocVec(sizeof *c + l, MEMF_PUBLIC);
	if (!c) return bad(S_R_MEM, 0, 0);
	copy(c->path, rel, l + 1);
	c->n = ++nchange; c->dir = dir; c->next = 0; c->prev = last;
	if (last) last->next = c; else first = c;
	last = c;
	return 0;
}
/* <system>/<drawer>/<n>n or <n>o */
static char *held(char *d, int drawer, int which, u32 n)
{
	char name[16], t[16 + 32];
	rawfmt(str[which], &n, name);
	join(t, str[drawer], name);
	return join(d, root, t);
}
/* deletes the drawer of that name on the system with its files (it holds no drawers) */
static int drop(int drawer)
{
	static struct FileInfoBlock f __attribute__((aligned(4)));
	static char path[PATHMAX];
	u32 l;
	if (!info(join(p1, root, str[drawer]))) return 0;
	for (;;) {
		int more;
		if (!(l = Lock(p1, SHARED_LOCK))) return -1;
		more = Examine(l, &f) && ExNext(l, &f);
		UnLock(l);
		if (!more) break;
		join(path, p1, (char *)f.fib_FileName);
		SetProtection(path, 0);
		if (!DeleteFile(path)) return -1;
	}
	return DeleteFile(p1) ? 0 : -1;
}

static int write_file(const char *path, const void *b, u32 len)
{
	u32 fh = Open(path, MODE_NEWFILE);
	s32 e = 0;
	if (!fh) return fault(path, IoErr());
	if (len && Write(fh, b, len) != (s32)len) e = IoErr();
	if (!Close(fh) && !e) e = IoErr();
	return e ? fault(path, e) : 0;
}

/* Extras.tmp, made when the first change is noted */
static int staged(void)
{
	u32 l;
	if (nchange) return 0;
	if (!(l = CreateDir(join(p1, root, str[S_TMP])))) return fault(p1, IoErr());
	UnLock(l);
	return 0;
}

/* the drawers rel lies in (rel itself as well when whole), as far as they are missing on the system */
static int drawers(const char *rel, int whole)
{
	static char d[PATHMAX];
	u32 i;
	for (i = 0; rel[i] && i < PATHMAX - 1; i++) {
		struct change *c;
		int k;
		d[i] = rel[i];
		if (rel[i + 1] != '/' && !(whole && !rel[i + 1])) continue;
		d[i + 1] = 0;
		for (c = first; c && !(c->dir && same(c->path, d)); c = c->next) ;
		if (c || (k = info(join(p1, root, d))) == 2) continue;
		if (k) return fault(d, ERROR_OBJECT_WRONG_TYPE);
		if (staged() || note(d, 1)) return -1;
	}
	return 0;
}

/* rel is to hold these bytes, with the protection bits given (-1: those it has, else none set) and the date (0: now);
 * noted only when the system's file differs. The archive bit, which backup programs set, does not count */
static int put(const char *rel, const void *b, u32 len, s32 bits, struct DateStamp *date)
{
	int k = info(join(p1, root, rel));
	if (CheckSignal(SIGBREAKF_CTRL_C)) return fault(rel, ERROR_BREAK);
	if (k == 2) return fault(rel, ERROR_OBJECT_WRONG_TYPE);
	if (bits < 0) bits = k ? fib.fib_Protection : 0;
	if (k && (u32)fib.fib_Size == len && !((fib.fib_Protection ^ bits) & 0xFF & ~FIBF_ARCHIVE)) {
		u32 n, i = 0;
		u8 *o = load(p1, &n);
		if (!o) return -1;
		while (i < len && o[i] == ((const u8 *)b)[i]) i++;
		FreeVec(o);
		if (i == len) return 0;
	}
	if (drawers(rel, 0) || staged() || note(rel, 0)) return -1;
	if (write_file(held(p2, S_TMP, S_NEWN, nchange), b, len)) return -1;
	if (!SetProtection(p2, bits & ~FIBF_ARCHIVE)) return fault(rel, IoErr());
	if (date) SetFileDate(p2, date);
	return 0;
}

/* the state before the changes noted, from what lies in Extras.new; -1: a file not put back (why) */
static int undo(void)
{
	struct change *c;
	int r = 0;
	for (c = last; c; c = c->prev) {
		join(p1, root, c->path);
		if (c->dir) { if (info(p1) == 2) DeleteFile(p1); continue; }
		if (!info(held(p2, S_NEW, S_NEWN, c->n)) && info(p1) && !Rename(p1, p2)) r = fault(c->path, IoErr());
		if (info(held(p2, S_NEW, S_OLDN, c->n)) && !Rename(p2, p1)) r = fault(c->path, IoErr());
	}
	return r;
}

/* the list of the changes: "D" or "F" and the path, the n-th line for change n */
static int journal(void)
{
	struct change *c;
	u32 n = 0;
	char *b, *q;
	int r;
	for (c = first; c; c = c->next) n += slen(c->path) + 2;
	if (!(b = q = AllocVec(n + 1, MEMF_PUBLIC))) return bad(S_R_MEM, 0, 0);
	for (c = first; c; c = c->next) {
		u32 l = slen(c->path);
		*q++ = c->dir ? 'D' : 'F';
		copy(q, c->path, l); q += l;
		*q++ = '\n';
	}
	r = write_file(join(p1, join(p2, root, str[S_TMP]), str[S_JOURNAL]), b, n);
	FreeVec(b);
	return r;
}

/* Extras.new deleted once its list no longer counts: a run that ends in the middle of this must leave nothing that the
 * next one would undo. So it first becomes Extras.old or, if that cannot be, loses its list */
static int discard(void)
{
	if (Rename(join(p1, root, str[S_NEW]), join(p2, root, str[S_OLD]))) return drop(S_OLD);
	join(p1, join(p2, root, str[S_NEW]), str[S_JOURNAL]);
	SetProtection(p1, 0);
	return DeleteFile(p1) ? drop(S_NEW) : -1;
}

/* Extras.new of a run that did not end: its list read and undone (without a list: discard did not end); the other two
 * drawers deleted */
static int recover(void)
{
	u32 n, i, s;
	u8 *b;
	drop(S_TMP); drop(S_OLD);
	if (!info(join(p1, root, str[S_NEW]))) return 0;
	if (!info(join(p2, p1, str[S_JOURNAL]))) return drop(S_NEW) ? fault(str[S_NEW], IoErr()) : 0;
	if (!(b = load(p2, &n))) return -1;
	for (i = s = 0; i < n; i++) if (b[i] == '\n') {
		b[i] = 0;
		if (i > s && note((char *)b + s + 1, b[s] == 'D')) { FreeVec(b); return -1; }
		s = i + 1;
	}
	FreeVec(b);
	if (undo()) return -1;
	forget();
	say(S_UNDONE, 0, 0);
	return discard() ? fault(str[S_NEW], IoErr()) : 0;
}

/* the changes noted, made; the system is as before when it returns -1, and not whole when it returns -2 */
static int commit(void)
{
	struct change *c;
	int r = 0;
	if (journal() || !Rename(join(p1, root, str[S_TMP]), join(p2, root, str[S_NEW]))) {
		if (!why[0]) fault(str[S_NEW], IoErr());
		return -1;
	}
	for (c = first; c && !r; c = c->next) {
		join(p1, root, c->path);
		if (c->dir) {
			u32 l = CreateDir(p1);
			if (l) UnLock(l); else r = fault(c->path, IoErr());
		} else if ((info(p1) && !Rename(p1, held(p2, S_NEW, S_OLDN, c->n))) || !Rename(held(p2, S_NEW, S_NEWN, c->n), p1)) r = fault(c->path, IoErr());
	}
	if (r) {
		static char keep[sizeof why];
		copy(keep, why, sizeof why);
		if (undo()) return -2;
		copy(why, keep, sizeof why);
		discard();
		return -1;
	}
	discard();
	return 0;
}

/* ---- trees ---- */
static char tree[PATHMAX];

/* fn for every file below the drawer tree (its name in tree, the FileInfoBlock given), drawers deep; links are left out */
static int walk(int (*fn)(struct FileInfoBlock *), int (*dir)(void))
{
	u32 at = slen(tree), l = Lock(tree, SHARED_LOCK);
	struct FileInfoBlock *f;
	int r = 0;
	if (!l) return fault(tree, IoErr());
	if (!(f = AllocVec(sizeof *f, MEMF_PUBLIC))) { UnLock(l); return bad(S_R_MEM, 0, 0); }
	if (!Examine(l, f)) r = fault(tree, IoErr());
	while (!r && ExNext(l, f)) {
		join(p1, tree, (char *)f->fib_FileName);
		copy(tree, p1, slen(p1) + 1);
		if (f->fib_DirEntryType == ST_USERDIR) { if (!dir || !(r = dir())) r = walk(fn, dir); }
		else if (f->fib_DirEntryType == ST_FILE) r = fn(f);
		tree[at] = 0;
	}
	if (!r && IoErr() != ERROR_NO_MORE_ENTRIES) r = fault(tree, IoErr());
	FreeVec(f);
	UnLock(l);
	return r;
}
static u32 skip;                        /* bytes of tree before the path on the system */
static int copy_file(struct FileInfoBlock *f)
{
	u32 n;
	u8 *b = load(tree, &n);
	int r;
	if (!b) return -1;
	r = put(tree + skip, b, n, f->fib_Protection & 0xFF, &f->fib_Date);
	FreeVec(b);
	return r;
}
static int copy_dir(void) { return drawers(tree + skip, 1); }

/* ---- icons: workbench/workbench.h DiskObject (78 bytes), OldDrawerData (56) when do_DrawerData, the two gadget
 * images (struct Image, 20 bytes, and its planes when it has data), default tool, tool types (bytes of the array,
 * 4 (n + 1), then the strings) and tool window, each string as its length and its bytes, then the rest (DrawerData2,
 * the picture of OS 3.5: "FORM") ---- */
#define RDL(p) (*(u32 *)(p))
struct icon { u8 *d; u32 len, tool, types, window, rest, ntypes; };
static u32 text_end(struct icon *i, u32 p)
{
	if (!p || p + 4 > i->len || RDL(i->d + p) > i->len - p - 4) return 0;
	return p + 4 + RDL(i->d + p);
}
static int parse(struct icon *i, u8 *d, u32 len)
{
	u32 p = 78, k;
	i->d = d; i->len = len; i->ntypes = 0;
	if (len < 78 || d[0] != 0xE3 || d[1] != 0x10) return -1;
	if (RDL(d + 66)) p += 56;
	for (k = 22; k <= 26; k += 4) if (RDL(d + k)) {
		const short *m = (const short *)(d + p);
		if (p + 20 > len) return -1;
		p += 20 + (RDL(d + p + 10) ? (u32)((m[2] + 15) / 16 * 2) * (u32)m[3] * (u32)m[4] : 0);
		if (p > len) return -1;
	}
	i->tool = p;
	if (RDL(d + 50) && !(p = text_end(i, p))) return -1;
	i->types = p;
	if (RDL(d + 54)) {
		if (p + 4 > len) return -1;
		k = i->ntypes = RDL(d + p) / 4 - 1;
		for (p += 4; k; k--) if (!(p = text_end(i, p))) return -1;
	}
	i->window = p;
	if (RDL(d + 70) && !(p = text_end(i, p))) return -1;
	i->rest = p;
	return 0;
}
static char *type_of(struct icon *i, u32 n)
{
	u32 p = i->types + 4;
	while (n--) p = text_end(i, p);
	return (char *)i->d + p + 4;
}
static u8 *add_text(u8 *q, const char *s) { u32 l = slen(s) + 1; RDL(q) = l; copy(q + 4, s, l); return q + 4 + l; }
static u8 *add_bytes(u8 *q, struct icon *i, u32 a, u32 b) { copy(q, i->d + a, b - a); return q + (b - a); }
/* is the tool type s the option o (alone or with "=...", spaces around it) */
static int option(const char *s, const char *o)
{
	while (*s == ' ') s++;
	while (*o && low(*s) == low(*o)) s++, o++;
	while (*s == ' ') s++;
	return !*o && (!*s || *s == '=');
}

/* the icon d (n bytes) made into the kind wanted, in o (n + 256 bytes); its length, or 0: not an icon.
 *  Tool    a tool without default tool and tool types, unplaced, stack 8192
 *  Text    a project for MultiView, the same otherwise
 *  Drawer  as it is, unplaced
 *  Mount   as it is, without the tool type ACTIVATE (in parentheses or with a value too)
 * Tool and Text keep the picture: the tool types of NewIcons from their first line on, and the "FORM" of OS 3.5 */
static u32 remake(const char *kind, u8 *d, u32 n, u8 *o)
{
	struct icon i;
	int text = same(kind, "Text"), tool = same(kind, "Tool");
	u8 *q;
	u32 k, m = 0;
	if (parse(&i, d, n)) return 0;
	q = add_bytes(o, &i, 0, i.tool);
	if (text || tool || same(kind, "Drawer")) RDL(o + 58) = RDL(o + 62) = 0x80000000;       /* NO_ICON_POSITION */
	if (text || tool) {
		if (RDL(o + 66)) return 0;
		o[48] = text ? 4 : 3;                                                          /* WBPROJECT, WBTOOL */
		RDL(o + 50) = text; RDL(o + 54) = 0; RDL(o + 70) = 0; RDL(o + 74) = 8192;
		if (text) q = add_text(q, str[S_VIEWER]);
		for (k = 0; k < i.ntypes && !same(type_of(&i, k), str[S_NEWICON]); k++) ;
		if (k < i.ntypes) {
			if (k && same(type_of(&i, k - 1), " ")) k--;
			RDL(o + 54) = 1;
			RDL(q) = 4 * (i.ntypes - k + 1); q += 4;
			for (; k < i.ntypes; k++) q = add_text(q, type_of(&i, k));
		}
		if (n >= i.rest + 4 && RDL(d + i.rest) == 0x464F524D) q = add_bytes(q, &i, i.rest, n);
		return (u32)(q - o);
	}
	q = add_bytes(q, &i, i.tool, i.types);
	if (same(kind, "Mount") && RDL(d + 54)) {
		u8 *count = q;
		q += 4;
		for (k = 0; k < i.ntypes; k++) {
			char *s = type_of(&i, k);
			if (option(*s == '(' ? s + 1 : s, "ACTIVATE") || same(s, "(ACTIVATE)")) continue;
			q = add_text(q, s); m++;
		}
		RDL(count) = 4 * (m + 1);
		if (m < i.ntypes) RDL(o + 54) = m > 0;         /* none left: no array */
		if (!RDL(o + 54)) q = count;
	} else q = add_bytes(q, &i, i.types, i.window);
	return (u32)(add_bytes(q, &i, i.window, n) - o);
}

/* ---- the actions of the file Extra ---- */
static char *field[MAXFIELD];
static int nfield;
static char xdir[PATHMAX], src[PATHMAX];        /* the extra's drawer; the file an action reads */

static const char *name_of(const char *p) { const char *n = p; for (; *p; p++) if (*p == '/' || *p == ':') n = p + 1; return n; }
static char *spare(const char *path) { static char t[PATHMAX]; return join(src, join(t, xdir, str[S_SPARE]), name_of(path)); }

/* Take <path> <kind> <source> ...: the first source that the system has, else Spare/<name of the first one> */
static int take(void)
{
	int k;
	u32 n;
	u8 *b, *o;
	for (k = 3; k < nfield && info(join(src, root, field[k])) != 1; k++) ;
	if (k == nfield) spare(field[3]);
	if (!(b = load(src, &n))) return -1;
	if (same(field[2], "Copy")) k = put(field[1], b, n, 0, 0);
	else if (!(o = AllocVec(n + 256, MEMF_PUBLIC))) k = bad(S_R_MEM, 0, 0);
	else {
		k = (n = remake(field[2], b, n, o)) ? put(field[1], o, n, 0, 0) : bad(S_R_ICON, src, 0);
		FreeVec(o);
	}
	FreeVec(b);
	return k;
}

/* Drawer <path> <file>: the drawer, made only when <file> is not on the system */
static int drawer(void) { return info(join(p1, root, field[2])) ? 0 : drawers(field[1], 1); }

/* the version of a library's or class's file: its RomTag (exec/resident.h: RTC_MATCHWORD, rt_Version +11, rt_Type +12,
 * NT_LIBRARY); 0: none */
static u32 version_of(const u8 *b, u32 n)
{
	u32 i;
	for (i = 0; i + 26 <= n; i += 2) if (b[i] == 0x4A && b[i + 1] == 0xFC && b[i + 12] == 9) return b[i + 11];
	return 0;
}
/* Version <path> <old> <newer>: Spare/<name> takes the place of the class there, unless that is of version <newer> or
 * above; one below version <old> is kept beside it as <path>.old, once */
static int version(void)
{
	const char *q;
	u32 n, lo = 0, hi = 0, v;
	u8 *b;
	int r = 0;
	for (q = field[2]; *q; q++) lo = lo * 10 + (u32)(*q - '0');
	for (q = field[3]; *q; q++) hi = hi * 10 + (u32)(*q - '0');
	if (info(join(src, root, field[1])) == 1) {
		static char old[PATHMAX];
		u32 l = slen(field[1]);
		if (!(b = load(src, &n))) return -1;
		v = version_of(b, n);
		copy(old, field[1], l); copy(old + l, ".old", 5);
		if (v < lo && !info(join(p2, root, old))) r = put(old, b, n, 0, 0);
		FreeVec(b);
		if (r || v >= hi) return r;
	}
	if (!(b = load(spare(field[1]), &n))) return -1;
	r = put(field[1], b, n, 0, 0);
	FreeVec(b);
	return r;
}

/* a text file of the system, with room for more bytes after it; an empty one when it is missing */
static char *text(const char *rel, u32 *n, u32 more)
{
	u8 *b = 0;
	char *t;
	*n = 0;
	if (info(join(src, root, rel)) == 1 && !(b = load(src, n))) return 0;
	if (!(t = AllocVec(*n + more + 2, MEMF_PUBLIC | MEMF_CLEAR))) bad(S_R_MEM, 0, 0);
	else copy(t, b ? (char *)b : "", *n);
	if (b) FreeVec(b);
	return t;
}

/* Line <text>: the last line of S:User-Startup, when the text is nowhere in it */
static int user_line(void)
{
	u32 n, l = slen(field[1]);
	char *t = text(str[S_USER], &n, l + 2);
	int r = 0;
	if (!t) return -1;
	if (!find(t, n, field[1], 0)) {
		if (n && t[n - 1] != '\n') t[n++] = '\n';
		copy(t + n, field[1], l); n += l;
		t[n++] = '\n';
		r = put(str[S_USER], t, n, -1, 0);
	}
	FreeVec(t);
	return r;
}

/* t (n bytes) without the bytes from s to e and the rest of e's line; where they began, or at when that is before it */
static char *cut(char *t, u32 *n, char *s, char *e, char *at)
{
	while (e < t + *n && *e != '\n') e++;
	if (e < t + *n) e++;
	copy(s, e, (u32)(t + *n - e));
	*n -= (u32)(e - s);
	return !at || s < at ? s : at;
}
/* Block <begin> <end> [<command>]: the file Block in S:User-Startup, in the place of the block that stands between these
 * marks or, under another name, between a ";BEGIN " and the next ";END " with the command between them; else at the
 * end */
static int user_block(void)
{
	u32 n, m;
	u8 *b = load(join(src, xdir, str[S_BLOCKFILE]), &m);
	char *t, *at = 0, *s, *e;
	int k, r;
	if (!b) return -1;
	if (!(t = text(str[S_USER], &n, m + 2))) { FreeVec(b); return -1; }
	while ((s = find(t, n, field[1], 0)) && (e = find(s, n - (u32)(s - t), field[2], 0))) at = cut(t, &n, s, e, at);
	for (s = t; nfield > 3 && (s = find(s, n - (u32)(s - t), ";BEGIN ", 0)) && (e = find(s, n - (u32)(s - t), ";END ", 0)); ) {
		if (find(s, (u32)(e - s), field[3], 1)) at = cut(t, &n, s, e, at);
		else s = e;
	}
	if (!at) {
		while (n && t[n - 1] == '\n') n--;
		if (n) t[n++] = '\n';
		at = t + n;
	}
	for (k = (int)(t + n - at) - 1; k >= 0; k--) at[k + m] = at[k];
	copy(at, b, m);
	r = put(str[S_USER], t, n + m, -1, 0);
	FreeVec(b); FreeVec(t);
	return r;
}

/* does the line at s (to its end e) start with that command, "C:" before it or not; its arguments */
static const char *command(const char *s, const char *e, const char *name)
{
	while (s < e && (*s == ' ' || *s == '\t')) s++;
	if (e - s > 2 && low(s[0]) == 'c' && s[1] == ':') s += 2;
	while (*name && s < e && low(*s) == low(*name)) s++, name++;
	return !*name && (s == e || *s == ' ' || *s == '\t' || *s == ';') ? s : 0;
}
/* EnvLine <text>: the line <text> (a command) in S:Startup-Sequence after both the copy of ENVARC: and the Assign of
 * ENV:, and after the EndIF of the IFs they stand in; nothing when the command is there already. A
 * Startup-Sequence without them stays as it is, with a note */
static int env_line(void)
{
	u32 n, l = slen(field[1]), depth = 0, done = 0;
	char *t = text(str[S_STARTUP], &n, l + 2), *s, *e, *at = 0, *end;
	const char *a;
	int r = 0, copied = 0, assigned = 0;
	if (!t) return -1;
	end = t + n;
	for (s = t; s < end; s = e < end ? e + 1 : end) {
		for (e = s; e < end && *e != '\n'; e++) ;
		if (command(s, e, low(field[1][0]) == 'c' && field[1][1] == ':' ? field[1] + 2 : field[1])) { FreeVec(t); return 0; }
		if (done) continue;
		if (command(s, e, "IF")) depth++;
		if (command(s, e, "EndIF") && depth) depth--;
		if (!copied && (a = command(s, e, "Copy")) && find(a, (u32)(e - a), "ENVARC:", 1)) copied = 1;
		if (!assigned && (a = command(s, e, "Assign"))) {
			while (a < e && *a == ' ') a++;
			if (a < e && *a == '>') { while (a < e && *a != ' ') a++; while (a < e && *a == ' ') a++; }
			if (e - a > 4 && find(a, 4, "ENV:", 1) && (a[4] == ' ' || a[4] == '\t')) assigned = 1;
		}
		if (copied && assigned && !depth) { at = e < end ? e + 1 : e; done = 1; }
	}
	if (!at) say(S_NOTE, (u32)field[1], (u32)str[S_NOENV]);
	else {
		u32 k, rest = (u32)(end - at);
		if (at > t && at[-1] != '\n') { *at++ = '\n'; n++; }
		for (k = rest; k; k--) at[k - 1 + l + 1] = at[k - 1];
		copy(at, field[1], l);
		at[l] = '\n';
		r = put(str[S_STARTUP], t, n + l + 1, -1, 0);
	}
	FreeVec(t);
	return r;
}

/* WHDLoad <option> ...: on a system with C:WHDLoad the first option switched on in S:WHDLoad.prefs (its line with ";"
 * before it, else a new last line; the other options, which WHDLoad refuses there, taken out), and all of them
 * tool types of every icon whose default tool is WHDLoad */
static int whd_icon(struct FileInfoBlock *f)
{
	u32 l = slen(tree), n, k, t, add = 0;
	struct icon i;
	u8 *b, *o, *q;
	int r = 0;
	(void)f;
	if (l < 6 || !same(tree + l - 5, ".info")) return 0;
	if (!(b = load(tree, &n))) return -1;
	if (parse(&i, b, n) || !RDL(b + 50) || !same(name_of((char *)b + i.tool + 4), "WHDLoad")) { FreeVec(b); return 0; }
	if (!(o = AllocVec(n + 256, MEMF_PUBLIC))) { FreeVec(b); return bad(S_R_MEM, 0, 0); }
	q = add_bytes(o, &i, 0, i.types);
	if (!RDL(o + 54)) RDL(o + 54) = 1;
	q += 4;
	for (k = 1; k < (u32)nfield; k++) {
		for (t = 0; t < i.ntypes && !option(type_of(&i, t), field[k]); t++) ;
		if (t == i.ntypes) { q = add_text(q, field[k]); add++; }
	}
	if (add) {
		RDL(o + i.types) = 4 * (i.ntypes + add + 1);
		if (i.ntypes) q = add_bytes(q, &i, i.types + 4, i.window);
		q = add_bytes(q, &i, i.window, n);
		r = put(tree + skip, o, (u32)(q - o), -1, 0);
	}
	FreeVec(o); FreeVec(b);
	return r;
}
static int whdload(void)
{
	u32 n, s, e, l = slen(field[1]);
	char *t, *hit = 0;
	int k, r = 0, set = 0;
	if (info(join(src, root, str[S_WHDLOAD])) != 1) return 0;
	if (info(join(src, root, str[S_PREFS])) != 1) {
		u8 *b = load(join(src, join(p2, xdir, str[S_FILES]), str[S_WHDPREFS]), &n);
		if (!b) return -1;
		r = put(str[S_PREFS], b, n, 0, 0);
		FreeVec(b);
	} else {
		if (!(t = text(str[S_PREFS], &n, l + 2))) return -1;
		for (s = 0; s < n; s = e) {
			u32 a, w;
			for (e = s; e < n && t[e] != '\n'; e++) ;
			if (e < n) e++;
			for (a = s; a < e && (t[a] == ' ' || t[a] == '\t'); a++) ;
			for (w = a; w < e && t[w] != ' ' && t[w] != '\t' && t[w] != ';' && t[w] != '\n'; w++) ;
			for (k = 2; k < nfield; k++) if (w - a == slen(field[k]) && find(t + a, w - a, field[k], 1)) {
				copy(t + s, t + e, n - e); n -= e - s; e = s;
				break;
			}
			if (e == s) continue;
			if (w - a == l && find(t + a, l, field[1], 1)) set = 1;
			if (t[a] == ';' && !hit) {
				for (w = a + 1; w < e && (t[w] == ' ' || t[w] == '\t'); w++) ;
				if (e - w >= l && find(t + w, l, field[1], 1) && (!t[w + l] || t[w + l] == ' ' || t[w + l] == '\t' || t[w + l] == ';' || t[w + l] == '\n')) hit = t + a;
			}
		}
		if (!set && hit) { copy(hit, hit + 1, (u32)(t + n - hit - 1)); n--; }
		else if (!set) {
			if (n && t[n - 1] != '\n') t[n++] = '\n';
			copy(t + n, field[1], l); n += l;
			t[n++] = '\n';
		}
		r = put(str[S_PREFS], t, n, -1, 0);
		FreeVec(t);
	}
	if (r) return r;
	copy(tree, root, slen(root) + 1);
	skip = slen(root);
	if (tree[skip - 1] != ':' && tree[skip - 1] != '/') skip++;
	return walk(whd_icon, 0);
}

/* ---- the extras ---- */
struct extra { char *key, *title, *text, *mark, *needs, *open, *group, *level, *lack, *beside[MAXFIELD + 1]; u8 *file; u32 len, kb, place; int on; };
static struct extra ex[MAXEXTRA];
static int nex;

/* the next line of b from at on, split into field[]; the next line's place, or 0 at the end. ";": a comment */
static u32 split(char *b, u32 n, u32 at)
{
	for (;;) {
		u32 s = at;
		if (at >= n) return 0;
		while (at < n && b[at] != '\n') at++;
		b[at++] = 0;
		if (!b[s] || b[s] == ';') continue;
		for (nfield = 0; nfield < MAXFIELD; ) {
			field[nfield++] = b + s;
			while (b[s] && b[s] != '\t') s++;
			if (!b[s]) break;
			b[s++] = 0;
		}
		return at;
	}
}
static char *drawer_of(struct extra *x) { return join(xdir, from, x->key); }

/* what the file Extra says of the extra; the file is read again for its actions. A system's S:User-Startup with the
 * text of an Unless line in it leaves the extra not chosen at the start, for that line's reason; so does a system
 * without one of the files of a Files line */
static int describe(struct extra *x, int system)
{
	u32 at = 0, n = 0;
	char *us = system ? text(str[S_USER], &n, 0) : 0;
	if (system && !us) return -1;
	if (!(x->file = load(join(src, drawer_of(x), str[S_EXTRA]), &x->len))) { if (us) FreeVec(us); return -1; }
	x->title = x->key; x->text = "";
	while ((at = split((char *)x->file, x->len, at))) {
		char **f = field;
		if (nfield < 2) continue;
		if (same(f[0], "Title")) x->title = f[1];
		else if (same(f[0], "Text")) x->text = f[1];
		else if (same(f[0], "Mark")) x->mark = f[1];
		else if (same(f[0], "Needs")) x->needs = f[1];
		else if (same(f[0], "Size")) { const char *q; for (q = f[1]; *q; q++) x->kb = x->kb * 10 + (u32)(*q - '0'); }
		else if (same(f[0], "Group") && nfield > 2) { const char *q; x->group = f[1]; for (q = f[2]; *q; q++) x->place = x->place * 10 + (u32)(*q - '0'); }
		else if (same(f[0], "Level")) x->level = f[1];
		else if (same(f[0], "Beside") && nfield > 2) { int i; x->lack = f[1]; for (i = 2; i < nfield; i++) x->beside[i - 2] = f[i]; }
		else if (same(f[0], "Unless") && us && nfield > 2 && find(us, n, f[1], 1)) x->open = f[2];
		else if (same(f[0], "Files") && system) { int i; for (i = 2; i < nfield; i++) if (info(join(p1, root, f[i])) != 1) x->open = f[1]; }
	}
	if (us) FreeVec(us);
	return 0;
}
static int there(struct extra *x) { return x->mark && info(join(p1, root, x->mark)) == 1; }
/* the one that x needs, when it is not on the partition, else 0 */
static struct extra *missing(struct extra *x)
{
	int k;
	if (x->needs) for (k = 0; k < nex; k++) if (same(ex[k].key, x->needs) && !there(&ex[k])) return &ex[k];
	return 0;
}
/* keys divided by commas, into to[PATHMAX] */
static u32 keys_of(char *to, char **l)
{
	char *q = to;
	int n;
	for (n = 0; l[n]; n++) { const char *o = l[n]; if (n) *q++ = ','; while (*o && q < to + PATHMAX - 2) *q++ = *o++; }
	*q = 0;
	return (u32)to;
}

static const struct { const char *word; int fields; int (*fn)(void); } action[] = {
	{ "Take", 4, take }, { "Version", 4, version }, { "Line", 2, user_line }, { "Block", 3, user_block },
	{ "EnvLine", 2, env_line }, { "WHDLoad", 2, whdload }, { "Drawer", 3, drawer },
};
static const char *const says[] = { "Title", "Text", "Mark", "Needs", "Size", "Unless", "Group", "Level", "Beside", "Files" };

/* the changes of an extra noted and its new files written: its tree, then its actions */
static int prepare(struct extra *x)
{
	u32 n, at = 0, k;
	u8 *b;
	int r = 0;
	struct extra *m = missing(x);
	if (m) return bad(S_R_NEEDS, m->title, 0);
	if (!(b = load(join(src, drawer_of(x), str[S_EXTRA]), &n))) return -1;
	if (info(join(tree, xdir, str[S_FILES])) == 2) {
		skip = slen(tree) + 1;
		r = walk(copy_file, copy_dir);
	}
	while (!r && (at = split((char *)b, n, at))) {
		for (k = 0; k < sizeof says / sizeof *says && !same(field[0], says[k]); k++) ;
		if (k < sizeof says / sizeof *says) continue;
		for (k = 0; k < sizeof action / sizeof *action && !same(field[0], action[k].word); k++) ;
		if (k == sizeof action / sizeof *action || nfield < action[k].fields) r = bad(S_R_WORD, field[0], 0);
		else r = action[k].fn();
	}
	FreeVec(b);
	return r;
}

/* 0: installed or nothing to change, 1: not installed, the system as before, -1: not put back */
static int install(struct extra *x)
{
	int r;
	why[0] = 0;
	if (prepare(x)) r = -1;
	else if (!nchange) { say(S_SAME, (u32)x->title, 0); return 0; }
	else r = commit();
	forget();
	if (!r) { say(S_DID, (u32)x->title, 0); return 0; }
	if (r == -2) say(S_NOTBACK, (u32)why, 0);
	else drop(S_TMP);
	say(S_NOT, (u32)x->title, (u32)why);
	return r == -2 ? -1 : 1;
}

static u32 arg[4];
static u8 *keys;

static s32 run(void)
{
	char **want = (char **)arg[1];
	u32 n, at = 0;
	int k, r, rc = 0;
	join(root, (char *)arg[0], "");
	join(from, arg[2] ? (char *)arg[2] : str[S_FROM], "");
	if (info(root) != 2) { say(S_R_TARGET, (u32)root, 0); return 20; }
	if (!(keys = load(join(src, from, str[S_LIST]), &n))) { say(S_R_LIST, (u32)why, 0); return 20; }
	while (nex < MAXEXTRA && (at = split((char *)keys, n, at))) ex[nex++].key = field[0];
	for (; want && *want; want++) {
		for (k = 0; k < nex && !same(ex[k].key, *want); k++) ;
		if (k == nex) { say(S_R_UNKNOWN, (u32)*want, 0); return 20; }
		ex[k].on = 1;
	}
	for (k = 0; k < nex; k++) if (describe(&ex[k], arg[3] != 0)) { say(S_R_LIST, (u32)why, 0); return 20; }
	if (arg[3]) {
		for (k = 0; k < nex; k++) {
			struct extra *x = &ex[k];
			int in = there(x);
			static char beside[PATHMAX];
			u32 v[12] = { (u32)x->key, (u32)str[in ? S_INSTALLED : x->open ? S_OPEN : S_ABSENT], x->kb, (u32)x->title,
			             (u32)x->text, (u32)(x->needs ? x->needs : ""),
			             x->place, (u32)(x->group ? x->group : ""), (u32)(x->level ? x->level : ""), keys_of(beside, x->beside),
			             (u32)(x->lack ? x->lack : ""), (u32)(!in && x->open ? x->open : "") };
			rawfmt(str[S_LINE], v, line);
			PutStr(line);
		}
		return 0;
	}
	if (recover()) { say(S_NOTBACK, (u32)why, 0); return 20; }
	for (k = 0; k < nex; k++) if (ex[k].on) {
		r = install(&ex[k]);
		if (r < 0) return 20;
		if (r) rc = 10;
	}
	return rc;
}

s32 ex_main(void)
{
	struct Process *me;
	struct StackSwapStruct ss;
	u8 *stack;
	APTR window;
	u32 ra;
	s32 rc = 20, k;
	SysBase = *(void **)4;
	me = FindTask(0);
	if (!me->pr_CLI || !(DOSBase = OpenLibrary(str[S_DOS], 37))) return 20;
	if (!(ra = ReadArgs(str[S_TEMPLATE], arg))) { say(S_R_ARGS, (u32)str[S_TEMPLATE], 0); goto out; }
	if ((arg[1] != 0) == (arg[3] != 0)) say(S_R_ARGS, (u32)str[S_TEMPLATE], 0);
	else if ((stack = AllocVec(STACK, MEMF_PUBLIC))) {
		window = me->pr_WindowPtr;
		me->pr_WindowPtr = (APTR)-1;             /* a full or missing volume is an error, not a requester */
		ss.stk_Lower = stack; ss.stk_Upper = (u32)stack + STACK; ss.stk_Pointer = (APTR)(stack + STACK);
		rc = on_stack(run, &ss);
		me->pr_WindowPtr = window;
		forget();
		for (k = 0; k < nex; k++) if (ex[k].file) FreeVec(ex[k].file);
		if (keys) FreeVec(keys);
		FreeVec(stack);
	}
	FreeArgs(ra);
out:
	CloseLibrary(DOSBase);
	return rc;
}
