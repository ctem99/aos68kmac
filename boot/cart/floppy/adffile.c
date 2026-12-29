/* Files on the boot partitions before DOS runs (cart/floppy/fd.h, fdf.h), through macscsi.device
 * without a filesystem: found and loaded into a drive's image by the Early Startup Control's file picker
 * (cart/bootmenu/: ADF files for the floppy drives; the search and the load, adfsearch.c, are the menu
 * module's and read the partitions through this file's fdf_* entries), written back in place here; and
 * the save states' slot files (fdf_state).
 *  - AmigaDOS (OFS or FFS, 512-byte blocks): the first macscsi.device partition of a drive (units 0-6, a partition unit) on
 *    expansion's eb_MountList (the boot partition, DH0:), its root block at (blocks + 1) / 2 (Reserved 2); the
 *    block layout as in the ROM filesystem: hash table longs 6-77, name at +432, hash chain +496,
 *    parent +500, secondary type +508 (2 drawer, -3 file), file size +324, data block table longs
 *    6-77 from the end, high_seq +8, extension block +504; OFS data blocks carry a 24-byte header.
 *  - HFS: the first Apple_HFS partition of the Mac's boot disk (HWINFO[16], else SCSI ID 0), its
 *    master directory block at +2 (Inside Macintosh: Files, "Data Organization on Volumes": MDB
 *    drAlBlkSiz +20, drAlBlSt +28, drCTExtRec +150). A file in any number of extents: the menu's module finds
 *    them (adfsearch.c, drives/hfscat.h) and leaves their list behind the image (fd.h FD_BUF_SIZE); this file
 *    writes along it and reads no catalog for that.
 * A loaded file's place is kept with the drive (FFS: header block; HFS: the list and its sum), so a modified disk
 * goes back into the same blocks (fdf_writeback): on AmigaDOS only FFS files (OFS data blocks carry
 * headers and sums) and only while DOS does not run (C:Floppy writes through DOS later, the disk's
 * name is its DOS path), on HFS whenever the disk leaves the drive. */
#include "fd.h"
#include "../../partunit.h"

#define L32(a) (*(volatile u32 *)(a))
#define W16(a) (*(volatile u16 *)(a))
#define B8(a)  (*(volatile u8 *)(a))
#define SYSBASE_ (*(u32 *)4)

