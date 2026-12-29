/* Volume layer of the filesystem handler: finds the volume on the medium (Apple partition map, HFS, HFS+,
 * ISO 9660), keeps the known objects, resolves AmigaDOS paths, and keeps the AmigaDOS attributes a Mac or CD
 * volume has no place for in UAE metadata files.
 *
 * Metadata: one file "_UAEFSDB.___" per directory, as WinUAE writes it on a volume without file streams
 * (WinUAE fsdb.cpp, "The on-disk format"): 600-byte records of valid (1 byte), protection bits (4 bytes,
 * big-endian), AmigaDOS name (257), name in the directory (257) and comment (81). A record exists only for
 * an object whose protection bits are not 0, whose comment is not empty or whose two names differ. The file
 * is not listed. A change writes its own record only; one no longer needed is marked not valid, and its place
 * is taken by the next new one. Dates are the volume's own modification dates, as WinUAE takes them from the host.
 *
 * Mac attributes: the resource fork of a file "name" is the file "name.rsrc" (not listed; found when no
 * object of that name exists). Type and creator are the comment "TTTT/CCCC" of a file without a comment of
 * its own, and a comment of that form set on a file sets them.
 *
 * Icons: "name.info" of a Mac program or document is made when it is opened (icons.c); it is found and listed where no object of that
 * name exists, and one that is made or renamed to the name takes its place. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "macfs.h"

#define RSRC ".rsrc"

/* ---- device and read cache ---- */

static int dev_rw(struct vol *v, int write, u32 blk, u32 n, void *buf)
{
	struct bdev *d = v->dev;
	if (blk > d->nblk || n > d->nblk - blk) return E_IO;
	return d->rw(d, write, blk, n, buf) ? E_IO : 0;
}

static u8 *chunk_get(struct vol *v, u32 chunk)
{
	u32 i, slot = 0, blk = chunk << (CH_SHIFT - 9), n = CH_SIZE >> 9;
	for (i = 0; i < NCHUNK; i++) if (v->ch[i].buf && v->ch[i].chunk == chunk) { v->ch[i].age = ++v->ch_age; return v->ch[i].buf; }
	for (i = 0; i < NCHUNK; i++) {
		if (!v->ch[i].buf) { slot = i; break; }
		if (v->ch[i].age < v->ch[slot].age) slot = i;
	}
	if (!v->ch[slot].buf && !(v->ch[slot].buf = malloc(CH_SIZE))) return 0;
	v->ch[slot].chunk = 0xFFFFFFFF;
	v->ch[slot].age = 0;
	if (blk >= v->dev->nblk) return 0;
	if (n > v->dev->nblk - blk) {                      /* the last chunk of the medium: the rest reads as zeros */
		n = v->dev->nblk - blk;
		memset(v->ch[slot].buf + (n << 9), 0, CH_SIZE - (n << 9));
	}
	if (dev_rw(v, 0, blk, n, v->ch[slot].buf)) return 0;
	v->ch[slot].chunk = chunk;
	v->ch[slot].age = ++v->ch_age;
	return v->ch[slot].buf;
}

/* len bytes at byte offset off of the medium, through the read cache; whole chunks go straight into the
 * caller's buffer, at most 128 KB per device request */
int vol_read(struct vol *v, u64 off, u32 len, void *buf)
{
	u8 *out = buf;
	while (len) {
		u32 chunk = (u32)(off >> CH_SHIFT), o = (u32)off & (CH_SIZE - 1), n = CH_SIZE - o;
		if (o == 0 && len >= CH_SIZE && ((chunk + 1) << (CH_SHIFT - 9)) <= v->dev->nblk) {
			u32 k = len >> CH_SHIFT, max = (v->dev->nblk >> (CH_SHIFT - 9)) - chunk;
			if (k > 4) k = 4;
			if (k > max) k = max;
			if (dev_rw(v, 0, chunk << (CH_SHIFT - 9), k << (CH_SHIFT - 9), out)) return E_IO;
			n = k << CH_SHIFT;
		} else {
			u8 *c = chunk_get(v, chunk);
			if (!c) return E_IO;
			if (n > len) n = len;
			memcpy(out, c + o, n);
		}
		out += n; off += n; len -= n;
	}
	return 0;
}

/* len bytes to byte offset off of the medium, at once: whole 512-byte sectors in requests of at most 128 KB, a
 * part of a sector read, changed and written, so the order of the calls is the order on the medium. The read
 * cache's chunks follow each request: patched with what was written, or dropped when it failed (the medium may
 * hold the old bytes, the new ones or some of both). A range that does not lie on the medium: nothing is written. */
int vol_write(struct vol *v, u64 off, u32 len, const void *buf)
{
	const u8 *in = buf, *from;
	u64 end = (u64)v->dev->nblk << 9;
	u8 sec[512];
	if (off > end || len > end - off) return E_IO;
	while (len) {
		u32 blk = (u32)(off >> 9), o = (u32)off & 511, n = len, k = 1;
		int i, err;
		if (o || len < 512) {
			if (n > 512 - o) n = 512 - o;
			if (vol_read(v, off - o, 512, sec)) return E_IO;
			memcpy(sec + o, in, n);
			from = sec;
		} else {
			k = len >> 9;
			if (k > 4u << (CH_SHIFT - 9)) k = 4u << (CH_SHIFT - 9);
			n = k << 9;
			from = in;
		}
		err = dev_rw(v, 1, blk, k, (void *)from);
		for (i = 0; i < NCHUNK; i++) {
			u32 a = v->ch[i].chunk << (CH_SHIFT - 9), z = a + (CH_SIZE >> 9), lo = a > blk ? a : blk, hi = z < blk + k ? z : blk + k;
			if (!v->ch[i].buf || v->ch[i].chunk == 0xFFFFFFFF || lo >= hi) continue;
			if (err) { v->ch[i].chunk = 0xFFFFFFFF; v->ch[i].age = 0; }
			else memcpy(v->ch[i].buf + ((lo - a) << 9), from + ((lo - blk) << 9), (hi - lo) << 9);
		}
		if (err) return E_IO;
		in += n; off += n; len -= n;
	}
	return 0;
}

/* ---- options ---- */

u32 parse_opts(const char *s, int *part)
{
	static const struct { const char *w; u32 f; } words[] = {
		{ "WRITE", O_WRITE }, { "HFSFIRST", O_HFSFIRST }, { "LOWER", O_LOWER }, { "NORR", O_NORR }, { "NOJOLIET", O_NOJOLIET },
		{ "QUIET", O_QUIET }, { "NOICONS", O_NOICONS } };
	u32 o = 0, i;
	*part = 1;
	while (s && *s) {
		char w[16];
		int n = 0;
		while (*s == ' ' || *s == ',' || *s == '"') s++;
		while (*s && *s != ' ' && *s != ',' && *s != '"') { if (n < 15) w[n++] = (char)ci_upper(*s); s++; }
		w[n] = 0;
		for (i = 0; i < sizeof words / sizeof words[0]; i++) if (!strcmp(w, words[i].w)) o |= words[i].f;
		if (!strncmp(w, "PART=", 5) && w[5] >= '1' && w[5] <= '9') *part = atoi(w + 5);
	}
	return o;
}

