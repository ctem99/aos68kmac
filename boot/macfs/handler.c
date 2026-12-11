/* Filesystem handler for Mac and CD volumes: the AmigaDOS side. One handler process per mount entry; it
 * serves the packets of dos/dosextens.h on the volume layer (vfs.c) and keeps the volume's entry in the
 * DOS list. What belongs to the mount entry is held in its struct unit, which every function that uses it
 * is given; what the process holds for every unit is listed under "Process-wide state".
 *
 * Mount entry: FileSystem = this file, Device and Unit = the disk (macscsi.device: 7 = the first CD-ROM
 * drive, 8-15 = the Mac volumes, 0-6 = a disk by SCSI ID), Control = options (macfs.h O_; PART=n chooses
 * the n-th HFS partition of a disk), GlobVec = -1.
 *
 * Volumes come and go with the medium (TD_ADDCHANGEINT on a removable unit). A volume that leaves while
 * locks refer to it keeps its DOS list entry without a handler port; when the same volume (name and
 * creation date) returns, its locks are valid again. Open files of a volume that left are closed.
 * Changes are flushed within a second of a write, and by ACTION_FLUSH and ACTION_INHIBIT.
 *
 * Structures: NDK 3.1 (dos/dosextens.h, dos/filehandler.h, dos/exall.h, dos/notify.h, devices/trackdisk.h).
 * DOS list changes are made with AttemptLockDosList and tried again later when the list is busy: a
 * handler that waits for the list while its owner waits for the handler would stop both. */
#include <exec/types.h>
#include <exec/memory.h>
#include <exec/io.h>
#include <exec/ports.h>
#include <exec/tasks.h>
#include <exec/interrupts.h>
#include <exec/execbase.h>
#include <devices/trackdisk.h>
#include <devices/timer.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/filehandler.h>
#include <dos/exall.h>
#include <dos/notify.h>
#include <libraries/locale.h>
#include <stdlib.h>
#include <string.h>
#include "macfs.h"
#include "amiga.h"

#define BADDR_(x)  ((void *)((u32)(x) << 2))
#define MKBADDR_(x) ((u32)(x) >> 2)
#define TD_READ64_  24
#define TD_WRITE64_ 25
#define LOCK_MAGIC 0x4D46534C       /* 'MFSL' */
#define FH_MAGIC   0x4D465346       /* 'MFSF' */
#define ERROR_BAD_NUMBER_ 115
#define IOERR_NOCMD_ (-3)           /* exec/errors.h */
#define ID_BUSY_ 0x42555359         /* 'BUSY': the disk type of an inhibited drive */
#define ED_OWNER_ 7
#define ACTION_GET_DISK_FSSM_  4201 /* dos/dosextens.h of later NDKs: the mount entry's FileSysStartupMsg */
#define ACTION_FREE_DISK_FSSM_ 4202

void *g_sys, *g_dos, *g_pool;
static const char version[] __attribute__((used)) = "$VER: MacFileSystem 1.0 (4.12.2026)";

struct mvol {                        /* a volume and its DOS list entry */
	struct mvol *next;
	struct vol v;
	struct DeviceList *dl;           /* 0 = not in the DOS list yet */
	u8 present, listed, pad[2];
};

struct mlock {
	struct FileLock fl;
	u32 magic;
	struct mlock *next;
	struct mvol *mv;
	struct node *n;
	struct ent *snap, *cur;          /* directory snapshot of ExNext and ExAll, and the next entry */
	u32 curidx;
};

struct mfh {
	u32 magic;
	struct mfh *next;
	struct mvol *mv;
	struct node *n;
	struct ofile *of;                /* 0 = the volume left the drive */
	s32 access;
};

struct notify { struct notify *next; struct NotifyRequest *nr; };

/* One mount entry: its device unit, its volumes, locks, files and notification requests */
struct unit {
	struct MsgPort *port;            /* where its packets arrive and where its locks and volumes point */
	struct MsgPort *ioport, *tport, *nport;
	struct DeviceNode *devnode;
	struct FileSysStartupMsg *startup;
	struct IOStdReq *io, *chgio, *inio;
	struct timerequest *tio;
	struct Interrupt chgint;         /* given to the device (TD_ADDCHANGEINT): public memory */
	u32 chgdata[2], chgsig;
	s32 sig;                         /* chgsig's signal number, -1 = none */
	struct bdev bdev;                /* bdev.priv = the unit */
	struct mvol *vols, *cur;         /* every volume with a lock left; the one in the drive */
	struct mlock *locks;
	struct mfh *files;
	struct notify *notifies;
	u32 opts, unit, disktype;
	int part, inhibited, timer_on, removable, use32, dying, pending;
};

/* Process-wide state, shared by every unit the process serves; the process runs one packet or event at a
 * time, so each holds for several units:
 * - g_sys, g_dos, g_pool (amiga.h): the libraries and the memory pool, one per process.
 * - gmtoff: the system's offset from GMT, read from the Locale preferences when the process starts.
 * - errno (libc.c) and libhfs's hfs_error: the last error, set and read within one call of one unit.
 * - libhfs's hfs_mounts and curvol: the HFS volumes of every unit. hfs_mount's same-volume search compares
 *   the medium handle (be_hfs.c os_same: the volume's own struct hdata); curvol is used only for a null
 *   volume, which be_hfs.c never passes; an absolute path stays on the volume it was given for
 *   (libhfs/volume.c v_resolve); hfs_flushall and hfs_umountall are not called.
 * - libhfs's tzdiff (data.c): 0, set at the first date conversion (no mktime: HAVE_MKTIME is not defined).
 * - the NetBSD library's hfs_gcb and its keys of the private files (hfsplus/libhfs.c): set by hfslib_init
 *   at every HFS+ mount (be_hfsp.c p_mount) to the same callbacks and keys.
 * vfs.c keeps no state of its own: its lookup cache is in struct vol. */
static s32 gmtoff;

/* ---- console text of development builds (cart/vecs.c: RTGINFO[8] = puts, 0 in a release build) ---- */
#ifndef RELEASE
#define RTGINFO ((volatile u32 *)0x00F7F100)
void sys_log(const char *s)
{
	if (RTGINFO[8]) { ((void (*)(const char *))RTGINFO[8])("[fs] "); ((void (*)(const char *))RTGINFO[8])(s); ((void (*)(const char *))RTGINFO[8])("\n"); }
}
void sys_lognum(const char *s, u32 v)
{
	char t[12];
	int n = 0;
	if (!RTGINFO[8]) return;
	((void (*)(const char *))RTGINFO[8])("[fs] "); ((void (*)(const char *))RTGINFO[8])(s); ((void (*)(const char *))RTGINFO[8])(" ");
	do t[n++] = (char)('0' + v % 10); while (v /= 10);
	while (n) { char c[2]; c[0] = t[--n]; c[1] = 0; ((void (*)(const char *))RTGINFO[8])(c); }
	((void (*)(const char *))RTGINFO[8])("\n");
}
#else
void sys_log(const char *s) { (void)s; }
void sys_lognum(const char *s, u32 v) { (void)s; (void)v; }
#endif

