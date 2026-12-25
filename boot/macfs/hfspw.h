/* Writing on HFS+ volumes, beside the reader in hfsplus/ (hfspw.c). A back end mounts the volume with the
 * reader, asks hw_open whether it can be written, and passes every change through the calls below; its read
 * callback lays hw_overlay over what it read, so that the reader sees changes not yet on the medium.
 *
 * Results are the E_ codes of macfs.h, 0 = done. Names are decomposed UTF-16 in the host's byte order,
 * 1 to 255 characters. After a failure of the medium in the middle of a change the volume is read only
 * (v->rw = 0) and every later change gives E_WRPROT. */
#ifndef HFSPW_H
#define HFSPW_H
#include "hfsplus/libhfs.h"
#include "macfs.h"

struct hw;                              /* a volume open for writing */
struct hwfork;                          /* a fork open for writing, one for all users of it */

/* From the volume layer, not in macfs.h: len bytes at the byte offset off of the medium, any alignment;
 * 0 or E_IO. Nothing is held back: the order of the calls is the order on the medium. */
int  vol_write(struct vol *v, u64 off, u32 len, const void *buf);

/* hv: the volume as the reader opened it. A volume that cannot be written gives E_WRPROT and *why, the
 * reason. Nothing is written before the first change. */
int  hw_open(struct vol *v, hfs_volume *hv, struct hw **w, const char **why);
/* Called after len bytes at voloff (from the start of the HFS+ volume) were read into buf */
int  hw_overlay(struct hw *w, u64 voloff, u32 len, u8 *buf);

int  hw_create(struct hw *w, u32 parent, const u16 *name, int n, int isdir, u32 *id);
int  hw_remove(struct hw *w, u32 parent, const u16 *name, int n);
/* The caller sees to it that a folder is not moved below itself (vfs_rename does) */
int  hw_rename(struct hw *w, u32 p1, const u16 *n1, int l1, u32 p2, const u16 *n2, int l2);
int  hw_label(struct hw *w, const u16 *name, int n);
/* edit gets the catalog record as it lies on the medium (big endian; the CR_ offsets below), 4-aligned.
 * It may change dates, bsdInfo, Finder information, the text encoding and the lock flag of a file; the rest is the
 * engine's and is put back. hw_update_id finds the object by its catalog node ID: the way to the file a
 * hard link leads to. */
int  hw_update(struct hw *w, u32 parent, const u16 *name, int n, void (*edit)(void *rec, void *ctx), void *ctx);
int  hw_update_id(struct hw *w, u32 cnid, void (*edit)(void *rec, void *ctx), void *ctx);

int  hw_fork_open(struct hw *w, u32 cnid, int rsrc, struct hwfork **f);
void hw_fork_close(struct hwfork *f);
s32  hw_fork_read(struct hwfork *f, u32 pos, void *buf, u32 len, int *err);
s32  hw_fork_write(struct hwfork *f, u32 pos, const void *buf, u32 len, int *err);   /* fewer than len: the volume is full */
int  hw_fork_setsize(struct hwfork *f, u32 size);
u32  hw_fork_size(struct hwfork *f);
/* 1 and the present size when the fork is open for writing: its catalog record can be behind */
int  hw_size(struct hw *w, u32 cnid, int rsrc, u32 *size);

int  hw_flush(struct hw *w);            /* everything on the medium, the volume marked as cleanly unmounted */
int  hw_close(struct hw *w);            /* hw_flush, and the memory given back */

/* Catalog file and folder records (xnu bsd/hfs/hfs_format.h, HFSPlusCatalogFolder and HFSPlusCatalogFile) */
#define CR_TYPE       0                 /* u16: 1 folder, 2 file, 3 folder thread, 4 file thread */
#define CR_FLAGS      2                 /* u16 */
#define CR_VALENCE    4                 /* u32, folder: objects in it */
#define CR_ID         8                 /* u32: catalog node ID */
#define CR_CREATED   12                 /* u32 dates, seconds since 1904, GMT */
#define CR_MODIFIED  16
#define CR_CHANGED   20
#define CR_ACCESSED  24
#define CR_OWNERFLAGS 41                /* u8, bsdInfo.ownerFlags */
#define CR_FTYPE     48                 /* u32, file: userInfo.fdType */
#define CR_FCREATOR  52                 /* u32, file: userInfo.fdCreator */
#define CR_FFLAGS    56                 /* u16, Finder flags of files and folders both */
#define CR_ENCODING  80                 /* u32 */
#define CR_FOLDERS   84                 /* u32, folder: folders in it, where flag 0x10 is set */
#define CR_DATA      88                 /* fork data, 80 bytes */
#define CR_RSRC     168
#define CRF_LOCKED  0x01                /* file: locked */

static inline u32 hw_g16(const u8 *p) { return (u32)p[0] << 8 | p[1]; }
static inline u32 hw_g32(const u8 *p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }
static inline void hw_p16(u8 *p, u32 v) { p[0] = (u8)(v >> 8); p[1] = (u8)v; }
static inline void hw_p32(u8 *p, u32 v) { p[0] = (u8)(v >> 24); p[1] = (u8)(v >> 16); p[2] = (u8)(v >> 8); p[3] = (u8)v; }
#endif
