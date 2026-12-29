/* What a Mac OS loads at its start, read from its volume. The System's own start code goes through three folders one after another, each in the order of the catalog
 * (Technical Note TN1123, "Introduction"): Extensions, Control Panels, the System Folder. Of these it opens the files of certain types, but not one that is invisible or whose
 * flag says that it has no 'INIT' (Finder flags: Inside Macintosh: Macintosh Toolbox Essentials, "The Finder Information"); in each it runs the resources of the type 'INIT'. The
 * list of types is that of the start code of version 7.6.1, read by disassembly. The two folders' names stand in the System file's resource 'fld#' 0, in its language.
 * Records of an HFS volume: Inside Macintosh: Files, "Data Organization on Volumes"; a resource file's map: More Macintosh Toolbox, "Resource File Format". */
#include "macprog.h"
#include "settings.h"
#include "extlist.h"
#define JD(o, a, b, c) dos(o, a, b, c)
#include "journal.h"
void mac_name_to_latin(const u8 *s, int n, char *out, int max);     /* ../macfs/charset.c */
#define T4(a, b, c, d) ((u32)(a) << 24 | (b) << 16 | (c) << 8 | (d))

/* loads: the start opens it. Without it: the Mac OS or a program finds it by itself when it is asked for, and it is in no list */
static const struct { u32 type; const char *words; } kinds[] = {
	{ T4('I','N','I','T'), "Extension" }, { T4('c','d','e','v'), "Control panel" }, { T4('A','P','P','C'), "Control panel" }, { T4('R','D','E','V'), "Chooser extension" },
	{ T4('s','c','r','i'), "Writing system" }, { T4('p','e','x','t'), "Processor extension" }, { T4('a','p','p','e'), "Background program" }, { T4('f','e','x','t'), "Finder extension" },
	{ T4('a','d','e','v'), "Network extension" }, { T4('d','d','e','v'), "Network extension" }, { T4('n','d','r','v'), "Device driver" }, { T4('c','b','n','d'), "Communications tool" },
	{ T4('f','b','n','d'), "Communications tool" }, { T4('t','b','n','d'), "Communications tool" }, { T4('v','b','n','d'), "Communications tool" },
};
#define KINDS (sizeof kinds / sizeof *kinds)
static s32 kind_of(u32 type) { u32 i; for (i = 0; i < KINDS; i++) if (kinds[i].type == type) return i; return -1; }
int ext_loads(u32 type, u32 flags) { return !(flags & 0x4080) && kind_of(type) >= 0; }

/* ---- the volume */
static int (*rd)(void *u, u32 block, u32 n, void *to); static void *rd_u;
static u8 vol[512] __attribute__((aligned(4))), node[512], over[512]; static u32 per;
#define EXT(e, i) W((u32)(e) + (i) * 2)
#define U2(p) ((u32)(p)[0] << 8 | (p)[1])
#define U4(p) (U2(p) << 16 | U2((p) + 2))
/* the volume's block with block b of a fork: its first three extents, its file, 0 or $FF; 0: none */
static u32 where(const u8 *e, u32 id, u32 type, u32 b)
{
	u32 ab = b / per, i, k, n, at = 0, t;
	for (i = 0; i < 12; i += 4) { n = U2(e + i + 2); if (ab - at < n) return U2(vol + 28) + (U2(e + i) + ab - at) * per + b % per; at += n; }
	if (id == 3 || !(t = where(vol + 134, 3, 0, 0)) || rd(rd_u, t, 1, over)) return 0;
	for (n = U4(over + 24); n; n = U4(over)) {                 /* the extents overflow file's leaves, from the first */
		if (!(t = where(vol + 134, 3, 0, n)) || rd(rd_u, t, 1, over)) return 0;
		for (k = 0; k < U2(over + 10); k++) {
			const u8 *r = over + (U2(over + 510 - 2 * k) & 511);
			if (r > over + 490 || r[1] != type || U4(r + 2) != id || U2(r + 6) > ab) continue;
			for (i = 8, at = U2(r + 6); i < 20; i += 4) { n = U2(r + i + 2); if (ab - at < n) return U2(vol + 28) + (U2(r + i) + ab - at) * per + b % per; at += n; }
		}
	}
	return 0;
}
static int cat(u32 n) { u32 b = where(vol + 150, 4, 0, n); return !b || rd(rd_u, b, 1, node); }
/* a folder's records in their order: see(name, data) until it gives 1. 0: seen through, 1: ended by see, -1: not read */
static int walk(u32 dir, int (*see)(const u8 *name, const u8 *d, void *a), void *a)
{
	u32 n, k, w = 0; const u8 *r, *d;
	if (cat(0)) return -1;
	for (n = U4(node + 16); ; ) {
		if (!n || cat(n) || w++ > 16) return -1;
		if (node[8]) break;
		for (k = 0, n = 0; k < U2(node + 10); k++) {
			r = node + (U2(node + 510 - 2 * k) & 511);
			if (r > node + 470) return -1;
			if (n && !(U4(r + 2) < dir || (U4(r + 2) == dir && !r[6]))) break;
			n = U4(r + ((r[0] + 2) & ~1));
		}
	}
	for (w = 0; w < 4096; w++) {
		for (k = 0; k < U2(node + 10); k++) {
			r = node + (U2(node + 510 - 2 * k) & 511); d = r + ((r[0] + 2) & ~1);
			if (r > node + 490 || !r[0] || U4(r + 2) < dir) continue;
			if (U4(r + 2) > dir) return 0;
			if (d <= node + 512 - 70 && see(r + 6, d, a)) return 1;
		}
		if (!(n = U4(node))) return 0;
		if (cat(n)) return -1;
	}
	return -1;
}
static int fold(u32 c) { return c - 'a' < 26 ? c - 32 : c; }
static int same(const u8 *a, const u8 *b) { u32 i; for (i = 0; i <= a[0]; i++) if (fold(a[i]) != fold(b[i])) return 0; return 1; }

