/* LoadRecords: the program records of ENV:Records handed to the Kickstart extension (C:LoadRecords; docs/bootmenu.md
 * "Program records"). S:Startup-Sequence runs it once ENV: is assigned to the copy of ENVARC: (amiga/install.py).
 *  1. ENV:Records is read whole (at most 1 MB). None there: no records, and nothing is shown.
 *  2. Each line: a key (the program's WHDLoad slave file name or command name; in double quotes when it holds a
 *     space), then settings "Name=Value" separated by commas, in the words of amiga/records.h, compared without
 *     regard to case; ";" starts a comment. A line that does not follow this is named on the console with its
 *     number and the reason ("Not taken: ENV:Records line 4 (...)": the Shell's output and, in development builds,
 *     the extension's console, RTGINFO[8]) and skipped; so is a line whose key an earlier line has.
 *  3. The records go into a table (cart/diag.h struct rc_tab) in MEMF_PUBLIC memory, kept until the next start, whose
 *     address goes into the extension's cell D_RECORDS (found through its diagnostic table, RTGINFO[15]) under
 *     Forbid; a table a run before left there is freed. A run with no ENV:Records sets the cell to 0.
 * Return code 0, or 5 when a line was skipped or the records were not read or not handed over.
 * Started from Workbench, it replies the WBStartup message at the end. Library calls: register arguments per the
 * AmigaOS 3.1 autodocs (v40/fd), through lc(); one HUNK_CODE with RELOC32 (p96/elf2hunk.py). */
#include <exec/types.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include "../cart/diag.h"
#include "records.h"

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef int s32;

#define RTGINFO ((volatile u32 *)0x00F7F100)
#define MAXFILE (1u << 20)

/* ---- strings (LANGUAGE.md LR-10) ---- */
enum {
	S_DOS, S_PATH, S_NOT_TAKEN, S_NOT_READ, S_NOT_HANDED, S_R_NOKEY, S_R_QUOTE, S_R_LONGKEY, S_R_TWICEKEY, S_R_NOSET,
	S_R_MANY, S_R_NOEQ, S_R_EMPTY, S_R_UNKNOWN, S_R_VALUE, S_R_TWICE, S_R_BIG, S_R_NOMEM, S_R_NODIAG, S_R_NOCELL,
	S_LIST_SEP, S_COUNT
};
static const char *const str[S_COUNT] = {
	[S_DOS] = "dos.library",
	[S_PATH] = "ENV:Records",
	[S_NOT_TAKEN] = "Not taken: ENV:Records line %u (%s)\n",
	[S_NOT_READ] = "Not read: ENV:Records (%s)\n",
	[S_NOT_HANDED] = "Not handed over: the records of ENV:Records (%s)\n",
	[S_R_NOKEY] = "no key before the settings",
	[S_R_QUOTE] = "no closing quote",
	[S_R_LONGKEY] = "key longer than %u characters",
	[S_R_TWICEKEY] = "key already in line %u",
	[S_R_NOSET] = "no setting",
	[S_R_MANY] = "more than %u settings",
	[S_R_NOEQ] = "no \"=\" in \"%s\"",
	[S_R_EMPTY] = "a comma with no setting",
	[S_R_UNKNOWN] = "unknown setting \"%s\"",
	[S_R_VALUE] = "unknown value \"%s\" of %s (%s)",
	[S_R_TWICE] = "%s given twice",
	[S_R_BIG] = "larger than 1 MB",
	[S_R_NOMEM] = "no free memory",
	[S_R_NODIAG] = "no Kickstart extension with a diagnostic table",
	[S_R_NOCELL] = "no records cell in the Kickstart extension",
	[S_LIST_SEP] = ", ",
};

/* ---- entry and library calls ---- */
s32 lr_main(void);
__asm__(
	"\t.section .text.entry,\"ax\"\n"
	"\t.globl\t_start\n"
	"_start:\n"
	"\tmovem.l\t%d2-%d7/%a2-%a6, -(%sp)\n"
	"\tjsr\tlr_main\n"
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
	"\trts\n");
