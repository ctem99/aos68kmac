/* The Mac's drives: every Mac volume there is, and the image Documents. A Mac volume is read and never written: dev_ask and base_read are the only calls of a device,
 * with commands that read, and an image file of the user's is only read as well (find.c image_read). What the Mac OS writes to one goes into a layer of blocks, in memory first and at
 * each point into a file of its own (journal.h) in the drawer KEPT; what it writes to Documents goes into the image by way of such a file (documents.c).
 *
 * A point is a moment at which the Mac OS has written everything that belongs together: a volume flushed (saves.c), or its master directory block written, which
 * comes last, and nothing after it for a second. Between two points nothing of a volume's catalog reaches a file for good, so a stop at any place leaves
 * the volume as it was at the last one. */
#include <exec/types.h>
#include <exec/io.h>
#include <devices/trackdisk.h>
#include "macprog.h"
#define JD(o, a, b, c) dos(o, a, b, c)
#include "journalw.h"
struct vol vols[VOLS];
u32 disk_n, disk_bytes, layer_n;
static struct MsgPort *port; static u32 window;

/* ---- blocks in memory: those of the layers, and those on their way into Documents ---- */
struct ent { struct ent *next, *later; u32 key, pos, next_pos, *d; u8 fresh, cover, used; };   /* pos: the block's place in the layer's file, 0 none; fresh: since the last point */
#define KEY(v, b) ((v) << 28 | (b))
#define LH 4096
#define SLAB 126
static struct ent *lh[LH], *spare;
static struct slab { struct slab *next; struct ent e[SLAB]; } *slabs;
static u32 held;                                         /* blocks with their contents in memory */
#define HELD_MAX  4096                                   /* 2 MB: above it those that a file holds as well are given back, the ones not used lately first (spill) */
#define FRESH_MAX 1800                                   /* blocks of one volume that wait for a point; the file of Documents takes these at once */

/* a volume's own state */
static struct st {
	struct IOStdReq *io; u32 fh, change; struct jr j;
	struct ent *first, *last; u32 fresh, loose, tried;          /* loose: groups in the file behind its last point */
	u32 base, n; u8 is_open, use32, gone, mdb, quiet, lost, old, user, removable, idle, taken;
} st[VOLS];
static u32 *gb;                                          /* JR_BUF bytes: a group */

static struct ent *find(u32 key) { struct ent *l; for (l = lh[key & (LH - 1)]; l && l->key != key; l = l->next) ; return l; }
static int room(void) { static u32 n, ok; if (!(n++ & 31)) ok = exec(-216, 0, 0, 0, 0) > 0x80000 ? 1 : 0; return ok; }
static struct ent *ent(u32 key)
{
	struct ent *l = find(key); struct slab *s; u32 i;
	if (l) return l;
	if (!spare) {
		if (!room() || !(s = (void *)AllocMem(sizeof *s, 1))) return 0;
		s->next = slabs; slabs = s;
		for (i = 0; i < SLAB; i++) { s->e[i].next = spare; spare = &s->e[i]; }
	}
	l = spare; spare = l->next;
	l->key = key; l->pos = 0; l->d = 0; l->fresh = l->cover = l->used = 0; l->later = 0;
	l->next = lh[key & (LH - 1)]; lh[key & (LH - 1)] = l;
	st[key >> 28].n++; layer_n++;
	return l;
}
static void let_go(struct ent *e) { if (e->d) { FreeMem(e->d, 512); e->d = 0; held--; } }
static void drop(struct ent *e)
{
	struct ent **p;
	for (p = &lh[e->key & (LH - 1)]; *p != e; p = &(*p)->next) ;
	*p = e->next;
	st[e->key >> 28].n--; layer_n--;
	let_go(e); e->next = spare; spare = e;
}
static int hold(struct ent *e) { if (e->d) return 1; if (!room() || !(e->d = (u32 *)AllocMem(512, 1))) return 0; held++; return 1; }
/* Blocks that the layers' files hold too are given back, in turn; one used since the last turn stays for this one. The Mac OS reads the catalog and the
 * bitmap again and again, and each read from the file is a seek through all its blocks of block numbers */
static void spill(void)
{
	static u32 at; u32 k; struct ent *e;
	for (k = 0; k < 2 * LH && held > HELD_MAX; k++, at = (at + 1) & (LH - 1))
		for (e = lh[at]; e; e = e->next) if (e->d && e->pos && !e->fresh && !e->cover) { if (e->used) e->used = 0; else let_go(e); }
}
static void copy(void *d, const void *s, u32 n) { exec(-624, n, 0, s, (u32)d); }

