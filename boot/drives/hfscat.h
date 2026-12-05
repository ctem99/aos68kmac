/* HFS catalog lookups for the drives module (drives.c), the Early Startup Control (cart/bootmenu/
 * bootmenu.c) and the Kickstart extension's file reader (cart/floppy/adffile.c), on a volume read block
 * by block through a callback: a file of a directory by name (its size, file number and first three
 * extents), a directory of a directory by name (its ID), the directories of a directory, a directory's
 * parent and name (its thread record), the place of a fork's allocation block in any number of extents.
 * Inside Macintosh: Files, "Data Organization on Volumes": master directory block at block 2 (drSigWord
 * 'BD' +0, drAlBlkSiz +20, drAlBlSt +28, drCTExtRec +150); B*-tree nodes of 512 bytes (ndFLink +0,
 * ndType +8: 0 index, -1 leaf, ndNRecs +10, record offsets from the end); header record at node 0 + 14
 * (bthRoot +2); catalog key: ckrKeyLen +0, ckrParID +2, ckrCName +6; index record: key, then the child
 * node; directory record: cdrType 1, dirDirID +6; file record: cdrType 2, filFlNum +20, filLgLen +26, filExtRec +74;
 * directory thread record: cdrType 3,
 * thdParID +10, thdCName +14. Keys order by parent ID first, and the key with the empty name (the
 * thread record) is the first of its parent ID, so the descent compares parent IDs only and the leaf
 * chain is read on from there.
 * Extents: a fork's first three extents are in its catalog record (the catalog file's: drCTExtRec), the
 * further ones in the extents overflow file (drXTExtRec +134, itself in three extents), a B*-tree of
 * the same node form: key xkrKeyLen 7 +0, xkrFkType +1 (0 data fork), xkrFNum +2 (file number; the
 * catalog file: 4), xkrFABN +6 (the fork's allocation block the record starts at), then three extents
 * (first allocation block, count). Keys order by file number, fork type, allocation block (libhfs
 * record.c r_compareextkeys), so the record of a block is the last one with a key up to (file, fork,
 * block). */
#ifndef HFSCAT_H
#define HFSCAT_H
struct hcat {
	int  (*rd)(void *ctx, unsigned int lba, void *buf);   /* one 512-byte block of the drive; 0 = read */
	void  *ctx;
	unsigned int start;                                   /* first block of the volume */
	unsigned int ab, abst, ext[6], xt[6];
	unsigned int x_id, x_abn, x_ext[6];                   /* the extents overflow record read last: its file and first block */
	unsigned char nb[512], xb[512];                       /* a catalog node, a node of the extents overflow file */
};
static unsigned int hc_w(const unsigned char *p) { return ((unsigned int)p[0] << 8) | p[1]; }
static unsigned int hc_l(const unsigned char *p) { return (hc_w(p) << 16) | hc_w(p + 2); }

static int hcat_open(struct hcat *c)
{
	int k;
	if (c->rd(c->ctx, c->start + 2, c->nb) || c->nb[0] != 'B' || c->nb[1] != 'D') return -1;
	c->ab = hc_l(c->nb + 20); c->abst = hc_w(c->nb + 28);
	if (!c->ab || c->ab % 512) return -1;
	for (k = 0; k < 6; k++) { c->ext[k] = hc_w(c->nb + 150 + 2 * k); c->xt[k] = hc_w(c->nb + 134 + 2 * k); }
	c->x_id = 0;
	return 0;
}
/* allocation block *a of a fork among three extents: its allocation block on the volume and (left) the
 * blocks from it to the end of its extent; 0 = found, else *a less the blocks of the three */
static int hc_in3(const unsigned int *ext, unsigned int *a, unsigned int *blk, unsigned int *left)
{
	unsigned int k;
	for (k = 0; k < 3; k++) {
		if (*a < ext[2 * k + 1]) {
			*blk = ext[2 * k] + *a;
			if (left) *left = ext[2 * k + 1] - *a;
			return 0;
		}
		*a -= ext[2 * k + 1];
	}
	return -1;
}
static int hcat_xnode(struct hcat *c, unsigned int n)     /* node n of the extents overflow file into xb */
{
	unsigned int per = c->ab / 512, a = n / per, blk;
	if (hc_in3(c->xt, &a, &blk, 0)) return -1;
	return c->rd(c->ctx, c->start + c->abst + blk * per + n % per, c->xb);
}
/* the extents overflow record that holds allocation block abn of the data fork of file id, into x_id,
 * x_abn and x_ext; 0 = found */
