/* Files on the boot partitions before DOS runs, for the cartridge (adffile.c: the partitions, load,
 * write back) and the Early Startup Control's file picker (cart/bootmenu/bootmenu.c; the search,
 * adfsearch.c, is built into the menu module and reaches adffile.c through the call table,
 * bm_calls.h): AmigaDOS (OFS or FFS) on the boot partition, HFS on the Mac's boot partition. Plain C
 * types: both sides include it. The list memory is the caller's. */
#ifndef FDF_H
#define FDF_H
struct fdfile {
	char name[32];                 /* the file's name (at most 31 characters: longer names are left out) */
	char dir[24];                  /* the drawer it is in ("" = the root), cut to 23 characters */
	unsigned char  kind, pad;      /* 3 AmigaDOS (FD_SRC_FFS), 4 HFS (FD_SRC_HFS) */
	unsigned short pad2;
	unsigned int   key, size;      /* AmigaDOS: file header block; HFS: parent directory ID; size in bytes */
	unsigned short ext[6];         /* HFS: the data fork's extents (start, count in allocation blocks) */
};
enum { FDF_DONE, FDF_STOP_TIME, FDF_STOP_READS, FDF_STOP_FULL };
#define FDF_READS 50000            /* block reads of one search */
#define FDF_SECS  10               /* seconds of one search */
#define FDF_SUB    1               /* fdf_search sub: with the drawer's subdrawers */
#define FDF_ANYEXT 2               /* HFS files in more than 3 extents as well (their ext: the first 3) */
/* the partitions as adffile.c found them last (fdf_ffs_part, fdf_hfs_part) */
struct fdf_parts {
	int          ffs_id, ffs_intl;     /* AmigaDOS: macscsi.device unit, international mode */
	unsigned int ffs_start, ffs_root, ffs_dostype;     /* first block, root block (relative), DosType */
	char         ffs_dev[8];           /* "DH0:" */
	int          hfs_id;               /* HFS: SCSI ID */
	unsigned int hfs_start, hfs_ab, hfs_abst, hfs_cat[6];   /* first block, allocation block size, first
	                                    * allocation block, the catalog's 3 extents (start, count) */
};
extern struct fdf_parts fdf_parts;
int  fdf_rd(int id, unsigned int blk, unsigned char *buf, unsigned int n);   /* n blocks; 0 = read */
int  fdf_ffs_part(void);           /* 1 = the boot partition is an AmigaDOS volume with a root block */
int  fdf_hfs_part(void);           /* 1 = the Mac's boot disk has an HFS partition */
unsigned int fdf_hfs_sector(const unsigned int *ext, unsigned int off, unsigned int *left);
                                   /* the block of byte off of a fork, blocks left in its extent; 0 = beyond */
void fdf_done(void);               /* closes the unit fdf_rd opened */
static inline unsigned int fdf_be(const unsigned char *p, int i)      /* big-endian long i */
{ return ((unsigned int)p[4 * i] << 24) | ((unsigned int)p[4 * i + 1] << 16) | ((unsigned int)p[4 * i + 2] << 8) | p[4 * i + 3]; }
static inline unsigned int fdf_bw(const unsigned char *p) { return ((unsigned int)p[0] << 8) | p[1]; }
static inline unsigned int fdf_bl(const unsigned char *p) { return fdf_be(p, 0); }

/* adfsearch.c (menu module): the files that pass test: on the whole partitions (path 0) or in the
 * drawer path (names with "/" between, from the root; "" = the root; sub: FDF_SUB, FDF_ANYEXT); at
 * most max in list, FDF_SECS and FDF_READS; progress(found) every 32 block reads; number found */
int  fdf_search(const char *path, int sub, int (*test)(const char *name, int n, unsigned int size),
                struct fdfile *list, int max, void (*progress)(int found));
int  fdf_stopped(void);                                  /* why the last search ended: FDF_* */
const char *fdf_volume(const struct fdfile *f);          /* "DH0:" (the boot partition's name) or "Mac:" */
/* adffile.c: the blocks of file f in file order (partition-relative 512-byte blocks) to fn(index,
 * block), with the partition's macscsi.device unit and first block, for block I/O on the file in
 * place; AmigaDOS FFS files (OFS data blocks carry headers) and HFS files in up to 3 extents (more:
 * drives/hfscat.h hcat_fork); 0 = done */
int  fdf_blocks(const struct fdfile *f, int (*fn)(unsigned int i, unsigned int blk, void *arg), void *arg,
                int *unit, unsigned int *start);
int  fdf_load(int u, const struct fdfile *f, int wp);   /* an ADF file (901120 bytes) into drive u; 0 = done */
int  fdf_writeback(int u);                               /* drive u's modified disk back into its file */
#endif