u32 sys_time(void)
{
	struct DateStamp d;
	DateStamp(&d);
	return (u32)d.ds_Days * 86400 + (u32)d.ds_Minute * 60 + (u32)d.ds_Tick / 50;
}

static void to_stamp(u32 secs, struct DateStamp *d)
{
	d->ds_Days = (LONG)(secs / 86400);
	d->ds_Minute = (LONG)(secs % 86400 / 60);
	d->ds_Tick = (LONG)(secs % 60 * 50);
}

/* ---- device ---- */

/* dev_cmd and lock_node are kept out of line: GCC 16.2 -O2 inlines them at every caller once they take the
 * unit (1,916 bytes more code, 2026-12-11) */
static __attribute__((noinline)) int dev_cmd(struct unit *u, u16 cmd, u32 off, u32 hi, u32 len, void *data)
{
	struct IOStdReq *io = u->io;
	io->io_Command = cmd; io->io_Flags = 0;
	io->io_Offset = off; io->io_Actual = hi; io->io_Length = len; io->io_Data = data;
	return DoIO(io);
}

/* 512-byte blocks through TD_READ64/TD_WRITE64 (high part of the byte offset in io_Actual); a device
 * without them (IOERR_NOCMD) gets CMD_READ and CMD_WRITE, below 4 GB */
static int amiga_rw(struct bdev *d, int write, u32 blk, u32 n, void *buf)
{
	struct unit *u = d->priv;
	int err;
	if (!u->use32) {
		err = dev_cmd(u, write ? TD_WRITE64_ : TD_READ64_, blk << 9, blk >> 23, n << 9, buf);
		if (err != IOERR_NOCMD_) return err;
		u->use32 = 1;
	}
	if ((blk + n) >> 23) return -1;
	return dev_cmd(u, write ? CMD_WRITE : CMD_READ, blk << 9, 0, n << 9, buf);
}

static int medium_present(struct unit *u)
{
	if (dev_cmd(u, TD_CHANGESTATE, 0, 0, 0, 0)) return 1;
	return u->io->io_Actual == 0;
}

static void timer_start(struct unit *u, u32 secs, u32 micros)
{
	struct timerequest *tio = u->tio;
	if (u->timer_on) return;
	tio->tr_node.io_Command = TR_ADDREQUEST;
	tio->tr_time.tv_secs = secs; tio->tr_time.tv_micro = micros;
	SendIO(tio);
	u->timer_on = 1;
}

/* IECLASS_DISKINSERTED or IECLASS_DISKREMOVED to input.device: Workbench reads the DOS list again. The
 * event is on the stack: input.device is done with it when DoIO returns (IND_WRITEEVENT autodoc, 3.1:
 * "The contents of the input event are destroyed"). */
static void disk_event(struct unit *u, int cls)
{
	struct InputEvent ev;
	struct IOStdReq *inio = u->inio;
	if (!inio) return;
	memset(&ev, 0, sizeof ev);
	ev.ie_Class = (UBYTE)cls;
	ev.ie_Qualifier = IEQUALIFIER_MULTIBROADCAST;
	inio->io_Command = IND_WRITEEVENT; inio->io_Flags = 0;
	inio->io_Length = sizeof ev; inio->io_Data = &ev;
	(void)DoIO(inio);
}

/* ---- DOS list ---- */

/* BCPL string of at most max characters; a zero byte follows it where the field has room for one */
static void bstr_set(u8 *b, const char *s, int max, int room)
{
	int n = (int)strlen(s);
	if (n > max) n = max;
	b[0] = (u8)n;
	memcpy(b + 1, s, (u32)n);
	if (n + 1 < room) b[n + 1] = 0;
}

/* The changes the DOS list still needs: a volume present and not listed is added; a volume that left is
 * removed once no lock refers to it, and its memory freed. Returns 0 when the list was busy. */
static int doslist_sync(struct unit *u)
{
	struct mvol *mv, **pp;
	int need = 0;
	for (mv = u->vols; mv; mv = mv->next) if ((mv->present && !mv->listed) || (!mv->present && !mv->v.nodes)) need = 1;
	if (!need) { u->pending = 0; return 1; }
	{
		u32 dl = AttemptLockDosList(LDF_VOLUMES | LDF_WRITE);
		if (dl < 2) { u->pending = 1; timer_start(u, 0, 100000); return 0; }      /* V39 returns 1 for a busy list */
	}
	for (pp = &u->vols; (mv = *pp); ) {
		if (mv->present && !mv->listed && mv->dl) { AddDosEntry(mv->dl); mv->listed = 1; }
		if (!mv->present && !mv->v.nodes) {
			if (mv->dl) { if (mv->listed) RemDosEntry(mv->dl); FreeDosEntry(mv->dl); }
			*pp = mv->next;
			free(mv);
			continue;
		}
		pp = &mv->next;
	}
	UnLockDosList(LDF_VOLUMES | LDF_WRITE);
	u->pending = 0;
	disk_event(u, u->cur ? IECLASS_DISKINSERTED : IECLASS_DISKREMOVED);
	return 1;
}

static void make_entry(struct unit *u, struct mvol *mv)
{
	struct DeviceList *dl = MakeDosEntry(mv->v.name, DLT_VOLUME);
	if (!dl) return;
	dl->dl_Task = u->port;
	to_stamp(mv->v.cdate, &dl->dl_VolumeDate);
	dl->dl_DiskType = ID_DOS_DISK;
	mv->dl = dl;
}

/* ---- volumes ---- */

static void close_files(struct unit *u, struct mvol *mv)
{
	struct mfh *f;
	for (f = u->files; f; f = f->next) if (f->mv == mv && f->of) { vfs_close(f->of); f->of = 0; }
}

static void unmount(struct unit *u)
{
	struct mvol *mv = u->cur;
	if (!mv) return;
	close_files(u, mv);
	vol_unmount(&mv->v);
	mv->present = 0;
	if (mv->dl) mv->dl->dl_Task = 0;
	u->cur = 0;
	u->disktype = ID_NO_DISK_PRESENT;
	doslist_sync(u);
}

/* Offset of local time from GMT, from the Locale preferences when locale.library is there (HFS+ dates) */
static void read_gmtoff(void)
{
	void *loc = OpenLibrary("locale.library", 38);
	if (loc) {
		struct Locale *l = OpenLocale(loc, 0);
		if (l) { gmtoff = -60 * (s32)l->loc_GMTOffset; CloseLocale(loc, l); }       /* minutes, positive to the west */
		CloseLibrary(loc);
	}
}