static int hcat_xfind(struct hcat *c, unsigned int id, unsigned int abn)
{
	unsigned int n, depth, k;
	if (c->x_id == id && abn >= c->x_abn && abn - c->x_abn < c->x_ext[1] + c->x_ext[3] + c->x_ext[5]) return 0;
	c->x_id = 0;
	if (hcat_xnode(c, 0)) return -1;
	n = hc_l(c->xb + 16);
	for (depth = 0; n && depth < 16; depth++) {
		unsigned int r, nrec, leaf, hit = 0, child = 0;
		if (hcat_xnode(c, n)) return -1;
		leaf = (signed char)c->xb[8] == -1;
		if (!leaf && c->xb[8]) return -1;
		nrec = hc_w(c->xb + 10);
		for (r = 0; r < nrec; r++) {
			unsigned int o = hc_w(c->xb + 510 - 2 * r), f;
			if (o > 492 || c->xb[o] != 7) return -1;
			f = hc_l(c->xb + o + 2);
			if ((r || leaf) && (f > id || (f == id && (c->xb[o + 1] || hc_w(c->xb + o + 6) > abn)))) break;
			hit = o;
			child = hc_l(c->xb + o + 8);
		}
		if (leaf) {
			if (!hit || hc_l(c->xb + hit + 2) != id || c->xb[hit + 1]) return -1;
			c->x_abn = hc_w(c->xb + hit + 6);
			for (k = 0; k < 6; k++) c->x_ext[k] = hc_w(c->xb + hit + 8 + 2 * k);
			if (abn - c->x_abn >= c->x_ext[1] + c->x_ext[3] + c->x_ext[5]) return -1;
			c->x_id = id;
			return 0;
		}
		n = child;
	}
	return -1;
}
/* allocation block a of the data fork of file id (ext: the three extents of its catalog record): its
 * allocation block on the volume in *blk and (left) the fork's blocks from it to the end of its extent;
 * 0 = found */
