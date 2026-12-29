/* Filesystem handler for Mac and CD volumes: declarations shared by the volume layer (vfs.c), the
 * filesystem back ends (be_hfs.c on libhfs, be_hfsp.c on the NetBSD HFS+ code, be_iso.c), the AmigaDOS
 * packet side (handler.c) and the host test tool (host/fstool.c). */
#ifndef MACFS_H
#define MACFS_H

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef int s32;
typedef unsigned long long u64;

/* Results of the volume layer: 0 or an AmigaDOS error code (dos/dos.h) */
#define E_NOMEM      103   /* ERROR_NO_FREE_STORE */
#define E_INUSE      202   /* ERROR_OBJECT_IN_USE */
#define E_EXISTS     203   /* ERROR_OBJECT_EXISTS */
#define E_NODIR      204   /* ERROR_DIR_NOT_FOUND */
#define E_NOTFOUND   205   /* ERROR_OBJECT_NOT_FOUND */
#define E_TOOLARGE   207   /* ERROR_OBJECT_TOO_LARGE */
#define E_UNKNOWN    209   /* ERROR_ACTION_NOT_KNOWN */
#define E_BADNAME    210   /* ERROR_INVALID_COMPONENT_NAME */
#define E_BADLOCK    211   /* ERROR_INVALID_LOCK */
#define E_WRONGTYPE  212   /* ERROR_OBJECT_WRONG_TYPE */
#define E_WRPROT     214   /* ERROR_DISK_WRITE_PROTECTED */
#define E_NOTEMPTY   216   /* ERROR_DIRECTORY_NOT_EMPTY */
#define E_NOTMOUNTED 218   /* ERROR_DEVICE_NOT_MOUNTED */
#define E_SEEK       219   /* ERROR_SEEK_ERROR; also a block of the medium not read or written */
#define E_COMMENT    220   /* ERROR_COMMENT_TOO_BIG */
#define E_FULL       221   /* ERROR_DISK_FULL */
#define E_DELPROT    222   /* ERROR_DELETE_PROTECTED */
#define E_WRITEPROT  223   /* ERROR_WRITE_PROTECTED */
#define E_READPROT   224   /* ERROR_READ_PROTECTED */
#define E_NOTDOS     225   /* ERROR_NOT_A_DOS_DISK */
#define E_NODISK     226   /* ERROR_NO_DISK */
#define E_NOMORE     232   /* ERROR_NO_MORE_ENTRIES */
#define E_WAIT       (-2)  /* no result yet: the packet is served again when the system's drawer icon has been read (sys_drawer) */
#define E_IO         E_SEEK

/* Protection bits (dos/dos.h FIBF_): set = denied for the low four */
#define P_DELETE 1
#define P_EXEC   2
#define P_WRITE  4
#define P_READ   8
#define P_ARCHIVE 16
#define P_PURE   32
#define P_SCRIPT 64

/* Mount options (the Control string of the mount entry, parse_opts) */
#define O_WRITE     0x01   /* WRITE: HFS volumes take writes (off by default) */
#define O_HFSFIRST  0x02   /* HFSFIRST: HFS and HFS+ are looked for before ISO 9660 (hybrid discs) */
#define O_LOWER     0x04   /* LOWER: plain ISO 9660 names in lower case */
#define O_NORR      0x08   /* NORR: Rock Ridge names not used */
#define O_NOJOLIET  0x10   /* NOJOLIET: Joliet names not used */
#define O_QUIET     0x20   /* QUIET: a disk without a volume counts as no disk (another filesystem has the same drive) */
#define O_NOICONS   0x40   /* NOICONS: Mac programs and their documents get no icon files (icons.c) */

/* Block device: 512-byte blocks whatever the medium's own block size is */
struct bdev {
	u32 nblk;                       /* blocks on the medium */
	int writable;                   /* the device takes writes */
	void *priv;
	int (*rw)(struct bdev *d, int write, u32 blk, u32 n, void *buf);   /* 0 = done */
	void (*sync)(struct bdev *d);   /* the drive writes its cache to the medium; a drive that cannot is no error */
};