static void mount(struct unit *u)
{
	struct DriveGeometry g;
	struct bdev *bdev = &u->bdev;
	struct mvol *mv, *old;
	int err;
	if (u->cur || u->inhibited) return;
	u->disktype = ID_NO_DISK_PRESENT;
	if (!medium_present(u)) return;
	u->disktype = ID_UNREADABLE_DISK;
	memset(&g, 0, sizeof g);
	if (dev_cmd(u, TD_GETGEOMETRY, 0, 0, sizeof g, &g) || !g.dg_TotalSectors || g.dg_SectorSize < 512) return;
	bdev->nblk = g.dg_TotalSectors > 0xFFFFFFFFu / (g.dg_SectorSize >> 9) ? 0xFFFFFFFFu : g.dg_TotalSectors * (g.dg_SectorSize >> 9);
	bdev->writable = !dev_cmd(u, TD_PROTSTATUS, 0, 0, 0, 0) && u->io->io_Actual == 0;
	bdev->rw = amiga_rw;
	bdev->priv = u;
	if (!(mv = calloc(1, sizeof *mv))) return;
	mv->v.dev = bdev; mv->v.opts = u->opts; mv->v.part = u->part; mv->v.gmtoff = gmtoff;
	if ((err = vol_mount(&mv->v))) {
		free(mv);
		u->disktype = ID_NOT_REALLY_DOS;
		sys_lognum("no volume found, unit", u->unit);
		return;
	}
	/* the same volume back in the drive: its entry and its locks are taken up again */
	for (old = u->vols; old; old = old->next) if (!old->present && old->v.cdate == mv->v.cdate && !strcmp(old->v.name, mv->v.name)) break;
	if (old) {
		vol_unmount(&mv->v);
		free(mv);
		mv = old;
		mv->v.dev = bdev; mv->v.opts = u->opts; mv->v.part = u->part; mv->v.gmtoff = gmtoff;
		if (vol_mount(&mv->v)) { u->disktype = ID_NOT_REALLY_DOS; return; }
	} else {
		make_entry(u, mv);
		mv->next = u->vols; u->vols = mv;
	}
	mv->present = 1;
	if (mv->dl) mv->dl->dl_Task = u->port;
	u->cur = mv;
	u->disktype = ID_DOS_DISK;
	sys_log(mv->v.ops->name);
	sys_log(mv->v.name);
	doslist_sync(u);
}

static void media_change(struct unit *u)
{
	if (u->cur) unmount(u);
	mount(u);
}

/* ---- locks ---- */

static int lock_new(struct unit *u, struct mvol *mv, struct node *n, s32 access, struct mlock **out)
{
	struct mlock *l;
	if (access == EXCLUSIVE_LOCK ? (n->shared || n->excl) : n->excl) return E_INUSE;
	if (!(l = calloc(1, sizeof *l))) return E_NOMEM;
	l->magic = LOCK_MAGIC;
	l->fl.fl_Key = (LONG)n;
	l->fl.fl_Access = access;
	l->fl.fl_Task = u->port;
	l->fl.fl_Volume = MKBADDR_(mv->dl);
	l->mv = mv;
	l->n = node_ref(n);
	if (access == EXCLUSIVE_LOCK) n->excl++; else n->shared++;
	l->next = u->locks; u->locks = l;
	*out = l;
	return 0;
}

static void lock_free(struct unit *u, struct mlock *l)
{
	struct mlock **pp;
	for (pp = &u->locks; *pp; pp = &(*pp)->next) if (*pp == l) { *pp = l->next; break; }
	if (l->fl.fl_Access == EXCLUSIVE_LOCK) l->n->excl--; else l->n->shared--;
	vfs_freelist(l->snap);
	node_put(l->n);
	l->magic = 0;
	free(l);
}

/* The lock of a packet argument; a zero lock is the root of the volume in the drive. 0 with *err set when
 * there is no such object to work on. */
static __attribute__((noinline)) struct node *lock_node(struct unit *u, u32 bptr, struct mlock **lp, int *err)
{
	struct mlock *l = BADDR_(bptr);
	if (lp) *lp = l;
	if (!l) {
		if (!u->cur) { *err = u->disktype == ID_NO_DISK_PRESENT ? E_NODISK : E_NOTDOS; return 0; }
		return u->cur->v.root;
	}
	if (l->magic != LOCK_MAGIC) { *err = E_BADLOCK; return 0; }
	if (l->n->gone || !l->mv->present) { *err = E_NOTMOUNTED; return 0; }
	return l->n;
}

static void bstr_get(u32 bptr, char *out, int max)
{
	u8 *b = BADDR_(bptr);
	int n = b ? b[0] : 0;
	if (n > max - 1) n = max - 1;
	if (b) memcpy(out, b + 1, (u32)n);
	out[n] = 0;
}

/* ---- notification (dos/notify.h) ---- */

static void notify_send(struct unit *u, struct notify *nf)
{
	struct NotifyRequest *nr = nf->nr;
	if (nr->nr_Flags & NRF_SEND_SIGNAL) Signal(nr->nr_stuff.nr_Signal.nr_Task, 1u << nr->nr_stuff.nr_Signal.nr_SignalNum);
	else if (nr->nr_Flags & NRF_SEND_MESSAGE) {
		struct NotifyMessage *m;
		if ((nr->nr_Flags & NRF_WAIT_REPLY) && nr->nr_MsgCount) { nr->nr_Flags |= NRF_MAGIC; return; }
		if (!(m = AllocVec(sizeof *m, MEMF_PUBLIC | MEMF_CLEAR))) return;
		m->nm_ExecMessage.mn_ReplyPort = u->nport;
		m->nm_ExecMessage.mn_Length = sizeof *m;
		m->nm_Class = NOTIFY_CLASS; m->nm_Code = NOTIFY_CODE; m->nm_NReq = nr;
		nr->nr_MsgCount++;
		PutMsg(nr->nr_stuff.nr_Msg.nr_Port, &m->nm_ExecMessage);
	}
}

/* Requests are matched by the path after the colon: dos.library keeps the name as the caller gave it
 * (device or volume name in front), and every request here is for this handler's volume */
static void notify_path(struct unit *u, const char *path)
{
	struct notify *nf;
	const char *p = strchr(path, ':');
	p = p ? p + 1 : path;
	for (nf = u->notifies; nf; nf = nf->next) {
		const char *q = strchr((const char *)nf->nr->nr_FullName, ':');
		if (ci_eq(q ? q + 1 : (const char *)nf->nr->nr_FullName, p)) notify_send(u, nf);
	}
}

/* A change of an object: requests on the object and on its directory are served */
static void notify_change(struct unit *u, struct node *dir, const char *leaf)
{
	char path[300];
	int n;
	if (!u->notifies || vfs_path(dir, path, sizeof path - 110)) return;
	notify_path(u, path);
	if (!leaf) return;
	n = (int)strlen(path);
	if (path[n - 1] != ':') path[n++] = '/';
	strcpy(path + n, leaf);
	notify_path(u, path);
}

