/* Filesystem handler for the shared folder of a BlueSCSI's SD card: the AmigaDOS side. One process serves one mount
 * entry with the packets of dos/dosextens.h on the card side (card.c); the skeleton is macfs/handler.c's.
 *
 * Mount entry: Handler = this file, GlobVec = -1, Activate = 1. The BlueSCSI is looked for on SCSI IDs 0 to 6 when the
 * handler starts. Without one that has the Toolbox on, the startup packet fails, and the process takes its own
 * code out of memory: nothing stays but the device's entry in the DOS list.
 *
 * The volume has the folder's name ("shared"). The firmware has no command for deleting, renaming, protection bits,
 * comments, dates and the card's free space: deleting ends with ERROR_DELETE_PROTECTED, renaming and setting the others
 * with ERROR_ACTION_NOT_KNOWN (which C:Copy passes over, 3.1 source copy.c 1123-1136), except for the value they have
 * here anyway: no protection bit set, an empty comment. Every date reads 0 (1 January 1978). Info shows 1 GB free and
 * nothing used, whatever the card holds.
 *
 * A file whose content could not be put on the card when it is closed: Close() fails, and since C:Copy does not look at
 * that (copy.c 1038), a requester says so, with Retry as long as the content is in memory. */
#include <exec/types.h>
#include <exec/memory.h>
#include <exec/io.h>
#include <exec/ports.h>
#include <exec/tasks.h>
#include <devices/timer.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/filehandler.h>
#include <dos/exall.h>
#include <dos/notify.h>
#include <intuition/intuition.h>
#include <stdlib.h>
#include <string.h>
#include "tbfs.h"
#include "../macfs/amiga.h"

#define BADDR_(x)   ((void *)((u32)(x) << 2))
#define MKBADDR_(x) ((u32)(x) >> 2)
#define LOCK_MAGIC 0x5442534C      /* 'TBSL' */
#define FH_MAGIC   0x54425346      /* 'TBSF' */
#define ERROR_BAD_NUMBER_ 115
#define ED_OWNER_ 7
#define FREE_BLOCKS 2097152        /* what Info shows: 1 GB in blocks of 512 bytes */

void *g_sys, *g_dos, *g_pool;
static const char version[] __attribute__((used)) = "$VER: ToolboxFileSystem 1.0 (19.12.2026)";

struct tlock {
	struct FileLock fl;
	u32 magic;
	struct tlock *next;
	struct tnode *n;
	struct tent *snap;             /* the listing ExNext and ExAll go through, and its length */
	int nsnap;
};

struct tfh {
	u32 magic;
	struct tfh *next;
	struct tnode *n;
	s32 access;
	u32 pos;
};

struct notify { struct notify *next; struct NotifyRequest *nr; };

static struct MsgPort *port, *ioport, *tport, *nport;
static struct timerequest *tio;
static struct IOStdReq *inio;
static struct DeviceNode *devnode;
static struct DeviceList *vol;
static struct DateStamp born;      /* the volume's date: when the handler started */
static struct tnode *root;
static struct tlock *locks;
static struct tfh *files;
static struct notify *notifies;
static u8 listed, timer_on, dying;
static char volname[T_PATH];

/* A library call with d1-d4 and a0-a3 from r (dos.library Fault, intuition.library EasyRequestArgs) */
u32 call9(void *base, s32 lvo, const u32 *r);
__asm__("\t.text\n"
	"\t.globl\tcall9\n"
	"call9:\tmovem.l\t%d2-%d7/%a2-%a6, -(%sp)\n"
	"\tmove.l\t48(%sp), %a6\n"
	"\tmove.l\t52(%sp), %d7\n"
	"\tmove.l\t56(%sp), %a5\n"
	"\tlea\t0(%a6, %d7.l), %a4\n"
	"\tmovem.l\t(%a5), %d1-%d4/%a0-%a3\n"
	"\tjsr\t(%a4)\n"
	"\tmovem.l\t(%sp)+, %d2-%d7/%a2-%a6\n"
	"\trts\n");

/* ---- console text of development builds (cart/vecs.c: RTGINFO[8] = puts, 0 in a release build) ---- */
void sys_log(const char *s)
{
#ifndef RELEASE
	void (*put)(const char *) = (void (*)(const char *))((volatile u32 *)0x00F7F100)[8];
	if (put) { put("[sd] "); put(s); put("\n"); }
#else
	(void)s;
#endif
}

u32 ticks(void)
{
	struct DateStamp d;
	DateStamp(&d);
	return (u32)d.ds_Minute * 3000 + (u32)d.ds_Tick;
}

u32 sys_time(void) { return 0; }   /* libc.c time() */

static void timer_start(u32 micros)
{
	if (timer_on) return;
	tio->tr_node.io_Command = TR_ADDREQUEST;
	tio->tr_time.tv_secs = 0; tio->tr_time.tv_micro = micros;
	SendIO(tio);
	timer_on = 1;
}