/* ---- nodes ---- */

struct node *node_ref(struct node *n) { n->refs++; return n; }

struct node *node_get(struct vol *v, struct node *parent, const struct ent *e)
{
	struct node *n;
	for (n = v->nodes; n; n = n->next) if (n->id == e->id && n->fork == e->fork && !n->gone) break;
	if (!n) {
		if (!(n = calloc(1, sizeof *n))) return 0;
		n->vol = v; n->id = e->id; n->fork = e->fork; n->isdir = e->isdir;
		n->parent = parent;
		if (parent) parent->refs++;
		n->next = v->nodes; v->nodes = n;
	}
	n->p1 = e->p1; n->p2 = e->p2;
	strcpy(n->name, e->name);
	memcpy(n->key, e->key, sizeof n->key);
	n->refs++;
	return n;
}

void node_put(struct node *n)
{
	while (n && --n->refs == 0) {
		struct node **pp, *parent = n->parent;
		for (pp = &n->vol->nodes; *pp; pp = &(*pp)->next) if (*pp == n) { *pp = n->next; break; }
		free(n);
		n = parent;
	}
}

static struct node *node_find(struct vol *v, u32 id, int fork)
{
	struct node *n;
	for (n = v->nodes; n; n = n->next) if (n->id == id && n->fork == fork && !n->gone) return n;
	return 0;
}

#define LIVE(v) ((v)->ops != 0)

/* ---- metadata file ---- */

static void fsdb_drop(struct fsdb *db)
{
	struct fsrec *r, *nx;
	for (r = db->recs; r; r = nx) { nx = r->next; free(r); }
	db->recs = 0; db->loaded = 0;
}

static void fsdb_forget(struct vol *v, u32 dirid)
{
	int i;
	for (i = 0; i < NFSDB; i++) if (v->fsdb[i].loaded && v->fsdb[i].dirid == dirid) fsdb_drop(&v->fsdb[i]);
}

/* The records of a directory, from the cache or from its metadata file; 0 = the file exists and was not
 * read (nothing is then written over it) */
static struct fsdb *fsdb_get(struct vol *v, struct node *dir)
{
	struct fsdb *db;
	struct ent e;
	int i;
	for (i = 0; i < NFSDB; i++) if (v->fsdb[i].loaded && v->fsdb[i].dirid == dir->id) return &v->fsdb[i];
	db = &v->fsdb[v->fsdb_next++ % NFSDB];
	fsdb_drop(db);
	if (v->ops->lookup(v, dir, FSDB_NAME, &e) == 0 && !e.isdir && e.size >= FSDB_REC) {
		struct node *n = node_get(v, dir, &e);
		struct fsrec **tail = &db->recs;
		void *fh = 0;
		u8 *buf = malloc(FSDB_REC);
		u32 pos;
		int err = 0, opened = n && buf && v->ops->open(v, n, &fh) == 0, ok = opened;
		for (pos = 0; ok && pos + FSDB_REC <= e.size; pos += FSDB_REC) {
			struct fsrec *r;
			if (v->ops->read(v, n, fh, pos, buf, FSDB_REC, &err) != FSDB_REC) { ok = 0; break; }
			if (!buf[0]) continue;
			if (!(r = calloc(1, sizeof *r))) { ok = 0; break; }
			r->mode = ((u32)buf[1] << 24) | ((u32)buf[2] << 16) | ((u32)buf[3] << 8) | buf[4];
			r->slot = pos / FSDB_REC;
			strncpy(r->aname, (char *)buf + 5, 107);
			strncpy(r->nname, (char *)buf + 5 + 257, 107);
			strncpy(r->comment, (char *)buf + 5 + 2 * 257, 79);
			*tail = r; tail = &r->next;
		}
		if (opened) v->ops->close(v, n, fh);
		if (n) node_put(n);
		free(buf);
		if (!ok) { sys_lognum("metadata file not read, directory", dir->id); fsdb_drop(db); return 0; }
	}
	db->dirid = dir->id;
	db->loaded = 1;
	return db;
}

static struct fsrec *fsdb_by_aname(struct fsdb *db, const char *name)
{
	struct fsrec *r;
	for (r = db ? db->recs : 0; r; r = r->next) if (ci_eq(r->aname, name)) return r;
	return 0;
}

static struct fsrec *fsdb_by_nname(struct fsdb *db, const char *name)
{
	struct fsrec *r;
	for (r = db ? db->recs : 0; r; r = r->next) if (ci_eq(r->nname, name)) return r;
	return 0;
}

static int fsrec_needed(const struct fsrec *r)
{
	return r->mode || r->comment[0] || strcmp(r->aname, r->nname);
}

static void fsdb_remove(struct fsdb *db, struct fsrec *r)
{
	struct fsrec **pp;
	for (pp = &db->recs; *pp; pp = &(*pp)->next) if (*pp == r) { *pp = r->next; free(r); return; }
}

/* Writes one record of a directory: to its place in the file, which is made for the first one, or, when it is not
 * needed any more, out of the file and the list; the file goes with the last record. The other records are not
 * touched, so power that goes meanwhile harms none of them. A new record in a place used before is written
 * whole first and marked valid after that. */
static int fsdb_put(struct vol *v, struct node *dir, struct fsdb *db, struct fsrec *r)
{
	struct fsrec *q;
	struct ent e;
	struct node *n;
	void *fh = 0;
	u8 *buf;
	u32 pos = r->slot * FSDB_REC, len = FSDB_REC;
	int err, have, keep = fsrec_needed(r), again = 0;
	err = v->ops->lookup(v, dir, FSDB_NAME, &e);
	if (err && err != E_NOTFOUND) return err;
	have = !err;
	if (!keep) {
		int in_file = have && !r->fresh;
		fsdb_remove(db, r);
		for (q = db->recs; q && !fsrec_needed(q); q = q->next) ;
		if (!q) {
			while (db->recs) fsdb_remove(db, db->recs);
			return have ? v->ops->remove(v, dir, &e) : 0;
		}
		if (!in_file) return 0;
		len = 1;
	}
	if (!have && (err = v->ops->create(v, dir, FSDB_NAME, 0, &e))) return err;
	if (!(n = node_get(v, dir, &e))) return E_NOMEM;
	if (!(buf = calloc(1, FSDB_REC))) { node_put(n); return E_NOMEM; }
	if ((err = v->ops->open(v, n, &fh))) { node_put(n); free(buf); return err; }
	if (keep) {
		again = r->fresh && pos < e.size;
		buf[0] = (u8)!again;
		buf[1] = (u8)(r->mode >> 24); buf[2] = (u8)(r->mode >> 16); buf[3] = (u8)(r->mode >> 8); buf[4] = (u8)r->mode;
		strcpy((char *)buf + 5, r->aname);
		strcpy((char *)buf + 5 + 257, r->nname);
		strcpy((char *)buf + 5 + 2 * 257, r->comment);
	}
	if (v->ops->write(v, n, fh, pos, buf, len, &err) != (s32)len && !err) err = E_FULL;
	if (!err && again) {
		buf[0] = 1;
		if (v->ops->write(v, n, fh, pos, buf, 1, &err) != 1 && !err) err = E_FULL;
	}
	if (err && pos >= e.size) { int e2; if ((e2 = v->ops->setsize(v, n, fh, e.size))) sys_lognum("metadata file not cut back", (u32)e2); }
	if (!err && keep) r->fresh = 0;
	v->ops->close(v, n, fh);
	node_put(n);
	free(buf);
	return err;
}