static void notify_node(struct unit *u, struct node *n)
{
	if (n->parent) notify_change(u, n->parent, n->name);
}

/* ---- examine ---- */

static void fill_fib(struct FileInfoBlock *fib, const struct ent *e, int root)
{
	s32 type = root ? ST_ROOT : e->isdir ? ST_USERDIR : ST_FILE;
	fib->fib_DirEntryType = fib->fib_EntryType = type;
	bstr_set((u8 *)fib->fib_FileName, e->name, 107, 108);
	bstr_set((u8 *)fib->fib_Comment, e->comment, 79, 80);
	fib->fib_Protection = (LONG)e->prot;
	fib->fib_Size = (LONG)(e->isdir ? 0 : e->size > 0x7FFFFFFF ? 0x7FFFFFFF : e->size);      /* dos.library sizes are signed */
	fib->fib_NumBlocks = (LONG)((e->size + 511) >> 9);
	to_stamp(e->mtime, &fib->fib_Date);
	fib->fib_OwnerUID = fib->fib_OwnerGID = 0;
}

static int snapshot(struct mlock *l)
{
	int err;
	vfs_freelist(l->snap);
	l->snap = l->cur = 0; l->curidx = 0;
	if ((err = vfs_list(l->n, &l->snap))) return err;
	l->cur = l->snap;
	return 0;
}

/* The idx-th entry of the lock's directory snapshot, 0 at the end */
static struct ent *snap_at(struct mlock *l, u32 idx)
{
	if (idx < l->curidx) { l->cur = l->snap; l->curidx = 0; }
	while (l->cur && l->curidx < idx) { l->cur = l->cur->next; l->curidx++; }
	return l->cur;
}

static s32 exall(struct mlock *l, u8 *buf, u32 size, s32 type, struct ExAllControl *eac, int *err)
{
	static const u8 fixed[] = { 0, 8, 12, 16, 20, 32, 36, 40 };      /* bytes of ExAllData up to each ED_ type */
	struct ExAllData *last = 0;
	struct ent *e;
	u32 idx = eac->eac_LastKey;
	eac->eac_Entries = 0;
	if (type < ED_NAME || type > ED_OWNER_) { *err = ERROR_BAD_NUMBER_; return DOSFALSE; }
	if (!idx && (*err = snapshot(l))) return DOSFALSE;
	if (idx && !l->snap) { *err = E_NOMORE; return DOSFALSE; }
	for (; (e = snap_at(l, idx)); idx++) {
		u32 nl = (u32)strlen(e->name) + 1, cl = type >= ED_COMMENT ? (u32)strlen(e->comment) + 1 : 0;
		u32 need = (fixed[type] + nl + cl + 3) & ~3u;
		struct ExAllData *ed = (struct ExAllData *)buf;
		u8 *s = buf + fixed[type];
		if (eac->eac_MatchString && !MatchPatternNoCase(eac->eac_MatchString, e->name)) continue;
		if (need > size) break;
		ed->ed_Next = 0;
		ed->ed_Name = s; memcpy(s, e->name, nl); s += nl;
		if (type >= ED_TYPE) ed->ed_Type = e->isdir ? ST_USERDIR : ST_FILE;
		if (type >= ED_SIZE) ed->ed_Size = e->isdir ? 0 : e->size > 0x7FFFFFFF ? 0x7FFFFFFF : e->size;
		if (type >= ED_PROTECTION) ed->ed_Prot = e->prot;
		if (type >= ED_DATE) { struct DateStamp d; to_stamp(e->mtime, &d); ed->ed_Days = (ULONG)d.ds_Days; ed->ed_Mins = (ULONG)d.ds_Minute; ed->ed_Ticks = (ULONG)d.ds_Tick; }
		if (type >= ED_COMMENT) { ed->ed_Comment = s; memcpy(s, e->comment, cl); }
		if (type >= ED_OWNER_) { ed->ed_OwnerUID = 0; ed->ed_OwnerGID = 0; }
		if (eac->eac_MatchFunc && !hook_call(eac->eac_MatchFunc, ed, &type)) continue;
		if (last) last->ed_Next = ed;
		last = ed;
		eac->eac_Entries++;
		buf += need; size -= need;
	}
	eac->eac_LastKey = idx;
	if (e) return DOSTRUE;
	vfs_freelist(l->snap);
	l->snap = l->cur = 0; l->curidx = 0;
	*err = E_NOMORE;
	return DOSFALSE;
}

/* ---- files ---- */

static int fh_new(struct unit *u, struct mvol *mv, struct node *n, s32 access, int write, struct mfh **out)
{
	struct mfh *f;
	int err;
	if (access == EXCLUSIVE_LOCK ? (n->shared || n->excl) : n->excl) return E_INUSE;
	if (!(f = calloc(1, sizeof *f))) return E_NOMEM;
	if ((err = vfs_open(n, write, &f->of))) { free(f); return err; }
	f->magic = FH_MAGIC; f->mv = mv; f->n = node_ref(n); f->access = access;
	if (access == EXCLUSIVE_LOCK) n->excl++; else n->shared++;
	f->next = u->files; u->files = f;
	*out = f;
	return 0;
}

static void fh_free(struct unit *u, struct mfh *f)
{
	struct mfh **pp;
	int changed = f->of && f->of->changed;
	for (pp = &u->files; *pp; pp = &(*pp)->next) if (*pp == f) { *pp = f->next; break; }
	if (f->of) vfs_close(f->of);
	if (changed) notify_node(u, f->n);
	if (f->access == EXCLUSIVE_LOCK) f->n->excl--; else f->n->shared--;
	node_put(f->n);
	f->magic = 0;
	free(f);
}

/* ACTION_FINDINPUT, ACTION_FINDOUTPUT and ACTION_FINDUPDATE */
static int open_file(struct unit *u, struct DosPacket *dp, s32 mode)
{
	struct FileHandle *fh = BADDR_(dp->dp_Arg1);
	struct mvol *cur = u->cur;
	struct node *from, *n = 0, *dir;
	struct mfh *f;
	char name[256], leaf[108];
	int err = 0, made = 0;
	if (!(from = lock_node(u, (u32)dp->dp_Arg2, 0, &err))) return err;
	bstr_get((u32)dp->dp_Arg3, name, sizeof name);
	if (mode == ACTION_FINDOUTPUT) {
		if ((err = vfs_parent(&cur->v, from, name, &dir, leaf))) return err;
		err = vfs_create(dir, leaf, &n);
		made = !err;
		if (made) notify_change(u, dir, leaf);
		node_put(dir);
	} else {
		err = vfs_lookup(&cur->v, from, name, &n);
		if (err == E_NOTFOUND && mode == ACTION_FINDUPDATE) {
			if ((err = vfs_parent(&cur->v, from, name, &dir, leaf))) return err;
			err = vfs_create(dir, leaf, &n);
			made = !err;
			if (made) notify_change(u, dir, leaf);
			node_put(dir);
		}
	}
	if (err) return err;
	err = fh_new(u, cur, n, mode == ACTION_FINDOUTPUT ? EXCLUSIVE_LOCK : SHARED_LOCK, made || (mode == ACTION_FINDUPDATE && cur->v.rw), &f);
	node_put(n);
	if (err) return err;
	fh->fh_Arg1 = (LONG)f;
	return 0;
}