u32 lc(void *base, s32 lvo, u32 d0, u32 d1, u32 d2, u32 d3, u32 d4, u32 a0, u32 a1);
static void *SysBase, *DOSBase;
#define EX(lvo, d0, d1, a0, a1)  lc(SysBase, lvo, (u32)(d0), (u32)(d1), 0, 0, 0, (u32)(a0), (u32)(a1))
#define DS(lvo, d1, d2, d3)      lc(DOSBase, lvo, 0, (u32)(d1), (u32)(d2), (u32)(d3), 0, 0, 0)
#define Forbid()          EX(-132, 0, 0, 0, 0)
#define Permit()          EX(-138, 0, 0, 0, 0)
#define AllocMem(n, f)    EX(-198, n, f, 0, 0)
#define FreeMem(p, n)     EX(-210, n, 0, 0, p)
#define FindTask(n)       EX(-294, 0, 0, 0, n)
#define GetMsg(p)         EX(-372, 0, 0, p, 0)
#define ReplyMsg(m)       EX(-378, 0, 0, 0, m)
#define WaitPort(p)       EX(-384, 0, 0, p, 0)
#define CloseLibrary(b)   EX(-414, 0, 0, 0, b)
#define OpenLibrary(n, v) EX(-552, v, 0, 0, n)
#define Open(n, m)        DS(-30, n, m, 0)
#define Close(f)          DS(-36, f, 0, 0)
#define Read(f, b, n)     DS(-42, f, b, n)
#define Write(f, b, n)    DS(-48, f, b, n)
#define Output()          DS(-60, 0, 0, 0)
#define Seek(f, p, m)     DS(-66, f, p, m)
#define IoErr()           DS(-132, 0, 0, 0)
#define Fault(c, b, n)    lc(DOSBase, -468, 0, (u32)(c), 0, (u32)(b), (u32)(n), 0, 0)
#define MEMF_PUBLIC 1
#define MEMF_CLEAR 0x10000

/* ---- text ---- */
static u32 slen(const char *s) { u32 n = 0; while (s[n]) n++; return n; }
static void put(char **d, char *e, char c) { if (*d < e) *(*d)++ = c; }
/* a format of the string table: %s (a string), %u (an unsigned number); d gets at most size - 1 bytes and a 0 */
static void fmt(char *d, u32 size, int id, u32 a0, u32 a1, u32 a2)
{
	const char *f = str[id];
	char *e = d + size - 1;
	u32 arg[3] = { a0, a1, a2 }, k = 0;
	for (; *f; f++) {
		if (*f != '%' || (f[1] != 's' && f[1] != 'u')) { put(&d, e, *f); continue; }
		if (*++f == 's') { const char *s = (const char *)arg[k++]; while (*s) put(&d, e, *s++); }
		else {
			char n[12];
			u32 v = arg[k++], i = 0;
			do { n[i++] = (char)('0' + v % 10); v /= 10; } while (v);
			while (i) put(&d, e, n[--i]);
		}
	}
	*d = 0;
}
/* the extension's diagnostic table (RTGINFO[15], diag.h), or 0: only a pointer into the extension's block at $F00000
 * is followed (cart/link.ld; the -kernel bench keeps the block there too, and the handoff page's HWINFO magic is set
 * on the Mac ROM path only) */
static const struct dx_tab *ext_tab(void)
{
	u32 a = RTGINFO[DX_SLOT];
	const struct dx_tab *t = (const struct dx_tab *)a;
	if (a < 0x00F00000 || a >= 0x00F80000 || (a & 1) || t->magic != DX_MAGIC || t->version != DX_VERSION) return 0;
	return t;
}
/* a line on the Shell's output and, in development builds, on the extension's console (RTGINFO[8]: 0 in release
 * builds, cart/vecs.c) */
static void say(int id, u32 a0, u32 a1, u32 a2)
{
	static char b[400];
	u32 fh = Output();
	fmt(b, sizeof b, id, a0, a1, a2);
	if (fh) Write(fh, b, slen(b));
	if (ext_tab() && RTGINFO[8]) ((void (*)(const char *))RTGINFO[8])(b);
}

/* ---- parsing ---- */
static int sp(char c) { return c == ' ' || c == '\t'; }
static u8 fold(u8 c) { return (c >= 'a' && c <= 'z') || (c >= 0xE0 && c <= 0xFE && c != 0xF7) ? (u8)(c - 32) : c; }
/* text [s, e) against the word w, without regard to case, a run of spaces and tabs in s as one space */
static int weq(const char *s, const char *e, const char *w)
{
	while (s < e) {
		if (sp(*s)) { if (*w++ != ' ') return 0; while (s < e && sp(*s)) s++; continue; }
		if (fold((u8)*s++) != fold((u8)*w++)) return 0;
	}
	return !*w;
}
static void trim(const char **s, const char **e) { while (*s < *e && sp(**s)) (*s)++; while (*e > *s && sp((*e)[-1])) (*e)--; }
static void cut(char *d, u32 size, const char *s, const char *e) { u32 i = 0; while (s < e && i < size - 1) d[i++] = *s++; d[i] = 0; }