/* One object of a volume as a back end reports it */
struct ent {
	struct ent *next;               /* directory snapshots (vfs_list) */
	u32 id;                         /* unique in the volume: HFS and HFS+ catalog node ID, ISO 9660 record place */
	u32 size, rsize;                /* data fork and resource fork, bytes */
	u32 mtime;                      /* seconds since 1978-01-01, local time */
	u32 prot;                       /* P_ bits */
	u32 ftype, fcreator;            /* Mac file type and creator, 0 = none */
	u32 p1, p2;                     /* back end's own (ISO 9660: extent and its length) */
	u16 fflags;                     /* Finder flags of a file or folder */
	u8 isdir, fork, hasmeta, pad;   /* fork: 1 = the entry is a resource fork, FORK_ICON = the icon made for the file; hasmeta: prot and comment come from the metadata file */
	char name[108];                 /* AmigaDOS name, ISO Latin-1 */
	char key[32];                   /* the name as the back end keeps it (HFS: Mac Roman) */
	char comment[80];
};

#define FORK_ICON 2
#define INFO      ".info"
#define ICON_SIZE 2560                  /* bytes of an icon file made from a Mac icon: more than any picture and path take (icons.c) */

struct vol;
struct icons;

/* A known object: one per object and fork while a lock, an open file or a child refers to it */
struct node {
	struct node *next;
	struct node *parent;            /* 0 = the root directory; counted in the parent's refs */
	struct vol *vol;
	u32 id, p1, p2;
	s32 refs;
	s32 shared, excl;               /* locks and open files of the packet side */
	u8 isdir, fork, gone, pad;      /* gone: the object was deleted or its volume left the drive */
	char name[108];
	char key[32];
};

struct fsops {
	const char *name;
	int  (*mount)(struct vol *v, struct ent *root);
	void (*unmount)(struct vol *v);
	int  (*lookup)(struct vol *v, struct node *dir, const char *name, struct ent *e);
	int  (*list)(struct vol *v, struct node *dir, int (*add)(void *ctx, const struct ent *e), void *ctx);
	int  (*stat)(struct vol *v, struct node *n, struct ent *e);
	int  (*open)(struct vol *v, struct node *n, void **fh);
	void (*close)(struct vol *v, struct node *n, void *fh);
	s32  (*read)(struct vol *v, struct node *n, void *fh, u32 pos, void *buf, u32 len, int *err);
	s32  (*write)(struct vol *v, struct node *n, void *fh, u32 pos, const void *buf, u32 len, int *err);
	int  (*setsize)(struct vol *v, struct node *n, void *fh, u32 size);
	int  (*create)(struct vol *v, struct node *dir, const char *name, int isdir, struct ent *e);
	int  (*remove)(struct vol *v, struct node *dir, const struct ent *e);
	int  (*rename)(struct vol *v, struct node *dir, const struct ent *e, struct node *ndir, const char *nname, struct ent *ne);
	int  (*setdate)(struct vol *v, struct node *dir, const struct ent *e, u32 mtime);
	int  (*settype)(struct vol *v, struct node *dir, const struct ent *e, u32 ftype, u32 fcreator);
	int  (*flush)(struct vol *v);
	int  (*info)(struct vol *v, u32 *total, u32 *used, u32 *bsize);
	int  (*relabel)(struct vol *v, const char *name);
	int lossy;                      /* names can lose characters on their way to ISO Latin-1: a name not found
	                                 * by lookup is searched for in the directory's list */
	int  (*order)(struct vol *v);   /* the changes so far go to the medium before any later one; the volume stays marked in use */
	s32  (*catalog)(struct vol *v, u32 pos, void *buf, u32 len);   /* the catalog file of HFS and HFS+: bytes read, less only at its end */
};

/* UAE metadata file of a directory (WinUAE fsdb.cpp): 600-byte records */
#define FSDB_NAME "_UAEFSDB.___"
#define FSDB_REC  600
struct fsrec {
	struct fsrec *next;
	u32 mode;
	u32 slot;                       /* place in the file, counted in records */
	u8 fresh, pad[3];               /* not in the file yet */
	char aname[108];                /* AmigaDOS name */
	char nname[108];                /* name in the directory */
	char comment[80];
};
struct fsdb {
	u32 dirid;
	u8 loaded, pad[3];
	struct fsrec *recs;             /* in the order of their places */
};
#define NFSDB 4

/* Directories known to hold no name that lost characters in the conversion (vfs.c back_lookup): a name
 * not found by the back end's own lookup is then not there */
