/* Icons of Mac programs and their documents: the file "name.info" that a Mac volume does not hold is made here from
 * the Mac's own resources when it is opened (vfs.c vfs_open), a project icon whose default tool is C:OpenMacProgram. Nothing of it
 * is written to the volume, and an icon file that is there comes first (vfs.c lookup_ent, vfs_list).
 *
 * Which objects: files with type and creator and drawers, not invisible (icon_wanted; vfs.c list_icons); a listing names their icons without reading a
 * resource, since the icon files have one length. Which picture, the first that is there:
 *   1. the file's own icon family -16455, where the Finder flag hasCustomIcon is set;
 *   2. for a program, and a file whose flag hasBundle is set, the family its own bundle gives its type;
 *   3. for a document the family that its program's bundle gives its type; the program is the application of its creator with the
 *      most recent creation date on the volume, as the Mac's desktop database has it;
 *   4. a sheet of paper or a plain program sign of this port's.
 * A drawer: the family -16455 in the file "Icon\\r" in it, where the folder's flag hasCustomIcon is set (as the folders of a Mac OS CD have it); else
 * the icon file that the system gives a drawer without one (handler.c sys_drawer), else a plain sign.
 * Sources: Inside Macintosh: Macintosh Toolbox Essentials, chapter 7 ("File Information Record", "Finder Interface Reference": Finder flags,
 * ICN#, icl4, icl8, FREF, BNDL; "Creating Customized Icons": -16455); More Macintosh Toolbox, "Resource File Format" and chapter 9 (desktop
 * database: PBDTGetAPPL); Files, "Catalog File Data Records"; Technical Notes TB06 (a creator not known: the default document icon) and
 * TN1150 (HFS+ catalog, B-tree nodes). */
#include <stdlib.h>
#include <string.h>
#include "macfs.h"

#define FLAG_CUSTOM  0x0400          /* fdFlags: hasCustomIcon, bit 10; hasBundle, bit 13; isInvisible, bit 14 */
#define FLAG_BUNDLE  0x2000
#define FLAG_HIDDEN  0x4000
#define CUSTOM_ID    (-16455)
#define T4(a, b, c, d) ((u32)(a) << 24 | (u32)(b) << 16 | (u32)(c) << 8 | (u32)(d))
#define APPL         T4('A', 'P', 'P', 'L')
#define NONE         0x3F3F3F3Fu         /* '????' */

/* A picture: the black and white icon and its mask as ICN# has them, and the pixels in colours. depth: 1 = px is not used */
struct family { u8 bits[256], px[1024]; u8 depth; };
#define MASK 128                         /* the mask's place in bits */

struct app { u32 creator, dir, id, date; char key[32]; };      /* date: the Mac's creation date */
/* The picture as it stands in an icon file: the two planes, and the FORM ICON of len bytes */
struct drawn { u8 planes[256]; u32 len; u8 form[1840]; };
struct kept { u32 creator, ftype, age; struct drawn d; };      /* what a program gives a type of its documents */
#define NKEPT 24
struct icons {
	struct app *apps;                    /* one for each creator */
	u32 napps, room, age;
	int scanned;
	struct kept *kept[NKEPT];
};

static u32 be32(const u8 *p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }
static u32 be16(const u8 *p) { return (u32)p[0] << 8 | p[1]; }
static s32 sw(const u8 *p) { return (short)be16(p); }
static void put32(u8 *p, u32 v) { p[0] = (u8)(v >> 24); p[1] = (u8)(v >> 16); p[2] = (u8)(v >> 8); p[3] = (u8)v; }
static void put16(u8 *p, u32 v) { p[0] = (u8)(v >> 8); p[1] = (u8)v; }

/* Whether a file or drawer of the volume gets an icon file; a name of more than 102 characters has no room for ".info" */
int icon_wanted(const struct vol *v, const struct ent *e)
{
	int n;
	if (!v->ops->catalog || (v->opts & O_NOICONS) || e->fork || (e->fflags & FLAG_HIDDEN)) return 0;
	if (!e->isdir && (!e->ftype || !e->fcreator || e->ftype == NONE || e->fcreator == NONE)) return 0;
	n = (int)strlen(e->name);
	return n <= 102 && (n < 5 || !ci_eq(e->name + n - 5, INFO));
}

