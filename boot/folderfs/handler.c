/* Folder filesystem: a drawer of a mounted volume as a volume of its own. A handler process per mount
 * entry; every packet of dos/dosextens.h a client sends for the folder volume goes on to the filesystem
 * that holds the drawer, with the locks translated and the names kept inside the drawer. The filesystem
 * underneath does the work, so protection bits, dates, comments and links are its own.
 *
 * Mount entry: FileSystem = this file, GlobVec = -1, Control = "<path>" or "<path>|<volume name>": the
 * drawer's DOS path (DH0:Storage/WB31; a device name, so the partition is mounted when the path is first
 * used). The volume's name is the drawer's name unless one is given. Device and Unit are not used. The
 * drives module makes the same device node before DOS for a system folder (drives/drives.c).
 *
 * Ports: clients send to a port of the handler's own (dn_Task, fl_Task), so the process's port stays free
 * for the handler's own dos.library calls (Lock and Examine of the drawer, StartNotify). Packets to the
 * filesystem underneath are sent from the handler's own packet and answered at a third port.
 *
 * Locks: a client's lock is a FileLock of this handler (fl_Task, fl_Volume) that holds the lock of the
 * filesystem underneath; the zero lock and the volume's root are the drawer. ACTION_PARENT of the root
 * is zero, and its FileInfoBlock is a root's (ST_ROOT, the volume's name). A name is passed on as it is
 * unless it steps to a parent ("/" at its start, "//"): then it is walked step by step, and a step
 * above the root ends with ERROR_OBJECT_NOT_FOUND. A device, volume or assign name before ":" is dropped:
 * dos.library has chosen the lock for it.
 * Files: the client's FileHandle gets a record with a FileHandle of this handler, which the filesystem
 * underneath fills. ACTION_INHIBIT is answered without effect, ACTION_FORMAT, ACTION_SERIALIZE_DISK,
 * ACTION_WRITE_PROTECT and ACTION_DIE are refused: they would act on the whole volume underneath.
 * Notification: a request of a client is kept, and a request of this handler for the same object goes
 * to the filesystem underneath (StartNotify with the path below the drawer); its messages are passed on
 * as the client asked (signal or message).
 *
 * Structures: NDK 3.1 (dos/dosextens.h, dos/filehandler.h, dos/notify.h). */
#include <exec/types.h>
#include <exec/memory.h>
#include <exec/ports.h>
#include <exec/tasks.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/filehandler.h>
#include <dos/notify.h>

typedef unsigned char u8; typedef unsigned short u16; typedef unsigned int u32; typedef int s32;
struct regs { u32 d0, d1, d2, d3, d4, a0, a1, a2, a3; };
u32 lcall(void *base, s32 lvo, struct regs *r);
static void *g_sys, *g_dos;
static u32 X(void *b, s32 lvo, u32 d0, u32 d1, u32 d2, u32 a0, u32 a1)
{
	struct regs r;
	r.d0 = d0; r.d1 = d1; r.d2 = d2; r.d3 = 0; r.d4 = 0; r.a0 = a0; r.a1 = a1; r.a2 = 0; r.a3 = 0;
	return lcall(b, lvo, &r);
}
/* exec.library, dos.library (v40 fd files) */
#define Forbid()                 X(g_sys, -132, 0, 0, 0, 0, 0)
#define Permit()                 X(g_sys, -138, 0, 0, 0, 0, 0)
#define FindTask(n)              ((void *)X(g_sys, -294, 0, 0, 0, 0, (u32)(n)))
#define Wait(m)                  X(g_sys, -318, (m), 0, 0, 0, 0)
#define Signal(t, m)             X(g_sys, -324, (m), 0, 0, 0, (u32)(t))
#define PutMsg(p, m)             X(g_sys, -366, 0, 0, 0, (u32)(p), (u32)(m))
#define GetMsg(p)                ((void *)X(g_sys, -372, 0, 0, 0, (u32)(p), 0))
#define WaitPort(p)              X(g_sys, -384, 0, 0, 0, (u32)(p), 0)
#define OpenLibrary(n, v)        ((void *)X(g_sys, -552, (v), 0, 0, 0, (u32)(n)))
#define CreateMsgPort()          ((void *)X(g_sys, -666, 0, 0, 0, 0, 0))
#define AllocVec(n, f)           ((void *)X(g_sys, -684, (n), (f), 0, 0, 0))
#define FreeVec(p)               X(g_sys, -690, 0, 0, 0, 0, (u32)(p))
#define Lock(n, m)               X(g_dos, -84, 0, (u32)(n), (u32)(m), 0, 0)
#define Examine(l, f)            X(g_dos, -102, 0, (u32)(l), (u32)(f), 0, 0)
#define DateStamp(d)             X(g_dos, -192, 0, (u32)(d), 0, 0, 0)
#define AllocDosObject(t, g)     ((void *)X(g_dos, -228, 0, (t), (u32)(g), 0, 0))
#define FreeDosObject(t, p)      X(g_dos, -234, 0, (t), (u32)(p), 0, 0)
#define UnLockDosList(f)         X(g_dos, -660, 0, (f), 0, 0, 0)
#define AttemptLockDosList(f)    X(g_dos, -666, 0, (f), 0, 0, 0)
#define AddDosEntry(e)           X(g_dos, -678, 0, (u32)(e), 0, 0, 0)
#define MakeDosEntry(n, t)       ((void *)X(g_dos, -696, 0, (u32)(n), (u32)(t), 0, 0))
#define StartNotify(n)           X(g_dos, -888, 0, (u32)(n), 0, 0, 0)
#define EndNotify(n)             X(g_dos, -894, 0, (u32)(n), 0, 0, 0)

