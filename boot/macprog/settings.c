/* The settings' file: settings.h. The text is the truth: a line that nobody here knows stays where it is; the values beside it are read from it again after each change */
#include "macprog.h"
#include "settings.h"
static const char head[] = "Macintosh Compatibility ";
#define T SF_THERE
#define P SF_PROGRAM
#define S SF_START
static const char am[] = "AMIGA MACINTOSH", on[] = "ON OFF";
const struct set_def set_defs[SETTINGS] = {
	[SET_MEMORY]     = { "MEMORY", "AUTOMATIC 4 8 16", 0, T | S },
	[SET_EXTENSIONS] = { "EXTENSIONS", on, 0, T | S },
	[SET_WINDOWS]    = { "WINDOWS", am, 0, T | SF_START },
	[SET_SIZE]       = { "SCREENSIZE", 0, 0, T | S },
	[SET_DEPTH]      = { "SCREENDEPTH", "AUTOMATIC 1 2 4 8", 0, T | S },
	[SET_FRAMES]     = { "FRAMES", am, 0, T | P },
	[SET_MENUS]      = { "MENUS", "BAR BUTTON", 0, T | P },
	[SET_REQUESTER]  = { "FILEREQUESTER", am, 0, T | P },
	[SET_ALERTS]     = { "ALERTS", am, 0, P },
	[SET_CONTROLS]   = { "CONTROLS", am, 0, P },
	[SET_GROUND]     = { "DIALOGGROUND", "MACINTOSH AMIGA", 0, P },
	[SET_POINTER]    = { "POINTER", am, 0, T | P },
	[SET_NOTICES]    = { "NOTICES", am, 0, P },
	[SET_NAME]       = { "NAME", "SHORT FULL", 0, T | P },
	[SET_FONTS]      = { "FONTS", "OFF AUTOMATIC ALWAYS EVERYWHERE", 0, P },
	[SET_FORMATS]    = { "FORMATS", am, 0, S },
	[SET_CLIPBOARD]  = { "CLIPBOARD", "SHARED SEPARATE", 0, 0 },
	[SET_INPUT]      = { "INPUT", am, 0, T | S },
	[SET_DRIVES]     = { "AMIGADRIVES", on, 0, T | S },
	[SET_DOCSIZE]    = { "DOCUMENTSSIZE", "AUTOMATIC 1 2 4 8 16 32 64", 0, T | S },
};
#undef T
#undef P
#undef S

static u32 slen(const char *s) { u32 n = 0; while (s[n]) n++; return n; }
static const char *after(const char *s, const char *w) { while (*w) if (*s++ != *w++) return 0; return s; }
static const char *value_of(const char *line, const char *key) { const char *p = after(line, key); return p && *p == '=' ? p + 1 : 0; }
static int equal(const char *a, const char *b) { while (*a && *a == *b) a++, b++; return *a == *b; }
static const char *next(const char *p) { return p + slen(p) + 1; }
static u32 number(const char **p) { u32 v = 0; while (**p >= '0' && **p <= '9') v = v * 10 + *(*p)++ - '0'; return v; }