/* The entry of a file or drawer becomes that of its icon file: the same object of the volume, fork FORK_ICON. 0 or E_WAIT */
int icon_ent(struct ent *e)
{
	e->size = ICON_SIZE;
	if (e->isdir && !(e->fflags & FLAG_CUSTOM)) {
		const u8 *b;
		u32 len;
		int err = sys_drawer(0, &b, &len);
		if (err) return err;
		if (len) e->size = len;
	}
	strcat(e->name, INFO);
	e->fork = FORK_ICON; e->isdir = 0;
	e->rsize = 0;
	e->prot = 0; e->ftype = e->fcreator = 0; e->hasmeta = 0;
	e->comment[0] = 0;
	return 0;
}

/* ---- the directory listed last ---- */

/* What a listing read of each file and drawer whose icon file it showed: Workbench opens those next, in the listing's order, and they are found here
 * without a search of the catalog. Records of even length, one behind the other: struct rec, the name, the name as the volume has it where it differs, and
 * the name shown where it is not the object's own, because icon.library cannot open so long a one (vfs.c list_icons): both the
 * object and its icon file are found by that. A change on the volume and the last lock given back on the directory (vfs_left) drop it. */
struct rec { u16 len; u8 nl, kl, sl, isdir; u16 hash, fflags; u32 id, p1, rsize, mtime, ftype, fcreator; };
struct seen { u32 dir, shorts, len, room, next; u8 *b; };      /* next: behind the record found last */
#define SEEN_STEP 8192

void seen_drop(struct vol *v)
{
	if (v->seen) { free(v->seen->b); free(v->seen); v->seen = 0; }
}

/* 0: what is kept is of this directory */
int seen_dir(struct vol *v, u32 dir) { return v->seen->dir == dir ? 0 : E_NODIR; }

int seen_new(struct vol *v, u32 dir)
{
	seen_drop(v);
	if (!(v->seen = calloc(1, sizeof *v->seen))) return E_NOMEM;
	v->seen->dir = dir;
	return 0;
}

static u16 name_hash(const char *s, u32 n)
{
	u32 h = 0;
	while (n--) h = h * 31 + (u32)ci_upper(*s++);
	return (u16)(h ^ h >> 16);
}

/* shown: 0 = the object's own name. Without memory the listing fails for one with a name of its own alone: any other is found in the catalog */
int seen_add(struct vol *v, const struct ent *e, const char *shown)
{
	struct seen *s = v->seen;
	const char *found = shown ? shown : e->name;
	u32 nl = (u32)strlen(e->name), kl = strcmp(e->key, e->name) ? (u32)strlen(e->key) : 0, sl = shown ? (u32)strlen(shown) : 0;
	u32 len = (sizeof(struct rec) + nl + kl + sl + 1) & ~1u;
	struct rec *q;
	char *p;
	if (s->len + len > s->room) {
		u8 *b = realloc(s->b, s->room + SEEN_STEP);
		if (!b) return shown ? E_NOMEM : 0;
		s->b = b; s->room += SEEN_STEP;
	}
	q = (struct rec *)(s->b + s->len);
	q->len = (u16)len; q->nl = (u8)nl; q->kl = (u8)kl; q->sl = (u8)sl; q->isdir = e->isdir;
	q->hash = name_hash(found, sl ? sl : nl);
	q->fflags = e->fflags; q->id = e->id; q->p1 = e->p1; q->rsize = e->rsize; q->mtime = e->mtime; q->ftype = e->ftype; q->fcreator = e->fcreator;
	p = (char *)(q + 1);
	memcpy(p, e->name, nl); memcpy(p + nl, e->key, kl);
	if (sl) { memcpy(p + nl + kl, shown, sl); s->shorts++; }
	s->len += len;
	return 0;
}

/* The record that a listing showed under the first n characters of name */
static struct rec *seen_at(struct seen *s, const char *name, u32 n)
{
	u16 h = name_hash(name, n);
	u32 at = s->next, left;
	for (left = s->len; left; ) {
		struct rec *q;
		if (at >= s->len) at = 0;
		q = (struct rec *)(s->b + at);
		at += q->len; left = left > q->len ? left - q->len : 0;
		if (q->hash == h && (q->sl ? q->sl : q->nl) == n) {
			const char *p = (const char *)(q + 1) + (q->sl ? q->nl + q->kl : 0);
			u32 i;
			for (i = 0; i < n && ci_upper(p[i]) == ci_upper(name[i]); i++) ;
			if (i == n) { s->next = at; return q; }
		}
	}
	return 0;
}

