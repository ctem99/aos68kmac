/* Filesystem handler for Mac and CD volumes: the AmigaDOS side. One process and one copy of the code serve
 * every mount entry of DosType 0x4D414300 (the server, below); for each it serves the packets of
 * dos/dosextens.h on the volume layer (vfs.c) and keeps the volume's entry in the DOS list. What belongs
 * to the mount entry is held in its struct unit, which every function that uses it is given; what the
 * process holds for every unit is listed under "Process-wide state".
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
#include <devices/scsidisk.h>
#include <devices/timer.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/filehandler.h>
#include <dos/exall.h>
#include <dos/notify.h>
#include <dos/dostags.h>
#include <intuition/intuition.h>
#include <intuition/intuitionbase.h>
#include <libraries/locale.h>
#include <workbench/workbench.h>
#include <resources/filesysres.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "macfs.h"
#include "becalls.h"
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
	u8 present, listed;
	u8 told;                         /* since the mount the requester has said why it takes no changes (explain); a CD needs none */
	u8 pad;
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
	struct unit *next;               /* the server's units */
	struct MsgPort *port;            /* where its packets arrive and where its locks and volumes point: mport */
	struct MsgPort mport;            /* on the server's signal; returned as the DeviceNode's dn_Task */
	struct DeviceNode *devnode;
	struct FileSysStartupMsg *startup;
	struct IOStdReq *io, *chgio, *inio;
	struct IOStdReq *whole[7];       /* the drive that a partition unit lies on, for its raw commands (whole_drive) */
	struct timerequest *tio;
	struct Interrupt chgint;         /* given to the device (TD_ADDCHANGEINT): public memory */
	u32 chgdata[3];                  /* for chg_stub (start.S): signal mask, task, medium changed (set by it) */
	struct bdev bdev;                /* bdev.priv = the unit */
	struct mvol *vols, *cur;         /* every volume with a lock left; the one in the drive */
	struct mlock *locks;
	struct mfh *files;
	struct notify *notifies;
	u32 opts, unit, disktype;
	int part, inhibited, timer_on, removable, use32, dying, pending, sought;
	struct Message *held;            /* packets that wait for the drawer icon (E_WAIT), linked by mn_Node.ln_Succ, the last first */
};

/* Process-wide state, shared by every unit the process serves; the process runs one packet or event at a
 * time, so each holds for several units. Only the server sets it: a later process on the same code touches
 * no static (handler_entry).
 * - g_sys, g_dos, g_pool (amiga.h): the libraries and the memory pool, one per process.
 * - the server's ports (pub, ioport, tport, nport), its units and the code it runs (below).
 * - gmtoff: the system's offset from GMT, read from the Locale preferences when the process starts and, while they
 *   are not set, at every mount and idle flush, and once before a packet for an HFS+ volume (zone_come); loc:
 *   locale.library, open from the first success on.
 * - asked: the text of the requester that stands (explain); its process sets it back to 0.
 * - errno (libc.c) and libhfs's hfs_error: the last error, set and read within one call of one unit.
 * - libhfs's hfs_mounts and curvol: the HFS volumes of every unit. hfs_mount's same-volume search compares
 *   the medium handle (be_hfs.c os_same: the volume's own struct hdata); curvol is used only for a null
 *   volume, which be_hfs.c never passes; an absolute path stays on the volume it was given for
 *   (libhfs/volume.c v_resolve); hfs_flushall and hfs_umountall are not called.
 * - libhfs's tzdiff (data.c): 0, set at the first date conversion (no mktime: HAVE_MKTIME is not defined).
 * - the back ends in load files of their own (be, below): one copy of each for the volumes of every unit.
 *   Their statics are in the load file: the call table it was given (bemod.c), and in the HFS+ one the NetBSD
 *   library's hfs_gcb and its keys of the private files (hfsplus/libhfs.c), set by hfslib_init at every
 *   HFS+ mount (be_hfsp.c p_mount) to the same callbacks and keys.
 * vfs.c keeps no state of its own: its lookup cache is in struct vol. */
static s32 gmtoff;
static u8 gmtoff_set, gmtoff_read, gmtoff_come;
static void *loc;
static struct ask *volatile asked;

/* The server: the first process started on this code. Its public port (the name below) takes the startup
 * packets of later mount entries; each unit gets a port of its own; every port but ioport signals the one
 * bit of pub. ioport takes the replies of the synchronous device requests (DoIO) of every unit; tport the
 * replies of every unit's timer request; nport the notification messages that come back. */
static const char server_name[] = "MacFileSystem";
#define DOSTYPE_MACFS 0x4D414300
static struct MsgPort *pub, *ioport, *tport, *nport;
static struct unit *units;
static struct Message *first;    /* the server's own startup packet */
static BPTR own_seg, shared_seg; /* the seglist the server runs on; the one FileSystem.resource gives Mount */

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

/* Kickstart 3.1's icon.library refuses a name of more than 25 characters (its entry.c). The library that is in memory is asked, at each listing: a newer one
 * can come with the startup */
int sys_shorticons(void)
{
	struct Library *l;
	int old;
	Forbid();
	l = FindName(&((struct ExecBase *)g_sys)->LibList, "icon.library");
	old = l && l->lib_Version < 44;
	Permit();
	return old;
}

/* The icon file that this system gives a drawer without one. icon.library's GetDefDiskObject has it: ENV:sys/def_drawer.info, else a picture in the library
 * (3.1: icon_def.c). The file is taken as it is, with what later versions put behind the picture; the library's own is put together
 * here. A process of its own reads it (drawer_main), since ENV: and the library can lie on a volume of this one; the packets that need it are held
 * meanwhile (E_WAIT; handler_main), all others are served. A listing has it read again after DEF_AGE seconds, so a changed one is shown. */