/* A record as changed in memory goes to the file; when that fails the cached records are dropped, so
 * the next reader sees what the file holds */
static int fsdb_write(struct vol *v, struct node *dir, struct fsdb *db, struct fsrec *r)
{
	int err = fsdb_put(v, dir, db, r);
	if (err) { sys_lognum("metadata file not written, directory", dir->id); fsdb_drop(db); }
	return err;
}

/* A new record, in the first free place: with the protection bits the object has without one (the Mac's lock) */
static struct fsrec *fsdb_add(struct fsdb *db, const char *aname, const char *nname, u32 mode)
{
	struct fsrec *r = calloc(1, sizeof *r), **pp;
	if (!r) return 0;
	strcpy(r->aname, aname);
	strcpy(r->nname, nname);
	r->mode = mode;
	r->fresh = 1;
	for (pp = &db->recs; *pp && (*pp)->slot == r->slot; pp = &(*pp)->next) r->slot++;
	r->next = *pp;
	*pp = r;
	return r;
}

/* The record no longer holds anything, and leaves the file */
static int fsdb_clear(struct vol *v, struct node *dir, struct fsdb *db, struct fsrec *r)
{
	r->mode = 0; r->comment[0] = 0;
	strcpy(r->nname, r->aname);
	return fsdb_write(v, dir, db, r);
}

/* A record left for a name that no object has (its file was written before a change failed) is removed
 * before an object of that name is made, so the new object does not take over its attributes */
static void fsdb_stale(struct vol *v, struct node *dir, const char *name)
{
	struct fsdb *db = fsdb_get(v, dir);
	struct fsrec *r = fsdb_by_aname(db, name);
	if (r) fsdb_clear(v, dir, db, r);
}

/* ---- lookup ---- */

struct scan { const char *name; struct ent *e; int found, lossy; };

static int scan_add(void *ctx, const struct ent *e)
{
	struct scan *s = ctx;
	if (e->pad) s->lossy = 1;
	if (!s->found && ci_eq(e->name, s->name)) { *s->e = *e; s->found = 1; }
	return 0;
}

static int back_lookup(struct vol *v, struct node *dir, const char *name, struct ent *e)
{
	struct scan s;
	int err = v->ops->lookup(v, dir, name, e), i;
	if (err != E_NOTFOUND || !v->ops->lossy) return err;
	for (i = 0; i < v->nexact; i++) if (v->exact[i] == dir->id) return err;
	s.name = name; s.e = e; s.found = 0; s.lossy = 0;
	if ((err = v->ops->list(v, dir, scan_add, &s))) return err;
	if (s.found) return 0;
	if (!s.lossy) {
		v->exact[v->exact_next] = dir->id;
		v->exact_next = (v->exact_next + 1) % NEXACT;
		if (v->nexact < NEXACT) v->nexact++;
	}
	return E_NOTFOUND;
}

static void apply_meta(struct vol *v, struct ent *e, struct fsrec *r)
{
	if (r) {
		e->prot = r->mode;
		strcpy(e->comment, r->comment);
		strcpy(e->name, r->aname);
		e->hasmeta = 1;
	}
	if (!e->comment[0] && !e->isdir && (e->ftype || e->fcreator) && !(e->ftype == 0x3F3F3F3F && e->fcreator == 0x3F3F3F3F)) {
		int i;
		for (i = 0; i < 4; i++) {
			u8 a = (u8)(e->ftype >> (24 - 8 * i)), b = (u8)(e->fcreator >> (24 - 8 * i));
			a = a >= 0x80 ? mac_to_latin[a - 0x80] : a; b = b >= 0x80 ? mac_to_latin[b - 0x80] : b;
			e->comment[i] = (char)(a < 32 ? '?' : a); e->comment[5 + i] = (char)(b < 32 ? '?' : b);
		}
		e->comment[4] = '/'; e->comment[9] = 0;
	}
}

/* The icon file "name.info" of a file, found by look: the back end's own lookup, or back_lookup, which finds names that lost characters too */
static int lookup_icon(struct vol *v, struct node *dir, struct fsdb *db, const char *name, struct ent *e,
                       int (*look)(struct vol *, struct node *, const char *, struct ent *))
{
	char base[108];
	struct fsrec *r;
	int err, len = (int)strlen(name);
	if (!v->ops->catalog || (v->opts & O_NOICONS) || len < 6 || !ci_eq(name + len - 5, INFO)) return E_NOTFOUND;
	memcpy(base, name, (u32)len - 5); base[len - 5] = 0;
	r = fsdb_by_aname(db, base);
	memset(e, 0, sizeof *e);
	if ((err = look(v, dir, r ? r->nname : base, e))) return err;
	if (r) strcpy(e->name, r->aname);
	if (!icon_wanted(v, e)) return E_NOTFOUND;
	v->base = *e;
	return icon_ent(e);
}

/* One name in a directory: the metadata file's name mapping, the back end, then the resource fork name and the icon's.
 * meta: LK_META = with the AmigaDOS attributes; LK_NEWFORK = "name.rsrc" also names a resource fork that is
 * still empty (a file made new, or deleted) */