/* ---- reading a volume ---- */
/* the only call of a device: nothing but these commands reaches it */
static int dev_ask(struct st *s, u32 cmd, u32 off, u32 hi, u32 len, void *to)
{
	struct IOStdReq *d = s->io;
	if (cmd != CMD_READ && cmd != 24 /* TD_READ64 */ && cmd != TD_CHANGENUM && cmd != TD_CHANGESTATE && cmd != TD_GETGEOMETRY) return -3;
	d->io_Command = cmd; d->io_Flags = 0; d->io_Offset = off; d->io_Actual = hi; d->io_Length = len; d->io_Data = (APTR)to;
	return (s8)exec(-456, 0, 0, 0, (u32)d);
}
static int raw(u32 v, u32 b, u32 n, void *to)              /* blocks from the start of the unit or file */
{
	struct st *s = &st[v]; int e;
	if (vols[v].image) return image_read(vols[v].image, b << 9, n << 9, (u32)to);
	if (!s->is_open) return 1;
	if (!s->use32) {
		if ((e = dev_ask(s, 24, b << 9, b >> 23, n << 9, to)) != -3) return e;
		s->use32 = 1;
	}
	return (b + n) >> 23 ? 1 : dev_ask(s, CMD_READ, b << 9, 0, n << 9, to);
}
/* the read ahead: lines of 32 KB, the least used one is taken again. A Mac OS reads its resources in small pieces, one behind the other */
#define LINE 64
static struct line { u32 key, used; } line[32];            /* key: KEY(v, b / LINE) + 1, 0 empty */
static u32 lines, *line_mem, line_t, line_miss;
static void lines_drop(u32 v) { u32 i; for (i = 0; i < lines; i++) if (line[i].key && (line[i].key - 1) >> 28 == v) line[i].key = 0; }
/* a disk that is taken out: the same one may come back; another in its place is never read as if it were this one */
static int there(u32 v)
{
	struct st *s = &st[v]; u32 m[128];
	if (!s->is_open || !s->removable) return 1;
	if (dev_ask(s, TD_CHANGESTATE, 0, 0, 0, 0) || s->io->io_Actual) return 0;
	if (dev_ask(s, TD_CHANGENUM, 0, 0, 0, 0)) return 0;
	if (s->io->io_Actual == s->change && !s->gone) return 1;
	s->change = s->io->io_Actual; s->gone = 1; lines_drop(v);
	if (raw(v, vols[v].off + 2, 1, m) || jr_sum(m, 128) != s->base) return 0;
	s->gone = 0;
	return 1;
}
static int base_read(u32 v, u32 b, u32 n, u8 *to)
{
	u32 i, k, m, o, min, size;
	if (v == DOCS) return jr_io(st[v].fh, 0, b, to, n);
	for (; n; n -= m, b += m, to += m * 512) {
		o = b % LINE; m = LINE - o < n ? LINE - o : n; k = KEY(v, b / LINE) + 1;
		for (i = 0; i < lines && line[i].key != k; i++) ;
		if (i == lines) {
			if (!there(v)) return -65;                    /* offLinErr */
			if (!lines) { if (raw(v, vols[v].off + b, m, to)) return -36; continue; }
			for (i = min = 0; i < lines; i++) if (!line[i].key || (line[min].key && line[i].used < line[min].used)) min = i;
			i = min; size = vols[v].blocks - (b - o); if (size > LINE) size = LINE;
			line[i].key = 0; line_miss++;
			if (raw(v, vols[v].off + b - o, size, line_mem + i * LINE * 128)) {
				if (raw(v, vols[v].off + b, m, to)) return -36;    /* a bad block beside those that are asked for */
				continue;
			}
			line[i].key = k;
		}
		line[i].used = ++line_t;
		copy(to, line_mem + (i * LINE + o) * 128, m * 512);
	}
	return 0;
}
static int look(u32 v, u32 b, u32 n, u8 *to)
{
	struct ent *e, *f; u32 i, k; int r = base_read(v, b, n, to);
	if (r) return r;
	if (st[v].n) for (i = 0; i < n; i += k) {
		k = 1;
		if (!(e = find(KEY(v, b + i)))) continue;
		if (e->d) { copy(to + i * 512, e->d, 512); e->used = 1; continue; }
		while (i + k < n && (f = find(KEY(v, b + i + k))) && !f->d && f->pos == e->pos + k) k++;      /* one behind the other in the file: one request */
		if (jr_io(st[v].j.fh, 0, e->pos, to + i * 512, k)) return -36;
		if (k <= 8) for (r = 0; r < (int)k; r++) if ((f = find(KEY(v, b + i + r))) && hold(f)) { copy(f->d, to + (i + r) * 512, 512); f->used = 1; }
	}
	spill();
	/* The layer ends with a point, at which all structures of the volume were written: its master directory block says so (drAtrb, bit 8: unmounted properly).
	 * Without that the Mac OS examines the volume when it starts, and after an installer's 6,400 blocks in the layer it did not come up again */
	if (v != DOCS && b <= 2 && b + n > 2 && find(KEY(v, 2))) W((u32)to + (2 - b) * 512 + 10) |= 0x0100;
	shell_lay(v, b, n, (u32)to);                         /* the opener in the Finder's place: read, never written */
	pic_wrote((u32)to, n * 512);
	return 0;
}
#ifdef COVER
static int disk_cover(u32 place, u32 block, const void *b)      /* a block laid over a volume for this run alone, in no file */
{
	struct ent *e = ent(KEY(place, block));
	if (!e || !hold(e)) return 0;
	copy(e->d, b, 512); if (!e->pos) e->cover = 1;
	return 1;
}
#endif

