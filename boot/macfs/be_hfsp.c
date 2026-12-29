/* HFS+ back end of the filesystem handler, on the NetBSD HFS+ library (sys/fs/hfs/libhfs.c by Yevgeny Binder and
 * Dieter Baron, in the form hfsfuse carries it; hfsplus/), which reads. Built with HFSP_WRITE it also writes,
 * through hfspw.c: where the volume was mounted with the option WRITE, with HFSP_WRITE_ALWAYS wherever the
 * medium takes writes. The library reads through the callbacks below; objects are addressed by catalog node ID.
 * Names are stored as decomposed UTF-16 (Apple TN1150, "HFS Plus Names") and shown in ISO Latin-1. Dates are GMT
 * on the volume (TN1150, "HFS Plus Dates"; the creation date of the volume is local time) and shown with the
 * system's offset from GMT. A hard link shows the file it leads to (TN1150, "Hard Links"). Files compressed by
 * the Mac file system (decmpfs) show an empty data fork. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hfsplus/libhfs.h"
#include "macfs.h"
#include "hfspw.h"
#ifdef HFSP_WRITE
#define WR(f) f
#else
#define WR(f) 0
#endif

#define MAC_TO_AMIGA 2335305600u     /* seconds from 1904-01-01 to 1978-01-01 */

/* w: the fork as hfspw.c has it open, 0 = read by the library; wrote: changed through this handle */
struct pfile { struct pfile *next; hfs_extent_descriptor_t *ext; uint16_t n; u32 size; struct hwfork *w; int wrote; };
/* w: 0 = the volume was mounted read only */
struct pdata { hfs_volume vol; hfs_callback_args cb; struct pfile *files; struct hw *w; };

static void cb_error(const char *fmt, const char *file, int line, va_list ap) { (void)file; (void)line; (void)ap; sys_log(fmt); }
static void *cb_alloc(size_t n, hfs_callback_args *a) { (void)a; return malloc(n); }
/* a request for 0 bytes gets a block: the library takes a null result as an error and frees the old block */
static void *cb_realloc(void *p, size_t n, hfs_callback_args *a) { (void)a; return realloc(p, n ? n : 1); }
static void cb_free(void *p, hfs_callback_args *a) { (void)a; free(p); }
static int cb_open(hfs_volume *vol, const char *dev, hfs_callback_args *a) { (void)a; vol->cbdata = (void *)dev; return 0; }
static void cb_close(hfs_volume *vol, hfs_callback_args *a) { (void)vol; (void)a; }

/* length bytes at offset of the volume; an HFS+ volume inside an HFS wrapper lies vol->offset bytes into it */
static int cb_read(hfs_volume *vol, void *buf, uint64_t length, uint64_t offset, hfs_callback_args *a)
{
	struct vol *v = vol->cbdata;
	(void)a;
	if (length > 0x7FFFFFFF) return -1;
	if (vol_read(v, ((u64)v->pstart << 9) + vol->offset + offset, (u32)length, buf)) return -1;
#ifdef HFSP_WRITE
	{
		struct pdata *p = v->fsdata;
		if (p->w && hw_overlay(p->w, offset, (u32)length, buf)) return -1;      /* changes not yet on the medium */
	}
#endif
	return 0;
}

static u32 amiga_time(struct vol *v, u32 mac, int gmt)
{
	s32 off = gmt ? v->gmtoff : 0;
	if (mac < MAC_TO_AMIGA + 86400) return 0;
	return mac - MAC_TO_AMIGA + (u32)off;
}

static u32 clamp(uint64_t n) { return n > 0x7FFFFFFF ? 0x7FFFFFFF : (u32)n; }

/* The Mac's lock as protection bits: the lock flag of a file, and the flags UF_IMMUTABLE and SF_IMMUTABLE of
 * files and folders (TN1150, "HFS Plus Permissions"). A file compressed by the Mac (UF_COMPRESSED) is not written. */
