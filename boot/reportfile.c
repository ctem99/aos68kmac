/* The one report file for testers ("Fault report"; docs/diagnostics.md "Fault report"): the file made on the Mac from the
 * original reports on the startup disk, by the list of what may be in it (reportfile.txt; reportfile.py writes it as the
 * tables of reportfile.inc and is the same maker for a disk image on a computer: a change here is made there too).
 * Built into HWProbe (bench/hwprobe/snap.c cmd_fault) and into the Early Startup Control's module (cart/diagrun.c fault_make). The caller
 * gives the reading of blocks and the memory; nothing is written to the disk here.
 * A line of an original report comes into the file only when a form matches the whole of it (rf_match). */
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned int u32;
#include "reportfile.h"
#include "report.h"

struct rf_list { const char *const *match, *const *given; };
struct rf_file { short kind, slot; const char *title; const char *const *forms; };
/* the steps of a form (reportfile.py CODE); a byte 32 + index follows RF_N and the three of a list */
enum rf_step { RF_BLANKS = 1, RF_D, RF_X, RF_XS, RF_N, RF_V, RF_WORD, RF_MUST, RF_MAY = 11, RF_ANY = 14, RF_DROP, RF_A };
#include "reportfile.inc"
_Static_assert(RF_SIZE == RF_BYTES, "reportfile.txt size and reportfile.h RF_BYTES");

#define LINE 255                        /* the longest line taken; a longer one is left out */
#define ROOM 160                        /* kept free for the last lines */
struct st {
	struct rf *r;
	u32 n;                                  /* bytes in r->text */
	int cut;
	char line[LINE + 1], out[LINE * 6 + 8];
};
static struct st S;

static int dig(char c) { return c >= '0' && c <= '9'; }
static int hexd(char c) { return dig(c) || (c >= 'A' && c <= 'F') || (c >= 'a' && c <= 'f'); }
static u32 len(const char *s) { u32 n = 0; while (s[n]) n++; return n; }
/* the bytes of w when s begins with it, else -1 */
static int begins(const char *s, const char *w) { int n = 0; while (w[n]) { if (s[n] != w[n]) return -1; n++; } return n; }

/* the bytes of a decimal number at s: a sign, 1-10 digits, a fraction of 1-6; -1 none */
static int number(const char *s)
{
	int j = *s == '+' || *s == '-', k = j, e;
	while (dig(s[k])) k++;
	if (k == j || k - j > 10) return -1;
	if (s[k] == '.') {
		for (e = k + 1; dig(s[e]); e++) ;
		if (e > k + 1 && e - k - 1 <= 6) k = e;
	}
	return k;
}
static int hexnumber(const char *s)
{
	int j = 1;
	if (*s != '$') return -1;
	while (hexd(s[j])) j++;
	return j > 1 && j <= 9 ? j : -1;
}
/* s[0..n): numbers and words of the list "value" only (reportfile.py value) */
static int value(const char *s, int n)
{
	int i, j, e, k, d;
	for (i = 0; i <= n; i = j + 1) {
		const char *const *w;
		for (j = i; j < n && s[j] != ' ' && s[j] != ',' && s[j] != '(' && s[j] != ')'; j++) ;
		e = j - i;
		if (e && (s[i + e - 1] == ':' || s[i + e - 1] == ';')) e--;
	again:
		for (w = rf_lists[RF_VALUE].match; *w && !(begins(s + i, *w) == e && e); w++) ;
		if (!e || *w || hexnumber(s + i) == e) continue;
		if (e > 2 && s[i + e - 2] == '/' && s[i + e - 1] == 's') { e -= 2; goto again; }
		for (k = d = 0; k < e; k++) {
			char c = s[i + k];
			if (dig(c)) d++;
			else if (c != '+' && c != '-' && c != '.' && c != 'x' && c != '%' && c != '/') return 0;
		}
		if ((d < 1 && !(e == 1 && s[i] != '.' && s[i] != '/')) || d > 10) return 0;
	}
	return 1;
}

