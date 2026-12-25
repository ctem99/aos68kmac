/* Writing on HFS+ volumes: B-trees, allocation, forks and the catalog, on the volume the reader (hfsplus/)
 * has open. On-disk structures: Apple TN1150 "HFS Plus Volume Format"; field offsets: xnu
 * bsd/hfs/hfs_format.h. All fields are taken and stored byte by byte: the medium is big endian, the host may
 * be either.
 *
 * Changes are made in a cache of B-tree nodes and pieces of the allocation file and reach the medium in
 * flush(), in an order that leaves a volume the Mac's check can repair wherever it is cut off:
 *   0. before the first write: the volume header without the mark "cleanly unmounted";
 *   1. file data, at once, into blocks no record on the medium names;
 *   2. the allocation file with the newly used blocks;
 *   3. B-tree nodes: those that were free before, then a split leaf, other leaves (order(): by their keys, so that no
 *      object is without its thread while another thread is without its object), index nodes, header nodes; where a
 *      leaf is split or freed, the leaves that keep their first key and their neighbours come before all these;
 *   4. the allocation file with the freed blocks, which can be used again only from here on;
 *   5. the volume header with the counts and the clean mark, last.
 * The check rebuilds a damaged tree from all its leaf nodes, whether the tree's map names them or not, and
 * fails where a key stands in two of them (fsck_hfs SRebuildBTree.c, BTreeScanner.c). So a cycle from flush to
 * flush holds at most one split of a leaf, and nothing is inserted after a leaf lost its first record or
 * went away in the same cycle. A record that goes to another place takes several writes: cat_move(). The power can
 * go within the write of a node too: node_out(). */
#include <stdlib.h>
#include <string.h>
#include "hfspw.h"

#define g16 hw_g16
#define g32 hw_g32
#define p16 hw_p16
#define p32 hw_p32

#define MOVEMAX 0x800000u              /* a tree's file up to here is moved before it takes a ninth extent */
#define MAC_TO_AMIGA 2335305600u        /* seconds from 1904-01-01 to 1978-01-01 */
#define WRITER 0x614D6163u              /* 'aMac', lastMountedVersion: who wrote last (TN1150, "Volume Header") */

/* Volume header, at byte 1024 of the volume */
#define VH_SIG       0
#define VH_VERSION   2
#define VH_ATTR      4
#define VH_LASTMOUNT 8
#define VH_JOURNAL  12
#define VH_MODIFIED 20
#define VH_FILES    32
#define VH_FOLDERS  36
#define VH_BSIZE    40
#define VH_TOTAL    44
#define VH_FREE     48
#define VH_NEXT     52
#define VH_NEXTID   64
#define VH_WRITES   68
#define VH_ENCODINGS 72                 /* u64, bit n: text encoding n is used */
#define VH_ALLOC   112                  /* fork data of the special files */
#define VH_EXTENTS 192
#define VH_CATALOG 272
#define VH_ATTRS   352
#define VA_HWLOCK      0x00000080u
#define VA_UNMOUNTED   0x00000100u
#define VA_INCONSISTENT 0x00000800u
#define VA_REUSED      0x00001000u
#define VA_JOURNALED   0x00002000u
#define VA_BIT14       0x00004000u
#define VA_SWLOCK      0x00008000u

/* Fork data */
#define FD_SIZE   0
#define FD_CLUMP  8
#define FD_BLOCKS 12
#define FD_EXT    16
#define FD_LEN    80

/* Node descriptor, header record (behind it at 14), map record of the header node */
#define ND_FLINK  0
#define ND_BLINK  4
#define ND_KIND   8
#define ND_HEIGHT 9
#define ND_NREC  10
#define ND_LEN   14
#define K_LEAF 0xFF
#define K_INDEX 0
#define K_HEADER 1
#define K_MAP 2
#define HR(x) (ND_LEN + (x))
#define HR_DEPTH   HR(0)
#define HR_ROOT    HR(2)
#define HR_RECS    HR(6)
#define HR_FIRST   HR(10)
#define HR_LAST    HR(14)
#define HR_NSIZE   HR(18)
#define HR_MAXKEY  HR(20)
#define HR_TOTAL   HR(22)
#define HR_FREE    HR(26)
#define HR_CLUMP   HR(32)
#define HR_ATTR    HR(38)
#define HMAP       248                  /* 14 + 106 + 128 */

#define ID_EXTENTS 3
#define ID_CATALOG 4
#define ID_ALLOC   6
#define ID_ATTRS   8
#define ID_USER   16
/* The reader compares node IDs as differences of 32 bits, right below 2^31 only (libhfs.c
 * hfslib_compare_catalog_keys_cf) */
#define ID_MAX 0x7FFFFFFFu
#define MAXVALENCE 32767                /* TN1150, "Catalog Folder Records": Mac OS takes no more */
#define MAXFILE 0x7FFFFFFFu             /* AmigaDOS sizes are signed 32 bits */

#define CRF_THREAD   0x02
#define CRF_ATTRS    0x04
#define CRF_SUBCOUNT 0x10
#define CRF_LINKED   0x20
#define CRF_CHILDLINK 0x40
#define BSD_COMPRESSED 0x20             /* UF_COMPRESSED, sys/stat.h */

#define MAXDEPTH 16
#define KEYMAX 520
#define RECMAX (KEYMAX + 522)
#define PIECE 4096                      /* piece of the allocation file, 32768 blocks */
#define NPIECE 8
#define AHEAD 65536                     /* bytes a growing file gets beyond its need while it is open */
#define ZEROS 16384

struct ext { u32 start, count, fb; };   /* fb: the fork's block at which it begins */
struct xl { struct ext *e; u32 n, cap, blocks; };

struct tree;
struct cnode {
	struct cnode *next;
	struct tree *t;
	u32 num;
	u64 off;                        /* place in the volume when the node lies in one piece */
	u8 whole, dirty;
	u8 fresh;                       /* free on the medium */
	u8 freed;                       /* freed in this cycle: 1 a leaf, 2 an index node */
	u8 split;                       /* a leaf whose upper records are in a fresh one too: written next after that */
	u8 lost;                        /* a leaf without its first record; the index gets the new first key when the leaf is written */
	u8 moved;                       /* a leaf with another first key or neighbour: the index or the links on the medium do not fit it */
	u8 *buf;
};
struct tree {
	struct hw *w;
	u32 id, vhoff;
	struct xl x;
	u8 *hdr, *tmp;                  /* the header node; a node's old content during a split */
	int on, hdirty, hchg, rchg, var;        /* var: index keys as long as their keyLength says; rchg: the reader's copy of the header is behind */
	u32 nsize, maxkey, clump;
	u32 depth, root, recs, first, last, total, nfree;
	u32 mapbits, hint;              /* nodes the map records cover; where the search for a free one begins */
	u32 nfreed;
	u32 spare;                      /* a free node that has held a copy of a leaf since the last clean flush */
	u32 mroot;                      /* the root the header on the medium names */
	u8 held;                        /* it still does: before the tree needs building anew the copy has to go */
	int (*cmp)(struct tree *t, const u8 *a, const u8 *b);
};
struct piece { struct piece *next; u32 k; int dirty; u8 buf[PIECE]; };
struct hwfork {
	struct hwfork *next;
	struct hw *w;
	struct xl x;
	u64 size;
	u32 cnid, chg, mtime;           /* chg: first extent changed since the record was written */
	int refs, rsrc, dirty, touch, ro;
	int busy;                       /* it is getting blocks: what it has beyond its size stays */
	int grown;                      /* it got blocks: what others gave it beyond its size stays with a fork only read */
};
struct hw {
	struct vol *v;
	hfs_volume *hv;
	u64 base, alt;                  /* byte of the medium at which the volume begins; its second header, from there */
	u32 bs, bshift, total;
	u8 vh[512];
	int clean, mounted, dead, dropped, mut, structural, lostfirst, err, hfsx, reclaim;
	u32 longer;                     /* bytes index nodes can still need for the first keys of those leaves (cnode.lost) */
	int late;                       /* a leaf that loses its first record is only marked so */
	int moving;                     /* a record changes its place within a leaf: no flush before the old one is out */
	int dir;                        /* the order of the changed leaves: 1 from the last key to the first, -1 the other way */
	struct tree tr[3];              /* in the order they are written: extents, attributes, catalog */
	struct xl ax;                   /* the allocation file */
	struct cnode *nodes;
	struct piece *pieces;
	struct ext *pend;               /* blocks to be freed at the end of the next flush */
	u32 npend, pendcap;
	struct hwfork *forks;
	u8 *zero;
	hfs_catalog_key_t ka, kb;
};
#define T_EXT(w) (&(w)->tr[0])
#define T_ATT(w) (&(w)->tr[1])
#define T_CAT(w) (&(w)->tr[2])

struct path { u32 node[MAXDEPTH]; int idx[MAXDEPTH]; };      /* [0] the leaf */

static int flush(struct hw *w, int clean);
static int fork_trim(struct hwfork *f, u32 blocks);
static int ovf_out(struct hw *w, const struct xl *x, int rsrc, u32 id, u32 g);

static u32 blocks_for(struct hw *w, u64 size) { return (u32)((size + w->bs - 1) >> w->bshift); }
static u32 now(struct hw *w) { return sys_time() - (u32)w->v->gmtoff + MAC_TO_AMIGA; }

static int die(struct hw *w)
{
	if (!w->dead) {
		w->dead = 1;
		w->v->rw = 0;
		sys_log("hfs+: a change could not be finished, the volume is read only from here on");
	}
	return w->err ? w->err : E_IO;
}

/* ---- the medium ---- */

static int mr(struct hw *w, u64 off, u32 len, void *buf)
{
	if (!vol_read(w->v, w->base + off, len, buf)) return 0;
	return w->err = E_IO;
}

static int mw(struct hw *w, u64 off, u32 len, const void *buf)
{
	if (w->dead) return E_WRPROT;
	if (w->clean) {
		p32(w->vh + VH_ATTR, g32(w->vh + VH_ATTR) & ~VA_UNMOUNTED);
		if (!w->mounted) {
			p32(w->vh + VH_LASTMOUNT, WRITER);
			p32(w->vh + VH_WRITES, g32(w->vh + VH_WRITES) + 1);
			w->mounted = 1;
		}
		w->clean = 0;
		if (vol_write(w->v, w->base + 1024, 512, w->vh)) { w->err = E_IO; return die(w); }
	}
	if (vol_write(w->v, w->base + off, len, buf)) { w->err = E_IO; return die(w); }
	return 0;
}

static int zero_out(struct hw *w, u64 off, u32 len)
{
	u32 k;
	int e;
	for (; len; len -= k, off += k) {
		k = len < ZEROS - ((u32)off & 511) ? len : ZEROS - ((u32)off & 511);
		if ((e = mw(w, off, k, w->zero))) return e;
	}
	return 0;
}

/* ---- extents of a fork ---- */

static int xl_room(struct hw *w, struct xl *x)
{
	struct ext *e;
	if (x->n < x->cap) return 0;
	if (!(e = realloc(x->e, (x->cap + 16) * sizeof *e))) return w->err = E_NOMEM;
	x->e = e;
	x->cap += 16;
	return 0;
}

/* the 8 extents at p: 0, or an extent that cannot be */
static int xl_take(struct hw *w, struct xl *x, const u8 *p, u32 want)
{
	int i, e;
	for (i = 0; i < 8 && x->blocks < want; i++, p += 8) {
		u32 s = g32(p), c = g32(p + 4);
		if (!c) break;
		if (s >= w->total || c > w->total - s || c > want - x->blocks) return w->err = E_IO;
		if ((e = xl_room(w, x))) return e;
		x->e[x->n].start = s; x->e[x->n].count = c; x->e[x->n].fb = x->blocks;
		x->n++;
		x->blocks += c;
	}
	return 0;
}

static void xl_put(const struct xl *x, u32 first, u8 *p)
{
	u32 i;
	for (i = first; i < first + 8; i++, p += 8) {
		p32(p, i < x->n ? x->e[i].start : 0);
		p32(p + 4, i < x->n ? x->e[i].count : 0);
	}
}

/* where the fork's block fb lies; *run: blocks in one piece from there */
static int xl_map(struct hw *w, const struct xl *x, u32 fb, u32 *vb, u32 *run)
{
	u32 lo = 0, hi = x->n, m;
	if (fb >= x->blocks) return w->err = E_IO;
	while (hi - lo > 1) { m = (lo + hi) / 2; if (x->e[m].fb <= fb) lo = m; else hi = m; }
	*vb = x->e[lo].start + (fb - x->e[lo].fb);
	*run = x->e[lo].count - (fb - x->e[lo].fb);
	return 0;
}

/* len bytes at pos of the fork, read, written or (buf 0) written with zeros */
static int xl_io(struct hw *w, const struct xl *x, u32 pos, u32 len, u8 *buf, int write)
{
	u32 vb, run, in, k;
	u64 off;
	int e;
	while (len) {
		in = pos & (w->bs - 1);
		if ((e = xl_map(w, x, pos >> w->bshift, &vb, &run))) return e;
		k = run >= (len >> w->bshift) + 2 ? len : (run << w->bshift) - in;
		if (k > len) k = len;
		off = (u64)vb * w->bs + in;
		e = !write ? mr(w, off, k, buf) : buf ? mw(w, off, k, buf) : zero_out(w, off, k);
		if (e) return e;
		pos += k; len -= k;
		if (buf) buf += k;
	}
	return 0;
}

/* ---- the node cache ---- */

/* the part of node num from byte done on that lies in one piece */
static int node_seg(struct tree *t, u32 num, u32 done, u64 *off, u32 *len)
{
	struct hw *w = t->w;
	u32 fb, in, vb, run;
	int e;
	if (t->nsize >= w->bs) { in = 0; fb = num * (t->nsize >> w->bshift); }
	else { u32 per = w->bs / t->nsize; fb = num / per; in = num % per * t->nsize; }
	in += done;
	fb += in >> w->bshift;
	in &= w->bs - 1;
	if ((e = xl_map(w, &t->x, fb, &vb, &run))) return e;
	*off = (u64)vb * w->bs + in;
	*len = t->nsize - done;
	if (run < (*len >> w->bshift) + 2 && (run << w->bshift) - in < *len) *len = (run << w->bshift) - in;
	return 0;
}

