/* The Amiga's volumes as disks of the Mac OS: an external file system of its File Manager, carried out by dos.library. The files are the user's own: what a Mac program
 * writes goes into them at once, no layer and no copy between.
 *
 * The way in: a drive whose dQFSID, and a volume whose vcbFSID, is not 0 is none of HFS's; for each call on one the File Manager calls the routine at ToExtFS ($3F2) with the
 * parameter block in a0 and ioTrap put right, a call of _HFSDispatch with its selector in d0 (ROM $F0E0 to $F11E). One that is not ours goes to the routine that was there.
 * The Mac's side is below "the Mac's side"; the host's (all of dos.library) above it, one request q at a time: the File Manager itself takes one call after the other.
 *
 * | On the Mac         | On the Amiga                                                                                                             |
 * | a file             | the file: its data fork                                                                                                  |
 * | second fork, type and creator | "._" and the name: an AppleDouble file (Apple, "AppleSingle/AppleDouble Formats", version 2) with this name as macOS gives it. Made when there is  |
 * |                    | a second fork, a type that types.h does not find by itself, or a name that AmigaOS cannot hold. Not shown to the Mac     |
 * | type and creator without that file | types.h                                                                                                |
 * | text (type TEXT)   | the characters changed one for one as they are read and written: CR and LF, Mac Roman and Latin 1. No character is lost: the table is a permutation |
 * | a name's characters| Mac Roman, Latin 1; "/" and what AmigaOS has not become "_", the Mac's name is kept in the "._" file (Real Name)          |
 * | a name too long    | for the Mac: cut, "#" and four digits, the extension; for the Amiga's file system: cut, "~" and four digits                |
 * | locked             | protected from deletion or writing                                                                                       |
 * | invisible          | NAME.info                                                                                                                |
 * | dates              | the one that the Amiga has                                                                                               |
 *
 * An end of the Mac OS, whichever (its own, a crash, Ctrl-C): drives_close closes each open file with all that the Mac program had written, its length and that of the
 * second fork in the header right. What the program had not written yet is not there, as after a crash on a Mac. */
#include "macprog.h"
#include "settings.h"
#pragma GCC diagnostic ignored "-Wmultichar"
#include "types.h"
int latin_to_mac(const char *s, char *out, int max), ci_eq(const char *a, const char *b), ci_upper(int c); void mac_name_to_latin(const u8 *s, int n, char *out, int max);   /* ../macfs/charset.c */
extern const u8 mac_to_latin[128];
#define MAXD   20
#define FSID   0x616D                                   /* of drives and volumes: "am"; numbers above 255 are of file systems, 0 is HFS (Inside Macintosh: Files, "Volume Control Blocks") */
#define NAMES  108
#define FORKS  96
#define EPOCH  27029                                    /* days from 1904, the Mac's first, to 1978, the Amiga's */
enum { D_NONE, D_NEW, D_ON, D_GONE, D_OFF };             /* D_NEW and D_GONE wait for the Mac's side; D_OFF: free again when the Mac's volume is gone */
static struct drive { volatile u8 state; u8 locked; u8 vn[28]; char name[32]; u32 root, task, max, vcb, own; u8 ram; } drives[MAXD];
static u32 on;                                           /* the part is in use */

/* a directory entry as the Mac is told of it */
struct entry { char *name, *side; u8 mac[32]; u32 size, prot, date, rsize; u8 dir, known, finfo[32]; };
/* the request */
static struct { u32 op, drv, dir, id, parent, fork, pos, len, val, count; u8 wr, rsrc, mac[256], to[256]; char name[NAMES]; struct entry e; u32 buf; u32 total, used, size, state, date; } q;

/* ---- names ---- */
static int len(const char *s) { int n = 0; while (s[n]) n++; return n; }
static void cpy(char *d, const char *s) { while ((*d++ = *s++)) ; }
static void mem0(void *p, u32 n) { u8 *b = p; while (n--) *b++ = 0; }
static u8 m2l[256], l2m[256];                            /* text: a permutation and its inverse */
static u8 sure[256];                                     /* a Mac character that comes back as it was */
static void tables(void)
{
	u32 c, l, k = 0x80; u8 used[256]; char s[2], o[2];
	mem0(used, 256); mem0(sure, 256);
	for (c = 0; c < 0x80; c++) { m2l[c] = c; used[c] = 1; sure[c] = c >= 32 && c < 0x7F && c != '/' && c != ':'; }
	m2l[13] = 10; m2l[10] = 13; s[1] = 0;
	for (c = 0x80; c < 256; c++) { s[0] = l = mac_to_latin[c - 0x80]; if (l >= 0xA0 && !used[l] && !latin_to_mac(s, o, 1) && (u8)o[0] == c) { m2l[c] = l; used[l] = 1; sure[c] = 1; } }
	for (c = 0x80; c < 256; c++) if (!sure[c]) { while (used[k]) k++; m2l[c] = k; used[k] = 1; }
	for (c = 0; c < 256; c++) l2m[m2l[c]] = c;
}
static u32 hash(const char *s) { u32 h = 5381; while (*s) h = h * 33 ^ (u8)ci_upper(*s++); return h; }
static char *hex4(char *p, u32 h) { u32 i; for (i = 0; i < 4; i++) *p++ = "0123456789ABCDEF"[h >> (12 - 4 * i) & 15]; *p = 0; return p; }
static int mac_plain(const u8 *m) { u32 i; for (i = 1; i <= m[0]; i++) if (!sure[m[i]]) return 0; return !(m[1] == '.' && m[2] == '_' && m[0] > 1); }
static void to_latin(const u8 *m, char *out)             /* any Mac name; plain ones come back the same */
{
	mac_name_to_latin(m + 1, m[0], out, NAMES);
	if (out[0] == '.' && out[1] == '_') out[0] = '_';
}
static void cut(char *s, u32 max) { u32 n = len(s), h = hash(s); if (n <= max) return; s[max - 5] = '~'; hex4(s + max - 4, h); }
void to_mac(const char *s, u8 *m, u32 max)        /* a Latin 1 name of any length */
{
	u32 n, i, e, x; char one[2], o[2];
	if (!latin_to_mac(s, (char *)m + 1, max)) { m[0] = len((char *)m + 1); return; }
	n = len(s); for (e = n; e && s[e] != '.' && n - e < 5; e--) ; if (s[e] != '.' || !e) e = n;
	x = n - e; one[1] = 0;
#define PUT(c) do { one[0] = (c); m[++m[0]] = latin_to_mac(one, o, 1) ? '_' : o[0]; } while (0)
	for (m[0] = 0, i = 0; i < e && m[0] < max - 5 - x; i++) PUT(s[i]);
	m[++m[0]] = '#'; hex4((char *)m + 1 + m[0], hash(s)); m[0] += 4;
	for (i = e; i < n; i++) PUT(s[i]);
}
int mac_eq(const u8 *a, const u8 *b)
{
	u32 i;
	if (a[0] != b[0]) return 0;
	for (i = 1; i <= a[0]; i++) if (a[i] != b[i] && !(sure[a[i]] && sure[b[i]] && ci_upper(m2l[a[i]]) == ci_upper(m2l[b[i]]))) return 0;
	return 1;
}
static u32 mac_date(const u32 *d) { return (d[0] + EPOCH) * 86400 + d[1] * 60 + d[2] / 50; }
static void amiga_date(u32 t, u32 *d) { u32 s = t % 86400; d[0] = t / 86400 - EPOCH; d[1] = s / 60; d[2] = s % 60 * 50; }

/* ---- memory ---- */
static u32 pool;
static void *pget(u32 p, u32 n) { return (void *)lc(SysBase, -708, (n + 7) & ~7, 0, 0, 0, p, 0, 0, 0); }
static void pfree(u32 p, void *m, u32 n) { lc(SysBase, -714, (n + 7) & ~7, 0, 0, 0, p, (u32)m, 0, 0); }
static u32 pnew(void) { return lc(SysBase, -696, 0x10001, 16384, 8192, 0, 0, 0, 0, 0); }
static void pdrop(u32 p) { if (p) lc(SysBase, -702, 0, 0, 0, 0, p, 0, 0, 0); }

/* ---- errors: dos/dos.h, Inside Macintosh: Files, "Result Codes" */
static s32 err_of(u32 e)
{
	static const s16 t[][2] = { { 0, -36 }, { 103, -108 }, { 202, -47 }, { 203, -48 }, { 204, -120 }, { 205, -43 }, { 206, -37 }, { 210, -37 }, { 212, -43 }, { 213, -44 }, { 214, -44 }, { 215, -50 }, { 216, -47 },
		{ 218, -53 }, { 219, -39 }, { 221, -34 }, { 222, -45 }, { 223, -45 }, { 224, -54 }, { 225, -53 }, { 226, -53 }, { 209, -50 } };
	u32 i;
	for (i = 0; i < sizeof t / sizeof *t; i++) if ((u32)t[i][0] == e) return t[i][1];
	return -36;
}
static s32 failed(void) { u32 e = dos(-132, 0, 0, 0); s32 m = err_of(e); mlog("drives: dos error %d: %d\n", e, m); return m; }

/* ---- directories by their number: 2 is a volume's root ---- */
struct node { struct node *id_next; u32 id, drv, parent; char name[NAMES]; };
static struct node *nodes[256]; static u32 next_id;
static struct node *node(u32 drv, u32 id) { struct node *n; for (n = nodes[id & 255]; n && (n->id != id || n->drv != drv); n = n->id_next) ; return n; }
static u32 node_id(u32 drv, u32 parent, const char *name)
{
	struct node *n; u32 i;
	for (i = 0; i < 256; i++) for (n = nodes[i]; n; n = n->id_next) if (n->parent == parent && n->drv == drv && ci_eq(n->name, name)) return n->id;
	if (!(n = pget(pool, sizeof *n))) return 0;
	n->id = ++next_id; n->drv = drv; n->parent = parent; cpy(n->name, name);
	n->id_next = nodes[n->id & 255]; nodes[n->id & 255] = n;
	return n->id;
}
static u32 file_id(u32 dir, const char *name) { return ((hash(name) ^ dir * 0x9E3779B1u) & 0x3FFFFFFF) | 0x40000000; }
static u32 lock_in(u32 dir, const char *name) { u32 old = dos(-126, dir, 0, 0), l = dos(-84, (u32)name, -2, 0); dos(-126, old, 0, 0); return l; }
static void unlock(u32 l) { if (l) dos(-90, l, 0, 0); }
static u32 dir_lock(u32 drv, u32 id)                     /* the caller unlocks it; 0: IoErr */
{
	struct node *up[64], *n; u32 k = 0, at = 0, l, m; char path[220]; int i;
	for (; id != 2; id = n->parent) { if (k == 64 || !(n = node(drv, id))) { lc(DOSBase, -462, 0, 204, 0, 0, 0, 0, 0, 0); return 0; } up[k++] = n; }      /* SetIoErr */
	path[0] = 0;
	for (l = 0, i = k - 1; i >= 0; i--) {
		if (at && at + len(up[i]->name) + 2 > sizeof path) { m = lock_in(l ? l : drives[drv].root, path); unlock(l); if (!(l = m)) return 0; at = 0; }
		if (at) path[at++] = '/';
		cpy(path + at, up[i]->name); at += len(up[i]->name);
	}
	m = lock_in(l ? l : drives[drv].root, path); unlock(l);
	return m;
}