#define NEXACT 16

#define CH_SHIFT 15                 /* read cache of vol_read, kept true by vol_write: 32 KB chunks */
#define CH_SIZE  (1u << CH_SHIFT)
#define NCHUNK   8

struct vol {
	struct bdev *dev;
	const struct fsops *ops;
	void *fsdata;
	u32 opts;
	int part;                       /* PART=n: the n-th Apple_HFS partition of the map, 1 = first */
	u32 pstart, pcount;             /* the HFS or HFS+ volume found, 512-byte blocks */
	int rw;                         /* the mounted volume takes writes */
	int why;                        /* why it does not: RO_ below; RO_NONE: a volume of a kind that is only read */
	int dirty;                      /* written since the last flush */
	s32 gmtoff;                     /* seconds to add to UTC for local time (HFS+ dates) */
	char name[32];                  /* volume name, ISO Latin-1 */
	u32 cdate;                      /* creation date, seconds since 1978-01-01 */
	struct node *nodes, *root;
	struct fsdb fsdb[NFSDB];
	int fsdb_next;
	struct { u32 chunk; u32 age; u8 *buf; } ch[NCHUNK];
	u32 ch_age;
	u32 exact[NEXACT];              /* directory IDs, the last NEXACT found exact */
	int nexact, exact_next;
	struct icons *icons;            /* what icons.c has found, 0 = nothing yet */
	u32 noinfo;                     /* a directory whose last listing had no name ending in ".info", 0 = none: its icon files are all made ones */
	struct ent base;                /* the file whose icon was looked up last, for icon_make; id 0 = none */
	struct seen *seen;              /* the files and drawers with icons of the directory listed last (icons.c), 0 = none */
	int be;                         /* the mounted back end: BE_HFS, or one in a load file of its own */
};

/* Why a volume that could be written takes no changes (struct vol why). Texts: vfs.c ro_text. From RO_OTHERBUILD on
 * something is wrong, and the mount says so on the console. */
enum {
	RO_NONE,
	RO_OPTION,                      /* the mount entry has no WRITE */
	RO_DEVICE,                      /* the device takes no writes */
	RO_NOWRITER,                    /* HFS+: L:MacFileSystem.hfspluswrite is not there */
	RO_OTHERBUILD,                  /* HFS+: it is of another build, or damaged */
	RO_LOCKED,                      /* locked by the Mac */
	RO_UNCLEAN,                     /* HFS+: not unmounted cleanly */
	RO_FAULTS,                      /* HFS: the same, with faults that libhfs/mend.c does not mend */
	RO_JOURNAL,                     /* HFS+: a journal with pending changes */
	RO_NOJOURNAL,                   /* HFS+: a journal the Mac has not set up yet */
	RO_VERSION,                     /* HFS+: unknown version */
	RO_NUMBERS,                     /* HFS+: file numbers used up */
	RO_HEADER,                      /* HFS+: volume header damaged */
	RO_SECOND,                      /* HFS+: the second volume header differs */
	RO_CATALOG,                     /* HFS+: unknown catalog format */
	RO_WRITE,                       /* a write failed */
	RO_MEMORY,
	RO_READ,                        /* the medium could not be read */
	RO_COUNT
};
struct rotext { const char *why, *help; };      /* why: the reason, in the brackets of "Not writable: <volume> (<reason>)"; help: what lets it be changed, sentences */

struct ofile {
	struct node *n;
	void *fh;                       /* of an icon file: its content, */
	u32 size;                       /* and its length */
	u32 pos;
	u8 write, changed, pad[2];
};

extern const struct fsops hfs_ops, hfsp_ops, iso_ops;

/* Back ends by kind: HFS is in the handler's own code; HFS+ and ISO 9660 are load files of their own
 * (L:MacFileSystem.hfsplus, L:MacFileSystem.iso; becalls.h), which the volume search (vfs.c vol_mount) asks
 * for when it meets a volume of their type. L:MacFileSystem.hfspluswrite, where it is there, is the HFS+ back
 * end in place of L:MacFileSystem.hfsplus (handler.c be_get) */
#define BE_HFS  0
#define BE_HFSP 1
#define BE_ISO  2