#define LK_META    1
#define LK_NEWFORK 2
static int lookup_ent(struct vol *v, struct node *dir, const char *name, struct ent *e, int meta)
{
	struct fsdb *db;
	struct fsrec *r;
	int err, len, seen;
	char real[108];
	if (!dir->isdir) return E_WRONGTYPE;
	if (ci_eq(name, FSDB_NAME)) return E_NOTFOUND;
	db = fsdb_get(v, dir);
	if (!(seen = seen_icon(v, dir->id, name, e)) || seen == E_WAIT) return seen;
	if (!seen_real(v, dir->id, name, real)) return lookup_ent(v, dir, real, e, meta);
	r = fsdb_by_aname(db, name);
	memset(e, 0, sizeof *e);
	/* the icon of a name that lost no characters is found without a listing of the directory */
	if (!r && (len = (int)strlen(name)) > 5 && ci_eq(name + len - 5, INFO) && (v->noinfo == dir->id || v->ops->lookup(v, dir, name, e) == E_NOTFOUND) &&
	    (!(err = lookup_icon(v, dir, db, name, e, v->ops->lookup)) || err == E_WAIT)) return err;
	memset(e, 0, sizeof *e);
	err = back_lookup(v, dir, r ? r->nname : name, e);
	if (err == E_NOTFOUND && (len = (int)strlen(name)) > 5 && ci_eq(name + len - 5, RSRC)) {
		char base[108];
		memcpy(base, name, (u32)len - 5); base[len - 5] = 0;
		r = fsdb_by_aname(db, base);
		memset(e, 0, sizeof *e);
		err = back_lookup(v, dir, r ? r->nname : base, e);
		if (!err && (e->isdir || (!e->rsize && !(meta & LK_NEWFORK)))) err = E_NOTFOUND;
		if (!err) {
			if (r) strcpy(e->name, r->aname);
			if (strlen(e->name) > 102) return E_NOTFOUND;
			strcat(e->name, RSRC);
			e->fork = 1; e->size = e->rsize;
			e->prot = r ? r->mode : e->prot;
			return 0;
		}
	}
	if (err == E_NOTFOUND && (!(len = lookup_icon(v, dir, db, name, e, back_lookup)) || len == E_WAIT)) return len;
	if (err == E_NOTFOUND && seen == E_NODIR && v->ops->catalog && sys_shorticons()) {
		/* a name that a listing showed for a longer one */
		len = (int)strlen(name);
		if (len > 5 && ci_eq(name + len - 5, INFO)) len -= 5;
		if (len > ICON_NAME - 4 && len <= ICON_NAME) {
			struct ent *list;
			if ((len = vfs_list(dir, &list)) == E_WAIT) return len;
			if (!len) {
				vfs_freelist(list);
				if (!(len = seen_icon(v, dir->id, name, e)) || len == E_WAIT) return len;
				if (!seen_real(v, dir->id, name, real)) return lookup_ent(v, dir, real, e, meta);
			}
		}
	}
	if (!err && (meta & LK_META)) apply_meta(v, e, r ? r : fsdb_by_nname(db, e->name));
	else if (!err && r) strcpy(e->name, r->aname);
	return err;
}

/* Path of AmigaDOS: "/" between names, an empty name is the parent. dos.library keeps the name before a ":" and gives the lock that it
 * stands for: the drawer of an assign (SYS:C with SYS: on a drawer), none for the volume. A path that begins with ":" is from the root.
 * parent != 0: stops at the directory of the last name and returns that name in leaf. */
static int walk(struct vol *v, struct node *from, const char *path, struct node **out, char *leaf)
{
	const char *p = strchr(path, ':');
	struct node *cur, *nx;
	struct ent e;
	int err;
	if (!LIVE(v)) return E_NOTMOUNTED;
	cur = from && p != path ? from : v->root;
	if (p) path = p + 1;
	if (cur->gone || cur->vol != v) return E_NOTMOUNTED;
	node_ref(cur);
	while (*path) {
		char comp[108];
		int n = 0;
		if (*path == '/') {
			if (!cur->parent) { node_put(cur); return E_NOTFOUND; }
			nx = node_ref(cur->parent); node_put(cur); cur = nx;
			path++;
			continue;
		}
		while (*path && *path != '/') { if (n >= 107) { node_put(cur); return E_BADNAME; } comp[n++] = *path++; }
		comp[n] = 0;
		if (*path == '/') path++;
		if (leaf && !*path) { strcpy(leaf, comp); *out = cur; return 0; }
		if ((err = lookup_ent(v, cur, comp, &e, 0))) {
			node_put(cur);
			/* a missing drawer in the middle is "object not found" as on FFS and RAM:. dos.library tries the next drawer
			 * of an assign (LIBS:gadgets/... in Libs, then Classes) after that error alone */
			return err;
		}
		nx = node_get(v, cur, &e);
		node_put(cur);
		if (!(cur = nx)) return E_NOMEM;
	}
	if (leaf) {                                        /* the path names the object itself: its own directory and name */
		if (!cur->parent) { node_put(cur); return E_INUSE; }
		strcpy(leaf, cur->name);
		nx = node_ref(cur->parent); node_put(cur); cur = nx;
	}
	*out = cur;
	return 0;
}

int vfs_lookup(struct vol *v, struct node *from, const char *path, struct node **out)
{
	return walk(v, from, path, out, 0);
}

int vfs_parent(struct vol *v, struct node *from, const char *path, struct node **dir, char *leaf)
{
	return walk(v, from, path, dir, leaf);
}

/* "volume:dir/.../name" of node n (never 0: a directory vfs_parent found or a node's parent) into buf */
int vfs_path(struct node *n, char *buf, int len)
{
	char tmp[256];
	int pos = sizeof tmp - 1, l;
	tmp[pos] = 0;
	for (; n->parent; n = n->parent) {
		l = (int)strlen(n->name);
		if (pos - l - 1 < 0) return E_TOOLARGE;
		pos -= l; memcpy(tmp + pos, n->name, (u32)l);
		if (n->parent->parent) tmp[--pos] = '/';
	}
	l = (int)strlen(n->vol->name);
	if (l + 1 + (int)(sizeof tmp - pos) > len) return E_TOOLARGE;
	memcpy(buf, n->vol->name, (u32)l); buf[l] = ':';
	strcpy(buf + l + 1, tmp + pos);
	return 0;
}

/* ---- examine ---- */

int vfs_stat(struct node *n, struct ent *e)
{
	struct vol *v = n->vol;
	int err;
	if (!LIVE(v) || n->gone) return E_NOTMOUNTED;
	memset(e, 0, sizeof *e);
	if ((err = v->ops->stat(v, n, e))) return err;
	strcpy(e->name, n->name);
	e->fork = n->fork;
	if (n->fork == FORK_ICON) { strcpy(e->name, n->name); e->name[strlen(e->name) - 5] = 0; return icon_ent(e); }
	if (n->fork) e->size = e->rsize;
	if (!n->parent) { strcpy(e->name, v->name); return 0; }
	if (n->parent) {
		struct fsdb *db = fsdb_get(v, n->parent);
		if (n->fork) {
			char base[108];
			struct fsrec *r;
			strcpy(base, n->name); base[strlen(base) - 5] = 0;
			if ((r = fsdb_by_aname(db, base))) e->prot = r->mode;
		} else apply_meta(v, e, fsdb_by_aname(db, n->name));
		strcpy(e->name, n->name);
	}
	return 0;
}

struct lst { struct ent *head, **tail; int err; };

static int list_add(void *ctx, const struct ent *e)
{
	struct lst *l = ctx;
	struct ent *c;
	if (ci_eq(e->name, FSDB_NAME)) return 0;
	if (!(c = malloc(sizeof *c))) { l->err = E_NOMEM; return 1; }
	*c = *e; c->next = 0;
	*l->tail = c; l->tail = &c->next;
	return 0;
}

#define FLAG_INITED 0x0100              /* Finder flag hasBeenInited, bit 8: the Finder has placed the folder (Macintosh Toolbox Essentials, "File Information Record") */
#define FLAG_CUSTOM 0x0400

/* The entry of its icon file stands before each file and drawer that gets one (a program that deletes a listing's names one by one, with the next in hand
 * already, finds both), unless the directory has one of that name. Where a directory holds icon
 * files of its own, a drawer without one that no Mac's Finder has placed stays without: an Amiga system on a Mac volume has such drawers (C, S, Libs). */
