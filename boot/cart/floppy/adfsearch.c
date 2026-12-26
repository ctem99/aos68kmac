/* The file search of the Early Startup Control's file picker (fdf.h fdf_search; cart/bootmenu/bootmenu.c) and
 * the load of the file chosen into a drive (fdf_load: cart/floppy/trackdisk.c fd_insert_from): built into the menu module (Makefile BMCOBJ), so the extension holds none of it; it reads the boot
 * partitions through adffile.c's entries in the call table (bootmenu/bm_cart.h: fdf_rd,
 * fdf_ffs_part, fdf_hfs_part, fdf_done and the partitions found, struct fdf_parts).
 * The whole partitions, or a drawer (a path from the root, "/" between names) with or without its
 * subdrawers; it ends early at the caller's list size, after about 10 s (frames_c, 50 Hz) or
 * FDF_READS block reads of the search. AmigaDOS (adffile.c gives the block layout): drawers walked
 * from the root block down. HFS (Inside Macintosh: Files, "Data Organization on Volumes": node
 * descriptor ndFLink +0, ndType +8, ndNRecs +10; catalog key length, parent ID, name; directory
 * record dirDirID +6; file record filFlNum +20, filLgLen +26, filExtRec +74): the catalog B*-tree's leaf
 * nodes are read once, its directory records give the drawers. The catalog file and the files in any
 * number of extents (drives/hfscat.h: the extents overflow file); the extents of an ADF file loaded are left
 * behind its image, for the write back (fd.h FD_BUF_SIZE). */
#include "fd.h"
#include "../bootmenu/bm_cart.h"
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "../../drives/hfscat.h"
#pragma GCC diagnostic pop

#define WK_DIRS 1024
#define P (bmc->fdf_parts)

static struct fdfile *lst;                                    /* the search: the caller's list */
static int nff, maxn, stop_;
static u32 reads, t0;
static void (*prog)(int found);
static int (*ftest)(const char *name, int n, unsigned int size);
static struct work { u32 stack[WK_DIRS]; struct { u32 id, par; char name[24]; } hd[WK_DIRS]; } *wk;
static int nhd;
static u8 blkbuf[512];

static int limit(void)                                        /* 1 = the search ends */
{
	if (!stop_ && reads >= FDF_READS) stop_ = FDF_STOP_READS;
	if (!stop_ && lst && frames_c - t0 >= FDF_SECS * 50) stop_ = FDF_STOP_TIME;
	return stop_ != 0;
}
static void cpyb(void *d, const void *s, u32 n)
{
	u8 *dd = d;
	const u8 *ss = s;
	while (n--) { u8 c = *ss++; __asm__ volatile("" ::: "memory"); *dd++ = c; }   /* no memcpy call */
}
static void cpyn(char *d, const u8 *s, int n, int max)      /* n bytes, cut to max - 1, NUL */
{
	int i;
	if (n > max - 1) n = max - 1;
	for (i = 0; i < n; i++) { char c = (char)s[i]; __asm__ volatile("" ::: "memory"); d[i] = c; }   /* no memcpy call */
	d[n] = 0;
}
static int ieq_n(const char *a, const char *b, int n)       /* n bytes of a = the C string b, ASCII case-insensitive */
{
	int i;
	for (i = 0; i < n; i++) if (!b[i] || ((u8)a[i] | 0x20) != ((u8)b[i] | 0x20)) return 0;
	return !b[n];
}
static int rd(int id, u32 blk, u8 *buf, u32 n)               /* n blocks of the search; 0 = read */
{
	reads++;
	if (prog && !(reads & 31)) prog(nff);
	return bmc->fdf_rd(id, blk, buf, n);
}