static struct mfh *fh_arg(s32 arg, int *err)
{
	struct mfh *f = (struct mfh *)arg;
	if (!f || f->magic != FH_MAGIC) { *err = E_BADLOCK; return 0; }
	if (!f->of) { *err = E_NOTMOUNTED; return 0; }
	return f;
}

/* ---- packets ---- */

static void info(struct unit *u, struct InfoData *id)
{
	struct mvol *cur = u->cur;
	u32 total = 0, used = 0, bsize = 512;
	memset(id, 0, sizeof *id);
	id->id_UnitNumber = (LONG)u->unit;
	id->id_DiskType = u->inhibited ? ID_BUSY_ : (LONG)u->disktype;
	id->id_DiskState = ID_WRITE_PROTECTED;
	if (cur) {
		vfs_info(&cur->v, &total, &used, &bsize);
		id->id_DiskState = cur->v.rw ? ID_VALIDATED : ID_WRITE_PROTECTED;
		id->id_VolumeNode = MKBADDR_(cur->dl);
		id->id_InUse = (u->locks || u->files) ? DOSTRUE : DOSFALSE;
	}
	id->id_NumBlocks = (LONG)total; id->id_NumBlocksUsed = (LONG)used; id->id_BytesPerBlock = (LONG)bsize;
}