#define BP(x)      ((void *)((u32)(x) << 2))
#define MKBP(x)    ((u32)(x) >> 2)
#define LOCK_MAGIC 0x46444C4B       /* 'FDLK' */
#define FILE_MAGIC 0x46444648       /* 'FDFH' */
#define PATH_MAX_  256

static const char version[] __attribute__((used)) = "$VER: FolderFileSystem 1.0 (4.12.2026)";

struct flock {                       /* a client's lock */
	struct FileLock fl;
	u32 magic;
	struct flock *next, **prev;
	u32 under;                       /* BPTR: the lock of the filesystem underneath */
	u8  root, pad[3];                /* 0 not known yet, 1 the drawer itself, 2 below it */
};
struct ffile {                       /* a client's open file: fh_Arg1 of its FileHandle */
	u32 magic;
	struct FileHandle *ufh;          /* the FileHandle the filesystem underneath filled */
};
struct fnote {                       /* a client's notification request and this handler's own */
	struct fnote *next;
	struct NotifyRequest *nr;
	struct NotifyRequest own;
	char   path[PATH_MAX_ + 4];
};

static struct MsgPort   *cport, *rport, *nport;      /* clients, replies of the filesystem underneath, notification */
static struct MsgPort   *up;                         /* the filesystem underneath */
static u32               base;                       /* BPTR: its lock on the drawer */
static struct DeviceList *vol;
static u8                listed;
static struct flock     *locks;
static struct fnote     *notes;
static char              path[PATH_MAX_], volname[32];
static struct StandardPacket spk __attribute__((aligned(4)));
static u8                nbuf[2][260] __attribute__((aligned(4)));   /* names passed on (BSTR) */
static u8                fibbuf[sizeof(struct FileInfoBlock)] __attribute__((aligned(4)));
static s32               res2;

/* ---- console text of development builds (cart/vecs.c: RTGINFO[8] = puts, 0 in a release build) ---- */
#ifndef RELEASE
#define RTGINFO ((volatile u32 *)0x00F7F100)
static void say(const char *a, const char *b)
{
	void (*p)(const char *) = (void (*)(const char *))RTGINFO[8];
	if (p) { p("[folder] "); p(a); p(b); p("\n"); }
}
#else
#define say(a, b) ((void)0)
#endif

static u32 slen(const char *s) { u32 n = 0; while (s[n]) n++; return n; }

/* one packet to the filesystem underneath: Res1, and Res2 in res2 */
static s32 pkt(s32 type, s32 a1, s32 a2, s32 a3, s32 a4, s32 a5)
{
	struct DosPacket *dp = &spk.sp_Pkt;
	spk.sp_Msg.mn_Node.ln_Name = (char *)dp;
	spk.sp_Msg.mn_Node.ln_Succ = spk.sp_Msg.mn_Node.ln_Pred = 0;
	spk.sp_Msg.mn_ReplyPort = rport;
	dp->dp_Link = &spk.sp_Msg;
	dp->dp_Port = rport;
	dp->dp_Type = type;
	dp->dp_Res1 = 0; dp->dp_Res2 = 0;
	dp->dp_Arg1 = a1; dp->dp_Arg2 = a2; dp->dp_Arg3 = a3; dp->dp_Arg4 = a4; dp->dp_Arg5 = a5;
	PutMsg(up, &spk.sp_Msg);
	do WaitPort(rport); while (!GetMsg(rport));
	res2 = dp->dp_Res2;
	return dp->dp_Res1;
}