#define DEF_AGE 5
#define DEF_MAX 32768
static struct { volatile int state; u32 when, len; u8 *file; } def;      /* state: 0 = never read, 1 = being read, 2 = there; len 0 = none found */

static u8 *def_built(u32 *len)
{
	void *lib = OpenLibrary("icon.library", 36);
	struct DiskObject *o;
	struct Image *im;
	u8 *b = 0, *p;
	if (!lib) return 0;
	if ((o = (struct DiskObject *)X(lib, -120, WBDRAWER, 0, 0, 0, 0))) {
		if ((im = o->do_Gadget.GadgetRender) && im->ImageData && im->Width > 0 && im->Height > 0 && im->Depth > 0 && im->Depth <= 8) {
			u32 n = (u32)((im->Width + 15) >> 4) * 2 * (u32)im->Height * (u32)im->Depth;
			*len = 78 + 56 + 20 + n + 6;
			if (*len <= DEF_MAX && (b = AllocVec(*len, MEMF_PUBLIC | MEMF_CLEAR))) {
				struct DiskObject *t = (struct DiskObject *)b;
				memcpy(t, o, 78);
				t->do_Gadget.NextGadget = 0; t->do_Gadget.SelectRender = 0; t->do_Gadget.GadgetText = 0;
				t->do_Gadget.Flags = GFLG_GADGIMAGE | GADGBACKFILL;
				t->do_Gadget.UserData = (APTR)1;             /* WB_DISKREVISION */
				t->do_DefaultTool = 0; t->do_ToolTypes = 0; t->do_ToolWindow = 0;
				t->do_DrawerData = (struct DrawerData *)1;
				p = b + 78;
				if (o->do_DrawerData) memcpy(p, o->do_DrawerData, 56);
				memcpy(p + 56, im, 20);
				((struct Image *)(p + 56))->NextImage = 0;
				memcpy(p + 76, im->ImageData, n);
			}
		}
		X(lib, -90, 0, 0, 0, (u32)o, 0);             /* FreeDiskObject */
	}
	CloseLibrary(lib);
	return b;
}

static void drawer_main(void)
{
	struct Process *me = FindTask(0);
	u8 *b = 0, *old;
	u32 fh, len = 0;
	me->pr_WindowPtr = (APTR)-1;
	if ((fh = X(g_dos, -30, 0, (u32)"ENV:sys/def_drawer.info", MODE_OLDFILE, 0, 0))) {
		if ((b = AllocVec(DEF_MAX, MEMF_PUBLIC))) {
			len = dos_read(fh, b, DEF_MAX);
			if ((s32)len < 78 + 56 || len == DEF_MAX || *(u32 *)b != 0xE3100001 || b[48] != WBDRAWER) { FreeVec(b); b = 0; }
			else if ((old = AllocVec(len, MEMF_PUBLIC))) { memcpy(old, b, len); FreeVec(b); b = old; }      /* no longer than it is */
		}
		X(g_dos, -36, 0, fh, 0, 0, 0);               /* Close */
	}
	if (!b) b = def_built(&len);
	if (b) { ((struct DiskObject *)b)->do_CurrentX = ((struct DiskObject *)b)->do_CurrentY = NO_ICON_POSITION; }
	else len = 0;
	old = def.file;
	def.file = b; def.len = len; def.when = sys_time();
	FreeVec(old);
	Forbid();                                         /* until this process has left the code */
	def.state = 2;
	Signal(pub->mp_SigTask, 1u << pub->mp_SigBit);
}

int sys_drawer(int again, const u8 **file, u32 *len)
{
	u32 tag[17], *g = tag;
	if (def.state == 1) return E_WAIT;
	if (def.state == 2 && !(again && sys_time() - def.when > DEF_AGE)) { *file = def.file; *len = def.len; return 0; }
	def.state = 1;
	*g++ = NP_Entry; *g++ = (u32)drawer_main;
	*g++ = NP_Name; *g++ = (u32)"MacFileSystem drawer icon";
	*g++ = NP_StackSize; *g++ = 8192;
	*g++ = NP_Priority; *g++ = 5;
	*g++ = NP_Input; *g++ = 0;
	*g++ = NP_Output; *g++ = 0;
	*g++ = NP_CurrentDir; *g++ = 0;
	*g++ = NP_CopyVars; *g++ = 0;
	*g = TAG_DONE;
	if (CreateNewProc(tag)) return E_WAIT;
	def.state = 2; def.when = sys_time();
	*file = def.file; *len = def.len;
	return 0;
}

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

/* ---- back ends in load files of their own ---- */

/* HFS+ and ISO 9660 (macfs.h BE_HFSP, BE_ISO) are loaded from L: when the volume search (vfs.c vol_mount)
 * first meets a volume of their type, and unloaded at the end of the server's pass in which their last
 * volume was unmounted (be_trim): their code takes memory only while such a volume is mounted, and a medium
 * changed for one of the same type keeps it. A load file starts with a JMP to its entry and 'MFBE' at
 * offset 8 (bemod.c); the entry takes the call table and the kind, writes the table's addresses into its
 * JMPs to the server's functions and returns the back end's operations.
 * For HFS+ L:MacFileSystem.hfspluswrite is tried first, the back end that also writes: without a line when it is
 * not there, with one when it is not of this handler or does not load; then L:MacFileSystem.hfsplus.
 * LoadSeg sends its packets from the server's process port, which no unit's packets use (each unit has a
 * port of its own); the process's requesters are off meanwhile (pr_WindowPtr -1: L: not there fails). */