static int list_icons(struct vol *v, struct node *dir, struct ent **list)
{
	struct ent *head = *list, *e, *i, **pp, **infos = 0;
	u32 n = 0, k;
	int err = 0, cut = sys_shorticons();
	if (!v->ops->catalog || (v->opts & O_NOICONS)) return 0;
	for (k = 0; k < 2; k++) {                          /* the names that end in ".info": counted, then kept */
		if (k && (!n || !(infos = malloc(n * sizeof *infos)))) { err = n ? E_NOMEM : 0; break; }
		for (n = 0, e = head; e; e = e->next) {
			u32 l = (u32)strlen(e->name);
			if (l > 5 && ci_eq(e->name + l - 5, INFO)) { if (k) infos[n] = e; n++; }
		}
	}
	v->noinfo = n || err ? 0 : dir->id;
	if (!err) err = seen_new(v, dir->id);
#define WANTED(e) (icon_wanted(v, e) && !(n && (e)->isdir && !((e)->fflags & FLAG_INITED)))
	for (e = head; e && !err; e = e->next) if (e->isdir && !(e->fflags & FLAG_CUSTOM) && WANTED(e)) {
		const u8 *b;
		err = sys_drawer(1, &b, &k);
		break;
	}
	for (pp = list; (e = *pp) && !err; pp = &e->next) {
		if (!WANTED(e)) continue;
		icons_seen(v, dir, e);
		if (!(i = malloc(sizeof *i))) { err = E_NOMEM; break; }
		*i = *e;
		if ((err = icon_ent(i))) { free(i); break; }
		for (k = 0; k < n && !ci_eq(infos[k]->name, i->name); k++) ;
		if (k < n) { free(i); continue; }
		if (cut && strlen(e->name) > ICON_NAME) {
			struct ent *o;
			char name[ICON_NAME + 1];
			u32 t = ICON_NAME, no = 1;
			memcpy(name, e->name, ICON_NAME);
			do {
				while (t && name[t - 1] == ' ') t--;
				name[t] = 0;
				if (no > 1) snprintf(name + t, 6, "~%u", no);
				for (o = head; o && !ci_eq(o->name, name); o = o->next) ;
				if (t > ICON_NAME - 4) t = ICON_NAME - 4;
			} while ((o || !seen_real(v, dir->id, name, 0)) && ++no < 1000);
			err = seen_add(v, e, name);
			strcpy(i->name, name); strcat(i->name, INFO);
		} else err = seen_add(v, e, 0);
		i->next = e;
		*pp = i;
	}
	free(infos);
	return err;
}

/* Snapshot of a directory with the AmigaDOS attributes of every entry */
int vfs_list(struct node *dir, struct ent **list)
{
	struct vol *v = dir->vol;
	struct lst l;
	struct fsdb *db;
	struct ent *e;
	int err;
	*list = 0;
	if (!LIVE(v) || dir->gone) return E_NOTMOUNTED;
	if (!dir->isdir) return E_WRONGTYPE;
	l.head = 0; l.tail = &l.head; l.err = 0;
	err = v->ops->list(v, dir, list_add, &l);
	if (!err) err = l.err;
	if (err) { vfs_freelist(l.head); return err; }
	db = fsdb_get(v, dir);
	for (e = l.head; e; e = e->next) apply_meta(v, e, fsdb_by_nname(db, e->name));
	if ((err = list_icons(v, dir, &l.head))) { vfs_freelist(l.head); return err; }
	*list = l.head;
	return 0;
}

/* The last lock on a directory is given back: what its listing left behind goes */
void vfs_left(struct node *dir)
{
	if (dir->isdir && dir->vol->noinfo == dir->id) dir->vol->noinfo = 0;
	if (dir->isdir && dir->vol->seen && !seen_dir(dir->vol, dir->id)) seen_drop(dir->vol);
}

void vfs_freelist(struct ent *list)
{
	struct ent *nx;
	for (; list; list = nx) { nx = list->next; free(list); }
}

/* ---- files ---- */

int vfs_open(struct node *n, int write, struct ofile **of)
{
	struct vol *v = n->vol;
	struct ofile *f;
	struct ent e;
	int err;
	if (!LIVE(v) || n->gone) return E_NOTMOUNTED;
	if (n->isdir) return E_WRONGTYPE;
	if (write && !v->rw) return E_WRPROT;
	if (n->fork == FORK_ICON) e.prot = 0;
	else if ((err = vfs_stat(n, &e))) return err;
	if (e.prot & P_READ) return E_READPROT;
	if (write && (e.prot & P_WRITE)) return E_WRITEPROT;
	if (!(f = calloc(1, sizeof *f))) return E_NOMEM;
	if (n->fork == FORK_ICON) err = icon_make(n, &f->fh, &f->size);
	else err = v->ops->open(v, n, &f->fh);
	if (err) { if (n->fork == FORK_ICON) free(f->fh); free(f); return err; }
	f->n = node_ref(n);
	f->write = (u8)((e.prot & P_WRITE) || n->fork == FORK_ICON ? 0 : 1);
	*of = f;
	return 0;
}

s32 vfs_read(struct ofile *f, void *buf, u32 len, int *err)
{
	struct vol *v = f->n->vol;
	s32 n;
	*err = 0;
	if (!LIVE(v) || f->n->gone) { *err = E_NOTMOUNTED; return -1; }
	if (f->n->fork == FORK_ICON) {
		n = f->pos >= f->size ? 0 : len > f->size - f->pos ? (s32)(f->size - f->pos) : (s32)len;
		memcpy(buf, (u8 *)f->fh + f->pos, (u32)n);
	} else n = v->ops->read(v, f->n, f->fh, f->pos, buf, len, err);
	if (n > 0) f->pos += (u32)n;
	return n;
}

s32 vfs_write(struct ofile *f, const void *buf, u32 len, int *err)
{
	struct vol *v = f->n->vol;
	s32 n;
	*err = 0;
	if (!LIVE(v) || f->n->gone) { *err = E_NOTMOUNTED; return -1; }
	if (!v->rw) { *err = E_WRPROT; return -1; }
	if (!f->write) { *err = E_WRITEPROT; return -1; }
	if (len > 0x7FFFFFFF - f->pos) { *err = E_TOOLARGE; return -1; }
	v->dirty = 1;
	n = v->ops->write(v, f->n, f->fh, f->pos, buf, len, err);
	if (n > 0) { f->pos += (u32)n; f->changed = 1; }
	return n;
}

int vfs_size(struct ofile *f, u32 *size)
{
	struct ent e;
	int err;
	if (!LIVE(f->n->vol) || f->n->gone) return E_NOTMOUNTED;
	if (f->n->fork == FORK_ICON) { *size = f->size; return 0; }
	memset(&e, 0, sizeof e);
	if ((err = f->n->vol->ops->stat(f->n->vol, f->n, &e))) return err;
	*size = f->n->fork ? e.rsize : e.size;
	return 0;
}

int vfs_setsize(struct ofile *f, u32 size)
{
	struct vol *v = f->n->vol;
	int err;
	if (!LIVE(v) || f->n->gone) return E_NOTMOUNTED;
	if (!v->rw) return E_WRPROT;
	if (!f->write) return E_WRITEPROT;
	if (size > 0x7FFFFFFF) return E_TOOLARGE;
	v->dirty = 1;
	if (!(err = v->ops->setsize(v, f->n, f->fh, size))) f->changed = 1;
	return err;
}