static char *copy(char *o, const char *s, int n) { while (n-- > 0) *o++ = *s++; return o; }
/* the rest s of the line by the rest f of the form: 1 when it matches whole, the text given at o, ended with 0 */
static int rf_match(const char *f, const char *s, char *o)
{
	const char *const *w;
	int n = -1, i, c;
	for (;; f++, s++) {                                    /* the form's own text */
		if ((c = (unsigned char)*f) < 32) break;
		if (c != (unsigned char)*s) return 0;
		*o++ = (char)c;
	}
	switch (c) {
	case 0:
		*o = 0;
		return !*s;
	case RF_BLANKS:
		for (n = 0; s[n] == ' '; n++) ;
		if (!n) return 0;
		break;
	case RF_D: n = number(s); break;
	case RF_X: n = hexnumber(s); break;
	case RF_A: {
		u32 v = 0;
		n = hexnumber(s);
		for (i = 1; i < n; i++) v = v << 4 | (u32)(dig(s[i]) ? s[i] - '0' : (s[i] | 32) - 'a' + 10);
		if (n < 0 || v < 0x1000 || (v >= 0xBF0000 && v < 0x1000000)) break;
		*o++ = '-';
		return rf_match(f + 1, s + n, o);
	}
	case RF_XS:
		n = hexnumber(s);
		while (n > 0 && s[n] == ' ' && (i = hexnumber(s + n + 1)) > 0) n += 1 + i;
		if (n > 0 && begins(s + n, " ...") > 0) n += 4;
		break;
	case RF_N: {
		const unsigned short (*p)[2] = &rf_sets[rf_set0[(unsigned char)*++f - 32]];
		u32 v = 0;
		for (n = 0; dig(s[n]); n++) if (n < 6) v = v * 10 + (u32)(s[n] - '0');
		if (n < 1 || n > 5) return 0;
		while ((*p)[0] <= (*p)[1] && (v < (*p)[0] || v > (*p)[1])) p++;     /* a set ends with 1, 0 */
		if ((*p)[0] > (*p)[1]) return 0;
		break;
	}
	case RF_V:
		for (n = 0; s[n] && !(s[n] == ' ' && s[n + 1] == ' '); n++) ;
		if (!n) return 0;
		if (!value(s, n)) { *o++ = '-'; return rf_match(f + 1, s + n, o); }
		break;
	case RF_WORD: case RF_MUST: case RF_MAY: {
		const struct rf_list *l = &rf_lists[(unsigned char)*++f - 32];
		for (w = l->match, i = 0; w[i]; i++)
			if ((n = begins(s, w[i])) >= 0 && rf_match(f + 1, s + n, copy(o, l->given[i], (int)len(l->given[i])))) return 1;
		if (c == RF_MUST) return 0;
		if (c == RF_MAY) return rf_match(f + 1, s, o);
		o = copy(o, "other", 5);
		goto skip;
	}
	case RF_ANY:
		*o++ = '-';
		/* fall through */
	default:                                               /* RF_DROP */
	skip:
		f++;
		if (*f == RF_BLANKS) {                         /* two blanks: a column's width would tell the length of a name */
			*o++ = ' '; *o++ = ' ';
			for (; *s; s++) if (*s == ' ') {
				for (n = 1; s[n] == ' '; n++) ;
				if (rf_match(f + 1, s + n, o)) return 1;
			}
			return 0;
		}
		for (;; s++) { if (rf_match(f, s, o)) return 1; if (!*s) return 0; }
	}
	if (n < 0) return 0;
	return rf_match(f + 1, s + n, copy(o, s, n));
}

/* ---- the file */
static void put(const char *s) { char *t = S.r->text; while (*s) t[S.n++] = *s++; }
static void put_line(const char *s)
{
	if (S.cut) return;
	if (S.n + len(s) + 1 > RF_BYTES - ROOM) { S.cut = 1; put(RF_CUT); put("\n"); return; }
	put(s); put("\n");
}
static char *str(char *o, const char *s) { return copy(o, s, (int)len(s)); }
static char *dec(char *o, u32 v) { char b[10]; int i = 0; do { b[i++] = (char)('0' + v % 10); v /= 10; } while (v); while (i) *o++ = b[--i]; return o; }
static char *hexn(char *o, u32 v) { int i; for (i = 28; i >= 0; i -= 4) *o++ = "0123456789ABCDEF"[v >> i & 15]; return o; }
static void two(const char *a, const char *b) { char *o = str(S.out, a); *o++ = ' '; o = str(o, b); *o = 0; put_line(S.out); }

/* n lines of the bytes of one slot, from block lba on */
static int blank;
static u32 source(const struct rf_file *f, u32 lba, u32 blocks, int *bad)
{
	u8 *b = (u8 *)S.r->work + 4 * 512;
	u32 left = 0, i, got, at = 0, ln = 0;
	int end = 0, any = 0;                                  /* a 0 ends the line's text; anything but a blank seen past LINE */
	blank = 0;
	for (; at <= blocks && !*bad; at += 16) {
		got = blocks - at < 16 ? blocks - at : 16;
		if (got && S.r->read(lba + at, got, b)) { *bad = 1; break; }
		got *= 512;
		if (got < 16 * 512) b[got++] = '\r';           /* the text's end */
		for (i = 0; i < got; i++) {
			const char *const *t;
			char c = (char)b[i];
			if (c != '\r') {
				if (!c) end = 1;
				if (end) continue;
				if (ln < LINE) S.line[ln++] = c; else if (c != ' ') any = 1;
				continue;
			}
			while (ln && S.line[ln - 1] == ' ') ln--;
			S.line[ln] = 0;
			if (!ln && !any) blank = 1;
			else {
				t = 0;
				if (!any) for (t = f->forms; *t && !rf_match(*t, S.line, S.out); t++) ;
				if (!t || !*t) left++;
				else {
					if (blank && !(S.n > 1 && S.r->text[S.n - 2] == '\n')) put_line("");
					blank = 0;
					put_line(S.out);
				}
			}
			ln = 0; end = any = 0;
		}
	}
	return left;
}

