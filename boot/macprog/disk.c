/* The Mac volumes: read by macscsi.device and never written; what the Mac OS writes goes into a layer of blocks in memory. SYS:Layer, when it is there: blocks
 * laid over the first volume from the start. The Mac OS gets them through a disk driver of ours in .Sony's place. */
#include <exec/types.h>
#include <exec/io.h>
#include "macprog.h"
struct vol vols[VOLS];
u32 disk_n, disk_bytes;
static u8 blk[2048] __attribute__((aligned(16)));
static struct MsgPort *port;
static struct IOStdReq *dk[VOLS];
static u8 is_open[VOLS];
static int rd(u32 v, u32 off, u32 len, u32 to)
{
	struct IOStdReq *d = dk[v];
	if (vols[v].image) return image_read(vols[v].image, off, len, to);
	d->io_Command = 2; d->io_Offset = off; d->io_Length = len; d->io_Data = (APTR)to;
	return exec(-456, 0, 0, 0, (u32)d);
}
/* the layer: the blocks that differ from the volumes, by a hash of volume and block number */
#define LH 4096
static struct lb { struct lb *next; u32 key; u8 d[512]; } *lh[LH];
u32 layer_n;
static struct lb *lfind(u32 key) { struct lb *l; for (l = lh[key & (LH - 1)]; l && l->key != key; l = l->next) ; return l; }
static void lput(u32 key, const u8 *d)
{
	struct lb *l = lfind(key); u32 i;
	if (!l) { if (!(l = (void *)AllocMem(sizeof *l, 1))) return; l->key = key; l->next = lh[key & (LH - 1)]; lh[key & (LH - 1)] = l; layer_n++; }
	for (i = 0; i < 512; i += 4) L(l->d + i) = L(d + i);
}
static void lfree(void) { u32 i; struct lb *l, *n; for (i = 0; i < LH; i++) for (l = lh[i]; l; l = n) { n = l->next; FreeMem(l, sizeof *l); } }
/* in the host process: volume, write, offset, length, address */
static s32 serve(u32 *a)
{
	u32 v = a[0], off = a[2], len = a[3], to = a[4], b = off / 512, n = len / 512, i, k; struct lb *l;
	disk_n++; disk_bytes += len;
	if (a[1]) { for (i = 0; i < n; i++) lput(v << 28 | (b + i), (u8 *)to + i * 512); return 0; }
	if (rd(v, vols[v].off + off, len, to)) return -36;
	for (i = 0; i < n; i++) if ((l = lfind(v << 28 | (b + i)))) for (k = 0; k < 512; k += 4) L(to + i * 512 + k) = L(l->d + k);
	shell_lay(v, b, n, to);
	return 0;
}
int disk_read(u32 v, u32 off, u32 len, u32 to) { u32 a[5] = { v, 0, off, len, to }; return serve(a); }
static void layer_load(const char *name)
{
	u32 fh = dos(-30, (u32)name, 1005, 0), h[2], i, *k;
	if (!fh) return;
	if (dos(-42, fh, (u32)h, 8) == 8 && h[0] == 0x4C415952 && (k = (u32 *)AllocMem(h[1] * 4, 1))) {
		dos(-42, fh, (u32)k, h[1] * 4);
		for (i = 0; i < h[1]; i++) { dos(-42, fh, (u32)blk, 512); lput(k[i], blk); }
		FreeMem(k, h[1] * 4);
	}
	dos(-36, fh, 0, 0);
	mlog("layer: %d blocks\n", layer_n);
}
static int volume(u32 v)                /* the first HFS partition of an Apple partition map, or a bare volume */
{
	u32 i, n = 1, vol_off = 0, vol_blocks = 0;
	if (rd(v, 0, 1024, (u32)blk)) return 0;
	if (W(blk + 512) == 0x504D) {
		for (i = 1; i <= n; i++) {
			if (rd(v, i * 512, 512, (u32)blk) || W(blk) != 0x504D) return 0;
			n = L(blk + 4);
			if (L(blk + 48) == 0x4170706C && L(blk + 52) == 0x655F4846) { vol_off = L(blk + 8) * 512; vol_blocks = L(blk + 12); break; }
		}
	} else { vol_off = 0; vol_blocks = 0; }
	if (rd(v, vol_off, 2048, (u32)blk)) return 0;
	if (!vol_blocks) vol_blocks = W(blk + 1024 + 18) * (L(blk + 1024 + 20) / 512) + W(blk + 1024 + 28) + 2;   /* the volume header's block count and size */
	mlog("volume at %x, %d blocks, boot blocks %x, volume header %x\n", vol_off, vol_blocks, W(blk), W(blk + 1024));
	vols[v].off = vol_off; vols[v].blocks = W(blk + 1024) == 0x4244 ? vol_blocks : 0;
	return vols[v].blocks;
}
static const char *disk_open(const struct args *a)
{
	u32 v;
	(void)a;
	port = (void *)exec(-666, 0, 0, 0, 0);
	for (v = 0; v < VOLS; v++) {
		if (vols[v].unit == NO_UNIT || vols[v].image) continue;
		dk[v] = (void *)exec(-654, sizeof **dk, 0, (u32)port, 0);
		if (dk[v] && !lc(SysBase, -444, vols[v].unit, 0, 0, 0, (u32)"macscsi.device", (u32)dk[v], 0, 0)) { is_open[v] = 1; if (!vols[v].blocks) volume(v); }
	}
	if (!vols[0].blocks) return "No Macintosh volume was found.";
	layer_load("SYS:Layer");
	return 0;
}
static void disk_close(void)
{
	u32 v;
	for (v = 0; v < VOLS; v++) {
		if (is_open[v]) exec(-450, 0, 0, 0, (u32)dk[v]);
		if (dk[v]) exec(-660, 0, 0, (u32)dk[v], 0);
	}
	if (port) exec(-672, 0, 0, (u32)port, 0);
	lfree();
}
const struct part disk_part = { disk_open, 0, 0, disk_close };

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
	if (op == 4) install(g->r); else g->r[0] = disk(op, g->r[8], g->r[9]);
}