/* ---- the layers' files ---- */
static void hex(char *p, u32 x) { u32 i; for (i = 0; i < 8; i++, x <<= 4) p[i] = "0123456789ABCDEF"[x >> 28]; p[8] = 0; }
static char *put(char *p, const char *s) { while (*s) *p++ = *s++; *p = 0; return p; }
/* a volume by its creation date, size and name (Inside Macintosh: Files, "Master Directory Blocks": drCrDate 2, drNmAlBlks 18, drVN 36) */
static u32 volume_id(const u8 *m)
{
	u32 id[9], i;
	id[0] = W(m + 2) << 16 | W(m + 4); id[1] = W(m + 18);
	for (i = 0; i < 28; i += 4) id[2 + i / 4] = i > (u32)m[36] ? 0 : L(m + 36 + i);
	return jr_sum(id, 9);
}
/* a layer's file: Changes-ID.1 or .2, by turns: the next one is whole before the one in use is deleted */
static void layer_name(struct jr *j, const char *end) { char *p = put(j->name, KEPT "/Changes-"); hex(p, j->id); put(p + 8, end); }
static int layer_next(struct st *s, struct jr *n, u32 blocks)
{
	u32 i;
	*n = s->j; n->era++;
	for (i = 0; n->name[i]; i++) ;
	n->name[i - 1] ^= '1' ^ '2';
	return jr_new(n, blocks);
}
static void layer_turn(struct st *s, struct jr *n)
{
	dos(-36, s->j.fh, 0, 0); dos(-72, (u32)s->j.name, 0, 0);
	s->j = *n;
}
/* the same groups in a larger file */
static int layer_grow(struct st *s, u32 need)
{
	struct jr n; u32 *b, at, k, bad = 0, more = s->j.size < 32768 ? s->j.size : 32768;
	if (more < need) more = need;
	if (layer_next(s, &n, s->j.size + more) && layer_next(s, &n, s->j.at + need)) return 1;
	if (!(b = (u32 *)AllocMem(JR_BUF, 1))) bad = 1;
	for (at = 1; at < s->j.at && !bad; at += k) {
		k = s->j.at - at < JR_MAX ? s->j.at - at : JR_MAX;
		bad = jr_io(s->j.fh, 0, at, b, k) || jr_io(n.fh, 1, at, b, k);
	}
	if (b) FreeMem(b, JR_BUF);
	if (!bad) { jr_flush(n.fh); bad = jr_header(&n); }
	if (bad) { dos(-36, n.fh, 0, 0); dos(-72, (u32)n.name, 0, 0); return 1; }
	layer_turn(s, &n);
	return 0;
}
static int layer_put(struct st *s, u32 n, u32 point)
{
	int r = jr_put(&s->j, gb, n, point);
	return r == 2 ? layer_grow(s, n + 1) || jr_put(&s->j, gb, n, point) : r;
}
static int layer_read(u32 v)                /* the blocks' places out of the file */
{
	struct jr *j = &st[v].j; struct ent *e; u32 end, at, i;
	jr_scan(j, gb); end = j->at; jr_first(j);
	while (j->at < end) {
		at = j->at;
		if (!jr_next(j, gb)) return 1;
		for (i = 0; i < gb[1]; i++) {
			if (gb[5 + i] >= vols[v].blocks) continue;
			if (!(e = ent(KEY(v, gb[5 + i])))) return 1;
			e->pos = at + 1 + i;
		}
	}
	return 0;
}
static void layer_open(u32 v)
{
	struct st *s = &st[v]; struct jr *j = &s->j, o; char name[60]; int r, r2;
	layer_name(j, ".1"); r = jr_open(j); if (r == 1 && dos(-132, 0, 0, 0) != 205) s->taken = 1;       /* there, but not to be had: another run's */
	o = *j; layer_name(&o, ".2"); r2 = jr_open(&o); if (r2 == 1 && dos(-132, 0, 0, 0) != 205) s->taken = 1;
	if (s->taken) { if (!r) dos(-36, j->fh, 0, 0); if (!r2) dos(-36, o.fh, 0, 0); j->fh = 0; mlog("disk: %s is in use\n", j->name); return; }
	if (!r2 && (r || (s32)(o.era - j->era) > 0)) { struct jr t = *j; int k = r; *j = o; r = r2; o = t; r2 = k; }
	if (!r2) dos(-36, o.fh, 0, 0);
	if (r2 != 1) dos(-72, (u32)o.name, 0, 0);                /* the elder, or one that a stop has left without a header */
	if (r) { if (r == 2) dos(-72, (u32)j->name, 0, 0); return; }
	if (j->base == s->base && !layer_read(v)) { s->user = j->user; mlog("disk: %s: %d blocks\n", j->name, s->n); return; }
	/* the volume was written by somebody else since: its blocks and these do not make a volume together */
	mlog("disk: %s does not fit its volume any more, put aside\n", j->name);
	s->old = j->user; dos(-36, j->fh, 0, 0); j->fh = 0;
	put(name, j->name); layer_name(j, ".old"); dos(-72, (u32)j->name, 0, 0); dos(-78, (u32)name, (u32)j->name, 0); layer_name(j, ".1");
	{ u32 i; struct ent *e, *n; for (i = 0; i < LH; i++) for (e = lh[i]; e; e = n) { n = e->next; if (e->key >> 28 == v) drop(e); } }
}
static int layer_make(u32 v)
{
	struct st *s = &st[v]; u32 now[3], l;
	if (s->lost || s->taken) { s->lost = 1; return 1; }
	l = docs_free() / 64; if (l < 2048 || v) l = 2048; if (l > 4096) l = 4096;      /* the start volume's: a 64th of what is free, 1 to 2 MB; another's: 1 MB */
	layer_name(&s->j, ".1");
	dos(-192, (u32)now, 0, 0); s->j.gen = s->j.id ^ now[0] << 24 ^ now[1] << 13 ^ now[2]; s->j.era = 0; s->j.base = s->base; s->j.user = s->user;
	while (l >= 256 && jr_make(&s->j, l)) l = l > 2048 ? 2048 : l / 2;
	if (l < 256) { s->j.fh = 0; s->lost = 1; mlog("disk: no file %s: the layer is in memory alone\n", s->j.name); return 1; }
	return 0;
}
/* the fresh blocks of a volume into its file, in the order they came */
static int layer_write(u32 v, u32 point, u32 clean)
{
	struct st *s = &st[v]; struct ent *e = s->first, *a; u32 n, at;
	if (!e && !(point && s->loose)) return 0;
	do {
		for (n = 0, a = e; e && n < JR_MAX; e = e->later, n++) {
			gb[5 + n] = e->key & 0xFFFFFFF; copy(gb + 128 + n * 128, e->d, 512);
			if (gb[5 + n] == 2 && clean) W((u32)(gb + 128 + n * 128) + 10) |= 0x0100;      /* drAtrb, bit 8: unmounted properly */
		}
		at = s->j.at + 1;
		if (v == DOCS ? docs_put(gb, n, point && !e) : layer_put(s, n, point && !e)) return 1;
		s->loose = 1;
		if (v != DOCS) for (; n--; a = a->later) a->pos = at++;
	} while (e);
	if (v != DOCS) jr_flush(s->j.fh);
	if (point) s->loose = 0;
	return 0;
}
static void aged(u32 v, int gone)           /* the fresh blocks are none any more */
{
	struct st *s = &st[v]; struct ent *e, *n;
	for (e = s->first; e; e = n) { n = e->later; e->later = 0; e->fresh = e->cover = 0; if (gone) drop(e); }
	s->first = s->last = 0; s->fresh = 0;
	spill();
}
/* the blocks that count alone into a new file, when they are less than half of it. In the order of the file: a seek of the filesystem to a place before the
 * last one goes through the file's blocks of block numbers from the start, and 14,000 of them stopped an installer for minutes */