/* The icon file "name.info" as a listing of the directory showed it. E_NODIR: another directory was listed last */
int seen_icon(struct vol *v, u32 dir, const char *name, struct ent *e)
{
	struct seen *s = v->seen;
	struct rec *q;
	const char *p;
	u32 n = (u32)strlen(name);
	if (!s || s->dir != dir) return E_NODIR;
	if (n < 6 || !ci_eq(name + n - 5, INFO) || !(q = seen_at(s, name, n - 5))) return E_NOTFOUND;
	p = (const char *)(q + 1);
	memset(e, 0, sizeof *e);
	e->id = q->id; e->p1 = q->p1; e->rsize = q->rsize; e->mtime = q->mtime; e->ftype = q->ftype; e->fcreator = q->fcreator; e->fflags = q->fflags;
	e->isdir = q->isdir;
	memcpy(e->name, p, q->nl);
	if (q->kl) memcpy(e->key, p + q->nl, q->kl); else if (q->nl < sizeof e->key) memcpy(e->key, p, q->nl);
	v->base = *e;
	if (q->sl) { memcpy(e->name, p + q->nl + q->kl, q->sl); e->name[q->sl] = 0; }
	return icon_ent(e);
}

/* The object's own name for one that a listing showed in its place. real = 0: only whether there is one */
int seen_real(struct vol *v, u32 dir, const char *name, char *real)
{
	struct seen *s = v->seen;
	struct rec *q;
	if (!s || s->dir != dir) return E_NODIR;
	if (!s->shorts || !(q = seen_at(s, name, (u32)strlen(name))) || !q->sl) return E_NOTFOUND;
	if (real) { memcpy(real, q + 1, q->nl); real[q->nl] = 0; }
	return 0;
}

/* ---- resources ---- */

/* The resource fork of a file. map: the resource map; types: offset of the type list in it; packed: the resource found last is compressed */
struct rfork { struct vol *v; struct node dir, n; void *fh; u8 *map; u32 data, len, types; int packed; };

static int rf_read(struct rfork *r, u32 pos, void *buf, u32 len)
{
	int err = 0;
	return r->v->ops->read(r->v, &r->n, r->fh, pos, buf, len, &err) != (s32)len || err;
}

static void rf_close(struct rfork *r)
{
	free(r->map);
	r->v->ops->close(r->v, &r->n, r->fh);
}

/* dir, id, key: where the volume has the file (struct node) */
static int rf_open(struct rfork *r, struct vol *v, u32 dir, u32 id, const char *key)
{
	u8 h[16];
	memset(r, 0, sizeof *r);
	r->v = r->n.vol = r->dir.vol = v;
	r->dir.id = dir; r->dir.isdir = 1;
	r->n.id = id; r->n.fork = 1; r->n.parent = &r->dir;
	memcpy(r->n.key, key, sizeof r->n.key);
	if (v->ops->open(v, &r->n, &r->fh)) return E_NOTFOUND;
	/* the header: offsets and lengths of the data and of the map. The map: 24 bytes, offset of the type list, offset of the names */
	if (!rf_read(r, 0, h, sizeof h) && (r->len = be32(h + 12)) >= 30 && r->len <= 0x40000 && (r->map = malloc(r->len))) {
		r->data = be32(h);
		if (!rf_read(r, be32(h + 4), r->map, r->len) && (r->types = be16(r->map + 24)) >= 28 && r->types + 2 <= r->len) return 0;
	}
	rf_close(r);
	return E_NOTFOUND;
}

/* The resource of a type and ID, or, with k >= 0, the k-th of the type: its data's place in the fork, 0 = none. A reference: ID, offset of the
 * name, attributes (1 byte), offset of the data (3 bytes), 4 bytes. */
static u32 rf_find(struct rfork *r, u32 type, s32 id, s32 k)
{
	u32 nt = (be16(r->map + r->types) + 1) & 0xFFFF, i, j;
	for (i = 0; i < nt; i++) {
		u32 t = r->types + 2 + 8 * i, refs, nr;
		if (t + 8 > r->len) return 0;
		if (be32(r->map + t) != type) continue;
		nr = be16(r->map + t + 4) + 1;
		refs = r->types + be16(r->map + t + 6);
		for (j = 0; j < nr && refs + 12 * j + 12 <= r->len; j++) {
			const u8 *e = r->map + refs + 12 * j;
			if (k >= 0 ? (s32)j == k : sw(e) == id) { r->packed = e[4] & 1; return r->data + (be32(e + 4) & 0xFFFFFF); }
		}
		return 0;
	}
	return 0;
}

/* Resources that System 7 keeps compressed, as Apple's own programs have them: a header (signature, its length 18, version 9, attributes, size of
 * the result, number of the method), then the data. Method 3: a string of bits, highest first, of runs of new bytes and of copies of bytes
 * that were written before. The form follows the description in resource_dasm (Martin Michelsen, MIT licence: src/ResourceDecompressors/System3.cc); for
 * results of at most UNPACK_MAX bytes its tables of distances are one formula. The other methods: the resource counts as not there. */