/* ---- a line's word and its value */
static u32 word_value(u32 which, const char *w)             /* AS_ALL: not known */
{
	const char *l = set_defs[which].words, *p; u32 n = 0, x, y;
	if (!l) {
		x = number(&w); if (*w++ != 'x') return AS_ALL;
		y = number(&w); return *w || x > 0xFFFF || y > 0xFFFF ? AS_ALL : x && y ? x << 16 | y : 0;
	}
	for (;; n++) {
		p = after(l, w);
		if (*w && p && (!*p || *p == ' ')) return n;
		while (*l && *l != ' ') l++;
		if (!*l++) return AS_ALL;
	}
}
static char *digits(char *d, u32 v) { char t[12]; int n = 0; do { t[n++] = '0' + v % 10; v /= 10; } while (v); while (n) *d++ = t[--n]; *d = 0; return d; }
static void value_word(u32 which, u32 v, char *d)
{
	const char *l = set_defs[which].words;
	if (!l) { d = digits(d, v >> 16); *d++ = 'x'; digits(d, v & 0xFFFF); return; }
	while (v && *l) if (*l++ == ' ') v--;
	while (*l && *l != ' ') *d++ = *l++;
	*d = 0;
}
/* "CCCC Name" or "XXXXXXXX Name": the name, 0: neither */
static const char *creator_of(const char *p, u32 *c)
{
	u32 i, v = 0, k;
	for (i = 0; i < 9 && p[i]; i++) ;
	if (i == 9 && p[8] == ' ') {
		for (i = 0; i < 8; i++) { k = p[i] - '0'; if (k > 9) { k = p[i] - 'A' + 10; if (k < 10 || k > 15) break; } v = v << 4 | k; }
		if (i == 8) { *c = v; return p + 9; }
	}
	for (i = 0; i < 4; i++) if (!p[i]) return 0;
	if (p[4] != ' ') return 0;
	*c = (u32)(u8)p[0] << 24 | (u32)(u8)p[1] << 16 | (u32)(u8)p[2] << 8 | (u8)p[3];
	return p + 5;
}
static void creator_put(char *d, u32 c)
{
	u32 i, k, plain = 1;
	for (i = 0; i < 4; i++) { k = c >> (24 - i * 8) & 255; if (k < 32 || k > 126) plain = 0; }
	for (i = 0; i < (plain ? 4 : 8); i++) { k = plain ? c >> (24 - i * 8) & 255 : "0123456789ABCDEF"[c >> (28 - i * 4) & 15]; *d++ = k; }
	*d++ = ' '; *d = 0;
}
static void parse(struct settings *s)
{
	const char *p, *v; struct set_prog *g = 0; u32 i, x, all = 1;
	s->n = 0;
	for (i = 0; i < SETTINGS; i++) s->v[i] = set_defs[i].def;
	for (p = next(s->text); p < s->text + s->len; p = next(p)) {
		if ((v = value_of(p, "PROGRAM"))) {
			all = 0; g = 0;
			if (s->n == SET_PROGS) continue;
			g = &s->prog[s->n];
			if (!(v = creator_of(v, &g->creator)) || !*v) { g = 0; continue; }
			for (i = 0; i < sizeof g->name - 1 && v[i]; i++) g->name[i] = v[i];
			g->name[i] = 0;
			for (i = 0; i < SETTINGS; i++) g->v[i] = AS_ALL;
			s->n++; continue;
		}
		if (!all && !g) continue;
		for (i = 0; i < SETTINGS; i++) if ((v = value_of(p, set_defs[i].key))) {
			if ((x = word_value(i, v)) == AS_ALL) break;
			if (all) s->v[i] = x; else if (set_defs[i].flags & SF_PROGRAM) g->v[i] = x;
			break;
		}
	}
}

/* ---- the text changed: n bytes at p away, a line there */
static int splice(struct settings *s, u32 at, u32 gone, const char *a, const char *b)
{
	u32 add = a ? slen(a) + 1 + slen(b) + 1 : 0, i; char *t = s->text;
	if (s->len - gone + add > SET_TEXT) return 0;
	if (add < gone) for (i = at + gone; i < s->len; i++) t[i + add - gone] = t[i];
	else if (add > gone) for (i = s->len; i-- > at + gone; ) t[i + add - gone] = t[i];
	s->len += add - gone;
	if (a) { t += at; while (*a) *t++ = *a++; *t++ = '='; while (*b) { *t++ = *b == '\n' ? ' ' : *b; b++; } *t = 0; }
	parse(s);
	return 1;
}
/* from the line behind the program prog's own (-1: the first line) to the next program's, or the end */
static u32 begin(const struct settings *s, s32 prog)
{
	const char *p = next(s->text), *v; s32 n = -1; u32 c;
	for (; prog >= 0 && p < s->text + s->len; p = next(p)) if ((v = value_of(p, "PROGRAM")) && (v = creator_of(v, &c)) && *v && ++n == prog) { p = next(p); break; }
	return p - s->text;
}
static u32 end(const struct settings *s, u32 at)
{
	const char *p = s->text + at;
	while (p < s->text + s->len && !value_of(p, "PROGRAM")) p = next(p);
	return p - s->text;
}
static int line_put(struct settings *s, s32 prog, const char *key, const char *value)
{
	u32 a = begin(s, prog), e = end(s, a), p = a, had = 0, at = 0, n, gone = 0;
	while (p < e) {
		n = slen(s->text + p) + 1;
		if (value_of(s->text + p, key)) {
			if (!had) { had = 1; at = p; gone = n; }
			else { splice(s, p, n, 0, 0); e -= n; continue; }
		}
		p += n;
	}
	if (!value) return !had || splice(s, at, gone, 0, 0);
	return splice(s, had ? at : e, gone, key, value);
}