struct fdf_parts fdf_parts;
static struct fdf_parts *const fp = &fdf_parts;
static u8 blkbuf[512] HIBSS;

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
int scsi_raw(int id, int write, u32 lba, u32 n, u8 *buf, int force);
static u8 raw;                                                /* fdf_state: at a tick, straight to the 53C96 */
int fdf_rd(int id, u32 blk, u8 *buf, u32 n)
{
	if (raw) return scsi_raw(id, 0, blk, n, buf, 0);
	if (sr_id != id) {
		if (sr_id >= 0) scsi_close(&sr);
		sr_id = -1;
		if (scsi_open(&sr, id)) return -1;
		sr_id = id;
	}
	return scsi_doio(&sr, 2, (u32)buf, n * 512, blk * 512);
}
static int wr(int id, u32 blk, const u8 *buf, u32 n)         /* on the unit the caller has just read from */
{
	if (sr_id != id) return -1;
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
		if (i < 14 || L32(env + 4) != 128 || (L32(fssm) > 6 && L32(fssm) < PU_FIRST)) continue;   /* a partition of a drive: not one inside an image file (unit 16 up) */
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
	extern u8 blk[];                  /* scsi.c: a sector buffer, free after scsi_init */
	u8 *const hb = blk;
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
struct ffsio { const u8 *img; u32 pos, len; };
static int ffs_write(u32 i, u32 blk, void *arg)             /* FFS data blocks (OFS ones carry headers and sums) */
{
	struct ffsio *x = arg;
	(void)i;
	if (x->pos >= x->len || wr(fp->ffs_id, fp->ffs_start + blk, x->img + x->pos, 1)) return -1;
	x->pos += 512;
	return 0;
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

/* savestate.c, at a VIA1 tick (IPL 6, no DoIO): the file name (its length, then its characters) in the root folder of the HFS partition, looked up in
 * the catalog (its leaf nodes, as adfsearch.c hfs_leaves) at every use, since Mac OS or C:MacFileSystem may have moved
 * it: loc[0] its first block on the disk, loc[1] its length in blocks, its first block's contents returned. 0: no such
 * file, a data fork of more than one extent, the bus in use, or a task between two calls of this file (sr_id), whose
 * blkbuf stays its own */
const u8 *fdf_state(const u8 *name, u32 *loc)
{
	u32 node, guard = 0, r, s;
	const u8 *ret = 0;
	if (sr_id >= 0) return 0;
	raw = 1;
	if (fdf_hfs_part() && !fdf_rd(fp->hfs_id, fdf_hfs_sector(fp->hfs_cat, 0, 0), blkbuf, 1))
		for (node = L32(blkbuf + 24); node && guard++ < 65536; node = L32(blkbuf)) {
			if (!(s = fdf_hfs_sector(fp->hfs_cat, node * 512, 0)) || fdf_rd(fp->hfs_id, s, blkbuf, 1)) break;
			for (r = 0; r < W16(blkbuf + 10) && r < 64; r++) {
				const u8 *k = blkbuf + W16(blkbuf + 510 - 2 * r), *d = k + 1 + k[0];
				if (k > blkbuf + 400 || L32(k + 2) != 2 || k[6] != name[0] || !ieq((const char *)name + 1, k + 7, name[0]) || d[0] != 2) continue;
				loc[0] = fp->hfs_start + fp->hfs_abst + W16(d + 74) * (fp->hfs_ab / 512);
				loc[1] = L32(d + 26) / 512;
				if (loc[1] && W16(d + 76) * fp->hfs_ab >= L32(d + 26) && !fdf_rd(fp->hfs_id, loc[0], blkbuf, 1)) ret = blkbuf;
				goto out;
			}
		}
out:
	raw = 0;
	return ret;
}

/* ---------------- write back ---------------- */
/* the image along the list behind it (fd.h FD_BUF_SIZE). The first walk writes nothing: only a list that has the sum
 * and the whole image is used. Each extent takes the image at least a block further, so both walks end in the buffer */
static int hfs_write(const u8 *img, u32 len, u32 sum)
{
	const u32 *e;
	const u8 *p;
	u32 left, n, s, k, ab, go;
	if (!fdf_hfs_part()) return -1;
	ab = fp->hfs_ab / 512;
	for (go = 0; go < 2; go++) {
		for (left = (len + 511) / 512, p = img, e = FD_LIST(img, len); left; e++) {
			if (!(n = (u16)*e * ab)) return -1;
			if (n > left) n = left;
			left -= n;
			sum -= *e;
			for (s = fp->hfs_start + fp->hfs_abst + (*e >> 16) * ab; go && n; n -= k, s += k, p += k * 512) {
				k = n > 128 ? 128 : n;
				if (wr(fp->hfs_id, s, p, k)) return -1;
			}
		}
		if (!go && sum) return -1;
	}
	return 0;
}
/* unit u's modified disk back into the blocks of its file: HFS always, FFS while DOS does not run
 * (exec LibList +378 has no dos.library), its file header checked first */
int fdf_writeback(int u)
{
	struct fdrive *f = &fd[u];
	int e = -1;
	u32 len;
	fd_flush(u);
	if (!f->inserted || !f->modified || !f->adf || (f->src != FD_SRC_FFS && f->src != FD_SRC_HFS)) return 0;
	if (f->src == FD_SRC_FFS && ex(-276, 0, 0, SYSBASE_ + 378, (u32)"dos.library")) return 0;   /* FindName */
	len = FD_LEN(f->adf, f->ext);
	if (f->src == FD_SRC_HFS) e = hfs_write(f->adf, len, f->place[0]);
	else if (fdf_ffs_part() && (fp->ffs_dostype & 1) && !fdf_rd(fp->ffs_id, fp->ffs_start + f->place[0], blkbuf, 1) &&
	           fdf_be(blkbuf, 0) == 2 && fdf_be(blkbuf, 1) == f->place[0] && fdf_be(blkbuf, 127) == 0xFFFFFFFD && fdf_be(blkbuf, 81) == len) {
		struct ffsio x = { f->adf, 0, len };
		e = ffs_blocks(f->place[0], ffs_write, &x) || x.pos < len;
	}
	fdf_done();
	if (!e) { f->modified = 0; fd_handoff_write(u); }
	logf_("[fd] DF\001:\016 written back to \016\n", u, e ? " not" : "", f->name);
	return e;
}