static void packet(struct unit *u, struct DosPacket *dp)
{
	struct mlock *l, *nl;
	struct node *n, *dir, *dir2;
	struct mfh *f;
	struct ent e;
	char name[256], name2[256], leaf[108], leaf2[108];
	s32 res1 = DOSFALSE;
	int err = 0;

	switch (dp->dp_Type) {
	case ACTION_LOCATE_OBJECT:
		if (!(n = lock_node(u, (u32)dp->dp_Arg1, 0, &err))) break;
		bstr_get((u32)dp->dp_Arg2, name, sizeof name);
		if ((err = vfs_lookup(&u->cur->v, n, name, &n))) break;
		if (!(err = lock_new(u, u->cur, n, dp->dp_Arg3 == EXCLUSIVE_LOCK ? EXCLUSIVE_LOCK : SHARED_LOCK, &nl))) res1 = (s32)MKBADDR_(nl);
		node_put(n);
		break;
	case ACTION_FREE_LOCK:
		l = BADDR_(dp->dp_Arg1);
		if (l && l->magic != LOCK_MAGIC) { err = E_BADLOCK; break; }
		if (l) lock_free(u, l);
		res1 = DOSTRUE;
		break;
	case ACTION_COPY_DIR:
		if (!(n = lock_node(u, (u32)dp->dp_Arg1, &l, &err))) break;
		if (!(err = lock_new(u, l ? l->mv : u->cur, n, SHARED_LOCK, &nl))) res1 = (s32)MKBADDR_(nl);
		break;
	case ACTION_PARENT:
		if (!(n = lock_node(u, (u32)dp->dp_Arg1, &l, &err))) break;
		if (!n->parent) break;                              /* the root has no parent: 0 without an error */
		if (!(err = lock_new(u, l ? l->mv : u->cur, n->parent, SHARED_LOCK, &nl))) res1 = (s32)MKBADDR_(nl);
		break;
	case ACTION_SAME_LOCK: {
		struct mlock *a = BADDR_(dp->dp_Arg1), *b = BADDR_(dp->dp_Arg2);
		if (!a || !b || a->magic != LOCK_MAGIC || b->magic != LOCK_MAGIC) { err = E_BADLOCK; break; }
		res1 = a->n == b->n ? DOSTRUE : DOSFALSE;
		break;
	}
	case ACTION_EXAMINE_OBJECT:
		if (!(n = lock_node(u, (u32)dp->dp_Arg1, &l, &err))) break;
		if ((err = vfs_stat(n, &e))) break;
		fill_fib(BADDR_(dp->dp_Arg2), &e, !n->parent);
		((struct FileInfoBlock *)BADDR_(dp->dp_Arg2))->fib_DiskKey = 0;
		if (l) { vfs_freelist(l->snap); l->snap = l->cur = 0; l->curidx = 0; }
		res1 = DOSTRUE;
		break;
	case ACTION_EXAMINE_NEXT: {
		struct FileInfoBlock *fib = BADDR_(dp->dp_Arg2);
		struct ent *se;
		if (!(n = lock_node(u, (u32)dp->dp_Arg1, &l, &err))) break;
		if (!l) { err = E_BADLOCK; break; }
		if (!l->snap && (err = snapshot(l))) break;
		if (!(se = snap_at(l, (u32)fib->fib_DiskKey))) {
			vfs_freelist(l->snap); l->snap = l->cur = 0; l->curidx = 0;
			err = E_NOMORE;
			break;
		}
		fill_fib(fib, se, 0);
		fib->fib_DiskKey++;
		res1 = DOSTRUE;
		break;
	}
	case ACTION_EXAMINE_ALL:
		if (!(n = lock_node(u, (u32)dp->dp_Arg1, &l, &err))) break;
		if (!l) { err = E_BADLOCK; break; }
		res1 = exall(l, (u8 *)dp->dp_Arg2, (u32)dp->dp_Arg3, dp->dp_Arg4, (struct ExAllControl *)dp->dp_Arg5, &err);
		break;
	case ACTION_EXAMINE_ALL_END:
		if ((l = BADDR_(dp->dp_Arg1)) && l->magic == LOCK_MAGIC) { vfs_freelist(l->snap); l->snap = l->cur = 0; l->curidx = 0; }
		res1 = DOSTRUE;
		break;
	case ACTION_EXAMINE_FH:
		if (!(f = fh_arg(dp->dp_Arg1, &err))) break;
		if ((err = vfs_stat(f->n, &e)) || (err = vfs_size(f->of, &e.size))) break;
		fill_fib(BADDR_(dp->dp_Arg2), &e, 0);
		res1 = DOSTRUE;
		break;
	case ACTION_FINDINPUT: case ACTION_FINDOUTPUT: case ACTION_FINDUPDATE:
		if (!(err = open_file(u, dp, dp->dp_Type))) res1 = DOSTRUE;
		break;
	case ACTION_FH_FROM_LOCK:
		l = BADDR_(dp->dp_Arg2);
		if (!l || l->magic != LOCK_MAGIC) { err = E_BADLOCK; break; }
		if (l->n->gone) { err = E_NOTMOUNTED; break; }
		{
			/* the lock becomes the file handle: its own count is set aside while the handle is made */
			s32 access = l->fl.fl_Access;
			n = l->n;
			if (access == EXCLUSIVE_LOCK) n->excl--; else n->shared--;
			err = fh_new(u, l->mv, n, access, 0, &f);
			if (access == EXCLUSIVE_LOCK) n->excl++; else n->shared++;
			if (!err) { lock_free(u, l); ((struct FileHandle *)BADDR_(dp->dp_Arg1))->fh_Arg1 = (LONG)f; res1 = DOSTRUE; }
		}
		break;
	case ACTION_READ:
		res1 = -1;
		if (!(f = fh_arg(dp->dp_Arg1, &err))) break;
		res1 = vfs_read(f->of, (void *)dp->dp_Arg2, (u32)dp->dp_Arg3, &err);
		break;
	case ACTION_WRITE:
		res1 = -1;
		if (!(f = fh_arg(dp->dp_Arg1, &err))) break;
		res1 = vfs_write(f->of, (void *)dp->dp_Arg2, (u32)dp->dp_Arg3, &err);
		if (res1 >= 0 && res1 < dp->dp_Arg3 && !err) err = E_FULL;
		if (res1 == 0 && err) res1 = -1;
		break;
	case ACTION_SEEK: {
		u32 size;
		s32 pos;
		res1 = -1;
		if (!(f = fh_arg(dp->dp_Arg1, &err))) break;
		if ((err = vfs_size(f->of, &size))) break;
		pos = dp->dp_Arg3 == OFFSET_BEGINNING ? dp->dp_Arg2 : dp->dp_Arg3 == OFFSET_END ? (s32)size + dp->dp_Arg2 : (s32)f->of->pos + dp->dp_Arg2;
		if (pos < 0 || (u32)pos > size) { err = E_SEEK; break; }
		res1 = (s32)f->of->pos;
		f->of->pos = (u32)pos;
		break;
	}
	case ACTION_SET_FILE_SIZE: {
		u32 size;
		s32 nsize;
		struct mfh *o;
		res1 = -1;
		if (!(f = fh_arg(dp->dp_Arg1, &err))) break;
		if ((err = vfs_size(f->of, &size))) break;
		nsize = dp->dp_Arg3 == OFFSET_BEGINNING ? dp->dp_Arg2 : dp->dp_Arg3 == OFFSET_END ? (s32)size + dp->dp_Arg2 : (s32)f->of->pos + dp->dp_Arg2;
		if (nsize < 0) { err = E_SEEK; break; }
		if ((err = vfs_setsize(f->of, (u32)nsize))) break;
		for (o = u->files; o; o = o->next) if (o->n == f->n && o->of && o->of->pos > (u32)nsize) o->of->pos = (u32)nsize;
		res1 = nsize;
		break;
	}
	case ACTION_END:
		f = (struct mfh *)dp->dp_Arg1;
		if (!f || f->magic != FH_MAGIC) { err = E_BADLOCK; break; }
		fh_free(u, f);
		res1 = DOSTRUE;
		break;
	case ACTION_PARENT_FH: case ACTION_COPY_DIR_FH:
		f = (struct mfh *)dp->dp_Arg1;
		if (!f || f->magic != FH_MAGIC) { err = E_BADLOCK; break; }
		if (f->n->gone) { err = E_NOTMOUNTED; break; }
		n = dp->dp_Type == ACTION_PARENT_FH ? f->n->parent : f->n;
		if (!n) break;
		if (!(err = lock_new(u, f->mv, n, SHARED_LOCK, &nl))) res1 = (s32)MKBADDR_(nl);
		break;
	case ACTION_CHANGE_MODE: {
		s32 *access, want = dp->dp_Arg3 == EXCLUSIVE_LOCK ? EXCLUSIVE_LOCK : SHARED_LOCK;
		if (dp->dp_Arg1 == CHANGE_FH) {
			f = (struct mfh *)((struct FileHandle *)BADDR_(dp->dp_Arg2))->fh_Arg1;
			if (!f || f->magic != FH_MAGIC) { err = E_BADLOCK; break; }
			access = &f->access; n = f->n;
		} else {
			l = BADDR_(dp->dp_Arg2);
			if (!l || l->magic != LOCK_MAGIC) { err = E_BADLOCK; break; }
			access = (s32 *)&l->fl.fl_Access; n = l->n;
		}
		if (*access != want) {
			if (want == EXCLUSIVE_LOCK) { if (n->shared > 1 || n->excl) { err = E_INUSE; break; } n->shared--; n->excl++; }
			else { n->excl--; n->shared++; }
			*access = want;
		}
		res1 = DOSTRUE;
		break;
	}
	case ACTION_DELETE_OBJECT:
		if (!(n = lock_node(u, (u32)dp->dp_Arg1, 0, &err))) break;
		bstr_get((u32)dp->dp_Arg2, name, sizeof name);
		if ((err = vfs_parent(&u->cur->v, n, name, &dir, leaf))) break;
		if (!(err = vfs_delete(dir, leaf))) { notify_change(u, dir, leaf); res1 = DOSTRUE; }
		node_put(dir);
		break;
	case ACTION_RENAME_OBJECT:
		if (!(n = lock_node(u, (u32)dp->dp_Arg1, 0, &err))) break;
		bstr_get((u32)dp->dp_Arg2, name, sizeof name);
		if ((err = vfs_parent(&u->cur->v, n, name, &dir, leaf))) break;
		if (!(n = lock_node(u, (u32)dp->dp_Arg3, 0, &err))) { node_put(dir); break; }
		bstr_get((u32)dp->dp_Arg4, name2, sizeof name2);
		if ((err = vfs_parent(&u->cur->v, n, name2, &dir2, leaf2))) { node_put(dir); break; }
		if (!(err = vfs_rename(dir, leaf, dir2, leaf2))) { notify_change(u, dir, leaf); notify_change(u, dir2, leaf2); res1 = DOSTRUE; }
		node_put(dir); node_put(dir2);
		break;
	case ACTION_CREATE_DIR:
		if (!(n = lock_node(u, (u32)dp->dp_Arg1, 0, &err))) break;
		bstr_get((u32)dp->dp_Arg2, name, sizeof name);
		if ((err = vfs_parent(&u->cur->v, n, name, &dir, leaf))) break;
		if (!(err = vfs_mkdir(dir, leaf, &n))) {
			if (!(err = lock_new(u, u->cur, n, EXCLUSIVE_LOCK, &nl))) res1 = (s32)MKBADDR_(nl);
			node_put(n);
			notify_change(u, dir, leaf);
		}
		node_put(dir);
		break;
	case ACTION_SET_PROTECT: case ACTION_SET_COMMENT: case ACTION_SET_DATE:
		if (!(n = lock_node(u, (u32)dp->dp_Arg2, 0, &err))) break;
		bstr_get((u32)dp->dp_Arg3, name, sizeof name);
		if ((err = vfs_parent(&u->cur->v, n, name, &dir, leaf))) break;
		if (dp->dp_Type == ACTION_SET_PROTECT) err = vfs_setprot(dir, leaf, (u32)dp->dp_Arg4);
		else if (dp->dp_Type == ACTION_SET_COMMENT) { bstr_get((u32)dp->dp_Arg4, name2, sizeof name2); err = vfs_setcomment(dir, leaf, name2); }
		else {
			struct DateStamp *d = (struct DateStamp *)dp->dp_Arg4;
			err = vfs_setdate(dir, leaf, (u32)d->ds_Days * 86400 + (u32)d->ds_Minute * 60 + (u32)d->ds_Tick / 50);
		}
		if (!err) { notify_change(u, dir, leaf); res1 = DOSTRUE; }
		node_put(dir);
		break;
	case ACTION_DISK_INFO:
		info(u, BADDR_(dp->dp_Arg1));
		res1 = DOSTRUE;
		break;
	case ACTION_INFO:
		if (!(n = lock_node(u, (u32)dp->dp_Arg1, 0, &err))) break;
		info(u, BADDR_(dp->dp_Arg2));
		res1 = DOSTRUE;
		break;
	case ACTION_CURRENT_VOLUME:
		f = (struct mfh *)dp->dp_Arg1;
		res1 = (s32)MKBADDR_(f && f->magic == FH_MAGIC ? f->mv->dl : u->cur ? u->cur->dl : 0);
		err = (int)u->unit;
		break;
	case ACTION_IS_FILESYSTEM:
		res1 = DOSTRUE;
		break;
	case ACTION_FLUSH:
		if (u->cur && (err = vol_flush(&u->cur->v))) break;
		res1 = DOSTRUE;
		break;
	case ACTION_INHIBIT:
		if (dp->dp_Arg1) { unmount(u); u->inhibited = 1; }
		else if (u->inhibited) { u->inhibited = 0; mount(u); }
		res1 = DOSTRUE;
		break;
	case ACTION_RENAME_DISK:
		if (!u->cur) { err = E_NODISK; break; }
		bstr_get((u32)dp->dp_Arg1, name, 32);
		if ((err = vfs_relabel(&u->cur->v, name))) break;
		if (u->cur->dl) {
			/* the entry's name is a BSTR of its own: the new one replaces it while no task can read it */
			u8 *nb = AllocVec((u32)strlen(u->cur->v.name) + 2, MEMF_PUBLIC), *ob = BADDR_(u->cur->dl->dl_Name);
			if (nb) {
				bstr_set(nb, u->cur->v.name, 30, 32);
				Forbid();
				u->cur->dl->dl_Name = (BSTR)MKBADDR_(nb);
				Permit();
				FreeVec(ob);
			}
		}
		disk_event(u, IECLASS_DISKINSERTED);
		res1 = DOSTRUE;
		break;
	case ACTION_ADD_NOTIFY: {
		struct NotifyRequest *nr = (struct NotifyRequest *)dp->dp_Arg1;
		struct notify *nf = calloc(1, sizeof *nf);
		if (!nf) { err = E_NOMEM; break; }
		nf->nr = nr;
		nr->nr_MsgCount = 0;
		nr->nr_Handler = u->port;
		nf->next = u->notifies; u->notifies = nf;
		if (nr->nr_Flags & NRF_NOTIFY_INITIAL) notify_send(u, nf);
		res1 = DOSTRUE;
		break;
	}
	case ACTION_REMOVE_NOTIFY: {
		struct notify **pp, *nf;
		for (pp = &u->notifies; (nf = *pp); pp = &nf->next) if (nf->nr == (struct NotifyRequest *)dp->dp_Arg1) { *pp = nf->next; free(nf); break; }
		res1 = DOSTRUE;
		break;
	}
	case ACTION_MORE_CACHE: case ACTION_FREE_DISK_FSSM_:
		res1 = DOSTRUE;
		break;
	case ACTION_GET_DISK_FSSM_:
		res1 = (s32)u->startup;
		break;
	case ACTION_DIE:
		if (u->locks || u->files || u->notifies) { err = E_INUSE; break; }
		u->dying = 1;
		res1 = DOSTRUE;
		break;
	default:
		err = E_UNKNOWN;
		break;
	}
	dp->dp_Res1 = res1;
	dp->dp_Res2 = err;
	if (u->cur && u->cur->v.dirty) timer_start(u, 1, 0);
	if (u->vols && !u->pending) doslist_sync(u);
}