/* ---- the drawer and the volume ---- */
static void list_volume(void)
{
	if (listed || !vol || AttemptLockDosList(LDF_VOLUMES | LDF_WRITE) < 2) return;    /* V39 returns 1 for a busy list */
	AddDosEntry(vol);
	UnLockDosList(LDF_VOLUMES | LDF_WRITE);
	listed = 1;
}

/* The device the path starts with, while DOS starts from this volume: dos.library gives the device
 * nodes of the boot list their default filesystem only after the boot volume's handler runs (dos
 * cli_init.c startup(): a node without a segment list and with a DOS\0-type environment gets
 * rn_FileHandlerSegment), and the first packets for the boot volume come before that. The same rule is
 * applied here to the one device node the drawer is on, so the Lock below can start its handler. */
static void default_fs(void)
{
	struct RootNode *rn = ((struct DosLibrary *)g_dos)->dl_Root;
	struct DosInfo *di = BP(rn->rn_Info);
	struct DosList *dl;
	u32 n = 0, i;
	while (path[n] && path[n] != ':') n++;
	if (!path[n]) return;
	Forbid();
	for (dl = BP(di->di_DevInfo); dl; dl = BP(dl->dol_Next)) {
		const u8 *b = BP(dl->dol_Name);
		if (dl->dol_Type != DLT_DEVICE || !b || b[0] != n) continue;
		for (i = 0; i < n && ((b[1 + i] ^ (u8)path[i]) & ~0x20) == 0; i++) ;
		if (i < n) continue;
		if (!dl->dol_Task && !dl->dol_misc.dol_handler.dol_SegList && (u32)dl->dol_misc.dol_handler.dol_Startup > 64) {
			struct FileSysStartupMsg *fssm = BP(dl->dol_misc.dol_handler.dol_Startup);
			struct DosEnvec *de = BP(fssm->fssm_Environ);
			if (de && (de->de_TableSize < DE_DOSTYPE || ((de->de_DosType & 0xFFFFFF00) == ID_DOS_DISK && (de->de_DosType & 0xFF) <= 127)))
				dl->dol_misc.dol_handler.dol_SegList = rn->rn_FileHandlerSegment;
		}
		break;
	}
	Permit();
}

/* the lock on the drawer and the volume's DOS list entry, at the first packet that needs them: the
 * partition underneath is mounted by this Lock. 1 = there */
static int attach(void)
{
	struct FileInfoBlock *fib = (struct FileInfoBlock *)fibbuf;
	if (!base) {
		default_fs();
		if (!(base = Lock(path, SHARED_LOCK))) { say(path, ": not locked"); return 0; }
		up = ((struct FileLock *)BP(base))->fl_Task;
		if (!volname[0] && Examine(base, fib)) {
			u32 i;
			for (i = 0; i < 30 && fib->fib_FileName[i]; i++) volname[i] = fib->fib_FileName[i];
			volname[i] = 0;
		}
		if (!volname[0]) { volname[0] = 'F'; volname[1] = 'D'; volname[2] = 0; }
		if ((vol = MakeDosEntry(volname, DLT_VOLUME))) {
			vol->dl_Task = cport;
			DateStamp(&vol->dl_VolumeDate);
			vol->dl_DiskType = ID_DOS_DISK;
		}
		say(path, vol ? ": volume made" : ": no volume entry");
	}
	list_volume();
	return vol != 0;
}

/* ---- locks ---- */
static s32 same(u32 a, u32 b)        /* two locks of the filesystem underneath on one object */
{
	if (a == b) return 1;
	if (pkt(ACTION_SAME_LOCK, (s32)a, (s32)b, 0, 0, 0)) return 1;
	if (res2 == ERROR_ACTION_NOT_KNOWN) return ((struct FileLock *)BP(a))->fl_Key == ((struct FileLock *)BP(b))->fl_Key;
	return 0;
}

static struct flock *mine(s32 bptr)  /* a client's lock, or 0 */
{
	struct flock *l = BP(bptr);
	return bptr && l->magic == LOCK_MAGIC ? l : 0;
}

/* the lock underneath of a client's lock (zero: the drawer); 0 and *err for a lock that is not this handler's */
static u32 under(s32 bptr, s32 *err)
{
	struct flock *l;
	if (!bptr) return base;
	if (!(l = mine(bptr))) { *err = ERROR_INVALID_LOCK; return 0; }
	return l->under;
}