static char why[200];         /* the reason a line is not taken (parse_line) */
/* one line [s, e) without its line end: 0 = nothing on it, 1 = a record in r, -1 = not taken (why) */
static int parse_line(const char *s, const char *e, struct rc_ent *r)
{
	const char *k, *ke, *q;
	char a[64], b[64];
	int quoted = 0;
	u32 i, j;
	for (q = s; q < e; q++) {                                 /* a comment: ";" outside the quotes */
		if (*q == '"') quoted ^= 1;
		else if (*q == ';' && !quoted) { e = q; break; }
	}
	trim(&s, &e);
	if (s == e) return 0;
	for (i = 0; i < sizeof *r; i++) ((u8 *)r)[i] = 0;
	if (*s == '"') {
		k = ++s;
		while (s < e && *s != '"') s++;
		if (s == e) { fmt(why, sizeof why, S_R_QUOTE, 0, 0, 0); return -1; }
		ke = s++;
	} else {
		k = s;
		while (s < e && !sp(*s)) s++;
		ke = s;
		for (q = k; q < ke; q++) if (*q == '=' || *q == ',') { fmt(why, sizeof why, S_R_NOKEY, 0, 0, 0); return -1; }
	}
	if (k == ke) { fmt(why, sizeof why, S_R_NOKEY, 0, 0, 0); return -1; }
	if ((u32)(ke - k) > RC_KEY - 1) { fmt(why, sizeof why, S_R_LONGKEY, RC_KEY - 1, 0, 0); return -1; }
	cut(r->key, RC_KEY, k, ke);
	trim(&s, &e);
	if (s == e) { fmt(why, sizeof why, S_R_NOSET, 0, 0, 0); return -1; }
	while (s <= e) {                                          /* "Name=Value" parts between commas */
		const char *ps = s, *pe, *eq, *ns, *vs, *ve;
		const struct rc_name *nm = 0;
		while (s < e && *s != ',') s++;
		pe = s++;
		trim(&ps, &pe);
		if (ps == pe) { fmt(why, sizeof why, S_R_EMPTY, 0, 0, 0); return -1; }
		for (eq = ps; eq < pe && *eq != '='; eq++) ;
		if (eq == pe) { cut(a, sizeof a, ps, pe); fmt(why, sizeof why, S_R_NOEQ, (u32)a, 0, 0); return -1; }
		ns = ps; vs = eq + 1; ve = pe;
		trim(&ns, &eq); trim(&vs, &ve);
		for (i = 0; i < RC_NAMES && !nm; i++) if (weq(ns, eq, rc_names[i].name)) nm = &rc_names[i];
		if (!nm) { cut(a, sizeof a, ns, eq); fmt(why, sizeof why, S_R_UNKNOWN, (u32)a, 0, 0); return -1; }
		for (j = 0; j < nm->n && !weq(vs, ve, nm->w[j].word); j++) ;
		if (j == nm->n) {
			u32 n = 0;
			for (i = 0; i < nm->n; i++) {
				if (i) { cut(b + n, sizeof b - n, str[S_LIST_SEP], str[S_LIST_SEP] + 2); n = slen(b); }
				cut(b + n, sizeof b - n, nm->w[i].word, nm->w[i].word + slen(nm->w[i].word)); n = slen(b);
			}
			cut(a, sizeof a, vs, ve);
			fmt(why, sizeof why, S_R_VALUE, (u32)a, (u32)nm->name, (u32)b);
			return -1;
		}
		for (i = 0; i < r->n; i++) if (r->set[i].id == nm->id) { fmt(why, sizeof why, S_R_TWICE, (u32)nm->name, 0, 0); return -1; }
		if (r->n == RC_SETS) { fmt(why, sizeof why, S_R_MANY, RC_SETS, 0, 0); return -1; }
		r->set[r->n].id = nm->id; r->set[r->n].val = nm->w[j].val; r->n++;
	}
	return 1;
}
static int key_eq(const char *a, const char *b)
{
	while (*a && fold((u8)*a) == fold((u8)*b)) a++, b++;
	return fold((u8)*a) == fold((u8)*b);
}

/* ---- the extension's cell ---- */
static volatile u32 *records_cell(int *reason)
{
	const struct dx_tab *t = ext_tab();
	u32 p, i;
	if (!t) { *reason = S_R_NODIAG; return 0; }
	for (p = 0; p < t->nparts && p < 8; p++)
		for (i = 0; i < t->part[p].n; i++)
			if (t->part[p].ent[i].id == D_RECORDS && t->part[p].ent[i].size == 4) return (volatile u32 *)t->part[p].ent[i].addr;
	*reason = S_R_NOCELL;
	return 0;
}
/* the table into the cell (0: none), the one before freed; 0 = done, else the reason */
static int hand_over(struct rc_tab *t)
{
	int reason = 0;
	volatile u32 *cell = records_cell(&reason);
	struct rc_tab *old;
	if (!cell) return reason;
	Forbid();
	old = (struct rc_tab *)*cell;
	*cell = (u32)t;
	Permit();
	if (old && !((u32)old & 3) && old->magic == RC_MAGIC && old->version == RC_VERSION && old->size >= sizeof *old) {
		old->magic = 0;
		FreeMem(old, old->size);
	}
	return 0;
}