#define UNPACK_MAX 1024
struct bits { const u8 *p; u32 n, at; };             /* n: bits there are; those behind them read as 0 */
static u32 bits(struct bits *b, u32 k)
{
	u32 v = 0;
	for (; k; k--, b->at++) v = v << 1 | (b->at < b->n ? b->p[b->at >> 3] >> (7 - (b->at & 7)) & 1 : 0);
	return v;
}
static u32 ones(struct bits *b, u32 max) { u32 k = 0; while (k < max && bits(b, 1)) k++; return k; }

/* How far back, of at most done bytes: three ranges, whose sizes grow with done */
static u32 distance(struct bits *b, u32 done)
{
	u32 k = 0, n, base;
	while (k < 5 && done > 10u << k) k++;
	if (done > 0x2A0) k = done > 0x3E8 ? 7 : 6;
	n = ones(b, 2);
	if (n < 2) return bits(b, n ? k + 2 : k) + 1 + (n ? 1u << k : 0);
	base = 5u << k;
	for (n = 1; base + (1u << n) < done; n++) ;
	return bits(b, n) + base + 1;
}

static u32 unpack(const u8 *s, u32 len, u8 *out, u32 max)
{
	static const struct { u8 bits; u16 base; } copy[12] = { { 1, 0 }, { 0, 0 }, { 0, 0 }, { 3, 11 }, { 3, 19 }, { 5, 27 }, { 6, 59 }, { 7, 123 }, { 8, 251 },
		{ 9, 507 }, { 10, 1019 }, { 0, 0 } };
	struct bits b;
	u32 size, done = 0, n, k, fresh = 1;                 /* fresh: a run of new bytes may follow */
	if (len < 18 || be32(s) != 0xA89F6572 || be16(s + 4) != 18 || s[6] != 9 || be16(s + 12) != 3) return 0;
	if ((size = be32(s + 8)) > max) size = max;
	if (size > UNPACK_MAX) return 0;
	b.p = s + 18; b.n = (len - 18) * 8; b.at = 0;
	while (done < size && b.at < b.n) {
		k = ones(&b, 11);
		if (k == 1) n = bits(&b, 1) ? 3 + bits(&b, 1) : 2;
		else if (k == 2) n = bits(&b, 1) ? 7 + bits(&b, 2) : 5 + bits(&b, 1);
		else n = copy[k].base + bits(&b, copy[k].bits);
		if (!n && fresh) {
			k = ones(&b, 5);
			n = (1u << k) + bits(&b, k);
			fresh = n == 63;
			while (n-- && done < size) out[done++] = (u8)bits(&b, 8);
		} else {
			n += fresh ? 2 : 3;
			fresh = 1;
			if ((k = distance(&b, done)) > done) return 0;
			for (; n && done < size; n--, done++) out[done] = out[done - k];
		}
	}
	return done == size ? size : 0;
}

/* At most max bytes of a resource into buf: the bytes there, 0 = not there. Attribute bit 0: compressed */
static u32 rf_load(struct rfork *r, u32 type, s32 id, s32 k, u8 *buf, u32 max)
{
	u8 l[4], *t;
	u32 at = rf_find(r, type, id, k), n;
	if (!at || rf_read(r, at, l, 4)) return 0;
	n = be32(l);
	if (r->packed) {
		if (n > 2 * UNPACK_MAX || !(t = malloc(n + 1))) return 0;
		n = rf_read(r, at + 4, t, n) ? 0 : unpack(t, n, buf, max);
		free(t);
		return n;
	}
	if (n > max) n = max;
	return n && !rf_read(r, at + 4, buf, n) ? n : 0;
}

static int family_load(struct rfork *r, s32 id, struct family *f)
{
	u32 i, k;
	u8 half[512];
	if (rf_load(r, T4('I', 'C', 'N', '#'), id, -1, f->bits, 256) != 256) return E_NOTFOUND;      /* the icon, then its mask */
	for (i = k = 0; i < 128; i++) k |= f->bits[MASK + i];
	if (!k) memcpy(f->bits + MASK, f->bits, 128);
	f->depth = 1;
	if (rf_load(r, T4('i', 'c', 'l', '8'), id, -1, f->px, 1024) == 1024) f->depth = 8;
	else if (rf_load(r, T4('i', 'c', 'l', '4'), id, -1, half, 512) == 512) {
		for (i = 0; i < 1024; i++) f->px[i] = (u8)(i & 1 ? half[i >> 1] & 15 : half[i >> 1] >> 4);
		f->depth = 4;
	}
	return 0;
}