static int is_root(s32 bptr)
{
	struct flock *l = mine(bptr);
	if (!bptr) return 1;
	if (!l) return 0;
	if (!l->root) l->root = same(l->under, base) ? 1 : 2;
	return l->root == 1;
}

/* a client's lock around the lock ul of the filesystem underneath; without memory ul is freed */
static s32 wrap(u32 ul, s32 access, s32 *err)
{
	struct flock *l = AllocVec(sizeof *l, MEMF_PUBLIC | MEMF_CLEAR);
	if (!l) { pkt(ACTION_FREE_LOCK, (s32)ul, 0, 0, 0, 0); *err = ERROR_NO_FREE_STORE; return 0; }
	l->fl.fl_Key = ((struct FileLock *)BP(ul))->fl_Key;
	l->fl.fl_Access = access;
	l->fl.fl_Task = cport;
	l->fl.fl_Volume = MKBP(vol);
	l->magic = LOCK_MAGIC;
	l->under = ul;
	l->next = locks; l->prev = &locks;
	if (locks) locks->prev = &l->next;
	locks = l;
	return (s32)MKBP(l);
}

static void unwrap(struct flock *l)
{
	*l->prev = l->next;
	if (l->next) l->next->prev = l->prev;
	l->magic = 0;
	FreeVec(l);
}

/* ---- names ---- */
static void bstr(u8 *b, const char *s, u32 n)
{
	u32 i;
	if (n > 255) n = 255;
	b[0] = (u8)n;
	for (i = 0; i < n; i++) b[1 + i] = (u8)s[i];
	b[1 + n] = 0;
}

/* The lock and name to pass on for a client's lock and name (BSTR): *ul the lock underneath, the name in
 * nbuf[k]; *tmp a lock to free afterwards (a walk made it), or 0. Returns 0 or the error. */
static s32 resolve(s32 lock, s32 name, int k, u32 *ul, u32 *tmp)
{
	const u8 *b = BP(name);
	const char *s = (const char *)b + 1;
	u32 n = name ? b[0] : 0, i, cur, owned = 0;
	s32 err = 0;
	int steps = 0;
	*tmp = 0;
	for (i = 0; i < n; i++) if (s[i] == ':') { s += i + 1; n -= i + 1; break; }    /* dos.library chose the lock for the name before ":" */
	if (!(cur = under(lock, &err))) return err;
	for (i = 0; i < n; i++) if (s[i] == '/' && (!i || s[i - 1] == '/')) steps++;
	i = 0;
	while (steps) {
		if (s[i] == '/') {                              /* an empty component: the parent */
			u32 p;
			if (same(cur, base)) { err = ERROR_OBJECT_NOT_FOUND; break; }
			if (!(p = (u32)pkt(ACTION_PARENT, (s32)cur, 0, 0, 0, 0))) { err = res2 ? res2 : ERROR_OBJECT_NOT_FOUND; break; }
			if (owned) pkt(ACTION_FREE_LOCK, (s32)owned, 0, 0, 0, 0);
			cur = owned = p;
			steps--; i++;
		} else {                                        /* a component before a later step: into it */
			u32 j = i, l;
			while (j < n && s[j] != '/') j++;
			bstr(nbuf[k], s + i, j - i);
			if (!(l = (u32)pkt(ACTION_LOCATE_OBJECT, (s32)cur, (s32)MKBP(nbuf[k]), SHARED_LOCK, 0, 0))) { err = res2; break; }
			if (owned) pkt(ACTION_FREE_LOCK, (s32)owned, 0, 0, 0, 0);
			cur = owned = l;
			i = j + 1;
		}
	}
	if (err) {
		if (owned) pkt(ACTION_FREE_LOCK, (s32)owned, 0, 0, 0, 0);
		return err;
	}
	bstr(nbuf[k], s + i, n - i);
	*ul = cur; *tmp = owned;
	return 0;
}

static void drop(u32 tmp) { if (tmp) pkt(ACTION_FREE_LOCK, (s32)tmp, 0, 0, 0, 0); }

/* ---- files ---- */
static struct ffile *file_of(s32 arg, s32 *err)
{
	struct ffile *f = (struct ffile *)arg;
	if (!f || ((u32)f & 1) || f->magic != FILE_MAGIC) { *err = ERROR_INVALID_LOCK; return 0; }
	return f;
}