static u32 lock_bits(const hfs_bsd_data_t *b, int locked)
{
	return (locked || ((b->owner_flags | b->admin_flags) & 0x02) ? P_WRITE | P_DELETE : 0) | (b->owner_flags & 0x20 ? P_WRITE : 0);
}

static void to_ent(struct vol *v, hfs_catalog_keyed_record_t *r, const hfs_unistr255_t *name, struct ent *e)
{
	struct pdata *p = v->fsdata;
	u16 back[256];
	int n;
	memset(e, 0, sizeof *e);
	n = uni_name_to_latin(name->unicode, name->length, e->name, sizeof e->name);
	e->pad = (u8)(latin_to_uni_decomposed(e->name, back, 255) != name->length || memcmp(back, name->unicode, 2u * name->length) || n == 0);
	if (!n) strcpy(e->name, "_");
	if (r->type == HFS_REC_FLDR) {
		e->isdir = 1;
		e->id = r->folder.cnid;
		e->mtime = amiga_time(v, r->folder.date_content_mod, 1);
		e->p1 = e->id;
		e->prot = lock_bits(&r->folder.bsd, 0);
		e->fflags = r->folder.user_info.finder_flags;
		return;
	}
	e->p1 = r->file.cnid;                   /* of a hard link the link's own: what is removed or renamed is the link */
	if (r->file.user_info.file_creator == HFS_HFSPLUS_CREATOR && r->file.user_info.file_type == HFS_HARD_LINK_FILE_TYPE) {
		hfs_catalog_keyed_record_t inode;
		if (!hfslib_get_hardlink(&p->vol, r->file.bsd.special.inode_num, &inode, &p->cb) && inode.type == HFS_REC_FILE) *r = inode;
	}
	e->id = r->file.cnid;
	e->size = clamp(r->file.data_fork.logical_size);
	e->rsize = clamp(r->file.rsrc_fork.logical_size);
	e->mtime = amiga_time(v, r->file.date_content_mod, 1);
	e->ftype = r->file.user_info.file_type;
	e->fcreator = r->file.user_info.file_creator;
	e->fflags = r->file.user_info.finder_flags;
	e->prot = lock_bits(&r->file.bsd, r->file.flags & CRF_LOCKED);
#ifdef HFSP_WRITE
	if (p->w) { hw_size(p->w, e->id, 0, &e->size); hw_size(p->w, e->id, 1, &e->rsize); }
#endif
}

static int p_list(struct vol *v, struct node *dir, int (*add)(void *ctx, const struct ent *e), void *ctx);

struct cfind { const char *name; struct ent *e; int err; };

static int cfind_add(void *ctx, const struct ent *e)
{
	struct cfind *c = ctx;
	if (!ci_eq(e->name, c->name)) return 0;
	*c->e = *e;
	c->err = 0;
	return 1;
}

/* A name that is not in the catalog as it is written. On a volume that tells upper and lower case apart (HFSX) the
 * object can be there in another case; to AmigaDOS the two names are one, and a second object must not get it. */
static int other_case(struct vol *v, struct node *dir, const char *name, struct ent *e)
{
	struct pdata *p = v->fsdata;
	struct cfind c = { name, e, E_NOTFOUND };
	if (p->vol.keycmp == hfslib_compare_catalog_keys_bc) p_list(v, dir, cfind_add, &c);
	return c.err;
}