static void layer_pack(u32 v)
{
	struct st *s = &st[v]; struct jr n, r = s->j; struct ent *e; u32 i, k = 0, g, bad = 0, end = s->j.at, live = 0, done = 0, *b;
	for (i = 0; i < LH; i++) for (e = lh[i]; e; e = e->next) if (e->key >> 28 == v && e->pos) live++;
	if (!live || end < s->j.size / 2 || end < live * 2 || !(b = (u32 *)AllocMem(JR_BUF, 1))) return;
	if (layer_next(s, &n, live * 2 < 2048 ? 2048 : live * 2)) { FreeMem(b, JR_BUF); return; }
	n.gen++; jr_first(&n); jr_first(&r);
	while (r.at < end && !bad) {
		g = r.at + 1;
		if (!jr_next(&r, b) || (r.whole && b[1] && jr_io(r.fh, 0, g, b + 128, b[1]))) { bad = 1; break; }
		for (i = 0; i < b[1] && !bad; i++) if ((e = find(KEY(v, b[5 + i]))) && e->pos == g + i) {
			gb[5 + k] = b[5 + i]; copy(gb + 128 + k * 128, b + 128 + i * 128, 512);
			e->next_pos = n.at + 1 + k; done++;
			if (++k == JR_MAX) { bad = jr_put(&n, gb, k, 0); k = 0; }
		}
	}
	FreeMem(b, JR_BUF);
	if (!bad) bad = done != live || jr_put(&n, gb, k, 1);
	if (!bad) { jr_flush(n.fh); bad = jr_header(&n); }
	if (bad) { dos(-36, n.fh, 0, 0); dos(-72, (u32)n.name, 0, 0); return; }
	for (i = 0; i < LH; i++) for (e = lh[i]; e; e = e->next) if (e->key >> 28 == v && e->pos) e->pos = e->next_pos;
	layer_turn(s, &n);
	mlog("disk: %s: %d blocks of %d\n", s->j.name, live, end);
}