/* vfs.c */
int  vol_mount(struct vol *v);
void vol_unmount(struct vol *v);
int  vol_flush(struct vol *v);
extern const struct rotext ro_text[RO_COUNT];
int  vol_read(struct vol *v, u64 off, u32 len, void *buf);
int  vol_write(struct vol *v, u64 off, u32 len, const void *buf);      /* off: byte offset on the medium; 0 or E_IO */
struct node *node_get(struct vol *v, struct node *parent, const struct ent *e);
struct node *node_ref(struct node *n);
void node_put(struct node *n);
int  vfs_lookup(struct vol *v, struct node *from, const char *path, struct node **out);
int  vfs_parent(struct vol *v, struct node *from, const char *path, struct node **dir, char *leaf);
int  vfs_stat(struct node *n, struct ent *e);
int  vfs_list(struct node *dir, struct ent **list);
void vfs_left(struct node *dir);
void vfs_freelist(struct ent *list);
int  vfs_open(struct node *n, int write, struct ofile **of);
int  vfs_create(struct node *dir, const char *leaf, struct node **out);
s32  vfs_read(struct ofile *f, void *buf, u32 len, int *err);
s32  vfs_write(struct ofile *f, const void *buf, u32 len, int *err);
int  vfs_size(struct ofile *f, u32 *size);
int  vfs_setsize(struct ofile *f, u32 size);
void vfs_close(struct ofile *f);
int  vfs_mkdir(struct node *dir, const char *leaf, struct node **out);
int  vfs_delete(struct node *dir, const char *leaf);
int  vfs_rename(struct node *dir, const char *leaf, struct node *ndir, const char *nleaf);
int  vfs_setprot(struct node *dir, const char *leaf, u32 prot);
int  vfs_setcomment(struct node *dir, const char *leaf, const char *comment);
int  vfs_setdate(struct node *dir, const char *leaf, u32 mtime);
int  vfs_info(struct vol *v, u32 *total, u32 *used, u32 *bsize);
int  vfs_relabel(struct vol *v, const char *name);
int  vfs_path(struct node *n, char *buf, int len);
u32  parse_opts(const char *s, int *part);

/* icons.c */
int  icon_wanted(const struct vol *v, const struct ent *e);
int  icon_ent(struct ent *e);
int  icon_make(struct node *n, void **file, u32 *size);
void icons_seen(struct vol *v, struct node *dir, const struct ent *e);
#define ICON_NAME 25                    /* the longest name whose icon file an icon.library before version 44 opens (sys_shorticons) */
int  seen_new(struct vol *v, u32 dir);
int  seen_add(struct vol *v, const struct ent *e, const char *shown);
int  seen_icon(struct vol *v, u32 dir, const char *name, struct ent *e);
int  seen_real(struct vol *v, u32 dir, const char *name, char *real);
int  seen_dir(struct vol *v, u32 dir);
void seen_drop(struct vol *v);
void icons_free(struct vol *v);

/* charset.c */
extern const u8 mac_to_latin[128];
int  latin_to_mac(const char *s, char *out, int max);      /* 0 = every character has a Mac Roman code */
void mac_name_to_latin(const u8 *s, int n, char *out, int max);
int  uni_to_latin(u32 c);                                  /* -1 = no ISO Latin-1 character */
int  uni_name_to_latin(const u16 *s, int n, char *out, int max);
int  latin_to_uni_decomposed(const char *s, u16 *out, int max);
int  ci_eq(const char *a, const char *b);
int  ci_upper(int c);

/* the host or AmigaOS side */
const struct fsops *be_get(struct vol *v, int kind);       /* the back end of a kind, one more user; 0 = not there (a console line says why). v->why is
                                                            * set for one that only reads though the kind can be written */
void be_put(int kind);                                     /* one user less */
int  sys_drawer(int again, const u8 **file, u32 *len);     /* the icon file of a plain drawer on this system, len 0 = none; or E_WAIT. again: a listing begins, it may have
                                                            * changed since it was read */
int  sys_shorticons(void);                                 /* icon.library opens no icon of a name longer than ICON_NAME */
u32  sys_time(void);                                       /* seconds since 1978-01-01, local time */
void sys_log(const char *s);
void sys_lognum(const char *s, u32 v);
/* filedev.c: an image file in the place of a device */
struct IOStdReq;
int file_dev(const char *name, struct IOStdReq *io);
void file_out(struct IOStdReq *io);
#endif