/* ---- DOS list ---- */

/* IECLASS_DISKINSERTED or IECLASS_DISKREMOVED to input.device: Workbench reads the DOS list again */
static void disk_event(int cls)
{
	struct InputEvent ev;
	if (!inio) return;
	memset(&ev, 0, sizeof ev);
	ev.ie_Class = (UBYTE)cls;
	ev.ie_Qualifier = IEQUALIFIER_MULTIBROADCAST;
	inio->io_Command = IND_WRITEEVENT; inio->io_Flags = 0;
	inio->io_Length = sizeof ev; inio->io_Data = &ev;
	(void)DoIO(inio);
}

/* The volume's entry added, or removed; a busy list is tried again by the timer (the list's owner may be waiting for
 * this handler). Returns 0 when it was busy. */
static int vol_list(int add)
{
	if (listed == add) return 1;
	if (AttemptLockDosList(LDF_VOLUMES | LDF_WRITE) < 2) { timer_start(100000); return 0; }      /* V39 returns 1 for a busy list */
	if (add) AddDosEntry(vol); else RemDosEntry(vol);
	UnLockDosList(LDF_VOLUMES | LDF_WRITE);
	listed = (u8)add;
	disk_event(add ? IECLASS_DISKINSERTED : IECLASS_DISKREMOVED);
	return 1;
}

static void bstr_set(u8 *b, const char *s, int room)
{
	int n = (int)strlen(s);
	if (n > room - 2) n = room - 2;
	b[0] = (u8)n;
	memcpy(b + 1, s, (u32)n);
	b[n + 1] = 0;
}

static void bstr_get(u32 bptr, char *out, int max)
{
	u8 *b = BADDR_(bptr);
	int n = b ? b[0] : 0;
	if (n > max - 1) n = max - 1;
	if (b) memcpy(out, b + 1, (u32)n);
	out[n] = 0;
}

/* ---- paths ---- */

/* Path of AmigaDOS: "/" between names, an empty name is the parent. dos.library keeps the name before a ":" and gives the lock that it
 * stands for: the drawer of an assign (SYS:C with SYS: on a drawer), none for the volume. A path that begins with ":" is from the root. leaf != 0: stops
 * at the drawer of the last name and returns that name there. */
static int walk(struct tnode *from, const char *path, struct tnode **out, char *leaf)
{
	const char *p = strchr(path, ':');
	struct tnode *cur, *nx;
	struct tent e;
	int err;
	if (p == path) from = root;
	if (p) path = p + 1;
	cur = node_hold(from);
	while (*path) {
		char comp[108];
		int n = 0;
		if (*path == '/') {
			if (!cur->parent) { node_drop(cur); return E_NOTFOUND; }
			nx = node_hold(cur->parent); node_drop(cur); cur = nx;
			path++;
			continue;
		}
		while (*path && *path != '/') { if (n >= 107) { node_drop(cur); return E_BADNAME; } comp[n++] = *path++; }
		comp[n] = 0;
		if (*path == '/') path++;
		if (leaf && !*path) {
			if (!cur->isdir) { node_drop(cur); return E_WRONGTYPE; }
			strcpy(leaf, comp); *out = cur;
			return 0;
		}
		if ((err = dir_find(cur, comp, &e))) {
			node_drop(cur);
			/* a missing drawer in the middle is "object not found" as on FFS and RAM:. dos.library tries the next drawer
			 * of an assign (LIBS:gadgets/... in Libs, then Classes) after that error alone */
			return err;
		}
		nx = node_make(cur, &e);
		node_drop(cur);
		if (!(cur = nx)) return E_NOMEM;
	}
	if (leaf) {                                        /* the path names the object itself: its own drawer and name */
		if (!cur->parent) { node_drop(cur); return E_INUSE; }
		strcpy(leaf, cur->name);
		nx = node_hold(cur->parent); node_drop(cur); cur = nx;
	}
	*out = cur;
	return 0;
}

/* ---- locks ---- */

static int use(struct tnode *n, s32 access)
{
	if (access == EXCLUSIVE_LOCK ? (n->shared || n->excl) : n->excl) return E_INUSE;
	if (access == EXCLUSIVE_LOCK) n->excl++; else n->shared++;
	return 0;
}

static void unuse(struct tnode *n, s32 access) { if (access == EXCLUSIVE_LOCK) n->excl--; else n->shared--; }

static int lock_new(struct tnode *n, s32 access, struct tlock **out)
{
	struct tlock *l;
	int err = use(n, access);
	if (err) return err;
	if (!(l = calloc(1, sizeof *l))) { unuse(n, access); return E_NOMEM; }
	l->magic = LOCK_MAGIC;
	l->fl.fl_Key = (LONG)n;
	l->fl.fl_Access = access;
	l->fl.fl_Task = port;
	l->fl.fl_Volume = MKBADDR_(vol);
	l->n = node_hold(n);
	l->next = locks; locks = l;
	*out = l;
	return 0;
}