static int node_part(struct tree *t, u32 num, u8 *buf, u32 done, u32 end, int write)
{
	u32 len;
	u64 off;
	int e;
	for (; done < end; done += len) {
		if ((e = node_seg(t, num, done, &off, &len))) return e;
		if (len > end - done) len = end - done;
		if ((e = write ? mw(t->w, off, len, buf + done) : mr(t->w, off, len, buf + done))) return e;
	}
	return 0;
}

static int node_io(struct tree *t, u32 num, u8 *buf, int write) { return node_part(t, num, buf, 0, t->nsize, write); }

static u32 nrec(const u8 *b) { return g16(b + ND_NREC); }
static u32 roff(const struct tree *t, const u8 *b, u32 i) { return g16(b + t->nsize - 2 * (i + 1)); }
static void set_roff(const struct tree *t, u8 *b, u32 i, u32 v) { p16(b + t->nsize - 2 * (i + 1), v); }
static u8 *rec(const struct tree *t, u8 *b, u32 i) { return b + roff(t, b, i); }
static u32 reclen(const struct tree *t, const u8 *b, u32 i) { return roff(t, b, i + 1) - roff(t, b, i); }
/* bytes left for records and their offsets */
static u32 room(const struct tree *t, const u8 *b) { u32 n = nrec(b); return t->nsize - 2 * (n + 1) - roff(t, b, n); }
/* length of a record's key, its length field included */
static u32 keylen(const struct tree *t, const u8 *r, int index) { return 2 + (index && !t->var ? t->maxkey : g16(r)); }
static u8 *data(const u8 *r) { return (u8 *)r + 2 + g16(r); }                  /* of a leaf record */
static u32 child(const struct tree *t, u8 *b, u32 i) { u8 *r = rec(t, b, i); return g32(r + keylen(t, r, 1)); }

/* a node read from the medium is used only when every offset, key and link in it can be followed */
static int node_ok(const struct tree *t, u8 *b)
{
	u32 n = nrec(b), i, o, prev = ND_LEN, k, index = b[ND_KIND] == K_INDEX;
	if (b[ND_KIND] == K_MAP) return n == 1 && roff(t, b, 0) == ND_LEN && g32(b + ND_FLINK) < t->total;
	if (!index && b[ND_KIND] != K_LEAF) return 0;
	if (index ? b[ND_HEIGHT] < 2 || b[ND_HEIGHT] > t->depth : b[ND_HEIGHT] != 1) return 0;
	if (!n || 2 * (n + 1) + ND_LEN > t->nsize || roff(t, b, 0) != ND_LEN) return 0;
	if (g32(b + ND_FLINK) >= t->total || g32(b + ND_BLINK) >= t->total) return 0;
	for (i = 0; i < n; i++, prev = o) {
		o = roff(t, b, i + 1);
		if ((o & 1) || o > t->nsize - 2 * (n + 1) || o < prev + 8) return 0;
		k = g16(b + prev);
		if ((k & 1) || k < 6 || k > t->maxkey) return 0;
		k = keylen(t, b + prev, (int)index);
		if (index ? prev + k + 4 > o || !g32(b + prev + k) || g32(b + prev + k) >= t->total : prev + k + 2 > o) return 0;
	}
	return 1;
}

static struct cnode *node_new(struct tree *t, u32 num)
{
	struct hw *w = t->w;
	struct cnode *c = malloc(sizeof *c + t->nsize);
	u32 len;
	if (!c) { w->err = E_NOMEM; return 0; }
	memset(c, 0, sizeof *c);
	c->t = t; c->num = num; c->buf = (u8 *)(c + 1);
	if (node_seg(t, num, 0, &c->off, &len)) { free(c); return 0; }
	c->whole = len == t->nsize;
	c->next = w->nodes; w->nodes = c;
	return c;
}

static struct cnode *node_find(struct tree *t, u32 num)
{
	struct hw *w = t->w;
	struct cnode **pp, *c;
	for (pp = &w->nodes; (c = *pp); pp = &c->next) if (c->t == t && c->num == num) {
		*pp = c->next; c->next = w->nodes; w->nodes = c;       /* last used first */
		return c;
	}
	return 0;
}

/* Node num; 0 = not to be had, the reason in w->err. It stays where it is until the next cache_trim. */
static struct cnode *bt_node(struct tree *t, u32 num)
{
	struct hw *w = t->w;
	struct cnode *c;
	if (!num || num >= t->total) { w->err = E_IO; return 0; }
	if ((c = node_find(t, num))) {
		if (!c->freed && nrec(c->buf)) return c;
		w->err = E_IO;
		return 0;
	}
	if (!(c = node_new(t, num))) return 0;
	if (node_io(t, num, c->buf, 0) || !node_ok(t, c->buf)) {
		w->nodes = c->next;
		free(c);
		w->err = E_IO;
		return 0;
	}
	return c;
}

static void cache_trim(struct hw *w)
{
	struct cnode **pp, *c;
	u32 bytes = 0;
	int n = 0;
	for (pp = &w->nodes; (c = *pp);) {
		n++;
		bytes += c->t->nsize;
		if (!c->dirty && (n > 64 || (n > 16 && bytes > 262144))) { *pp = c->next; free(c); }
		else pp = &c->next;
	}
}

static void mark(struct cnode *c) { c->dirty = 1; }

/* ---- the header node ---- */

static void hdr_put(struct tree *t)
{
	u8 *h = t->hdr;
	if (!t->hchg) return;
	p16(h + HR_DEPTH, t->depth); p32(h + HR_ROOT, t->root); p32(h + HR_RECS, t->recs);
	p32(h + HR_FIRST, t->first); p32(h + HR_LAST, t->last);
	p32(h + HR_TOTAL, t->total); p32(h + HR_FREE, t->nfree);
	t->hchg = 0;
	t->hdirty = t->rchg = 1;
}

/* the piece of the node map with node num's bit; *base: the first node it stands for */
static u8 *map_at(struct tree *t, u32 num, u32 *base, u32 *bits, struct cnode **mc)
{
	u32 b = 0, n = (t->nsize - 256) * 8, link = g32(t->hdr + ND_FLINK);
	u8 *p = t->hdr + HMAP;
	*mc = 0;
	while (num - b >= n) {
		if (!link || !(*mc = bt_node(t, link))) return 0;
		if ((*mc)->buf[ND_KIND] != K_MAP) { t->w->err = E_IO; return 0; }
		b += n;
		n = (t->nsize - 20) * 8;
		p = (*mc)->buf + ND_LEN;
		link = g32((*mc)->buf + ND_FLINK);
	}
	*base = b; *bits = n;
	return p;
}

static void map_dirty(struct tree *t, struct cnode *mc) { if (mc) mark(mc); else t->hdirty = 1; }

/* A free node, empty, of the kind and height given. Nodes freed since the last flush are not taken: an
 * index node on the medium can still lead to them. */
static struct cnode *node_alloc(struct tree *t, int kind, int height)
{
	struct cnode *mc, *c;
	u32 base, bits, i, n, pass;
	u8 *p;
	for (pass = 0; pass < 2; pass++, t->hint = 1) for (n = t->hint ? t->hint : 1; n < t->total; n = base + bits) {
		if (!(p = map_at(t, n, &base, &bits, &mc))) return 0;
		for (i = n - base; i < bits && base + i < t->total; i++) {
			if (!(i & 7) && p[i >> 3] == 0xFF) { i += 7; continue; }
			if (p[i >> 3] & (0x80 >> (i & 7))) continue;
			n = base + i;
			c = node_find(t, n);
			if (c && c->freed) continue;
			if (!c && !(c = node_new(t, n))) return 0;
			p[i >> 3] |= (u8)(0x80 >> (i & 7));
			map_dirty(t, mc);
			t->nfree--; t->hchg = 1; t->hint = n + 1;
			memset(c->buf, 0, t->nsize);
			c->buf[ND_KIND] = (u8)kind;
			c->buf[ND_HEIGHT] = (u8)height;
			set_roff(t, c->buf, 0, ND_LEN);
			c->fresh = 1;
			mark(c);
			t->w->structural = 1;
			return c;
		}
	}
	t->w->err = E_IO;
	return 0;
}

/* free nodes are all zeros: fsck_hfs looks (SVerify2.c BTCheckUnusedNodes) */
static int node_free(struct tree *t, struct cnode *c)
{
	struct cnode *mc;
	u32 base, bits, i;
	u8 *p = map_at(t, c->num, &base, &bits, &mc);
	if (!p) return t->w->err;
	i = c->num - base;
	p[i >> 3] &= (u8)~(0x80 >> (i & 7));
	map_dirty(t, mc);
	c->freed = c->buf[ND_KIND] == K_LEAF ? 1 : 2;
	c->fresh = 0;
	memset(c->buf, 0, t->nsize);
	mark(c);
	t->nfree++; t->nfreed++; t->hchg = 1;
	if (c->num < t->hint) t->hint = c->num;
	t->w->structural = 1;
	return 0;
}

/* ---- keys ---- */

static int cmp32(u32 a, u32 b) { return a < b ? -1 : a > b; }

static void key_host(hfs_catalog_key_t *k, const u8 *r)
{
	u32 n = g16(r + 6), i;
	k->key_len = (u16)g16(r);
	k->parent_cnid = 0;
	if (n > 255) n = 255;
	k->name.length = (u16)n;
	for (i = 0; i < n; i++) k->name.unicode[i] = (u16)g16(r + 8 + 2 * i);
}

static int cmp_cat(struct tree *t, const u8 *a, const u8 *b)
{
	int c = cmp32(g32(a + 2), g32(b + 2));
	if (c) return c;
	key_host(&t->w->ka, a);
	key_host(&t->w->kb, b);
	return t->w->hv->keycmp(&t->w->ka, &t->w->kb);
}

/* fork type is looked at behind the file ID (fsck_hfs SKeyCompare.c CompareExtentKeysPlus) */
static int cmp_ext(struct tree *t, const u8 *a, const u8 *b)
{
	int c = cmp32(g32(a + 4), g32(b + 4));
	(void)t;
	if (!c) c = cmp32(a[2], b[2]);
	return c ? c : cmp32(g32(a + 8), g32(b + 8));
}

/* file ID, name character by character, its length, start block (SKeyCompare.c CompareAttributeKeys) */
static int cmp_att(struct tree *t, const u8 *a, const u8 *b)
{
	u32 na = g16(a + 12), nb = g16(b + 12), i, n = na < nb ? na : nb;
	int c = cmp32(g32(a + 4), g32(b + 4));
	(void)t;
	for (i = 0; !c && i < n; i++) c = cmp32(g16(a + 14 + 2 * i), g16(b + 14 + 2 * i));
	if (!c) c = cmp32(na, nb);
	return c ? c : cmp32(g32(a + 8), g32(b + 8));
}

static u32 key_cat(u8 *k, u32 parent, const u16 *name, u32 n)
{
	u32 i;
	p16(k, 6 + 2 * n); p32(k + 2, parent); p16(k + 6, n);
	for (i = 0; i < n; i++) p16(k + 8 + 2 * i, name[i]);
	return 8 + 2 * n;
}

static void key_ext(u8 *k, int rsrc, u32 id, u32 fb)
{
	p16(k, 10); k[2] = rsrc ? 0xFF : 0; k[3] = 0; p32(k + 4, id); p32(k + 8, fb);
}

/* ---- B-tree ---- */

/* The way to key, or to the place it would have. Every index key equals the first key of its child, so the
 * child to take is the last one whose key is not above. */
static int bt_find(struct tree *t, const u8 *key, struct path *p, int *exact)
{
	u32 num = t->root, lo, hi, m;
	struct cnode *c;
	int l, r, eq = 0;
	*exact = 0;
	p->node[0] = 0; p->idx[0] = 0;
	for (l = (int)t->depth - 1; l >= 0; l--) {
		if (!(c = bt_node(t, num))) return t->w->err;
		if (c->buf[ND_HEIGHT] != l + 1) return t->w->err = E_IO;
		for (lo = 0, hi = nrec(c->buf), eq = 0; lo < hi && !eq;) {
			m = (lo + hi) / 2;
			r = t->cmp(t, rec(t, c->buf, m), key);
			if (!r) { eq = 1; lo = m; } else if (r < 0) lo = m + 1; else hi = m;
		}
		if (l && !eq && lo) lo--;
		p->node[l] = num;
		p->idx[l] = (int)lo;
		if (l) num = child(t, c->buf, lo);
	}
	*exact = eq;
	return 0;
}

static void rec_in(struct tree *t, u8 *b, u32 i, const u8 *r, u32 len)
{
	u32 n = nrec(b), o = roff(t, b, i), j;
	memmove(b + o + len, b + o, roff(t, b, n) - o);
	for (j = n + 1; j > i; j--) set_roff(t, b, j, roff(t, b, j - 1) + len);
	memcpy(b + o, r, len);
	p16(b + ND_NREC, n + 1);
}

static void rec_out(struct tree *t, u8 *b, u32 i)
{
	u32 n = nrec(b), o = roff(t, b, i), len = reclen(t, b, i), j;
	memmove(b + o, b + o + len, roff(t, b, n) - o - len);
	for (j = i; j < n; j++) set_roff(t, b, j, roff(t, b, j + 1) - len);
	p16(b + ND_NREC, n - 1);
}

/* index record: the key of leaf or index record r, and the node it begins */
static u32 idx_rec(struct tree *t, u8 *out, const u8 *r, u32 num)
{
	u32 k = 2 + g16(r), len = t->var ? k : 2 + t->maxkey;
	memcpy(out, r, k);
	memset(out + k, 0, len - k);
	p32(out + len, num);
	return len + 4;
}

/* the index node of level l with the record of node num: the one the path names, or behind it after a split */
static struct cnode *parent_of(struct tree *t, struct path *p, int l, u32 num, u32 *i)
{
	u32 n = p->node[l], hop, j;
	struct cnode *c;
	for (hop = 0; hop < 4 && n; hop++) {
		if (!(c = bt_node(t, n))) return 0;
		for (j = 0; j < nrec(c->buf); j++) if (child(t, c->buf, j) == num) { p->node[l] = n; *i = j; return c; }
		n = g32(c->buf + ND_FLINK);
	}
	t->w->err = E_IO;
	return 0;
}