/* The icon family that the bundle of signature creator gives a file type. FREF: type, local ID. BNDL: signature, ID, count of
 * types, then for each its name, a count and pairs of local ID and resource ID; the counts are stored less one. */
static int bundle_family(struct rfork *r, u32 creator, u32 ftype, struct family *f)
{
	u8 b[1024], ref[6];
	u32 n, i, pass;
	s32 k, local;
	for (k = 0; ; k++) {
		if (!rf_find(r, T4('F', 'R', 'E', 'F'), 0, k)) return E_NOTFOUND;
		if (rf_load(r, T4('F', 'R', 'E', 'F'), 0, k, ref, 6) == 6 && be32(ref) == ftype) break;
	}
	local = sw(ref + 4);
	for (pass = 0; pass < 2; pass++)                      /* the bundle of that signature, else any */
		for (k = 0; rf_find(r, T4('B', 'N', 'D', 'L'), 0, k); k++) {
			u32 types, p = 8;
			if ((n = rf_load(r, T4('B', 'N', 'D', 'L'), 0, k, b, sizeof b)) < 8 || (!pass && be32(b) != creator)) continue;
			for (types = be16(b + 6) + 1; types && p + 6 <= n; types--) {
				u32 cnt = be16(b + p + 4) + 1, icn = be32(b + p) == T4('I', 'C', 'N', '#');
				p += 6;
				for (i = 0; i < cnt && p + 4 <= n; i++, p += 4)
					if (icn && sw(b + p) == local) return family_load(r, sw(b + p + 2), f);
			}
		}
	return E_NOTFOUND;
}

/* ---- the programs of a volume ---- */

static void app_add(struct icons *ic, u32 creator, u32 dir, u32 id, u32 date, const char *key)
{
	struct app *a;
	u32 i;
	for (i = 0; i < ic->napps && ic->apps[i].creator != creator; i++) ;
	if (i == ic->napps) {
		if (ic->napps == ic->room) {
			if (!(a = realloc(ic->apps, (ic->room + 32) * sizeof *a))) return;
			ic->apps = a; ic->room += 32;
		}
		ic->napps++;
	} else if (ic->apps[i].date >= date) return;
	a = &ic->apps[i];
	a->creator = creator; a->dir = dir; a->id = id; a->date = date;
	memcpy(a->key, key, sizeof a->key);
}

/* Every application of the catalog, whose leaf nodes are read in the order they have on the medium, in long reads: no tree is walked and no
 * directory listed. What is found that way is looked at again before it is used (program). */
#define SCAN 32768u
static void apps_scan(struct vol *v, struct icons *ic)
{
	u8 *b = malloc(SCAN);
	u32 pos, node = 512, o, i;
	s32 got;
	char key[32];
	ic->napps = 0;
	ic->scanned = 1;
	if (!b) return;
	for (pos = 0; (got = v->ops->catalog(v, pos, b, SCAN)) > 0; pos += (u32)got) {
		if (!pos) {
			node = be16(b + 32);                           /* header node: descriptor of 14 bytes, the node size at 18 of the header */
			if (node < 512 || node > SCAN || (node & (node - 1))) break;
		}
		for (o = 0; o + node <= (u32)got; o += node) {
			const u8 *nd = b + o;
			u32 nr = be16(nd + 10);
			if (nd[8] != 0xFF || nr > node / 4) continue;      /* a leaf: kind -1 */
			for (i = 0; i < nr; i++) {
				u32 at = be16(nd + node - 2 * (i + 1)), d;
				const u8 *r = nd + at;
				if (at < 14 || at + 8 > node) break;
				memset(key, 0, sizeof key);
				if (v->be == BE_HFS) {                       /* key: length, 0, parent, name; the record on an even address */
					d = (r[0] + 2u) & ~1u;
					if (at + d + 48 > node || r[d] != 2 || be32(r + d + 4) != APPL || r[6] > 31) continue;
					memcpy(key, r + 7, r[6]);
					app_add(ic, be32(r + d + 8), be32(r + 2), be32(r + d + 20), be32(r + d + 44), key);
				} else {
					d = be16(r) + 2;
					if (at + d + 64 > node || be16(r + d) != 2 || be32(r + d + 48) != APPL) continue;
					app_add(ic, be32(r + d + 52), be32(r + 2), be32(r + d + 8), be32(r + d + 12), key);
				}
			}
		}
		if ((u32)got < SCAN) break;
	}
	free(b);
}

void icons_free(struct vol *v)
{
	struct icons *ic = v->icons;
	int i;
	if (!ic) return;
	for (i = 0; i < NKEPT; i++) free(ic->kept[i]);
	free(ic->apps);
	free(ic);
	v->icons = 0;
}