/* ---------------- AmigaDOS ---------------- */
static u32 hash(const char *s, int n)
{
	u32 h = (u32)n;
	int i;
	for (i = 0; i < n; i++) {
		u32 c = (u8)s[i];
		if (c >= 'a' && c <= 'z') c -= 32;
		else if (P->ffs_intl && c >= 0xE0 && c <= 0xFE && c != 0xF7) c -= 32;
		h = (h * 13 + c) & 0x7FF;
	}
	return h % 72;
}
/* the drawer at path (names with "/" between) from the root; 0 = none */
static u32 ffs_lookup(const char *path)
{
	u32 dir = P->ffs_root;
	while (*path) {
		int n = 0;
		u32 b;
		while (path[n] && path[n] != '/') n++;
		if (rd(P->ffs_id, P->ffs_start + dir, blkbuf, 1)) return 0;
		for (b = fdf_be(blkbuf, 6 + hash(path, n)); b; b = fdf_be(blkbuf, 124)) {
			int k;
			if (rd(P->ffs_id, P->ffs_start + b, blkbuf, 1)) return 0;
			if (blkbuf[432] != n || fdf_be(blkbuf, 127) != 2) continue;
			for (k = 0; k < n && (blkbuf[433 + k] | 0x20) == ((u8)path[k] | 0x20); k++) ;
			if (k == n) break;
		}
		if (!b) return 0;
		dir = b;
		path += n;
		if (*path == '/') path++;
	}
	return dir;
}
static int add(const char *name, int n, const char *dir, int kind, u32 key, u32 size, const u8 *ext)
{
	struct fdfile *e;
	int k;
	if (nff >= maxn) { stop_ = FDF_STOP_FULL; return 0; }
	e = &lst[nff];
	cpyn(e->name, (const u8 *)name, n, sizeof e->name);
	for (k = 0; dir[k] && k < (int)sizeof e->dir - 1; k++) e->dir[k] = dir[k];
	e->dir[k] = 0;
	e->kind = (u8)kind; e->key = key; e->size = size;
	for (k = 0; k < 6; k++) e->ext[k] = ext ? (u16)fdf_bw(ext + 2 * k) : 0;
	nff++;
	return 1;
}
/* the drawer top and (sub) the drawers below it, depth first */
static void ffs_walk(u32 top, int sub)
{
	static u8 dbuf[512];
	int sp = 0;
	wk->stack[sp++] = top;
	while (sp && !limit()) {
		u32 d = wk->stack[--sp], i, b;
		char dn[24];
		if (rd(P->ffs_id, P->ffs_start + d, dbuf, 1)) return;
		if (d == P->ffs_root) dn[0] = 0;
		else cpyn(dn, dbuf + 433, dbuf[432], sizeof dn);
		for (i = 0; i < 72 && !stop_; i++)
			for (b = fdf_be(dbuf, 6 + i); b && !limit(); b = fdf_be(blkbuf, 124)) {
				u32 st;
				if (rd(P->ffs_id, P->ffs_start + b, blkbuf, 1)) break;
				st = fdf_be(blkbuf, 127);
				if (st == 2 && sub && sp < WK_DIRS) wk->stack[sp++] = b;
				if (st == 0xFFFFFFFD && blkbuf[432] <= 30 && ftest((const char *)blkbuf + 433, blkbuf[432], fdf_be(blkbuf, 81)))
					add((const char *)blkbuf + 433, blkbuf[432], dn, FD_SRC_FFS, b, fdf_be(blkbuf, 81), 0);
			}
	}
}

/* ---------------- HFS ---------------- */
static struct hcat hc;                                        /* the catalog reader (drives/hfscat.h) */
static int hc_rd(void *ctx, unsigned int lba, void *buf) { (void)ctx; return rd(P->hfs_id, lba, buf, 1); }
/* every catalog leaf record to f(key, data) until f returns 1 or the search ends */
static void hfs_leaves(int (*f)(const u8 *key, const u8 *data))
{
	const u8 *lb = hc.nb;
	u32 node, guard = 0;
	hc.rd = hc_rd; hc.ctx = 0; hc.start = P->hfs_start;
	if (hcat_open(&hc) || hcat_node(&hc, 0)) return;
	for (node = fdf_bl(lb + 24); node && guard++ < 65536 && !limit(); ) {   /* header node bthFNode, then ndFLink */
		u32 r, nrec;
		if (hcat_node(&hc, node) || (s8)lb[8] != -1) return;
		nrec = fdf_bw(lb + 10);
		for (r = 0; r < nrec; r++) {
			u32 o = fdf_bw(lb + 510 - 2 * r), d = o + 1 + lb[o];
			if (d & 1) d++;
			if (o > 500 || d + 90 > 512) continue;
			if (f(lb + o, lb + d)) return;
		}
		node = fdf_bl(lb);
	}
}
/* directory records into wk->hd, files that pass ftest into the list (key: parent directory ID) */
static int hfs_rec(const u8 *k, const u8 *d)
{
	if (d[0] == 1) {
		if (nhd < WK_DIRS) { wk->hd[nhd].id = fdf_bl(d + 6); wk->hd[nhd].par = fdf_bl(k + 2); cpyn(wk->hd[nhd].name, k + 7, k[6], 24); nhd++; }
	} else if (d[0] == 2 && k[6] <= 31 && ftest((const char *)k + 7, k[6], fdf_bl(d + 26))) {
		u32 size = fdf_bl(d + 26);
		if (size && add((const char *)k + 7, k[6], "", FD_SRC_HFS, fdf_bl(k + 2), size, d + 74)) lst[nff - 1].fid = fdf_bl(d + 20);
	}
	return stop_ != 0;
}
static int hd_find(u32 id)
{
	int i;
	for (i = 0; i < nhd; i++) if (wk->hd[i].id == id) return i;
	return -1;
}
static int hfs_inside(u32 par, u32 want, int sub)            /* par is want or (sub) below it */
{
	int depth, i;
	for (depth = 0; depth < 64; depth++) {
		if (par == want) return 1;
		if (!sub || par <= 2 || (i = hd_find(par)) < 0) return 0;
		par = wk->hd[i].par;
	}
	return 0;
}
static void hfs_walk(const char *path, int sub)
{
	int first = nff, i, j;
	u32 want = 0;
	nhd = 0;
	hfs_leaves(hfs_rec);
	if (path) {                                               /* the drawer: from the root (ID 2) down */
		want = 2;
		while (*path) {
			int n = 0;
			while (path[n] && path[n] != '/') n++;
			for (i = 0; i < nhd; i++)
				if (wk->hd[i].par == want && n < 24 && ieq_n(path, wk->hd[i].name, n)) break;
			if (i == nhd) { nff = first; return; }               /* no such drawer */
			want = wk->hd[i].id;
			path += n;
			if (*path == '/') path++;
		}
	}
	for (i = j = first; i < nff; i++) {
		int h;
		if (want && !hfs_inside(lst[i].key, want, sub)) continue;
		if (j != i) cpyb(&lst[j], &lst[i], sizeof lst[i]);
		h = lst[j].key == 2 ? -1 : hd_find(lst[j].key);
		if (h >= 0) { int k; for (k = 0; k < 23 && wk->hd[h].name[k]; k++) lst[j].dir[k] = wk->hd[h].name[k]; lst[j].dir[k] = 0; }
		j++;
	}
	nff = j;
}

