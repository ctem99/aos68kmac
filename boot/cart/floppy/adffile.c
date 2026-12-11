/* Files on the boot partitions before DOS runs (cart/floppy/fd.h, fdf.h), through macscsi.device
 * without a filesystem: found for the Early Startup Control's file picker (cart/bootmenu/: ADF files
 * for the floppy drives; the search, adfsearch.c, is the menu module's and reads the partitions
 * through this file's fdf_* entries), loaded into a drive's image, written back in place.
 *  - AmigaDOS (OFS or FFS, 512-byte blocks): the first macscsi.device partition of a drive (units 0-6) on
 *    expansion's eb_MountList (the boot partition, DH0:), its root block at (blocks + 1) / 2 (Reserved 2); the
 *    block layout as in the ROM filesystem: hash table longs 6-77, name at +432, hash chain +496,
 *    parent +500, secondary type +508 (2 drawer, -3 file), file size +324, data block table longs
 *    6-77 from the end, high_seq +8, extension block +504; OFS data blocks carry a 24-byte header.
 *  - HFS: the first Apple_HFS partition of the Mac's boot disk (HWINFO[16], else SCSI ID 0), its
 *    master directory block at +2 (Inside Macintosh: Files, "Data Organization on Volumes": MDB
 *    drAlBlkSiz +20, drAlBlSt +28, drCTExtRec +150; file record filExtRec +74); data forks in up to
 *    3 extents here (the search reads the catalog file in any number, drives/hfscat.h; the drives module
 *    reads an image file's further extents itself).
 * A loaded file's place is kept with the drive (FFS: header block; HFS: extents), so a modified disk
 * goes back into the same blocks (fdf_writeback): on AmigaDOS only FFS files (OFS data blocks carry
 * headers and sums) and only while DOS does not run (C:Floppy writes through DOS later, the disk's
 * name is its DOS path), on HFS whenever the disk leaves the drive. fdf_blocks() gives a file's
 * blocks for block I/O in place. */
#include "fd.h"

#define L32(a) (*(volatile u32 *)(a))
#define B8(a)  (*(volatile u8 *)(a))
#define SYSBASE_ (*(u32 *)4)

struct fdf_parts fdf_parts;
static struct fdf_parts *const fp = &fdf_parts;
static u8 blkbuf[512];

static int ieq(const char *a, const u8 *b, int n)             /* a (C string) = b (n bytes), ASCII case-insensitive */
{
	int i;
	for (i = 0; i < n; i++) {
		u8 x = (u8)a[i], y = b[i];
		if (!x) return 0;
		if (x >= 'a' && x <= 'z') x -= 32;
		if (y >= 'a' && y <= 'z') y -= 32;
		if (x != y) return 0;
	}
	return !a[n];
}

/* ---------------- macscsi.device blocks ---------------- */
static struct scsireq sr;
static int sr_id = -1;
int fdf_rd(int id, u32 blk, u8 *buf, u32 n)
{
	if (sr_id != id) {
		if (sr_id >= 0) scsi_close(&sr);
		sr_id = -1;
		if (scsi_open(&sr, id)) return -1;
		sr_id = id;
	}
	return scsi_doio(&sr, 2, (u32)buf, n * 512, blk * 512);
}
static int wr(int id, u32 blk, const u8 *buf, u32 n)
{
	if (fdf_rd(id, 0, blkbuf, 1)) return -1;                     /* opens the unit */
	return scsi_doio(&sr, 3, (u32)buf, n * 512, blk * 512);
}
void fdf_done(void) { if (sr_id >= 0) scsi_close(&sr); sr_id = -1; }

/* ---------------- AmigaDOS ---------------- */
/* the boot partition: the first eb_MountList node of macscsi.device (expansionbase.h: MountList +74;
 * BootNode bn_DeviceNode +16; DeviceNode dn_Startup +28, dn_Name +40; FileSysStartupMsg fssm_Unit
 * +0, fssm_Device +4, fssm_Environ +8; DosEnvec de_SizeBlock +4, de_Surfaces +12, de_BlocksPerTrack
 * +20, de_LowCyl +36, de_HighCyl +40); 1 = an AmigaDOS volume with a root block */