static int insert_at(struct tree *t, struct path *p, int l, u32 i, const u8 *r, u32 len);

/* the first key of node c of level l has changed: its index record gets it */
static int key_up(struct tree *t, struct path *p, int l, struct cnode *c)
{
	u8 buf[KEYMAX + 4];
	struct cnode *pc;
	const u8 *k = rec(t, c->buf, 0), *old;
	u32 i, len;
	if (l + 1 >= (int)t->depth) return 0;
	if (!(pc = parent_of(t, p, l + 1, c->num, &i))) return t->w->err;
	old = rec(t, pc->buf, i);
	if (g16(old) == g16(k) && !memcmp(old, k, 2 + g16(k))) return 0;
	c->moved = !l;
	len = idx_rec(t, buf, k, c->num);
	rec_out(t, pc->buf, i);
	return insert_at(t, p, l + 1, i, buf, len);
}

/* node r is new behind node c of level l: the index gets it, a new root where c was the root */
static int link_up(struct tree *t, struct path *p, int l, struct cnode *c, struct cnode *r)
{
	u8 buf[KEYMAX + 4];
	struct cnode *pc;
	u32 i, len;
	if (l + 1 >= (int)t->depth) {
		if (l + 2 > MAXDEPTH) return t->w->err = E_FULL;
		if (!(pc = node_alloc(t, K_INDEX, l + 2))) return t->w->err;
		len = idx_rec(t, buf, rec(t, c->buf, 0), c->num);
		rec_in(t, pc->buf, 0, buf, len);
		len = idx_rec(t, buf, rec(t, r->buf, 0), r->num);
		rec_in(t, pc->buf, 1, buf, len);
		t->root = p->node[l + 1] = pc->num;
		t->depth++; t->hchg = 1;
		return 0;
	}
	if (!(pc = parent_of(t, p, l + 1, c->num, &i))) return t->w->err;
	len = idx_rec(t, buf, rec(t, r->buf, 0), r->num);
	return insert_at(t, p, l + 1, i + 1, buf, len);
}

/* Record r becomes record i of the path's node of level l. A full node is split into itself and a new one
 * to its right, in the middle by bytes; a record behind the last of the tree's last leaf goes into the new
 * one with only the one before it, so that ascending keys fill the leaves. Alone it could be the thread of an object
 * whose record is not written yet: the check takes such a thread out, and fsck_hfs 753 gives up on the leaf
 * that this leaves empty. Without r the full node is only split, with room for len
 * bytes at the place of record i. */
static int insert_at(struct tree *t, struct path *p, int l, u32 i, const u8 *r, u32 len)
{
	struct cnode *c = node_find(t, p->node[l]), *nw, *s;     /* cached: the caller had it, perhaps left it empty */
	u32 n, j, m, sum, tot, cap = t->nsize - ND_LEN - 2, best = 0, bestd = 0;
	int e;
	if (!c || c->freed) return t->w->err = E_IO;
	mark(c);
	if (room(t, c->buf) >= len + 2) {
		rec_in(t, c->buf, i, r, len);
		return i ? 0 : key_up(t, p, l, c);
	}
	n = nrec(c->buf);
	memcpy(t->tmp, c->buf, t->nsize);
	tot = roff(t, t->tmp, n) - ND_LEN + 2 * n + len + 2;
	if (r && !l && i == n && !g32(c->buf + ND_FLINK)) best = n > 1 && reclen(t, t->tmp, n - 1) + len + 4 <= cap ? n - 1 : n;
	else for (sum = 0, m = 1; m <= n; m++) {                /* m records of the n + 1 stay */
		u32 d;
		j = m - 1;
		sum += 2 + (j < i ? reclen(t, t->tmp, j) : j == i ? len : reclen(t, t->tmp, j - 1));
		if (sum > cap || tot - sum > cap || (!r && m == i)) continue;      /* m == i without r: as m == i + 1, less what r needs */
		d = 2 * sum > tot ? 2 * sum - tot : tot - 2 * sum;
		if (!best || d < bestd) { best = m; bestd = d; }
	}
	if (!best) return t->w->err = E_IO;
	if (!(nw = node_alloc(t, c->buf[ND_KIND], c->buf[ND_HEIGHT]))) return t->w->err;
	c->split = !l;
	p16(c->buf + ND_NREC, 0);
	set_roff(t, c->buf, 0, ND_LEN);
	for (j = 0; j <= n; j++) {
		struct cnode *to = j < best ? c : nw;
		if (j == i) { if (r) rec_in(t, to->buf, nrec(to->buf), r, len); }
		else { m = j < i ? j : j - 1; rec_in(t, to->buf, nrec(to->buf), rec(t, t->tmp, m), reclen(t, t->tmp, m)); }
	}
	memcpy(nw->buf + ND_FLINK, c->buf + ND_FLINK, 4);
	p32(nw->buf + ND_BLINK, c->num);
	p32(c->buf + ND_FLINK, nw->num);
	if (g32(nw->buf + ND_FLINK)) {
		if (!(s = bt_node(t, g32(nw->buf + ND_FLINK)))) return t->w->err;
		p32(s->buf + ND_BLINK, nw->num);
		s->moved = !l;
		mark(s);
	} else if (!l) { t->last = nw->num; t->hchg = 1; }
	if (!i && r && (e = key_up(t, p, l, c))) return e;
	return link_up(t, p, l, c, nw);
}

/* Record i of the path's node of level l goes; a node left empty goes too, with its index record. Nodes
 * partly filled are not joined: cut off between the two, their records would stand in both. */
static int remove_at(struct tree *t, struct path *p, int l, u32 i)
{
	struct cnode *c = bt_node(t, p->node[l]), *s;
	u32 f, b, num;
	int e;
	if (!c) return t->w->err;
	rec_out(t, c->buf, i);
	mark(c);
	if (nrec(c->buf)) {
		if (!i && !l && t->w->late) { c->lost = 1; return 0; }
		return i ? 0 : key_up(t, p, l, c);
	}
	f = g32(c->buf + ND_FLINK); b = g32(c->buf + ND_BLINK); num = c->num;
	if (b) { if (!(s = bt_node(t, b))) return t->w->err; p32(s->buf + ND_FLINK, f); s->moved = !l; mark(s); }
	if (f) { if (!(s = bt_node(t, f))) return t->w->err; p32(s->buf + ND_BLINK, b); s->moved = !l; mark(s); }
	if (!l) {
		if (t->first == num) t->first = f;
		if (t->last == num) t->last = b;
	}
	if ((e = node_free(t, c))) return e;
	if (l + 1 >= (int)t->depth) { t->root = 0; t->depth = 0; return 0; }
	if (!parent_of(t, p, l + 1, num, &i)) return t->w->err;
	return remove_at(t, p, l + 1, i);
}

/* ---- the allocation file ---- */

static u32 piece_len(struct hw *w, u32 k)
{
	u32 bytes = (w->total + 7) >> 3;
	return bytes - k * PIECE < PIECE ? bytes - k * PIECE : PIECE;
}

static int piece_out(struct hw *w, struct piece *q)
{
	int e;
	if (!q->dirty) return 0;
	if ((e = xl_io(w, &w->ax, q->k * PIECE, piece_len(w, q->k), q->buf, 1))) return e;
	q->dirty = 0;
	return 0;
}

/* piece k; a changed one that makes room for it is written: at any time that marks more blocks as used, never fewer
 * than the records on the medium name */
static struct piece *piece_get(struct hw *w, u32 k)
{
	struct piece **pp, *q;
	int n = 0;
	for (pp = &w->pieces; (q = *pp); pp = &q->next) {
		n++;
		if (q->k == k || (n >= NPIECE && !q->next)) break;
	}
	if (q) {
		if (q->k != k && piece_out(w, q)) return 0;
		*pp = q->next;
	} else if (!(q = calloc(1, sizeof *q))) { w->err = E_NOMEM; return 0; }
	else q->k = ~k;
	if (q->k != k) {
		if (xl_io(w, &w->ax, k * PIECE, piece_len(w, k), q->buf, 0)) { free(q); return 0; }
		q->k = k;
		q->dirty = 0;
	}
	q->next = w->pieces; w->pieces = q;
	return q;
}

static int bits_out(struct hw *w)
{
	struct piece *q;
	int e;
	for (q = w->pieces; q; q = q->next) if ((e = piece_out(w, q))) return e;
	return 0;
}

/* a block that already is what it shall become shows a damaged allocation file */
static int bits_set(struct hw *w, u32 b, u32 n, int used)
{
	struct piece *q;
	for (; n; b++, n--) {
		u8 *p, m = (u8)(0x80 >> (b & 7));
		if (!(q = piece_get(w, b >> 15))) return w->err;
		q->dirty = 1;
		p = q->buf + ((b & 32767) >> 3);
		if (!(b & 7)) while (n >= 8 && *p == (used ? 0 : 0xFF) && ((b & 32767) + 8 < 32768)) { *p++ = used ? 0xFF : 0; b += 8; n -= 8; }
		if (!n) break;
		if (!(*p & m) != !!used) return w->err = E_IO;
		*p ^= m;
	}
	return 0;
}

/* The first run of want free blocks from from to to, 0 = found; 1 = none, best is the longest seen. In a very large
 * volume the search is over after 64 pieces when there is any run. */
static int bits_find(struct hw *w, u32 from, u32 to, u32 want, struct ext *best)
{
	u32 b, run = 0, seen = 0, k = ~0u;
	struct piece *q = 0;
	for (b = from; b < to;) {
		u8 v;
		if (b >> 15 != k) {
			k = b >> 15;
			if (++seen > 64 && best->count) break;
			if (!(q = piece_get(w, k))) return -1;
		}
		v = q->buf[(b & 32767) >> 3];
		if (!(b & 7) && v == 0xFF) { run = 0; b += 8; continue; }
		if (!(b & 7) && !v && to - b >= 8) { run += 8; b += 8; }
		else if (v & (0x80 >> (b & 7))) { run = 0; b++; continue; }
		else { run++; b++; }
		if (run > best->count) { best->start = b - run; best->count = run < want ? run : want; }
		if (run >= want) return 0;
	}
	return 1;
}

/* the free blocks from run->start on, at most to to */
static int bits_run(struct hw *w, u32 to, struct ext *run)
{
	struct piece *q;
	u32 b;
	for (b = run->start; b < to; b++) {
		if (!(q = piece_get(w, b >> 15))) return w->err;
		if (q->buf[(b & 32767) >> 3] & (0x80 >> (b & 7))) break;
	}
	run->count = b - run->start;
	return 0;
}

/* Blocks for a fork: from hint on (the block behind its last one) when at least min are free there, else the
 * first run of want behind the last allocation, else the longest run. The volume's last block, with
 * 512-byte blocks the last two, holds the second volume header and is never given out. */
static int alloc_run(struct hw *w, u32 want, u32 min, u32 hint, struct ext *out)
{
	u32 limit = w->total - (w->bs == 512 ? 2 : 1), next, fr;
	struct hwfork *f;
	int e, again;
	for (again = 0;; again++) {
		fr = g32(w->vh + VH_FREE);
		out->start = out->count = 0;
		if (fr && hint && hint < limit) {
			out->start = hint;
			if (bits_run(w, limit - hint < want ? limit : hint + want, out)) return w->err;
			if (out->count < min) out->count = 0;
		}
		if (fr && !out->count) {
			next = g32(w->vh + VH_NEXT);
			if (next >= limit) next = 0;
			e = bits_find(w, next, limit, want, out);
			if (e > 0 && next) e = bits_find(w, 0, limit - next < want ? limit : next + want, want, out);
			if (e < 0) return w->err;
		}
		if (out->count) break;
		/* full: what open files hold beyond their size, and what waits for the flush */
		if (again || w->reclaim) return w->err = E_FULL;
		w->reclaim = 1;
		for (f = w->forks, e = 0; f && !e; f = f->next)
			if (!f->busy && !f->ro) e = fork_trim(f, blocks_for(w, f->size));
		w->reclaim = 0;
		if (e) return e;
		if (!w->npend) return w->err = E_FULL;
		if ((e = flush(w, 0))) return e;
	}
	if ((e = bits_set(w, out->start, out->count, 1))) { die(w); return e; }
	p32(w->vh + VH_FREE, fr - out->count);
	p32(w->vh + VH_NEXT, out->start + out->count);
	return 0;
}

static int pend_room(struct hw *w, u32 n)
{
	struct ext *e;
	if (w->npend + n <= w->pendcap) return 0;
	if (!(e = realloc(w->pend, (w->npend + n + 32) * sizeof *e))) return w->err = E_NOMEM;
	w->pend = e;
	w->pendcap = w->npend + n + 32;
	return 0;
}

static void pend_add(struct hw *w, u32 start, u32 count)
{
	w->pend[w->npend].start = start;
	w->pend[w->npend++].count = count;
}

/* ---- flush ---- */

/* alone: the cycle is one split or one freed leaf; what else it changed comes before that */
static int rank(const struct cnode *c, int alone)
{
	if (c->fresh) return c->buf[ND_HEIGHT];
	if (c->freed) return c->freed == 1 ? 41 : 90;
	if (c->buf[ND_KIND] == K_MAP) return 100;
	if (c->buf[ND_KIND] == K_LEAF) return c->split ? 38 : alone && !c->moved ? 0 : 39;
	return 42 + c->buf[ND_HEIGHT];
}

/* The check can build a new tree: that takes as many free blocks as the old one has (SRebuildBTree.c CreateNewBTree) */
static int rebuildable(struct tree *t) { return t == T_CAT(t->w) && t->nsize <= ZEROS && g32(t->w->vh + VH_FREE) >= t->x.blocks; }

/* the copy in t->spare is no node any more */
static int spare_drop(struct tree *t)
{
	if (!t->held) return 0;
	t->held = 0;
	return node_part(t, t->spare, t->w->zero, 0, 512, 1);
}

/* free nodes are all zeros */
static int spare_clear(struct tree *t)
{
	struct cnode *mc, *c;
	u32 base, bits, n = t->spare;
	u8 *p;
	t->spare = t->held = 0;
	if (!n) return 0;
	if (!(p = map_at(t, n, &base, &bits, &mc))) return t->w->err;
	if (p[(n - base) >> 3] & (0x80 >> ((n - base) & 7)) || ((c = node_find(t, n)) && c->dirty)) return 0;
	return node_io(t, n, t->w->zero, 1);
}