static int p_lookup(struct vol *v, struct node *dir, const char *name, struct ent *e)
{
	struct pdata *p = v->fsdata;
	hfs_catalog_key_t key, real;
	hfs_catalog_keyed_record_t rec, same;
	u16 uname[255];
	int n = latin_to_uni_decomposed(name, uname, 255);
	hfs_cnid_t cnid;
	if (n <= 0 || !hfslib_make_catalog_key(dir->id, (uint16_t)n, uname, &key)) return E_NOTFOUND;
	if (hfslib_find_catalog_record_with_key(&p->vol, &key, &rec, &p->cb)) return other_case(v, dir, name, e);
	if (rec.type != HFS_REC_FLDR && rec.type != HFS_REC_FILE) return E_NOTFOUND;
	if (hfslib_is_private_file(&key)) return E_NOTFOUND;
	/* the name as the catalog spells it, through the object's thread record */
	cnid = rec.type == HFS_REC_FLDR ? rec.folder.cnid : rec.file.cnid;
	if (!hfslib_find_catalog_record_with_cnid(&p->vol, cnid, &same, &real, &p->cb)) to_ent(v, &rec, &real.name, e);
	else to_ent(v, &rec, &key.name, e);
	return 0;
}

static int p_list(struct vol *v, struct node *dir, int (*add)(void *ctx, const struct ent *e), void *ctx)
{
	struct pdata *p = v->fsdata;
	hfs_catalog_keyed_record_t *recs = 0;
	hfs_unistr255_t *names = 0;
	uint32_t count = 0, i;
	struct ent e;
	if (hfslib_get_directory_contents(&p->vol, dir->id, &recs, &names, &count, &p->cb)) return E_IO;
	for (i = 0; i < count; i++) {
		hfs_catalog_key_t key;
		if (recs[i].type != HFS_REC_FLDR && recs[i].type != HFS_REC_FILE) continue;
		key.parent_cnid = dir->id; key.name = names[i];
		if (hfslib_is_private_file(&key)) continue;
		to_ent(v, &recs[i], &names[i], &e);
		if (add(ctx, &e)) break;
	}
	if (recs) hfslib_free(recs, &p->cb);
	if (names) hfslib_free(names, &p->cb);
	return 0;
}

static int p_stat(struct vol *v, struct node *n, struct ent *e)
{
	struct pdata *p = v->fsdata;
	hfs_catalog_keyed_record_t rec;
	hfs_catalog_key_t key;
	if (hfslib_find_catalog_record_with_cnid(&p->vol, n->id, &rec, &key, &p->cb)) return E_NOTFOUND;
	to_ent(v, &rec, &key.name, e);
	return 0;
}

static int p_open(struct vol *v, struct node *n, void **fh)
{
	struct pdata *p = v->fsdata;
	struct pfile *f;
	struct ent e;
	int err;
	if ((err = p_stat(v, n, &e))) return err;
	if (!(f = calloc(1, sizeof *f))) return E_NOMEM;
#ifdef HFSP_WRITE
	/* a volume that a failed write made read only opens no more forks for writing (E_WRPROT): the library reads them */
	if (p->w && (err = hw_fork_open(p->w, n->id, n->fork, &f->w)) && err != E_WRPROT) { free(f); return err; }
	if (f->w) e.size = e.rsize = 0;         /* nothing of it for the library */
#endif
	f->size = n->fork ? e.rsize : e.size;
	if (f->size) f->n = hfslib_get_file_extents(&p->vol, n->id, n->fork ? HFS_RSRCFORK : HFS_DATAFORK, &f->ext, &p->cb);
	f->next = p->files; p->files = f;
	*fh = f;
	return 0;
}

static void p_close(struct vol *v, struct node *n, void *fh)
{
	struct pdata *p = v->fsdata;
	struct pfile *f = fh, **pp;
	(void)n;
	for (pp = &p->files; *pp; pp = &(*pp)->next) if (*pp == f) { *pp = f->next; break; }
#ifdef HFSP_WRITE
	if (f->w) {
		/* The last close gives back the blocks the fork holds beyond its size: a change, which can come after the
		 * flush that put the content on the medium. */
		struct pfile *g;
		if (f->wrote) {
			v->dirty = 1;
			for (g = p->files; g; g = g->next) if (g->w == f->w) g->wrote = 1;
		}
		hw_fork_close(f->w);
	}
#endif
	if (f->ext) hfslib_free(f->ext, &p->cb);
	free(f);
}