/* ---- the second file: "._" and the name ---- */
#define SIDE_LEN 160                                     /* of one that is made here: three entries: 9 at 64, 3 at 96 (room for 63 characters), 2 behind them */
struct side { u32 fh, finfo, rname, rlen, rsrc, rsize, rent, size; };     /* places in the file; rent: of the second fork's entry in the header */
static void side_name(const char *name, u32 max, char *out) { char t[NAMES + 4]; t[0] = '.'; t[1] = '_'; cpy(t + 2, name); cut(t, max ? max : NAMES - 1); cpy(out, t); }
static int rd(u32 fh, u32 pos, void *b, u32 n) { return dos(-66, fh, pos, -1) != ~0u && dos(-42, fh, (u32)b, n) == n; }
static int wt(u32 fh, u32 pos, const void *b, u32 n) { return dos(-66, fh, pos, -1) != ~0u && dos(-48, fh, (u32)b, n) == n; }
static int side_read(struct side *s)                     /* s->fh is open; 0: no AppleDouble file */
{
	u32 h[10], e[3], i, n;
	s->finfo = s->rname = s->rsrc = s->rsize = s->rlen = s->rent = 0;
	if (!rd(s->fh, 0, h, 26) || h[0] != 0x00051607) return 0;
	n = h[6] >> 16; if (n > 32) return 0;
	for (i = 0; i < n; i++) {
		if (!rd(s->fh, 26 + i * 12, e, 12)) return 0;
		if (e[0] == 9 && e[2] >= 32) s->finfo = e[1];
		if (e[0] == 3) { s->rname = e[1]; s->rlen = e[2]; }
		if (e[0] == 2) { s->rsrc = e[1]; s->rsize = e[2]; s->rent = 26 + i * 12; }
	}
	dos(-66, s->fh, 0, 1); s->size = dos(-66, s->fh, 0, -1);
	if (s->rsrc && s->rsrc + s->rsize > s->size) s->rsize = s->size > s->rsrc ? s->size - s->rsrc : 0;
	return 1;
}
/* a whole new one, under its name at the end alone */
static s32 side_make(u32 dir, const char *side, const u8 *finfo, const u8 *real)
{
	static u8 b[SIDE_LEN]; u32 *h = (u32 *)b, i, fh, old = dos(-126, dir, 0, 0); s32 e = 0;
	static const u32 ent[9] = { 9, 64, 32, 3, 96, 0, 2, SIDE_LEN, 0 };
	mem0(b, sizeof b);
	h[0] = 0x00051607; h[1] = 0x00020000; W(b + 24) = 3;
	for (i = 0; i < 9; i++) { W(b + 26 + i * 4) = ent[i] >> 16; W(b + 28 + i * 4) = ent[i]; }
	W(b + 26 + 5 * 4 + 2) = real[0];
	for (i = 0; i < 32; i++) b[64 + i] = finfo[i];
	for (i = 0; i < real[0] && i < 63; i++) b[96 + i] = real[1 + i];
	if (!(fh = dos(-30, (u32)side, 1006, 0))) e = failed();
	else {
		if (dos(-48, fh, (u32)b, sizeof b) != sizeof b) e = failed();
		if (!dos(-36, fh, 0, 0) && !e) e = failed();
		if (e) dos(-72, (u32)side, 0, 0);
	}
	dos(-126, old, 0, 0);
	return e;
}
static u32 side_open(u32 dir, const char *side, struct side *s)      /* 1: open and one of ours or Apple's */
{
	u32 old = dos(-126, dir, 0, 0);
	s->fh = dos(-30, (u32)side, 1005, 0); dos(-126, old, 0, 0);
	if (!s->fh) return 0;
	if (side_read(s)) return 1;
	dos(-36, s->fh, 0, 0); s->fh = 0;
	return 0;
}

/* ---- what the Mac has set of a file's type, flags and name, for as long as it runs; written when the file is closed, if there is a need */
struct note { struct note *next; u32 drv, dir; u8 finfo[32], real[32], dirty, lossy; char name[NAMES]; };
static struct note *notes_;
static struct note *note_of(u32 drv, u32 dir, const char *name, int make)
{
	struct note *n; for (n = notes_; n; n = n->next) if (n->drv == drv && n->dir == dir && ci_eq(n->name, name)) return n;
	if (!make || !(n = pget(pool, sizeof *n))) return 0;
	n->drv = drv; n->dir = dir; cpy(n->name, name); n->next = notes_; notes_ = n;
	return n;
}
static void note_drop(u32 drv, u32 dir, const char *name)
{
	struct note **p, *n;
	for (p = &notes_; (n = *p); p = &n->next) if (n->drv == drv && n->dir == dir && ci_eq(n->name, name)) { *p = n->next; pfree(pool, n, sizeof *n); return; }
}

/* ---- a type by the table ---- */
static int is_text(const u8 *b, u32 n) { u32 i; for (i = 0; i < n; i++) if ((b[i] < 32 && !(b[i] >= 9 && b[i] <= 13) && b[i] != 27) || b[i] == 0x7F) return 0; return 1; }
static void type_of(u32 dir, const char *name, u8 *finfo)
{
	const char *x = 0, *p; u8 b[256]; u32 i, k, n = 0, fh, old, t = NO_TYPE, c = 0;
	mem0(finfo, 32);
	for (p = name; *p; p++) if (*p == '.') x = p + 1;
	if (x && ci_eq(x, "info")) W(finfo + 8) = 0x4000;      /* invisible */
	if (!x) x = name;
	for (i = 0; i < sizeof by_ext / sizeof *by_ext; i++) if (ci_eq(x, by_ext[i].ext)) { t = by_ext[i].type; c = by_ext[i].creator; break; }
	if (t == 'TEXT' || i == sizeof by_ext / sizeof *by_ext) {
		t = NO_TYPE; c = 0;
		old = dos(-126, dir, 0, 0);
		if ((fh = dos(-30, (u32)name, 1005, 0))) { n = dos(-42, fh, (u32)b, sizeof b); if ((s32)n < 0) n = 0; dos(-36, fh, 0, 0); }
		dos(-126, old, 0, 0);
		for (i = 0; i < sizeof by_head / sizeof *by_head; i++) {
			for (k = 0; k < by_head[i].n && by_head[i].at + k < n && b[by_head[i].at + k] == (u8)by_head[i].what[k]; k++) ;
			if (k == by_head[i].n) { t = by_head[i].type; c = by_head[i].creator; goto found; }
		}
		if (fh && is_text(b, n)) { t = 'TEXT'; c = 'ttxt'; }
	}
found:	L(finfo) = t; L(finfo + 4) = c ? c : NO_TYPE;
}

/* ---- open forks ---- */
#define FBUF 4096
static struct fork { u32 refs, drv, dir, fh, base, eof, buf_at, buf_n, buf_t, rent; u8 rsrc, text, grown, wrote; u8 *buf; char name[NAMES]; } forks[FORKS];
static struct fork *fork_of(u32 drv, u32 dir, const char *name, int rsrc)      /* rsrc 2: either */
{
	u32 i; for (i = 0; i < FORKS; i++) if (forks[i].refs && forks[i].drv == drv && forks[i].dir == dir && (rsrc == 2 || forks[i].rsrc == rsrc) && ci_eq(forks[i].name, name)) return &forks[i];
	return 0;
}
static void changed(u32 drv);

/* what is known of an entry: note, second file, table */
static void entry_info(u32 drv, u32 dirid, u32 dir, struct entry *e)
{
	struct note *n = note_of(drv, dirid, e->name, 0); struct side s; struct fork *f; char sn[NAMES + 4]; u32 r[8]; u8 nm[32]; u32 i;
	e->known = 1; e->rsize = 0;
	if (e->dir) { if (n) for (i = 0; i < 32; i++) e->finfo[i] = n->finfo[i]; else mem0(e->finfo, 32); return; }
	if (e->side) cpy(sn, e->side); else side_name(e->name, drives[drv].max, sn);
	s.finfo = 0;
	if (e->side != (char *)1 && side_open(dir, sn, &s)) {
		e->rsize = s.rsize;
		if (s.finfo) { if (rd(s.fh, s.finfo, r, 32)) for (i = 0; i < 8; i++) L(e->finfo + i * 4) = r[i]; else s.finfo = 0; }
		if (s.rname && s.rlen && s.rlen < 32 && rd(s.fh, s.rname, nm + 1, s.rlen)) {      /* the Mac's name, when this file is what becomes of it here */
			char t[NAMES]; nm[0] = s.rlen; to_latin(nm, t); if (!ci_eq(t, e->name)) cut(t, len(e->name));
			if (ci_eq(t, e->name)) for (i = 0; i <= nm[0]; i++) e->mac[i] = nm[i];
		}
		dos(-36, s.fh, 0, 0);
	}
	if (!s.finfo || (!L(e->finfo) && !L(e->finfo + 4) && !n)) type_of(dir, e->name, e->finfo);
	if (n) { for (i = 0; i < 32; i++) e->finfo[i] = n->finfo[i]; if (n->lossy) for (i = 0; i < 32; i++) e->mac[i] = n->real[i]; }
	if ((f = fork_of(drv, dirid, e->name, 1))) e->rsize = f->eof;
	if ((f = fork_of(drv, dirid, e->name, 0))) e->size = f->eof;
}
static u32 fib_[66] __attribute__((aligned(4)));
#define FIB_NAME ((char *)fib_ + 8)
static void from_fib(struct entry *e, char *name)
{
	const u8 *b = (const u8 *)fib_;
	e->name = name; e->dir = (s32)L(b + 4) > 0; e->size = L(b + 124); e->prot = L(b + 116); e->date = mac_date((const u32 *)(b + 132)); e->known = 0; e->side = 0;
	to_mac(name, e->mac, 31);
}