/* *num: t->spare, a node that is free here and on the medium: the one before, else the last there is; 0 without one */
static int spare(struct tree *t, u32 *num)
{
	struct cnode *mc, *c;
	u32 base, bits, i, n;
	u8 *p;
	int e;
	*num = 0;
	for (i = 0; i < t->total && t->nfree; i++) {
		if (!(n = i ? t->total - i : t->spare)) continue;
		if (!(p = map_at(t, n, &base, &bits, &mc))) return t->w->err;
		if (p[(n - base) >> 3] & (0x80 >> ((n - base) & 7)) || ((c = node_find(t, n)) && c->dirty)) continue;
		if (n != t->spare && ((e = spare_drop(t)) || (e = spare_clear(t)))) return e;
		*num = t->spare = n;
		return 0;
	}
	return 0;
}

static int index_out(struct tree *t, int leaves);

/* The header on the medium names another first leaf or, with root, the tree's present root too; nothing else of it
 * changes: the check mends its other fields */
static int head_out(struct tree *t, u32 first, int root)
{
	int e;
	if ((e = node_part(t, 0, t->tmp, 0, 512, 0))) return e;
	p32(t->tmp + HR_FIRST, first);
	if (root) { p32(t->tmp + HR_ROOT, t->root); p16(t->tmp + HR_DEPTH, t->depth); t->mroot = t->root; }
	return node_part(t, 0, t->tmp, 0, 512, 1);
}

/* A changed node of which the power leaves only some sectors on the medium is beyond the check, which gives up on
 * it wherever it lies, a new tree or not. One sector is written whole or not at all. So where more than one changed,
 * a leaf goes into a free node first; then its own first sector is cleared, which makes it no node of any
 * kind; the others follow, and the first one last. Up to the clearing and from the last sector on the tree is whole, in
 * between the check builds a new one from all leaves, the copy among them. Both of them valid in a tree that has
 * to be built anew would be a key twice, and nothing is built: so this is done only in a tree that is whole
 * but for this leaf (safe), what the index and the root have to follow of it (index) is written while the leaf is
 * cleared, and the copy is dropped before the tree is next in need of building. An index node needs no copy. The
 * first leaf is read by the check through the header before all else, and without it it gives up (SVerify1.c
 * VLockedChk): the header names the copy for that time. */
static int node_out(struct tree *t, struct cnode *c, int safe, int index)
{
	u32 a = 0, z = t->nsize, copy = 0;
	int e, leaf = c->buf[ND_KIND] == K_LEAF, first = leaf && !g32(c->buf + ND_BLINK);
	c->dirty = c->split = c->moved = 0;
	if ((e = node_io(t, c->num, t->tmp, 0))) return e;
	while (a < z && !memcmp(c->buf + a, t->tmp + a, 512)) a += 512;
	while (z > a && !memcmp(c->buf + z - 512, t->tmp + z - 512, 512)) z -= 512;
	if (safe && z > a + 512 && leaf && (e = spare(t, &copy))) return e;
	if (copy) {
		t->held = 0;
		if ((e = node_io(t, copy, c->buf, 1)) || (first && (e = head_out(t, copy, 0)))) return e;
	}
	if (z > a + 512 && (leaf ? copy != 0 : safe)) {
		if ((e = node_part(t, c->num, t->w->zero, 0, 512, 1)) || (e = node_part(t, c->num, c->buf, a ? a : 512, z, 1))) return e;
		if (index && ((e = index_out(t, index > 1)) || (t->root != t->mroot && (e = head_out(t, first ? copy : t->first, 1))))) return e;
		if ((e = node_part(t, c->num, c->buf, 0, 512, 1))) return e;
		if (first && (e = head_out(t, c->num, 0))) return e;
		t->held = copy != 0;
		return index > 1 ? spare_drop(t) : 0;
	}
	if (leaf && (!safe || index) && (e = spare_drop(t))) return e;
	if (z > a && (e = node_part(t, c->num, c->buf, a, z, 1))) return e;
	return index ? index_out(t, index > 1) : 0;
}

/* the index nodes that were there before, from below; leaves: before them the neighbours of a split leaf */
static int index_out(struct tree *t, int leaves)
{
	struct cnode *c, *b;
	int e;
	while (leaves) {
		for (c = t->w->nodes; c && !(c->t == t && c->dirty && c->moved && !c->freed && !c->fresh); c = c->next) ;
		if (!c) break;
		if ((e = node_out(t, c, 0, 0))) return e;
	}
	for (;;) {
		for (b = 0, c = t->w->nodes; c; c = c->next)
			if (c->t == t && c->dirty && !c->fresh && !c->freed && c->buf[ND_KIND] == K_INDEX && (!b || c->buf[ND_HEIGHT] < b->buf[ND_HEIGHT])) b = c;
		if (!b) return 0;
		if ((e = node_out(t, b, rebuildable(t), 0))) return e;
	}
}

/* The index gets the first key of leaf c, which is about to be written (cnode.lost). So each such leaf of a cycle
 * leaves a whole tree on the medium before the next one is touched. No index node is split for it: bt_remove(). */
static int key_late(struct tree *t, struct cnode *c)
{
	struct path p;
	int e, ex;
	c->lost = 0;
	if ((e = bt_find(t, rec(t, c->buf, 0), &p, &ex))) return e;
	return ex && p.node[0] == c->num ? key_up(t, &p, 0, c) : (t->w->err = E_IO);
}

/* the changed nodes but the header node */
static int nodes_out(struct tree *t)
{
	struct cnode *c, *b;
	int e, r, br = 0, alone = 0, left = 0, whole = 1, off;
	for (c = t->w->nodes; c; c = c->next) if (c->t == t && c->dirty) {
		if (c->freed == 1) alone = 1, left++;
		else if (c->fresh) alone |= c->buf[ND_KIND] == K_LEAF;
		else if (c->split || c->moved) left++;
	}
	for (;;) {
		for (b = 0, c = t->w->nodes; c; c = c->next) if (c->t == t && c->dirty) {
			r = rank(c, alone);
			if (!b || r < br || (r == br && (!r || r == 39) && t->cmp(t, rec(t, c->buf, 0), rec(t, b->buf, 0)) * t->w->dir > 0)) { b = c; br = r; }
		}
		if (!b) return t == T_CAT(t->w) && t->root != t->mroot ? head_out(t, t->first, 1) : 0;
		off = b->split || b->moved || b->freed == 1;
		if (off) left--;
		if (b->split) left = 0;
		if (b->lost) {
			if ((e = key_late(t, b)) || (e = node_out(t, b, whole && rebuildable(t), 1))) return e;
			continue;
		}
		if ((b->fresh || b->freed || b->buf[ND_KIND] != K_LEAF) && (e = spare_drop(t))) return e;
		if (b->fresh || b->freed || b->buf[ND_KIND] == K_MAP) {
			if ((e = node_io(t, b->num, b->buf, 1))) return e;
			b->dirty = b->fresh = b->freed = b->split = b->moved = 0;
			if (off && !left && (e = index_out(t, 0))) return e;
		} else if (b->buf[ND_KIND] == K_INDEX) {
			if ((e = index_out(t, 0))) return e;
		} else if ((e = node_out(t, b, whole && !(off && left) && rebuildable(t), off && !left ? 1 + b->split : 0))) return e;
		if (off) whole = !left;
	}
}

static int tree_out(struct tree *t)
{
	int e;
	hdr_put(t);
	if ((e = nodes_out(t))) return e;
	t->nfreed = 0;
	if (t->hdirty) {
		if ((e = node_io(t, 0, t->hdr, 1))) return e;
		t->mroot = t->root;
		t->hdirty = 0;
	}
	return 0;
}

static int flush(struct hw *w, int clean)
{
	u32 i;
	int k;
	if (w->dead) return w->err ? w->err : E_WRPROT;
	if (bits_out(w)) return die(w);
	for (k = 0; k < 3; k++) if (w->tr[k].on && tree_out(&w->tr[k])) return die(w);
	if (w->npend) {
		for (i = 0; i < w->npend; i++) {
			if (bits_set(w, w->pend[i].start, w->pend[i].count, 0)) return die(w);
			p32(w->vh + VH_FREE, g32(w->vh + VH_FREE) + w->pend[i].count);
		}
		w->npend = 0;
		if (bits_out(w)) return die(w);
	}
	w->structural = w->lostfirst = 0;
	w->longer = 0;
	if (clean && !w->clean) {
		struct bdev *d = w->v->dev;
		if (spare_clear(T_CAT(w))) return die(w);
		p32(w->vh + VH_MODIFIED, now(w));
		p32(w->vh + VH_ATTR, g32(w->vh + VH_ATTR) | VA_UNMOUNTED);
		d->sync(d);                                    /* the drive's cache too, or the mark can be there first */
		if (mw(w, 1024, 512, w->vh)) return die(w);
		d->sync(d);
		w->clean = 1;
	}
	return 0;
}

static int anything(struct hw *w)
{
	struct cnode *c;
	int k;
	if (w->npend) return 1;
	for (c = w->nodes; c; c = c->next) if (c->dirty) return 1;
	for (k = 0; k < 3; k++) if (w->tr[k].on && (w->tr[k].hdirty || w->tr[k].hchg)) return 1;
	return 0;
}

/* a cycle ends here, unless it has changed nothing yet */
static int cycle(struct hw *w) { return anything(w) ? flush(w, 0) : 0; }

/* before every change: a split or a freed node of the change before reaches the medium first */
static int begin(struct hw *w) { return w->structural ? flush(w, 0) : 0; }

/* Before an object and its thread, a record each, are made or go: the order its leaves need. The check compares only
 * the number of threads with that of files and of folders, and looks at each where they differ (fsck_hfs CatalogCheck.c
 * CheckCatalogBTree, SRepair.c FixOrphanedFiles). With one object short of its thread and another thread short
 * of its object nothing would be noticed; so threads come before their objects and go after them, in every leaf of a cycle. */
static int order(struct hw *w, int dir)
{
	int e = w->dir != dir ? cycle(w) : 0;
	w->dir = dir;
	return e;
}

/* ---- growth of a tree, and the calls on trees ---- */

static int bt_reserve(struct tree *t, u32 need);
static int bt_insert(struct tree *t, const u8 *key, const u8 *dat, u32 dlen);

/* extents g * 8 to g * 8 + 7 of a fork: their record in the extents tree (TN1150, "Extents Overflow File") */
static int ovf_put(struct hw *w, const struct xl *x, int rsrc, u32 id, u32 g)
{
	struct tree *t = T_EXT(w);
	u8 key[12], d[64];
	struct path p;
	struct cnode *c;
	int e, ex;
	key_ext(key, rsrc, id, x->e[g * 8].fb);
	xl_put(x, g * 8, d);
	if ((e = begin(w)) || (e = bt_find(t, key, &p, &ex))) return e;
	if (!ex) return bt_insert(t, key, d, 64);
	if (!(c = bt_node(t, p.node[0]))) return w->err;
	memcpy(data(rec(t, c->buf, (u32)p.idx[0])), d, 64);
	mark(c);
	return 0;
}

static int xl_load(struct hw *w, struct xl *x, const u8 *fd, int rsrc, u32 id)
{
	struct tree *t = T_EXT(w);
	u32 want = g32(fd + FD_BLOCKS), had;
	u8 key[12];
	struct path p;
	struct cnode *c;
	int e, ex;
	x->n = x->blocks = 0;
	if ((e = xl_take(w, x, fd + FD_EXT, want))) return e;
	while (x->blocks < want) {
		if (x->n & 7 || !x->n || id == ID_EXTENTS) return w->err = E_IO;
		key_ext(key, rsrc, id, had = x->blocks);
		if ((e = bt_find(t, key, &p, &ex))) return e;
		if (!ex || !(c = bt_node(t, p.node[0]))) return w->err = E_IO;
		if (reclen(t, c->buf, (u32)p.idx[0]) != 76) return w->err = E_IO;
		if ((e = xl_take(w, x, data(rec(t, c->buf, (u32)p.idx[0])), want))) return e;
		if (x->blocks == had) return w->err = E_IO;
	}
	return 0;
}

static void vh_reader(struct hw *w)
{
	u32 i, n = 0;
	hfslib_read_volume_header(w->vh, &w->hv->vh);
	for (i = 0; i < w->npend; i++) n += w->pend[i].count;
	w->hv->vh.free_blocks += n;                              /* free for everyone who asks */
}

static void vh_fork(struct tree *t)
{
	u8 *fd = t->w->vh + t->vhoff;
	u64 s = (u64)t->x.blocks * t->w->bs;
	p32(fd + FD_BLOCKS, t->x.blocks);
	p32(fd + FD_SIZE, (u32)(s >> 32)); p32(fd + FD_SIZE + 4, (u32)s);
	xl_put(&t->x, 0, fd + FD_EXT);
}

/* The tree's file goes into new runs, at most 4 of them, with add blocks more; one write of the volume header
 * exchanges it. A ninth extent would stand in the extents tree, a second place, and the check gives up on a
 * tree file whose extents and block count differ (fsck_hfs SVerify1.c, E_CatPEOF). */
