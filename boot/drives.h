/* Drives record: the disk image files and the system folder chosen in the Early Startup Control (Hard
 * Disk Options) and the Kickstart file (Kickstart Options; cart/bootmenu/bootmenu.c), read at every cold start by the drives module (drives/drives.c).
 * One 512-byte block, big-endian. In memory: the handoff page at DRV_ADDR ($F7F200; zeroed at a Mac
 * startup, kept across ColdReboot). On the boot disk: the block DRV_BLOCK before the settings block
 * (bootcfg.h; HWINFO[23]) for the saved settings, and the block DRV_BLOCK + n for profile n (1-8); mkimage.py
 * reserves the nine blocks and records them in the module table (bm_calls.h BMOD_DRV). A block
 * without the magic or with a wrong sum is an empty record. Plain C types: the menu module, the drives
 * module and the Kickstart extension's stub include it. */
#ifndef DRIVES_H
#define DRIVES_H
#define DRV_MAGIC   0x44525653              /* 'DRVS' */
#define DRV_VERSION 1
#define DRV_ADDR    0x00F7F200
#define DRV_BLOCK   11                      /* blocks before the settings block */
#define DRV_HDF     4                       /* image files: macscsi.device units 16-19 */
#define DRV_FFS     3                       /* kind: on the AmigaDOS boot partition (cart/floppy/fd.h FD_SRC_FFS) */
#define DRV_HFS     4                       /* on the Mac's HFS boot partition (FD_SRC_HFS) */
#define DRVF_BOOT   1                       /* hdf flags: its bootable partition boots before the hard disk's */
#define DRVF_WPROT  2                       /* write protected */
#define DRVF_KICK   1                       /* record flags: a Kickstart file is chosen */
#define DRVF_TRY    2                       /* the saved record alone: its Kickstart file was started and has not come as far as the
                                             * drives module yet (kickfile/kickfile.h kf_mark) */
#define DRVF_HARD   4                       /* record flags: the hard disk is the boot disk, also with a CD32 disc in the drive */
#define DRV_KICK    32                      /* its name, at most 30 characters */
struct drv_hdf {
	unsigned char  kind, flags;             /* kind: 0 none, 3 on the AmigaDOS boot partition, 4 on the Mac's HFS boot partition (fdf.h) */
	unsigned short pad;
	unsigned int   key, size;               /* AmigaDOS: file header block; HFS: parent directory ID; bytes when chosen */
	char           name[32], dir[24];       /* file name; the drawer it is in, as shown (fdf.h struct fdfile) */
};
struct drv_rec {
	unsigned int   magic, version, sum;     /* sum: ~(sum of the 125 longs after it) */
	unsigned char  sys_kind, flags;         /* system folder: kind as above, 0 = the partition's own system; DRVF_KICK, DRVF_HARD */
	char           sys_path[94];            /* its path from the root of the partition, "/" between drawers */
	struct drv_hdf hdf[DRV_HDF];
	char           kick[DRV_KICK];          /* DRVF_KICK: the Kickstart file (kickfile/kickfile.h), its name in Devs/Kickstarts of
	                                         * the AmigaDOS boot partition; without it the built-in Kickstart */
	unsigned char  pad[512 - 12 - 96 - DRV_HDF * 68 - DRV_KICK];
};
static inline unsigned int drv_sum(const struct drv_rec *r)
{
	const unsigned int *l = (const unsigned int *)r;
	unsigned int s = 0, i;
	for (i = 3; i < 128; i++) s += l[i];
	return ~s;
}
static inline int drv_valid(const struct drv_rec *r) { return r->magic == DRV_MAGIC && r->version == DRV_VERSION && r->sum == drv_sum(r); }
static inline int drv_used(const struct drv_rec *r)    /* anything for the drives module to do */
{
	int i;
	if (r->sys_kind | (r->flags & ~DRVF_HARD)) return 1;
	for (i = 0; i < DRV_HDF; i++) if (r->hdf[i].kind) return 1;
	return 0;
}
#endif