/* ---- writing ---- */
/* Documents, more than its file takes between two points: the files' own blocks go to their places at once, where nothing points to them yet; the volume's structures
 * (up to the first allocation block, the extents and the catalog file: drAlBlkSiz 20, drAlBlSt 28, drXTExtRec 134, drCTExtRec 150) wait for the point */
static int docs_push(void)
{
	struct st *s = &st[DOCS]; struct ent *e, *n, *keep = 0, *tail = 0; u32 m[128], i, b, a, left = 0, size, k, first = 0; const u16 *x;
	if (look(DOCS, 2, 1, (u8 *)m)) return 1;
	size = L((u32)m + 20) / 512;
	for (e = s->first, k = 0; ; e = e->later) {
		b = e ? e->key & 0xFFFFFFF : 0; a = 0;
		if (e) {
			a = b < W((u32)m + 28) || b >= vols[DOCS].blocks - 2;
			for (i = 0; i < 6 && !a; i++) { x = (const u16 *)((u32)m + (i < 3 ? 134 + i * 4 : 150 + (i - 3) * 4)); a = (b - W((u32)m + 28)) / size - x[0] < x[1]; }
			e->fresh = a ? 1 : 2;
		}
		if (k && (!e || a || k == JR_MAX || b != first + k)) {
			if (jr_io(s->fh, 1, first, gb, k)) { for (e = s->first; e; e = e->later) e->fresh = 1; return 1; }
			k = 0;
		}
		if (!e) break;
		if (a) continue;
		if (!k) first = b;
		copy(gb + k++ * 128, e->d, 512);
	}
	for (e = s->first; e; e = n) {              /* what is in the image now need not be held */
		n = e->later; e->later = 0;
		if (e->fresh == 2) { drop(e); continue; }
		if (tail) tail->later = e; else keep = e;
		tail = e; left++;
	}
	s->first = keep; s->last = tail; s->fresh = left;
	return 0;
}
static int point(u32 v, u32 clean)
{
	struct st *s = &st[v]; struct ent *e; u32 m[128];
	s->mdb = s->quiet = 0;
	if (!s->fresh && !s->loose) return 0;
	if (s->tried == s->fresh + 1) return 1;             /* it failed, and nothing new has come */
	s->tried = s->fresh + 1;
	if (v == DOCS) {
		if (layer_write(v, 1, clean) || docs_apply(gb)) { s->lost = 1; return 1; }
		s->lost = 0; s->tried = 0;
		aged(v, 1);
		return 0;
	}
	/* a volume that was mounted and no more: its master directory block, written with the date, is worth no file */
	if (!s->j.fh && !s->loose) { for (e = s->first; e && ((e->key & 0xFFFFFFF) == 2 || (e->key & 0xFFFFFFF) >= vols[v].blocks - 2); e = e->later) ; if (!e) { s->tried = 0; s->idle = 1; return 0; } }
	if (!s->j.fh && layer_make(v)) return 1;
	/* AmigaOS or another computer has written on the volume: the layer does not fit it */
	if (there(v) && !raw(v, vols[v].off + 2, 1, m) && jr_sum(m, 128) != s->base) {
		if (!s->lost) mlog("disk: the volume below %s was changed\n", s->j.name);
		s->lost = 1; return 1;
	}
	if (layer_write(v, 1, clean)) { if (!s->lost) mlog("disk: %s cannot be written\n", s->j.name); s->lost = 1; return 1; }
	s->lost = 0; s->tried = 0;
	aged(v, 0);
	if (s->j.at > s->j.size / 4 * 3) layer_pack(v);        /* before it has to grow */
	return 0;
}
/* too many blocks since the last point, or no memory for more */
static void relieve(u32 v)
{
	struct st *s = &st[v];
	if (v == DOCS) { if (s->fresh && docs_push()) return; if (s->fresh > FRESH_MAX / 2) point(v, 0); return; }
	if (!s->j.fh && layer_make(v)) return;
	if (!layer_write(v, 0, 0)) aged(v, 0);
}
static int write(u32 v, u32 b, u32 n, const u8 *from)
{
	struct st *s = &st[v]; struct ent *e; u32 i;
	for (i = 0; i < n; i++) {
		if (v == DOCS && b + i < 2) continue;             /* boot blocks: the mark that the image is ours is there (documents.c) */
		if (!(e = ent(KEY(v, b + i))) || !hold(e)) {
			if (e && !e->fresh && !e->pos) drop(e);
			relieve(v);
			if (!(e = ent(KEY(v, b + i))) || !hold(e)) { if (e && !e->fresh && !e->pos) drop(e); return -34; }   /* dskFulErr */
		}
		copy(e->d, from + i * 512, 512); e->used = 1;
		if (!e->fresh) { e->fresh = 1; e->later = 0; if (s->last) s->last->later = e; else s->first = e; s->last = e; s->fresh++; }
	}
	s->quiet = 0; s->tried = 0; s->idle = 0; s->mdb = b + n == 3 || b + n >= vols[v].blocks - 1;
	if (s->fresh >= FRESH_MAX && (v == DOCS || !s->lost)) relieve(v);
	return 0;
}
/* a request of the Mac OS: place, write, offset, length, address */
static s32 serve(u32 *a)
{
	u32 v = a[0], b = a[2] / 512, n = a[3] / 512;
	disk_n++; disk_bytes += a[3];
	if ((a[2] | a[3]) & 511 || b + n > vols[v].blocks || b + n < b) return -50;      /* paramErr */
	return a[1] ? write(v, b, n, (u8 *)a[4]) : look(v, b, n, (u8 *)a[4]);
}
int disk_read(u32 v, u32 off, u32 len, u32 to) { u32 a[5] = { v, 0, off, len, to }; return serve(a); }
s32 disk_point(u32 *a) { struct point *p = (struct point *)a; return point(p->place, p->clean); }
s32 disk_saved(u32 *a)
{
	struct st *s = &st[a[0]];
	s->user = 1;
	if (s->j.fh && !s->j.user) { s->j.user = 1; jr_header(&s->j); }
	return 0;
}
u32 disk_waits(u32 v) { return st[v].idle ? 0 : st[v].fresh + st[v].loose; }
u32 disk_state(u32 v) { return (st[v].user ? DS_USER : 0) | (st[v].lost ? DS_LOST : 0) | (st[v].old ? DS_OLD : 0); }