/* A listing met an application: one that came to the volume after its catalog was read */
void icons_seen(struct vol *v, struct node *dir, const struct ent *e)
{
	if (e->ftype == APPL && v->icons && v->icons->scanned) app_add(v->icons, e->fcreator, dir->id, e->id, 0, e->key);
}

/* Opens the resource fork of the program of a creator. One that is no longer where the catalog had it: the catalog is read once more. */
static int program(struct vol *v, struct icons *ic, u32 creator, struct rfork *r)
{
	int again;
	u32 i;
	for (again = 0; again < 2; again++) {
		if (!ic->scanned || again) apps_scan(v, ic);
		for (i = 0; i < ic->napps && ic->apps[i].creator != creator; i++) ;
		if (i == ic->napps) return E_NOTFOUND;
		if (!rf_open(r, v, ic->apps[i].dir, ic->apps[i].id, ic->apps[i].key)) {
			struct ent e;
			memset(&e, 0, sizeof e);
			if (!v->ops->stat(v, &r->n, &e) && e.id == ic->apps[i].id && e.ftype == APPL && e.fcreator == creator) return 0;
			rf_close(r);
		}
	}
	return E_NOTFOUND;
}

/* ---- the picture ---- */

/* A program without an icon: a diamond; a document without one: a sheet with its corner turned down; a drawer: its front with a handle */
enum { DOCUMENT, PROGRAM, DRAWER };
static void plain(struct family *f, int kind)
{
	u32 x, y;
	memset(f, 0, sizeof *f);
	f->depth = 1;
	for (y = 0; y < 32; y++) for (x = 0; x < 32; x++) {
		u32 at = 4 * y + (x >> 3), bit = 0x80 >> (x & 7), in, line;
		if (kind == DRAWER) {
			in = x >= 2 && x <= 29 && y >= 9 && y <= 24;
			line = x == 2 || x == 29 || y == 9 || y == 24 || (x >= 12 && x <= 19 && (y == 15 || y == 18)) || ((x == 12 || x == 19) && y >= 15 && y <= 18);
		} else if (kind == PROGRAM) {
			u32 d = (x < 16 ? 15 - x : x - 16) + (y < 16 ? 15 - y : y - 16);
			in = d <= 15; line = d == 15;
		} else {
			u32 right = y < 8 ? 18 + y : 26;                 /* the fold: 8 dots */
			in = x >= 5 && x <= right && y <= 30;
			line = x == 5 || x == right || y == 0 || y == 30 || (x == 18 && y < 8) || (y == 8 && x >= 18);
		}
		if (in) f->bits[MASK + at] |= (u8)bit;
		if (in && line) f->bits[at] |= (u8)bit;
	}
}

/* The Mac's standard colours of 4 and 8 bits ('clut' 4 and 8 in the ROM): white first, black last; 8 bits: a cube of 6 values each, then ten
 * reds, greens, blues and greys */
static u32 colour(int depth, u32 i)
{
	static const u32 c4[16] = { 0xFFFFFF, 0xFCF305, 0xFF6402, 0xDD0806, 0xF20884, 0x4600A5, 0x0000D4, 0x02ABEA, 0x1FB714, 0x006411, 0x562C05,
		0x90713A, 0xC0C0C0, 0x808080, 0x404040, 0 };
	static const u8 ramp[10] = { 0xEE, 0xDD, 0xBB, 0xAA, 0x88, 0x77, 0x55, 0x44, 0x22, 0x11 };
	u32 c;
	if (depth == 1) return i ? 0 : 0xFFFFFF;
	if (depth == 4) return c4[i & 15];
	if (i < 215) return (5 - i / 36) * 0x330000 + (5 - i / 6 % 6) * 0x3300 + (5 - i % 6) * 0x33;
	if (i == 255) return 0;
	i -= 215;
	c = ramp[i % 10];
	return i < 10 ? c << 16 : i < 20 ? c << 8 : i < 30 ? c : c * 0x10101;
}

/* ---- the icon file ---- */

/* The picture as an icon file has it: two planes for the Workbench's four pens (1 black, 2 white), and an IFF FORM ICON, which icon.library reads
 * from version 44 on, in the Mac's colours */