static s32 p_read(struct vol *v, struct node *n, void *fh, u32 pos, void *buf, u32 len, int *err)
{
	struct pdata *p = v->fsdata;
	struct pfile *f = fh;
	uint64_t got = 0;
	(void)n;
#ifdef HFSP_WRITE
	if (f->w) return hw_fork_read(f->w, pos, buf, len, err);
#endif
	if (pos >= f->size) return 0;
	if (len > f->size - pos) len = f->size - pos;
	if (!len) return 0;
	if (hfslib_readd_with_extents(&p->vol, buf, &got, len, pos, f->ext, f->n, &p->cb)) { *err = E_IO; return -1; }
	return (s32)got;
}

#ifdef HFSP_WRITE
#define NAMEMAX 107                     /* struct ent, name */
#define LABELMAX 30                     /* struct vol, name */

static s32 p_write(struct vol *v, struct node *n, void *fh, u32 pos, const void *buf, u32 len, int *err)
{
	struct pfile *f = fh;
	(void)v; (void)n;
	if (!f->w) { *err = E_WRPROT; return -1; }
	f->wrote = 1;
	return hw_fork_write(f->w, pos, buf, len, err);
}

static int p_setsize(struct vol *v, struct node *n, void *fh, u32 size)
{
	struct pfile *f = fh;
	(void)v; (void)n;
	if (!f->w) return E_WRPROT;
	f->wrote = 1;
	return hw_fork_setsize(f->w, size);
}

/* An AmigaDOS name of at most max characters as a catalog name of the folder dir; the length, -1 = not one: too long,
 * characters that would be shown as others (charset.c uni_name_to_latin), the names of the files that the library hides */
static int new_name(u32 dir, const char *name, int max, hfs_catalog_key_t *key)
{
	const u8 *s = (const u8 *)name;
	int n;
	for (; *s; s++) if (--max < 0 || *s < 32 || *s == '/' || *s == ':' || (*s >= 0x7F && *s < 0xA0)) return -1;
	n = latin_to_uni_decomposed(name, key->name.unicode, 255);
	if (n <= 0) return -1;
	key->parent_cnid = dir;
	key->name.length = (uint16_t)n;
	return hfslib_is_private_file(key) ? -1 : n;
}

/* The key an object has in the catalog, through its thread record: a name shown in ISO Latin-1 can have lost characters */
static int own_key(struct vol *v, const struct ent *e, hfs_catalog_key_t *key)
{
	struct pdata *p = v->fsdata;
	hfs_catalog_keyed_record_t rec;
	return hfslib_find_catalog_record_with_cnid(&p->vol, e->p1, &rec, key, &p->cb) ? E_NOTFOUND : 0;
}

static int p_create(struct vol *v, struct node *dir, const char *name, int isdir, struct ent *e)
{
	struct pdata *p = v->fsdata;
	hfs_catalog_key_t key;
	u32 id;
	int n = new_name(dir->id, name, NAMEMAX, &key), err;
	if (n < 0) return E_BADNAME;
	if ((err = hw_create(p->w, dir->id, key.name.unicode, n, isdir, &id))) return err;
	return p_lookup(v, dir, name, e) ? E_IO : 0;
}

/* Whether an object may be deleted (its lock, a protection set with it) the volume layer has looked at, as for HFS */
static int p_remove(struct vol *v, struct node *dir, const struct ent *e)
{
	struct pdata *p = v->fsdata;
	hfs_catalog_key_t key;
	int err = own_key(v, e, &key);
	(void)dir;
	return err ? err : hw_remove(p->w, key.parent_cnid, key.name.unicode, key.name.length);
}