static int move_fork(struct tree *t, u32 add)
{
	struct hw *w = t->w;
	struct xl x, old = t->x;
	struct cnode *c;
	struct ext got, *l;
	u32 need = old.blocks + add, i, k, pos, len, sz = 32768;
	u8 *buf;
	int e = 0;
	memset(&x, 0, sizeof x);
	if (old.blocks > MOVEMAX >> w->bshift || g32(w->vh + VH_FREE) < need) return E_FULL;
	while (x.blocks < need) {
		if ((e = pend_room(w, old.n + 9)) || (e = xl_room(w, &x))) break;
		if (x.n == 4) { e = E_FULL; break; }
		if ((e = alloc_run(w, need - x.blocks, 1, 0, &got))) break;
		l = x.n ? &x.e[x.n - 1] : 0;
		if (l && l->start + l->count == got.start) l->count += got.count;
		else { x.e[x.n] = got; x.e[x.n++].fb = x.blocks; }
		x.blocks += got.count;
	}
	if (!e) {
		if (!(buf = malloc(sz))) { buf = t->tmp; sz = t->nsize; }
		for (pos = 0, len = old.blocks << w->bshift; !e && pos < len; pos += k) {
			k = len - pos < sz ? len - pos : sz;
			if (!(e = xl_io(w, &old, pos, k, buf, 0))) e = xl_io(w, &x, pos, k, buf, 1);
		}
		if (buf != t->tmp) free(buf);
		if (!e) e = xl_io(w, &x, len, add << w->bshift, 0, 1);
	}
	if (e) {
		for (i = 0; i < x.n; i++) pend_add(w, x.e[i].start, x.e[i].count);
		free(x.e);
		return e;
	}
	if ((e = flush(w, 0))) { free(x.e); return e; }
	t->x = x;
	vh_fork(t);
	for (c = w->nodes; c; c = c->next) if (c->t == t) {
		if (node_seg(t, c->num, 0, &c->off, &len)) len = 0;
		c->whole = len == t->nsize;
	}
	if (!(e = mw(w, 1024, 512, w->vh)) && !(e = mw(w, w->alt, 512, w->vh)) && !(e = ovf_out(w, &old, 0, t->id, 1))
		&& !(e = cycle(w))) for (i = 0; i < old.n; i++) pend_add(w, old.e[i].start, old.e[i].count);
	free(old.e);
	return e ? die(w) : 0;
}

/* The tree's file gets longer by its clump, by half of itself once it has three extents and there is plenty of
 * space, in one piece if there is one, else by the longest free run. The order: zeros into the new blocks,
 * allocation file, volume header and its copy, header node. The map records are not extended: a tree grows
 * to what they cover. The extents tree keeps to the 8 extents of the volume header (TN1150: it holds none of
 * its own). */
static int grow(struct tree *t)
{
	struct hw *w = t->w;
	u32 bpn = t->nsize > w->bs ? t->nsize >> w->bshift : 1, npb = t->nsize < w->bs ? w->bs / t->nsize : 1;
	u32 left = t->mapbits - t->total, want, sum = 0, i, blocks, n0 = t->x.n, last0;
	struct ext got;
	int e;
	if (t->mapbits <= t->total || left < npb) return E_FULL;
	want = t->clump >> w->bshift;
	i = g32(w->vh + VH_FREE) / 8;
	if (i > t->x.blocks / 2) i = t->x.blocks / 2;
	if (n0 > 2 && want < i) want = i;
	want += bpn - 1;
	want -= want % bpn;
	if (want < bpn) want = bpn;
	blocks = npb > 1 ? left / npb : left > 0xFFFFFFFFu / bpn ? 0xFFFFFFFFu : left * bpn;
	if (want > blocks) want = blocks;
	if (t->id != ID_EXTENTS && t->x.n >= 6 && (e = bt_reserve(T_EXT(w), 2 * (T_EXT(w)->depth + 2)))) return e;
	if ((e = cycle(w))) return e;
	if (t->id != ID_EXTENTS && n0 >= 8) {
		if (!(e = move_fork(t, want))) { sum = want; goto longer; }
		if (e != E_FULL) return e;
	}
	last0 = t->x.n ? t->x.e[t->x.n - 1].count : 0;
	/* one run is enough when it holds a node */
	while (sum < bpn || sum % bpn) {
		struct ext *l;
		if ((e = pend_room(w, 9)) || (e = xl_room(w, &t->x))) break;
		l = t->x.n ? &t->x.e[t->x.n - 1] : 0;
		if ((e = alloc_run(w, sum ? bpn - sum % bpn : want, sum ? 1 : want, l ? l->start + l->count : 0, &got))) break;
		if (l && l->start + l->count == got.start) l->count += got.count;
		else if ((t->id == ID_EXTENTS && t->x.n >= 8) || t->x.n - n0 >= 8) { pend_add(w, got.start, got.count); e = E_FULL; break; }
		else {
			t->x.e[t->x.n].start = got.start; t->x.e[t->x.n].count = got.count; t->x.e[t->x.n].fb = t->x.blocks;
			t->x.n++;
		}
		t->x.blocks += got.count;
		sum += got.count;
	}
	if (e) {        /* as it was; the blocks go back with the next flush */
		while (t->x.n > n0) { t->x.n--; pend_add(w, t->x.e[t->x.n].start, t->x.e[t->x.n].count); }
		if (n0 && t->x.e[n0 - 1].count > last0) {
			pend_add(w, t->x.e[n0 - 1].start + last0, t->x.e[n0 - 1].count - last0);
			t->x.e[n0 - 1].count = last0;
		}
		t->x.blocks -= sum;
		return e;
	}
	for (i = n0 ? n0 - 1 : 0; i < t->x.n; i++) {
		u32 skip = i < n0 ? last0 : 0, c = t->x.e[i].count - skip, k;
		for (; c; c -= k, skip += k) {
			k = c < (0x40000000u >> w->bshift) ? c : 0x40000000u >> w->bshift;
			if ((e = zero_out(w, (u64)(t->x.e[i].start + skip) * w->bs, k << w->bshift))) return e;
		}
	}
	for (i = n0 > 8 ? (n0 - 1) / 8 : 1; i * 8 < t->x.n; i++) if ((e = ovf_put(w, &t->x, 0, t->id, i))) return die(w);
	if ((e = flush(w, 0))) return e;
	vh_fork(t);
	if ((e = mw(w, 1024, 512, w->vh)) || (e = mw(w, w->alt, 512, w->vh))) return e;
longer:
	i = npb > 1 ? sum * npb : sum / bpn;
	t->total += i; t->nfree += i; t->hchg = 1;
	return flush(w, 0);
}

/* need free nodes, before the change that may take them */
static int bt_reserve(struct tree *t, u32 need)
{
	int e;
	while (t->nfree - t->nfreed < need) {
		if (t->nfreed) e = flush(t->w, 0);
		else e = grow(t);
		if (e) return e;
	}
	return 0;
}

static int bt_insert(struct tree *t, const u8 *key, const u8 *dat, u32 dlen)
{
	struct hw *w = t->w;
	struct path p;
	struct cnode *c;
	u8 r[RECMAX];
	u32 kl = 2 + g16(key), len = kl + dlen;
	int e, ex, pass;
	if ((e = begin(w))) return e;
	if (w->lostfirst && (e = flush(w, 0))) return e;
	for (pass = 0;; pass++) {
		if ((e = bt_find(t, key, &p, &ex))) return e;
		if (ex) return E_EXISTS;
		if (pass) break;
		if (t->depth) {
			if (!(c = bt_node(t, p.node[0]))) return w->err;
			if (room(t, c->buf) >= len + 2 && (p.idx[0] || t->depth == 1)) break;
			if (room(t, c->buf) < len + 2 && (e = cycle(w))) return e;
		}
		if ((e = bt_reserve(t, t->depth + 2))) return e;
	}
	memcpy(r, key, kl);
	memcpy(r + kl, dat, dlen);
	if (!t->depth) {
		if (!(c = node_alloc(t, K_LEAF, 1))) return w->err;
		rec_in(t, c->buf, 0, r, len);
		t->root = t->first = t->last = c->num;
		t->depth = 1;
	} else if ((e = insert_at(t, &p, 0, (u32)p.idx[0], r, len))) return die(w);
	t->recs++; t->hchg = 1;
	return 0;
}

/* room for a record of len bytes at key, on the medium too: a split for it is a cycle of its own */
static int bt_room(struct tree *t, const u8 *key, u32 len)
{
	struct hw *w = t->w;
	struct path p;
	struct cnode *c;
	int e, ex, pass;
	if ((e = begin(w))) return e;
	for (pass = 0;; pass++) {
		if ((e = bt_find(t, key, &p, &ex))) return e;
		if (!(c = bt_node(t, p.node[0]))) return w->err;
		if (room(t, c->buf) >= len + 2) return 0;
		if (pass) break;
		if ((e = cycle(w)) || (e = bt_reserve(t, t->depth + 2))) return e;
	}
	return insert_at(t, &p, 0, (u32)p.idx[0], 0, len) ? die(w) : flush(w, 0);
}

/* Free nodes a removal can need: the first key of a leaf that goes makes the next one the key in the index, and
 * a longer key can split an index node. *more: bytes the index gets longer by; what it is still to get (hw.longer)
 * counts as taken */
static int del_need(struct tree *t, const struct path *p, u32 *need, u32 *more)
{
	const u8 *k = 0;
	struct cnode *c;
	u32 l, i;
	*need = *more = 0;
	for (l = 0; l < t->depth; l++) {
		if (!(c = bt_node(t, p->node[l]))) return t->w->err;
		i = (u32)p->idx[l];
		if (k) {
			u32 a = g16(rec(t, c->buf, i)), b = g16(k);
			if (!t->var) return 0;
			if (b > a) *more += b - a;
			if (b > a && room(t, c->buf) < b - a + t->w->longer) { *need = t->depth + 2; return 0; }
		} else if (nrec(c->buf) > 1) { if (!i) k = rec(t, c->buf, 1); }
		else continue;
		if (i) return 0;
	}
	return 0;
}

/* The place of key and what its removal needs. Where that is a split in the index, what waits for the index
 * (cnode.lost) goes out first: it may leave room enough, and the split is in a cycle of its own */
static int del_find(struct tree *t, const u8 *key, struct path *p, int *ex, u32 *need, u32 *more)
{
	int e;
	*need = *more = 0;
	if ((e = bt_find(t, key, p, ex)) || !*ex || (e = del_need(t, p, need, more)) || !*need || !t->w->lostfirst || t->w->moving) return e;
	if ((e = cycle(t->w)) || (e = bt_find(t, key, p, ex))) return e;
	return del_need(t, p, need, more);
}

static int bt_remove(struct tree *t, const u8 *key)
{
	struct hw *w = t->w;
	struct path p;
	struct cnode *c;
	u32 need, more;
	int e, ex;
	if ((!w->moving && (e = begin(w))) || (e = del_find(t, key, &p, &ex, &need, &more))) return e;
	if (!ex) return E_NOTFOUND;
	if (need && ((e = bt_reserve(t, need)) || (e = bt_find(t, key, &p, &ex)))) return e;
	if (!(c = bt_node(t, p.node[0]))) return w->err;
	if (nrec(c->buf) == 1 && !w->moving && (e = cycle(w))) return e;
	if (!p.idx[0]) w->lostfirst = 1;
	if (need) w->structural = 1;
	else w->longer += more;
	w->late = !need;
	e = remove_at(t, &p, 0, (u32)p.idx[0]);
	w->late = 0;
	if (e) return die(w);
	while (t->depth > 1) {
		if (!(c = bt_node(t, t->root))) return die(w);
		if (nrec(c->buf) > 1) break;
		t->root = child(t, c->buf, 0);
		t->depth--;
		if (node_free(t, c)) return die(w);
	}
	t->recs--; t->hchg = 1;
	return 0;
}

/* the record at key gets a key equal to it but perhaps spelled otherwise, and new data; free nodes are the caller's
 * matter */
static int bt_replace(struct tree *t, const u8 *key, const u8 *dat, u32 dlen)
{
	struct hw *w = t->w;
	struct path p;
	struct cnode *c;
	u8 r[RECMAX];
	u32 kl = 2 + g16(key), len = kl + dlen;
	int e, ex;
	if ((e = begin(w)) || (w->lostfirst && (e = flush(w, 0))) || (e = bt_find(t, key, &p, &ex))) return e;
	if (!ex) return w->err = E_IO;
	if (!(c = bt_node(t, p.node[0]))) return w->err;
	if (room(t, c->buf) + reclen(t, c->buf, (u32)p.idx[0]) < len && (e = cycle(w))) return e;
	memcpy(r, key, kl);
	memcpy(r + kl, dat, dlen);
	rec_out(t, c->buf, (u32)p.idx[0]);
	return insert_at(t, &p, 0, (u32)p.idx[0], r, len) ? die(w) : 0;
}

/* ---- one call of the back end ---- */

static int op_begin(struct hw *w)
{
	struct cnode *c;
	int n = 0;
	if (w->dead) return E_WRPROT;
	w->err = 0;
	w->mut = 0;
	for (c = w->nodes; c; c = c->next) n += c->dirty;
	if (n >= 48 && flush(w, 0)) return w->err;
	cache_trim(w);
	return 0;
}

static void readers_header(struct hw *w, struct tree *t)
{
	void *r = t->hdr + ND_LEN;
	uint16_t s = 120;
	hfslib_read_header_node(&r, &s, 1, t->id == ID_CATALOG ? &w->hv->chr : t->id == ID_EXTENTS ? &w->hv->ehr : &w->hv->ahr, 0, 0);
}

static void drop(struct hw *w)
{
	struct cnode *c;
	struct piece *q;
	int k;
	while ((c = w->nodes)) { w->nodes = c->next; free(c); }
	while ((q = w->pieces)) { w->pieces = q->next; free(q); }
	w->npend = 0;
	w->dropped = 1;
	/* the reader goes on with what the medium holds */
	if (mr(w, 1024, 512, w->vh)) return;
	vh_reader(w);
	for (k = 0; k < 3; k++) if (w->tr[k].on && !node_io(&w->tr[k], 0, w->tr[k].hdr, 0)) readers_header(w, &w->tr[k]);
}

static int op_end(struct hw *w, int e)
{
	int k;
	if (e && w->mut) { if (!w->err) w->err = e; die(w); }
	if (w->dead) {
		if (!w->dropped) drop(w);
		return e ? e : E_IO;
	}
	for (k = 0; k < 3; k++) if (w->tr[k].on) {
		hdr_put(&w->tr[k]);
		if (w->tr[k].rchg) readers_header(w, &w->tr[k]);
		w->tr[k].rchg = 0;
	}
	vh_reader(w);
	return e;
}

/* ---- catalog ---- */

/* the record of key in the leaf p names */
static u8 *cat_data(struct hw *w, const struct path *p, struct cnode **cc, u32 *len)
{
	struct tree *t = T_CAT(w);
	struct cnode *c = bt_node(t, p->node[0]);
	u8 *r, *d;
	if (!c) return 0;
	r = rec(t, c->buf, (u32)p->idx[0]);
	d = data(r);
	if (len) *len = reclen(t, c->buf, (u32)p->idx[0]) - (u32)(d - r);
	if (cc) *cc = c;
	return d;
}