static void draw(struct drawn *d, const struct family *f)
{
	u8 used[256], *form = d->form, *img = form + 26, *px = img + 18, *pal = px + 1024;
	u32 i, n = 0;
	memset(d, 0, sizeof *d);
	for (i = 0; i < 128; i++) {
		d->planes[i] = f->bits[i] & f->bits[MASK + i];
		d->planes[128 + i] = f->bits[MASK + i] & (u8)~f->bits[i];
	}
	/* colour 0 is the one that is not drawn; the others are those the picture uses */
	pal[0] = pal[1] = pal[2] = 0xAA;
	memset(used, 0, sizeof used);
	for (i = 0; i < 1024; i++) {
		u32 bit = 0x80 >> (i & 7), c, rgb;
		if (!(f->bits[MASK + (i >> 3)] & bit)) continue;
		c = f->depth == 1 ? (f->bits[i >> 3] & bit) != 0 : f->px[i];
		if (!used[c] && n < 255) {
			used[c] = (u8)++n;
			rgb = colour(f->depth, c);
			pal[3 * n] = (u8)(rgb >> 16); pal[3 * n + 1] = (u8)(rgb >> 8); pal[3 * n + 2] = (u8)rgb;
		}
		px[i] = used[c];
	}
	n = 3 * (n + 1);                                     /* bytes of the palette */
	memcpy(form, "FORM", 4); memcpy(form + 8, "ICONFACE", 8); put32(form + 16, 6);
	form[20] = form[21] = 31; form[22] = 1; form[23] = 0x11;      /* width and height less 1, no frame, square dots */
	put16(form + 24, n - 1);                             /* the most bytes of a palette, less 1 */
	memcpy(img, "IMAG", 4);
	put32(img + 4, 10 + 1024 + n);
	img[8] = 0; img[9] = (u8)(n / 3 - 1); img[10] = 3;   /* the transparent colour, colours less 1, transparent and with a palette */
	img[13] = 8;                                         /* depth; picture and palette are stored as they are (formats 0) */
	put16(img + 14, 1023); put16(img + 16, n - 1);
	d->len = (26 + 8 + 10 + 1024 + n + 1) & ~1u;
	put32(form + 4, d->len - 8);
}

/* struct DiskObject and struct Image as icon.library keeps them in a file (workbench/workbench.h, intuition/intuition.h: pointers only
 * tell whether something follows), the planes, the default tool, the tool type, the FORM; 0 up to ICON_SIZE. path: the file as AmigaDOS names it,
 * for OpenMacProgram when the icon was copied elsewhere; "" = too long; 0 = a drawer: struct DrawerData in the place of tool and path, its last 6
 * bytes behind the planes (icon.library, entry.c; the window: its icon_def_images.c) */
static void icon_write(u8 *b, const struct drawn *d, const char *path)
{
	static const char tool[] = "C:OpenMacProgram";
	static const u8 window[48] = { 0, 50, 0, 50, 1, 144, 0, 100, 255, 255, 0, 0, 0, 0, 0x02, 0x40, 0x02, 0x7F,
		[38] = 0, 90, 0, 40, 255, 255, 255, 255, 0, 1 };       /* NewWindow: place, size, pens, flags; least and most size, WBENCHSCREEN */
	u8 *p;
	memset(b, 0, ICON_SIZE);
	put16(b, 0xE310); put16(b + 2, 1);                   /* WB_DISKMAGIC, WB_DISKVERSION */
	put16(b + 12, 32); put16(b + 14, 32);                /* the gadget from 4 on: Width, Height */
	put16(b + 16, 5); put16(b + 18, 3); put16(b + 20, 1);  /* GFLG_GADGIMAGE | GADGBACKFILL, RELVERIFY | IMMEDIATE, BOOLGADGET */
	put32(b + 22, 1); put32(b + 44, 1);                  /* GadgetRender; UserData: WB_DISKREVISION */
	b[48] = path ? 4 : 2;                                /* WBPROJECT, WBDRAWER */
	put32(b + 50, path ? 1 : 0);                         /* do_DefaultTool */
	put32(b + 54, path && path[0] ? 1 : 0);              /* do_ToolTypes */
	put32(b + 58, 0x80000000); put32(b + 62, 0x80000000);  /* NO_ICON_POSITION: Workbench finds the place */
	p = b + 78;
	if (path) put32(b + 74, 65536);                      /* do_StackSize */
	else { put32(b + 66, 1); memcpy(p, window, sizeof window); p += 56; }      /* do_DrawerData; the window, dd_CurrentX, dd_CurrentY */
	put16(p + 4, 32); put16(p + 6, 32); put16(p + 8, 2); put32(p + 10, 1); p[14] = 3;      /* Image: Width, Height, Depth, ImageData, PlanePick */
	memcpy(p + 20, d->planes, 256);
	p += 20 + 256;
	if (path) { put32(p, sizeof tool); memcpy(p + 4, tool, sizeof tool); p += 4 + sizeof tool; }
	else p += 6;                                         /* dd_Flags, dd_ViewModes: as the drawer it stands in */
	if (path && path[0]) {
		u32 l = (u32)strlen(path) + 9;
		put32(p, 8); put32(p + 4, l);                    /* (number of tool types + 1) * 4 */
		strcpy((char *)p + 8, "MACFILE="); strcat((char *)p + 8, path);
		p += 8 + l;
	}
	memcpy(p, d->form, d->len);
}