/* ---------------- search ---------------- */
int fdf_search(const char *path, int sub, int (*test)(const char *name, int n, unsigned int size),
               struct fdfile *list, int max, void (*progress)(int found))
{
	int whole = !path;
	lst = list; maxn = max; nff = 0; stop_ = FDF_DONE; reads = 0; t0 = frames_c; prog = progress; ftest = test;
	wk = (struct work *)bm_ex(-198, sizeof *wk, 1, 0, 0);          /* AllocMem, MEMF_PUBLIC */
	if (wk) {
		if (bmc->fdf_ffs_part()) {
			u32 top = whole || !*path ? P->ffs_root : ffs_lookup(path);
			if (top) ffs_walk(top, whole || sub);
		}
		if (!stop_ && bmc->fdf_hfs_part()) hfs_walk(path, whole || sub);
		bmc->fdf_done();
		bm_ex(-210, sizeof *wk, 0, 0, (u32)wk);                /* FreeMem */
		wk = 0;
	}
	puts_("[fd] search "); puts_(whole ? "(whole disk)" : *path ? path : "(root)"); puts_(!whole && sub ? " with subdrawers: " : ": ");
	dec_((u32)nff); puts_(nff == 1 ? " file" : " files");
	puts_(stop_ == FDF_STOP_TIME ? ", stopped after 10 s\n" : stop_ == FDF_STOP_READS ? ", stopped at the block limit\n" :
	      stop_ == FDF_STOP_FULL ? ", stopped: the list is full\n" : "\n");
	lst = 0; prog = 0;
	return nff;
}
int fdf_stopped(void) { return stop_; }
const char *fdf_volume(const struct fdfile *f) { return f->kind == FD_SRC_HFS ? "Mac:" : P->ffs_dev; }

/* ---------------- load ---------------- */
/* the data blocks of file header key in order into img; OFS: 488 data bytes behind a header; 0 = all of the file's len bytes */
static int ffs_load(u32 key, u8 *img, u32 len)
{
	static u8 hb[512];
	u32 b, pos = 0, k, n, j;
	for (b = key; b; b = fdf_be(hb, 126)) {
		if (bmc->fdf_rd(P->ffs_id, P->ffs_start + b, hb, 1) || (n = fdf_be(hb, 2)) > 72) return -1;
		for (k = 0; k < n; k++) {
			u32 blk = P->ffs_start + fdf_be(hb, 77 - k), m = 512;
			if (!(P->ffs_dostype & 1)) {
				if (bmc->fdf_rd(P->ffs_id, blk, blkbuf, 1) || (m = fdf_be(blkbuf, 3)) > 488 || pos + m > len) return -1;
				for (j = 0; j < m; j++) img[pos + j] = blkbuf[24 + j];
			} else if (pos >= len || bmc->fdf_rd(P->ffs_id, blk, img + pos, 1)) return -1;
			pos += m;
		}
	}
	return pos < len;
}
/* the extents of HFS file f that hold its image, into the list behind img (fd.h FD_BUF_SIZE: each takes the image at
 * least a block further, so they have their place there), its sum into hfs_sum; then the image along the list */