/* ---- listings of directories, the last ones used ---- */
#define LISTS 6
static struct list { u32 pool, drv, dir, stamp[3], at, used, n; struct entry **e; } lists[LISTS];
static u32 list_t;
static void list_drop(struct list *l) { pdrop(l->pool); l->pool = 0; l->n = 0; }
static void changed(u32 drv) { drives[drv].own++; }
static void list_forget(u32 drv, u32 dir) { u32 i; for (i = 0; i < LISTS; i++) if (lists[i].pool && lists[i].drv == drv && lists[i].dir == dir) list_drop(&lists[i]); changed(drv); }
static int before(const char *a, const char *b) { for (; *a && ci_upper(*a) == ci_upper(*b); a++, b++) ; return ci_upper(*a) < ci_upper(*b); }
static struct list *list(u32 drv, u32 dir, int first)    /* first: a new count begins, so it is read again when it is old */
{
	struct list *l = 0, *o = &lists[0]; struct entry **e, *x, *side[64], *y; struct link { struct link *next; struct entry e; } *all = 0, *k; u32 i, j, n = 0, dl, gap, st[3];
	for (i = 0; i < LISTS; i++) { if (lists[i].pool && lists[i].drv == drv && lists[i].dir == dir) l = &lists[i]; if (!lists[i].pool || (o->pool && (s32)(lists[i].used - o->used) < 0)) o = &lists[i]; }
	if (l && !(first && host_ticks - l->at > 60) && host_ticks - l->at < 36000) { l->used = ++list_t; return l; }
	if (!(dl = dir_lock(drv, dir))) return 0;
	if (!dos(-102, dl, (u32)fib_, 0)) { unlock(dl); return 0; }
	for (i = 0; i < 3; i++) st[i] = fib_[33 + i];
	if (l && l->stamp[0] == st[0] && l->stamp[1] == st[1] && l->stamp[2] == st[2] && host_ticks - l->at < 600) { unlock(dl); l->used = ++list_t; return l; }
	if (!l) l = o;
	list_drop(l);
	if (!(l->pool = pnew())) { unlock(dl); return 0; }
	for (i = 0; i < 64; i++) side[i] = 0;
	while (dos(-108, dl, (u32)fib_, 0)) {
		char *nm; if (!(k = pget(l->pool, sizeof *k)) || !(nm = pget(l->pool, len(FIB_NAME) + 1))) { unlock(dl); list_drop(l); lc(DOSBase, -462, 0, 103, 0, 0, 0, 0, 0, 0); return 0; }
		cpy(nm, FIB_NAME); from_fib(&k->e, nm);
		if (nm[0] == '.' && nm[1] == '_' && !k->e.dir) { i = hash(nm) & 63; k->e.side = (char *)side[i]; side[i] = &k->e; continue; }
		k->next = all; all = k; n++;
	}
	unlock(dl);
	if (!(l->e = e = pget(l->pool, (n + 1) * 4))) { list_drop(l); return 0; }
	for (i = 0; all; all = all->next) {
		char sn[NAMES + 4];
		x = e[i++] = &all->e; x->side = (char *)1;             /* none */
		if (!x->dir) { side_name(x->name, drives[drv].max, sn); for (y = side[hash(sn) & 63]; y; y = (struct entry *)y->side) if (ci_eq(y->name, sn)) { x->side = y->name; break; } }
	}
	for (gap = n / 2; gap; gap /= 2) for (i = gap; i < n; i++) for (x = e[i], j = i; j >= gap && before(x->name, e[j - gap]->name); j -= gap) { e[j] = e[j - gap]; e[j - gap] = x; }
	l->n = n; l->drv = drv; l->dir = dir; l->at = host_ticks; l->used = ++list_t; for (i = 0; i < 3; i++) l->stamp[i] = st[i];
	return l;
}

/* ---- a name of the Mac's in a directory: q.name, q.e; 0 or the error ---- */
static s32 look_for(u32 drv, u32 dirid, u32 dir, const u8 *m, int info)
{
	char t[NAMES]; u32 l = 0, i, k; struct list *li; struct entry *e;
	to_latin(m, t);
	for (k = 0; k < 2 && !l; k++) {
		if (k) { if (len(t) <= 30) break; cut(t, drives[drv].max); }
		if (!(l = lock_in(dir, t))) { u32 x = dos(-132, 0, 0, 0); if (x != 205 && x != 204 && x != 210) return failed(); continue; }
		if (!dos(-102, l, (u32)fib_, 0)) { unlock(l); return failed(); }
		if (!ci_eq(FIB_NAME, t)) { drives[drv].max = len(FIB_NAME); unlock(l); l = 0; }      /* cut by the file system: another file, maybe */
	}
	if (l) { unlock(l); cpy(q.name, FIB_NAME); from_fib(&q.e, q.name); }
	else {
		if (mac_plain(m) && m[0] <= 31) { for (i = 1; i <= m[0] && m[i] != '#'; i++) ; if (i > m[0]) return -43; }
		if (!(li = list(drv, dirid, 0))) return failed();
		for (i = 0; i < li->n; i++) {
			e = li->e[i]; k = len(e->name);
			if (!e->known && k > 5 && e->name[k - 5] == '~') entry_info(drv, dirid, dir, e);      /* cut by the Amiga's file system: its whole name is in the second file */
			if (mac_eq(e->mac, m)) break;
		}
		if (i == li->n) return -43;
		e = li->e[i]; cpy(q.name, e->name); q.e = *e; q.e.name = q.name; q.e.known = 0; if (!q.e.dir) q.e.side = 0;
	}
	for (i = 0; i <= m[0] && i < 32; i++) q.e.mac[i] = m[i];          /* asked by this name, known by it; a second file's name below is the same or this one's origin */
	if (info) entry_info(drv, dirid, dir, &q.e);
	return 0;
}
/* a path from directory q.dir: q.parent, q.name, q.e; an empty one is the directory itself (q.id its number, q.name empty). -120: a drawer on the way is not there */
static s32 walk(const u8 *path, int info)
{
	u32 at = 1, dir = q.dir, l, i, end = path[0] + 1; u8 c[256]; s32 e; struct node *n;
	q.parent = dir; q.name[0] = 0; q.id = dir;
	if (dir != 2 && !node(q.drv, dir)) return -120;
	if (at < end && path[at] == ':') at++;
	for (;;) {
		if (at >= end) { q.id = dir; q.name[0] = 0; return 0; }
		if (path[at] == ':') { at++; if (dir == 2) return -43; if (!(n = node(q.drv, dir))) return -120; dir = n->parent; continue; }      /* "::": up */
		for (i = 0; at < end && path[at] != ':'; ) c[++i] = path[at++];
		c[0] = i; if (at < end) at++;
		if (i > 31) return -37;
		if (!(l = dir_lock(q.drv, dir))) { failed(); return -120; }
		e = look_for(q.drv, dir, l, c, info && at >= end);
		unlock(l); q.parent = dir;
		if (e) { if (at < end) return e == -43 ? -120 : e; for (i = 0; i <= c[0]; i++) q.mac[i] = c[i]; return e; }
		if (at >= end && path[end - 1] != ':') { for (i = 0; i <= c[0]; i++) q.mac[i] = c[i]; if (q.e.dir) q.id = node_id(q.drv, dir, q.name); else q.id = file_id(dir, q.name); return 0; }
		if (!q.e.dir) return -120;
		if (!(dir = node_id(q.drv, dir, q.name))) return -108;
	}
}
static u32 count(u32 drv, u32 id, int ask) { u32 i; struct list *l; if (ask) { l = list(drv, id, 1); return l ? l->n : 0; } for (i = 0; i < LISTS; i++) if (lists[i].pool && lists[i].drv == drv && lists[i].dir == id) return lists[i].n; return 1; }
/* a directory by its number alone: q.e with its name */
static s32 dir_info(u32 id)
{
	struct node *n; u32 l, i;
	if (!(l = dir_lock(q.drv, id))) { failed(); return -120; }
	i = dos(-102, l, (u32)fib_, 0); unlock(l); if (!i) return failed();
	if (id == 2) { from_fib(&q.e, FIB_NAME); q.parent = 1; for (i = 0; i <= drives[q.drv].vn[0]; i++) q.e.mac[i] = drives[q.drv].vn[i]; q.name[0] = 0; }
	else { if (!(n = node(q.drv, id))) return -120; q.parent = n->parent; cpy(q.name, FIB_NAME); from_fib(&q.e, q.name); }
	q.e.dir = 1; q.id = id;
	entry_info(q.drv, id == 2 ? 1 : q.parent, 0, &q.e);
	return 0;
}