/* Closes a file; a written file loses its archive bit, as on the Amiga filesystems */
void vfs_close(struct ofile *f)
{
	struct node *n = f->n;
	struct vol *v = n->vol;
	if (n->fork == FORK_ICON) free(f->fh);
	else if (LIVE(v) && !n->gone) {
		v->ops->close(v, n, f->fh);
		if (f->changed && n->parent && !n->parent->gone) {
			struct fsdb *db = fsdb_get(v, n->parent);
			char base[108];
			struct fsrec *r;
			strcpy(base, n->name);
			if (n->fork) base[strlen(base) - 5] = 0;
			if ((r = fsdb_by_aname(db, base)) && (r->mode & P_ARCHIVE)) { r->mode &= ~(u32)P_ARCHIVE; fsdb_write(v, n->parent, db, r); }
		}
	}
	node_put(n);
	free(f);
}

static int writable_dir(struct node *dir)
{
	struct vol *v = dir->vol;
	if (!LIVE(v) || dir->gone) return E_NOTMOUNTED;
	if (!dir->isdir) return E_WRONGTYPE;
	if (!v->rw) return E_WRPROT;
	v->noinfo = v->base.id = 0;                       /* a change follows */
	seen_drop(v);
	return 0;
}

/* A file made new: an existing file is emptied and loses its protection bits and comment (the Amiga
 * filesystems replace it by a new file) */
int vfs_create(struct node *dir, const char *leaf, struct node **out)
{
	struct vol *v = dir->vol;
	struct ent e;
	struct node *n;
	int err;
	if ((err = writable_dir(dir))) return err;
	if (!*leaf || ci_eq(leaf, FSDB_NAME)) return E_BADNAME;
	err = lookup_ent(v, dir, leaf, &e, LK_META | (v->ops->settype ? LK_NEWFORK : 0));
	if (!err && e.fork == FORK_ICON) err = E_NOTFOUND;
	if (err && err != E_NOTFOUND) return err;
	if (!err) {
		void *fh = 0;
		if (e.isdir) return E_WRONGTYPE;
		if (e.prot & P_WRITE) return E_WRITEPROT;
		if (e.prot & P_DELETE) return E_DELPROT;
		if ((n = node_find(v, e.id, e.fork)) && (n->shared || n->excl)) return E_INUSE;
		if (!(n = node_get(v, dir, &e))) return E_NOMEM;
		v->dirty = 1;
		if (!(err = v->ops->open(v, n, &fh))) {
			err = v->ops->setsize(v, n, fh, 0);
			v->ops->close(v, n, fh);
		}
		if (!err && !e.fork && e.hasmeta) {
			struct fsdb *db = fsdb_get(v, dir);
			struct fsrec *r = fsdb_by_aname(db, e.name);
			if (r) { r->mode = 0; r->comment[0] = 0; err = fsdb_write(v, dir, db, r); }
		}
		if (err) { node_put(n); return err; }
		*out = n;
		return 0;
	}
	v->dirty = 1;
	fsdb_stale(v, dir, leaf);
	if ((err = v->ops->create(v, dir, leaf, 0, &e))) return err;
	if (!(*out = node_get(v, dir, &e))) return E_NOMEM;
	return 0;
}

int vfs_mkdir(struct node *dir, const char *leaf, struct node **out)
{
	struct vol *v = dir->vol;
	struct ent e;
	int err;
	if ((err = writable_dir(dir))) return err;
	if (!*leaf || ci_eq(leaf, FSDB_NAME)) return E_BADNAME;
	err = lookup_ent(v, dir, leaf, &e, 0);
	if (!err && e.fork == FORK_ICON) err = E_NOTFOUND;
	if (!err) return E_EXISTS;
	if (err != E_NOTFOUND) return err;
	v->dirty = 1;
	fsdb_stale(v, dir, leaf);
	if ((err = v->ops->create(v, dir, leaf, 1, &e))) return err;
	if (!(*out = node_get(v, dir, &e))) return E_NOMEM;
	return 0;
}

struct cnt { int n; struct ent meta; int havemeta; };

static int count_add(void *ctx, const struct ent *e)
{
	struct cnt *c = ctx;
	if (ci_eq(e->name, FSDB_NAME)) { c->meta = *e; c->havemeta = 1; }
	else c->n++;
	return 0;
}

int vfs_delete(struct node *dir, const char *leaf)
{
	struct vol *v = dir->vol;
	struct ent e;
	struct node *n;
	struct fsdb *db;
	struct fsrec *r;
	int err;
	if ((err = writable_dir(dir))) return err;
	if ((err = lookup_ent(v, dir, leaf, &e, LK_META))) return err;
	if (e.fork == FORK_ICON) return 0;                 /* a made icon goes with its file */
	if (e.prot & P_DELETE) return E_DELPROT;
	if ((n = node_find(v, e.id, e.fork)) && (n->shared || n->excl || n->refs > 0)) return E_INUSE;
	if (!e.fork && (n = node_find(v, e.id, 1)) && n->refs > 0) return E_INUSE;
	v->dirty = 1;
	if (e.fork) {                                      /* a resource fork is deleted by emptying it */
		void *fh = 0;
		if (!(n = node_get(v, dir, &e))) return E_NOMEM;
		if (!(err = v->ops->open(v, n, &fh))) { err = v->ops->setsize(v, n, fh, 0); v->ops->close(v, n, fh); }
		node_put(n);
		return err;
	}
	if (e.isdir) {
		struct cnt c;
		c.n = 0; c.havemeta = 0;
		if (!(n = node_get(v, dir, &e))) return E_NOMEM;
		err = v->ops->list(v, n, count_add, &c);
		if (!err && c.n) err = E_NOTEMPTY;
		if (!err && c.havemeta) err = v->ops->remove(v, n, &c.meta);
		fsdb_forget(v, e.id);
		node_put(n);
		if (err) return err;
	}
	if ((err = v->ops->remove(v, dir, &e))) return err;
	db = fsdb_get(v, dir);
	if ((r = fsdb_by_aname(db, e.name))) fsdb_clear(v, dir, db, r);
	return 0;
}