static u32 hfs_sum;
static int hfs_load(const struct fdfile *f, u8 *img, u32 len)
{
	u32 *e = FD_LIST(img, len);
	u32 ext[6], left, a, s, n, k, ab = P->hfs_ab / 512;
	for (k = 0; k < 6; k++) ext[k] = f->ext[k];
	hc.rd = hc_rd; hc.ctx = 0; hc.start = P->hfs_start;
	if (hcat_open(&hc)) return -1;
	hfs_sum = 0;
	for (a = 0, left = (len + 511) / 512; left; a += n) {
		if (hcat_fork(&hc, f->fid, ext, a, &s, &n)) return -1;
		*e = s << 16 | n;
		hfs_sum += *e++;
		left -= n * ab < left ? n * ab : left;
	}
	*e = 0;
	for (e = FD_LIST(img, len), left = (len + 511) / 512; left; e++)
		for (s = P->hfs_start + P->hfs_abst + (*e >> 16) * ab, n = (u16)*e * ab; n && left; n -= k, s += k, left -= k, img += k * 512) {
			k = n < left ? n : left;
			if (k > 128) k = 128;
			if (bmc->fdf_rd(P->hfs_id, s, img, k)) return -1;
		}
	return 0;
}
/* "DH0:drawer/.../name" of file header key, from the parent links */
static void ffs_path(u32 key, char *out, int len)
{
	static char tmp[FD_NAME_LEN];
	int t = len - 1, i = 0, k;
	u32 b = key;
	tmp[t] = 0;
	while (b && b != P->ffs_root && t > 0) {
		int n;
		if (bmc->fdf_rd(P->ffs_id, P->ffs_start + b, blkbuf, 1)) break;
		n = blkbuf[432];
		if (b != key && t > 0) tmp[--t] = '/';
		for (k = n - 1; k >= 0 && t > 0; k--) tmp[--t] = (char)blkbuf[433 + k];
		b = fdf_be(blkbuf, 125);                                    /* parent */
	}
	for (k = 0; P->ffs_dev[k] && i < len - 2; k++) out[i++] = P->ffs_dev[k];
	while (tmp[t] && i < len - 1) out[i++] = tmp[t++];
	out[i] = 0;
}

static int ff_fill(u8 *b, void *arg)
{
	const struct fdfile *f = arg;
	int e = -1;
	if (f->size > FD_EXT_MAX) return -1;
	if (f->size != FD_ADF_SIZE) FD_EXT_LEN(b, FD_EXT_OF(f->size)) = f->size;
	if (f->kind == FD_SRC_HFS) {
		if (bmc->fdf_hfs_part()) e = hfs_load(f, b, f->size);
	} else if (bmc->fdf_ffs_part()) e = ffs_load(f->key, b, f->size);
	bmc->fdf_done();
	return e;
}
static void ff_name(const u8 *b, void *arg, char *out)         /* FFS: the DOS path (C:Floppy writes it back) */
{
	const struct fdfile *f = arg;
	static const char mac[] = "Mac:";
	int i = 0;
	const char *p;
	(void)b;
	if (f->kind == FD_SRC_FFS && bmc->fdf_ffs_part()) { ffs_path(f->key, out, FD_NAME_LEN); bmc->fdf_done(); return; }
	for (p = mac; *p; ) out[i++] = *p++;                      /* HFS: "Mac:" and the drawer it is in */
	for (p = f->dir; *p; ) out[i++] = *p++;
	if (f->dir[0]) out[i++] = '/';
	for (p = f->name; *p && i < FD_NAME_LEN - 1; ) out[i++] = *p++;
	out[i] = 0;
}
int fdf_load(int u, const struct fdfile *f, int wp)
{
	u32 loc[3];
	int e;
	if (f->size != FD_ADF_SIZE && f->size <= FD_EXT_MAX) wp |= (int)FD_EXT_OF(f->size) << 8;   /* an extended image, or no image: rt_check */
	e = fd_insert_from(u, ff_fill, ff_name, (void *)f, wp, f->kind, 0);
	loc[0] = f->kind == FD_SRC_HFS ? hfs_sum : f->key; loc[1] = loc[2] = 0;
	if (!e) fd_set_place(u, loc);
	return e;
}