s32 lr_main(void)
{
	struct Process *me;
	struct Message *wb = 0;
	struct rc_tab *t = 0;
	struct rc_ent r;
	APTR win;
	char *buf = 0, *s, *e, *end;
	u32 fh, size = 0, n = 0, line, lines = 0, bad = 0, i, tsize = 0;
	s32 rc = 0, got;
	int reason;
	static char fault[100];

	SysBase = *(void **)4;
	me = (struct Process *)FindTask(0);
	if (!me->pr_CLI) { WaitPort(&me->pr_MsgPort); wb = (struct Message *)GetMsg(&me->pr_MsgPort); }
	DOSBase = (void *)OpenLibrary(str[S_DOS], 37);
	if (!DOSBase) goto done;

	win = me->pr_WindowPtr;
	me->pr_WindowPtr = (APTR)-1;                             /* no requester for a missing ENV: */
	fh = Open(str[S_PATH], MODE_OLDFILE);
	me->pr_WindowPtr = win;
	if (!fh) {
		u32 err = IoErr();
		if (err == ERROR_OBJECT_NOT_FOUND) {                  /* no records: an older table goes */
			hand_over(0);
		} else {
			Fault(err, fault, sizeof fault);
			say(S_NOT_READ, (u32)fault, 0, 0);
			rc = 5;
		}
		goto done;
	}
	Seek(fh, 0, OFFSET_END);                                  /* returns the old position; the next, the end */
	size = (u32)Seek(fh, 0, OFFSET_BEGINNING);
	if ((s32)size < 0) goto rd_err;
	if (size > MAXFILE) { Close(fh); say(S_NOT_READ, (u32)str[S_R_BIG], 0, 0); rc = 5; goto done; }
	buf = (char *)AllocMem(size + 1, MEMF_PUBLIC);
	if (!buf) { Close(fh); say(S_NOT_READ, (u32)str[S_R_NOMEM], 0, 0); rc = 5; goto done; }
	got = (s32)Read(fh, buf, size);
	if (got < 0) {
rd_err:
		Fault(IoErr(), fault, sizeof fault);
		Close(fh);
		say(S_NOT_READ, (u32)fault, 0, 0);
		rc = 5;
		goto done;
	}
	Close(fh);
	end = buf + got;

	/* first pass: the records the table needs room for; second: reported, checked for keys given before, stored */
	for (s = buf; s < end; s = e + 1) {
		for (e = s; e < end && *e != '\n'; e++) ;
		lines++;
		if (parse_line(s, e > s && e[-1] == '\r' ? e - 1 : e, &r) > 0) n++;
	}
	tsize = sizeof *t + n * sizeof(struct rc_ent);
	t = (struct rc_tab *)AllocMem(tsize, MEMF_PUBLIC | MEMF_CLEAR);
	if (!t) { say(S_NOT_READ, (u32)str[S_R_NOMEM], 0, 0); rc = 5; goto done; }
	for (s = buf, line = 1; s < end; s = e + 1, line++) {
		int k;
		for (e = s; e < end && *e != '\n'; e++) ;
		k = parse_line(s, e > s && e[-1] == '\r' ? e - 1 : e, &r);
		if (k > 0) {
			for (i = 0; i < t->n && !key_eq(t->ent[i].key, r.key); i++) ;
			if (i < t->n) { fmt(why, sizeof why, S_R_TWICEKEY, t->ent[i].line, 0, 0); k = -1; }
		}
		if (k < 0) { say(S_NOT_TAKEN, line, (u32)why, 0); bad++; continue; }
		if (k > 0) {                                          /* by bytes: no memcpy in a -nostdlib build */
			r.line = line;
			for (i = 0; i < sizeof r; i++) ((u8 *)&t->ent[t->n])[i] = ((const u8 *)&r)[i];
			t->n++;
		}
	}
	t->magic = RC_MAGIC; t->version = RC_VERSION; t->size = tsize; t->lines = lines; t->bad = bad;
	if (bad) rc = 5;
	reason = hand_over(t);
	if (reason) { say(S_NOT_HANDED, (u32)str[reason], 0, 0); FreeMem(t, tsize); rc = 5; }

done:
	if (buf) FreeMem(buf, size + 1);
	if (DOSBase) CloseLibrary(DOSBase);
	if (wb) { Forbid(); ReplyMsg(wb); }
	return rc;
}