static int p_rename(struct vol *v, struct node *dir, const struct ent *e, struct node *ndir, const char *nname, struct ent *ne)
{
	struct pdata *p = v->fsdata;
	hfs_catalog_key_t key, to;
	int n = new_name(ndir->id, nname, NAMEMAX, &to), err;
	(void)dir;
	if (n < 0) return E_BADNAME;
	if ((err = own_key(v, e, &key))) return err;
	if ((err = hw_rename(p->w, key.parent_cnid, key.name.unicode, key.name.length, ndir->id, to.name.unicode, n))) return err;
	return p_lookup(v, ndir, nname, ne) ? E_IO : 0;
}

#define SYMLINK_TYPE 0x736C6E6Bu     /* 'slnk' (TN1150, "Symbolic Links") */

/* what set_attr puts into a catalog record: the date of the content, or type and creator */
struct attr { int typed; u32 date, type, creator, now; int refused; };

static void edit_attr(void *rec, void *ctx)
{
	struct attr *a = ctx;
	u8 *r = rec;
	if (!a->typed) hw_p32(r + CR_MODIFIED, a->date);
	else {
		/* links are told by their type */
		u32 t = hw_g32(r + CR_FTYPE);
		if (hw_g16(r) != 2 || t == HFS_HARD_LINK_FILE_TYPE || t == HFS_DIR_HARD_LINK_FILE_TYPE || t == SYMLINK_TYPE) { a->refused = 1; return; }
		hw_p32(r + CR_FTYPE, a->type);
		hw_p32(r + CR_FCREATOR, a->creator);
	}
	hw_p32(r + CR_CHANGED, a->now);
}

/* a time of the system as a date of the volume: GMT, from 1904 to 2040 */
static u32 mac_time(struct vol *v, u32 t)
{
	u64 m = (u64)t + MAC_TO_AMIGA - (u64)(long long)v->gmtoff;
	return m > 0xFFFFFFFFu ? 0xFFFFFFFFu : (u32)m;
}

static int set_attr(struct vol *v, const struct ent *e, struct attr *a)
{
	struct pdata *p = v->fsdata;
	int err;
	a->now = mac_time(v, sys_time());
	err = hw_update_id(p->w, e->id, edit_attr, a);
	return err ? err : a->refused ? E_WRITEPROT : 0;
}

static int p_setdate(struct vol *v, struct node *dir, const struct ent *e, u32 mtime)
{
	struct attr a = { 0 };
	(void)dir;
	a.date = mac_time(v, mtime);
	return set_attr(v, e, &a);
}

static int p_settype(struct vol *v, struct node *dir, const struct ent *e, u32 type, u32 creator)
{
	struct attr a = { 1 };
	(void)dir;
	a.type = type; a.creator = creator;
	return set_attr(v, e, &a);
}

static int p_flush(struct vol *v)
{
	struct pdata *p = v->fsdata;
	return hw_flush(p->w);
}

static int p_order(struct vol *v)
{
	struct pdata *p = v->fsdata;
	return hw_order(p->w);
}

static int p_relabel(struct vol *v, const char *name)
{
	struct pdata *p = v->fsdata;
	hfs_catalog_key_t key;
	int n = new_name(HFS_CNID_ROOT_PARENT, name, LABELMAX, &key);
	return n < 0 ? E_BADNAME : hw_label(p->w, key.name.unicode, n);
}

static void open_for_writing(struct vol *v)
{
	struct pdata *p = v->fsdata;
	if (v->why == RO_DEVICE) return;
#ifndef HFSP_WRITE_ALWAYS
	if (!(v->opts & O_WRITE)) { v->why = RO_OPTION; return; }
#endif
	v->rw = !hw_open(v, &p->vol, &p->w);
}
#endif