/* ---- the requests ---- */
static s32 h_info(void)                                  /* GetCatInfo, GetFileInfo. q.val: the index; q.wr: files alone */
{
	s32 i = q.val, e; struct list *l; u32 k, d; struct entry *x;
	if (i > 0) {
		if (!(e = walk(q.mac, 0)) && q.name[0]) { if (!q.e.dir) return -120; }
		if (e) return e;
		d = q.id; if (!(l = list(q.drv, d, i == 1))) { failed(); return -120; }
		for (k = 0; k < l->n; k++) if (!(q.wr && l->e[k]->dir) && !--i) break;
		if (k == l->n) return -43;
		x = l->e[k];
		if (!x->known || note_of(q.drv, d, x->name, 0) || fork_of(q.drv, d, x->name, 2)) { u32 dl = dir_lock(q.drv, d); if (!dl) return failed(); entry_info(q.drv, d, dl, x); unlock(dl); }
		q.e = *x; cpy(q.name, x->name); q.parent = d; q.id = x->dir ? node_id(q.drv, d, x->name) : file_id(d, x->name);
		if (x->dir) q.count = count(q.drv, q.id, 0);
	} else {
		if (i < 0) e = dir_info(q.dir); else { e = walk(q.mac, 1); if (!e && !q.name[0]) e = dir_info(q.id); }
		if (e) return e;
		if (q.e.dir) q.count = count(q.drv, q.id, 1);
	}
	if (q.e.dir) return q.wr ? -43 : 0;
	q.state = (fork_of(q.drv, q.parent, q.name, 1) ? 0x84 : 0) | (fork_of(q.drv, q.parent, q.name, 0) ? 0x88 : 0) | ((q.e.prot & 5) != 0);
	return 0;
}
static s32 may_write(void)                               /* of the volume: Info */
{
	static u32 id[9] __attribute__((aligned(4)));
	if (!dos(-114, drives[q.drv].root, (u32)id, 0)) return failed();
	return id[2] == 82 ? 0 : -44;                          /* ID_VALIDATED */
}
static char wanted[NAMES]; static u8 wanted_mac[32];
static void settle(struct note *n);
static s32 h_create(void)
{
	char t[NAMES], full[NAMES]; u32 l, old, fh, i; s32 e; struct note *n; u8 lossy, whole;
	if (!(e = walk(q.mac, 0))) return -48;
	if (e != -43) return e;
	if ((e = may_write())) return e;
	if (!q.mac[0] || q.mac[0] > 31) return -37;
	to_latin(q.mac, full); whole = wanted[0] && mac_eq(q.mac, wanted_mac); if (whole) cpy(full, wanted);
	for (i = 0; i < 2; i++) {
		cpy(t, full); cut(t, drives[q.drv].max);
		if (!(l = dir_lock(q.drv, q.parent))) { failed(); return -120; }
		old = dos(-126, l, 0, 0); e = 0;
		if (q.wr) { if ((fh = dos(-120, (u32)t, 0, 0))) { if (dos(-102, fh, (u32)fib_, 0)) cpy(q.name, FIB_NAME); dos(-90, fh, 0, 0); } else e = failed(); }
		else if ((fh = dos(-30, (u32)t, 1006, 0))) { if (dos(-390, fh, (u32)fib_, 0)) cpy(q.name, FIB_NAME); else cpy(q.name, t); if (!dos(-36, fh, 0, 0)) e = failed(); }
		else e = failed();
		if (!e && !ci_eq(q.name, t)) { dos(-72, (u32)q.name, 0, 0); drives[q.drv].max = len(q.name); e = 1; }     /* a shorter name than was asked for: once more with the cut one */
		dos(-126, old, 0, 0); unlock(l);
		if (e <= 0) break;
	}
	if (e) return e > 0 ? -37 : e;
	list_forget(q.drv, q.parent);
	lossy = whole ? !ci_eq(full, q.name) : !mac_plain(q.mac) || !ci_eq(full, q.name);
	if (!q.wr) {
		note_drop(q.drv, q.parent, q.name);
		if ((n = note_of(q.drv, q.parent, q.name, 1))) { L(n->finfo) = L(n->finfo + 4) = 0; n->dirty = n->lossy = lossy; for (i = 0; i <= q.mac[0]; i++) n->real[i] = q.mac[i]; }
		q.id = file_id(q.parent, q.name);
	} else q.id = node_id(q.drv, q.parent, q.name);
	return 0;
}
static void side_away(u32 l, u32 drv, const char *name) { char sn[NAMES + 4]; u32 old = dos(-126, l, 0, 0); side_name(name, drives[drv].max, sn); dos(-72, (u32)sn, 0, 0); dos(-126, old, 0, 0); }
static s32 h_delete(void)
{
	s32 e = walk(q.mac, 0); u32 l, old, sub, again, i; struct side s;
	if (e) return e;
	if (!q.name[0]) return -47;
	if (fork_of(q.drv, q.parent, q.name, 2)) return -47;
	if ((e = may_write())) return e;
	if (q.e.dir && (sub = dir_lock(q.drv, q.id))) {          /* second files whose first ones are gone would keep the drawer */
		if (!count(q.drv, q.id, 1)) do {
			again = 0;
			if (dos(-102, sub, (u32)fib_, 0)) while (!again && dos(-108, sub, (u32)fib_, 0)) if (FIB_NAME[0] == '.' && FIB_NAME[1] == '_' && side_open(sub, FIB_NAME, &s)) {
				dos(-36, s.fh, 0, 0); old = dos(-126, sub, 0, 0); again = dos(-72, (u32)FIB_NAME, 0, 0); dos(-126, old, 0, 0); }
		} while (again);
		unlock(sub);
	}
	if (!(l = dir_lock(q.drv, q.parent))) return -120;
	old = dos(-126, l, 0, 0); if (!dos(-72, (u32)q.name, 0, 0)) e = failed(); dos(-126, old, 0, 0);
	if (!e && !q.e.dir) side_away(l, q.drv, q.name);
	unlock(l);
	if (e) return e;
	note_drop(q.drv, q.parent, q.name); list_forget(q.drv, q.parent);
	if (q.e.dir) for (i = 0; i < 256; i++) { struct node **p, *n; for (p = &nodes[i]; (n = *p); ) if (n->id == q.id && n->drv == q.drv) { *p = n->id_next; pfree(pool, n, sizeof *n); } else p = &n->id_next; }
	return 0;
}
static int path_of(u32 drv, u32 id, char *out, u32 max)     /* from the root, "/" behind each drawer */
{
	struct node *n; u32 k;
	if (id == 2) { out[0] = 0; return 1; }
	if (!(n = node(drv, id)) || !path_of(drv, n->parent, out, max)) return 0;
	k = len(out); if (k + len(n->name) + 2 > max) return 0;
	cpy(out + k, n->name); k = len(out); out[k] = '/'; out[k + 1] = 0;
	return 1;
}
/* Rename (q.to: the new name) and CatMove (q.wr; q.val: the new directory) */
static s32 h_rename(void)
{
	static char a[256], b[256], sa[256], sb[256]; char from[NAMES], to[NAMES]; u8 mac[32]; u32 dir, id, old, i, isdir; s32 e; struct node *n; struct note *t;
	if ((e = walk(q.mac, 0))) return e;
	if (!q.name[0]) return -46;
	if ((e = may_write())) return e;
	cpy(from, q.name); dir = q.parent; id = q.id; isdir = q.e.dir;
	if (q.wr) { u8 none[2] = { 0, 0 }; q.dir = q.val; if ((e = walk(q.to[0] ? q.to : none, 0))) return e; if (q.name[0] && !q.e.dir) return -120; q.val = q.id; cpy(to, from);
		for (i = q.val; i != 2; i = n->parent) { if (i == id) return -122; if (!(n = node(q.drv, i))) return -120; } }      /* badMovErr */
	else {
		u8 *m = q.to; if (m[0] && m[1] == ':') { m[1] = m[0] - 1; m++; } if (m[0] && m[m[0]] == ':') m[0]--;
		if (!m[0] || m[0] > 31) return -37;
		q.val = dir; to_latin(m, to); cut(to, drives[q.drv].max); for (i = 0; i <= m[0]; i++) mac[i] = m[i];
	}
	if (!path_of(q.drv, dir, a, sizeof a - NAMES) || !path_of(q.drv, q.val, b, sizeof b - NAMES)) return -37;
	cpy(sa, a); cpy(sb, b); side_name(from, drives[q.drv].max, sa + len(sa)); side_name(to, drives[q.drv].max, sb + len(sb));
	cpy(a + len(a), from); cpy(b + len(b), to);
	old = dos(-126, drives[q.drv].root, 0, 0);
	if (!ci_eq(a, b) && (i = dos(-84, (u32)b, -2, 0))) { unlock(i); e = -48; }
	else if (!dos(-78, (u32)a, (u32)b, 0)) e = failed();
	else if (!isdir && (i = dos(-84, (u32)sa, -2, 0))) { unlock(i); if (!ci_eq(sa, sb)) dos(-72, (u32)sb, 0, 0); if (!dos(-78, (u32)sa, (u32)sb, 0)) { e = failed(); dos(-78, (u32)b, (u32)a, 0); } }
	dos(-126, old, 0, 0);
	if (e) return e;
	if (isdir) { if ((n = node(q.drv, id))) { n->parent = q.val; cpy(n->name, to); } }
	else {
		for (i = 0; i < FORKS; i++) if (forks[i].refs && forks[i].drv == q.drv && forks[i].dir == dir && ci_eq(forks[i].name, from)) { forks[i].dir = q.val; cpy(forks[i].name, to); }
		if (!ci_eq(from, to) || dir != q.val) note_drop(q.drv, q.val, to);
		if ((t = note_of(q.drv, dir, from, 0))) { t->dir = q.val; cpy(t->name, to); }
		if (!q.wr) {
			char x[NAMES]; to_latin(mac, x);
			if (t || !mac_plain(mac) || !ci_eq(x, to)) {
				if (!t && (t = note_of(q.drv, q.val, to, 1))) { u32 l; struct entry e2; if ((l = dir_lock(q.drv, q.val))) { mem0(&e2, sizeof e2); e2.name = to; entry_info(q.drv, q.val, l, &e2); unlock(l); for (i = 0; i < 32; i++) t->finfo[i] = e2.finfo[i]; } }
				if (t) { for (i = 0; i <= mac[0]; i++) t->real[i] = mac[i]; t->lossy = !mac_plain(mac) || !ci_eq(x, to); t->dirty = 1; }
			}
		}
	}
	list_forget(q.drv, dir); list_forget(q.drv, q.val);
	return 0;
}
/* SetFileInfo, SetCatInfo: q.e.finfo (q.rsrc: all 32 bytes, else 16), q.date */
static s32 h_set(void)
{
	u8 f[32]; u32 i, date = q.date, all = q.rsrc, l, old, d[3]; s32 e; struct note *n;
	for (i = 0; i < 32; i++) f[i] = q.e.finfo[i];
	if ((e = walk(q.mac, 1))) return e;
	if (!q.name[0]) return 0;
	for (i = 0; i < (all ? 32 : 16) && f[i] == q.e.finfo[i]; i++) ;
	if (i < (all ? 32 : 16)) {
		if ((e = may_write())) return e;
		if (!(n = note_of(q.drv, q.parent, q.name, 0))) { if (!(n = note_of(q.drv, q.parent, q.name, 1))) return -108; for (i = 0; i < 32; i++) n->finfo[i] = q.e.finfo[i]; for (i = 0; i <= q.e.mac[0]; i++) n->real[i] = q.e.mac[i]; }
		for (i = 0; i < (all ? 32 : 16); i++) n->finfo[i] = f[i];
		n->dirty = !q.e.dir; changed(q.drv);
		{ struct fork *o = fork_of(q.drv, q.parent, q.name, 0); if (o && !o->eof) o->text = L(f) == 'TEXT' || L(f) == 'ttro'; }
	}
	if (date && date != q.e.date && !fork_of(q.drv, q.parent, q.name, 0)) {
		if ((e = may_write())) return e;
		amiga_date(date, d);
		if ((l = dir_lock(q.drv, q.parent))) { old = dos(-126, l, 0, 0); if (!dos(-396, (u32)q.name, (u32)d, 0)) e = failed(); dos(-126, old, 0, 0); unlock(l); list_forget(q.drv, q.parent); }
	}
	return e;
}
static s32 h_protect(void)                               /* q.val 1: locked. RWED count the other way round: a bit set forbids (dos/dos.h: 0 delete, 2 write) */
{
	s32 e = walk(q.mac, 0); u32 l, old, p;
	if (e) return e;
	if (!q.name[0]) return -43;
	if ((e = may_write())) return e;
	p = q.val ? q.e.prot | 5 : q.e.prot & ~5;
	if (p == q.e.prot) return 0;
	if (!(l = dir_lock(q.drv, q.parent))) return -120;
	old = dos(-126, l, 0, 0); if (!dos(-186, (u32)q.name, p, 0)) e = failed(); dos(-126, old, 0, 0); unlock(l);
	list_forget(q.drv, q.parent);
	return e;
}