/* the catalog record of (parent, name) copied to out (248 bytes) */
static int cat_get(struct hw *w, const u8 *key, u8 *out, u32 *len)
{
	struct path p;
	u32 n;
	u8 *d;
	int e, ex;
	if ((e = bt_find(T_CAT(w), key, &p, &ex))) return e;
	if (!ex) return E_NOTFOUND;
	if (!(d = cat_data(w, &p, 0, &n))) return w->err;
	if (n != (g16(d) == 1 ? 88u : 248u) || g16(d) < 1 || g16(d) > 2) return w->err = E_IO;
	memcpy(out, d, n);
	*len = n;
	return 0;
}

/* the key of the object cnid, from its thread record */
static int cat_key(struct hw *w, u32 cnid, u8 *key)
{
	struct path p;
	u8 k[8], *d;
	u32 n, len;
	int e, ex;
	key_cat(k, cnid, 0, 0);
	if ((e = bt_find(T_CAT(w), k, &p, &ex))) return e;
	if (!ex) return E_NOTFOUND;
	if (!(d = cat_data(w, &p, 0, &len))) return w->err;
	if (g16(d) < 3 || g16(d) > 4 || len < 10 || (n = g16(d + 8)) > 255 || len < 10 + 2 * n) return w->err = E_IO;
	p16(key, 6 + 2 * n);
	memcpy(key + 2, d + 4, 6 + 2 * n);
	return 0;
}

/* the record of the object cnid, in the cache, to be changed there */
static u8 *cat_edit(struct hw *w, u32 cnid)
{
	u8 key[KEYMAX];
	struct path p;
	struct cnode *c;
	u8 *d;
	int e, ex;
	if ((e = begin(w)) || (e = cat_key(w, cnid, key)) || (e = bt_find(T_CAT(w), key, &p, &ex))) { w->err = e; return 0; }
	if (!ex) { w->err = E_IO; return 0; }
	if (!(d = cat_data(w, &p, &c, 0))) return 0;
	if (g32(d + CR_ID) != cnid) { w->err = E_IO; return 0; }
	mark(c);
	return d;
}

/* a folder as a place for objects: E_NODIR when it is none, its record in out */
static int folder_get(struct hw *w, u32 id, u8 *out)
{
	u8 key[KEYMAX];
	u32 len;
	int e;
	if ((e = cat_key(w, id, key)) || (e = cat_get(w, key, out, &len))) return e == E_NOTFOUND ? E_NODIR : e;
	return g16(out) == 1 ? 0 : E_NODIR;
}

/* objects and folders of a folder counted, its date */
static int folder_count(struct hw *w, u32 id, int objs, int dirs, u32 t)
{
	u8 *d = cat_edit(w, id);
	if (!d) return w->err;
	p32(d + CR_VALENCE, g32(d + CR_VALENCE) + (u32)objs);
	if (g16(d + CR_FLAGS) & CRF_SUBCOUNT) p32(d + CR_FOLDERS, g32(d + CR_FOLDERS) + (u32)dirs);
	p32(d + CR_MODIFIED, t);
	p32(d + CR_CHANGED, t);
	return 0;
}

static u32 thread_data(u8 *d, int isdir, const u8 *key)
{
	u32 n = g16(key + 6);
	p16(d, isdir ? 3 : 4); p16(d + 2, 0);
	memcpy(d + 4, key + 2, 6 + 2 * n);
	return 10 + 2 * n;
}

static int is_dirlink(const u8 *d)
{
	return g16(d) == 2 && (g16(d + CR_FLAGS) & CRF_LINKED) && g32(d + CR_FTYPE) == HFS_DIR_HARD_LINK_FILE_TYPE
	       && g32(d + CR_FCREATOR) == HFS_MACS_CREATOR;
}
static int is_link(const u8 *d)
{
	return g16(d) == 2 && ((g16(d + CR_FLAGS) & CRF_LINKED)
	       || (g32(d + CR_FTYPE) == HFS_HARD_LINK_FILE_TYPE && g32(d + CR_FCREATOR) == HFS_HFSPLUS_CREATOR));
}

static struct hwfork *fork_of(struct hw *w, u32 cnid, int rsrc)
{
	struct hwfork *f;
	for (f = w->forks; f; f = f->next) if (f->cnid == cnid && f->rsrc == !!rsrc) return f;
	return 0;
}

/* "." and ".." stand for folders elsewhere: fsck_hfs calls them illegal names (CatalogCheck.c CheckCatalogName) */
static int name_ok(const u16 *name, int n)
{
	return n >= 1 && n <= 255 && !(name[0] == '.' && (n == 1 || (n == 2 && name[1] == '.')));
}

static int create(struct hw *w, u32 parent, const u16 *name, int n, int isdir, u32 *id)
{
	struct tree *t = T_CAT(w);
	u8 key[KEYMAX], tk[8], d[KEYMAX + 4];
	struct path p;
	u32 cnid = g32(w->vh + VH_NEXTID), len, tm = now(w);
	int e, ex;
	if (!name_ok(name, n)) return E_BADNAME;
	if ((e = folder_get(w, parent, d))) return e;
	if (g32(d + CR_VALENCE) >= MAXVALENCE || cnid > ID_MAX) return E_FULL;
	key_cat(key, parent, name, (u32)n);
	if ((e = bt_find(t, key, &p, &ex))) return e;
	if (ex) return E_EXISTS;
	if ((e = bt_reserve(t, 2 * (t->depth + 2)))) return e;
	w->mut = 1;
	if ((e = order(w, 1))) return e;                        /* its ID, the thread's key, is above the folder's */
	key_cat(tk, cnid, 0, 0);
	len = thread_data(d, isdir, key);
	if ((e = bt_insert(t, tk, d, len))) return e;
	len = isdir ? 88 : 248;
	memset(d, 0, len);
	p16(d, isdir ? 1 : 2);
	p16(d + CR_FLAGS, !isdir ? CRF_THREAD : w->hfsx ? CRF_SUBCOUNT : 0);
	p32(d + CR_ID, cnid);
	p32(d + CR_CREATED, tm); p32(d + CR_MODIFIED, tm); p32(d + CR_CHANGED, tm); p32(d + CR_ACCESSED, tm);
	if ((e = bt_insert(t, key, d, len))) return e;
	if ((e = folder_count(w, parent, 1, isdir, tm))) return e;
	p32(w->vh + VH_NEXTID, cnid + 1);
	len = isdir ? VH_FOLDERS : VH_FILES;
	p32(w->vh + len, g32(w->vh + len) + 1);
	w->vh[VH_ENCODINGS + 7] |= 1;
	*id = cnid;
	return 0;
}

int hw_create(struct hw *w, u32 parent, const u16 *name, int n, int isdir, u32 *id)
{
	int e = op_begin(w);
	return op_end(w, e ? e : create(w, parent, name, n, isdir, id));
}

/* The extended attributes of an object, one after the other; the blocks of those that lie in forks are
 * freed. Record types: HFSPlusAttrRecord in hfs_format.h. */
static int attrs_out(struct hw *w, u32 cnid)
{
	struct tree *t = T_ATT(w);
	u8 key[KEYMAX], lo[16];
	struct ext x[8];
	struct path p;
	struct cnode *c;
	u32 i, n, len, m;
	int e, ex;
	if (!t->on) return 0;
	memset(lo, 0, sizeof lo);
	p16(lo, 12); p32(lo + 4, cnid);
	while (t->depth) {
		u8 *r, *d;
		cache_trim(w);
		if ((e = bt_find(t, lo, &p, &ex))) return e;
		if (!(c = bt_node(t, p.node[0]))) return w->err;
		i = (u32)p.idx[0];
		if (i >= nrec(c->buf)) {
			if (!g32(c->buf + ND_FLINK)) return 0;
			if (!(c = bt_node(t, g32(c->buf + ND_FLINK)))) return w->err;
			i = 0;
		}
		r = rec(t, c->buf, i);
		if (g32(r + 4) != cnid) return 0;
		len = reclen(t, c->buf, i) - keylen(t, r, 0);
		memcpy(key, r, keylen(t, r, 0));
		d = data(r);
		m = 0;
		if (len >= 4 && (g32(d) == HFS_ATTR_FORK_DATA || g32(d) == HFS_ATTR_EXTENTS)) {
			n = g32(d) == HFS_ATTR_FORK_DATA ? 8 + FD_EXT : 8;
			if (len < n + 64) return w->err = E_IO;
			for (i = 0; i < 8 && g32(d + n + 8 * i + 4); i++) {
				x[m].start = g32(d + n + 8 * i); x[m].count = g32(d + n + 8 * i + 4);
				if (x[m].start >= w->total || x[m].count > w->total - x[m].start) return w->err = E_IO;
				m++;
			}
		}
		if ((e = pend_room(w, m))) return e;
		w->mut = 1;
		if ((e = bt_remove(t, key))) return e;
		for (i = 0; i < m; i++) pend_add(w, x[i].start, x[i].count);
	}
	return 0;
}

/* the records of a fork's extents from group g on */
static int ovf_out(struct hw *w, const struct xl *x, int rsrc, u32 id, u32 g)
{
	u8 key[12];
	int e;
	for (; g * 8 < x->n; g++) {
		key_ext(key, rsrc, id, x->e[g * 8].fb);
		if ((e = bt_remove(T_EXT(w), key))) return e == E_NOTFOUND ? (w->err = E_IO) : e;
	}
	return 0;
}

static int remove_obj(struct hw *w, u32 parent, const u16 *name, int n)
{
	struct tree *t = T_CAT(w);
	u8 key[KEYMAX], tk[8], d[248];
	struct xl x[2];
	struct path p;
	struct cnode *c;
	u32 len, id, i, j, need, more, n1;
	int e, ex, isdir;
	if (n < 1 || n > 255) return E_NOTFOUND;
	key_cat(key, parent, name, (u32)n);
	if ((e = cat_get(w, key, d, &len))) return e;
	if (parent < 2 || is_link(d)) return E_DELPROT;
	isdir = g16(d) == 1;
	id = g32(d + CR_ID);
	key_cat(tk, id, 0, 0);
	if ((e = del_find(t, tk, &p, &ex, &n1, &more))) return e;
	if (!ex) return w->err = E_IO;
	if (isdir) {
		/* what follows the folder's thread is its first object */
		if (!(c = bt_node(t, p.node[0]))) return w->err;
		i = (u32)p.idx[0] + 1;
		if (i >= nrec(c->buf)) {
			i = 0;
			if (!g32(c->buf + ND_FLINK)) c = 0;
			else if (!(c = bt_node(t, g32(c->buf + ND_FLINK)))) return w->err;
		}
		if (g32(d + CR_VALENCE) || (c && g32(rec(t, c->buf, i) + 2) == id)) return E_NOTEMPTY;
	}
	if (fork_of(w, id, 0) || fork_of(w, id, 1)) return E_INUSE;
	if ((e = del_find(t, key, &p, &ex, &need, &more))) return e;
	if ((n1 || need) && (e = bt_reserve(t, 2 * (t->depth + 2)))) return e;
	memset(x, 0, sizeof x);
	if (!isdir) {
		if (!(e = xl_load(w, &x[0], d + CR_DATA, 0, id))) e = xl_load(w, &x[1], d + CR_RSRC, 1, id);
		if (e) goto out;
	}
	if ((e = pend_room(w, x[0].n + x[1].n + 8)) || (e = attrs_out(w, id))) goto out;
	if ((e = pend_room(w, x[0].n + x[1].n))) goto out;
	w->mut = 1;
	if ((e = ovf_out(w, &x[0], 0, id, 1)) || (e = ovf_out(w, &x[1], 1, id, 1))) goto out;
	if ((e = order(w, parent < id ? -1 : 1)) || (e = bt_remove(t, key)) || (e = bt_remove(t, tk))) goto out;
	for (i = 0; i < 2; i++) for (j = 0; j < x[i].n; j++) pend_add(w, x[i].e[j].start, x[i].e[j].count);
	if ((e = folder_count(w, parent, -1, isdir ? -1 : 0, now(w)))) goto out;
	len = isdir ? VH_FOLDERS : VH_FILES;
	p32(w->vh + len, g32(w->vh + len) - 1);
out:
	free(x[0].e);
	free(x[1].e);
	return e;
}

int hw_remove(struct hw *w, u32 parent, const u16 *name, int n)
{
	int e = op_begin(w);
	return op_end(w, e ? e : remove_obj(w, parent, name, n));
}

/* the leaf the catalog has key in, or would have it in */
static u32 cat_leaf(struct hw *w, const u8 *key)
{
	struct path p;
	int ex;
	return bt_find(T_CAT(w), key, &p, &ex) ? 0 : p.node[0];
}

/* the fork at fd has all its extents in the catalog record */
static int fork_short(const u8 *fd)
{
	u32 i, n = 0;
	for (i = 0; i < 8; i++) n += g32(fd + FD_EXT + 8 * i + 4);
	return n >= g32(fd + FD_BLOCKS);
}

/* a step of a change that has an order of its own: the catalog's nodes reach the medium, its header node can wait */
static int step(struct hw *w)
{
	if (w->structural) return flush(w, 0);
	if (nodes_out(T_CAT(w))) return die(w);
	w->lostfirst = 0;
	w->longer = 0;
	return 0;
}

/* before a change in the leaf of key: what was changed in another leaf, *l, reaches the medium */
static int at(struct hw *w, u32 *l, const u8 *key)
{
	u32 n = cat_leaf(w, key);
	int e;
	if (!n) return w->err;
	if (*l && *l != n && (e = step(w))) return e;
	*l = n;
	return 0;
}