#define BEC_INIT(r, name, core, params) core,
static const struct be_calls be_calls = { BEC_MAGIC, BEC_VERSION, sizeof(struct be_calls), BEC_CALLS(BEC_INIT) };
static const char *const be_file[3] = { 0, "L:MacFileSystem.hfsplus", "L:MacFileSystem.iso" };
static const char be_writer[] = "L:MacFileSystem.hfspluswrite";
static struct { BPTR seg; const struct fsops *ops; s32 users; const char *file; int why; } be[3]      /* file: the name loaded; why: RO_, of an HFS+ back
                                                                                                    * end that only reads */
#ifdef BOOT_ISO
	= { [BE_ISO] = { 0, &iso_ops, 0, 0, 0 } }     /* the handler on the boot disk: a disc that starts has no L: of ours */
#endif
	;

static void be_log(const char *file, const char *what, const char *more)
{
	char t[96];
	strcpy(t, file);
	strcat(t, what);
	strcat(t, more);
	sys_log(t);
}

/* The load file as the back end of kind k; 0 = not loaded. last: no other file is tried after it; without it be[k].why says why this one is not used */
static int be_load(int k, const char *file, int last)
{
	struct Process *me = FindTask(0);
	APTR win = me->pr_WindowPtr;
	const struct fsops *ops = 0;
	BPTR seg;
	u8 *code;
	me->pr_WindowPtr = (APTR)-1;
	seg = LoadSeg(file);
	me->pr_WindowPtr = win;
	code = (u8 *)BADDR_(seg) + 4;
	if (seg && *(u32 *)(code + 8) == BEMOD_MAGIC) {
		ops = ((const struct fsops *(*)(const struct be_calls *, int))code)(&be_calls, k);
		CacheClearU();                         /* the entry wrote the addresses of its calls into its code */
	}
	if (!ops) {
		s32 e = seg ? 0 : me->pr_Result2;
		if (!last) be[k].why = e == E_NOTFOUND ? RO_NOWRITER : e == E_NOMEM ? RO_MEMORY : RO_OTHERBUILD;
		if (last || e != E_NOTFOUND)
			be_log(file, seg ? " is not of this handler" : " not loaded", last ? ": volume not mounted" : "");
		if (seg) UnLoadSeg(seg);
		return 0;
	}
	be[k].seg = seg; be[k].ops = ops; be[k].file = file;
	if (!last) be[k].why = RO_NONE;
	be_log(file, " loaded", "");
	return 1;
}

const struct fsops *be_get(struct vol *v, int k)
{
	if (!be[k].ops && !(k == BE_HFSP && be_load(k, be_writer, 0)) && !be_load(k, be_file[k], 1)) return 0;
	be[k].users++;
	v->why = be[k].why;
	return be[k].ops;
}

void be_put(int k) { be[k].users--; }

static void be_trim(void)
{
	int k;
	for (k = BE_HFSP; k <= BE_ISO; k++) if (be[k].seg && !be[k].users) {
		UnLoadSeg(be[k].seg);
		be[k].seg = 0; be[k].ops = 0;
		be_log(be[k].file, " unloaded", "");
	}
}

/* ---- device ---- */

static void bstr_get(u32 bptr, char *out, int max)
{
	u8 *b = BADDR_(bptr);
	int n = b ? b[0] : 0;
	if (n > max - 1) n = max - 1;
	if (b) memcpy(out, b + 1, (u32)n);
	out[n] = 0;
}

static void *open_dev(const char *name, u32 un, u32 flags, struct MsgPort *p, u32 size)
{
	struct IORequest *r = CreateIORequest(p, size);
	if (r && !file_dev(name, (struct IOStdReq *)r) && OpenDevice(name, un, r, flags)) {       /* filedev.c: a name with a path */ DeleteIORequest(r); r = 0; }
	return r;
}

static void close_dev(void *r)
{
	if (r) { CloseDevice(r); DeleteIORequest(r); }
}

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

/* macscsi.device refuses raw commands on a unit that shows one volume of a disk (cart/scsi.c: units from 8), and shows
 * the disk itself, with the same block numbers, as the unit of its SCSI ID, 0 to 6. The disk is the one whose block 2 of the
 * volume (HFS master directory block, HFS+ volume header) reads the same; of two copies of a disk each gets the command. */
static void whole_drive(struct unit *u)
{
	struct IOStdReq *own = u->io;
	char name[32];
	u32 blk = u->cur->v.pstart + 2, un;
	u8 *b;
	u->sought = 1;
	bstr_get((u32)u->startup->fssm_Device, name, sizeof name);
	if (strcmp(name, "macscsi.device") || !(b = AllocVec(1024, MEMF_PUBLIC))) return;
	if (!amiga_rw(&u->bdev, 0, blk, 1, b)) for (un = 0; un < 7; un++) {
		if (!(u->io = open_dev(name, un, 0, ioport, sizeof *own))) continue;
		if (!amiga_rw(&u->bdev, 0, blk, 1, b + 512) && !memcmp(b, b + 512, 512)) u->whole[un] = u->io;
		else close_dev(u->io);
	}
	u->io = own;
	FreeVec(b);
}

/* The drive writes its cache to the medium: SYNCHRONIZE CACHE (10), all blocks. A device without
 * HD_SCSICMD and a drive without the command refuse, which is no fault: such a drive has written what it said it wrote. */