static s32 p_catalog(struct vol *v, u32 pos, void *buf, u32 len)
{
	struct pdata *p = v->fsdata;
	hfs_extent_descriptor_t *ext = 0;
	uint64_t got = 0, size = p->vol.vh.catalog_file.logical_size;
	uint16_t n;
	int err;
	if (pos >= size) return 0;
	if (len > size - pos) len = (u32)(size - pos);
	if (!(n = hfslib_get_file_extents(&p->vol, HFS_CNID_CATALOG, HFS_DATAFORK, &ext, &p->cb))) return -1;
	err = hfslib_readd_with_extents(&p->vol, buf, &got, len, pos, ext, n, &p->cb);
	if (ext) hfslib_free(ext, &p->cb);
	return err ? -1 : (s32)got;
}

static int p_info(struct vol *v, u32 *total, u32 *used, u32 *bsize)
{
	struct pdata *p = v->fsdata;
	*total = p->vol.vh.total_blocks;
	*used = *total - p->vol.vh.free_blocks;
	*bsize = p->vol.vh.block_size;
	return 0;
}

/* Volume header at byte 1024 of the volume: signature 'H+' or 'HX' (TN1150, "Volume Header"); an HFS
 * wrapper has 'BD' there and drEmbedSigWord 'H+' at offset $7C of its master directory block */
static int p_mount(struct vol *v, struct ent *root)
{
	static const hfs_callbacks cbs = { cb_error, cb_alloc, cb_realloc, cb_free, cb_open, cb_close, cb_read };
	struct pdata *p;
	u8 b[512];
	if (v->pcount < 6 || v->dev->rw(v->dev, 0, v->pstart + 2, 1, b)) return E_NOTDOS;
	if (!((b[0] == 'H' && (b[1] == '+' || b[1] == 'X')) || (b[0] == 'B' && b[1] == 'D' && b[0x7C] == 'H' && b[0x7D] == '+'))) return E_NOTDOS;
	if (!(p = calloc(1, sizeof *p))) return E_NOMEM;
	/* the library's callbacks and the keys of its private files are process-wide (hfs_gcb): set again at
	 * each mount, to the same values (handler.c "Process-wide state") */
	hfslib_init((hfs_callbacks *)&cbs);
	hfslib_init_cbargs(&p->cb);
	v->fsdata = p;
	if (hfslib_open_volume((const char *)v, 1, &p->vol, &p->cb)) { free(p); v->fsdata = 0; return E_NOTDOS; }
	if (p->vol.journaled && !hfslib_is_journal_clean(&p->vol))
		sys_log(p->vol.jib.flags & HFS_JOURNAL_NEEDS_INIT_MASK ? "hfs+: journal not set up yet" : "hfs+: journal with pending changes, not replayed");
	uni_name_to_latin(p->vol.name.unicode, p->vol.name.length, v->name, 31);
	if (!v->name[0]) strcpy(v->name, "Untitled");
	v->cdate = amiga_time(v, p->vol.vh.date_created, 0);
	v->rw = 0;
	if (!v->dev->writable) v->why = RO_DEVICE;
	root->id = HFS_CNID_ROOT_FOLDER;
#ifdef HFSP_WRITE
	open_for_writing(v);
#endif
	return 0;
}

static void p_unmount(struct vol *v)
{
	struct pdata *p = v->fsdata;
	struct pfile *f, *nx;
#ifdef HFSP_WRITE
	/* it closes the forks still open */
	if (p->w && hw_close(p->w)) sys_log("hfs+: volume not closed");
	p->w = 0;
#endif
	for (f = p->files; f; f = nx) { nx = f->next; if (f->ext) hfslib_free(f->ext, &p->cb); free(f); }
	hfslib_close_volume(&p->vol, &p->cb);
	free(p);
	v->fsdata = 0;
}

const struct fsops hfsp_ops = {
	"HFS+", p_mount, p_unmount, p_lookup, p_list, p_stat, p_open, p_close, p_read, WR(p_write), WR(p_setsize), WR(p_create),
	WR(p_remove), WR(p_rename), WR(p_setdate), WR(p_settype), WR(p_flush), p_info, WR(p_relabel), 1, WR(p_order), p_catalog
};