static int hcat_fork(struct hcat *c, unsigned int id, const unsigned int *ext, unsigned int a, unsigned int *blk, unsigned int *left)
{
	unsigned int rest = a;
	if (!hc_in3(ext, &rest, blk, left)) return 0;
	if (hcat_xfind(c, id, a)) return -1;
	rest = a - c->x_abn;
	return hc_in3(c->x_ext, &rest, blk, left);
}
static int hcat_node(struct hcat *c, unsigned int n)      /* catalog node n into nb (the catalog file: number 4) */
{
	unsigned int per = c->ab / 512, blk;
	if (hcat_fork(c, 4, c->ext, n / per, &blk, 0)) return -1;
	return c->rd(c->ctx, c->start + c->abst + blk * per + n % per, c->nb);
}
/* the leaf node that holds the first record of parent ID par (or the place for it) into nb */
static int hcat_leaf(struct hcat *c, unsigned int par)
{
	unsigned int n, depth;
	if (hcat_node(c, 0)) return -1;
	n = hc_l(c->nb + 16);
	for (depth = 0; n && depth < 16; depth++) {
		unsigned int r, nrec, child = 0;
		if (hcat_node(c, n)) return -1;
		if ((signed char)c->nb[8] == -1) return 0;
		if (c->nb[8]) return -1;
		nrec = hc_w(c->nb + 10);
		for (r = 0; r < nrec; r++) {
			unsigned int o = hc_w(c->nb + 510 - 2 * r), d;
			if (o > 500) return -1;
			d = (o + 1 + c->nb[o] + 1) & ~1u;
			if (d > 504) return -1;
			if (r && (hc_l(c->nb + o + 2) > par || (hc_l(c->nb + o + 2) == par && c->nb[o + 6]))) break;
			child = hc_l(c->nb + d);
		}
		n = child;
	}
	return -1;
}
/* the leaf records of parent ID par in order to fn(key, data, arg) until it returns nonzero (the result) */
static int hcat_scan(struct hcat *c, unsigned int par, int (*fn)(const unsigned char *key, const unsigned char *data, void *arg), void *arg)
{
	unsigned int guard;
	if (hcat_leaf(c, par)) return -1;
	for (guard = 0; guard < 65536; guard++) {
		unsigned int r, nrec = hc_w(c->nb + 10), next = hc_l(c->nb);
		for (r = 0; r < nrec; r++) {
			unsigned int o = hc_w(c->nb + 510 - 2 * r), d, p;
			int e;
			if (o > 500) return -1;
			d = (o + 1 + c->nb[o] + 1) & ~1u;
			p = hc_l(c->nb + o + 2);
			if (!c->nb[o] || p < par || d > 510) continue;
			if (p > par) return -1;
			if ((e = fn(c->nb + o, c->nb + d, arg)) != 0) return e;
		}
		if (!next || hcat_node(c, next) || (signed char)c->nb[8] != -1) return -1;
	}
	return -1;
}
struct hc_ent { unsigned int id; char name[32]; };
struct hc_want { const char *name; unsigned short *ext; unsigned int *size, *par; char *out; struct hc_ent *list; int n, max; unsigned int *fid; };
static int hc_name(const unsigned char *k, const char *name)     /* the key's name = name, ASCII case folded */
{
	unsigned int i, n = k[6];
	for (i = 0; i < n; i++) {
		unsigned char x = k[7 + i], y = (unsigned char)name[i];
		if (x >= 'a' && x <= 'z') x -= 32;
		if (y >= 'a' && y <= 'z') y -= 32;
		if (!y || x != y) return 0;
	}
	return !name[n];
}
static int hc_file(const unsigned char *k, const unsigned char *d, void *arg)
{
	struct hc_want *w = arg;
	unsigned int i;
	if (d[0] != 2 || !hc_name(k, w->name)) return 0;
	*w->size = hc_l(d + 26);
	if (w->fid) *w->fid = hc_l(d + 20);
	for (i = 0; i < 6; i++) w->ext[i] = (unsigned short)hc_w(d + 74 + 2 * i);
	return 1;
}
static int hc_thread(const unsigned char *k, const unsigned char *d, void *arg)
{
	struct hc_want *w = arg;
	unsigned int i, n = d[14] > 31 ? 31 : d[14];
	if (k[6] || d[0] != 3) return -1;                    /* the thread record is the first of its ID */
	*w->par = hc_l(d + 10);
	for (i = 0; i < n; i++) w->out[i] = (char)d[15 + i];
	w->out[n] = 0;
	return 1;
}
static int hc_dir(const unsigned char *k, const unsigned char *d, void *arg)
{
	struct hc_want *w = arg;
	if (d[0] != 1 || !hc_name(k, w->name)) return 0;
	*w->par = hc_l(d + 6);
	return 1;
}
static int hc_dirs(const unsigned char *k, const unsigned char *d, void *arg)
{
	struct hc_want *w = arg;
	unsigned int i, n = k[6] > 31 ? 31 : k[6];
	if (d[0] != 1 || w->n >= w->max) return 0;
	w->list[w->n].id = hc_l(d + 6);
	for (i = 0; i < n; i++) w->list[w->n].name[i] = (char)k[7 + i];
	w->list[w->n].name[n] = 0;
	w->n++;
	return 0;
}
/* the directory name of directory par: its ID; 0 = found */
static int hcat_dir(struct hcat *c, unsigned int par, const char *name, unsigned int *id)
{
	struct hc_want w = { name, 0, 0, id, 0, 0, 0, 0, 0 };
	return hcat_scan(c, par, hc_dir, &w) == 1 ? 0 : -1;
}
/* the directories of directory par into list (at most max): their number */
static int hcat_dirs(struct hcat *c, unsigned int par, struct hc_ent *list, int max)
{
	struct hc_want w = { 0, 0, 0, 0, 0, list, 0, max, 0 };
	hcat_scan(c, par, hc_dirs, &w);
	return w.n;
}
/* the file name (ASCII case folded) of directory par: its data fork's bytes and first three extents, and
 * (fid) its file number; 0 = found */
static int hcat_file(struct hcat *c, unsigned int par, const char *name, unsigned short *ext, unsigned int *size, unsigned int *fid)
{
	struct hc_want w = { name, ext, size, 0, 0, 0, 0, 0, fid };
	return hcat_scan(c, par, hc_file, &w) == 1 ? 0 : -1;
}
/* directory id: its parent's ID and its name (32 bytes); 0 = found */
static int hcat_thread(struct hcat *c, unsigned int id, unsigned int *par, char *name)
{
	struct hc_want w = { 0, 0, 0, par, name, 0, 0, 0, 0 };
	return hcat_scan(c, id, hc_thread, &w) == 1 ? 0 : -1;
}
#endif