/* ---- reading and writing ---- */
/* second file of a fork that has none yet, or whose second fork is not the last thing in it: made, made anew */
static s32 fork_side(struct fork *f)
{
	char sn[NAMES + 4]; u32 l; s32 e = 0; struct side s; struct entry x; struct note *n = note_of(f->drv, f->dir, f->name, 0); u8 real[32]; u32 i;
	if (f->fh) return 0;
	if (!(l = dir_lock(f->drv, f->dir))) return -120;
	mem0(&x, sizeof x); x.name = f->name; to_mac(f->name, x.mac, 31);
	side_name(f->name, drives[f->drv].max, sn);
	if (!side_open(l, sn, &s)) {
		entry_info(f->drv, f->dir, l, &x);
		for (i = 0; i < 32; i++) real[i] = n && n->lossy ? n->real[i] : x.mac[i];
		if (!(e = side_make(l, sn, x.finfo, real)) && !side_open(l, sn, &s)) e = -36;
		if (n && !e) n->dirty = 0;
		list_forget(f->drv, f->dir);
	}
	if (!e && (!s.rent || s.rsrc < 26 || (s.rsize && s.rsrc + s.rsize < s.size))) {      /* what the header names behind the second fork stays; the fork goes to the end */
		static u8 b[2048]; u32 at, k, end = (s.size + 3) & ~3; u32 ent[3] = { 2, end, s.rsize };
		if (!s.rent) { mlog("drives: %s: no second fork in the header\n", sn); e = -36; }
		for (at = 0; at < s.rsize && !e; at += k) { k = s.rsize - at < sizeof b ? s.rsize - at : sizeof b; if (!rd(s.fh, s.rsrc + at, b, k) || !wt(s.fh, end + at, b, k)) e = failed(); }
		if (!e && !wt(s.fh, s.rent, ent, 12)) e = failed();
		s.rsrc = end;
	}
	if (e) { if (s.fh) dos(-36, s.fh, 0, 0); unlock(l); return e; }
	f->fh = s.fh; f->base = s.rsrc; f->eof = s.rsize; f->rent = s.rent; unlock(l);
	return 0;
}
static s32 h_open(void)                                  /* q.rsrc, q.wr: for writing. q.fork, q.count: the fork's length */
{
	s32 e = walk(q.mac, 1); struct fork *f; u32 l, old, i; struct side s; char sn[NAMES + 4];
	if (e) return e;
	if (!q.name[0] || q.e.dir) return -43;
	if (q.wr && (q.e.prot & 4)) return -54;
	if (q.wr && may_write()) return -54;                   /* permErr */
	if ((f = fork_of(q.drv, q.parent, q.name, q.rsrc))) { f->refs++; q.fork = f - forks; q.count = f->eof; return 0; }
	for (i = 0; i < FORKS && forks[i].refs; i++) ;
	if (i == FORKS) return -42;
	f = &forks[i]; mem0(f, sizeof *f);
	f->drv = q.drv; f->dir = q.parent; f->rsrc = q.rsrc; cpy(f->name, q.name);
	if (!(l = dir_lock(q.drv, q.parent))) return -120;
	if (!q.rsrc) {
		old = dos(-126, l, 0, 0); f->fh = dos(-30, (u32)q.name, 1005, 0); if (!f->fh) { e = failed(); if (e == -47) e = -49; } dos(-126, old, 0, 0);
		f->text = L(q.e.finfo) == 'TEXT' || L(q.e.finfo) == 'ttro';
		if (f->fh) { dos(-66, f->fh, 0, 1); f->eof = dos(-66, f->fh, 0, -1); }
	} else {
		side_name(q.name, drives[q.drv].max, sn);
		if (side_open(l, sn, &s)) {
			if (s.rent && !(s.rsize && s.rsrc + s.rsize < s.size)) { f->fh = s.fh; f->base = s.rsrc; f->eof = s.rsize; f->rent = s.rent; }
			else { dos(-36, s.fh, 0, 0); if (s.rsize) { f->refs = 1; e = fork_side(f); f->refs = 0; } }
		}
	}
	unlock(l);
	if (e) { f->fh = 0; return e; }
	f->refs = 1; q.fork = i; q.count = f->eof;
	return 0;
}
static s32 header(struct fork *f) { u32 n = f->eof; if (!f->rsrc || !f->grown || !f->fh) return 0; f->grown = 0; return wt(f->fh, f->rent + 8, &n, 4) ? 0 : failed(); }
static s32 fork_close(struct fork *f)
{
	s32 e = header(f);
	if (f->fh && !dos(-36, f->fh, 0, 0) && !e) e = failed();
	f->fh = 0; if (f->buf) FreeMem(f->buf, FBUF); f->buf = 0; f->refs = 0;
	if (f->wrote) list_forget(f->drv, f->dir);
	return e;
}
static s32 h_close(void)
{
	struct fork *f = &forks[q.fork]; struct note *n; s32 e;
	if (!f->refs) return -51;
	if (--f->refs) return 0;
	e = fork_close(f);
	if ((n = note_of(f->drv, f->dir, f->name, 0))) settle(n);
	return e;
}
/* a file's length and contents safe on the disk: closed and opened again without letting go of it */
static s32 fork_flush(struct fork *f)
{
	s32 e = header(f); u32 l, fh;
	if (!f->fh || !f->wrote) return e;
	f->wrote = 0; list_forget(f->drv, f->dir);
	if (!(l = dos(-372, f->fh, 0, 0))) return e;            /* DupLockFromFH */
	fh = f->fh; f->fh = 0;
	if (!dos(-36, fh, 0, 0) && !e) e = failed();
	if (!(f->fh = dos(-378, l, 0, 0))) { e = failed(); unlock(l); }
	return e;
}
static s32 h_flush(void) { u32 i; s32 e = 0, x; for (i = 0; i < FORKS; i++) if (forks[i].refs && (q.fork == i || (q.fork == ~0u && forks[i].drv == q.drv)) && (x = fork_flush(&forks[i]))) e = x; return e; }
static void turn(u8 *p, u32 n, const u8 *t) { while (n--) { *p = t[*p]; p++; } }
static s32 h_read(void)                                  /* q.pos, q.len, q.buf: q.count read */
{
	struct fork *f = &forks[q.fork]; u32 n, k; u8 *to = (u8 *)q.buf;
	q.count = 0;
	if (!f->refs) return -51;
	if (q.pos + q.len > f->eof && !f->rsrc && !f->wrote && f->fh) { dos(-66, f->fh, 0, 1); f->eof = dos(-66, f->fh, 0, -1); }      /* an Amiga program may have written on */
	q.val = f->eof;
	if (q.pos >= f->eof) return q.len ? -39 : 0;
	n = f->eof - q.pos < q.len ? f->eof - q.pos : q.len;
	if (!f->fh) return -36;
	while (n) {
		if (f->buf_n && host_ticks - f->buf_t < 30 && q.pos - f->buf_at < f->buf_n) {
			k = f->buf_n - (q.pos - f->buf_at); if (k > n) k = n;
			lc(SysBase, -624, k, 0, 0, 0, (u32)f->buf + q.pos - f->buf_at, (u32)to, 0, 0);
		} else if (n < FBUF / 2 && (f->buf || (f->buf = (u8 *)AllocMem(FBUF, 1)))) {
			k = f->eof - q.pos < FBUF ? f->eof - q.pos : FBUF; f->buf_n = 0;
			if (!rd(f->fh, f->base + q.pos, f->buf, k)) return failed();
			f->buf_at = q.pos; f->buf_n = k; f->buf_t = host_ticks; continue;
		} else { k = n; if (!rd(f->fh, f->base + q.pos, to, k)) return failed(); }
		if (f->text) turn(to, k, l2m);
		n -= k; to += k; q.pos += k; q.count += k;
	}
	return q.count < q.len ? -39 : 0;
}
static s32 set_eof(struct fork *f, u32 n)
{
	s32 e;
	if (!f->fh && !n) { f->eof = 0; return 0; }
	if (f->rsrc && (e = fork_side(f))) return e;
	if (!f->fh) return -36;
	if (dos(-456, f->fh, f->base + n, -1) == ~0u) return failed();
	f->eof = n; f->buf_n = 0; f->grown = f->wrote = 1;
	return 0;
}
static s32 h_seteof(void) { struct fork *f = &forks[q.fork]; return !f->refs ? -51 : f->eof == q.val ? 0 : set_eof(f, q.val); }
static s32 h_write(void)
{
	static u8 b[2048]; struct fork *f = &forks[q.fork]; u32 n = q.len, k, i; const u8 *from = (const u8 *)q.buf; s32 e;
	q.count = 0;
	if (!f->refs) return -51;
	if (!n) return 0;
	if (f->rsrc && (e = fork_side(f))) return e;
	if (!f->fh) return -36;
	if (q.pos > f->eof && (e = set_eof(f, q.pos))) return e;
	f->buf_n = 0; f->wrote = 1;
	while (n) {
		k = n;
		if (f->text) { if (k > sizeof b) k = sizeof b; for (i = 0; i < k; i++) b[i] = m2l[from[i]]; }
		if (!wt(f->fh, f->base + q.pos, f->text ? b : from, k)) { e = failed(); dos(-66, f->fh, 0, 1); i = dos(-66, f->fh, 0, -1) - f->base; if (i > f->eof && !(i >> 31)) { f->eof = i; f->grown = 1; } q.val = f->eof; return e; }
		n -= k; from += k; q.pos += k; q.count += k;
		if (q.pos > f->eof) { f->eof = q.pos; f->grown = 1; }
	}
	q.val = f->eof;
	return 0;
}
static s32 h_eof(void) { struct fork *f = &forks[q.fork]; if (!f->refs) return -51; if (!f->rsrc && !f->wrote && f->fh) { dos(-66, f->fh, 0, 1); f->eof = dos(-66, f->fh, 0, -1); } q.val = f->eof; return 0; }
static s32 h_volume(void)                                /* struct InfoData: 2 state, 3 blocks, 4 used, 5 bytes a block, 6 type */
{
	static u32 id[9] __attribute__((aligned(4)));
	if (!dos(-114, drives[q.drv].root, (u32)id, 0)) return failed();
	q.state = id[2] != 82; q.total = id[3]; q.used = id[4]; q.size = id[5] ? id[5] : 512;
	if (drives[q.drv].ram && q.total == q.used) q.total += exec(-216, 0, 0, 0, 0) / 2 / q.size;      /* the RAM disk calls itself full at any time: half of what is free */
	if (!drives[q.drv].max) drives[q.drv].max = id[6] >> 8 == 0x444F53 && (id[6] & 0xFF) < 6 ? 30 : 107;      /* DOS\0 to DOS\5; dos/dos.h, and the names of the file systems since: 107 */
	if (dos(-102, drives[q.drv].root, (u32)fib_, 0)) q.date = mac_date(fib_ + 33);
	q.count = count(q.drv, 2, 0); q.val = drives[q.drv].own;
	return 0;
}
/* what the Mac has set is written down when the file is closed and the table does not find the type by itself; a "._" file that is there is kept right in any case */
static void settle(struct note *n)
{
	u32 l, i; char sn[NAMES + 4]; struct side s; u8 t[32];
	if (!n->dirty || fork_of(n->drv, n->dir, n->name, 2)) return;
	n->dirty = 0;
	if (!(l = dir_lock(n->drv, n->dir))) return;
	side_name(n->name, drives[n->drv].max, sn);
	if (side_open(l, sn, &s)) {
		if (s.finfo) { if (!wt(s.fh, s.finfo, n->finfo, 32)) failed(); }
		if (n->lossy && s.rname == 96) { u32 k = n->real[0]; if (rd(s.fh, 26, t, 12) && L(t) == 9 && rd(s.fh, 38, t, 12) && L(t) == 3) { L(t + 8) = k; wt(s.fh, 96, n->real + 1, k); wt(s.fh, 38, t, 12); } }
		dos(-36, s.fh, 0, 0);
	} else {
		type_of(l, n->name, t);
		if (n->lossy || (L(n->finfo) && L(n->finfo) != L(t))) {
			u8 real[32]; if (n->lossy) for (i = 0; i < 32; i++) real[i] = n->real[i]; else to_mac(n->name, real, 31);
			if (side_make(l, sn, n->finfo, real)) mlog("drives: %s not written\n", sn); else list_forget(n->drv, n->dir);
		}
	}
	unlock(l);
}
enum { H_INFO, H_CREATE, H_DELETE, H_RENAME, H_SET, H_PROTECT, H_OPEN, H_CLOSE, H_FLUSH, H_READ, H_WRITE, H_SETEOF, H_EOF, H_VOLUME, H_WALK };
static s32 h_walk(void) { u32 i; s32 e = walk(q.mac, 0); if (!e && !q.name[0] && !(e = dir_info(q.id))) for (i = 0; i < 32; i++) q.mac[i] = q.e.mac[i]; return e; }
static s32 serve(u32 *a)
{
	static s32 (*const f[])(void) = { h_info, h_create, h_delete, h_rename, h_set, h_protect, h_open, h_close, h_flush, h_read, h_write, h_seteof, h_eof, h_volume, h_walk };
	(void)a;
	if (q.drv >= MAXD || !drives[q.drv].root) return -53;
	return f[q.op]();
}