static void reply(struct MsgPort *port, struct DosPacket *dp)
{
	struct MsgPort *to = dp->dp_Port;
	struct Message *m = dp->dp_Link;
	dp->dp_Port = port;
	m->mn_Node.ln_Name = (char *)dp;
	m->mn_Node.ln_Succ = m->mn_Node.ln_Pred = 0;
	PutMsg(to, m);
}

static void *open_dev(const char *name, u32 un, u32 flags, struct MsgPort *p, u32 size)
{
	struct IORequest *r = CreateIORequest(p, size);
	if (r && OpenDevice(name, un, r, flags)) { DeleteIORequest(r); r = 0; }
	return r;
}

static void close_dev(void *r)
{
	if (r) { CloseDevice(r); DeleteIORequest(r); }
}

/* Ends a unit whose volume has left (unmount): the change interrupt removed (TD_REMCHANGEINT with the
 * request given to TD_ADDCHANGEINT, trackdisk.device autodoc), the timer stopped, the devices closed,
 * notification messages that came back freed, the volumes freed. A volume whose entry the DOS list still
 * holds (the list was busy) keeps it, without a handler port. */
static void unit_close(struct unit *u)
{
	struct Message *msg;
	struct mvol *mv, *nx;
	if (u->chgio) {
		u->chgio->io_Command = TD_REMCHANGEINT; u->chgio->io_Flags = 0;
		u->chgio->io_Length = sizeof u->chgint; u->chgio->io_Data = &u->chgint;
		(void)DoIO(u->chgio);
		close_dev(u->chgio);
	}
	if (u->sig >= 0) FreeSignal(u->sig);
	if (u->timer_on) { AbortIO(u->tio); WaitIO(u->tio); }
	close_dev(u->tio); close_dev(u->inio); close_dev(u->io);
	if (u->nport) { while ((msg = GetMsg(u->nport))) FreeVec(msg); DeleteMsgPort(u->nport); }
	if (u->tport) DeleteMsgPort(u->tport);
	if (u->ioport) DeleteMsgPort(u->ioport);
	for (mv = u->vols; mv; mv = nx) {
		nx = mv->next;
		if (mv->dl && !mv->listed) FreeDosEntry(mv->dl);
		free(mv);
	}
	FreeVec(u);
}