static void lock_free(struct tlock *l)
{
	struct tlock **pp;
	for (pp = &locks; *pp; pp = &(*pp)->next) if (*pp == l) { *pp = l->next; break; }
	unuse(l->n, l->fl.fl_Access);
	free(l->snap);
	node_drop(l->n);
	l->magic = 0;
	free(l);
}

/* The object of a packet's lock, the shared folder for a zero lock; 0 with *err set for no lock of this handler */
static struct tnode *lock_node(u32 bptr, struct tlock **lp, int *err)
{
	struct tlock *l = BADDR_(bptr);
	if (lp) *lp = l;
	if (!l) return root;
	if (l->magic != LOCK_MAGIC) { *err = E_BADLOCK; return 0; }
	return l->n;
}

/* ---- notification (dos/notify.h) ---- */

static void notify_send(struct notify *nf)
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

/* Whether the path behind the colon of a request names n */
static int names(const char *full, struct tnode *n)
{
	const char *p = strchr(full, ':'), *e;
	char part[T_NAME + 4];
	int k;
	p = p ? p + 1 : full;
	for (e = p + strlen(p); n->parent; n = n->parent) {
		if (e > p && e[-1] == '/') e--;
		for (k = 0; e - k > p && e[-k - 1] != '/'; k++) ;
		if (!k || k >= (int)sizeof part) return 0;
		memcpy(part, e - k, (u32)k); part[k] = 0;
		if (!ci_eq(part, n->name)) return 0;
		e -= k;
	}
	return e == p;
}

/* A change of an object: requests on it and on its drawer are served */
static void notify_node(struct tnode *n)
{
	struct notify *nf;
	for (nf = notifies; nf; nf = nf->next)
		if (names((const char *)nf->nr->nr_FullName, n) || (n->parent && names((const char *)nf->nr->nr_FullName, n->parent))) notify_send(nf);
}

/* A notification message back from its receiver: a request that waits for it (NRF_WAIT_REPLY) is served */
static void notify_back(struct NotifyMessage *m)
{
	struct NotifyRequest *nr = m->nm_NReq;
	struct notify *nf;
	FreeVec(m);
	for (nf = notifies; nf; nf = nf->next) if (nf->nr == nr) {
		if (nr->nr_MsgCount) nr->nr_MsgCount--;
		if (nr->nr_Flags & NRF_MAGIC) { nr->nr_Flags &= ~NRF_MAGIC; notify_send(nf); }
		return;
	}
}

/* ---- examine ---- */

/* The size of an object: a file that is open has its own, the listing one that may be behind */
static u32 size_now(struct tnode *dir, const struct tent *e)
{
	struct tfh *f;
	if (!e->isdir) for (f = files; f; f = f->next) if (f->n->parent == dir && ci_eq(f->n->name, e->name)) return f->n->size;
	return e->size;
}

static void fill_fib(struct FileInfoBlock *fib, const char *name, int isdir, int isroot, u32 size)
{
	fib->fib_DirEntryType = fib->fib_EntryType = isroot ? ST_ROOT : isdir ? ST_USERDIR : ST_FILE;
	bstr_set((u8 *)fib->fib_FileName, name, 108);
	bstr_set((u8 *)fib->fib_Comment, "", 80);
	fib->fib_Protection = 0;
	fib->fib_Size = (LONG)size;
	fib->fib_NumBlocks = (LONG)((size + 511) >> 9);
	memset(&fib->fib_Date, 0, sizeof fib->fib_Date);
	if (isroot) fib->fib_Date = born;
	fib->fib_OwnerUID = fib->fib_OwnerGID = 0;
}

static void fib_node(struct FileInfoBlock *fib, struct tnode *n)
{
	fill_fib(fib, n->parent ? n->name : volname, n->isdir, !n->parent, n->isdir ? 0 : n->size);
}

static int snapshot(struct tlock *l)
{
	int err, i;
	free(l->snap);
	l->snap = 0; l->nsnap = 0;
	if (!l->n->isdir) return E_WRONGTYPE;
	if ((err = dir_list(l->n, 0))) return err;
	if (!(l->snap = malloc(((u32)l->n->nents + 1) * sizeof *l->snap))) return E_NOMEM;
	memcpy(l->snap, l->n->ents, (u32)l->n->nents * sizeof *l->snap);
	l->nsnap = l->n->nents;
	for (i = 0; i < l->nsnap; i++) l->snap[i].size = size_now(l->n, &l->snap[i]);
	return 0;
}

static void snap_free(struct tlock *l) { free(l->snap); l->snap = 0; l->nsnap = 0; }