int vfs_rename(struct node *dir, const char *leaf, struct node *ndir, const char *nleaf)
{
	struct vol *v = dir->vol;
	struct ent e, d, ne;
	struct node *n;
	struct fsdb *db;
	struct fsrec *r;
	u32 mode;
	char comment[80];
	int err, fork, two;
	if ((err = writable_dir(dir)) || (err = writable_dir(ndir))) return err;
	if (ndir->vol != v) return 215;                    /* ERROR_RENAME_ACROSS_DEVICES */
	if (!*nleaf || ci_eq(nleaf, FSDB_NAME) || strlen(nleaf) >= sizeof ne.name) return E_BADNAME;
	if ((err = lookup_ent(v, dir, leaf, &e, LK_META))) return err;
	if (e.fork) return E_WRONGTYPE;
	err = lookup_ent(v, ndir, nleaf, &d, 0);
	if (!err && d.fork == FORK_ICON) err = E_NOTFOUND;
	if (err && err != E_NOTFOUND) return err;
	if (!err && (d.id != e.id || d.fork)) return E_EXISTS;
	if (e.isdir) for (n = ndir; n; n = n->parent) if (n->id == e.id) return E_INUSE;
	v->dirty = 1;
	/* The attributes are there under both names while the object moves, so power that goes at any time leaves it
	 * with them: a second record is written first, the object moves when that is on the medium, and the old
	 * record goes when the move is. Names that differ in the case of letters only share one record. Within one
	 * directory of a volume without room for a second record the one there is rewritten after the move. */
	db = fsdb_get(v, dir);
	r = fsdb_by_aname(db, e.name);
	mode = r ? r->mode : 0;
	comment[0] = 0;
	if (r) strcpy(comment, r->comment);
	two = r && (ndir->id != dir->id || !ci_eq(e.name, nleaf));
	if (err == E_NOTFOUND) fsdb_stale(v, ndir, nleaf);
	if (two) {
		struct fsdb *nd = fsdb_get(v, ndir);
		struct fsrec *nr;
		if (!nd) return E_IO;
		if (!(nr = fsdb_add(nd, nleaf, nleaf, mode))) return E_NOMEM;
		strcpy(nr->comment, comment);
		if (!(err = fsdb_write(v, ndir, nd, nr))) err = v->ops->order(v);
		if (err == E_FULL && ndir->id == dir->id) two = err = 0;
		if (err) return err;
	}
	memset(&ne, 0, sizeof ne);
	if ((err = v->ops->rename(v, dir, &e, ndir, nleaf, &ne))) {
		if (two) fsdb_stale(v, ndir, nleaf);
		return err;
	}
	for (fork = 0; fork <= FORK_ICON; fork++) if ((n = node_find(v, e.id, fork))) {
		strcpy(n->name, ne.name);
		if (fork) strcat(n->name, fork == 1 ? RSRC : INFO);
		memcpy(n->key, ne.key, sizeof n->key);
		n->p1 = ne.p1; n->p2 = ne.p2;
		if (n->parent != ndir) { struct node *old = n->parent; n->parent = node_ref(ndir); node_put(old); }
	}
	if (r) {
		if (two) {
			struct fsdb *nd = fsdb_get(v, ndir);
			struct fsrec *nr = fsdb_by_aname(nd, nleaf);
			if (nr && strcmp(nr->nname, ne.name)) {       /* the volume holds the name otherwise than given */
				strcpy(nr->aname, ne.name); strcpy(nr->nname, ne.name);
				fsdb_write(v, ndir, nd, nr);
			}
			if ((err = v->ops->order(v))) return err;
		}
		db = fsdb_get(v, dir);
		if ((r = fsdb_by_aname(db, e.name))) {
			if (two) fsdb_clear(v, dir, db, r);
			else { strcpy(r->aname, ne.name); strcpy(r->nname, ne.name); fsdb_write(v, dir, db, r); }
		}
	}
	return 0;
}

static int meta_rec(struct node *dir, const char *leaf, struct ent *e, struct fsdb **dbp, struct fsrec **rp)
{
	struct vol *v = dir->vol;
	int err;
	if ((err = writable_dir(dir))) return err;
	if ((err = lookup_ent(v, dir, leaf, e, LK_META))) return err;
	if (e->fork) { *rp = 0; return 0; }
	if (!(*dbp = fsdb_get(v, dir))) return E_IO;
	if (!(*rp = fsdb_by_aname(*dbp, e->name)) && !(*rp = fsdb_add(*dbp, e->name, e->name, e->prot))) return E_NOMEM;
	return 0;
}

int vfs_setprot(struct node *dir, const char *leaf, u32 prot)
{
	struct ent e;
	struct fsdb *db = 0;
	struct fsrec *r;
	int err;
	if ((err = meta_rec(dir, leaf, &e, &db, &r)) || !r) return err;
	r->mode = prot;
	dir->vol->dirty = 1;
	return fsdb_write(dir->vol, dir, db, r);
}

int vfs_setcomment(struct node *dir, const char *leaf, const char *comment)
{
	struct vol *v = dir->vol;
	struct ent e;
	struct fsdb *db = 0;
	struct fsrec *r;
	int err;
	if (strlen(comment) > 79) return E_COMMENT;
	if ((err = meta_rec(dir, leaf, &e, &db, &r)) || !r) return err;
	v->dirty = 1;
	if (!e.isdir && strlen(comment) == 9 && comment[4] == '/' && v->ops->settype) {
		char m[10];
		if (latin_to_mac(comment, m, 9)) return E_BADNAME;
		if ((err = v->ops->settype(v, dir, &e, ((u32)(u8)m[0] << 24) | ((u32)(u8)m[1] << 16) | ((u32)(u8)m[2] << 8) | (u8)m[3],
		                           ((u32)(u8)m[5] << 24) | ((u32)(u8)m[6] << 16) | ((u32)(u8)m[7] << 8) | (u8)m[8]))) return err;
		comment = "";
	}
	strcpy(r->comment, comment);
	if (r->fresh && !*comment) r->mode = 0;            /* nothing the volume does not hold itself */
	return fsdb_write(v, dir, db, r);
}

int vfs_setdate(struct node *dir, const char *leaf, u32 mtime)
{
	struct vol *v = dir->vol;
	struct ent e;
	int err;
	if ((err = writable_dir(dir))) return err;
	if ((err = lookup_ent(v, dir, leaf, &e, 0))) return err;
	if (e.fork == FORK_ICON) return 0;
	v->dirty = 1;
	return v->ops->setdate(v, dir, &e, mtime);
}

int vfs_info(struct vol *v, u32 *total, u32 *used, u32 *bsize)
{
	if (!LIVE(v)) return E_NOTMOUNTED;
	return v->ops->info(v, total, used, bsize);
}

int vfs_relabel(struct vol *v, const char *name)
{
	int err;
	if (!LIVE(v)) return E_NOTMOUNTED;
	if (!v->rw || !v->ops->relabel) return E_WRPROT;
	v->dirty = 1;
	if ((err = v->ops->relabel(v, name))) return err;
	strncpy(v->name, name, sizeof v->name - 1);
	return 0;
}

/* A volume that a failed write has made read only keeps what is not written: every flush says so until it is
 * mounted again */
int vol_flush(struct vol *v)
{
	int err = 0;
	if (LIVE(v) && v->dirty) { err = v->rw ? v->ops->flush(v) : E_IO; if (!err) v->dirty = 0; }
	return err;
}

/* ---- mount ---- */

/* The words of the RO_ reasons, for the console and the packet side's requester: lines of at most 52 characters, which fit a
 * screen of 512 dots in the system's font */