/* The unit of a startup packet (dp_Arg2: its FileSysStartupMsg, dp_Arg3: its DeviceNode), packets to come
 * at port; the packet is replied to. 0: the unit was not opened (the packet failed). */
static struct unit *unit_open(struct DosPacket *dp, struct MsgPort *port, struct Process *me)
{
	struct FileSysStartupMsg *fssm = BADDR_(dp->dp_Arg2);
	struct unit *u = 0;
	char devname[64], control[128];
	control[0] = 0;
	/* the unit is not taken from the pool: a pool's first allocation takes a whole 64 KB puddle, which a unit
	 * without a medium otherwise never needs (test ramfree, 2026-12-11: 5 x 64 KB with the six mounts) */
	if (g_dos && g_pool && (u32)dp->dp_Arg2 > 0x40 && (u = AllocVec(sizeof *u, MEMF_PUBLIC | MEMF_CLEAR))) {
		struct DosEnvec *de = BADDR_(fssm->fssm_Environ);
		u->port = port; u->sig = -1; u->disktype = ID_NO_DISK_PRESENT;
		u->devnode = BADDR_(dp->dp_Arg3); u->startup = fssm;
		bstr_get((u32)fssm->fssm_Device, devname, sizeof devname);
		u->unit = fssm->fssm_Unit;
		if (de && de->de_TableSize >= DE_CONTROL && de->de_Control) bstr_get((u32)de->de_Control, control, sizeof control);
		u->opts = parse_opts(control, &u->part);
		u->ioport = CreateMsgPort(); u->tport = CreateMsgPort(); u->nport = CreateMsgPort();
		if (u->ioport && u->tport && u->nport) {
			u->io = open_dev(devname, u->unit, fssm->fssm_Flags, u->ioport, sizeof(struct IOStdReq));
			u->tio = open_dev("timer.device", UNIT_VBLANK, 0, u->tport, sizeof(struct timerequest));
			u->inio = open_dev("input.device", 0, 0, u->ioport, sizeof(struct IOStdReq));
		}
	}
	if (!u || !u->io || !u->tio) {
		dp->dp_Res1 = DOSFALSE; dp->dp_Res2 = E_NOTMOUNTED;
		reply(port, dp);
		if (u) unit_close(u);
		return 0;
	}
	u->devnode->dn_Task = port;
	dp->dp_Res1 = DOSTRUE; dp->dp_Res2 = 0;
	reply(port, dp);

	/* a removable unit reports medium changes through a software interrupt that signals this task */
	{
		struct DriveGeometry g;
		memset(&g, 0, sizeof g);
		u->removable = !dev_cmd(u, TD_GETGEOMETRY, 0, 0, sizeof g, &g) ? (g.dg_Flags & DGF_REMOVABLE) != 0 : 1;
	}
	u->sig = AllocSignal(-1);
	if (u->removable && u->sig >= 0 && (u->chgio = open_dev(devname, u->unit, fssm->fssm_Flags, u->ioport, sizeof(struct IOStdReq)))) {
		u->chgsig = 1u << u->sig;
		u->chgdata[0] = u->chgsig; u->chgdata[1] = (u32)me;
		u->chgint.is_Node.ln_Type = NT_INTERRUPT;
		u->chgint.is_Node.ln_Name = "disk change";
		u->chgint.is_Data = u->chgdata;
		u->chgint.is_Code = (void (*)())chg_stub;
		u->chgio->io_Command = TD_ADDCHANGEINT; u->chgio->io_Flags = 0;
		u->chgio->io_Length = sizeof u->chgint; u->chgio->io_Data = &u->chgint;
		SendIO(u->chgio);
	}
	return u;
}

static void handler_main(void)
{
	struct Process *me = FindTask(0);
	struct MsgPort *port = &me->pr_MsgPort;
	struct Message *msg;
	struct DosPacket *dp;
	struct unit *u;

	WaitPort(port);
	msg = GetMsg(port);
	dp = (struct DosPacket *)msg->mn_Node.ln_Name;
	g_dos = OpenLibrary("dos.library", 37);
	g_pool = CreatePool(MEMF_PUBLIC, 65536, 16384);
	if ((u = unit_open(dp, port, me))) {
		read_gmtoff();
		mount(u);
		while (!u->dying) {
			u32 got = Wait((1u << port->mp_SigBit) | (1u << u->tport->mp_SigBit) | (1u << u->nport->mp_SigBit) | u->chgsig);
			if (got & u->chgsig) media_change(u);
			if (got & (1u << u->tport->mp_SigBit)) {
				if (GetMsg(u->tport)) {
					u->timer_on = 0;
					if (u->pending) doslist_sync(u);
					if (u->cur && u->cur->v.dirty && vol_flush(&u->cur->v)) sys_log("volume not flushed");
				}
			}
			while ((msg = GetMsg(u->nport))) {
				struct NotifyMessage *m = (struct NotifyMessage *)msg;
				struct NotifyRequest *nr = m->nm_NReq;
				struct notify *nf;
				FreeVec(m);
				for (nf = u->notifies; nf; nf = nf->next) if (nf->nr == nr) {
					if (nr->nr_MsgCount) nr->nr_MsgCount--;
					if (nr->nr_Flags & NRF_MAGIC) { nr->nr_Flags &= ~NRF_MAGIC; notify_send(u, nf); }
					break;
				}
			}
			while (!u->dying && (msg = GetMsg(port))) {
				dp = (struct DosPacket *)msg->mn_Node.ln_Name;
				packet(u, dp);
				reply(port, dp);
			}
		}
		unmount(u);
		u->devnode->dn_Task = 0;
		unit_close(u);
	}
	if (g_pool) DeletePool(g_pool);
	if (g_dos) CloseLibrary(g_dos);
}

void handler_entry(void)
{
	/* libhfs keeps B*-tree nodes and block runs on the stack (8 KB in b_readlb alone): the handler runs
	 * on 64 KB of its own, whatever StackSize the mount entry gives. The StackSwapStruct stays on the
	 * process's own stack, which is not touched until the swap back (exec.library StackSwap autodoc). */
	struct StackSwapStruct sss;
	u8 *stack;
	g_sys = *(void **)4;
	if (!(stack = AllocVec(65536, MEMF_PUBLIC))) return;
	sss.stk_Lower = stack;
	sss.stk_Upper = (ULONG)(stack + 65536);
	sss.stk_Pointer = stack + 65536 - 16;
	run_on_stack(handler_main, &sss);
	FreeVec(stack);
}