/* Record d of len bytes goes from k1 to k2, its thread at tk gets the n bytes th, which name the new place. The check
 * does not notice a thread that names another place while the numbers agree (order()), cannot mend two records of one
 * ID, and gives up on two files with the same blocks where one has no thread (SRepair.c FixOverlappingExtents). So, each
 * a write, those in one leaf being one: a thread for a free ID; the new record with that ID; the old record out;
 * the object's own ID into the new record; its thread names the new place; the other thread out. Cut off before the old
 * record is out there are two files, to each of which the check gives blocks of its own, behind it the one at the new
 * place; what a folder holds is in lost+found where neither of its records has its ID.
 * Within one leaf the thread goes, the record moves, and the thread comes back. A file with extended attributes or
 * more than 8 extents would lose what other trees hold under its ID, and a hard link its chain: they go the same way
 * into another leaf, and cut off before the old record is out both records stay, with nothing lost, as after xnu's
 * cat_rename. */
static int cat_move(struct hw *w, const u8 *k1, const u8 *k2, const u8 *tk, u8 *d, u32 len, const u8 *th, u32 n)
{
	struct tree *t = T_CAT(w);
	struct path p;
	struct cnode *c;
	u32 id = g32(d + CR_ID), tmp = g32(w->vh + VH_NEXTID), lo = cat_leaf(w, k1), ln = cat_leaf(w, k2), l = 0;
	int e, ex;
	u8 *r, tt[8];
	if (!lo || !ln) return w->err;
	if (lo == ln || id < ID_USER || tmp > ID_MAX || is_link(d) || (g16(d) == 2 && ((g16(d + CR_FLAGS) & CRF_ATTRS)
		|| !fork_short(d + CR_DATA) || !fork_short(d + CR_RSRC)))) {
		if ((e = at(w, &l, tk)) || (e = bt_remove(t, tk)) || (e = at(w, &l, k2)) || (e = bt_insert(t, k2, d, len))) return e;
		lo = l;
		if (!(ln = cat_leaf(w, k1))) return w->err;
		if (lo != ln && (e = at(w, &l, k1))) return e;
		w->moving = lo == ln;
		e = bt_remove(t, k1);
		w->moving = 0;
		if (e || (e = at(w, &l, tk))) return e;
		return bt_insert(t, tk, th, n);
	}
	key_cat(tt, tmp, 0, 0);
	if ((e = at(w, &l, tt)) || (e = bt_insert(t, tt, th, n)) || (e = at(w, &l, k2))) return e;
	p32(d + CR_ID, tmp);
	e = bt_insert(t, k2, d, len);
	p32(d + CR_ID, id);
	if (e || (e = at(w, &l, k1)) || (e = bt_remove(t, k1)) || (e = at(w, &l, k2)) || (e = bt_find(t, k2, &p, &ex))) return e;
	if (!ex || !(r = cat_data(w, &p, &c, 0))) return w->err = E_IO;
	p32(r + CR_ID, id);
	mark(c);
	if ((e = at(w, &l, tk)) || (e = bt_replace(t, tk, th, n)) || (e = at(w, &l, tt))) return e;
	return bt_remove(t, tt);
}

/* Room for the new record is made before, so that no split comes in between. A name that the
 * catalog takes for the same (letters in the other case) keeps its place, there the record is exchanged. The
 * volume's name is the root folder's, in the folder 1 that has no record. */
static int rename_obj(struct hw *w, const u8 *k1, const u8 *k2)
{
	struct tree *t = T_CAT(w);
	u8 d[248], o[248], tk[8], th[KEYMAX + 4];
	u32 len, id, p1 = g32(k1 + 2), p2 = g32(k2 + 2), n, tm = now(w);
	int e, isdir, same;
	if ((e = cat_get(w, k1, d, &len))) return e;
	id = g32(d + CR_ID);
	isdir = g16(d) == 1;
	if (g16(k1) == g16(k2) && !memcmp(k1, k2, 2 + g16(k2))) return 0;
	same = !t->cmp(t, k1, k2);
	if (!same) {
		if (!(e = cat_get(w, k2, o, &n))) return E_EXISTS;
		if (e != E_NOTFOUND) return e;
	}
	if (p1 != p2) {
		if (p1 < 2) return E_DELPROT;
		if ((e = folder_get(w, p2, o))) return e;
		if (g32(o + CR_VALENCE) >= MAXVALENCE) return E_FULL;
		/* every folder above a folder hard link carries a flag for it (kHFSHasChildLinkMask) */
		if (is_dirlink(d) || (isdir && (g16(d + CR_FLAGS) & CRF_CHILDLINK))) return E_DELPROT;
	}
	if ((e = cat_key(w, id, th))) return e == E_NOTFOUND ? (w->err = E_IO) : e;
	/* taking free nodes can change the record: open files give back what they hold beyond their size */
	key_cat(tk, id, 0, 0);
	n = thread_data(th, isdir, k2);
	if ((e = cycle(w)) || (e = bt_reserve(t, 6 * (t->depth + 2)))) return e;
	if (!same && ((e = bt_room(t, k2, 2 + g16(k2) + len + (cat_leaf(w, tk) == cat_leaf(w, k2) ? n + 10 : 0))) || (e = cycle(w)))) return e;
	if ((e = cat_get(w, k1, d, &len))) return e;
	w->mut = 1;
	p32(d + CR_CHANGED, tm);
	if (!same) e = cat_move(w, k1, k2, tk, d, len, th, n);
	else if (!(e = bt_replace(t, tk, th, n))) e = bt_replace(t, k2, d, len);
	if (e) return e;
	if (p1 >= 2) {
		if (p1 != p2 && (e = folder_count(w, p1, -1, isdir ? -1 : 0, tm))) return e;
		if ((e = folder_count(w, p2, p1 != p2, p1 != p2 && isdir, tm))) return e;
	}
	w->structural = 1;
	return 0;
}

int hw_rename(struct hw *w, u32 p1, const u16 *n1, int l1, u32 p2, const u16 *n2, int l2)
{
	u8 k1[KEYMAX], k2[KEYMAX];
	int e = op_begin(w);
	if (!e && (l1 < 1 || l1 > 255 || p1 < 2)) e = E_NOTFOUND;
	if (!e && !name_ok(n2, l2)) e = E_BADNAME;
	if (!e) {
		key_cat(k1, p1, n1, (u32)l1);
		key_cat(k2, p2, n2, (u32)l2);
		e = rename_obj(w, k1, k2);
	}
	return op_end(w, e);
}

int hw_label(struct hw *w, const u16 *name, int n)
{
	u8 k1[KEYMAX], k2[KEYMAX];
	int e = op_begin(w);
	if (!e && !name_ok(name, n)) e = E_BADNAME;
	if (!e && !(e = cat_key(w, HFS_CNID_ROOT_FOLDER, k1))) {
		key_cat(k2, HFS_CNID_ROOT_PARENT, name, (u32)n);
		if (!(e = rename_obj(w, k1, k2))) {
			w->hv->name.length = (u16)n;
			memcpy(w->hv->name.unicode, name, 2 * (u32)n);
		}
	}
	return op_end(w, e);
}

/* ---- forks ---- */

/* the fork's size, blocks and extents in its records, the file's date after a change of its content */
static int fork_sync(struct hwfork *f)
{
	struct hw *w = f->w;
	u32 g;
	u8 *d, *fd;
	int e;
	if (!f->dirty) return 0;
	for (g = f->chg / 8 ? f->chg / 8 : 1; g * 8 < f->x.n; g++) if ((e = ovf_put(w, &f->x, f->rsrc, f->cnid, g))) return e;
	if (!(d = cat_edit(w, f->cnid))) return w->err;
	fd = d + (f->rsrc ? CR_RSRC : CR_DATA);
	p32(fd + FD_SIZE, (u32)(f->size >> 32));
	p32(fd + FD_SIZE + 4, (u32)f->size);
	p32(fd + FD_BLOCKS, f->x.blocks);
	xl_put(&f->x, 0, fd + FD_EXT);
	if (f->touch) { p32(d + CR_MODIFIED, f->mtime); p32(d + CR_CHANGED, f->mtime); }
	f->chg = f->x.n;
	f->dirty = f->touch = 0;
	return 0;
}

static int forks_sync(struct hw *w, u32 cnid)
{
	struct hwfork *f;
	int e;
	for (f = w->forks; f; f = f->next) if ((!cnid || f->cnid == cnid) && (e = fork_sync(f))) { die(w); return e; }
	return 0;
}

/* the fork keeps its first blocks; the records first, then the blocks */
static int fork_trim(struct hwfork *f, u32 blocks)
{
	struct hw *w = f->w;
	struct ext *x = f->x.e;
	u32 n = f->x.n, k, i, cut;
	int e;
	if (blocks >= f->x.blocks) return 0;
	for (k = n; k && x[k - 1].fb >= blocks; k--) ;
	if ((e = pend_room(w, n - k + 1))) return e;
	/* groups of 8 that begin behind the end lose their record */
	if ((e = ovf_out(w, &f->x, f->rsrc, f->cnid, k <= 8 ? 1 : (k + 7) / 8))) { die(w); return e; }
	cut = k ? x[k - 1].count - (blocks - x[k - 1].fb) : 0;
	if (cut) x[k - 1].count -= cut;
	f->x.n = k;
	f->x.blocks = blocks;
	if (f->chg >= k) f->chg = k ? k - 1 : 0;
	f->dirty = 1;
	if ((e = fork_sync(f))) { die(w); return e; }
	if (cut) pend_add(w, x[k - 1].start + x[k - 1].count, cut);
	for (i = k; i < n; i++) pend_add(w, x[i].start, x[i].count);
	return 0;
}

/* Blocks until the fork has need of them; ahead more are taken when they come in the same run. A group of 8 extents behind the
 * first gets its record with its first extent, while there still is a way back. */
static int fork_extend(struct hwfork *f, u32 need, u32 ahead)
{
	struct hw *w = f->w;
	struct ext got, *l;
	int e = 0;
	f->busy = 1;
	while (f->x.blocks < need) {
		if ((e = xl_room(w, &f->x)) || (e = pend_room(w, 1))) break;
		l = f->x.n ? &f->x.e[f->x.n - 1] : 0;
		if ((e = alloc_run(w, need - f->x.blocks + ahead, 1, l ? l->start + l->count : 0, &got))) break;
		if (l && l->start + l->count == got.start) {
			l->count += got.count;
			if (f->chg >= f->x.n) f->chg = f->x.n - 1;
		} else {
			u32 i = f->x.n;
			f->x.e[i].start = got.start; f->x.e[i].count = got.count; f->x.e[i].fb = f->x.blocks;
			f->x.n++;
			if (i >= 8 && !(i & 7) && (e = ovf_put(w, &f->x, f->rsrc, f->cnid, i / 8))) {
				f->x.n--;
				pend_add(w, got.start, got.count);
				break;
			}
			if (f->chg > i) f->chg = i;
		}
		f->x.blocks += got.count;
		f->dirty = f->grown = 1;
	}
	f->busy = 0;
	return e;
}

int hw_fork_open(struct hw *w, u32 cnid, int rsrc, struct hwfork **out)
{
	struct hwfork *f;
	u8 key[KEYMAX], d[248], *fd;
	u32 len;
	int e;
	if ((f = fork_of(w, cnid, rsrc))) { f->refs++; *out = f; return 0; }
	if ((e = op_begin(w))) return e;
	if ((e = cat_key(w, cnid, key)) || (e = cat_get(w, key, d, &len))) return op_end(w, e);
	if (g16(d) != 2) return op_end(w, E_WRONGTYPE);
	if (!(f = calloc(1, sizeof *f))) return op_end(w, E_NOMEM);
	fd = d + (rsrc ? CR_RSRC : CR_DATA);
	f->w = w; f->cnid = cnid; f->rsrc = !!rsrc; f->refs = 1;
	f->size = (u64)g32(fd + FD_SIZE) << 32 | g32(fd + FD_SIZE + 4);
	f->ro = d[CR_OWNERFLAGS] & BSD_COMPRESSED ? E_WRITEPROT : f->size > MAXFILE ? E_TOOLARGE : 0;
	if ((e = xl_load(w, &f->x, fd, rsrc, cnid))) { free(f->x.e); free(f); return op_end(w, e); }
	f->chg = f->x.n;
	f->next = w->forks; w->forks = f;
	*out = f;
	return op_end(w, 0);
}

void hw_fork_close(struct hwfork *f)
{
	struct hw *w = f->w;
	struct hwfork **pp;
	int e = 0;
	if (--f->refs > 0) return;
	if (!op_begin(w)) {
		w->mut = 1;
		if (!f->ro && f->grown) e = fork_trim(f, blocks_for(w, f->size));
		if (!e || !w->dead) e = fork_sync(f);           /* no memory to trim: the blocks stay with the file */
		op_end(w, e);
	}
	for (pp = &w->forks; *pp != f; pp = &(*pp)->next) ;
	*pp = f->next;
	free(f->x.e);
	free(f);
}

u32 hw_fork_size(struct hwfork *f) { return f->size > MAXFILE ? MAXFILE : (u32)f->size; }

int hw_size(struct hw *w, u32 cnid, int rsrc, u32 *size)
{
	struct hwfork *f = fork_of(w, cnid, rsrc);
	if (!f) return 0;
	*size = hw_fork_size(f);
	return 1;
}

s32 hw_fork_read(struct hwfork *f, u32 pos, void *buf, u32 len, int *err)
{
	u32 size = hw_fork_size(f);
	if (pos >= size) return 0;
	if (len > size - pos) len = size - pos;
	if (len && xl_io(f->w, &f->x, pos, len, buf, 0)) { *err = E_IO; return -1; }
	return (s32)len;
}

static void fork_touch(struct hwfork *f) { f->dirty = f->touch = 1; f->mtime = now(f->w); }

s32 hw_fork_write(struct hwfork *f, u32 pos, const void *buf, u32 len, int *err)
{
	struct hw *w = f->w;
	u32 old = (u32)f->size, end, had;
	int e;
	if (f->ro) { *err = f->ro; return -1; }
	if (pos > MAXFILE || len > MAXFILE - pos) { *err = E_TOOLARGE; return -1; }
	if (!len) return 0;
	if ((e = op_begin(w))) { *err = e; return -1; }
	end = pos + len;
	if (end > old && (e = fork_extend(f, blocks_for(w, end), AHEAD >> w->bshift))) {
		had = f->x.blocks;
		if (w->dead || e != E_FULL || (u64)had * w->bs <= pos) {
			if (!w->dead) { int e2 = fork_trim(f, blocks_for(w, old)); if (e2) e = e2; }
			*err = op_end(w, e);
			return -1;
		}
		end = had << w->bshift;                         /* below pos + len, so no overflow */
		len = end - pos;
	}
	w->mut = 1;
	if (pos > old && (e = xl_io(w, &f->x, old, pos - old, 0, 1))) goto bad;
	if ((e = xl_io(w, &f->x, pos, len, (u8 *)buf, 1))) goto bad;
	if (end > old) f->size = end;
	fork_touch(f);
	if ((e = op_end(w, 0))) goto bad2;
	return (s32)len;
bad:
	e = op_end(w, e);
bad2:
	*err = e;
	return -1;
}