/* ---- the drives found ---- */
static int volume(u32 v)                /* the first HFS partition of an Apple partition map, or a bare volume; HFS+ in a wrapper is one too */
{
	struct st *s = &st[v]; u32 i, n = 1, off = 0, blocks = 0, b[128]; u8 *m = (u8 *)b;
	if (vols[v].blocks) { off = vols[v].off; blocks = vols[v].blocks; vols[v].blocks = 0; }      /* find.c has looked */
	else if (raw(v, 1, 1, b)) return 0;
	else if (W(m) == 0x504D) for (i = 1; i <= n; i++) {
		if (raw(v, i, 1, b) || W(m) != 0x504D) return 0;
		n = b[1];
		if (b[12] == 0x4170706C && b[13] == 0x655F4846) { off = b[2]; blocks = b[3]; break; }
	}
	if (raw(v, off + 2, 1, b)) return 0;
	if (W(m) != 0x4244) return 0;
	if (!blocks) blocks = W(m + 18) * (L(m + 20) / 512) + W(m + 28) + 2;      /* the volume header's block count and size */
	if (blocks >> 23) { mlog("disk: a volume of more than 4 GB is left out\n"); return 0; }   /* the driver's position is a long, in bytes */
	s->base = jr_sum(b, 128); s->j.id = volume_id(m);
	for (i = 0; i < DOCS; i++) if (i != v && vols[i].blocks && st[i].base == s->base && st[i].j.id == s->j.id) return 0;      /* the same volume by another unit */
	vols[v].off = off; vols[v].blocks = blocks;
	{ char name[28]; for (i = 0; i < m[36] && i < 27; i++) name[i] = m[37 + i]; name[i] = 0; mlog("drive %d: %s, unit %d, from block %d, %d blocks\n", DRIVE + v, name, vols[v].unit, off, blocks); }
	return 1;
}
static void leave(u32 v)
{
	struct st *s = &st[v];
	if (s->is_open) exec(-450, 0, 0, 0, (u32)s->io);
	if (s->io) exec(-660, 0, 0, (u32)s->io, 0);
	s->is_open = 0; s->io = 0; s->fh = 0; vols[v].blocks = 0;
}
static int enter(u32 v, int cd)             /* cd: only a CD-ROM drive is wanted */
{
	struct st *s = &st[v]; struct DriveGeometry g;
	if (!vols[v].image) {                      /* an image file is open: find.c */
		if (!(s->io = (void *)exec(-654, sizeof *s->io, 0, (u32)port, 0))) return 0;
		if (lc(SysBase, -444, vols[v].unit, 0, 0, 0, (u32)"macscsi.device", (u32)s->io, 0, 0)) { leave(v); return 0; }
		s->is_open = 1;
		if (dev_ask(s, TD_CHANGESTATE, 0, 0, 0, 0) || s->io->io_Actual) { leave(v); return 0; }
		if (!dev_ask(s, TD_CHANGENUM, 0, 0, 0, 0)) s->change = s->io->io_Actual;
		g.dg_DeviceType = 0; g.dg_Flags = DGF_REMOVABLE;
		dev_ask(s, TD_GETGEOMETRY, 0, 0, sizeof g, &g);
		s->removable = (g.dg_Flags & DGF_REMOVABLE) != 0;
		if (cd && g.dg_DeviceType != DG_CDROM) { leave(v); return 0; }
	}
	if (!volume(v)) { leave(v); return 0; }
	return 1;
}
/* the other Mac volumes: units 8 to 15 of macscsi.device each show one (docs/cd-hfs.md "Mac volumes"), a CD-ROM drive has a SCSI ID's unit */
static void others(void)
{
	u32 v = 1, u;                          /* 7, the first CD-ROM drive once more, is not asked */
	for (u = 8; u < 23; u++) {
		while (v < DOCS && (vols[v].unit != NO_UNIT || vols[v].image)) { if (!vols[v].blocks) enter(v, 0); v++; }
		if (v == DOCS) return;
		vols[v].unit = u < 16 ? u : u - 16;
		if (!enter(v, u >= 16)) vols[v].unit = NO_UNIT;
	}
}
static const char *disk_open(const struct args *a)
{
	u32 v, i;
	/* pr_WindowPtr: a full or write-protected disk is an answer here, not DOS's requester, behind which the Mac OS would stand still */
	i = exec(-294, 0, 0, 0, 0); if (!window) { window = L(i + 184) + 1; if (!window) window = 1; L(i + 184) = ~0u; }
	if (!(port = (void *)exec(-666, 0, 0, 0, 0)) || !(gb = (u32 *)AllocMem(JR_BUF, 1))) return "There is not enough free memory.";
	i = exec(-216, 0, 0, 0, 0) >> 20;                        /* the Mac's own memory comes after this (main.c) */
	for (lines = i > 24 ? 32 : i > 12 ? 16 : 8; lines >= 4 && !(line_mem = (u32 *)AllocMem(lines * LINE * 512, 1)); lines /= 2) ;
	if (lines < 4) lines = 0;
	if (!enter(0, 0)) return "No Macintosh volume was found.";
	others();
	for (v = 0; v < DOCS; v++) if (vols[v].blocks) layer_open(v);
	st[DOCS].fh = docs_open(&vols[DOCS].blocks); vols[DOCS].unit = DOCS_UNIT;
#ifdef COVER
	/* make CDEF=-DCOVER, for tests: SYS:Layer, blocks laid over the first volume: LAYR, a count, the block numbers, the blocks */
	{
		u32 fh = dos(-30, (u32)"SYS:Layer", 1005, 0), h[2], i, *k, b[128];
		if (fh && dos(-42, fh, (u32)h, 8) == 8 && h[0] == 0x4C415952 && (k = (u32 *)AllocMem(h[1] * 4, 1))) {
			dos(-42, fh, (u32)k, h[1] * 4);
			for (i = 0; i < h[1]; i++) { dos(-42, fh, (u32)b, 512); disk_cover(0, k[i], b); }
			FreeMem(k, h[1] * 4);
		}
		if (fh) dos(-36, fh, 0, 0);
	}
#endif
	return 0;
}
static void disk_tick(u32 n)
{
	u32 v;
	(void)n;
	for (v = 0; v < VOLS; v++) if (st[v].mdb && ++st[v].quiet > 60) { st[v].quiet = 0; if (!st[v].lost) point(v, 0); }
}
static void disk_close(void)
{
	u32 v, i; struct slab *s;
	for (v = 0; v < VOLS; v++) {
		if (st[v].mdb || st[v].tried) { st[v].tried = st[v].lost = 0; point(v, 0); }
		if (st[v].fresh) mlog("disk: drive %d: %d blocks since the last point are left out\n", DRIVE + v, st[v].fresh);
		if (v == DOCS || !st[v].j.fh) continue;
		if (!st[v].loose) layer_pack(v);
		if (!st[v].loose) jr_close(&st[v].j); else dos(-36, st[v].j.fh, 0, 0);
		st[v].j.fh = 0;
	}
	docs_close();
	for (v = 0; v < VOLS; v++) leave(v);
	for (i = 0; i < LH; i++) while (lh[i]) drop(lh[i]);
	while ((s = slabs)) { slabs = s->next; FreeMem(s, sizeof *s); }
	spare = 0;
	mlog("disk: %d requests, %d bytes, %d lines read\n", disk_n, disk_bytes, line_miss);
	if (lines) FreeMem(line_mem, lines * LINE * 512);
	if (gb) FreeMem(gb, JR_BUF);
	if (port) exec(-672, 0, 0, (u32)port, 0);
	lines = 0; gb = 0; port = 0;
	if (window) { L(exec(-294, 0, 0, 0, 0) + 184) = window - 1; window = 0; }
}
static int disk_forget(void)
{
	static u32 fib[65] __attribute__((aligned(4))); u32 l = dos(-84, (u32)KEPT, -2, 0), n = 0, i, again; char name[60], *p, *f = (char *)fib + 8;
	if (!l) return 0;
	do {                                                    /* from the start again after each: ExNext and a file deleted in between do not go together */
		again = 0;
		if (dos(-102, l, (u32)fib, 0)) while (!again && dos(-108, l, (u32)fib, 0)) {
			for (i = 0; i < 8 && f[i] == "Changes-"[i]; i++) ;
			if (i == 8) { p = put(name, KEPT "/"); put(p, f); again = dos(-72, (u32)name, 0, 0); n += again != 0; }
		}
	} while (again);
	dos(-90, l, 0, 0);
	return n;
}
void disk_discard(void)
{
	dos(-948, (u32)(disk_forget() ? "The changes kept for Macintosh volumes were deleted.\n" : "No changes to Macintosh volumes were deleted: there are none, or they are in use.\n"), 0, 0);      /* PutStr */
}
const struct part disk_part = { disk_open, 0, disk_tick, disk_close };