/* the bytes at at of the payload, whose first block is lba */
static const u8 *payload(u32 lba, u32 at)
{
	u8 *b = (u8 *)S.r->work + 2 * 512;
	return S.r->read(lba + at / 512, 2, b) ? 0 : b + at % 512;
}
#define U32(p) ((u32)(p)[0] << 24 | (u32)(p)[1] << 16 | (u32)(p)[2] << 8 | (p)[3])
static void kickstart(u32 lba)
{
	const u8 *p = payload(lba, 0);
	u32 off, size, v;
	char *o;
	if (!p || U32(p + 4) != 0x414F5342) return;            /* 'AOSB' (stage2.S) */
	off = U32(p + 20); size = U32(p + 24);
	if (!(p = payload(lba, off + 12))) return;
	v = U32(p);
	if (!(p = payload(lba, off + 0x80000 - 24))) return;   /* the ROM's checksum */
	o = str(S.out, RF_KICK " " RF_KICKVER " "); o = dec(o, v >> 16); *o++ = '.'; o = dec(o, v & 0xFFFF);
	o = str(o, ", "); o = dec(o, size >> 10); o = str(o, " " RF_KICKSIZE " $"); o = hexn(o, U32(p)); *o = 0;
	put_line(S.out);
}

int rf_make(struct rf *r)
{
	u32 *tab = (u32 *)r->work, *set = tab + 128, i, k, sum = 0, left;
	char *o;
	int bad;
	S.r = r; S.n = 0; S.cut = 0; r->n = r->lba = r->blocks = 0;
	if (!r->cfg || r->read(r->cfg - 1, 1, tab)) return -1;
	for (i = 0; i < 127; i++) sum += tab[i];
	if (tab[0] != RPT_MAGIC || tab[127] != ~sum || !RPT_TAB_OK(tab)) return -1;
	put_line(RF_TITLE); put_line(RF_ABOUT); put_line("");
	if (tab[8] >= RPT_HEAD3) {
		o = str(S.out, RF_BUILD " "); o = hexn(o, tab[RPT_BUILD]); o = hexn(o, tab[RPT_BUILD + 1]); *o = 0;
		put_line(S.out);
		kickstart(tab[RPT_PAYLOAD]);
		r->lba = tab[RPT_FAULT]; r->blocks = tab[RPT_FAULT + 1];
	} else put_line(RF_NOBUILD);
	put_line(""); put_line(RF_SET);
	if (r->read(r->cfg, 1, set) || set[0] != 0x414F5343) put_line(RF_NOSET);    /* 'AOSC' (bootcfg.h) */
	else for (i = 0; i < sizeof rf_longs; i++) {
		o = S.out; *o++ = '['; o = dec(o, rf_longs[i]); o = str(o, "] $"); o = hexn(o, set[rf_longs[i]]); *o = 0;
		put_line(S.out);
	}
	for (i = 0; i < sizeof rf_files / sizeof rf_files[0]; i++) {
		const struct rf_file *f = &rf_files[i];
		struct rpt_ent *e = rpt_entry(tab, (u32)f->kind);
		u32 size, last = 0;
		put_line(""); o = str(S.out, "==== "); o = str(o, f->title); o = str(o, " ===="); *o = 0;
		put_line(S.out);
		if (!e || !e->slots) { two(RF_NOTREAD, f->title); continue; }
		size = e->blocks / e->slots; bad = 0; left = 0;
		if (f->slot >= 0) left = source(f, e->lba + (u32)f->slot * size, size, &bad);
		else for (;;) {                                /* the crash report's entries, by their numbers in the first lines */
			u8 *b = (u8 *)set;
			u32 best = ~0u, at = 0, m, v;
			for (k = 0; k < e->slots; k++) {
				if (r->read(e->lba + k * size, 1, b)) { bad = 1; break; }
				if (begins((const char *)b, "Crash report ") < 0) continue;
				for (m = 13, v = 0; m < 19 && dig((char)b[m]); m++) v = v * 10 + (u32)(b[m] - '0');
				if (m == 19 && v > last && v < best) { best = v; at = k; }
			}
			if (bad || best == ~0u) break;
			if (S.r->text[S.n - 2] != '\n') put_line("");
			left += source(f, e->lba + at * size, size, &bad);
			last = best;
			if (bad) break;
		}
		if (bad) { two(RF_NOTREAD, f->title); continue; }
		o = str(S.out, RF_LEFT " "); o = dec(o, left); *o = 0;
		put_line(S.out);
	}
	S.r->text[S.n++] = '\n'; put(RF_END); put("\n");
	r->n = S.n;
	return 0;
}