static struct ffile *file_new(s32 *err)
{
	struct ffile *f = AllocVec(sizeof *f, MEMF_PUBLIC | MEMF_CLEAR);
	if (f && !(f->ufh = AllocDosObject(DOS_FILEHANDLE, 0))) { FreeVec(f); f = 0; }
	if (!f) *err = ERROR_NO_FREE_STORE;
	else f->magic = FILE_MAGIC;
	return f;
}

static void file_free(struct ffile *f)
{
	f->magic = 0;
	FreeDosObject(DOS_FILEHANDLE, f->ufh);
	FreeVec(f);
}

/* ---- notification ---- */
static void note_send(struct fnote *nf)
{
	struct NotifyRequest *nr = nf->nr;
	if (nr->nr_Flags & NRF_SEND_SIGNAL) Signal(nr->nr_stuff.nr_Signal.nr_Task, 1u << nr->nr_stuff.nr_Signal.nr_SignalNum);
	else if (nr->nr_Flags & NRF_SEND_MESSAGE) {
		struct NotifyMessage *m;
		if ((nr->nr_Flags & NRF_WAIT_REPLY) && nr->nr_MsgCount) { nr->nr_Flags |= NRF_MAGIC; return; }
		if (!(m = AllocVec(sizeof *m, MEMF_PUBLIC | MEMF_CLEAR))) return;
		m->nm_ExecMessage.mn_ReplyPort = nport;
		m->nm_ExecMessage.mn_Length = sizeof *m;
		m->nm_Class = NOTIFY_CLASS; m->nm_Code = NOTIFY_CODE; m->nm_NReq = nr;
		nr->nr_MsgCount++;
		PutMsg(nr->nr_stuff.nr_Msg.nr_Port, &m->nm_ExecMessage);
	}
}

/* messages at the notification port: this handler's own requests firing (from the filesystem underneath),
 * and the clients' replies to the messages sent to them */
static void note_port(void)
{
	struct NotifyMessage *m;
	struct fnote *nf;
	while ((m = GetMsg(nport))) {
		if (m->nm_ExecMessage.mn_Node.ln_Type == NT_REPLYMSG) {
			struct NotifyRequest *nr = m->nm_NReq;
			FreeVec(m);
			for (nf = notes; nf; nf = nf->next) if (nf->nr == nr) {
				if (nr->nr_MsgCount) nr->nr_MsgCount--;
				if (nr->nr_Flags & NRF_MAGIC) { nr->nr_Flags &= ~NRF_MAGIC; note_send(nf); }
				break;
			}
			continue;
		}
		for (nf = notes; nf; nf = nf->next) if (&nf->own == m->nm_NReq) { note_send(nf); break; }
		X(g_sys, -378, 0, 0, 0, 0, (u32)m);              /* ReplyMsg */
	}
}

/* ACTION_ADD_NOTIFY: nr_FullName is the object's path on this volume ("Name:drawer/file"); the handler's
 * own request names the same object below the drawer */
static s32 note_add(struct NotifyRequest *nr, s32 *err)
{
	struct fnote *nf = AllocVec(sizeof *nf, MEMF_PUBLIC | MEMF_CLEAR);
	const char *s = (const char *)nr->nr_FullName, *c;
	u32 n = slen(path), i;
	if (!nf) { *err = ERROR_NO_FREE_STORE; return DOSFALSE; }
	for (c = s; *c && *c != ':'; c++) ;
	if (*c == ':') s = c + 1;
	for (i = 0; i < n; i++) nf->path[i] = path[i];
	if (n && path[n - 1] != ':' && path[n - 1] != '/' && *s) nf->path[n++] = '/';
	for (i = 0; s[i] && n < PATH_MAX_ + 2; i++) nf->path[n++] = s[i];
	nf->path[n] = 0;
	nf->nr = nr;
	nf->own.nr_Name = (STRPTR)nf->path;
	nf->own.nr_Flags = NRF_SEND_MESSAGE | (nr->nr_Flags & NRF_NOTIFY_INITIAL);
	nf->own.nr_stuff.nr_Msg.nr_Port = nport;
	if (!StartNotify(&nf->own)) { *err = X(g_dos, -132, 0, 0, 0, 0, 0); FreeVec(nf); return DOSFALSE; }   /* IoErr */
	nr->nr_MsgCount = 0;
	nf->next = notes; notes = nf;
	return DOSTRUE;
}