int fdf_ffs_part(void)
{
	static const char lib[] = "expansion.library", dev[] = "macscsi.device";
	u32 eb = ex(-552, 0, 0, 0, (u32)lib), n, count = 0;     /* OpenLibrary */
	int ok = 0;
	if (!eb) return 0;
	for (n = L32(eb + 74); n && L32(n) && !ok; n = L32(n)) {
		u32 dn = L32(n + 16), fssm, env, d, i, nm, len;
		if (!dn || L32(dn + 28) < 0x40) continue;
		fssm = L32(dn + 28) << 2; d = L32(fssm + 4) << 2; env = L32(fssm + 8) << 2;
		if (!d || !env || (B8(d) != 14 && !(B8(d) == 15 && !B8(d + 15)))) continue;   /* MakeDosNode counts the NUL */
		for (i = 0; i < 14 && B8(d + 1 + i) == (u8)dev[i]; i++) ;
		if (i < 14 || L32(env + 4) != 128 || L32(fssm) > 6) continue;   /* a partition of a drive: not one inside an image file (unit 16 up) */
		fp->ffs_id = (int)L32(fssm);
		fp->ffs_start = L32(env + 36) * L32(env + 12) * L32(env + 20);
		count = (L32(env + 40) - L32(env + 36) + 1) * L32(env + 12) * L32(env + 20);
		nm = L32(dn + 40) << 2; len = B8(nm) < 6 ? B8(nm) : 6;
		for (i = 0; i < len && B8(nm + 1 + i); i++) fp->ffs_dev[i] = (char)B8(nm + 1 + i);
		fp->ffs_dev[i] = ':'; fp->ffs_dev[i + 1] = 0;
		ok = 1;
	}
	ex(-414, 0, 0, 0, eb);                                    /* CloseLibrary */
	if (!ok || fdf_rd(fp->ffs_id, fp->ffs_start, blkbuf, 1)) return 0;
	fp->ffs_dostype = fdf_be(blkbuf, 0);
	if ((fp->ffs_dostype >> 8) != 0x444F53) return 0;            /* 'DOS' */
	fp->ffs_intl = (fp->ffs_dostype & 0xFF) >= 2;
	fp->ffs_root = (count + 1) / 2;
	return !fdf_rd(fp->ffs_id, fp->ffs_start + fp->ffs_root, blkbuf, 1) && fdf_be(blkbuf, 0) == 2 && fdf_be(blkbuf, 127) == 1;
}
/* the data blocks of file header key in order, to f(i, partition block) */
static int ffs_blocks(u32 key, int (*f)(u32 i, u32 blk, void *arg), void *arg)
{
	static u8 hb[512];
	u32 b = key, i = 0;
	while (b) {
		u32 n, k;
		if (fdf_rd(fp->ffs_id, fp->ffs_start + b, hb, 1)) return -1;
		n = fdf_be(hb, 2);
		if (n > 72) return -1;
		for (k = 0; k < n; k++) if (f(i++, fdf_be(hb, 77 - k), arg)) return -1;
		b = fdf_be(hb, 126);
	}
	return 0;
}
struct ffsio { u8 *img; u32 pos; int write; };
static int ffs_data(u32 i, u32 blk, void *arg)
{
	struct ffsio *x = arg;
	(void)i;
	if ((fp->ffs_dostype & 1) == 0) {                             /* OFS: 488 data bytes behind a header */
		u32 n, k;
		if (x->write || fdf_rd(fp->ffs_id, fp->ffs_start + blk, blkbuf, 1)) return -1;
		n = fdf_be(blkbuf, 3);
		if (n > 488 || x->pos + n > FD_ADF_SIZE) return -1;
		for (k = 0; k < n; k++) x->img[x->pos + k] = blkbuf[24 + k];
		x->pos += n;
		return 0;
	}
	if (x->pos + 512 > FD_ADF_SIZE) return -1;
	if (x->write ? wr(fp->ffs_id, fp->ffs_start + blk, x->img + x->pos, 1) : fdf_rd(fp->ffs_id, fp->ffs_start + blk, x->img + x->pos, 1)) return -1;
	x->pos += 512;
	return 0;
}
/* "DH0:drawer/.../name" of file header key, from the parent links */
static void ffs_path(u32 key, char *out, int len)
{
	static char tmp[FD_NAME_LEN];
	int t = len - 1, i = 0, k;
	u32 b = key;
	tmp[t] = 0;
	while (b && b != fp->ffs_root && t > 0) {
		int n;
		if (fdf_rd(fp->ffs_id, fp->ffs_start + b, blkbuf, 1)) break;
		n = blkbuf[432];
		if (b != key && t > 0) tmp[--t] = '/';
		for (k = n - 1; k >= 0 && t > 0; k--) tmp[--t] = (char)blkbuf[433 + k];
		b = fdf_be(blkbuf, 125);                                    /* parent */
	}
	for (k = 0; fp->ffs_dev[k] && i < len - 2; k++) out[i++] = fp->ffs_dev[k];
	while (tmp[t] && i < len - 1) out[i++] = tmp[t++];
	out[i] = 0;
}