static s32 exall(struct tlock *l, u8 *buf, u32 size, s32 type, struct ExAllControl *eac, int *err)
{
	static const u8 fixed[] = { 0, 8, 12, 16, 20, 32, 36, 40 };      /* bytes of ExAllData up to each ED_ type */
	struct ExAllData *last = 0;
	u32 idx = eac->eac_LastKey;
	eac->eac_Entries = 0;
	if (type < ED_NAME || type > ED_OWNER_) { *err = ERROR_BAD_NUMBER_; return DOSFALSE; }
	if (!idx && (*err = snapshot(l))) return DOSFALSE;
	if (idx && !l->snap) { *err = E_NOMORE; return DOSFALSE; }
	for (; idx < (u32)l->nsnap; idx++) {
		struct tent *e = &l->snap[idx];
		u32 nl = (u32)strlen(e->name) + 1, need = (fixed[type] + nl + (type >= ED_COMMENT) + 3) & ~3u;
		struct ExAllData *ed = (struct ExAllData *)buf;
		u8 *s = buf + fixed[type];
		if (eac->eac_MatchString && !MatchPatternNoCase(eac->eac_MatchString, e->name)) continue;
		if (need > size) break;
		memset(buf, 0, need);
		ed->ed_Name = s; memcpy(s, e->name, nl);
		if (type >= ED_TYPE) ed->ed_Type = e->isdir ? ST_USERDIR : ST_FILE;
		if (type >= ED_SIZE) ed->ed_Size = e->size;
		if (type >= ED_COMMENT) ed->ed_Comment = s + nl;
		/* the entry in a1, the type's address in a2 (dos.library ExAll autodoc) */
		if (eac->eac_MatchFunc && !hook_call(eac->eac_MatchFunc, &type, ed)) continue;
		if (last) last->ed_Next = ed;
		last = ed;
		eac->eac_Entries++;
		buf += need; size -= need;
	}
	eac->eac_LastKey = idx;
	if (idx < (u32)l->nsnap) return DOSTRUE;
	snap_free(l);
	*err = E_NOMORE;
	return DOSFALSE;
}

/* ---- files ---- */

static int fh_new(struct tnode *n, s32 access, struct tfh **out)
{
	struct tfh *f;
	int err;
	if (n->isdir) return E_WRONGTYPE;
	if (n->huge) return E_TOOLARGE;
	if ((err = use(n, access))) return err;
	if (!(f = calloc(1, sizeof *f))) { unuse(n, access); return E_NOMEM; }
	f->magic = FH_MAGIC; f->n = node_hold(n); f->access = access;
	n->opens++;
	f->next = files; files = f;
	*out = f;
	return 0;
}

/* The requester for a file that is not on the card whole; returns 1 for Retry */
static int ask(struct tnode *n, int err, int retry)
{
	struct EasyStruct es;
	char why[80];
	u32 args[3], r[8];
	void *lib = OpenLibrary("intuition.library", 37);
	int res;
	if (!lib) return 0;
	why[0] = 0;
	memset(r, 0, sizeof r);
	r[0] = (u32)err; r[2] = (u32)why; r[3] = sizeof why;
	call9(g_dos, -468, r);                                         /* Fault */
	args[0] = (u32)n->name; args[1] = (u32)volname; args[2] = (u32)why;
	memset(&es, 0, sizeof es);
	es.es_StructSize = sizeof es;
	es.es_Title = "BlueSCSI Shared Folder";
	es.es_TextFormat = "Not saved completely: file \"%s\" on volume %s\n(%s)";
	es.es_GadgetFormat = retry ? "Retry|Cancel" : "Cancel";
	memset(r, 0, sizeof r);
	r[5] = (u32)&es; r[7] = (u32)args;
	res = (int)call9(lib, -588, r);                                /* EasyRequestArgs */
	CloseLibrary(lib);
	return retry && res == 1;
}

static int fh_free(struct tfh *f)
{
	struct tnode *n = f->n;
	struct tfh **pp;
	int err = 0, changed = 0;
	for (pp = &files; *pp; pp = &(*pp)->next) if (*pp == f) { *pp = f->next; break; }
	unuse(n, f->access);
	if (!--n->opens) {
		while ((err = file_end(n)) && !n->told && ask(n, err, n->state == F_HELD)) ;
		if (err) sys_log("file not saved");
		changed = n->changed;
		file_forget(n);
		n->state = F_CARD; n->dirty = n->changed = n->told = 0;
		if (err) { free(n->parent->ents); n->parent->ents = 0; }
	}
	if (changed) notify_node(n);
	node_drop(n);
	f->magic = 0;
	free(f);
	return err;
}