static void amiga_sync(struct bdev *d)
{
	struct unit *u = d->priv;
	struct IOStdReq *own = u->io;
	struct SCSICmd sc;
	UBYTE cdb[10], sense[18];
	int k;
	memset(&sc, 0, sizeof sc);
	memset(cdb, 0, sizeof cdb);
	cdb[0] = 0x35;
	sc.scsi_Command = cdb; sc.scsi_CmdLength = sizeof cdb;
	sc.scsi_Flags = SCSIF_WRITE | SCSIF_AUTOSENSE;
	sc.scsi_SenseData = sense; sc.scsi_SenseLength = sizeof sense;
	if (dev_cmd(u, HD_SCSICMD, 0, 0, sizeof sc, &sc) != IOERR_NOCMD_) return;
	if (!u->sought && u->cur) whole_drive(u);
	for (k = 0; k < 7; k++) if ((u->io = u->whole[k])) dev_cmd(u, HD_SCSICMD, 0, 0, sizeof sc, &sc);
	u->io = own;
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

/* Offset of local time from GMT, from the Locale preferences when locale.library is there (HFS+ dates). Without
 * preferences the library's locale is the USA with -300 minutes (its localebase.c), 5 hours to the east where no part of the USA
 * lies, and so that stands for "no time zone set": no offset, and it is read again until there is one, since the preferences come after the
 * first mounts at every start. After the first time the library is only opened when it is in memory: to load it from a
 * volume of this process would wait for the process itself. */
static void read_gmtoff(void)
{
	struct Locale *l;
	struct unit *u;
	struct mvol *mv;
	if (gmtoff_set) return;
	if (!loc) {
		Forbid();
		if (!gmtoff_read || FindName(&((struct ExecBase *)g_sys)->LibList, "locale.library")) loc = OpenLibrary("locale.library", 38);
		Permit();
		gmtoff_read = 1;
		if (!loc) return;
	}
	if (!(l = OpenLocale(loc, 0))) return;
	if (l->loc_CountryCode != 0x55534100 || l->loc_GMTOffset != -300) {        /* 'USA', 0 */
		gmtoff = -60 * (s32)l->loc_GMTOffset;             /* minutes, positive to the west */
		gmtoff_set = 1;
		for (u = units; u; u = u->next) for (mv = u->vols; mv; mv = mv->next) mv->v.gmtoff = gmtoff;
	}
	CloseLocale(loc, l);
}

/* 1 once: locale.library has been given the preferences, so the dates of an HFS+ volume need not wait for the next idle second. It
 * then sets lb_SysPatches (libraries/locale.h; its localebase.c PatchOS). Asked before a packet, and OpenLocale only
 * after a yes: that call waits for a lock which OpenCatalog holds while it reads a catalog, and the catalog can lie on a volume of this
 * process. */
static int zone_come(void)
{
	void *l = loc;
	if (!l) {
		Forbid();
		l = FindName(&((struct ExecBase *)g_sys)->LibList, "locale.library");
		Permit();
	}
	if (!l || !((struct LocaleBase *)l)->lb_SysPatches) return 0;
	return gmtoff_come = 1;
}

/* ---- why a volume takes no changes ---- */

struct ask { struct EasyStruct es; const char *arg[3]; char name[32]; };

/* The process of the requester. It holds nothing of the server's, so the volumes are served while it stands. DOS opens a requester of its
 * own, "... is write protected", for the refused packet, in the same corner of the screen: a second later this one lies over it
 * and is read first. */
static void ask_main(void)
{
	struct ask *a = asked;
	void *lib = OpenLibrary("intuition.library", 37);
	if (lib) {
		Delay(50);
		easy_request(lib, &a->es, a->arg);
		CloseLibrary(lib);
	}
	FreeVec(a);
	asked = 0;
}

/* Workbench's screen is there: a requester before it would open it in the middle of the start */
static int workbench(void)
{
	struct IntuitionBase *ib;
	struct Screen *s = 0;
	Forbid();
	if ((ib = FindName(&((struct ExecBase *)g_sys)->LibList, "intuition.library")))
		for (s = ib->FirstScreen; s && (s->Flags & SCREENTYPE) != WBENCHSCREEN; s = s->NextScreen) ;
	Permit();
	return s != 0;
}

/* The program behind a packet wants no requesters (pr_WindowPtr -1), as for DOS's own: Workbench sets the protection of a file
 * ".backdrop" on every volume it shows, there or not */
static int quiet(const struct DosPacket *dp)
{
	struct Process *p = dp->dp_Port ? dp->dp_Port->mp_SigTask : 0;
	return !p || p->pr_Task.tc_Node.ln_Type != NT_PROCESS || p->pr_WindowPtr == (APTR)-1;
}

/* A change was refused because the volume takes none: the first time since its mount a requester says why, and what helps. One stands at
 * a time; a volume whose turn it was not, or that was asked for before Workbench or quietly, is explained at its next refused change. */
static void explain(struct mvol *mv)
{
	static const char form[] = "Not writable: %s\n(%s)\n\n%s";
	const struct rotext *t = &ro_text[mv->v.why];
	struct ask *a;
	u32 tag[17], *g = tag;
	if (mv->told || !mv->v.why || asked || !workbench()) return;
	if (!(a = AllocVec(sizeof *a, MEMF_PUBLIC | MEMF_CLEAR))) return;
	strcpy(a->name, mv->v.name);
	a->arg[0] = a->name; a->arg[1] = t->why; a->arg[2] = t->help;
	a->es.es_StructSize = sizeof a->es;
	a->es.es_Title = "Macintosh Volume";
	a->es.es_TextFormat = (UBYTE *)form;
	a->es.es_GadgetFormat = "Continue";
	asked = a;
	*g++ = NP_Entry; *g++ = (u32)ask_main;
	*g++ = NP_Name; *g++ = (u32)"MacFileSystem requester";
	*g++ = NP_StackSize; *g++ = 8192;
	*g++ = NP_Priority; *g++ = 0;
	*g++ = NP_Input; *g++ = 0;                /* no files and no drawer: nothing here waits for a filesystem */
	*g++ = NP_Output; *g++ = 0;
	*g++ = NP_CurrentDir; *g++ = 0;
	*g++ = NP_CopyVars; *g++ = 0;
	*g = TAG_DONE;
	if (CreateNewProc(tag)) mv->told = 1;
	else { asked = 0; FreeVec(a); }
}

/* The type of a drive whose disk has no volume for this handler. With QUIET it is "no disk", which gives the drive no icon: the
 * disk belongs to the other filesystem on it, or to none */
static LONG no_volume(struct unit *u, LONG type) { return u->opts & O_QUIET ? ID_NO_DISK_PRESENT : type; }

static void mount(struct unit *u)
{
	struct DriveGeometry g;
	struct bdev *bdev = &u->bdev;
	struct mvol *mv, *old;
	int err;
	if (u->cur || u->inhibited) return;
	u->disktype = ID_NO_DISK_PRESENT;
	if (!medium_present(u)) return;
	u->disktype = no_volume(u, ID_UNREADABLE_DISK);
	memset(&g, 0, sizeof g);
	if (dev_cmd(u, TD_GETGEOMETRY, 0, 0, sizeof g, &g) || !g.dg_TotalSectors || g.dg_SectorSize < 512) return;
	bdev->nblk = g.dg_TotalSectors > 0xFFFFFFFFu / (g.dg_SectorSize >> 9) ? 0xFFFFFFFFu : g.dg_TotalSectors * (g.dg_SectorSize >> 9);
	bdev->writable = !dev_cmd(u, TD_PROTSTATUS, 0, 0, 0, 0) && u->io->io_Actual == 0;
	bdev->rw = amiga_rw;
	bdev->sync = amiga_sync;
	bdev->priv = u;
	read_gmtoff();
	if (!(mv = calloc(1, sizeof *mv))) return;
	mv->v.dev = bdev; mv->v.opts = u->opts; mv->v.part = u->part; mv->v.gmtoff = gmtoff;
	if ((err = vol_mount(&mv->v))) {
		free(mv);
		u->disktype = no_volume(u, ID_NOT_REALLY_DOS);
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
		if (vol_mount(&mv->v)) { u->disktype = no_volume(u, ID_NOT_REALLY_DOS); return; }
	} else {
		make_entry(u, mv);
		mv->next = u->vols; u->vols = mv;
	}
	mv->present = 1;
	mv->told = g.dg_DeviceType == DG_CDROM;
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
	/* on a CD the object's first sector, as CD programs take it from the lock to read the file by CD_READXL (cdgsxl 1.48,
	 * Zool 2's animation player); else, and for an empty file, a number that is the object's own */
	l->fl.fl_Key = n->p2 ? (LONG)n->p1 : (LONG)n;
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
	if (!l->n->gone && !l->n->shared && !l->n->excl) vfs_left(l->n);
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

/* ---- notification (dos/notify.h) ---- */

static void notify_send(struct unit *u, struct notify *nf)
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
		/* the entry in a1, the type's address in a2 (dos.library ExAll autodoc) */
		if (eac->eac_MatchFunc && !hook_call(eac->eac_MatchFunc, &type, ed)) continue;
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

/* 0: it has no result yet and is to be served again (E_WAIT) */
static int packet(struct unit *u, struct DosPacket *dp)
{
	struct mlock *l, *nl;
	struct node *n, *dir, *dir2;
	struct mfh *f;
	struct ent e;
	char name[256], name2[256], leaf[108], leaf2[108];
	s32 res1 = DOSFALSE;
	int err = 0;

	if (!gmtoff_set && !gmtoff_come && u->cur && u->cur->v.be == BE_HFSP && zone_come()) read_gmtoff();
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
		if (dp->dp_Arg1) { unmount(u); file_out(u->io); u->inhibited = 1; }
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
		if (u->locks || u->files || u->notifies || u->held) { err = E_INUSE; break; }
		u->dying = 1;
		res1 = DOSTRUE;
		break;
	default:
		err = E_UNKNOWN;
		break;
	}
	if (err == E_WAIT) return 0;
	dp->dp_Res1 = res1;
	dp->dp_Res2 = err;
	if (err == E_WRPROT && u->cur && !quiet(dp)) explain(u->cur);
	if (u->cur && ((u->cur->v.dirty && u->cur->v.rw) || !gmtoff_set)) timer_start(u, 1, 0);      /* without a zone: read_gmtoff again */
	if (u->vols && !u->pending) doslist_sync(u);
	return 1;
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

static void serve(struct unit *u, struct Message *m)
{
	struct DosPacket *dp = (struct DosPacket *)m->mn_Node.ln_Name;
	if (packet(u, dp)) reply(u->port, dp);
	else { m->mn_Node.ln_Succ = (struct Node *)u->held; u->held = m; }
}

/* A message port on the server's signal (exec/ports.h; not in the public list) */
static void port_init(struct MsgPort *p)
{
	struct List *l = &p->mp_MsgList;
	p->mp_Node.ln_Type = NT_MSGPORT;
	p->mp_Flags = PA_SIGNAL;
	p->mp_SigBit = pub->mp_SigBit;
	p->mp_SigTask = pub->mp_SigTask;
	l->lh_Head = (struct Node *)&l->lh_Tail; l->lh_Tail = 0; l->lh_TailPred = (struct Node *)&l->lh_Head;
	l->lh_Type = NT_MESSAGE;
}

static struct MsgPort *port_new(void)
{
	struct MsgPort *p = AllocVec(sizeof *p, MEMF_PUBLIC | MEMF_CLEAR);
	if (p) port_init(p);
	return p;
}

/* Ends a unit whose volume has left (unmount): the change interrupt removed (TD_REMCHANGEINT with the
 * request given to TD_ADDCHANGEINT, trackdisk.device autodoc), the timer stopped, the devices closed, the
 * volumes freed. A volume whose entry the DOS list still holds (the list was busy) keeps it, without a
 * handler port. */
static void unit_close(struct unit *u)
{
	struct mvol *mv, *nx;
	if (u->chgio) {
		u->chgio->io_Command = TD_REMCHANGEINT; u->chgio->io_Flags = 0;
		u->chgio->io_Length = sizeof u->chgint; u->chgio->io_Data = &u->chgint;
		(void)DoIO(u->chgio);
		close_dev(u->chgio);
	}
	if (u->timer_on) { AbortIO(u->tio); WaitIO(u->tio); }
	close_dev(u->tio); close_dev(u->inio); close_dev(u->io);
	{ int k; for (k = 0; k < 7; k++) close_dev(u->whole[k]); }
	for (mv = u->vols; mv; mv = nx) {
		nx = mv->next;
		if (mv->dl && !mv->listed) FreeDosEntry(mv->dl);
		free(mv);
	}
	FreeVec(u);
}

/* The unit of a startup packet (dp_Arg2: its FileSysStartupMsg, dp_Arg3: its DeviceNode); its packets come
 * to a port of its own, returned in dp_Arg4 and dn_Task (dos.library takes dp_Arg4 over the process's port:
 * 3.1 source blib.c 977-991). The packet is replied to. 0: the unit was not opened (the packet failed). */
static struct unit *unit_open(struct DosPacket *dp, struct Process *me)
{
	struct FileSysStartupMsg *fssm = BADDR_(dp->dp_Arg2);
	struct unit *u = 0;
	char devname[64], control[128];
	control[0] = 0;
	/* the unit is not taken from the pool: a pool's first allocation takes a whole 64 KB puddle, which a unit
	 * without a medium otherwise never needs (test ramfree, 2026-12-11: 5 x 64 KB with the six mounts) */
	if (g_dos && g_pool && ioport && tport && nport && (u32)dp->dp_Arg2 > 0x40 && dp->dp_Arg3 &&
	    (u = AllocVec(sizeof *u, MEMF_PUBLIC | MEMF_CLEAR))) {
		struct DosEnvec *de = BADDR_(fssm->fssm_Environ);
		port_init(&u->mport);
		u->port = &u->mport; u->disktype = ID_NO_DISK_PRESENT;
		u->devnode = BADDR_(dp->dp_Arg3); u->startup = fssm;
		bstr_get((u32)fssm->fssm_Device, devname, sizeof devname);
		u->unit = fssm->fssm_Unit;
		if (de && de->de_TableSize >= DE_CONTROL && de->de_Control) bstr_get((u32)de->de_Control, control, sizeof control);
		u->opts = parse_opts(control, &u->part);
		u->io = open_dev(devname, u->unit, fssm->fssm_Flags, ioport, sizeof(struct IOStdReq));
		u->tio = open_dev("timer.device", UNIT_VBLANK, 0, tport, sizeof(struct timerequest));
		u->inio = open_dev("input.device", 0, 0, ioport, sizeof(struct IOStdReq));
	}
	if (!u || !u->io || !u->tio) {
		dp->dp_Res1 = DOSFALSE; dp->dp_Res2 = u ? E_NOTMOUNTED : E_NOMEM;
		reply(pub, dp);
		if (u) unit_close(u);
		return 0;
	}
	u->devnode->dn_Task = u->port;
	dp->dp_Arg4 = (s32)u->port;
	dp->dp_Res1 = DOSTRUE; dp->dp_Res2 = 0;
	reply(u->port, dp);

	/* a removable unit reports medium changes through a software interrupt that marks the unit and signals
	 * the server */
	{
		struct DriveGeometry g;
		memset(&g, 0, sizeof g);
		u->removable = !dev_cmd(u, TD_GETGEOMETRY, 0, 0, sizeof g, &g) ? (g.dg_Flags & DGF_REMOVABLE) != 0 : 1;
	}
	if (u->removable && (u->chgio = open_dev(devname, u->unit, fssm->fssm_Flags, ioport, sizeof(struct IOStdReq)))) {
		u->chgdata[0] = 1u << pub->mp_SigBit; u->chgdata[1] = (u32)me;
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

/* A unit that took ACTION_DIE: its volume unmounted, its DeviceNode without a handler (the next use starts
 * a process again, which hands its startup packet to this server), packets that came after ACTION_DIE
 * failed, the unit closed */
static void unit_end(struct unit *u)
{
	struct Message *msg;
	unmount(u);
	Forbid();
	u->devnode->dn_Task = 0;
	while ((msg = GetMsg(u->port))) {
		struct DosPacket *dp = (struct DosPacket *)msg->mn_Node.ln_Name;
		dp->dp_Res1 = DOSFALSE; dp->dp_Res2 = E_NOTMOUNTED;
		reply(u->port, dp);
	}
	Permit();
	unit_close(u);
}

/* The FileSystem.resource entry of DosType 0x4D414300 (resources/filesysres.h; made, and the resource with
 * it, when there is none): fse_PatchFlags $180 gives every later Mount of that DosType this seglist and
 * GlobVec -1 (3.1 source mount.c 539-570, with ForceLoad 0), so dos.library starts each such handler on
 * this code instead of loading a copy (blib.c 894-913) */
static void fsres_entry(BPTR seg)
{
	struct FileSysResource *fsr;
	struct FileSysEntry *fse;
	int made = 0;
	own_seg = shared_seg = seg;
	Forbid();
	if (!(fsr = OpenResource(FSRNAME))) {
		struct { struct FileSysResource r; char name[sizeof FSRNAME]; } *m = AllocVec(sizeof *m, MEMF_PUBLIC | MEMF_CLEAR);
		if (m) {
			fsr = &m->r;
			strcpy(m->name, FSRNAME);
			fsr->fsr_Node.ln_Type = NT_RESOURCE;
			fsr->fsr_Node.ln_Name = fsr->fsr_Creator = m->name;
			fsr->fsr_FileSysEntries.lh_Head = (struct Node *)&fsr->fsr_FileSysEntries.lh_Tail;
			fsr->fsr_FileSysEntries.lh_TailPred = (struct Node *)&fsr->fsr_FileSysEntries.lh_Head;
			AddResource(fsr);
			made = 1;
		}
	}
	if (fsr) {
		for (fse = (struct FileSysEntry *)fsr->fsr_FileSysEntries.lh_Head; fse->fse_Node.ln_Succ; fse = (struct FileSysEntry *)fse->fse_Node.ln_Succ)
			if (fse->fse_DosType == DOSTYPE_MACFS) break;
		if (fse->fse_Node.ln_Succ) {
			if ((fse->fse_PatchFlags & 0x80) && fse->fse_SegList) shared_seg = fse->fse_SegList;      /* a server before this one */
		} else if (seg) {
			struct { struct FileSysEntry e; char name[sizeof server_name]; } *m = AllocVec(sizeof *m, MEMF_PUBLIC | MEMF_CLEAR);
			if (m) {
				strcpy(m->name, server_name);
				m->e.fse_Node.ln_Name = m->name;
				m->e.fse_DosType = DOSTYPE_MACFS;
				m->e.fse_Version = 1 << 16;
				m->e.fse_PatchFlags = 0x180;
				m->e.fse_SegList = seg;
				m->e.fse_GlobalVec = -1;
				AddTail(&fsr->fsr_FileSysEntries, &m->e.fse_Node);
			}
		}
	}
	Permit();
	if (made) sys_log("FileSystem.resource made");
	if (!fsr) sys_log("no FileSystem.resource");
}

/* A mount entry whose handler loaded a copy of this code (mounted before the FileSystem.resource entry
 * existed, or with ForceLoad): its process has handed its startup packet over and ended (handler_entry,
 * in Forbid until it left the copy), so its DeviceNode takes the shared seglist and the copy is unloaded
 * unless another DeviceNode still names it */
static void seg_take(struct DeviceNode *dn)
{
	BPTR old = dn->dn_SegList;
	struct DosList *d;
	u32 dl;
	if (!old || old == own_seg || old == shared_seg) return;
	if ((dl = AttemptLockDosList(LDF_DEVICES | LDF_READ)) < 2) return;     /* busy: the copy stays */
	for (d = (struct DosList *)dl; (d = NextDosEntry(d, LDF_DEVICES)); )
		if ((struct DeviceNode *)d != dn && d->dol_Type == DLT_DEVICE && d->dol_misc.dol_handler.dol_SegList == old) break;
	if (!d) {
		Forbid();
		dn->dn_SegList = shared_seg;
		Permit();
	}
	UnLockDosList(LDF_DEVICES | LDF_READ);
	if (!d) { UnLoadSeg(old); sys_log("copy of the code unloaded"); }
}

/* A startup packet: the unit opened, mounted and served from now on */
static void start(struct Message *msg, struct Process *me)
{
	struct DosPacket *dp = (struct DosPacket *)msg->mn_Node.ln_Name;
	struct unit *u;
	if (dp->dp_Arg3 && g_dos) seg_take(BADDR_(dp->dp_Arg3));
	if ((u = unit_open(dp, me))) {
		u->next = units; units = u;
		mount(u);
	}
}

/* A notification message back from its receiver: a request that waits for it (NRF_WAIT_REPLY) is served */
static void notify_back(struct NotifyMessage *m)
{
	struct NotifyRequest *nr = m->nm_NReq;
	struct unit *u;
	struct notify *nf;
	FreeVec(m);
	for (u = units; u; u = u->next)
		for (nf = u->notifies; nf; nf = nf->next) if (nf->nr == nr) {
			if (nr->nr_MsgCount) nr->nr_MsgCount--;
			if (nr->nr_Flags & NRF_MAGIC) { nr->nr_Flags &= ~NRF_MAGIC; notify_send(u, nf); }
			return;
		}
}

/* The server's loop: every port is emptied in each pass, and the process waits only after a pass that found
 * nothing (a WaitIO of a timer request can take the shared signal of a message still queued). It ends when
 * no unit is left and no startup packet waits: the public port is removed in Forbid, which is kept until
 * the process has left this code, so a process that becomes the next server finds it ended. */
static void handler_main(void)
{
	struct Process *me = FindTask(0);
	struct Message *msg, *next;
	struct DosPacket *dp;
	struct unit *u, **pp;

	g_dos = OpenLibrary("dos.library", 37);
	g_pool = CreatePool(MEMF_PUBLIC, 65536, 16384);
	ioport = CreateMsgPort(); tport = port_new(); nport = port_new();
	dp = (struct DosPacket *)first->mn_Node.ln_Name;
	if (dp->dp_Arg3) fsres_entry(((struct DeviceNode *)BADDR_(dp->dp_Arg3))->dn_SegList);
	read_gmtoff();
	start(first, me);
	for (;;) {
		int work = 0;
		while ((msg = GetMsg(pub))) { start(msg, me); work = 1; }
		for (u = units; u; u = u->next) {
			if (u->chgdata[2]) { u->chgdata[2] = 0; media_change(u); work = 1; }
			if (def.state != 1) for (msg = u->held, u->held = 0; msg; msg = next) { next = (struct Message *)msg->mn_Node.ln_Succ; serve(u, msg); work = 1; }
			while (!u->dying && (msg = GetMsg(u->port))) {
				serve(u, msg);
				work = 1;
			}
		}
		if (tport) while ((msg = GetMsg(tport))) {
			for (u = units; u && (void *)u->tio != (void *)msg; u = u->next) ;
			if (u) {
				u->timer_on = 0;
				if (u->pending) doslist_sync(u);
				read_gmtoff();
				if (u->cur && u->cur->v.dirty && u->cur->v.rw && vol_flush(&u->cur->v)) sys_log("volume not flushed");
			}
			work = 1;
		}
		if (nport) while ((msg = GetMsg(nport))) { notify_back((struct NotifyMessage *)msg); work = 1; }
		for (pp = &units; (u = *pp); ) {
			if (u->dying) { *pp = u->next; unit_end(u); work = 1; }
			else pp = &u->next;
		}
		be_trim();
		if (!units && def.state != 1) {
			Forbid();
			if (pub->mp_MsgList.lh_TailPred == (struct Node *)&pub->mp_MsgList) { RemPort(pub); break; }
			Permit();
			continue;
		}
		if (!work) Wait(1u << pub->mp_SigBit);
	}
	/* in Forbid from here to the end of the process */
	if (nport) { while ((msg = GetMsg(nport))) FreeVec(msg); FreeVec(nport); }
	FreeVec(tport);
	if (ioport) DeleteMsgPort(ioport);
	if (g_pool) DeletePool(g_pool);
	if (loc) CloseLibrary(loc);
	if (g_dos) CloseLibrary(g_dos);
}

/* The process dos.library starts for a mount entry, at the first byte of the code (start.S; GlobVec -1: a
 * C process, the startup packet at its process port). The first becomes the server: under Forbid it finds
 * no public port of the name, adds its own and runs handler_main on a stack of its own. A later one (on
 * the seglist the FileSystem.resource entry gave its mount entry, or a copy loaded for it) touches no
 * static: on the stack it was started with, it passes its startup packet to the server's port (the
 * packet's dp_Port, set by dos.library's qpkt, still names the sender: 3.1 source doslib.asm 1880-1890)
 * and ends without leaving Forbid, so the server runs only after it has left this code. */
#define XS(lvo, a0, a1) X(sys, lvo, 0, 0, 0, (u32)(a0), (u32)(a1))
void handler_entry(void)
{
	void *sys = *(void **)4;
	struct Process *me = (struct Process *)XS(-294, 0, 0);             /* FindTask(0) */
	struct MsgPort *srv;
	struct Message *msg;
	struct StackSwapStruct sss;
	u8 *stack;
	XS(-384, &me->pr_MsgPort, 0);                                      /* WaitPort */
	msg = (struct Message *)XS(-372, &me->pr_MsgPort, 0);              /* GetMsg */
	XS(-132, 0, 0);                                                    /* Forbid */
	if ((srv = (struct MsgPort *)XS(-390, 0, server_name))) {          /* FindPort */
		XS(-366, srv, msg);                                            /* PutMsg */
		return;
	}
	/* the server. libhfs keeps B*-tree nodes and block runs on the stack (8 KB in b_readlb alone): it runs on
	 * 64 KB of its own, whatever StackSize the mount entry gives. The StackSwapStruct stays on the
	 * process's own stack, which is not touched until the swap back (exec.library StackSwap autodoc). */
	g_sys = sys;
	stack = AllocVec(65536, MEMF_PUBLIC);
	if (stack && (pub = CreateMsgPort())) {
		pub->mp_Node.ln_Name = (char *)server_name;
		AddPort(pub);
		me->pr_Task.tc_Node.ln_Name = (char *)server_name;     /* task lists: it serves every mount entry */
	}
	Permit();
	if (!pub) {
		struct DosPacket *dp = (struct DosPacket *)msg->mn_Node.ln_Name;
		dp->dp_Res1 = DOSFALSE; dp->dp_Res2 = E_NOMEM;
		reply(&me->pr_MsgPort, dp);
		FreeVec(stack);
		return;
	}
	first = msg;
	sss.stk_Lower = stack;
	sss.stk_Upper = (ULONG)(stack + 65536);
	sss.stk_Pointer = stack + 65536 - 16;
	run_on_stack(handler_main, &sss);
	/* in Forbid (handler_main) */
	FreeVec(stack);
	DeleteMsgPort(pub);
}