/* ---------------- HFS ---------------- */
int fdf_hfs_part(void)
{
	volatile u32 *hw = (volatile u32 *)0x00F7F000;
	u32 k, nmap = 1;
	fp->hfs_id = hw[0] == 0x414F5348 ? (int)hw[16] : 0;
	fp->hfs_start = 0xFFFFFFFF;
	for (k = 1; k <= nmap && k < 64; k++) {                   /* Apple partition map: "Apple_HFS" */
		if (fdf_rd(fp->hfs_id, k, blkbuf, 1) || blkbuf[0] != 'P' || blkbuf[1] != 'M') return 0;
		nmap = fdf_bl(blkbuf + 4);
		if (ieq("Apple_HFS", blkbuf + 48, 9) && !blkbuf[57]) { fp->hfs_start = fdf_bl(blkbuf + 8); break; }
	}
	if (fp->hfs_start == 0xFFFFFFFF || fdf_rd(fp->hfs_id, fp->hfs_start + 2, blkbuf, 1) || blkbuf[0] != 'B' || blkbuf[1] != 'D') return 0;
	fp->hfs_ab = fdf_bl(blkbuf + 20); fp->hfs_abst = fdf_bw(blkbuf + 28);
	if (!fp->hfs_ab || fp->hfs_ab % 512) return 0;
	for (k = 0; k < 3; k++) { fp->hfs_cat[2 * k] = fdf_bw(blkbuf + 150 + 4 * k); fp->hfs_cat[2 * k + 1] = fdf_bw(blkbuf + 152 + 4 * k); }
	return 1;
}
u32 fdf_hfs_sector(const u32 *ext, u32 off, u32 *left)
{
	u32 k, a = off / fp->hfs_ab;
	for (k = 0; k < 3; k++) {
		if (a < ext[2 * k + 1]) {
			if (left) *left = (ext[2 * k + 1] - a) * (fp->hfs_ab / 512) - (off % fp->hfs_ab) / 512;
			return fp->hfs_start + fp->hfs_abst + (ext[2 * k] + a) * (fp->hfs_ab / 512) + (off % fp->hfs_ab) / 512;
		}
		a -= ext[2 * k + 1];
	}
	return 0;
}

/* ---------------- load, write back ---------------- */
int fdf_blocks(const struct fdfile *f, int (*fn)(u32 i, u32 blk, void *arg), void *arg, int *unit, u32 *start)
{
	int e = -1;
	if (f->kind == FD_SRC_HFS) {
		u32 off, k, x[6];
		for (k = 0; k < 6; k++) x[k] = f->ext[k];
		if (fdf_hfs_part()) {
			*unit = fp->hfs_id; *start = fp->hfs_start;
			for (e = 0, k = 0, off = 0; off < f->size && !e; off += 512) {
				u32 s = fdf_hfs_sector(x, off, 0);
				e = s ? fn(k++, s - fp->hfs_start, arg) : -1;       /* past the 3 extents: not done */
			}
		}
	} else if (fdf_ffs_part() && (fp->ffs_dostype & 1)) {
		*unit = fp->ffs_id; *start = fp->ffs_start;
		e = ffs_blocks(f->key, fn, arg);
	}
	fdf_done();
	return e;
}