/* ---- the Amiga's volumes ---- */
static int ram_disk(u32 task)
{
	u32 d = dos(-654, 5, 0, 0), is = 0;
	while ((d = dos(-690, d, 4, 0))) if (L(d + 8) == task) { u32 n = L(d + 40) * 4; if (B(n) == 3 && B(n + 1) == 'R' && B(n + 2) == 'A' && B(n + 3) == 'M') is = 1; }
	dos(-660, 5, 0, 0);
	return is;
}
static int mac_disk(u32 task, const char *name)          /* a Mac volume that the Mac OS has as a disk already: one of L:MacFileSystem (DosType MAC, cdfs/install.py) with the name of a drive of disk.c */
{
	u32 d = dos(-654, 5, 0, 0), s, v, i, is = 0, b[128]; u8 m[32]; const u8 *n = (const u8 *)b + 36;
	while ((d = dos(-690, d, 4, 0))) if (L(d + 8) == task && (s = L(d + 28)) >= 64 && !(s >> 30)) { i = L(s * 4 + 8); if (i >= 64 && !(i >> 30) && L(i * 4) >= 16 && L(i * 4 + 64) == 0x4D414300) is = 1; }
	dos(-660, 5, 0, 0);
	if (!is) return 0;
	to_mac(name, m, 27);
	for (v = 0; v < VOLS; v++) if (vols[v].blocks && !disk_read(v, 1024, 512, (u32)b) && mac_eq(n, m)) return 1;
	return 0;
}
static void scan(void)
{
	static struct { u32 task; char name[32]; } v[MAXD]; u32 d, n = 0, i, k, p; u8 seen[MAXD];
	if (!(d = dos(-666, 9, 0, 0)) || d == 1) return;       /* AttemptLockDosList: LDF_READ, LDF_VOLUMES */
	while (n < MAXD && (d = dos(-690, d, 8, 0))) {
		if (!L(d + 8) || requester_disk(L(d + 8)) || !(p = L(d + 40) * 4)) continue;
		v[n].task = L(d + 8); for (i = 0; i < B(p) && i < 31; i++) v[n].name[i] = B(p + 1 + i); v[n].name[i] = 0; n++;
	}
	dos(-660, 9, 0, 0);
	for (k = 0; k < MAXD; k++) seen[k] = 0;
	for (i = 0; i < n; i++) {
		for (k = 0; k < MAXD && !(drives[k].state != D_NONE && drives[k].state != D_GONE && drives[k].task == v[i].task && ci_eq(drives[k].name, v[i].name)); k++) ;
		if (k < MAXD) { seen[k] = 1; continue; }
		for (k = 0; k < MAXD && drives[k].state != D_NONE; k++) ;
		if (k == MAXD) break;
		{ static struct { u32 task; char name[32]; } no[8]; static u32 no_n; char t[36]; u32 l, j;
		  for (j = 0; j < 8 && !(no[j].task == v[i].task && ci_eq(no[j].name, v[i].name)); j++) ;
		  if (j < 8) continue;
		  if (mac_disk(v[i].task, v[i].name)) { no[no_n & 7].task = v[i].task; cpy(no[no_n++ & 7].name, v[i].name); continue; }
		  cpy(t, v[i].name); cpy(t + len(t), ":");
		  if (!(l = dos(-84, (u32)t, -2, 0))) continue;
		  mem0(&drives[k], sizeof drives[k]); drives[k].root = l; drives[k].task = v[i].task; drives[k].ram = ram_disk(v[i].task); cpy(drives[k].name, v[i].name); to_mac(v[i].name, drives[k].vn, 27); seen[k] = 1;
		  mlog("drives: %s: drive %d\n", v[i].name, DRIVE + VOLS + k);
		  drives[k].state = D_NEW; }
	}
	for (k = 0; k < MAXD; k++) if (!seen[k]) { if (drives[k].state == D_ON) { drives[k].state = D_GONE; mlog("drives: %s is gone\n", drives[k].name); } else if (drives[k].state == D_NEW) drives[k].state = D_OFF; }
	for (k = 0; k < MAXD; k++) if (drives[k].state == D_OFF) {
		for (i = 0; i < FORKS; i++) if (forks[i].refs && forks[i].drv == k) { forks[i].refs = 1; fork_close(&forks[i]); }
		for (i = 0; i < LISTS; i++) if (lists[i].drv == k) list_drop(&lists[i]);
		unlock(drives[k].root); drives[k].root = 0; drives[k].state = D_NONE;
	}
}
static const char *drives_open(const struct args *a)
{
	(void)a;
	on = 0; if (setting(SET_DRIVES)) return 0;
	if (!(pool = pnew())) return "There is not enough free memory.";
	next_id = 15; tables(); scan(); on = 1;
	return 0;
}
static void drives_tick(u32 n)
{
	struct note *t; u32 i;
	if (!on || n % 60) return;
	for (i = 0; i < FORKS; i++) if (forks[i].refs) header(&forks[i]);      /* a second fork's length: right in the file within a second, whatever happens to the Amiga */
	for (t = notes_; t; t = t->next) if (t->dirty && !fork_of(t->drv, t->dir, t->name, 2)) { settle(t); break; }
	if (n % 120 == 0) scan();
}
static void drives_close(void)
{
	u32 i; struct note *n;
	if (!pool) return;
	for (i = 0; i < FORKS; i++) if (forks[i].refs) { mlog("drives: %s was open: closed, %d bytes\n", forks[i].name, forks[i].eof); fork_close(&forks[i]); }
	for (n = notes_; n; n = n->next) settle(n);
	for (i = 0; i < LISTS; i++) list_drop(&lists[i]);
	for (i = 0; i < MAXD; i++) { unlock(drives[i].root); drives[i].root = 0; drives[i].state = D_NONE; }
	pdrop(pool); pool = 0; notes_ = 0; for (i = 0; i < 256; i++) nodes[i] = 0; on = 0;
}
const struct part drives_part = { drives_open, 0, drives_tick, drives_close };

/* ---- the Mac's side: from the gate at ToExtFS and from saves.c, shell.c; in the Mac task ----
 * Offsets: Inside Macintosh: Files, "Volume Control Blocks", "File Control Blocks", the parameter blocks of each call; working directories: ROM $10474 to $10632
 * (WDCBsPtr $372: a word with the length, then 16 bytes each: volume, directory, 4 of HFS's own, ioWDProcID; the first is the default one; number: the place less $7FFF). */