/* ---- for the callers */
void settings_default(struct settings *s)
{
	u32 i; char *t = s->text; const char *p = head;
	while (*p) *t++ = *p++;
	*t++ = '1'; *t++ = 0; s->len = t - s->text;
	for (i = 0; i < 4; i++) *t++ = 0;
	parse(s);
}
s32 settings_read(struct settings *s, const char *file)
{
	u32 fh = dos(-30, (u32)file, 1005, 0); s32 n, i, e;
	if (!fh) { e = dos(-132, 0, 0, 0); settings_default(s); return e ? e : 205; }
	n = dos(-42, fh, (u32)s->text, SET_TEXT + 1); e = n < 0 ? dos(-132, 0, 0, 0) : 0;
	dos(-36, fh, 0, 0);
	if (n >= 0) { if (n > SET_TEXT || (n == SET_TEXT && s->text[n - 1] != '\n')) e = SET_FOREIGN; else { s->text[n] = 0; if (!after(s->text, head)) e = SET_FOREIGN; } }
	if (e) { settings_default(s); return e; }
	if (s->text[n - 1] != '\n') n++;
	for (i = 0; i < n; i++) if (s->text[i] == '\n') s->text[i] = 0;
	s->text[n - 1] = 0; s->text[n] = 0;
	s->len = n;
	parse(s);
	return 0;
}
s32 settings_write(const struct settings *s, const char *file)
{
	char d[64]; const char *p; u32 i, at, fh; s32 e = 0; char *out;
	for (p = file, i = at = 0; *p && i < sizeof d - 1; p++, i++) { d[i] = *p; if (*p == '/') at = i; }
	if (at && *p == 0) { d[at] = 0; if ((i = dos(-120, (u32)d, 0, 0))) dos(-90, i, 0, 0); }                      /* CreateDir; one that is there stays */
	if (!(out = (char *)AllocMem(SET_TEXT, 1))) return 103;
	for (i = 0; i < s->len; i++) out[i] = s->text[i] ? s->text[i] : '\n';
	if (!(fh = dos(-30, (u32)file, 1006, 0))) { e = dos(-132, 0, 0, 0); FreeMem(out, SET_TEXT); return e; }
	if (dos(-48, fh, (u32)out, s->len) != s->len) e = dos(-132, 0, 0, 0);
	if (!dos(-36, fh, 0, 0) && !e) e = dos(-132, 0, 0, 0);
	FreeMem(out, SET_TEXT);
	return e;
}
s32 settings_keep(void (*change)(struct settings *s, void *u), void *u)
{
	static const char *const f[] = { "ENVARC:" SET_FILE, "ENV:" SET_FILE }; struct settings *s = (void *)AllocMem(sizeof *s, 1); s32 e, first = 0; u32 i;
	if (!s) return 103;
	for (i = 0; i < 2; i++) {
		e = settings_read(s, f[i]);
		if (!e || e == 205) { change(s, u); e = settings_write(s, f[i]); }
		if (!first) first = e;
	}
	FreeMem(s, sizeof *s);
	return first;
}
u32 settings_get(const struct settings *s, s32 prog, u32 which) { return prog >= 0 && prog < (s32)s->n && s->prog[prog].v[which] != AS_ALL ? s->prog[prog].v[which] : s->v[which]; }
int settings_set(struct settings *s, s32 prog, u32 which, u32 value)
{
	char w[32];
	if (value != AS_ALL) value_word(which, value, w);
	return line_put(s, prog, set_defs[which].key, value == AS_ALL ? 0 : w);
}
s32 settings_program(struct settings *s, u32 creator, const char *name, int add)
{
	char l[80]; u32 i, k; s32 n;
	for (n = 0; n < (s32)s->n; n++) if (s->prog[n].creator == creator && equal(s->prog[n].name, name)) return n;
	if (!add || s->n == SET_PROGS || !*name) return -1;
	creator_put(l, creator); k = slen(l);
	for (i = 0; name[i] && i < sizeof s->prog[0].name - 1; i++) l[k++] = name[i];
	l[k] = 0;
	return splice(s, s->len, 0, "PROGRAM", l) ? (s32)s->n - 1 : -1;
}
void settings_forget(struct settings *s, s32 prog)
{
	u32 a, e, p, q;
	if (prog < 0 || prog >= (s32)s->n) return;
	a = begin(s, prog); e = end(s, a);
	for (p = q = 0; p < a; p += slen(s->text + p) + 1) q = p;                /* the line PROGRAM= itself */
	splice(s, q, e - q, 0, 0);
}
const char *settings_line(const struct settings *s, const char *key, u32 n)
{
	u32 p = begin(s, -1), e = end(s, p); const char *v;
	for (; p < e; p += slen(s->text + p) + 1) if ((v = value_of(s->text + p, key)) && !n--) return v;
	return 0;
}
int settings_put(struct settings *s, const char *key, const char *value) { return line_put(s, -1, key, value); }
int settings_has(const struct settings *s, const char *key, const char *value)
{
	const char *v; u32 n;
	for (n = 0; (v = settings_line(s, key, n)); n++) if (equal(v, value)) return 1;
	return 0;
}
int settings_list(struct settings *s, const char *key, const char *value, int there)
{
	u32 p = begin(s, -1), e = end(s, p), n; const char *v;
	for (; p < e; p += n) { n = slen(s->text + p) + 1; if ((v = value_of(s->text + p, key)) && equal(v, value)) return there || splice(s, p, n, 0, 0); }
	return !there || splice(s, e, 0, key, value);
}