int hw_fork_setsize(struct hwfork *f, u32 size)
{
	struct hw *w = f->w;
	u32 old = (u32)f->size;
	int e, e2;
	if (f->ro) return f->ro;
	if (size > MAXFILE) return E_TOOLARGE;
	if (size == f->size) return w->dead ? E_WRPROT : 0;
	if ((e = op_begin(w))) return e;
	if (size > old) {
		if ((e = fork_extend(f, blocks_for(w, size), 0))) {
			if (!w->dead && (e2 = fork_trim(f, blocks_for(w, old)))) e = e2;
			return op_end(w, e);
		}
		w->mut = 1;
		if ((e = xl_io(w, &f->x, old, size - old, 0, 1))) return op_end(w, e);
		f->size = size;
		fork_touch(f);
		return op_end(w, 0);
	}
	f->size = size;
	fork_touch(f);
	if ((e = fork_trim(f, blocks_for(w, size)))) { f->size = old; return op_end(w, e); }
	return op_end(w, 0);
}

static int update(struct hw *w, const u8 *key, void (*edit)(void *rec, void *ctx), void *ctx)
{
	u32 buf[62], len, id, lock;
	u8 *d = (u8 *)buf, old[248], *to;
	int e;
	if ((e = cat_get(w, key, d, &len))) return e;
	id = g32(d + CR_ID);
	if ((e = forks_sync(w, id)) || (e = cat_get(w, key, d, &len))) return e;
	memcpy(old, d, len);
	edit(d, ctx);
	lock = d[CR_FLAGS + 1] & CRF_LOCKED;
	memcpy(d, old, CR_CREATED);
	if (len == 248) d[CR_FLAGS + 1] = (u8)((old[CR_FLAGS + 1] & ~CRF_LOCKED) | lock);
	if (len == 248) memcpy(d + CR_FOLDERS, old + CR_FOLDERS, 248 - CR_FOLDERS);
	else memcpy(d + CR_FOLDERS, old + CR_FOLDERS, 4);
	if (!memcmp(d, old, len)) return 0;
	if (!(to = cat_edit(w, id))) return w->err;
	memcpy(to, d, len);
	return 0;
}

int hw_update(struct hw *w, u32 parent, const u16 *name, int n, void (*edit)(void *rec, void *ctx), void *ctx)
{
	u8 key[KEYMAX];
	int e = op_begin(w);
	if (!e && (n < 1 || n > 255)) e = E_NOTFOUND;
	if (!e) {
		key_cat(key, parent, name, (u32)n);
		e = update(w, key, edit, ctx);
	}
	return op_end(w, e);
}

int hw_update_id(struct hw *w, u32 cnid, void (*edit)(void *rec, void *ctx), void *ctx)
{
	u8 key[KEYMAX];
	int e = op_begin(w);
	if (!e && !(e = cat_key(w, cnid, key))) e = update(w, key, edit, ctx);
	return op_end(w, e);
}

/* ---- the volume ---- */

int hw_flush(struct hw *w)
{
	int e = op_begin(w);
	if (!e && !(e = forks_sync(w, 0))) e = flush(w, 1);
	return op_end(w, e);
}

int hw_order(struct hw *w)
{
	int e = op_begin(w);
	if (!e) e = cycle(w);
	return op_end(w, e);
}

int hw_close(struct hw *w)
{
	struct cnode *c;
	struct piece *q;
	int e, k;
	while (w->forks) { w->forks->refs = 1; hw_fork_close(w->forks); }
	e = hw_flush(w);
	while ((c = w->nodes)) { w->nodes = c->next; free(c); }
	while ((q = w->pieces)) { w->pieces = q->next; free(q); }
	for (k = 0; k < 3; k++) { free(w->tr[k].x.e); free(w->tr[k].hdr); free(w->tr[k].tmp); }
	free(w->ax.e);
	free(w->pend);
	free(w->zero);
	free(w);
	return e;
}

static void lay(u64 voloff, u32 len, u8 *buf, u64 off, u32 n, const u8 *src)
{
	u32 k;
	if (off >= voloff + len || off + n <= voloff) return;
	if (off < voloff) { k = (u32)(voloff - off); src += k; n -= k; off = voloff; }
	k = (u32)(off - voloff);
	memcpy(buf + k, src, n < len - k ? n : len - k);
}

static int lay_node(struct tree *t, u32 num, const u8 *src, u64 voloff, u32 len, u8 *buf)
{
	u32 done, k;
	u64 off;
	int e;
	for (done = 0; done < t->nsize; done += k) {
		if ((e = node_seg(t, num, done, &off, &k))) return e;
		lay(voloff, len, buf, off, k, src + done);
	}
	return 0;
}

int hw_overlay(struct hw *w, u64 voloff, u32 len, u8 *buf)
{
	struct cnode *c;
	int k, e;
	for (c = w->nodes; c; c = c->next) if (c->dirty) {
		if (c->whole) lay(voloff, len, buf, c->off, c->t->nsize, c->buf);
		else if ((e = lay_node(c->t, c->num, c->buf, voloff, len, buf))) return e;
	}
	if (!w->dead) for (k = 0; k < 3; k++) if (w->tr[k].on && w->tr[k].hdirty && (e = lay_node(&w->tr[k], 0, w->tr[k].hdr, voloff, len, buf))) return e;
	return 0;
}

/* A special file's tree: 0, an E_ code, or -1 when it is not one this engine knows (TN1150, "B-Trees";
 * node sizes and key lengths: "Catalog File", "Extents Overflow File", "Attributes File") */
static int tree_open(struct hw *w, struct tree *t, u32 id, u32 vhoff)
{
	const u8 *fd = w->vh + vhoff;
	u32 link, seen;
	struct cnode *c;
	u8 b[512];
	int e;
	t->w = w; t->id = id; t->vhoff = vhoff;
	if (!g32(fd + FD_BLOCKS)) return id == ID_ATTRS ? 0 : -1;
	if ((e = xl_load(w, &t->x, fd, 0, id)) || (e = xl_io(w, &t->x, 0, 512, b, 0))) return e;
	t->nsize = g16(b + HR_NSIZE);
	if (t->nsize < 512 || t->nsize > 32768 || (t->nsize & (t->nsize - 1)) || !(g32(b + HR_ATTR) & 2)) return -1;
	if (id != ID_EXTENTS && t->nsize < 4096) return -1;
	if ((u64)t->x.blocks * w->bs < t->nsize) return -1;
	if (!(t->hdr = malloc(t->nsize)) || !(t->tmp = malloc(t->nsize))) return E_NOMEM;
	if ((e = node_io(t, 0, t->hdr, 0))) return e;
	t->depth = g16(t->hdr + HR_DEPTH); t->root = t->mroot = g32(t->hdr + HR_ROOT); t->recs = g32(t->hdr + HR_RECS);
	t->first = g32(t->hdr + HR_FIRST); t->last = g32(t->hdr + HR_LAST);
	t->total = g32(t->hdr + HR_TOTAL); t->nfree = g32(t->hdr + HR_FREE);
	t->maxkey = g16(t->hdr + HR_MAXKEY); t->clump = g32(t->hdr + HR_CLUMP);
	t->var = !!(g32(t->hdr + HR_ATTR) & 4);
	t->cmp = id == ID_CATALOG ? cmp_cat : id == ID_EXTENTS ? cmp_ext : cmp_att;
	if (t->hdr[ND_KIND] != K_HEADER || nrec(t->hdr) != 3 || roff(t, t->hdr, 0) != ND_LEN || roff(t, t->hdr, 2) != HMAP) return -1;
	if (id == ID_CATALOG ? t->maxkey != 516 || !t->var : id == ID_EXTENTS ? t->maxkey != 10 : t->maxkey > KEYMAX - 2 || t->maxkey < 12) return -1;
	if (!t->total || (u64)t->total * t->nsize > (u64)t->x.blocks * w->bs || t->nfree >= t->total || t->depth >= MAXDEPTH) return -1;
	if (!t->depth != !t->root || t->root >= t->total || (id == ID_CATALOG && !t->root)) return -1;
	t->mapbits = (t->nsize - 256) * 8;
	for (link = g32(t->hdr + ND_FLINK), seen = 0; link; link = g32(c->buf + ND_FLINK)) {
		if (++seen > t->total) return -1;
		if (!(c = bt_node(t, link))) return w->err == E_NOMEM ? E_NOMEM : -1;
		if (c->buf[ND_KIND] != K_MAP) return -1;
		t->mapbits += (t->nsize - 20) * 8;
	}
	if (t->mapbits < t->total) return -1;
	t->hint = 1;
	t->on = 1;
	return 0;
}

/* 1: the journal holds nothing. Its header lies in the volume, in the byte order of the machine that wrote it
 * (TN1150, "Journal Header"): start and end are only compared. */
static int journal_empty(struct hw *w, const char **why)
{
	u8 b[512], h[44];
	u64 off;
	u32 fl;
	if (g32(w->vh + VH_JOURNAL) >= w->total || mr(w, (u64)g32(w->vh + VH_JOURNAL) * w->bs, 512, b)) return 0;
	fl = g32(b);
	if (fl & HFS_JOURNAL_NEEDS_INIT_MASK) { *why = "journal not set up yet"; return 0; }
	if (!(fl & HFS_JOURNAL_ON_DISK_MASK) || (fl & HFS_JOURNAL_ON_OTHER_MASK)) return 0;
	off = (u64)g32(b + 36) << 32 | g32(b + 40);
	if (off >= (u64)w->total * w->bs || mr(w, off, sizeof h, h)) return 0;
	fl = g32(h);
	if (fl != HFS_JOURNAL_HEADER_MAGIC && fl != 0x784C4E4A) return 0;
	return !memcmp(h + 8, h + 16, 8);
}

int hw_open(struct vol *v, hfs_volume *hv, struct hw **out, const char **why)
{
	struct hw *w;
	const u8 *h;
	u8 b[512];
	u64 end;
	u32 at, k, i;
	int e = 0;
	*out = 0;
	*why = 0;
	if (!(w = calloc(1, sizeof *w)) || !(w->zero = calloc(1, ZEROS))) { free(w); return E_NOMEM; }
	w->v = v; w->hv = hv;
	w->base = ((u64)v->pstart << 9) + hv->offset;
	h = w->vh;
	if ((e = mr(w, 1024, 512, w->vh))) goto out;
	/* the second volume header, 1024 bytes before the end; the end of a volume in an HFS wrapper stands in its
	 * master directory block: drEmbedExtent at 126 in blocks of drAlBlkSiz at 20 (TN1150, "HFS Wrapper") */
	end = (u64)v->pcount << 9;
	if (hv->offset) {
		if ((e = vol_read(v, ((u64)v->pstart << 9) + 1024, 512, b))) goto out;
		end = (u64)g16(b + 128) * g32(b + 20);
	}
	w->alt = end - 1024;
	w->bs = g32(h + VH_BSIZE); w->total = g32(h + VH_TOTAL);
	at = g32(h + VH_ATTR);
	*why = "locked";
	if (at & (VA_HWLOCK | VA_SWLOCK)) goto no;
	*why = "not unmounted cleanly";
	if (!(at & VA_UNMOUNTED) || (at & (VA_INCONSISTENT | VA_BIT14))) goto no;
	*why = "unknown version";
	w->hfsx = g16(h) == HFS_SIG_HFSX;
	if (!(g16(h) == HFS_SIG_HFSP && g16(h + VH_VERSION) == 4) && !(w->hfsx && g16(h + VH_VERSION) == 5)) goto no;
	*why = "file numbers used up";
	if ((at & VA_REUSED) || g32(h + VH_NEXTID) > ID_MAX) goto no;
	*why = "volume header damaged";
	if (w->bs < 512 || w->bs > 0x100000 || (w->bs & (w->bs - 1)) || w->total < 8 || (u64)w->total * w->bs > end) goto no;
	if (g32(h + VH_FREE) >= w->total || g32(h + VH_NEXTID) < ID_USER) goto no;
	while (w->bs >> w->bshift != 1) w->bshift++;
	*why = "journal with pending changes";
	if ((at & VA_JOURNALED) && !journal_empty(w, why)) goto no;
	*why = "second volume header differs";
	if ((e = mr(w, w->alt, 512, b))) goto out;
	if (memcmp(b, h, 4) || g32(b + VH_BSIZE) != w->bs || g32(b + VH_TOTAL) != w->total) goto no;
	for (k = VH_ALLOC; k + FD_LEN <= 512; k += FD_LEN) if (memcmp(b + k + FD_BLOCKS, h + k + FD_BLOCKS, FD_LEN - FD_BLOCKS)) goto no;
	*why = "unknown catalog format";
	if (!(e = tree_open(w, T_EXT(w), ID_EXTENTS, VH_EXTENTS)) && !(e = tree_open(w, T_CAT(w), ID_CATALOG, VH_CATALOG)))
		e = tree_open(w, T_ATT(w), ID_ATTRS, VH_ATTRS);
	if (!e) e = xl_load(w, &w->ax, h + VH_ALLOC, 0, ID_ALLOC);
	if (e == E_NOMEM) goto out;
	if (e || (u64)w->ax.blocks * w->bs * 8 < w->total) goto no;
	w->clean = 1;
	*why = 0;
	*out = w;
	return 0;
no:
	e = E_WRPROT;
out:
	if (e != E_WRPROT) *why = 0;
	{
		struct cnode *c;
		while ((c = w->nodes)) { w->nodes = c->next; free(c); }
	}
	for (i = 0; i < 3; i++) { free(w->tr[i].x.e); free(w->tr[i].hdr); free(w->tr[i].tmp); }
	free(w->ax.e);
	free(w->zero);
	free(w);
	return e;
}