/* the Mac's side */
static const u16 t_DrvrInstall[] = { 0xA43D, 0x4E75 }, t_AddDrive[] = { 0xA04E, 0x4E75 }, t_NewPtrSysClear[] = { 0xA71E, 0x4E75 };
static u32 disk_ref;
static void name(u32 p, char *b) { u32 i, n = p ? MB(p) : 0; for (i = 0; i < n && i < 31; i++) b[i] = MB(p + 1 + i); b[i] = 0; }
static void install(u32 *r)
{
	u32 tab = ML(0x11C), i, dce, q;
	char b[32];
	name(ML(r[8] + 0x12), b); mlog("gate: open of %s\n", b);
	for (i = 48; i < 64 && ML(tab + i * 4); i++) ;
	disk_ref = ~i;
	mlog("gate: disk driver, unit %d: %d\n", i, mac_trap(t_DrvrInstall, (u32)drv_disk, disk_ref));
	dce = ML(ML(tab + i * 4));
	ML(dce) = (u32)drv_disk; MW(dce + 4) = (W((u32)drv_disk) & ~0x40) | 0x20;      /* a pointer, not a handle; open */
	for (i = 0; i < VOLS; i++) if (vols[i].blocks) {
		mac_trap(t_NewPtrSysClear, 0, 32); q = trap_a0;       /* the drive queue's element, behind its four flag bytes */
		ML(q) = 0x00080000;                /* not ejectable, in place */
		MW(q + 4 + 4) = 1; MW(q + 4 + 10) = 0; MW(q + 4 + 12) = vols[i].blocks; MW(q + 4 + 14) = vols[i].blocks >> 16;
		mlog("gate: drive %d, %d blocks: %d\n", DRIVE + i, vols[i].blocks, mac_trap(t_AddDrive, q + 4, (DRIVE + i) << 16 | (disk_ref & 0xFFFF)));
	}
	saves_start();
	r[0] = -43;
}
/* the driver (Inside Macintosh: Devices, "Writing a Device Driver"): op 0 open, 1 prime, 2 control, 3 status */
static u32 disk(u32 op, u32 pb, u32 dce)
{
	u32 a[5], c;
	s32 e;
	if (op == 0) return 0;
	if (op == 1) {
		c = MW(pb + 22) - DRIVE;                               /* the drive */
		if (c >= VOLS || !vols[c].blocks) return -56;
		a[0] = c; a[1] = (MB(pb + 7) & 0xFF) == 3; a[2] = ML(dce + 16); a[3] = ML(pb + 36); a[4] = ha(ML(pb + 32));
		e = host_call(serve, a);
		ML(pb + 40) = e ? 0 : a[3]; if (!e) ML(dce + 16) = a[2] + a[3];
		return e;
	}
	c = MW(pb + 26);
	mlog("disk: %s %d\n", op == 2 ? "control" : "status", c);
	return op == 2 ? (c == 65 ? 0 : -17) : -18;
}
void disk_gate(struct gate *g)
{
	u32 op = g->op & 15;
	if (op == 4) install(g->r); else if (op > 4) saves_gate(g); else g->r[0] = disk(op, g->r[8], g->r[9]);
}