static s32 note_remove(struct NotifyRequest *nr)
{
	struct fnote **pp, *nf;
	for (pp = &notes; (nf = *pp); pp = &nf->next) if (nf->nr == nr) {
		*pp = nf->next;
		EndNotify(&nf->own);
		FreeVec(nf);
		break;
	}
	return DOSTRUE;
}

/* ---- packets ---- */
static void patch_info(struct InfoData *id)
{
	struct flock *l;
	id->id_VolumeNode = MKBP(vol);
	id->id_InUse = DOSFALSE;
	for (l = locks; l; l = l->next) { id->id_InUse = DOSTRUE; break; }
}

static void packet(struct DosPacket *dp)
{
	s32 a1 = dp->dp_Arg1, a2 = dp->dp_Arg2, a3 = dp->dp_Arg3, a4 = dp->dp_Arg4, a5 = dp->dp_Arg5;
	s32 r = DOSFALSE, err = 0;
	u32 ul, ul2, tmp = 0, tmp2 = 0;
	struct ffile *f;
	struct flock *l;

	switch (dp->dp_Type) {
	case ACTION_IS_FILESYSTEM: r = DOSTRUE; goto done;
	case ACTION_INHIBIT: r = DOSTRUE; goto done;
	case ACTION_FORMAT: case ACTION_SERIALIZE_DISK: case ACTION_WRITE_PROTECT:
		err = ERROR_ACTION_NOT_KNOWN; goto done;
	case ACTION_DIE: err = ERROR_OBJECT_IN_USE; goto done;
	}
	if (!attach()) { err = ERROR_DEVICE_NOT_MOUNTED; goto done; }

	switch (dp->dp_Type) {
	case ACTION_LOCATE_OBJECT:
		if ((err = resolve(a1, a2, 0, &ul, &tmp))) break;
		if ((ul = (u32)pkt(ACTION_LOCATE_OBJECT, (s32)ul, (s32)MKBP(nbuf[0]), a3, 0, 0))) r = wrap(ul, a3, &err);
		else err = res2;
		break;
	case ACTION_CREATE_DIR:
		if ((err = resolve(a1, a2, 0, &ul, &tmp))) break;
		if ((ul = (u32)pkt(ACTION_CREATE_DIR, (s32)ul, (s32)MKBP(nbuf[0]), 0, 0, 0))) r = wrap(ul, EXCLUSIVE_LOCK, &err);
		else err = res2;
		break;
	case ACTION_DELETE_OBJECT:
		if ((err = resolve(a1, a2, 0, &ul, &tmp))) break;
		r = pkt(ACTION_DELETE_OBJECT, (s32)ul, (s32)MKBP(nbuf[0]), 0, 0, 0); err = res2;
		break;
	case ACTION_SET_PROTECT: case ACTION_SET_COMMENT: case ACTION_SET_DATE: case ACTION_SET_OWNER:
		if ((err = resolve(a2, a3, 0, &ul, &tmp))) break;
		r = pkt(dp->dp_Type, a1, (s32)ul, (s32)MKBP(nbuf[0]), a4, a5); err = res2;
		break;
	case ACTION_RENAME_OBJECT:
		if ((err = resolve(a1, a2, 0, &ul, &tmp)) || (err = resolve(a3, a4, 1, &ul2, &tmp2))) break;
		r = pkt(ACTION_RENAME_OBJECT, (s32)ul, (s32)MKBP(nbuf[0]), (s32)ul2, (s32)MKBP(nbuf[1]), 0); err = res2;
		break;
	case ACTION_MAKE_LINK:
		if ((err = resolve(a1, a2, 0, &ul, &tmp))) break;
		if (a4 == LINK_HARD && !(a3 = (s32)under(a3, &err))) break;
		r = pkt(ACTION_MAKE_LINK, (s32)ul, (s32)MKBP(nbuf[0]), a3, a4, 0); err = res2;
		break;
	case ACTION_READ_LINK:
		if (!(ul = under(a1, &err))) break;
		r = pkt(ACTION_READ_LINK, (s32)ul, a2, a3, a4, 0); err = res2;
		break;
	case ACTION_FINDINPUT: case ACTION_FINDOUTPUT: case ACTION_FINDUPDATE:
		if ((err = resolve(a2, a3, 0, &ul, &tmp)) || !(f = file_new(&err))) break;
		if ((r = pkt(dp->dp_Type, (s32)MKBP(f->ufh), (s32)ul, (s32)MKBP(nbuf[0]), 0, 0))) ((struct FileHandle *)BP(a1))->fh_Arg1 = (s32)f;
		else { err = res2; file_free(f); }
		break;
	case ACTION_FH_FROM_LOCK:
		if (!(l = mine(a2))) { err = ERROR_INVALID_LOCK; break; }
		if (!(f = file_new(&err))) break;
		if ((r = pkt(ACTION_FH_FROM_LOCK, (s32)MKBP(f->ufh), (s32)l->under, 0, 0, 0))) {
			((struct FileHandle *)BP(a1))->fh_Arg1 = (s32)f;
			unwrap(l);                                  /* the lock is the file's now */
		} else { err = res2; file_free(f); }
		break;
	case ACTION_END:
		if (!(f = file_of(a1, &err))) break;
		r = pkt(ACTION_END, f->ufh->fh_Arg1, 0, 0, 0, 0); err = res2;
		file_free(f);
		break;
	case ACTION_READ: case ACTION_WRITE: case ACTION_SEEK: case ACTION_SET_FILE_SIZE:
	case ACTION_LOCK_RECORD: case ACTION_FREE_RECORD: case ACTION_EXAMINE_FH:
		if (!(f = file_of(a1, &err))) break;
		r = pkt(dp->dp_Type, f->ufh->fh_Arg1, a2, a3, a4, a5); err = res2;
		break;
	case ACTION_COPY_DIR_FH: case ACTION_PARENT_FH:
		if (!(f = file_of(a1, &err))) break;
		if ((ul = (u32)pkt(dp->dp_Type, f->ufh->fh_Arg1, 0, 0, 0, 0))) r = wrap(ul, SHARED_LOCK, &err);
		else err = res2;
		break;
	case ACTION_CHANGE_MODE:
		if (a1 == CHANGE_FH) {
			if (!(f = file_of(((struct FileHandle *)BP(a2))->fh_Arg1, &err))) break;
			r = pkt(ACTION_CHANGE_MODE, a1, (s32)MKBP(f->ufh), a3, 0, 0); err = res2;
		} else {
			if (!(l = mine(a2))) { err = ERROR_INVALID_LOCK; break; }
			if ((r = pkt(ACTION_CHANGE_MODE, a1, (s32)l->under, a3, 0, 0))) l->fl.fl_Access = a3;
			err = res2;
		}
		break;
	case ACTION_FREE_LOCK:
		r = DOSTRUE;
		if (!a1) break;
		if (!(l = mine(a1))) { r = DOSFALSE; err = ERROR_INVALID_LOCK; break; }
		pkt(ACTION_FREE_LOCK, (s32)l->under, 0, 0, 0, 0);
		unwrap(l);
		break;
	case ACTION_COPY_DIR:
		if (!a1) { r = 0; break; }
		if (!(l = mine(a1))) { err = ERROR_INVALID_LOCK; break; }
		if ((ul = (u32)pkt(ACTION_COPY_DIR, (s32)l->under, 0, 0, 0, 0))) {
			if ((r = wrap(ul, l->fl.fl_Access, &err))) ((struct flock *)BP(r))->root = l->root;
		} else err = res2;
		break;
	case ACTION_PARENT:
		if (!a1 || is_root(a1)) { r = 0; err = 0; break; }
		if (!(l = mine(a1))) { err = ERROR_INVALID_LOCK; break; }
		if ((ul = (u32)pkt(ACTION_PARENT, (s32)l->under, 0, 0, 0, 0))) r = wrap(ul, SHARED_LOCK, &err);
		else err = res2;
		break;
	case ACTION_SAME_LOCK:
		if (!(ul = under(a1, &err)) || !(ul2 = under(a2, &err))) break;
		r = same(ul, ul2) ? DOSTRUE : DOSFALSE;
		break;
	case ACTION_EXAMINE_OBJECT:
		if (!(ul = under(a1, &err))) break;
		r = pkt(ACTION_EXAMINE_OBJECT, (s32)ul, a2, 0, 0, 0); err = res2;
		if (r && is_root(a1)) {                         /* the drawer as a root: its type, the volume's name */
			struct FileInfoBlock *fib = BP(a2);
			fib->fib_DirEntryType = fib->fib_EntryType = ST_ROOT;
			bstr((u8 *)fib->fib_FileName, volname, slen(volname));
		}
		break;
	case ACTION_EXAMINE_NEXT: case ACTION_EXAMINE_ALL: case ACTION_EXAMINE_ALL_END:
		if (!(ul = under(a1, &err))) break;
		r = pkt(dp->dp_Type, (s32)ul, a2, a3, a4, a5); err = res2;
		break;
	case ACTION_INFO:
		if (!(ul = under(a1, &err))) break;
		if ((r = pkt(ACTION_INFO, (s32)ul, a2, 0, 0, 0))) patch_info(BP(a2));
		err = res2;
		break;
	case ACTION_DISK_INFO:
		if ((r = pkt(ACTION_DISK_INFO, a1, 0, 0, 0, 0))) patch_info(BP(a1));
		err = res2;
		break;
	case ACTION_CURRENT_VOLUME:
		r = (s32)MKBP(vol);
		break;
	case ACTION_RENAME_DISK: {                          /* the name of the volume entry; the drawer keeps its own */
		const u8 *b = BP(a1);
		static u8 name[34] __attribute__((aligned(4)));
		u32 i, n = b[0] > 30 ? 30 : b[0];
		for (i = 0; i < n; i++) volname[i] = (char)b[1 + i];
		volname[n] = 0;
		Forbid();
		bstr(name, volname, n);
		vol->dl_Name = MKBP(name);
		Permit();
		r = DOSTRUE;
		break;
	}
	case ACTION_FLUSH: case ACTION_MORE_CACHE:
		r = pkt(dp->dp_Type, a1, a2, 0, 0, 0); err = res2;
		break;
	case ACTION_ADD_NOTIFY:
		r = note_add((struct NotifyRequest *)a1, &err);
		break;
	case ACTION_REMOVE_NOTIFY:
		r = note_remove((struct NotifyRequest *)a1);
		break;
	default:
		err = ERROR_ACTION_NOT_KNOWN;
	}
	drop(tmp); drop(tmp2);
done:
	dp->dp_Res1 = r;
	dp->dp_Res2 = err;
}