/* ---- the System file: 'fld#' 0 names the folders: the type, two bytes, one byte, the name, an even number in all */
struct file { u32 id, len; u8 ext[12]; };
struct want { const u8 *name; u32 dir, zsys; struct file f; };
static int bytes(const struct file *f, u32 off, u32 len, u8 *to)
{
	static u8 b[512]; u32 at, held = ~0u;
	if (off > f->len || len > f->len - off) return -1;
	for (; len; len--, off++) {
		if (off / 512 != held) { held = off / 512; if (!(at = where(f->ext, f->id, 0xFF, held)) || rd(rd_u, at, 1, b)) return -1; }
		*to++ = b[off % 512];
	}
	return 0;
}
static int system_seen(const u8 *n, const u8 *d, void *a)
{
	struct want *w = a; u32 i; (void)n;
	if (d[0] != 2 || U4(d + 4) != T4('z','s','y','s') || d + 98 > node + 512) return 0;
	w->f.id = U4(d + 20); w->f.len = U4(d + 36); for (i = 0; i < 12; i++) w->f.ext[i] = d[86 + i];
	return 1;
}
static int folder_seen(const u8 *n, const u8 *d, void *a) { struct want *w = a; if (d[0] != 1 || !same(w->name, n)) return 0; w->dir = U4(d + 6); return 1; }
static int names(const struct file *f, u8 (*to)[32])       /* of 'extn' and 'ctrl' */
{
	u8 h[16], t[40]; u32 data, list, n, i, k, at, len;
	if (bytes(f, 0, 16, h) || bytes(f, U4(h + 4) + 24, 2, t)) return -1;
	data = U4(h); list = U4(h + 4) + U2(t);
	if (bytes(f, list, 2, t)) return -1;
	for (n = (U2(t) + 1) & 0xFFFF, i = 0; i < n; i++) {
		if (bytes(f, list + 2 + i * 8, 8, t)) return -1;
		if (U4(t) == T4('f','l','d','#')) break;
	}
	if (i == n || bytes(f, list + U2(t + 6), 12, t)) return -1;
	at = data + (U4(t + 4) & 0xFFFFFF);
	if (bytes(f, at, 4, t)) return -1;
	for (len = U4(t), at += 4, k = 0; len >= 8 && k < 2; ) {
		if (bytes(f, at, 8, t)) return -1;
		n = (8 + t[7] + 1) & ~1; i = U4(t) == T4('e','x','t','n') ? 0 : U4(t) == T4('c','t','r','l') ? 1 : 2;
		if (n > len || n > 40) return -1;
		if (i < 2) { if (bytes(f, at + 7, t[7] + 1, to[i])) return -1; k++; }
		at += n; len -= n;
	}
	return k == 2 ? 0 : -1;
}