extern u32 mp_extfs[], mp_oldfs; u32 mp_oldfs;
static u32 hooked, blocks, reqst;
static const u16 t_NewPtrSysClear[] = { 0xA71E, 0x4E75 }, t_AddDrive[] = { 0xA04E, 0x4E75 }, t_MountVol[] = { 0xA00F, 0x4E75 };
#define ask(o) (q.op = (o), host_call(serve, 0))
int drives_ours(u32 vcb) { return vcb && MW(vcb + 76) == FSID; }
static int ours(u32 vcb) { return vcb && MW(vcb + 76) == FSID; }
static u32 drive_of(u32 vcb) { return ML(vcb + 72) >> 16 ? MW(vcb + 72) - DRIVE - VOLS : ~0u; }
static u32 wd_at(u32 n) { u32 t = ML(0x372); n = (n & 0xFFFF) - 0x8001; return n - 2 < MW(t) - 2u && !((n - 2) & 15) && ML(t + n) ? t + n : 0; }
#define IS_WD(n) ((u16)(n) >= 0x8000 && (s16)(n) <= -4096)
static u32 vcb_by(s16 n) { u32 v, i; for (v = ML(0x358), i = 0; v && i < 99; v = ML(v), i++) if (n > 0 ? MW(v + 72) == n : (s16)MW(v + 78) == n) return v; return 0; }
static u32 vcb_named(u32 p, u32 n)
{
	u32 v, i, k; u8 a[32], b[32];
	if (n > 27) return 0;
	a[0] = n; for (k = 0; k < n; k++) a[1 + k] = MB(p + 1 + k);
	for (v = ML(0x358), i = 0; v && i < 99; v = ML(v), i++) { for (k = 0; k < 28; k++) b[k] = MB(v + 44 + k); if (mac_eq(a, b)) return v; }
	return 0;
}
/* volume and directory of a call; the path left goes to q.mac */
static u32 place(u32 pb, int with_dir)
{
	u32 p = ML(pb + 18), n = p ? MB(p) : 0, i, v = 0, w = 0, at = 0; s16 ref = MW(pb + 22);
	for (i = 1; i <= n && MB(p + i) != ':'; i++) ;
	q.dir = 2;
	if (n && i > 1 && i <= n) { v = vcb_named(p, i - 1); at = i; with_dir = 0; }      /* "Volume:" and on */
	else {
		if (!ref) { w = ML(0x372) + 2; if (!ML(w)) w = 0; if (!w) v = ML(0x352); }
		else if (IS_WD(ref)) w = wd_at(ref); else v = vcb_by(ref);
		if (w) { v = ML(w); q.dir = ML(w + 4); }
		if (with_dir && ML(pb + 48)) q.dir = ML(pb + 48);
	}
	q.mac[0] = n - at; for (i = 0; i < n - at; i++) q.mac[1 + i] = MB(p + at + 1 + i);
	return v;
}
static u32 fcb_of(u32 ref) { u32 t = ML(0x34E), s = MW(0x3F6); ref &= 0xFFFF; return s && ref >= 2 && ref < MW(t) && (ref - 2) % s == 0 && ML(t + ref) ? t + ref : 0; }
static void lengths(u32 fork, u32 eof, u32 mark)         /* in all access paths of a fork */
{
	u32 t = ML(0x34E), s = MW(0x3F6), i, f;
	for (i = 2; i + s <= MW(t); i += s) { f = t + i; if (!ML(f) || !ours(ML(f + 20)) || ML(f + 38) != fork) continue; ML(f + 8) = eof; ML(f + 12) = (eof + 511) & ~511; if (mark && ML(f + 16) > eof) ML(f + 16) = eof; }
}
static void put_name(u32 pb, const u8 *m) { u32 p = ML(pb + 18), i; if (p) for (i = 0; i <= m[0]; i++) MB(p + i) = m[i]; }
static s32 volume(u32 v)                                 /* a volume control block as the Amiga's volume stands now */
{
	u32 bytes, k, n, f; s32 e;
	q.drv = drive_of(v); if ((e = ask(H_VOLUME))) return e;
	/* 65,535 blocks at most, and no more than 2 GB in all: older programs multiply in a signed long */
	for (bytes = 512; bytes < q.size; bytes *= 2) ;
	k = bytes / q.size; if (!k) k = 1;
	n = q.total / k; f = (q.total - q.used) / k;
	while (n > 65535) { n /= 2; f /= 2; bytes *= 2; }
	if (n > 0x7FFFFFFFu / bytes) n = 0x7FFFFFFFu / bytes;
	if (f > n) f = n;
	MW(v + 26) = n; ML(v + 28) = bytes; ML(v + 32) = bytes; MW(v + 42) = f; MW(v + 18) = (MW(v + 18) & ~0x80) | (q.state ? 0x80 : 0); drives[q.drv].locked = q.state;
	if (ML(v + 172) != q.val || q.date > ML(v + 14)) { ML(v + 172) = q.val; ML(v + 14) = ML(0x20C) > q.date ? ML(0x20C) : q.date; }
	MW(v + 20) = q.count;
	return 0;
}
static s32 mount(u32 pb)
{
	u32 d = MW(pb + 22) - DRIVE - VOLS, v, i, ref; s32 e;
	if (d >= MAXD || !blocks || !drives[d].root) return -56;
	if (drives[d].vcb) return -55;                          /* volOnLinErr */
	v = blocks + d * 256;
	for (i = 0; i < 256; i += 4) ML(v + i) = 0;
	for (ref = 0xFFFF; vcb_by(ref); ref--) ;
	MW(v + 8) = 0x4244; MW(v + 72) = DRIVE + VOLS + d; MW(v + 74) = disk_ref; MW(v + 76) = FSID; MW(v + 78) = ref;
	ML(v + 38) = 16; for (i = 0; i < 28; i++) MB(v + 44 + i) = drives[d].vn[i];
	if ((e = volume(v))) return e;
	ML(v + 10) = q.date; ML(v + 114) = q.count;
	if (ML(0x35C)) ML(ML(0x35C)) = v; else ML(0x358) = v;
	ML(0x35C) = v; drives[d].vcb = v; drives[d].state = D_ON; MW(pb + 22) = ref;
	return 0;
}
static s32 unmount(u32 v)
{
	u32 t = ML(0x34E), s = MW(0x3F6), i, p, d = drive_of(v);
	for (i = 2; i + s <= MW(t); i += s) if (ML(t + i) && ML(t + i + 20) == v) return -47;
	for (p = 0x358; ML(p) && ML(p) != v; p = ML(p)) ;
	if (!ML(p)) return -35;
	ML(p) = ML(v); if (ML(0x35C) == v) ML(0x35C) = p == 0x358 ? 0 : p;
	t = ML(0x372);
	for (i = 18; i < MW(t); i += 16) if (ML(t + i) == v) ML(t + i) = 0;
	if (ML(0x352) == v || ML(t + 2) == v) { u32 b = ML(0x358); ML(0x352) = b; MW(0x384) = b ? MW(b + 78) : 0; ML(t + 2) = b; ML(t + 6) = 2; ML(t + 10) = 0; }
	if (d < MAXD) drives[d].vcb = 0;
	return 0;
}
static s32 info(u32 pb, int cat)                         /* Inside Macintosh: Files, "PBGetCatInfo", "PBHGetFInfo" */
{
	u32 i, ix; s32 e;
	ix = (s32)(s16)MW(pb + 28); q.wr = !cat; q.val = ix;
	if ((s32)ix > 0) q.mac[0] = 0;                          /* the name is an answer then; a full path has given the volume */
	if ((s32)ix < 0 && !cat) q.val = 0;
	if ((e = ask(H_INFO))) return e;
	if (ix || !cat) { if (ix) put_name(pb, q.e.mac); }
	else if (!q.name[0] && ML(pb + 18) && !MB(ML(pb + 18))) put_name(pb, q.e.mac);
	MW(pb + 24) = 0; MB(pb + 26) = 0;
	for (i = 0; i < 16; i += 4) ML(pb + 32 + i) = L(q.e.finfo + i);
	ML(pb + 48) = q.id; ML(pb + 72) = q.e.date; ML(pb + 76) = q.e.date;
	if (q.e.dir) { MB(pb + 30) = 0x10; MB(pb + 31) = 0; MW(pb + 52) = q.count; for (i = 54; i < 72; i += 2) MW(pb + i) = 0; }
	else {
		MB(pb + 30) = q.state; MB(pb + 31) = 0; MW(pb + 52) = 0; ML(pb + 54) = q.e.size; ML(pb + 58) = (q.e.size + 511) & ~511;
		MW(pb + 62) = 0; ML(pb + 64) = q.e.rsize; ML(pb + 68) = (q.e.rsize + 511) & ~511;
	}
	if (cat) { ML(pb + 80) = 0; for (i = 0; i < 16; i += 4) ML(pb + 84 + i) = L(q.e.finfo + 16 + i); ML(pb + 100) = q.parent; ML(pb + 104) = 0; }
	return 0;
}
static s32 open(u32 pb, int rsrc)                        /* ROM $10906 on: permission, an access path that writes already, the control block */
{
	u32 t = ML(0x34E), s = MW(0x3F6), i, f = 0, g, perm = MB(pb + 27) & 7, wr, shared = perm == 4, id; s32 e;
	MW(pb + 24) = 0;
	for (i = 2; i + s <= MW(t) && !f; i += s) if (!ML(t + i)) f = t + i;
	if (!f) return -42;                                     /* tmfoErr: the System makes more room and asks again */
	q.rsrc = rsrc; q.wr = wr = perm != 1;
	e = ask(H_OPEN);
	if (e == -54 && !perm) { place(pb, (MW(pb + 6) & 0x200) != 0 || (MW(pb + 6) & 0xFF) == 0x60); q.wr = wr = 0; e = ask(H_OPEN); }
	if (e) return e;
	for (i = 2; i + s <= MW(t) && wr; i += s) {
		g = t + i; if (!ML(g) || !ours(ML(g + 20)) || ML(g + 38) != q.fork || !(MB(g + 4) & 1) || (shared && MB(g + 4) & 0x10)) continue;
		ask(H_CLOSE); MW(pb + 24) = i; return -49;           /* opWrErr, with the path that is open */
	}
	for (i = 0; i < s; i += 2) MW(f + i) = 0;
	id = q.id; ML(f) = id; MB(f + 4) = wr | rsrc << 1 | (shared && wr ? 0x10 : 0); ML(f + 8) = q.count; ML(f + 12) = (q.count + 511) & ~511; ML(f + 20) = drives[q.drv].vcb;
	ML(f + 30) = 512; ML(f + 38) = q.fork; ML(f + 50) = L(q.e.finfo); ML(f + 58) = q.parent; for (i = 0; i <= q.mac[0] && i < 32; i++) MB(f + 62 + i) = q.mac[i];
	MW(pb + 24) = f - t;
	return 0;
}
static s32 position(u32 pb, u32 f, u32 *pos)             /* ROM $117F2: a place before the start is posErr; *pos may lie behind the end */
{
	s32 m = MW(pb + 44) & 3, o = ML(pb + 46), p = !m ? (s32)ML(f + 16) : m == 1 ? o : m == 2 ? (s32)ML(f + 8) + o : (s32)ML(f + 16) + o;
	if (p < 0) return -40;
	*pos = p; return 0;
}
static s32 transfer(u32 pb, u32 f, int wr)
{
	u32 pos, n = ML(pb + 36), start, i; s32 e; u16 mode = MW(pb + 44);
	ML(pb + 40) = 0;
	if ((s32)n < 0) return -50;
	if (wr && !(MB(f + 4) & 1)) return -61;                 /* wrPermErr */
	if ((e = position(pb, f, &pos))) return e;
	start = pos; q.pos = pos; q.len = n; q.buf = ha(ML(pb + 32)); q.count = 0; q.val = ML(f + 8);
	if (wr) { e = ask(H_WRITE); lengths(q.fork, q.val, 0); MB(f + 4) |= 0x80; ML(drives[q.drv].vcb + 14) = ML(0x20C); }
	else {
		if (pos > ML(f + 8)) { ask(H_EOF); if (pos > q.val) { ML(f + 16) = q.val; ML(pb + 46) = q.val; return -39; } }
		e = n ? ask(H_READ) : 0;
		if (q.val != ML(f + 8)) lengths(q.fork, q.val, 0);
		if (mode & 0x80) for (i = 0; i < q.count; i++) if (B(q.buf + i) == mode >> 8) { q.count = i + 1; e = 0; break; }      /* up to a character */
	}
	ML(pb + 40) = q.count; ML(f + 16) = start + q.count; ML(pb + 46) = start + q.count;
	return e;
}
static s32 file_call(u32 pb, u32 op, u32 f)
{
	u32 p; s32 e;
	q.drv = drive_of(ML(f + 20)); q.fork = ML(f + 38);
	switch (op) {
	case 0x01: e = ask(H_CLOSE); for (p = 0; p < MW(0x3F6); p += 2) MW(f + p) = 0; ML(0x3EE) = reqst; return e;
	case 0x02: return transfer(pb, f, 0);
	case 0x03: return transfer(pb, f, 1);
	case 0x10: if (!(MB(f + 4) & 1)) return -61;
		{ u32 v = ML(f + 20); if ((e = volume(v))) return e; if (ML(pb + 36) / ML(v + 28) >= MW(v + 42)) { ML(pb + 40) = 0; return -34; } ML(pb + 40) = ML(pb + 36); return 0; }
	case 0x11: e = ask(H_EOF); if (!e) { lengths(q.fork, q.val, 0); ML(pb + 28) = q.val; } return e;
	case 0x12: if (!(MB(f + 4) & 1)) return -61; q.val = ML(pb + 28); if ((s32)q.val < 0) return -50; e = ask(H_SETEOF); if (!e) { lengths(q.fork, q.val, 1); MB(f + 4) |= 0x80; } return e;
	case 0x18: ML(pb + 36) = ML(pb + 40) = 0; MW(pb + 44) = 0; ML(pb + 46) = ML(f + 16); return 0;
	case 0x44: if ((e = position(pb, f, &p))) return e; if (p > ML(f + 8)) { ask(H_EOF); lengths(q.fork, q.val, 0); } if (p > ML(f + 8)) { p = ML(f + 8); e = -39; } ML(f + 16) = p; ML(pb + 46) = p; return e;
	case 0x45: MB(f + 4) &= 0x7F; return ask(H_FLUSH);
	}
	return -50;
}
static s32 fill_volume(u32 pb, u32 v)                    /* GetVolInfo: the ROM has done it or not ($10110, $10100), by the way the volume was named */
{
	u32 i, h = MW(pb + 6) & 0x200; s32 e = volume(v);
	if (e) return e;
	put_name(pb, drives[drive_of(v)].vn);
	for (i = 0; i <= 32; i += 2) MW(pb + 30 + i) = MW(v + 10 + i);
	if ((s16)MW(pb + 28) >= 0 && !IS_WD(MW(pb + 22))) MW(pb + 22) = MW(v + 78);
	if (!h) return 0;
	MW(pb + 22) = MW(v + 78);
	MW(pb + 64) = MW(v + 8); MW(pb + 66) = MW(v + 72); MW(pb + 68) = MW(v + 74); MW(pb + 70) = MW(v + 76); ML(pb + 72) = 0; MW(pb + 76) = 0; ML(pb + 78) = 0;
	ML(pb + 82) = q.count; ML(pb + 86) = 0; for (i = 0; i < 32; i += 4) ML(pb + 90 + i) = 0;
	return 0;
}
static s32 volume_call(u32 pb, u32 op, u32 v)
{
	u32 i, t, w = 0, h = MW(pb + 6) & 0x200; s32 e;
	switch (op) {
	case 0x07: return fill_volume(pb, v);
	case 0x0E: q.fork = ~0; ask(H_FLUSH); return unmount(v);
	case 0x13: q.fork = ~0; e = ask(H_FLUSH); MW(v + 6) = 0; return e;
	case 0x17: case 0x35: q.fork = ~0; return ask(H_FLUSH);
	case 0x14: return 0;
	case 0x15:                                              /* SetVol: the default directory */
		if (!h) MW(0x384) = MW(pb + 22) && IS_WD(MW(pb + 22)) ? MW(pb + 22) : MW(v + 78); else MW(0x384) = MW(v + 78);
		if (q.mac[0] || h) { if ((e = ask(H_WALK))) return e; if (!q.e.dir) return -120; q.dir = q.id; }
		ML(0x352) = v; t = ML(0x372); ML(t + 2) = v; ML(t + 6) = q.dir; ML(t + 10) = 0; return 0;
	case 0x100 + 0x01:                                      /* OpenWD: ROM $10498 */
		if ((e = ask(H_WALK))) return e;
		if (!q.e.dir) return -120;
		if (q.id == 2) { MW(pb + 22) = MW(v + 78); return 0; }
		for (t = ML(0x372), i = 18; i < MW(t); i += 16) {
			if (!ML(t + i)) { if (!w) w = i; continue; }
			if (ML(t + i) == v && ML(t + i + 4) == q.id && ML(t + i + 12) == ML(pb + 28)) { MW(pb + 22) = i + 0x8001; return 0; }
		}
		if (!w) return -121;                                 /* tmwdoErr */
		ML(t + w) = v; ML(t + w + 4) = q.id; ML(t + w + 8) = 0; ML(t + w + 12) = ML(pb + 28); MW(pb + 22) = w + 0x8001; return 0;
	case 0x100 + 0x30: {                                    /* GetVolParms: version 2, 20 bytes */
		u32 b[5] = { 2u << 16, 0, 0, 0, 0 }, n = ML(pb + 36), a = 1u << 12 | 1u << 16 | 1u << 17 | 1u << 19 | 1u << 20 | 1u << 25 | 1u << 28 | 1u << 29, to = ML(pb + 32);
		b[0] |= a >> 16; b[1] = a << 16; if (n > 20) n = 20; for (i = 0; i < n; i++) MB(to + i) = ((u8 *)b)[i]; ML(pb + 40) = n; return 0; }
	}
	return -50;
}
/* every call on an open file or by a name; op: the trap's number, or $100 and the selector of _HFSDispatch */
static int external(u32 pb, u32 sel, s32 *out)
{
	u32 trap = MW(pb + 6), op = (trap & 0xFF) == 0x60 ? 0x100 + (sel & 0xFF) : trap & 0xFF, v = 0, f, i; s32 e; int h = (trap & 0x200) != 0 || op >= 0x100;
	reqst = ML(0x3EE);
	switch (op) {
	case 0x0F: i = MW(pb + 22) - DRIVE - VOLS; if (i >= MAXD || drives[i].state == D_NONE) return 0; *out = mount(pb); return 1;
	case 0x01: case 0x02: case 0x03: case 0x10: case 0x11: case 0x12: case 0x18: case 0x44: case 0x45: case 0x110: case 0x111:
		if (!(f = fcb_of(MW(pb + 24))) || !ours(ML(f + 20))) return 0;
		*out = file_call(pb, op, f); return 1;
	case 0x102:                                             /* CloseWD */
		if (!(f = wd_at(MW(pb + 22))) || !ours(ML(f))) return 0;
		ML(f) = 0; *out = 0; return 1;
	case 0x107: case 0x108: if (!ours(reqst)) return 0; *out = 0; return 1;      /* GetWDInfo, GetFCBInfo: the ROM has filled them in ($10522, $11D06) */
	case 0x07: case 0x14: if (!ours(reqst) && (s16)MW(pb + 28) > 0) return 0; if ((s16)MW(pb + 28) > 0) v = reqst; break;
	}
	/* the desktop database (More Macintosh Toolbox, "Desktop Manager"): an empty one, open under the volume's number. A volume that says it has none gets a file "Desktop" from the System */
	if (op >= 0x120 && op < 0x130) {
		if (op == 0x120 || op == 0x12E) { v = place(pb, 0); if (!ours(v)) return 0; ML(0x3EE) = v; MW(pb + 24) = MW(v + 78); *out = 0; return 1; }
		if (!ours(vcb_by(MW(pb + 24)))) return 0;
		*out = op == 0x121 || op == 0x12B ? 0 : op == 0x123 || op == 0x124 || op == 0x127 || op == 0x12A ? -5012 : -44; return 1;      /* CloseDown, Flush; GetIcon, GetIconInfo, GetAPPL, GetComment: afpItemNotFound */
	}
	if (!v) v = place(pb, h);
	if (!ours(v)) { if (!ours(reqst)) return 0; v = reqst; }
	q.drv = drive_of(v); ML(0x3EE) = v; e = -50;
	if (q.drv >= MAXD) { *out = -53; return 1; }
	switch (op) {
	case 0x00: case 0x11A: e = open(pb, 0); break;
	case 0x0A: e = open(pb, 1); break;
	case 0x08: q.wr = 0; e = ask(H_CREATE); break;
	case 0x106: q.wr = 1; e = ask(H_CREATE); if (!e) ML(pb + 48) = q.id; break;
	case 0x09: e = ask(H_DELETE); break;
	case 0x0B: f = ML(pb + 28); for (i = 0; i <= MB(f); i++) q.to[i] = MB(f + i); q.wr = 0; e = ask(H_RENAME); break;
	case 0x105: f = ML(pb + 28); q.to[0] = 0; if (f) for (i = 0; i <= MB(f); i++) q.to[i] = MB(f + i); q.wr = 1; q.val = ML(pb + 36) ? ML(pb + 36) : 2; e = ask(H_RENAME); break;
	case 0x0C: e = info(pb, 0); break;
	case 0x109: e = info(pb, 1); break;
	case 0x0D: case 0x10A: for (i = 0; i < 16; i++) { q.e.finfo[i] = MB(pb + 32 + i); q.e.finfo[16 + i] = MB(pb + 84 + i); } q.rsrc = op != 0x0D; q.date = ML(pb + 76); e = ask(H_SET); break;
	case 0x41: q.val = 1; e = ask(H_PROTECT); break;
	case 0x42: q.val = 0; e = ask(H_PROTECT); break;
	case 0x43: e = 0; break;
	case 0x10B: e = -46; break;                              /* SetVInfo: the volume keeps its name (bNoVNEdit) */
	case 0x11B:                                             /* MakeFSSpec: volume, directory, name */
		e = ask(H_WALK); f = ML(pb + 28);
		if (f && (!e || e == -43)) { const u8 *m = q.mac; MW(f) = MW(v + 78); ML(f + 2) = q.parent; for (i = 0; i <= m[0]; i++) MB(f + 6 + i) = m[i]; }
		break;
	default: e = volume_call(pb, op, v);
	}
	*out = e;
	return 1;
}
#ifdef DRIVELOG
static void trace(u32 pb, u32 sel, s32 e)
{
	char n[40]; u32 p = ML(pb + 18), i, k = p && !(p >> 30) ? MB(p) : 0; for (i = 0; i < k && i < 39; i++) n[i] = MB(p + 1 + i); n[i] = 0;
	mlog("fs %x.%x v %x r %d ix %d d %d \"%s\" : %d\n", MW(pb + 6), sel & 0xFF, MW(pb + 22), MW(pb + 24), (s16)MW(pb + 28), ML(pb + 48), n, e);
}
#endif
u32 drives_path(u32 vcb, u32 dir, char *to, u32 max)      /* the drawers down to a directory of one of these volumes, "a/b" */
{
	u32 n; to[0] = 0; if (drive_of(vcb) >= MAXD || !path_of(drive_of(vcb), dir, to, max)) { to[0] = 0; return 0; }
	n = len(to); if (n) to[n - 1] = 0;
	return 1;
}
/* a name typed into AmigaOS' requester that a Mac program can only be told cut: the file that it makes by the cut one gets the whole */
void drives_want(const char *s) { cpy(wanted, s); to_mac(s, wanted_mac, 31); }
void drives_gate(struct gate *g)
{
	s32 e = 0; u32 sel = g->r[0], pb = g->r[8];
	if (external(pb, sel, &e)) {
		g->r[0] = e;
#ifdef DRIVELOG
		trace(pb, sel, e);
#endif
	} else if ((s32)mp_oldfs > 0) { g->pc = mp_oldfs; }     /* another file system's, by its own routine */
}
/* the drives into the Mac's queue and mounted; called where a program asks for something, not from inside the File Manager */
void drives_idle(void)
{
	u32 i, e, p;
	if (!on) return;
	if (!hooked) {
		mac_trap(t_NewPtrSysClear, 0, MAXD * 256 + 128); if (!(blocks = trap_a0)) { on = 0; return; }
		mp_oldfs = ML(0x3F2); ML(0x3F2) = (u32)mp_extfs; hooked = 1;
		mlog("drives: ToExtFS was %x\n", mp_oldfs);
	}
	p = blocks + MAXD * 256;
	for (i = 0; i < MAXD; i++) {
		if (drives[i].state == D_NEW) {
			u32 qe;
			for (qe = ML(0x30A); qe && MW(qe + 6) != DRIVE + VOLS + i; qe = ML(qe)) ;
			if (!qe) {
				mac_trap(t_NewPtrSysClear, 0, 32); if (!(qe = trap_a0)) return;
				ML(qe) = 0x00080000; qe += 4; MW(qe + 4) = 1; MW(qe + 10) = FSID; MW(qe + 12) = 0xFFFF; MW(qe + 14) = 0;      /* as disk.c install */
				mac_trap(t_AddDrive, qe, (DRIVE + VOLS + i) << 16 | (disk_ref & 0xFFFF)); MW(qe + 10) = FSID;
			}
			for (e = 0; e < 128; e += 4) ML(p + e) = 0;
			MW(p + 22) = DRIVE + VOLS + i; e = mac_trap(t_MountVol, p, 0) & 0xFFFF;
			mlog("drives: drive %d mounted: %d\n", DRIVE + VOLS + i, (s16)e);
			if (e) drives[i].state = D_ON;                       /* not again and again */
		} else if (drives[i].state == D_GONE) { if (!drives[i].vcb || !unmount(drives[i].vcb)) drives[i].state = D_OFF; }
	}
}
