/* LoadRecords: the program records of ENV:Records handed to the Kickstart extension (C:LoadRecords; docs/bootmenu.md
 * "Program records"). S:Startup-Sequence runs it once ENV: is assigned to the copy of ENVARC: (amiga/install.py).
 *  1. ENV:Records is read whole (at most 1 MB). None there: no records, and nothing is shown.
 *  2. Each line: a key (the program's WHDLoad slave file name or command name; in double quotes when it holds a
 *     space), then settings "Name=Value" separated by commas, in the words of amiga/records.h, compared without
 *     regard to case; ";" starts a comment. A line that does not follow this is named on the console with its
 *     number and the reason ("Not taken: ENV:Records line 4 (...)": the Shell's output and, in development builds,
 *     the extension's console, RTGINFO[8]) and skipped; so is a line whose key an earlier line has.
 *     A setting C2P= names a c2p routine (parse_c2p below); its record buffers go into the table's block.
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
#define MAXC2P  (1u << 20)                                      /* bytes of a c2p routine's record buffers at most */

/* ---- strings (LANGUAGE.md LR-10) ---- */
enum {
	S_DOS, S_PATH, S_NOT_TAKEN, S_NOT_READ, S_NOT_HANDED, S_R_NOKEY, S_R_QUOTE, S_R_LONGKEY, S_R_TWICEKEY, S_R_NOSET,
	S_R_MANY, S_R_NOEQ, S_R_EMPTY, S_R_UNKNOWN, S_R_VALUE, S_R_TWICE, S_R_BIG, S_R_NOMEM, S_R_NODIAG, S_R_NOCELL,
	S_R_C2P_SIG, S_R_C2P_WORD, S_R_C2P_NEED, S_R_C2P_RANGE, S_C2P, S_LIST_SEP, S_COUNT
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
	[S_R_C2P_SIG] = "C2P: no routine bytes first (8 to 32 bytes in hex)",
	[S_R_C2P_WORD] = "C2P: \"%s\" not understood",
	[S_R_C2P_NEED] = "C2P: no %s",
	[S_R_C2P_RANGE] = "C2P: %s out of range",
	[S_C2P] = "C2P",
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

/* C2P=<the routine's first bytes in hex> <name>:<value> ... (docs/bootmenu.md "Program records"; cart/diag.h struct
 * rc_c2p, struct dx_c2p): the names below; numbers decimal or hex after "$"; registers d0-d7, a0-a7; a value of the
 * context "@<offset>", ".w" after it for 2 bytes, "<<<n>" after that to shift it left */
enum { CW_CHUNKY, CW_PLANES, CW_STEP, CW_DEPTH, CW_SIZE, CW_CHUNKROW, CW_PLANEROW, CW_RECORDS, CW_CONTEXT, CW_WIDTH,
       CW_ROWS, CW_OFFSET, CW_IF, CW_WIDE, CW_TALL, CW_DISPLACED, CW_N };
static const char *const c2p_word[CW_N] = { "chunky", "planes", "step", "depth", "size", "chunkrow", "planerow", "records",
                                            "context", "width", "rows", "offset", "if", "wide", "tall", "displaced" };
static int digit(char c, u32 b)
{
	int d = c >= '0' && c <= '9' ? c - '0' : fold((u8)c) >= 'A' && fold((u8)c) <= 'F' ? fold((u8)c) - 'A' + 10 : 99;
	return d < (int)b ? d : -1;
}
static int num(const char **p, const char *e, u32 *v)
{
	const char *s = *p;
	u32 x = 0, b = 10, n = 0;
	int d;
	if (s < e && *s == '$') { b = 16; s++; }
	while (s < e && (d = digit(*s, b)) >= 0 && n < 9) { x = x * b + (u32)d; s++; n++; }
	*p = s; *v = x;
	return n && (s == e || digit(*s, b) < 0);
}
static int reg(const char **p, const char *e)
{
	const char *s = *p;
	u8 c;
	if (e - s < 2 || s[1] < '0' || s[1] > '7' || ((c = fold((u8)s[0])) != 'D' && c != 'A')) return -1;
	*p = s + 2;
	return (c == 'A' ? 8 : 0) + s[1] - '0';
}
static int cval(const char **p, const char *e, struct dx_c2p_val *f)
{
	const char *s = *p;
	u32 v, sh = 0;
	int neg = 0;
	if (s == e || *s++ != '@') return 0;
	if (s < e && *s == '-') { neg = 1; s++; }
	if (!num(&s, e, &v) || v > 32767) return 0;
	f->size = 4;
	if (e - s >= 2 && s[0] == '.' && fold((u8)s[1]) == 'W') { f->size = 2; s += 2; }
	if (e - s >= 2 && s[0] == '<' && s[1] == '<') { s += 2; if (!num(&s, e, &sh) || sh > 16) return 0; }
	f->off = (short)(neg ? -(s32)v : (s32)v); f->shl = (u8)sh;
	*p = s;
	return 1;
}
/* the value [s, e) of C2P into c: 0, or -1 (why) */
static int parse_c2p(const char *s, const char *e, struct rc_c2p *c)
{
	struct dx_c2p *t = &c->t;
	const char *ts, *te, *v;
	char a[64];
	u32 i, k, x, y, z, have = 0;
	int r, plist = 0;
	for (i = 0; i < sizeof *c; i++) ((u8 *)c)[i] = 0;
	t->nrec = 2;
	for (ts = s; s < e && !sp(*s); s++) ;
	if (((s - ts) & 1) || s - ts < 16 || s - ts > 2 * RC_SIG) { fmt(why, sizeof why, S_R_C2P_SIG, 0, 0, 0); return -1; }
	for (i = 0; ts + 2 * i < s; i++) {
		int h = digit(ts[2 * i], 16), l = digit(ts[2 * i + 1], 16);
		if (h < 0 || l < 0) { fmt(why, sizeof why, S_R_C2P_SIG, 0, 0, 0); return -1; }
		c->sig[i] = (u8)(h << 4 | l);
	}
	c->nsig = (u8)i;
	for (;;) {
		while (s < e && sp(*s)) s++;
		if (s == e) break;
		for (ts = s; s < e && !sp(*s); s++) ;
		te = s;
		for (v = ts; v < te && *v != ':'; v++) ;
		for (k = 0; k < CW_N && (v == te || !weq(ts, v, c2p_word[k])); k++) ;
		if (k == CW_N) goto bad;
		v++;
		r = 0;
		switch (k) {
		case CW_CHUNKY: if ((r = reg(&v, te)) >= 0) t->rck = (u8)r; else if (!cval(&v, te, &t->ck)) goto bad; break;
		case CW_PLANES:
			if (v < te && *v == '(') { v++; plist = 1; }
			if ((r = reg(&v, te)) < 0 || (plist && (v == te || *v++ != ')'))) goto bad;
			t->rpl = (u8)r;
			break;
		case CW_STEP: if (!num(&v, te, &x) || !x) goto bad; t->pstep = x; break;
		case CW_DEPTH: if (!num(&v, te, &x) || x - 1 > 7) goto range; t->depth = (u8)x; break;
		case CW_SIZE:
			if (!num(&v, te, &x) || v == te || fold((u8)*v++) != 'X' || !num(&v, te, &y)) goto bad;
			if (!x || (x & 31) || x > 4096 || !y || y > 4096) goto range;
			t->w = (u16)x; t->h = (u16)y;
			break;
		case CW_CHUNKROW: if (!num(&v, te, &x) || x > 65535) goto range; t->cmod = (u16)x; break;
		case CW_PLANEROW: if (!num(&v, te, &x) || !x || x > 65535) goto range; t->bpr = (u16)x; break;
		case CW_RECORDS: if (!num(&v, te, &x) || x - 1 >= DX_C2P_REC) goto range; t->nrec = (u8)x; break;
		case CW_CONTEXT:
			if (te - v >= 2 && fold((u8)v[0]) == 'P' && fold((u8)v[1]) == 'C') { v += 2; t->cbase = DX_C2P_PC; }
			else if ((r = reg(&v, te)) >= 0) t->cbase = (u8)(r + 1);
			else goto bad;
			if (v < te) {
				int neg = *v == '-';
				if (*v != '+' && *v != '-') goto bad;
				v++;
				if (!num(&v, te, &x) || x > 0x7FFFFFFF) goto range;
				t->cofs = neg ? -(s32)x : (s32)x;
			}
			break;
		case CW_WIDTH: if (!cval(&v, te, &t->cw)) goto bad; break;
		case CW_ROWS: if (!cval(&v, te, &t->ch)) goto bad; break;
		case CW_OFFSET: if (!cval(&v, te, &t->cpo)) goto bad; break;
		case CW_IF: case CW_WIDE: case CW_TALL:                 /* @<offset>&<mask>, if: then =<value>; one byte for all */
			if (v == te || *v++ != '@' || !num(&v, te, &x) || x > 32767 || v == te || *v++ != '&' || !num(&v, te, &y) || !y
			    || y > 255)
				goto bad;
			if ((have & (1u << CW_IF | 1u << CW_WIDE | 1u << CW_TALL)) && (short)x != t->cif) goto range;
			t->cif = (short)x;
			if (k == CW_WIDE) t->cxm = (u8)y;
			else if (k == CW_TALL) t->cym = (u8)y;
			else {
				if (v == te || *v++ != '=' || !num(&v, te, &z) || z > 255 || (z & ~y)) goto bad;
				t->cmask = (u8)y; t->cval = (u8)z;
			}
			break;
		case CW_DISPLACED: if (!num(&v, te, &x) || (x & 1) || x > RC_TLEN) goto range; c->tlen = (u8)x; break;
		}
		if (v != te) goto bad;
		have |= 1u << k;
		continue;
range:
		cut(a, sizeof a, ts, te);
		fmt(why, sizeof why, S_R_C2P_RANGE, (u32)a, 0, 0);
		return -1;
bad:
		cut(a, sizeof a, ts, te);
		fmt(why, sizeof why, S_R_C2P_WORD, (u32)a, 0, 0);
		return -1;
	}
	for (k = 0; k < CW_N; k++) {                                /* the names a routine needs */
		u32 need = k == CW_CHUNKY || k == CW_PLANES || k == CW_DEPTH || k == CW_SIZE || k == CW_PLANEROW
		           || (k == CW_STEP && (have & 1u << CW_PLANES) && !plist)
		           || (k == CW_CONTEXT && (t->ck.size || t->cw.size || t->ch.size || t->cpo.size || t->cmask || t->cxm || t->cym));
		if (need && !(have & 1u << k)) { fmt(why, sizeof why, S_R_C2P_NEED, (u32)c2p_word[k], 0, 0); return -1; }
	}
	if (plist) t->pstep = 0;
	if (c->tlen > c->nsig) { fmt(why, sizeof why, S_R_C2P_RANGE, (u32)c2p_word[CW_DISPLACED], 0, 0); return -1; }
	if ((u32)t->w * t->h * t->nrec > MAXC2P) { fmt(why, sizeof why, S_R_C2P_RANGE, (u32)c2p_word[CW_SIZE], 0, 0); return -1; }
	return 0;
}

/* one line [s, e) without its line end: 0 = nothing on it, 1 = a record in r (r->c2p 1: its routine in c), -1 = not
 * taken (why) */
static int parse_line(const char *s, const char *e, struct rc_ent *r, struct rc_c2p *c)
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
		if (weq(ns, eq, str[S_C2P])) {
			if (r->c2p) { fmt(why, sizeof why, S_R_TWICE, (u32)str[S_C2P], 0, 0); return -1; }
			if (parse_c2p(vs, ve, c)) return -1;
			r->c2p = 1;
			continue;
		}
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
	static struct rc_c2p c;
	struct rc_c2p *cp;
	u8 *bp;
	u32 nc = 0, bufb = 0;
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
		if (parse_line(s, e > s && e[-1] == '\r' ? e - 1 : e, &r, &c) > 0) {
			n++;
			if (r.c2p) { nc++; bufb += (u32)c.t.w * c.t.h * c.t.nrec; }
		}
	}
	/* the records, their c2p routines, the routines' record buffers (16-byte aligned) */
	tsize = sizeof *t + n * sizeof(struct rc_ent) + nc * sizeof(struct rc_c2p) + (nc ? 16 + bufb : 0);
	t = (struct rc_tab *)AllocMem(tsize, MEMF_PUBLIC | MEMF_CLEAR);
	if (!t) { say(S_NOT_READ, (u32)str[S_R_NOMEM], 0, 0); rc = 5; goto done; }
	cp = (struct rc_c2p *)&t->ent[n];
	bp = (u8 *)(((u32)(cp + nc) + 15) & ~15u);
	for (s = buf, line = 1; s < end; s = e + 1, line++) {
		int k;
		for (e = s; e < end && *e != '\n'; e++) ;
		k = parse_line(s, e > s && e[-1] == '\r' ? e - 1 : e, &r, &c);
		if (k > 0) {
			for (i = 0; i < t->n && !key_eq(t->ent[i].key, r.key); i++) ;
			if (i < t->n) { fmt(why, sizeof why, S_R_TWICEKEY, t->ent[i].line, 0, 0); k = -1; }
		}
		if (k < 0) { say(S_NOT_TAKEN, line, (u32)why, 0); bad++; continue; }
		if (k > 0 && r.c2p) {                                 /* its routine and the routine's buffers */
			for (i = 0; i < c.t.nrec; i++) { c.t.rec[i].buf = bp; bp += (u32)c.t.w * c.t.h; }
			for (i = 0; i < sizeof c; i++) ((u8 *)cp)[i] = ((const u8 *)&c)[i];
			r.c2p = (u32)cp++;
		}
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