static void picture(struct vol *v, struct node *n, const struct ent *e, struct drawn *d)
{
	struct icons *ic;
	struct family f;
	struct rfork r;
	int i, slot = 0, err = E_NOTFOUND, own = e->ftype == APPL || (e->fflags & FLAG_BUNDLE);
	if (e->rsize && ((e->fflags & FLAG_CUSTOM) || own) && !rf_open(&r, v, n->parent->id, n->id, n->key)) {
		if (e->fflags & FLAG_CUSTOM) err = family_load(&r, CUSTOM_ID, &f);
		if (err && own) err = bundle_family(&r, e->fcreator, e->ftype, &f);
		rf_close(&r);
	}
	if (err) plain(&f, e->ftype == APPL);
	if (!err || e->ftype == APPL || (!v->icons && !(v->icons = calloc(1, sizeof *v->icons)))) { draw(d, &f); return; }
	ic = v->icons;
	for (i = 0; i < NKEPT; i++) {
		struct kept *k = ic->kept[i];
		if (k && k->creator == e->fcreator && k->ftype == e->ftype) { k->age = ++ic->age; *d = k->d; return; }
		if (ic->kept[slot] && (!k || k->age < ic->kept[slot]->age)) slot = i;
	}
	if (!program(v, ic, e->fcreator, &r)) {
		if (bundle_family(&r, e->fcreator, e->ftype, &f)) plain(&f, 0);
		rf_close(&r);
	}
	draw(d, &f);
	if (!ic->kept[slot] && !(ic->kept[slot] = malloc(sizeof *ic->kept[slot]))) return;
	ic->kept[slot]->creator = e->fcreator; ic->kept[slot]->ftype = e->ftype; ic->kept[slot]->age = ++ic->age;
	ic->kept[slot]->d = *d;
}

/* The picture of a drawer with an icon of its own */
static int drawer_picture(struct vol *v, u32 id, struct drawn *d)
{
	static const char icon[] = "Icon\r";
	struct family f;
	struct rfork r;
	struct node dir, n;
	struct ent e;
	int err;
	memset(&dir, 0, sizeof dir); memset(&n, 0, sizeof n);
	dir.vol = n.vol = v; dir.id = id; dir.isdir = 1;
	n.parent = &dir;
	memcpy(n.key, icon, sizeof icon);                    /* HFS finds the object by this, HFS+ by its number */
	memset(&e, 0, sizeof e);
	if ((err = v->be == BE_HFS ? v->ops->stat(v, &n, &e) : v->ops->lookup(v, &dir, icon, &e)) || (err = rf_open(&r, v, id, e.id, icon))) return err;
	if (!(err = family_load(&r, CUSTOM_ID, &f))) draw(d, &f);
	rf_close(&r);
	return err;
}

/* The content of icon file n, in memory of its own */
int icon_make(struct node *n, void **file, u32 *size)
{
	struct vol *v = n->vol;
	struct drawn d;
	struct ent e;
	char path[300];
	const u8 *b;
	int err;
	if (v->base.id == n->id) e = v->base;
	else {
		memset(&e, 0, sizeof e);
		if ((err = v->ops->stat(v, n, &e))) return err;
	}
	if (e.isdir && !(e.fflags & FLAG_CUSTOM)) {
		if ((err = sys_drawer(0, &b, size))) return err;
		if (*size) {
			if (!(*file = malloc(*size))) return E_NOMEM;
			memcpy(*file, b, *size);
			return 0;
		}
	}
	*size = ICON_SIZE;
	if (!(*file = malloc(ICON_SIZE))) return E_NOMEM;
	if (e.isdir) {
		if (!(e.fflags & FLAG_CUSTOM) || drawer_picture(v, e.id, &d)) {
			struct family f;
			plain(&f, DRAWER);
			draw(&d, &f);
		}
		icon_write(*file, &d, 0);
		return 0;
	}
	picture(v, n, &e, &d);
	if (vfs_path(n->parent, path, (int)(sizeof path - strlen(e.name) - 1))) path[0] = 0;
	else {
		if (n->parent->parent) strcat(path, "/");
		strcat(path, e.name);
	}
	icon_write(*file, &d, path);
	return 0;
}