static int hfs_io(const u32 *ext, u8 *img, int write)
{
	u32 off = 0, left, s;
	while (off < FD_ADF_SIZE) {
		u32 n;
		s = fdf_hfs_sector(ext, off, &left);
		if (!s || !left) return -1;
		n = left * 512 < FD_ADF_SIZE - off ? left : (FD_ADF_SIZE - off) / 512;
		if (n > 128) n = 128;
		if (write ? wr(fp->hfs_id, s, img + off, n) : fdf_rd(fp->hfs_id, s, img + off, n)) return -1;
		off += n * 512;
	}
	return 0;
}
static int ff_fill(u8 *b, void *arg)
{
	const struct fdfile *f = arg;
	int e = -1;
	if (f->size != FD_ADF_SIZE) return -1;
	if (f->kind == FD_SRC_HFS) {
		u32 x[6], k;
		for (k = 0; k < 6; k++) x[k] = f->ext[k];
		e = fdf_hfs_part() ? hfs_io(x, b, 0) : -1;
	} else if (fdf_ffs_part()) { struct ffsio x = { b, 0, 0 }; e = ffs_blocks(f->key, ffs_data, &x) || x.pos != FD_ADF_SIZE; }
	fdf_done();
	return e;
}
static void ff_name(const u8 *b, void *arg, char *out)         /* FFS: the DOS path (C:Floppy writes it back) */
{
	const struct fdfile *f = arg;
	static const char mac[] = "Mac:";
	int i = 0;
	const char *p;
	(void)b;
	if (f->kind == FD_SRC_FFS && fdf_ffs_part()) { ffs_path(f->key, out, FD_NAME_LEN); fdf_done(); return; }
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
	if (f->kind == FD_SRC_HFS) { loc[0] = ((u32)f->ext[0] << 16) | f->ext[1]; loc[1] = ((u32)f->ext[2] << 16) | f->ext[3]; loc[2] = ((u32)f->ext[4] << 16) | f->ext[5]; }
	else { loc[0] = f->key; loc[1] = loc[2] = 0; }
	e = fd_insert_from(u, ff_fill, ff_name, (void *)f, wp, f->kind, 0);
	if (!e) fd_set_place(u, loc);
	return e;
}

/* unit u's modified disk back into the blocks of its file: HFS always, FFS while DOS does not run
 * (exec LibList +378 has no dos.library), its file header checked first */
int fdf_writeback(int u)
{
	struct fdrive *f = &fd[u];
	int e = -1;
	if (!f->inserted || !f->modified || !f->adf || (f->src != FD_SRC_FFS && f->src != FD_SRC_HFS)) return 0;
	if (f->src == FD_SRC_FFS && ex(-276, 0, 0, SYSBASE_ + 378, (u32)"dos.library")) return 0;   /* FindName */
	if (f->src == FD_SRC_HFS) {
		u32 x[6] = { f->place[0] >> 16, f->place[0] & 0xFFFF, f->place[1] >> 16, f->place[1] & 0xFFFF, f->place[2] >> 16, f->place[2] & 0xFFFF };
		if (fdf_hfs_part()) e = hfs_io(x, f->adf, 1);
	} else if (fdf_ffs_part() && (fp->ffs_dostype & 1) && !fdf_rd(fp->ffs_id, fp->ffs_start + f->place[0], blkbuf, 1) &&
	           fdf_be(blkbuf, 0) == 2 && fdf_be(blkbuf, 1) == f->place[0] && fdf_be(blkbuf, 127) == 0xFFFFFFFD && fdf_be(blkbuf, 81) == FD_ADF_SIZE) {
		struct ffsio x = { f->adf, 0, 1 };
		e = ffs_blocks(f->place[0], ffs_data, &x) || x.pos != FD_ADF_SIZE;
	}
	fdf_done();
	if (!e) { f->modified = 0; fd_handoff_write(u); }
	puts_("[fd] DF"); dec_((u32)u); puts_(e ? ": not written back to " : ": written back to "); puts_(f->name); puts_("\n");
	return e;
}