/* ---- the list */
int ext_marks(struct ext_mark *m)
{
	u32 fh = dos(-30, (u32)EXT_FILE, 1005, 0), i; int r = fh ? dos(-42, fh, (u32)m, sizeof *m) == sizeof *m && m->magic == EXT_MAGIC && m->n <= EXT_KEPT ? 0 : -1 : -1;      /* Open, Read */
	if (fh) dos(-36, fh, 0, 0);
	if (r) { for (i = 0; i < sizeof *m; i++) ((u8 *)m)[i] = 0; m->magic = EXT_MAGIC; }
	return r;
}
static struct { struct ext *e; const struct settings *s; u32 n, max; u8 place; } ls;
static struct ext_mark marks;
static void state(struct ext *e)
{
	char l[64]; u32 i;
	e->standard = 1; e->on = 1; e->why = EXT_STANDARD;
	mac_name_to_latin(e->name + 1, e->name[0], l, sizeof l);
	if (!settings_has(ls.s, LINE_EXT_OFF, l)) return;
	e->on = 0; e->why = EXT_USER;
	for (i = 0; i < marks.n; i++) if (same(marks.stopped[i], e->name)) e->why = EXT_STOPPED;
}
static int file_seen(const u8 *nm, const u8 *d, void *a)
{
	struct ext *e = ls.e + ls.n; u32 i; (void)a;
	if (d[0] != 2 || !ext_loads(U4(d + 4), U2(d + 12))) return 0;
	if (ls.n == ls.max) return 1;
	for (i = 0; i < 32; i++) e->name[i] = i <= nm[0] ? nm[i] : 0;
	if (e->name[0] > 31) e->name[0] = 31;
	e->type = U4(d + 4); e->creator = U4(d + 8); e->size = U4(d + 26) + U4(d + 36); e->place = ls.place;
	state(e);
	ls.n++;
	return 0;
}
s32 ext_look(int (*blocks)(void *u, u32 block, u32 n, void *to), void *u, const struct settings *s, struct ext *list, u32 max)
{
	static u8 nm[2][32]; struct want w; u32 dir, i;
	rd = blocks; rd_u = u; ls.e = list; ls.s = s; ls.n = 0; ls.max = max;
	if (rd(u, 2, 1, vol) || U2(vol) != 0x4244 || !(per = U4(vol + 20) / 512) || !(dir = U4(vol + 92))) return -1;
	if (walk(dir, system_seen, &w) != 1 || names(&w.f, nm)) return -1;
	ext_marks(&marks);
	for (i = 0; i < 3; i++) {
		w.name = nm[i]; w.dir = dir; ls.place = i;
		if (i < 2 && walk(dir, folder_seen, &w) != 1) continue;       /* a System Folder without it */
		if (walk(w.dir, file_seen, 0) < 0) return -1;
	}
	return ls.n;
}
struct saved { u32 magic, base, n, size; };
void ext_save(const struct ext *list, s32 n, u32 base)
{
	struct saved h = { EXT_MAGIC, base, n, sizeof *list }; u32 fh = dos(-30, (u32)EXT_SAVED, 1006, 0), l = n * sizeof *list; int ok;      /* Open, Write, Close, DeleteFile */
	if (!fh) return;
	ok = dos(-48, fh, (u32)&h, sizeof h) == sizeof h && dos(-48, fh, (u32)list, l) == l;
	if (!dos(-36, fh, 0, 0) || !ok) dos(-72, (u32)EXT_SAVED, 0, 0);
}
s32 ext_list(int (*blocks)(void *u, u32 block, u32 n, void *to), void *u, const struct settings *s, struct ext *list, u32 max)
{
	struct saved h; u32 fh, i, l;
	if (blocks(u, 2, 1, vol)) return -1;
	if ((fh = dos(-30, (u32)EXT_SAVED, 1005, 0))) {
		l = dos(-42, fh, (u32)&h, sizeof h) == sizeof h && h.magic == EXT_MAGIC && h.size == sizeof *list && h.n <= max && h.base == jr_sum((u32 *)vol, 128) ? h.n * sizeof *list : 0;
		i = l && dos(-42, fh, (u32)list, l) == l;
		dos(-36, fh, 0, 0);
		if (i) { ext_marks(&marks); ls.s = s; for (i = 0; i < h.n; i++) state(&list[i]); return h.n; }
	}
	return ext_look(blocks, u, s, list, max);
}
int ext_set(struct settings *s, struct ext *e, int on)
{
	char l[64];
	mac_name_to_latin(e->name + 1, e->name[0], l, sizeof l);
	if (on < 0) on = e->standard;
	if (!settings_list(s, LINE_EXT_OFF, l, !on && e->standard) || !settings_list(s, LINE_EXT_ON, l, on && !e->standard)) return 0;
	e->on = on != 0; e->why = e->on == e->standard ? EXT_STANDARD : EXT_USER;
	return 1;
}
static void put(char *d, const char *s, u32 max) { while (--max && *s) *d++ = *s++; *d = 0; }
void ext_text(const struct ext *e, char *kind, char *state)
{
	s32 k = kind_of(e->type);
	put(kind, k < 0 ? "File" : kinds[k].words, 32);
	put(state, e->on ? "On" : e->why == EXT_STOPPED ? "Off: it has stopped a start of the Mac OS" : "Off", 64);
}