/* ACTION_FINDINPUT, ACTION_FINDOUTPUT and ACTION_FINDUPDATE */
static int open_file(struct DosPacket *dp, s32 mode)
{
	struct FileHandle *fh = BADDR_(dp->dp_Arg1);
	struct tnode *from, *n = 0, *dir;
	struct tfh *f;
	char name[256], leaf[108];
	int err = 0, made = 0;
	if (!(from = lock_node((u32)dp->dp_Arg2, 0, &err))) return err;
	bstr_get((u32)dp->dp_Arg3, name, sizeof name);
	if (mode != ACTION_FINDOUTPUT) err = walk(from, name, &n, 0);
	if (mode == ACTION_FINDOUTPUT || (mode == ACTION_FINDUPDATE && err == E_NOTFOUND)) {
		if ((err = walk(from, name, &dir, leaf))) return err;
		err = file_new(dir, leaf, &n);
		made = !err;
		node_drop(dir);
	}
	if (err) return err;
	err = fh_new(n, mode == ACTION_FINDOUTPUT ? EXCLUSIVE_LOCK : SHARED_LOCK, &f);
	if (err && made) { (void)file_end(n); file_forget(n); n->state = F_CARD; }      /* no memory for the handle: an empty file stays */
	node_drop(n);
	if (err) return err;
	fh->fh_Arg1 = (LONG)f;
	return 0;
}

static struct tfh *fh_arg(s32 arg, int *err)
{
	struct tfh *f = (struct tfh *)arg;
	if (!f || f->magic != FH_MAGIC) { *err = E_BADLOCK; return 0; }
	return f;
}

/* The position a packet names by an offset and a mode; -1: before the start */
static s32 place(struct tfh *f, s32 off, s32 mode)
{
	s32 p = mode == OFFSET_BEGINNING ? off : mode == OFFSET_END ? (s32)f->n->size + off : (s32)f->pos + off;
	return p < 0 ? -1 : p;
}

/* ---- packets ---- */

static void info(struct InfoData *id)
{
	memset(id, 0, sizeof *id);
	id->id_UnitNumber = card_id();
	id->id_DiskState = ID_VALIDATED;
	id->id_NumBlocks = FREE_BLOCKS;
	id->id_BytesPerBlock = 512;
	id->id_DiskType = ID_DOS_DISK;
	id->id_VolumeNode = MKBADDR_(vol);
	id->id_InUse = locks || files ? DOSTRUE : DOSFALSE;
}

/* An object's path looked up for a change the firmware has no command for: err where there is no such object */
static int no_change(s32 lock, s32 bname, int code)
{
	struct tnode *n;
	char name[256];
	int err = 0;
	if (!(n = lock_node((u32)lock, 0, &err))) return err;
	bstr_get((u32)bname, name, sizeof name);
	if ((err = walk(n, name, &n, 0))) return err;
	node_drop(n);
	return code;
}

