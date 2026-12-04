/* HFS catalog lookups for the drives module (drives.c) and the Early Startup Control (cart/bootmenu/
 * bootmenu.c), on a volume read block by block through a callback: a file of a directory by name
 * (its size and first three extents), a directory's parent and name (its thread record).
 * Inside Macintosh: Files, "Data Organization on Volumes": master directory block at block 2 (drSigWord
 * 'BD' +0, drAlBlkSiz +20, drAlBlSt +28, drCTExtRec +150); B*-tree nodes of 512 bytes (ndFLink +0,
 * ndType +8: 0 index, -1 leaf, ndNRecs +10, record offsets from the end); header record at node 0 + 14
 * (bthRoot +2); catalog key: ckrKeyLen +0, ckrParID +2, ckrCName +6; index record: key, then the child
 * node; file record: cdrType 2, filLgLen +26, filExtRec +74; directory thread record: cdrType 3,
 * thdParID +10, thdCName +14. Keys order by parent ID first, and the key with the empty name (the
 * thread record) is the first of its parent ID, so the descent compares parent IDs only and the leaf
 * chain is read on from there. The catalog file in its first three extents. */
#ifndef HFSCAT_H
#define HFSCAT_H
struct hcat {
	int  (*rd)(void *ctx, unsigned int lba, void *buf);   /* one 512-byte block of the drive; 0 = read */
	void  *ctx;
	unsigned int start;                                   /* first block of the volume */
	unsigned int ab, abst, ext[6];
	unsigned char nb[512];
};
static unsigned int hc_w(const unsigned char *p) { return ((unsigned int)p[0] << 8) | p[1]; }
static unsigned int hc_l(const unsigned char *p) { return (hc_w(p) << 16) | hc_w(p + 2); }

static int hcat_open(struct hcat *c)
{
	int k;
	if (c->rd(c->ctx, c->start + 2, c->nb) || c->nb[0] != 'B' || c->nb[1] != 'D') return -1;
	c->ab = hc_l(c->nb + 20); c->abst = hc_w(c->nb + 28);
	if (!c->ab || c->ab % 512) return -1;
	for (k = 0; k < 6; k++) c->ext[k] = hc_w(c->nb + 150 + 2 * k);
	return 0;
}
static int hcat_node(struct hcat *c, unsigned int n)      /* catalog node n into nb */
{
	unsigned int k, per = c->ab / 512, a = n / per;
	for (k = 0; k < 3; k++) {
		if (a < c->ext[2 * k + 1]) return c->rd(c->ctx, c->start + c->abst + (c->ext[2 * k] + a) * per + n % per, c->nb);
		a -= c->ext[2 * k + 1];
	}
	return -1;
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
struct hc_want { const char *name; unsigned short *ext; unsigned int *size, *par; char *out; };
static int hc_file(const unsigned char *k, const unsigned char *d, void *arg)
{
	struct hc_want *w = arg;
	unsigned int i, n = k[6];
	if (d[0] != 2) return 0;
	for (i = 0; i < n; i++) {
		unsigned char x = k[7 + i], y = (unsigned char)w->name[i];
		if (x >= 'a' && x <= 'z') x -= 32;
		if (y >= 'a' && y <= 'z') y -= 32;
		if (!y || x != y) return 0;
	}
	if (w->name[n]) return 0;
	*w->size = hc_l(d + 26);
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
/* the file name (ASCII case folded) of directory par: its data fork's bytes and first three extents; 0 = found */
static int hcat_file(struct hcat *c, unsigned int par, const char *name, unsigned short *ext, unsigned int *size)
{
	struct hc_want w = { name, ext, size, 0, 0 };
	return hcat_scan(c, par, hc_file, &w) == 1 ? 0 : -1;
}
/* directory id: its parent's ID and its name (32 bytes); 0 = found */
static int hcat_thread(struct hcat *c, unsigned int id, unsigned int *par, char *name)
{
	struct hc_want w = { 0, 0, 0, par, name };
	return hcat_scan(c, id, hc_thread, &w) == 1 ? 0 : -1;
}
#endif