static void reply(struct DosPacket *dp, struct MsgPort *from)
{
	struct MsgPort *to = dp->dp_Port;
	struct Message *m = dp->dp_Link;
	dp->dp_Port = from;
	m->mn_Node.ln_Name = (char *)dp;
	m->mn_Node.ln_Succ = m->mn_Node.ln_Pred = 0;
	PutMsg(to, m);
}

void handler_entry(void)
{
	struct Process *me;
	struct Message *msg;
	struct DosPacket *dp;
	struct DeviceNode *dn;
	struct FileSysStartupMsg *fssm;
	struct DosEnvec *de;
	const u8 *c;
	u32 i, n;

	g_sys = *(void **)4;
	me = FindTask(0);
	WaitPort(&me->pr_MsgPort);
	msg = GetMsg(&me->pr_MsgPort);
	dp = (struct DosPacket *)msg->mn_Node.ln_Name;
	dn = BP(dp->dp_Arg3);
	fssm = BP(dp->dp_Arg2);
	g_dos = OpenLibrary("dos.library", 37);
	cport = CreateMsgPort(); rport = CreateMsgPort(); nport = CreateMsgPort();
	de = (u32)dp->dp_Arg2 > 0x40 ? BP(fssm->fssm_Environ) : 0;
	c = de && de->de_TableSize >= DE_CONTROL && de->de_Control ? BP(de->de_Control) : 0;
	if (!g_dos || !cport || !rport || !nport || !c || !c[0]) {
		dp->dp_Res1 = DOSFALSE; dp->dp_Res2 = ERROR_OBJECT_NOT_FOUND;
		reply(dp, &me->pr_MsgPort);
		return;
	}
	n = c[0]; c++;
	if (n && c[0] == '"') { c++; n--; }                 /* the Mount command keeps a quoted string's quotes */
	for (i = 0; i < n && i < PATH_MAX_ - 1 && c[i] && c[i] != '"' && c[i] != '|'; i++) path[i] = (char)c[i];
	path[i] = 0;
	if (i < n && c[i] == '|') {
		u32 k = 0;
		for (i++; i < n && k < 30 && c[i] && c[i] != '"'; i++) volname[k++] = (char)c[i];
		volname[k] = 0;
	}
	me->pr_WindowPtr = (APTR)-1;                        /* no requesters from the handler's own calls */
	dn->dn_Task = cport;
	dp->dp_Res1 = DOSTRUE; dp->dp_Res2 = 0;
	reply(dp, cport);

	for (;;) {
		Wait((1u << cport->mp_SigBit) | (1u << nport->mp_SigBit));
		note_port();
		while ((msg = GetMsg(cport))) {
			dp = (struct DosPacket *)msg->mn_Node.ln_Name;
			packet(dp);
			reply(dp, cport);
			note_port();
		}
		if (base) list_volume();
	}
}