static void packet(struct DosPacket *dp)
{
	struct tlock *l, *nl;
	struct tnode *n, *dir;
	struct tfh *f;
	char name[256], leaf[108];
	s32 res1 = DOSFALSE, pos;
	int err = 0;

	switch (dp->dp_Type) {
	case ACTION_LOCATE_OBJECT:
		if (!(n = lock_node((u32)dp->dp_Arg1, 0, &err))) break;
		bstr_get((u32)dp->dp_Arg2, name, sizeof name);
		if ((err = walk(n, name, &n, 0))) break;
		/* a drawer that cannot be listed gives no lock: List and Copy would take it for an empty one */
		if (!(n->isdir && (err = dir_usable(n))) && !(err = lock_new(n, dp->dp_Arg3 == EXCLUSIVE_LOCK ? EXCLUSIVE_LOCK : SHARED_LOCK, &nl))) res1 = (s32)MKBADDR_(nl);
		node_drop(n);
		break;
	case ACTION_FREE_LOCK:
		l = BADDR_(dp->dp_Arg1);
		if (l && l->magic != LOCK_MAGIC) { err = E_BADLOCK; break; }
		if (l) lock_free(l);
		res1 = DOSTRUE;
		break;
	case ACTION_COPY_DIR:
		if (!(n = lock_node((u32)dp->dp_Arg1, 0, &err))) break;
		if (!(err = lock_new(n, SHARED_LOCK, &nl))) res1 = (s32)MKBADDR_(nl);
		break;
	case ACTION_PARENT:
		if (!(n = lock_node((u32)dp->dp_Arg1, 0, &err))) break;
		if (!n->parent) break;                              /* the root has no parent: 0 without an error */
		if (!(err = lock_new(n->parent, SHARED_LOCK, &nl))) res1 = (s32)MKBADDR_(nl);
		break;
	case ACTION_SAME_LOCK: {
		struct tnode *a = lock_node((u32)dp->dp_Arg1, 0, &err), *b = lock_node((u32)dp->dp_Arg2, 0, &err);
		if (a && b) res1 = a == b ? DOSTRUE : DOSFALSE;
		break;
	}
	case ACTION_EXAMINE_OBJECT:
		if (!(n = lock_node((u32)dp->dp_Arg1, &l, &err))) break;
		fib_node(BADDR_(dp->dp_Arg2), n);
		((struct FileInfoBlock *)BADDR_(dp->dp_Arg2))->fib_DiskKey = 0;
		if (l) snap_free(l);
		res1 = DOSTRUE;
		break;
	case ACTION_EXAMINE_NEXT: {
		struct FileInfoBlock *fib = BADDR_(dp->dp_Arg2);
		struct tent *e;
		if (!(n = lock_node((u32)dp->dp_Arg1, &l, &err))) break;
		if (!l) { err = E_BADLOCK; break; }
		if (!l->snap && (err = snapshot(l))) break;
		if ((u32)fib->fib_DiskKey >= (u32)l->nsnap) { snap_free(l); err = E_NOMORE; break; }
		e = &l->snap[fib->fib_DiskKey];
		fill_fib(fib, e->name, e->isdir, 0, e->size);
		fib->fib_DiskKey++;
		res1 = DOSTRUE;
		break;
	}
	case ACTION_EXAMINE_ALL:
		if (!(n = lock_node((u32)dp->dp_Arg1, &l, &err))) break;
		if (!l) { err = E_BADLOCK; break; }
		res1 = exall(l, (u8 *)dp->dp_Arg2, (u32)dp->dp_Arg3, dp->dp_Arg4, (struct ExAllControl *)dp->dp_Arg5, &err);
		break;
	case ACTION_EXAMINE_ALL_END:
		if ((l = BADDR_(dp->dp_Arg1)) && l->magic == LOCK_MAGIC) snap_free(l);
		res1 = DOSTRUE;
		break;
	case ACTION_EXAMINE_FH:
		if (!(f = fh_arg(dp->dp_Arg1, &err))) break;
		fib_node(BADDR_(dp->dp_Arg2), f->n);
		res1 = DOSTRUE;
		break;
	case ACTION_FINDINPUT: case ACTION_FINDOUTPUT: case ACTION_FINDUPDATE:
		if (!(err = open_file(dp, dp->dp_Type))) res1 = DOSTRUE;
		break;
	case ACTION_FH_FROM_LOCK:
		l = BADDR_(dp->dp_Arg2);
		if (!l || l->magic != LOCK_MAGIC) { err = E_BADLOCK; break; }
		/* the lock becomes the file handle: its own count is set aside while the handle is made */
		n = l->n;
		unuse(n, l->fl.fl_Access);
		err = fh_new(n, l->fl.fl_Access, &f);
		(void)(l->fl.fl_Access == EXCLUSIVE_LOCK ? n->excl++ : n->shared++);
		if (!err) { lock_free(l); ((struct FileHandle *)BADDR_(dp->dp_Arg1))->fh_Arg1 = (LONG)f; res1 = DOSTRUE; }
		break;
	case ACTION_READ:
		res1 = -1;
		if (!(f = fh_arg(dp->dp_Arg1, &err))) break;
		if ((res1 = file_read(f->n, f->pos, (u8 *)dp->dp_Arg2, (u32)dp->dp_Arg3, &err)) > 0) f->pos += (u32)res1;
		break;
	case ACTION_WRITE:
		res1 = -1;
		if (!(f = fh_arg(dp->dp_Arg1, &err))) break;
		if ((res1 = file_write(f->n, f->pos, (const u8 *)dp->dp_Arg2, (u32)dp->dp_Arg3, &err)) > 0) f->pos += (u32)res1;
		if (err && f->n->state == F_FAILED) f->n->told = 1;
		break;
	case ACTION_SEEK:
		res1 = -1;
		if (!(f = fh_arg(dp->dp_Arg1, &err))) break;
		pos = place(f, dp->dp_Arg2, dp->dp_Arg3);
		if (pos < 0 || (u32)pos > f->n->size) { err = E_SEEK; break; }
		res1 = (s32)f->pos;
		f->pos = (u32)pos;
		break;
	case ACTION_SET_FILE_SIZE: {
		struct tfh *o;
		res1 = -1;
		if (!(f = fh_arg(dp->dp_Arg1, &err))) break;
		if ((pos = place(f, dp->dp_Arg2, dp->dp_Arg3)) < 0) { err = E_SEEK; break; }
		if ((err = file_setsize(f->n, (u32)pos))) break;
		for (o = files; o; o = o->next) if (o->n == f->n && o->pos > (u32)pos) o->pos = (u32)pos;
		res1 = pos;
		break;
	}
	case ACTION_END:
		if (!(f = fh_arg(dp->dp_Arg1, &err))) break;
		if (!(err = fh_free(f))) res1 = DOSTRUE;
		break;
	case ACTION_PARENT_FH: case ACTION_COPY_DIR_FH:
		if (!(f = fh_arg(dp->dp_Arg1, &err))) break;
		if (!(err = lock_new(dp->dp_Type == ACTION_PARENT_FH ? f->n->parent : f->n, SHARED_LOCK, &nl))) res1 = (s32)MKBADDR_(nl);
		break;
	case ACTION_CHANGE_MODE: {
		s32 *access, want = dp->dp_Arg3 == EXCLUSIVE_LOCK ? EXCLUSIVE_LOCK : SHARED_LOCK;
		if (dp->dp_Arg1 == CHANGE_FH) {
			if (!(f = fh_arg(((struct FileHandle *)BADDR_(dp->dp_Arg2))->fh_Arg1, &err))) break;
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
	case ACTION_CREATE_DIR:
		if (!(n = lock_node((u32)dp->dp_Arg1, 0, &err))) break;
		bstr_get((u32)dp->dp_Arg2, name, sizeof name);
		if ((err = walk(n, name, &dir, leaf))) break;
		if (!(err = dir_make(dir, leaf, &n))) {
			if (!(err = lock_new(n, EXCLUSIVE_LOCK, &nl))) res1 = (s32)MKBADDR_(nl);
			notify_node(n);
			node_drop(n);
		}
		node_drop(dir);
		break;
	case ACTION_DELETE_OBJECT:
		err = no_change(dp->dp_Arg1, dp->dp_Arg2, E_DELPROT);
		break;
	case ACTION_RENAME_OBJECT:
		err = no_change(dp->dp_Arg1, dp->dp_Arg2, E_UNKNOWN);
		break;
	case ACTION_SET_DATE:
		err = no_change(dp->dp_Arg2, dp->dp_Arg3, E_UNKNOWN);
		break;
	case ACTION_SET_PROTECT:
		if (!(err = no_change(dp->dp_Arg2, dp->dp_Arg3, dp->dp_Arg4 ? E_UNKNOWN : 0))) res1 = DOSTRUE;
		break;
	case ACTION_SET_COMMENT:
		bstr_get((u32)dp->dp_Arg4, leaf, sizeof leaf);
		if (!(err = no_change(dp->dp_Arg2, dp->dp_Arg3, leaf[0] ? E_UNKNOWN : 0))) res1 = DOSTRUE;
		break;
	case ACTION_DISK_INFO:
		info(BADDR_(dp->dp_Arg1));
		res1 = DOSTRUE;
		break;
	case ACTION_INFO:
		if (!lock_node((u32)dp->dp_Arg1, 0, &err)) break;
		info(BADDR_(dp->dp_Arg2));
		res1 = DOSTRUE;
		break;
	case ACTION_CURRENT_VOLUME:
		res1 = (s32)MKBADDR_(vol);
		err = card_id();
		break;
	case ACTION_FLUSH:                                      /* the files kept in memory go to the card as they are now */
		for (f = files; f; f = f->next) if ((pos = file_flush(f->n))) err = pos;
		if (!err) res1 = DOSTRUE;
		break;
	case ACTION_IS_FILESYSTEM: case ACTION_INHIBIT: case ACTION_MORE_CACHE:
		res1 = DOSTRUE;
		break;
	case ACTION_ADD_NOTIFY: {
		struct NotifyRequest *nr = (struct NotifyRequest *)dp->dp_Arg1;
		struct notify *nf = calloc(1, sizeof *nf);
		if (!nf) { err = E_NOMEM; break; }
		nf->nr = nr;
		nr->nr_MsgCount = 0;
		nr->nr_Handler = port;
		nf->next = notifies; notifies = nf;
		if (nr->nr_Flags & NRF_NOTIFY_INITIAL) notify_send(nf);
		res1 = DOSTRUE;
		break;
	}
	case ACTION_REMOVE_NOTIFY: {
		struct notify **pp, *nf;
		for (pp = &notifies; (nf = *pp); pp = &nf->next) if (nf->nr == (struct NotifyRequest *)dp->dp_Arg1) { *pp = nf->next; free(nf); break; }
		res1 = DOSTRUE;
		break;
	}
	case ACTION_DIE:
		if (locks || files || notifies) { err = E_INUSE; break; }
		dying = 1;
		res1 = DOSTRUE;
		break;
	default:
		err = E_UNKNOWN;
		break;
	}
	dp->dp_Res1 = res1;
	dp->dp_Res2 = err;
}

static void reply(struct MsgPort *from, struct DosPacket *dp)
{
	struct MsgPort *to = dp->dp_Port;
	struct Message *m = dp->dp_Link;
	dp->dp_Port = from;
	m->mn_Node.ln_Name = (char *)dp;
	m->mn_Node.ln_Succ = m->mn_Node.ln_Pred = 0;
	PutMsg(to, m);
}

static void *open_dev(const char *name, struct MsgPort *p, u32 size)
{
	struct IORequest *r = CreateIORequest(p, size);
	if (r && OpenDevice(name, 0, r, 0)) { DeleteIORequest(r); r = 0; }
	return r;
}

static void close_dev(void *r) { if (r) { CloseDevice(r); DeleteIORequest(r); } }

/* The volume: named by the last part of the folder's path, "BlueSCSI" for the whole card; 0: no memory */
static int volume(void)
{
	struct tent e;
	const char *s = card_folder(), *p = s + strlen(s);
	int n;
	while (p > s && p[-1] == '/') p--;
	for (n = 0; p - n > s && p[-n - 1] != '/'; n++) ;
	if (n > 30) n = 30;
	memcpy(volname, p - n, (u32)n);
	volname[n] = 0;
	if (!n) strcpy(volname, "BlueSCSI");
	memset(&e, 0, sizeof e);
	e.isdir = 1;
	DateStamp(&born);
	if (!(root = node_make(0, &e)) || !(vol = MakeDosEntry(volname, DLT_VOLUME))) return 0;
	vol->dl_Task = port;
	vol->dl_VolumeDate = born;
	vol->dl_DiskType = ID_DOS_DISK;
	return 1;
}

static void serve(void)
{
	struct Message *msg;
	struct DosPacket *dp;
	u32 sigs = (1u << port->mp_SigBit) | (1u << tport->mp_SigBit) | (1u << nport->mp_SigBit);
	for (;;) {
		while ((msg = GetMsg(port))) {
			dp = (struct DosPacket *)msg->mn_Node.ln_Name;
			if (dying) { dp->dp_Res1 = DOSFALSE; dp->dp_Res2 = E_NOTMOUNTED; }
			else packet(dp);
			reply(port, dp);
		}
		while (GetMsg(tport)) timer_on = 0;
		while ((msg = GetMsg(nport))) notify_back((struct NotifyMessage *)msg);
		if (vol_list(!dying) && dying && !timer_on) {
			/* the next use of the device starts the handler again; a packet that arrived meanwhile is failed first */
			Forbid();
			if (port->mp_MsgList.lh_TailPred == (struct Node *)&port->mp_MsgList) { devnode->dn_Task = 0; return; }
			Permit();
			continue;
		}
		Wait(sigs);
	}
}

/* The process dos.library starts for the mount entry, at the first byte of the code (macfs/start.S). It ends in Forbid,
 * which lasts until it has left the code. */
void handler_entry(void)
{
	struct Process *me;
	struct Message *msg;
	struct DosPacket *dp;
	int found = 0, ok = 0;
	BPTR seg;
	g_sys = *(void **)4;
	me = FindTask(0);
	WaitPort(&me->pr_MsgPort);
	msg = GetMsg(&me->pr_MsgPort);
	dp = (struct DosPacket *)msg->mn_Node.ln_Name;
	devnode = BADDR_(dp->dp_Arg3);
	g_dos = OpenLibrary("dos.library", 37);
	g_pool = CreatePool(MEMF_PUBLIC, 16384, 8192);
	ioport = CreateMsgPort(); port = CreateMsgPort(); tport = CreateMsgPort(); nport = CreateMsgPort();
	if (g_dos && g_pool && ioport && port && tport && nport) {
		tio = open_dev("timer.device", tport, sizeof(struct timerequest));     /* unit 0: UNIT_MICROHZ */
		inio = open_dev("input.device", ioport, sizeof(struct IOStdReq));
		if (tio) found = card_find(ioport);
		ok = found && volume();
	}
	if (ok) {
		sys_log(card_folder());
		devnode->dn_Task = port;
		dp->dp_Arg4 = (s32)port;
		dp->dp_Res1 = DOSTRUE; dp->dp_Res2 = 0;
		reply(&me->pr_MsgPort, dp);
		serve();
	} else Forbid();
	/* in Forbid from here to the end of the process */
	if (found) card_leave();
	if (vol) FreeDosEntry(vol);
	close_dev(tio); close_dev(inio);
	if (nport) { while ((msg = GetMsg(nport))) FreeVec(msg); DeleteMsgPort(nport); }
	if (tport) DeleteMsgPort(tport);
	if (port) DeleteMsgPort(port);
	if (ioport) DeleteMsgPort(ioport);
	if (g_pool) DeletePool(g_pool);
	if (!ok) {
		dp->dp_Res1 = DOSFALSE; dp->dp_Res2 = found ? E_NOMEM : E_NOTMOUNTED;
		reply(&me->pr_MsgPort, dp);
	}
	/* dos.library loads the code again for the next start (3.1 source blib.c 894-913); in Forbid nothing takes the
	 * memory before the process has left it */
	seg = devnode->dn_SegList;
	devnode->dn_SegList = 0;
	if (g_dos) { CloseLibrary(g_dos); UnLoadSeg(seg); }
}