#define RO_CHECK "Disk First Aid or Disk Utility on the Macintosh\nchecks and repairs it. It is writable after that."
#define RO_BACKUP "Possible causes: disk faulty or write protected.\nThe volume is to be backed up, then checked with\nDisk First Aid or Disk Utility."
const struct rotext ro_text[RO_COUNT] = {
	[RO_NONE]       = { "", "" },
	[RO_OPTION]     = { "no WRITE option in its mount entry", "Writable from the next start on with the word WRITE\nin the Control line of its entry in DEVS:DOSDrivers." },
	[RO_DEVICE]     = { "disk write protected", "Writable without the write protection." },
	[RO_NOWRITER]   = { "writing on HFS+ volumes not installed", "Writable from the next start on with the extra\n\"Writing on HFS+ Volumes\" of the install CD." },
	[RO_OTHERBUILD] = { "the extra that writes HFS+ is of another version", "The extras \"CD and Macintosh Volumes\" and \"Writing\non HFS+ Volumes\" are to be installed from one CD." },
	[RO_LOCKED]     = { "volume locked", "Writable once it is unlocked on the Macintosh." },
	[RO_UNCLEAN]    = { "not unmounted cleanly", RO_CHECK },
	[RO_FAULTS]     = { "faults in the volume, not unmounted", RO_CHECK },
	[RO_JOURNAL]    = { "unfinished changes in its journal", RO_CHECK },
	[RO_NOJOURNAL]  = { "its journal is not set up", "The Macintosh sets it up when it mounts the volume." },
	[RO_VERSION]    = { "unknown version of its format", "Its files can be read and copied." },
	[RO_NUMBERS]    = { "its file numbers are used up", "Its files can be copied to a new volume." },
	[RO_HEADER]     = { "its volume header is damaged", RO_CHECK },
	[RO_SECOND]     = { "its two volume headers differ", RO_CHECK },
	[RO_CATALOG]    = { "unknown format of its catalog", RO_CHECK },
	[RO_WRITE]      = { "a change could not be written", RO_BACKUP },
	[RO_MEMORY]     = { "not enough free memory", "Writable after the next start with more free memory." },
	[RO_READ]       = { "a part of it could not be read", RO_BACKUP },
};

static u32 be32(const u8 *p) { return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | p[3]; }

/* The HFS or HFS+ volume of the medium (Inside Macintosh: Devices, "Partition Map Entry"): the part-th
 * Apple_HFS or Apple_HFSX entry of the partition map, whose entries are 512 bytes apart or, on a CD-ROM mastered for
 * 2048-byte blocks, 2048 bytes apart; without a map the whole medium. */
static void find_part(struct vol *v)
{
	u8 b[512];
	u32 k, nmap = 1, mu = 1;
	int seen = 0;
	v->pstart = 0; v->pcount = v->dev->nblk;
	if (dev_rw(v, 0, 1, 1, b)) return;
	if (!(b[0] == 'P' && b[1] == 'M')) {
		if (dev_rw(v, 0, 4, 1, b) || !(b[0] == 'P' && b[1] == 'M')) return;
		mu = 4;
	}
	for (k = 1; k <= nmap && k < 64; k++) {
		if (dev_rw(v, 0, k * mu, 1, b) || b[0] != 'P' || b[1] != 'M') break;
		nmap = be32(b + 4);
		if (!strncmp((char *)b + 48, "Apple_HFS", 9) && (!b[57] || (b[57] == 'X' && !b[58])) && ++seen == v->part) {
			v->pstart = be32(b + 8) * mu; v->pcount = be32(b + 12) * mu;
			return;
		}
	}
	v->pcount = 0;                                     /* a map without that partition */
}

/* Whether the medium holds a volume of a back end in a load file of its own, so it is loaded only for one:
 * HFS+ by the volume header at byte 1024 of the volume, signature 'H+' or 'HX', or an HFS wrapper ('BD')
 * with drEmbedSigWord 'H+' at offset $7C (TN1150, "Volume Header"; the test of be_hfsp.c p_mount); ISO 9660
 * by a volume descriptor at sector 16, "CD001" at byte 1 and a type other than the set terminator 255
 * (ECMA-119 8; be_iso.c i_mount then looks for the primary one) */
static int be_seen(struct vol *v, int kind)
{
	u8 b[512];
	if (kind == BE_ISO) return !vol_read(v, 16 * 2048, 6, b) && !memcmp(b + 1, "CD001", 5) && b[0] != 255;
	if (v->pcount < 6 || dev_rw(v, 0, v->pstart + 2, 1, b)) return 0;
	return (b[0] == 'H' && (b[1] == '+' || b[1] == 'X')) || (b[0] == 'B' && b[1] == 'D' && b[0x7C] == 'H' && b[0x7D] == '+');
}

int vol_mount(struct vol *v)
{
	static const u8 iso_first[] = { BE_ISO, BE_HFS, BE_HFSP }, hfs_first[] = { BE_HFS, BE_HFSP, BE_ISO };
	const u8 *order = (v->opts & O_HFSFIRST) ? hfs_first : iso_first;
	const struct fsops *ops = 0;
	struct ent root;
	struct node *n;
	int i, k = BE_HFS, err;
	v->ops = 0; v->root = 0; v->rw = 0; v->why = RO_NONE; v->dirty = 0; v->be = BE_HFS;
	find_part(v);
	for (i = 0; i < 3; i++) {
		k = order[i];
		if (k != BE_ISO && !v->pcount) continue;
		if (k == BE_HFS) ops = &hfs_ops;
		else if (!be_seen(v, k) || !(ops = be_get(v, k))) continue;   /* a load file not there: the next back end */
		memset(&root, 0, sizeof root);
		if (!(err = ops->mount(v, &root))) break;
		if (k != BE_HFS) be_put(k);
		if (err != E_NOTDOS) return err;
		v->why = RO_NONE;
	}
	if (i == 3) return E_NOTDOS;
	v->ops = ops;
	v->be = k;
	/* nodes kept by locks since the volume left the drive name the same objects again (the packet side
	 * mounts into the old structure only when name and creation date are the same) */
	for (n = v->nodes; n; n = n->next) n->gone = 0;
	root.isdir = 1;
	if (!(v->root = node_get(v, 0, &root))) { vol_unmount(v); return E_NOMEM; }
	if (v->why >= RO_OTHERBUILD) {
		char t[160];
		snprintf(t, sizeof t, "Not writable: %s (%s)", v->name, ro_text[v->why].why);
		sys_log(t);
	}
	return 0;
}

/* Leaves the volume: written data flushed, the back end closed. Nodes still referred to stay, marked gone,
 * until their last reference goes. */
void vol_unmount(struct vol *v)
{
	struct node *n;
	int i;
	if (LIVE(v)) {
		vol_flush(v);
		v->ops->unmount(v);
		if (v->be != BE_HFS) be_put(v->be);
	}
	v->ops = 0; v->be = BE_HFS;
	for (n = v->nodes; n; n = n->next) n->gone = 1;
	for (i = 0; i < NFSDB; i++) fsdb_drop(&v->fsdb[i]);
	v->nexact = v->exact_next = 0;
	icons_free(v);
	seen_drop(v);
	v->noinfo = v->base.id = 0;
	for (i = 0; i < NCHUNK; i++) { free(v->ch[i].buf); v->ch[i].buf = 0; }
	if (v->root) { n = v->root; v->root = 0; node_put(n); }
}
