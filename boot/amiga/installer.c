/* Install: the installer of the install CD (mkcd.py). It partitions a disk the way mkimage.py builds a boot disk
 * (the Mac part: driver descriptor map, partition map, driver, HFS boot volume, payload), adds one AOS31_FFS
 * partition per chosen system, formats each with FFS, copies the system from its partition on the CD with
 * Copy ALL CLONE QUIET (names, dates, protection bits, comments), and leaves the disk bootable: the Mac ROM
 * loads its driver and boot blocks, and the first AmigaDOS partition boots (macscsi.device, cart/scsi.c).
 *
 * Files (the install system, SYS:): Install/Mac Boot (the Mac part without the zeros of the save states' slot files,
 * which a table in its block 63 names: mkcd.py leave_out, read_runs below), Install/Systems (one line per system:
 * first block on the CD, blocks, KB in files, volume name, TAB, title).
 * Workbench (or a Shell without arguments): a window with the disks, the systems and their sizes, and a second one
 * with the extras (extras_window).
 * Shell: Install DISK=<SCSI ID> SYSTEMS=<n>[,<n>...] [SIZES=<MB>[,<MB>...]] [EXTRAS=<n>[,<n>...]|ALL|NONE] [RESTART]
 *        Install TO=<device or volume> EXTRAS=<n>[,<n>...]|ALL [RESTART]
 *   SYSTEMS: line numbers of Install/Systems (1 = the first); SIZES: partition sizes in MB, in the same
 *   order (default as in the window); EXTRAS: line numbers of Install/Extras/List, those they need with them (default
 *   NONE); TO: a system on a disk that gets the extras, nothing partitioned or formatted; RESTART: ColdReboot when done
 *   and nothing is missing. Return code 0, 10 (extras not installed, named in the output), 20.
 * Extras: the command Install/InstallExtras (extras.c) describes them for a system (LIST) and puts them on it. What an
 * extra is, when it counts as installed and what it needs is told by LIST's lines only.
 * Partitions: from the first 1 MB boundary after the Mac part, each a whole number of MB, all below 4 GB
 * (FFS of Kickstart 3.1 addresses bytes with 32 bits). The source partitions are found among the
 * macscsi.device DOS devices by their first block. The new ones are mounted as INST0: ... (MakeDosNode,
 * AddDosNode, the DosEnvec of cart/scsi.c mount_part1), formatted with dos.library Format() while inhibited.
 * Library calls: register arguments per the AmigaOS 3.1 autodocs (v40/fd), through lc(). */
#include <exec/types.h>
#include <exec/memory.h>
#include <exec/io.h>
#include <exec/execbase.h>
#include <devices/scsidisk.h>
#include <devices/trackdisk.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/filehandler.h>
#include <dos/dostags.h>
#include <intuition/intuition.h>
#include <libraries/gadtools.h>
#include <workbench/startup.h>
#include <utility/tagitem.h>

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef int s32;
#define ADNF_STARTPROC 1        /* libraries/expansion.h */

/* ---- strings (LANGUAGE.md LR-10) ---- */
enum {
	S_TITLE, S_DISK, S_SIZE, S_FREE, S_STATUS, S_INSTALL, S_CANCEL, S_READY, S_PART, S_FORMAT, S_COPY, S_DONE,
	S_UNIT, S_FILES, S_MB, S_ERASE, S_GADS_ERASE, S_FINISHED, S_GADS_FINISHED, S_NOT, S_R_NODISK, S_R_NOSYS,
	S_R_TOOBIG, S_R_MACBOOT, S_R_SYSTEMS, S_R_WRITE, S_R_MOUNT, S_R_FORMAT, S_R_COPY, S_R_SOURCE, S_R_LIBS,
	S_R_ARGS, S_NODISKS, S_TEMPLATE, S_COPYCMD, S_NIL, S_MACBOOT, S_SYSTEMS, S_MACSCSI, S_INSTNAME, S_OK, S_DEVNAME,
	S_WAY, S_WAY_DISK, S_WAY_EXTRAS, S_SYSTEM, S_EXTRASL, S_CHOOSE, S_CHOSEN, S_VOLUME, S_READING, S_ADDING, S_ASK, S_ADDED,
	S_GADS_ADDED, S_WINEXTRAS, S_USE, S_ALL, S_NONE, S_KB, S_IN, S_NEEDS, S_WITHOUT, S_REASON, S_R_SMALL, S_R_EXTRAS,
	S_R_NOEXTRA, S_R_FULL, S_R_VOLUME, S_LISTCMD, S_PUTCMD, S_OUT, S_STARTUP, S_COLON, S_XINSTALLED, S_XOPEN, S_XDID, S_XSAME, S_XNOT,
	S_XNOTE, S_HIDDEN, S_BACKDROP, S_COUNT
};
static const char *const str[S_COUNT] = {
	[S_TITLE] = "Install",
	[S_DISK] = "Disk:",
	[S_SIZE] = "Size (MB):",
	[S_FREE] = "Free:",
	[S_STATUS] = "Status:",
	[S_INSTALL] = "Install...",
	[S_CANCEL] = "Cancel",
	[S_READY] = "Ready",
	[S_PART] = "Partitioning",
	[S_FORMAT] = "Formatting %s",
	[S_COPY] = "Copying %s",
	[S_DONE] = "Installed",
	[S_UNIT] = "SCSI ID %ld: %s, %ld MB",
	[S_FILES] = "%ld MB in files",
	[S_MB] = "%ld MB",
	[S_ERASE] = "All data on SCSI ID %ld (%s) is to be erased.",
	[S_GADS_ERASE] = "Install|Cancel",
	[S_FINISHED] = "Installed on SCSI ID %ld:\n%s\nThe disk boots once the CD is removed.",
	[S_GADS_FINISHED] = "Restart|Quit",
	[S_NOT] = "Not installed: %s (%s)",
	[S_R_NODISK] = "no disk chosen",
	[S_R_NOSYS] = "no system chosen",
	[S_R_TOOBIG] = "partitions larger than the disk or above 4 GB",
	[S_R_MACBOOT] = "Install/Mac Boot not read",
	[S_R_SYSTEMS] = "Install/Systems not read",
	[S_R_WRITE] = "disk not written",
	[S_R_MOUNT] = "partition not mounted",
	[S_R_FORMAT] = "partition not formatted",
	[S_R_COPY] = "Copy failed",
	[S_R_SOURCE] = "its partition on the CD not mounted",
	[S_R_LIBS] = "gadtools.library or intuition.library not opened",
	[S_R_ARGS] = "SYSTEMS, SIZES, EXTRAS or TO not understood",
	[S_NODISKS] = "Not found: a disk (macscsi.device units 0-6)",
	[S_TEMPLATE] = "DISK/N,SYSTEMS/K,SIZES/K,RESTART/S,EXTRAS/K,TO/K",
	[S_COPYCMD] = "C:Copy %s: TO %s: ALL CLONE QUIET",
	[S_NIL] = "NIL:",
	[S_MACBOOT] = "SYS:Install/Mac Boot",
	[S_SYSTEMS] = "SYS:Install/Systems",
	[S_MACSCSI] = "macscsi.device",
	[S_INSTNAME] = "INST%ld",
	[S_OK] = "Continue",
	[S_DEVNAME] = "AOS31_FFS",
	[S_WAY] = "Install:",
	[S_WAY_DISK] = "Systems on a disk",
	[S_WAY_EXTRAS] = "Extras on a system",
	[S_SYSTEM] = "System:",
	[S_EXTRASL] = "Extras:",
	[S_CHOOSE] = "Extras...",
	[S_CHOSEN] = "%ld of %ld, %ld KB",
	[S_VOLUME] = "%s: %s, SCSI ID %ld, %ld MB",
	[S_READING] = "Reading the extras of %s",
	[S_ADDING] = "Installing extras on %s",
	[S_ASK] = "The chosen extras are to be installed on %s (%s:).",
	[S_ADDED] = "Extras installed on:\n%s",
	[S_GADS_ADDED] = "Restart|Continue",
	[S_WINEXTRAS] = "Extras",
	[S_USE] = "Use",
	[S_ALL] = "All",
	[S_NONE] = "None",
	[S_KB] = "%5ld KB",
	[S_IN] = "installed",
	[S_NEEDS] = "%s. Needs: %s",
	[S_WITHOUT] = "%s, not installed: ",
	[S_REASON] = " (%s)",
	[S_R_SMALL] = "Size below %ld MB",
	[S_R_EXTRAS] = "Install/Extras not read",
	[S_R_NOEXTRA] = "no extra chosen",
	[S_R_FULL] = "%ld KB free, %ld KB needed",
	[S_R_VOLUME] = "no system on a disk, or more than one, of the name in TO",
	[S_LISTCMD] = "SYS:Install/InstallExtras TO %s: LIST",
	[S_PUTCMD] = "SYS:Install/InstallExtras TO %s:",
	[S_OUT] = "RAM:InstallExtras.out",
	[S_STARTUP] = "%s:S/Startup-Sequence",
	[S_COLON] = "%s:",
	/* InstallExtras' output: docs/install.md "InstallExtras" */
	[S_XINSTALLED] = "installed",
	[S_XOPEN] = "open",
	[S_XDID] = "Installed: ",
	[S_XSAME] = "No change: ",
	[S_XNOT] = "Not installed: ",
	[S_XNOTE] = "Not added: ",
	/* mkcd.py hide_backdrop */
	[S_HIDDEN] = "%s:backdrop.install",
	[S_BACKDROP] = "%s:.backdrop",
};

/* ---- entry and library calls ---- */
s32 inst_main(char *args, u32 len);
__asm__(
	"\t.section .text.entry,\"ax\"\n"
	"\t.globl\t_start\n"
	"_start:\n"
	"\tmovem.l\t%d2-%d7/%a2-%a6, -(%sp)\n"
	"\tmove.l\t%d0, -(%sp)\n"
	"\tmove.l\t%a0, -(%sp)\n"
	"\tjsr\tinst_main\n"
	"\taddq.l\t#8, %sp\n"
	"\tmovem.l\t(%sp)+, %d2-%d7/%a2-%a6\n"
	"\trts\n"
	"\t.text\n"
	/* u32 lc(base, lvo, d0, d1, d2, d3, d4, a0, a1, a2, a3) */
	"\t.globl\tlc\n"
	"lc:\n"
	"\tmovem.l\t%d2-%d7/%a2-%a6, -(%sp)\n"
	"\tmove.l\t48(%sp), %a6\n"
	"\tmove.l\t52(%sp), %d7\n"
	"\tmovem.l\t56(%sp), %d0-%d4/%a0-%a3\n"
	"\tjsr\t0(%a6, %d7.l)\n"
	"\tmovem.l\t(%sp)+, %d2-%d7/%a2-%a6\n"
	"\trts\n");
u32 lc(void *base, s32 lvo, u32 d0, u32 d1, u32 d2, u32 d3, u32 d4, u32 a0, u32 a1, u32 a2, u32 a3);
static void *SysBase, *DOSBase, *IntuitionBase, *GadToolsBase, *GfxBase, *ExpansionBase;
#define EX(lvo, d0, d1, a0, a1)          lc(SysBase, lvo, (u32)(d0), (u32)(d1), 0, 0, 0, (u32)(a0), (u32)(a1), 0, 0)
#define DS(lvo, d1, d2, d3, d4)          lc(DOSBase, lvo, 0, (u32)(d1), (u32)(d2), (u32)(d3), (u32)(d4), 0, 0, 0, 0)
#define IN(lvo, d0, a0, a1, a2, a3)      lc(IntuitionBase, lvo, (u32)(d0), 0, 0, 0, 0, (u32)(a0), (u32)(a1), (u32)(a2), (u32)(a3))
#define GT(lvo, d0, a0, a1, a2, a3)      lc(GadToolsBase, lvo, (u32)(d0), 0, 0, 0, 0, (u32)(a0), (u32)(a1), (u32)(a2), (u32)(a3))
#define OpenLibrary(n, v)   (void *)EX(-552, v, 0, 0, n)
#define CloseLibrary(b)     EX(-414, 0, 0, 0, b)
#define AllocVec(n, f)      (void *)EX(-684, n, f, 0, 0)
#define FreeVec(p)          EX(-690, 0, 0, 0, p)
#define FindTask(n)         (void *)EX(-294, 0, 0, 0, n)
#define WaitPort(p)         EX(-384, 0, 0, p, 0)
#define Wait(s)             EX(-318, s, 0, 0, 0)
#define GetMsg(p)           (void *)EX(-372, 0, 0, p, 0)
#define ReplyMsg(m)         EX(-378, 0, 0, 0, m)
#define Forbid()            EX(-132, 0, 0, 0, 0)
#define CreateMsgPort()     (void *)EX(-666, 0, 0, 0, 0)
#define DeleteMsgPort(p)    EX(-672, 0, 0, p, 0)
#define CreateIORequest(p, n) (void *)EX(-654, n, 0, p, 0)
#define DeleteIORequest(r)  EX(-660, 0, 0, r, 0)
#define OpenDevice(n, u, r, f) (s32)(signed char)EX(-444, u, f, n, r)
#define CloseDevice(r)      EX(-450, 0, 0, 0, r)
#define DoIO(r)             (s32)(signed char)EX(-456, 0, 0, 0, r)
#define ColdReboot()        EX(-726, 0, 0, 0, 0)
#define Open(n, m)          DS(-30, n, m, 0, 0)
#define DeleteFile(n)       DS(-72, n, 0, 0, 0)
#define Rename(a, b)        DS(-78, a, b, 0, 0)
#define IoErr()             (s32)DS(-132, 0, 0, 0, 0)
#define Lock(n, m)          DS(-84, n, m, 0, 0)
#define UnLock(l)           DS(-90, l, 0, 0, 0)
#define Examine(l, f)       (s32)DS(-102, l, f, 0, 0)
#define Info(l, p)          (s32)DS(-114, l, p, 0, 0)
#define Close(f)            DS(-36, f, 0, 0, 0)
#define Read(f, b, n)       (s32)DS(-42, f, b, n, 0)
#define Write(f, b, n)      (s32)DS(-48, f, b, n, 0)
#define Seek(f, p, m)       (s32)DS(-66, f, p, m, 0)
#define ReadArgs(t, a, r)   (void *)DS(-798, t, a, r, 0)
#define FreeArgs(r)         DS(-858, r, 0, 0, 0)
#define PutStr(s)           DS(-948, s, 0, 0, 0)
#define Output()            DS(-60, 0, 0, 0, 0)
#define LockDosList(f)      (void *)DS(-654, f, 0, 0, 0)
#define UnLockDosList(f)    DS(-660, f, 0, 0, 0)
#define NextDosEntry(d, f)  (void *)DS(-690, d, f, 0, 0)
#define SystemTagList(c, t) (s32)DS(-606, c, t, 0, 0)
#define Inhibit(n, o)       DS(-726, n, o, 0, 0)
#define Format(n, v, t)     DS(-714, n, v, t, 0)
#define Delay(t)            DS(-198, t, 0, 0, 0)
#define OpenWindowTagList(n, t) (struct Window *)IN(-606, 0, n, t, 0, 0)
#define CloseWindow(w)      IN(-72, 0, w, 0, 0, 0)
#define EasyRequestArgs(w, e, i, a) (s32)IN(-588, 0, w, e, i, a)
#define LockPubScreen(n)    (struct Screen *)IN(-510, 0, n, 0, 0, 0)
#define UnlockPubScreen(n, s) IN(-516, 0, n, s, 0, 0)
#define SetWindowPointerA(w, t) IN(-816, 0, w, t, 0, 0)
#define AddGList(w, g)      lc(IntuitionBase, -438, 0xFFFF, (u32)-1, 0, 0, 0, (u32)(w), (u32)(g), 0, 0)   /* at the end, the whole list */
#define RemoveGList(w, g)   IN(-444, -1, w, g, 0, 0)
#define RefreshGList(g, w)  IN(-432, -1, g, w, 0, 0)
#define EraseRect(r, x0, y0, x1, y1) lc(GfxBase, -810, (u32)(x0), (u32)(y0), (u32)(x1), (u32)(y1), 0, 0, (u32)(r), 0, 0)
#define CreateContext(g)    (struct Gadget *)GT(-114, 0, g, 0, 0, 0)
#define CreateGadgetA(k, g, n, t) (struct Gadget *)GT(-30, k, g, n, t, 0)
#define FreeGadgets(g)      GT(-36, 0, g, 0, 0, 0)
#define GT_SetGadgetAttrsA(g, w, r, t) GT(-42, 0, g, w, r, t)
#define GT_GetIMsg(p)       (struct IntuiMessage *)GT(-72, 0, p, 0, 0, 0)
#define GT_ReplyIMsg(m)     GT(-78, 0, 0, m, 0, 0)
#define GT_RefreshWindow(w, r) GT(-84, 0, w, r, 0, 0)
#define GetVisualInfoA(s, t) (void *)GT(-126, 0, s, t, 0, 0)
#define FreeVisualInfo(v)   GT(-132, 0, v, 0, 0, 0)
#define GT_BeginRefresh(w)  GT(-90, 0, w, 0, 0, 0)
#define GT_EndRefresh(w, c) GT(-96, c, w, 0, 0, 0)
#define MakeDosNode(p)      (struct DeviceNode *)lc(ExpansionBase, -144, 0, 0, 0, 0, 0, (u32)(p), 0, 0, 0)
#define AddDosNode(pri, f, d) lc(ExpansionBase, -150, (u32)(pri), (u32)(f), 0, 0, 0, (u32)(d), 0, 0, 0)

/* exec's RawDoFmt (-522) into a buffer: %ld %s as in the autodoc; the arguments are longs */
void putch_fn(void);
__asm__("\t.globl\tputch_fn\nputch_fn:\n\tmove.b\t%d0, (%a3)+\n\trts\n");
static void fmt(char *buf, const char *f, const u32 *args)
{
	lc(SysBase, -522, 0, 0, 0, 0, 0, (u32)f, (u32)args, (u32)putch_fn, (u32)buf);
}
static u32 slen(const char *s) { u32 n = 0; while (s[n]) n++; return n; }
static void scpy(char *d, const char *s, u32 max) { u32 i = 0; while (s[i] && i + 1 < max) { d[i] = s[i]; i++; } d[i] = 0; }
static void zero(void *p, u32 n) { u8 *b = p; while (n--) *b++ = 0; }
static char low(char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }
static int same(const char *a, const char *b) { while (*a && low(*a) == low(*b)) a++, b++; return !*a && !*b; }
/* does s start with t; then what follows it, else 0 */
static const char *after(const char *s, const char *t) { while (*t && *s == *t) s++, t++; return *t ? 0 : s; }

/* ---- systems (Install/Systems) ---- */
#define MAXSYS 6
struct states { int read; u32 in, open; };      /* of a system's extras, a bit each; read: 1, or -1 when LIST failed */
struct sys { u32 start, blocks, kb, size_mb, on; char vol[32], title[48], dev[8]; struct states st; };
static struct sys sy[MAXSYS];
static int nsys;
static u8 filebuf[8192];

static u32 num(const char **p)
{
	u32 v = 0;
	while (**p == ' ') (*p)++;
	while (**p >= '0' && **p <= '9') { v = v * 10 + (u32)(**p - '0'); (*p)++; }
	return v;
}

static int read_systems(void)
{
	u32 fh = Open(str[S_SYSTEMS], MODE_OLDFILE);
	s32 n;
	const char *p, *e;
	if (!fh) return -1;
	n = Read(fh, filebuf, sizeof filebuf - 1);
	Close(fh);
	if (n <= 0) return -1;
	filebuf[n] = 0;
	p = (const char *)filebuf; e = p + n;
	while (p < e && nsys < MAXSYS) {
		struct sys *s = &sy[nsys];
		u32 i = 0;
		s->start = num(&p); s->blocks = num(&p); s->kb = num(&p);
		while (*p == ' ') p++;
		while (*p && *p != '\t' && *p != '\n' && i < sizeof s->vol - 1) s->vol[i++] = *p++;
		s->vol[i] = 0; i = 0;
		if (*p == '\t') p++;
		while (*p && *p != '\n' && i < sizeof s->title - 1) s->title[i++] = *p++;
		s->title[i] = 0;
		while (*p && *p != '\n') p++;
		if (*p == '\n') p++;
		if (s->blocks && s->vol[0]) nsys++;
	}
	return nsys ? 0 : -1;
}

static int bstr_eq(BSTR b, const char *s)
{
	const u8 *p = (const u8 *)BADDR(b);
	u32 i, n = p[0];
	if (n == slen(s) + 1 && !p[n]) n--;     /* expansion.library MakeDosNode counts the NUL */
	if (n != slen(s)) return 0;
	for (i = 0; i < n; i++) if (p[1 + i] != (u8)s[i]) return 0;
	return 1;
}
/* the DOS devices of macscsi.device units of mask, their names without the colon and their units; amiga: those with an
 * AmigaDOS file system only (DosType "DOS") */
#define MAXDEV 32
struct dev { char name[8]; s32 unit; u32 start; };
static struct dev devs[MAXDEV];
static int list_devs(u32 mask, int amiga)
{
	struct DosList *dl = LockDosList(LDF_DEVICES | LDF_READ);
	int n = 0;
	while (n < MAXDEV && (dl = NextDosEntry(dl, LDF_DEVICES)) != 0) {
		struct FileSysStartupMsg *fs = (struct FileSysStartupMsg *)BADDR(dl->dol_misc.dol_handler.dol_Startup);
		struct DosEnvec *de;
		const u8 *p;
		u32 i, l;
		if ((u32)fs < 0x400 || !fs->fssm_Device || !bstr_eq(fs->fssm_Device, str[S_MACSCSI])) continue;
		de = (struct DosEnvec *)BADDR(fs->fssm_Environ);
		if (!de || de->de_TableSize < 10) continue;
		if (fs->fssm_Unit > 31 || !(mask & (1u << fs->fssm_Unit))) continue;
		if (amiga && (de->de_TableSize < DE_DOSTYPE || de->de_DosType >> 8 != ID_DOS_DISK >> 8)) continue;
		p = (const u8 *)BADDR(dl->dol_Name);
		l = p[0] < 7 ? p[0] : 7;
		for (i = 0; i < l; i++) devs[n].name[i] = (char)p[1 + i];
		devs[n].name[l] = 0;
		devs[n].unit = (s32)fs->fssm_Unit;
		devs[n++].start = de->de_LowCyl * de->de_Surfaces * de->de_BlocksPerTrack;
	}
	UnLockDosList(LDF_DEVICES | LDF_READ);
	return n;
}
/* the DOS device on a macscsi.device unit of mask whose partition starts at block start (DosEnvec: LowCyl
 * x Surfaces x BlocksPerTrack, 512-byte blocks); name into out (without the colon) */
static int find_dev(u32 start, u32 mask, char *out)
{
	int n = list_devs(mask, 0), k;
	for (k = 0; k < n; k++) if (devs[k].start == start) { scpy(out, devs[k].name, 8); return 1; }
	return 0;
}

/* ---- disks (macscsi.device units 0-6) ---- */
#define MAXDISK 7
struct disk { s32 id; u32 blocks; char name[40]; char line[80]; };
static struct disk dk[MAXDISK];
static int ndisk;
static u32 cdmask;                       /* units of CD-ROM drives: the sources */
static struct MsgPort *port;
static struct IOStdReq *io;

static int dev_open(s32 unit)
{
	if (!port && !(port = CreateMsgPort())) return -1;
	if (!io && !(io = CreateIORequest(port, sizeof(struct IOStdReq)))) return -1;
	return OpenDevice(str[S_MACSCSI], unit, io, 0) ? -1 : 0;
}

static void scan_disks(void)
{
	s32 u;
	for (u = 0; u < 7; u++) {
		struct DriveGeometry g;
		struct SCSICmd sc;
		u8 cdb[6] = { 0x12, 0, 0, 0, 36, 0 }, inq[36];
		struct disk *d = &dk[ndisk];
		u32 i, n;
		if (dev_open(u)) continue;
		zero(&g, sizeof g);
		io->io_Command = TD_GETGEOMETRY; io->io_Data = &g; io->io_Length = sizeof g;
		if (DoIO(io) || g.dg_DeviceType != 0 || g.dg_SectorSize != 512 || g.dg_TotalSectors < 65536) {
			if (g.dg_DeviceType == 5) cdmask |= 1u << u;
			CloseDevice(io);
			continue;
		}
		zero(&sc, sizeof sc); zero(inq, sizeof inq);
		sc.scsi_Data = (UWORD *)inq; sc.scsi_Length = 36; sc.scsi_Command = cdb; sc.scsi_CmdLength = 6; sc.scsi_Flags = SCSIF_READ;
		io->io_Command = HD_SCSICMD; io->io_Data = &sc; io->io_Length = sizeof sc;
		(void)DoIO(io);
		CloseDevice(io);
		for (i = 0, n = 0; i < 24 && i + 8 < 36; i++) {
			char c = (char)inq[8 + i];
			if (c < 32 || c > 126) c = ' ';
			if (c == ' ' && (n == 0 || d->name[n - 1] == ' ')) continue;
			d->name[n++] = c;
		}
		while (n && d->name[n - 1] == ' ') n--;
		d->name[n] = 0;
		d->id = u; d->blocks = g.dg_TotalSectors;
		{ u32 a[3] = { (u32)u, (u32)d->name, d->blocks / 2048 }; fmt(d->line, str[S_UNIT], a); }
		ndisk++;
	}
}

/* ---- the installation ---- */
static u32 be32(const u8 *p) { return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | p[3]; }
static void pbe32(u8 *p, u32 v) { p[0] = (u8)(v >> 24); p[1] = (u8)(v >> 16); p[2] = (u8)(v >> 8); p[3] = (u8)v; }
#define MB_HEAD 65536                    /* bytes of the file kept in memory: the maps and the driver */
#define MB_TABLE 63                      /* its block with the table of the runs left out, the map's last */
#define MAXRUN 61
static u8 *macboot;
static u32 macboot_blocks, macboot_nmap; /* the Mac part's blocks on the disk; its map entries: the installer adds its own after them */
static struct { u32 first, blocks; } run[MAXRUN];   /* blocks of zeros that the file leaves out */
static u32 nrun;
static char status[96];
static void (*show_status)(void);

static void set_status(int id, const char *arg)
{
	u32 a[1] = { (u32)arg };
	fmt(status, str[id], a);
	if (show_status) show_status();
}

/* the table in the file's block MB_TABLE (mkcd.py leave_out): 'MBRL', version 1, the Mac part's blocks, the number of
 * runs, per run its first block and its blocks (rising, after MB_HEAD); the 128 longs add up to $FFFFFFFF. -1 when it
 * is none, or when the file's blocks and the runs do not make up the Mac part */
static int read_runs(const u8 *t, u32 file_blocks)
{
	u32 sum = 0, i, at = MB_HEAD / 512, out = 0;
	for (i = 0; i < 128; i++) sum += be32(t + 4 * i);
	if (sum != 0xFFFFFFFF || be32(t) != 0x4D42524C || be32(t + 4) != 1) return -1;
	macboot_blocks = be32(t + 8); nrun = be32(t + 12);
	if (macboot_blocks > 0x7FFFFF || nrun > MAXRUN) return -1;
	for (i = 0; i < nrun; i++) {
		u32 f = run[i].first = be32(t + 16 + 8 * i), n = run[i].blocks = be32(t + 20 + 8 * i);
		if (f < at || f >= macboot_blocks || !n || n > macboot_blocks - f) return -1;
		at = f + n; out += n;
	}
	return file_blocks + out == macboot_blocks ? 0 : -1;
}

static int read_macboot(void)
{
	u32 blocks;
	u32 fh = Open(str[S_MACBOOT], MODE_OLDFILE);
	s32 n;
	if (!fh) return -1;
	Seek(fh, 0, OFFSET_END);
	n = Seek(fh, 0, OFFSET_BEGINNING);
	if (n <= 0 || (n & 511)) { Close(fh); return -1; }
	macboot = AllocVec(MB_HEAD, MEMF_PUBLIC);
	if (!macboot) { Close(fh); return -1; }
	blocks = (u32)n / 512;
	n = Read(fh, macboot, MB_HEAD);
	Close(fh);
	if (n != MB_HEAD || read_runs(macboot + 512 * MB_TABLE, blocks)) return -1;
	macboot_nmap = be32(macboot + 512 + 4);
	return macboot_nmap >= 1 && macboot_nmap < 63 ? 0 : -1;
}

/* first block of the AmigaDOS partitions: the first 2048-block (1 MB) boundary after the Mac part */
static u32 first_block(void) { return (macboot_blocks + 2047) / 2048 * 2048; }

static int write_blocks(u32 lba, const u8 *buf, u32 bytes)
{
	while (bytes) {
		u32 n = bytes > 65536 ? 65536 : bytes;
		io->io_Command = CMD_WRITE; io->io_Data = (APTR)buf; io->io_Length = n; io->io_Offset = lba * 512;
		if (DoIO(io)) return -1;
		buf += n; bytes -= n; lba += n / 512;
	}
	io->io_Command = CMD_UPDATE; io->io_Length = 0; (void)DoIO(io);
	return 0;
}

/* the Mac part with the partition map grown by one AOS31_FFS entry per system (Inside Macintosh: Devices,
 * "Partition Map Entry": pmSig 'PM', pmMapBlkCnt +4, pmPyPartStart +8, pmPartBlkCnt +12, pmPartName +16,
 * pmParType +48, pmDataCnt +84, pmPartStatus +88); the driver descriptor map's sbBlkCount (+4) = the disk. The
 * file's rest goes through a buffer of its own, MB_HEAD bytes at a time, with zeros for the runs left out: macboot
 * stays as read, for a second Install... after a failure */
static int partition(struct disk *d)
{
	u32 nmap = macboot_nmap, k, at = first_block(), i, fh, left, r = 0;
	u8 *buf;
	int n = 0, rc = 0, zeros = 0;
	for (k = 0; k < (u32)nsys; k++) if (sy[k].on) n++;
	if (nmap + n > 63) return -1;
	zero(macboot + 512 * (1 + nmap), 512 * (63 - nmap));
	pbe32(macboot + 4, d->blocks);
	for (k = 0; k < (u32)nsys; k++) {
		u8 *e;
		if (!sy[k].on) continue;
		e = macboot + 512 * (1 + nmap);
		zero(e, 512);
		e[0] = 'P'; e[1] = 'M';
		pbe32(e + 8, at); pbe32(e + 12, sy[k].size_mb * 2048); pbe32(e + 84, sy[k].size_mb * 2048);
		scpy((char *)e + 16, sy[k].title, 32);
		scpy((char *)e + 48, str[S_DEVNAME], 32);
		e[91] = 0x33;
		at += sy[k].size_mb * 2048;
		nmap++;
	}
	for (i = 1; i <= nmap; i++) pbe32(macboot + 512 * i + 4, nmap);
	if (!(buf = AllocVec(MB_HEAD, MEMF_PUBLIC))) return -1;
	if (!(fh = Open(str[S_MACBOOT], MODE_OLDFILE))) { FreeVec(buf); return -1; }
	if (write_blocks(0, macboot, MB_HEAD)) rc = -1;
	Seek(fh, MB_HEAD, OFFSET_BEGINNING);
	for (at = MB_HEAD / 512; at < macboot_blocks && !rc; at += k) {
		int out = r < nrun && at >= run[r].first;
		left = (out ? run[r].first + run[r].blocks : r < nrun ? run[r].first : macboot_blocks) - at;
		k = left < MB_HEAD / 512 ? left : MB_HEAD / 512;
		if (out) {
			if (!zeros) zero(buf, MB_HEAD);
			if (k == left) r++;
		} else if (Read(fh, buf, k * 512) != (s32)(k * 512)) rc = -1;
		zeros = out;
		if (!rc && write_blocks(at, buf, k * 512)) rc = -1;
	}
	FreeVec(buf);
	Close(fh);
	return rc;
}

/* INSTn: on blocks [start, start + count) of unit id; DosEnvec as cart/scsi.c mount_part1: cylinders of
 * 2048 blocks (both are whole MB), 64 surfaces of 32 blocks; FFS of Kickstart 3.1 takes at most 65535
 * cylinders (fs/init.asm, MULU.W) */
static int mount(s32 id, u32 start, u32 count, int n, char *name)
{
	static u32 pkt[4 + 20];
	static char dosname[8];
	u32 cyl = 2048, i;
	struct DeviceNode *dn;
	{ u32 a[1] = { (u32)n }; fmt(dosname, str[S_INSTNAME], a); }
	scpy(name, dosname, 8);
	for (i = 0; i < 24; i++) pkt[i] = 0;
	pkt[0] = (u32)dosname; pkt[1] = (u32)str[S_MACSCSI]; pkt[2] = (u32)id; pkt[3] = 0;
	pkt[4 + DE_TABLESIZE] = 16; pkt[4 + DE_SIZEBLOCK] = 128; pkt[4 + DE_NUMHEADS] = cyl / 32; pkt[4 + DE_SECSPERBLK] = 1;
	pkt[4 + DE_BLKSPERTRACK] = 32; pkt[4 + DE_RESERVEDBLKS] = 2;
	pkt[4 + DE_LOWCYL] = start / cyl; pkt[4 + DE_UPPERCYL] = (start + count) / cyl - 1;
	pkt[4 + DE_NUMBUFFERS] = 30; pkt[4 + DE_MEMBUFTYPE] = MEMF_PUBLIC; pkt[4 + DE_MAXTRANSFER] = 0xFE00;
	pkt[4 + DE_MASK] = 0x7FFFFFFE; pkt[4 + DE_BOOTPRI] = (u32)-128; pkt[4 + DE_DOSTYPE] = ID_FFS_DISK;
	if (!ExpansionBase && !(ExpansionBase = OpenLibrary("expansion.library", 37))) return -1;
	if (!(dn = MakeDosNode(pkt))) return -1;
	return AddDosNode(-128, ADNF_STARTPROC, dn) ? 0 : -1;
}

/* the AmigaDOS devices of a disk as it was: inhibited, since their blocks are overwritten */
static void inhibit_unit(s32 unit)
{
	int n = list_devs(1u << unit, 0), k;
	for (k = 0; k < n; k++) {
		char name[12];
		u32 a[1] = { (u32)devs[k].name };
		fmt(name, str[S_COLON], a);
		Inhibit(name, DOSTRUE);
	}
}

/* reason = "Not installed: <what> (<why>)"; a, b: what the text rid has places for */
static char reason[160];
static int fail_on(const char *what, int rid, u32 a, u32 b)
{
	char why[96];
	u32 v[2] = { a, b }, w[2] = { (u32)(what ? what : str[S_TITLE]), (u32)why };
	fmt(why, str[rid], v);
	fmt(reason, str[S_NOT], w);
	return -1;
}
static int fail(int sysi, int rid) { return fail_on(sysi >= 0 ? sy[sysi].title : 0, rid, 0, 0); }

/* a command in a Shell of its own, its output in the file out; its return code, -1 when it did not start */
static s32 run_command(const char *cmd, const char *out)
{
	u32 in = Open(str[S_NIL], MODE_OLDFILE), o = Open(out, MODE_NEWFILE);
	struct TagItem t[3] = { { SYS_Input, in }, { SYS_Output, o }, { TAG_END, 0 } };
	s32 rc = o ? SystemTagList(cmd, t) : -1;
	if (in) Close(in);
	if (o) Close(o);
	return rc;
}

/* ---- extras (docs/install.md "InstallExtras") ---- */
#define MAXEX 20                         /* extras.py MOST: the lines extras_window has room for */
struct extra { char key[24], title[48], text[128], why[96]; u32 kb; int need, on; };
static struct extra ex[MAXEX];
static int nex;
static int picked;                          /* the choice is the user's: not made anew for other systems */

static int chosen(void) { int i, n = 0; for (i = 0; i < nex; i++) n += ex[i].on; return n; }

/* InstallExtras with that command line; its output in filebuf */
static s32 run_extras(const char *cmd)
{
	s32 rc = run_command(cmd, str[S_OUT]), n = 0;
	u32 fh = Open(str[S_OUT], MODE_OLDFILE);
	if (fh) { n = Read(fh, filebuf, sizeof filebuf - 1); Close(fh); }
	filebuf[n > 0 ? n : 0] = 0;
	DeleteFile(str[S_OUT]);
	return rc;
}

/* the next line of filebuf from *p on, ended with 0; 0 at the end */
static char *next_line(char **p)
{
	char *s = *p, *e = s;
	if (!*s) return 0;
	while (*e && *e != '\n') e++;
	*p = *e ? e + 1 : e;
	*e = 0;
	return s;
}

/* LIST for the system on the device dev: the states of its extras in st, and the extras themselves, whose order is the
 * same for every system. An extra that is not chosen at the start there has the reason in place of its text */
static int read_states(const char *dev, const char *title, struct states *st)
{
	char cmd[64], need[MAXEX][24], *p = (char *)filebuf, *l;
	u32 a[1] = { (u32)dev };
	int n = 0, i, k;
	if (st->read > 0) return 0;
	st->in = st->open = 0; st->read = -1;
	set_status(S_READING, title);
	fmt(cmd, str[S_LISTCMD], a);
	if (run_extras(cmd)) return -1;
	while (n < MAXEX && (l = next_line(&p)) != 0) {
		char *f[6];
		const char *q;
		struct extra *x = &ex[n];
		for (k = 0; k < 6; k++) {
			f[k] = l;
			while (*l && *l != '\t') l++;
			if (*l) *l++ = 0;
		}
		scpy(x->key, f[0], sizeof x->key);
		q = f[2]; x->kb = num(&q);
		scpy(x->title, f[3], sizeof x->title);
		scpy(need[n], f[5], sizeof need[n]);
		if (same(f[1], str[S_XOPEN])) { st->open |= 1u << n; scpy(x->why, f[4], sizeof x->why); }
		else scpy(x->text, f[4], sizeof x->text);
		if (same(f[1], str[S_XINSTALLED])) st->in |= 1u << n;
		n++;
	}
	if (!n) return -1;
	nex = n;
	for (i = 0; i < n; i++) for (ex[i].need = -1, k = 0; k < n; k++) if (same(ex[k].key, need[i])) ex[i].need = k;
	st->read = 1;
	return 0;
}

/* an extra chosen brings the one it needs, one no longer chosen takes away those that need it */
static void choose(int i, int on)
{
	int k;
	ex[i].on = on;
	if (on) { if (ex[i].need >= 0 && !ex[ex[i].need].on) choose(ex[i].need, 1); }
	else for (k = 0; k < nex; k++) if (ex[k].on && ex[k].need == i) choose(k, 0);
}
static void choose_all(int on) { int i; for (i = 0; i < nex; i++) ex[i].on = on; }

/* KB that the chosen extras add to a system */
static u32 extras_kb(const struct states *st)
{
	u32 kb = 0;
	int i;
	for (i = 0; i < nex; i++) if (ex[i].on && !(st->in >> i & 1)) kb += ex[i].kb;
	return kb;
}

/* what the last requester tells besides the systems: lines of at most 60 characters */
static char report[2400];
static void add_report(const char *s) { u32 n = slen(report); scpy(report + n, s, sizeof report - n); }
static void wrap(char *s, u32 max)
{
	u32 i, from = 0, space = 0;
	for (i = 0; s[i]; i++) {
		if (s[i] == '\n') { from = i + 1; space = 0; continue; }
		if (s[i] == ' ') space = i;
		if (i - from >= max && space) { s[space] = '\n'; from = space + 1; space = 0; }
	}
}

/* the chosen extras put on the system title on the device dev; its line in report, with the extras that are not on it
 * and why. Returns their number. An extra is on it when a line of the output says so */
static int lacking;
static void (*show_output)(const char *);
static int put_extras(const char *dev, const char *title)
{
	static char cmd[MAXEX * 25 + 64], why[200], notes[256];
	char *p, *l;
	u32 a[1] = { (u32)dev }, n, done = 0;
	int i, miss = 0, named = 0;
	fmt(cmd, str[S_PUTCMD], a);
	for (i = 0, n = slen(cmd); i < nex; i++) if (ex[i].on) { cmd[n++] = ' '; scpy(cmd + n, ex[i].key, sizeof cmd - n); n += slen(cmd + n); }
	set_status(S_ADDING, title);
	run_extras(cmd);
	if (show_output) show_output((char *)filebuf);
	why[0] = notes[0] = 0;
	for (p = (char *)filebuf; (l = next_line(&p)) != 0; ) {
		const char *r;
		if ((r = after(l, str[S_XDID])) || (r = after(l, str[S_XSAME]))) {
			for (i = 0; i < nex; i++) if (same(r, ex[i].title)) done |= 1u << i;
		} else if (after(l, str[S_XNOTE])) {
			n = slen(notes);
			scpy(notes + n, "\n", sizeof notes - n); n = slen(notes);
			scpy(notes + n, l, sizeof notes - n);
		} else if (!named) {                         /* the first failure's reason without its extra's title, else the last line */
			if ((r = after(l, str[S_XNOT])) != 0) {
				named = 1;
				for (i = 0; i < nex; i++) {
					const char *t = after(r, ex[i].title);
					if (t && t[0] == ' ' && t[1] == '(') { r = t + 2; l[slen(l) - 1] = 0; break; }
				}
			}
			scpy(why, r ? r : l, sizeof why);
		}
	}
	for (i = 0; i < nex; i++) if (ex[i].on && !(done >> i & 1)) {
		u32 w[1] = { (u32)title };
		static char head[80];
		if (miss++) add_report(", ");
		else { fmt(head, str[S_WITHOUT], w); add_report(head); }
		add_report(ex[i].title);
	}
	if (!miss) add_report(title);
	else {
		u32 w[1] = { (u32)(why[0] ? why : str[S_R_EXTRAS]) };
		static char tail[sizeof why + 4];
		fmt(tail, str[S_REASON], w);
		add_report(tail);
	}
	add_report(notes);
	add_report("\n");
	lacking += miss;
	return miss;
}

/* ---- the systems' sizes ---- */
/* MB of a system on its partition with the chosen extras; the smallest partition that takes it: 1 % for the bitmap and
 * the extension blocks of large files, 2 MB for what the extras replace until it is deleted and for the system's work */
static u32 need_mb(const struct sys *s) { return (2 * (s->kb + extras_kb(&s->st)) + 2047) / 2048; }
static u32 smallest_mb(const struct sys *s) { u32 n = need_mb(s); return n + n / 100 + 2; }

/* default sizes: twice the files plus 100 MB, in 10 MB steps; the first systems first while they fit */
static void default_sizes(struct disk *d)
{
	u32 k, left = d ? d->blocks / 2048 : 0, fb;
	fb = macboot ? first_block() / 2048 : 8;
	left = left > fb ? left - fb : 0;
	if (left > 4095 - fb) left = 4095 - fb;
	for (k = 0; k < (u32)nsys; k++) {
		u32 used = (sy[k].blocks + 2 * extras_kb(&sy[k].st) + 2047) / 2048, want = (2 * used + 100 + 9) / 10 * 10, min = used + used / 10 + 4;
		if (want > left && left >= min) want = left;
		sy[k].size_mb = want;
		sy[k].on = want <= left;
		if (sy[k].on) left -= want;
	}
}

/* ---- systems that are on a disk: the AmigaDOS volumes of the disks with S/Startup-Sequence ---- */
#define MAXVOL 16
struct vol { char dev[8], name[32], line[80]; s32 id; u32 mb, free_kb; struct states st; };
static struct vol vo[MAXVOL];
static int nvol;

static void scan_volumes(void)
{
	static struct FileInfoBlock fib __attribute__((aligned(4)));
	static struct InfoData inf __attribute__((aligned(4)));
	struct Process *me = FindTask(0);
	APTR window = me->pr_WindowPtr;
	int n = list_devs(0x7F & ~cdmask, 1), k;
	me->pr_WindowPtr = (APTR)-1;                     /* a partition without a volume opens no requester */
	for (k = nvol = 0; k < n && nvol < MAXVOL; k++) {
		struct vol *v = &vo[nvol];
		char path[32];
		u32 a[4] = { (u32)devs[k].name }, l;
		int ok;
		fmt(path, str[S_STARTUP], a);
		if (!(l = Lock(path, SHARED_LOCK))) continue;
		UnLock(l);
		fmt(path, str[S_COLON], a);
		if (!(l = Lock(path, SHARED_LOCK))) continue;
		ok = Examine(l, &fib) && Info(l, &inf);
		UnLock(l);
		if (!ok) continue;
		zero(v, sizeof *v);
		scpy(v->dev, devs[k].name, sizeof v->dev);
		scpy(v->name, (char *)fib.fib_FileName, sizeof v->name);
		v->id = devs[k].unit;
		v->mb = ((u32)inf.id_NumBlocks / 2 * ((u32)inf.id_BytesPerBlock / 512) + 1023) / 1024;   /* without its reserved blocks */
		v->free_kb = ((u32)inf.id_NumBlocks - (u32)inf.id_NumBlocksUsed) / 2 * ((u32)inf.id_BytesPerBlock / 512);
		a[1] = (u32)v->name; a[2] = (u32)v->id; a[3] = v->mb;
		fmt(v->line, str[S_VOLUME], a);
		nvol++;
	}
	me->pr_WindowPtr = window;
}

/* the file .backdrop of a system copied to dev (the icons that its Workbench shows outside their windows), which has another
 * name on the CD, so that the install system's Workbench does not show them; a system without one is as it should be */
static int put_backdrop(const char *dev)
{
	char from[32], to[24];
	u32 a[1] = { (u32)dev };
	fmt(from, str[S_HIDDEN], a);
	fmt(to, str[S_BACKDROP], a);
	return Rename(from, to) || IoErr() == ERROR_OBJECT_NOT_FOUND ? 0 : -1;
}

/* ---- the two ways ---- */
static int mounted;                         /* INSTn: names used so far */

static int install(struct disk *d)
{
	u32 at, k, end;
	int n = 0;
	char name[8], colon[12], cmd[80];
	report[0] = 0; lacking = 0;
	for (k = 0, end = first_block(); k < (u32)nsys; k++) if (sy[k].on) {
		if (sy[k].size_mb > 4095) return fail(-1, S_R_TOOBIG);
		end += sy[k].size_mb * 2048; n++;
	}
	if (!n) return fail(-1, S_R_NOSYS);
	if (end > d->blocks || end > 0x7FFFFF) return fail(-1, S_R_TOOBIG);
	for (k = 0; k < (u32)nsys; k++) if (sy[k].on) {
		if (!find_dev(sy[k].start, cdmask, sy[k].dev)) return fail((int)k, S_R_SOURCE);
		if (chosen() && read_states(sy[k].dev, sy[k].title, &sy[k].st)) return fail((int)k, S_R_EXTRAS);
		if (sy[k].size_mb < smallest_mb(&sy[k])) return fail_on(sy[k].title, S_R_SMALL, smallest_mb(&sy[k]), 0);
	}
	set_status(S_PART, 0);
	if (dev_open(d->id)) return fail(-1, S_R_WRITE);
	inhibit_unit(d->id);
	if (partition(d)) { CloseDevice(io); return fail(-1, S_R_WRITE); }
	CloseDevice(io);
	for (k = 0, at = first_block(), n = 0; k < (u32)nsys; k++) {
		u32 a[2];
		s32 rc;
		if (!sy[k].on) continue;
		if (mount(d->id, at, sy[k].size_mb * 2048, mounted++, name)) return fail((int)k, S_R_MOUNT);
		a[0] = (u32)name;
		fmt(colon, str[S_COLON], a);
		set_status(S_FORMAT, sy[k].title);
		Delay(50);                               /* the handler process starts */
		Inhibit(colon, DOSTRUE);
		rc = (s32)Format(colon, sy[k].vol, ID_FFS_DISK);
		Inhibit(colon, DOSFALSE);
		if (!rc) return fail((int)k, S_R_FORMAT);
		set_status(S_COPY, sy[k].title);
		a[0] = (u32)sy[k].dev; a[1] = (u32)name;
		fmt(cmd, str[S_COPYCMD], a);
		rc = run_command(cmd, str[S_NIL]);
		if (rc < 0 || rc > 5 || put_backdrop(name)) return fail((int)k, S_R_COPY);
		if (chosen()) put_extras(name, sy[k].title);
		else { add_report(sy[k].title); add_report("\n"); }
		at += sy[k].size_mb * 2048; n++;
	}
	set_status(S_DONE, 0);
	return 0;
}

/* the chosen extras on a system that is on a disk */
static int install_extras(struct vol *v)
{
	u32 kb;
	report[0] = 0; lacking = 0;
	if (!v) return fail(-1, S_R_NOSYS);
	if (v->st.read <= 0 && read_states(v->dev, v->name, &v->st)) return fail_on(v->name, S_R_EXTRAS, 0, 0);
	if (!chosen()) return fail_on(v->name, S_R_NOEXTRA, 0, 0);
	if ((kb = extras_kb(&v->st)) != 0) kb += kb / 50 + 16;         /* extension blocks, drawers */
	if (kb > v->free_kb) return fail_on(v->name, S_R_FULL, v->free_kb, kb);
	put_extras(v->dev, v->name);
	set_status(S_DONE, 0);
	return 0;
}

/* ---- window ---- */
enum { G_DISK = 1, G_WAY, G_CHOOSE, G_SYS = 10, G_SIZE = 20, G_FREE = 40, G_STATUS = 41, G_GO = 42, G_CANCEL = 43,
       G_USE, G_ALL, G_NONE, G_EXTRA = 100 };
enum { WAY_DISK, WAY_EXTRAS };
#define WW 520                           /* inner width of both windows */
#define MARGIN 12
#define FIELD 96                         /* left edge of what has a label */
static struct Window *win;
static struct Gadget *glist, *g_list, *g_free, *g_status, *g_extras, *g_size[MAXSYS], *g_on[MAXSYS], *g_files[MAXSYS];
static void *vi;
static struct TextAttr topaz8 = { (STRPTR)"topaz.font", 8, 0, 0 };
static struct List dlist;
static struct Node dnode[MAXVOL];
static int way, curd = -1, curv = -1;    /* the way, the disk, the system on a disk */
static int sized;                           /* the systems or sizes are the user's: not made anew for other extras */
static u32 top;                             /* of the windows' inside */
static char freetext[32], chosentext[40], filestext[MAXSYS][24];

static void set_attr(struct Window *w, struct Gadget *g, u32 tag, u32 val)
{
	struct TagItem tg[2] = { { tag, val }, { TAG_END, 0 } };
	if (w && g) GT_SetGadgetAttrsA(g, w, 0, tg);
}
static void show_status_win(void) { set_attr(win, g_status, GTTX_Text, (u32)status); }

/* the states of the systems that the extras are for: from the i-th on, the next one; 0 after the last */
static struct states *target(u32 i)
{
	if (way == WAY_EXTRAS) return i == 0 && curv >= 0 ? &vo[curv].st : 0;
	for (; i < (u32)nsys; i++) if (sy[i].on) return &sy[i].st;
	return 0;
}
static u32 after_target(u32 i) { if (way == WAY_DISK) while (i < (u32)nsys && !sy[i].on) i++; return i + 1; }
/* the extras that are not chosen at the start on one of them; those that are on all of them */
static u32 open_on(void) { u32 i, m = 0; struct states *s; for (i = 0; (s = target(i)) != 0; i = after_target(i)) m |= s->open; return m; }
static u32 in_on(void) { u32 i, m = ~0u; struct states *s; for (i = 0; (s = target(i)) != 0; i = after_target(i)) m &= s->in; return target(0) ? m : 0; }

static void chosen_text(char *buf)
{
	u32 a[3] = { (u32)chosen(), (u32)nex, 0 };
	int i;
	for (i = 0; i < nex; i++) if (ex[i].on) a[2] += ex[i].kb;
	fmt(buf, str[S_CHOSEN], a);
}

/* Free: what the chosen systems leave of the disk, or the chosen extras of the volume */
static void show_free(void)
{
	u32 k, used = 0, tot = curd >= 0 ? dk[curd].blocks / 2048 : 0;
	s32 left = 0;
	if (way == WAY_DISK) {
		for (k = 0; k < (u32)nsys; k++) if (sy[k].on) used += sy[k].size_mb;
		left = (s32)tot - (s32)(macboot ? first_block() / 2048 : 0) - (s32)used;
	} else if (curv >= 0) left = ((s32)vo[curv].free_kb - (s32)extras_kb(&vo[curv].st)) / 1024;
	{ u32 a[1] = { (u32)left }; fmt(freetext, str[S_MB], a); }
	set_attr(win, g_free, GTTX_Text, (u32)freetext);
}

static void show_all(void)
{
	u32 k;
	if (way == WAY_DISK) for (k = 0; k < (u32)nsys; k++) {
		u32 a[1] = { (sy[k].kb + extras_kb(&sy[k].st) + 1023) / 1024 };
		fmt(filestext[k], str[S_FILES], a);
		set_attr(win, g_on[k], GTCB_Checked, sy[k].on);
		set_attr(win, g_size[k], GTIN_Number, sy[k].size_mb);
		set_attr(win, g_files[k], GTTX_Text, (u32)filestext[k]);
	}
	chosen_text(chosentext);
	set_attr(win, g_extras, GTTX_Text, (u32)chosentext);
	show_free();
}

/* the extras and the sizes as they are at the start for the disk or the system chosen, but for what the user chose */
static void defaults(void)
{
	u32 open;
	int i;
	if (way == WAY_DISK && curd >= 0 && !sized) default_sizes(&dk[curd]);
	if (!picked) {
		choose_all(1);
		for (i = 0, open = open_on(); i < nex; i++) if (open >> i & 1) choose(i, 0);
		if (way == WAY_DISK && curd >= 0 && !sized) default_sizes(&dk[curd]);
	}
	show_all();
}

static struct Gadget *mk(u32 kind, struct Gadget *prev, struct NewGadget *ng, u32 tag1, u32 val1, u32 tag2, u32 val2)
{
	struct TagItem t[4] = { { tag1, val1 }, { tag2, val2 }, { TAG_IGNORE, 0 }, { TAG_END, 0 } };
	return CreateGadgetA(kind, prev, ng, t);
}
static void place(struct NewGadget *ng, u32 x, u32 y, u32 w, u32 h, const char *text, u32 flags, u32 id)
{
	ng->ng_LeftEdge = (WORD)x; ng->ng_TopEdge = (WORD)y; ng->ng_Width = (WORD)w; ng->ng_Height = (WORD)h;
	ng->ng_GadgetText = (UBYTE *)text; ng->ng_Flags = flags; ng->ng_GadgetID = (UWORD)id;
	ng->ng_TextAttr = &topaz8; ng->ng_VisualInfo = vi;
}

static void drain(void)
{
	struct IntuiMessage *m;
	while (win && (m = GT_GetIMsg(win->UserPort)) != 0) {
		u32 cl = m->Class;
		GT_ReplyIMsg(m);
		if (cl == IDCMP_REFRESHWINDOW) { GT_BeginRefresh(win); GT_EndRefresh(win, 1); }
	}
}

static void close_window(void)
{
	show_status = 0;
	if (win) CloseWindow(win);
	win = 0;
	FreeGadgets(glist); glist = 0;
	if (vi) FreeVisualInfo(vi);
	vi = 0;
}

static s32 request(const char *text, const char *gads, const u32 *args)
{
	struct EasyStruct es = { sizeof(struct EasyStruct), 0, (UBYTE *)str[S_TITLE], (UBYTE *)text, (UBYTE *)gads };
	return EasyRequestArgs(win, &es, 0, (APTR)args);
}

static void busy(int on)
{
	struct TagItem t[2] = { { WA_BusyPointer, (u32)on }, { TAG_END, 0 } };
	if (win) SetWindowPointerA(win, t);
}

/* top edge of the line with the extras: below the systems, the same in both ways */
static u32 extras_line(void) { return top + 78 + 16 * (u32)nsys + 2; }

/* the window's gadgets for the way chosen: the disks and the systems with their sizes, or the systems on the disks */
static int make_gadgets(void)
{
	struct NewGadget ng;
	struct Gadget *g;
	u32 k, y = extras_line(), n = way == WAY_DISK ? (u32)ndisk : (u32)nvol;
	zero(&ng, sizeof ng);
	g_list = g_free = g_status = g_extras = 0;
	dlist.lh_Head = (struct Node *)&dlist.lh_Tail; dlist.lh_Tail = 0; dlist.lh_TailPred = (struct Node *)&dlist.lh_Head;
	for (k = 0; k < n; k++) {
		dnode[k].ln_Name = way == WAY_DISK ? dk[k].line : vo[k].line;
		dnode[k].ln_Succ = (struct Node *)&dlist.lh_Tail; dnode[k].ln_Pred = dlist.lh_TailPred;
		dlist.lh_TailPred->ln_Succ = &dnode[k]; dlist.lh_TailPred = &dnode[k];
	}
	{
		static const char *labels[3];
		labels[0] = str[S_WAY_DISK]; labels[1] = str[S_WAY_EXTRAS]; labels[2] = 0;
		g = CreateContext(&glist);
		place(&ng, FIELD, top + 6, 200, 14, str[S_WAY], PLACETEXT_LEFT, G_WAY);
		g = mk(CYCLE_KIND, g, &ng, GTCY_Labels, (u32)labels, GTCY_Active, (u32)way);
	}
	place(&ng, FIELD, top + 26, WW - FIELD - MARGIN, way == WAY_DISK ? 44 : 44 + 16 * (u32)nsys, str[way == WAY_DISK ? S_DISK : S_SYSTEM], PLACETEXT_LEFT, G_DISK);
	{
		struct TagItem t[4] = { { GTLV_Labels, (u32)&dlist }, { GTLV_ShowSelected, 0 },
		                        { GTLV_Selected, (u32)(way == WAY_DISK ? curd : curv) }, { TAG_END, 0 } };
		g = g_list = CreateGadgetA(LISTVIEW_KIND, g, &ng, t);
	}
	for (k = 0; k < (u32)nsys && way == WAY_DISK; k++) {
		u32 l = top + 78 + 16 * k;
		place(&ng, MARGIN, l, 26, 11, sy[k].title, PLACETEXT_RIGHT, G_SYS + k);
		g = g_on[k] = mk(CHECKBOX_KIND, g, &ng, GTCB_Checked, sy[k].on, TAG_IGNORE, 0);
		place(&ng, 300, l - 1, 64, 14, str[S_SIZE], PLACETEXT_LEFT, G_SIZE + k);
		g = g_size[k] = mk(INTEGER_KIND, g, &ng, GTIN_Number, sy[k].size_mb, GTIN_MaxChars, 5);
		place(&ng, 372, l, WW - 372 - MARGIN, 12, 0, PLACETEXT_LEFT, 0);
		g = g_files[k] = mk(TEXT_KIND, g, &ng, GTTX_Text, (u32)filestext[k], TAG_IGNORE, 0);
	}
	place(&ng, FIELD, y + 1, 200, 12, str[S_EXTRASL], PLACETEXT_LEFT, 0);
	g = g_extras = mk(TEXT_KIND, g, &ng, GTTX_Text, (u32)chosentext, GTTX_Border, 1);
	place(&ng, WW - MARGIN - 110, y, 110, 14, str[S_CHOOSE], PLACETEXT_IN, G_CHOOSE);
	g = mk(BUTTON_KIND, g, &ng, TAG_IGNORE, 0, TAG_IGNORE, 0);
	place(&ng, FIELD, y + 18, 200, 12, str[S_FREE], PLACETEXT_LEFT, G_FREE);
	g = g_free = mk(TEXT_KIND, g, &ng, GTTX_Text, (u32)freetext, GTTX_Border, 1);
	place(&ng, FIELD, y + 34, WW - FIELD - MARGIN, 12, str[S_STATUS], PLACETEXT_LEFT, G_STATUS);
	g = g_status = mk(TEXT_KIND, g, &ng, GTTX_Text, (u32)status, GTTX_Border, 1);
	place(&ng, MARGIN, y + 54, 110, 14, str[S_INSTALL], PLACETEXT_IN, G_GO);
	g = mk(BUTTON_KIND, g, &ng, TAG_IGNORE, 0, TAG_IGNORE, 0);
	place(&ng, WW - MARGIN - 110, y + 54, 110, 14, str[S_CANCEL], PLACETEXT_IN, G_CANCEL);
	g = mk(BUTTON_KIND, g, &ng, TAG_IGNORE, 0, TAG_IGNORE, 0);
	return g ? 0 : -1;
}

/* the gadgets of the way chosen in the open window, in place of the other's */
static int fill_window(void)
{
	if (glist) {
		RemoveGList(win, glist);
		drain();                                 /* no message of a gadget that is gone */
		FreeGadgets(glist); glist = 0;
		EraseRect(win->RPort, win->BorderLeft, win->BorderTop, win->Width - win->BorderRight - 1, win->Height - win->BorderBottom - 1);
	}
	if (make_gadgets()) return -1;
	AddGList(win, glist);
	RefreshGList(glist, win);
	GT_RefreshWindow(win, 0);
	return 0;
}

/* a window of that inner height in the middle of the Workbench screen */
static struct Window *open_at(struct Screen *scr, const char *title, u32 height, struct Gadget *gl, u32 idcmp)
{
	u32 h = top + height + scr->WBorBottom;
	struct TagItem wt[] = {
		{ WA_Title, (u32)title }, { gl ? WA_Gadgets : TAG_IGNORE, (u32)gl }, { WA_InnerWidth, WW },
		{ WA_Height, h }, { WA_Left, (scr->Width - WW - 8) / 2 }, { WA_Top, scr->Height > (s32)h ? (scr->Height - h) / 2 : 0 },
		{ WA_DragBar, 1 }, { WA_DepthGadget, 1 }, { WA_CloseGadget, 1 }, { WA_Activate, 1 },
		{ WA_PubScreen, (u32)scr }, { WA_SimpleRefresh, 1 }, { WA_IDCMP, IDCMP_CLOSEWINDOW | IDCMP_REFRESHWINDOW | idcmp }, { TAG_END, 0 } };
	return OpenWindowTagList(0, wt);
}

static int open_window(void)
{
	struct Screen *scr = LockPubScreen(0);
	u32 k;
	if (!scr) return -1;
	vi = GetVisualInfoA(scr, 0);
	top = (u32)scr->WBorTop + scr->Font->ta_YSize + 1;
	if (ndisk) curd = 0;
	set_status(S_READY, 0);
	win = open_at(scr, str[S_TITLE], extras_line() - top + 74, 0, LISTVIEWIDCMP | CYCLEIDCMP | CHECKBOXIDCMP | INTEGERIDCMP | BUTTONIDCMP);
	UnlockPubScreen(0, scr);
	if (!win || !vi || fill_window()) { close_window(); return -1; }
	show_status = show_status_win;
	busy(1);
	for (k = 0; k < (u32)nsys; k++) if (find_dev(sy[k].start, cdmask, sy[k].dev)) read_states(sy[k].dev, sy[k].title, &sy[k].st);
	defaults();
	set_status(S_READY, 0);
	busy(0);
	drain();
	return 0;
}

/* ---- the extras' window: a checkbox each, with its KB and whether it is installed; what the last one touched is for */
static char about[2][WW / 8];
static struct Gadget *x_on[MAXEX], *x_about[2], *x_chosen;
static struct Window *xwin;

static void show_about(int i)
{
	static char t[256];
	u32 n, k, a[2];
	const char *s = i < 0 ? "" : open_on() >> i & 1 ? ex[i].why : ex[i].text;
	if (i >= 0 && ex[i].need >= 0) { a[0] = (u32)s; a[1] = (u32)ex[ex[i].need].title; fmt(t, str[S_NEEDS], a); }
	else scpy(t, s, sizeof t);
	wrap(t, (WW - 2 * MARGIN) / 8 - 1);
	for (n = 0; t[n] && t[n] != '\n'; n++) ;
	k = t[n] ? n + 1 : n;
	t[n] = 0;
	scpy(about[0], t, sizeof about[0]); scpy(about[1], t + k, sizeof about[1]);
	for (k = 0; k < 2; k++) set_attr(xwin, x_about[k], GTTX_Text, (u32)about[k]);
}
static void show_choice(void)
{
	static char t[40];
	int i;
	for (i = 0; i < nex; i++) set_attr(xwin, x_on[i], GTCB_Checked, (u32)ex[i].on);
	chosen_text(t);
	set_attr(xwin, x_chosen, GTTX_Text, (u32)t);
}

/* 1: the choice was changed, 0: it was not, -1: no window */
static int extras_window(void)
{
	static char kb[MAXEX][12];
	static const struct { int text, id; } button[4] = { { S_USE, G_USE }, { S_ALL, G_ALL }, { S_NONE, G_NONE }, { S_CANCEL, G_CANCEL } };
	struct Screen *scr;
	struct NewGadget ng;
	struct Gadget *gl = 0, *g;
	u32 y, in = in_on(), open = open_on();
	int i, first = 0, was[MAXEX], changed = 0, done = 0;
	if (!(scr = LockPubScreen(0))) return -1;
	zero(&ng, sizeof ng);
	g = CreateContext(&gl);
	for (i = 0; i < nex; i++) {
		u32 a[1] = { ex[i].kb };
		was[i] = ex[i].on;
		y = top + 6 + 13 * (u32)i;
		place(&ng, MARGIN, y, 26, 11, ex[i].title, PLACETEXT_RIGHT, G_EXTRA + (u32)i);
		g = x_on[i] = mk(CHECKBOX_KIND, g, &ng, GTCB_Checked, (u32)ex[i].on, TAG_IGNORE, 0);
		fmt(kb[i], str[S_KB], a);
		place(&ng, 352, y, 72, 11, 0, PLACETEXT_LEFT, 0);
		g = mk(TEXT_KIND, g, &ng, GTTX_Text, (u32)kb[i], TAG_IGNORE, 0);
		place(&ng, 432, y, WW - 432 - MARGIN, 11, 0, PLACETEXT_LEFT, 0);
		if (in >> i & 1) g = mk(TEXT_KIND, g, &ng, GTTX_Text, (u32)str[S_IN], TAG_IGNORE, 0);
	}
	y = top + 6 + 13 * (u32)nex + 6;
	for (i = 0; i < 2; i++) {
		place(&ng, MARGIN, y + 10 * (u32)i, WW - 2 * MARGIN, 10, 0, PLACETEXT_LEFT, 0);
		g = x_about[i] = mk(TEXT_KIND, g, &ng, GTTX_Text, (u32)about[i], TAG_IGNORE, 0);
	}
	place(&ng, FIELD, y + 26, 200, 12, str[S_EXTRASL], PLACETEXT_LEFT, 0);
	g = x_chosen = mk(TEXT_KIND, g, &ng, GTTX_Text, (u32)"", GTTX_Border, 1);
	for (i = 0; i < 4; i++) {
		place(&ng, MARGIN + (u32)i * (WW - 2 * MARGIN - 110) / 3, y + 46, 110, 14, str[button[i].text], PLACETEXT_IN, (u32)button[i].id);
		g = mk(BUTTON_KIND, g, &ng, TAG_IGNORE, 0, TAG_IGNORE, 0);
	}
	if (g) xwin = open_at(scr, str[S_WINEXTRAS], y + 66 - top, gl, CHECKBOXIDCMP | BUTTONIDCMP);
	UnlockPubScreen(0, scr);
	if (!xwin) { FreeGadgets(gl); return -1; }
	GT_RefreshWindow(xwin, 0);
	for (i = 0; i < nex; i++) if (open >> i & 1) { first = i; break; }      /* why one is not chosen at the start */
	show_about(first);
	show_choice();
	busy(1);
	while (!done) {
		struct IntuiMessage *m;
		Wait(1u << xwin->UserPort->mp_SigBit | 1u << win->UserPort->mp_SigBit);
		drain();                                 /* the first window is redrawn, and takes nothing else */
		while (!done && (m = GT_GetIMsg(xwin->UserPort)) != 0) {
			u32 cl = m->Class, id;
			struct Gadget *gad = (struct Gadget *)m->IAddress;
			GT_ReplyIMsg(m);
			if (cl == IDCMP_CLOSEWINDOW) done = -1;
			else if (cl == IDCMP_REFRESHWINDOW) { GT_BeginRefresh(xwin); GT_EndRefresh(xwin, 1); }
			else if (cl == IDCMP_GADGETUP) {
				id = gad->GadgetID;
				if (id >= G_EXTRA) { choose((int)id - G_EXTRA, (gad->Flags & GFLG_SELECTED) ? 1 : 0); show_about((int)id - G_EXTRA); show_choice(); }
				else if (id == G_ALL || id == G_NONE) { choose_all(id == G_ALL); show_choice(); }
				else done = id == G_USE ? 1 : -1;
			}
		}
	}
	CloseWindow(xwin);
	xwin = 0;
	FreeGadgets(gl);
	for (i = 0; i < nex; i++) {
		if (done < 0) ex[i].on = was[i];
		else if (ex[i].on != was[i]) changed = 1;
	}
	busy(0);
	drain();
	return changed;
}

/* the system chosen on a disk: its extras' states */
static void pick_volume(int i)
{
	curv = i < nvol ? i : -1;
	if (curv >= 0) {
		busy(1);
		read_states(vo[curv].dev, vo[curv].name, &vo[curv].st);
		busy(0);
	}
	set_status(S_READY, 0);
	defaults();
}

static int change_way(int to)
{
	way = to; picked = 0; sized = 0; curv = -1;
	if (way == WAY_EXTRAS) { busy(1); scan_volumes(); busy(0); curv = nvol ? 0 : -1; }
	if (fill_window()) return -1;
	if (way == WAY_EXTRAS) pick_volume(0);
	else defaults();
	return 0;
}

/* Install...: 1 when the program is done, 0 when the window stays, with *rc for the program */
static int go(int *rc)
{
	u32 a[3];
	int r;
	if (way == WAY_DISK ? curd < 0 : curv < 0) { fail(-1, way == WAY_DISK ? S_R_NODISK : S_R_NOSYS); request(reason, str[S_OK], 0); return 0; }
	if (way == WAY_DISK) { a[0] = (u32)dk[curd].id; a[1] = (u32)dk[curd].name; }
	else {
		if (!chosen()) { fail_on(vo[curv].name, S_R_NOEXTRA, 0, 0); request(reason, str[S_OK], 0); return 0; }
		a[0] = (u32)vo[curv].name; a[1] = (u32)vo[curv].dev;
	}
	if (request(str[way == WAY_DISK ? S_ERASE : S_ASK], str[S_GADS_ERASE], a) != 1) return 0;
	busy(1);
	r = way == WAY_DISK ? install(&dk[curd]) : install_extras(&vo[curv]);
	busy(0);
	drain();
	if (r) { set_status(S_READY, 0); *rc = -1; request(reason, str[S_OK], 0); return 0; }
	*rc = 0;
	if (slen(report)) report[slen(report) - 1] = 0;                    /* its last line end */
	wrap(report, 60);
	a[1] = (u32)report;
	if (way == WAY_DISK) {
		if (request(str[S_FINISHED], str[S_GADS_FINISHED], a) == 1) { Delay(100); ColdReboot(); }
		return 1;
	}
	a[0] = (u32)report;
	if (request(str[S_ADDED], str[S_GADS_ADDED], a) == 1) { Delay(100); ColdReboot(); }
	{
		char dev[8];                             /* the same system again, with its free room and states now */
		int i;
		scpy(dev, vo[curv].dev, sizeof dev);
		busy(1); scan_volumes(); busy(0);
		for (i = 0; i < nvol && !same(vo[i].dev, dev); i++) ;
		curv = i < nvol ? i : nvol ? 0 : -1;
		if (fill_window()) return 1;
		pick_volume(curv < 0 ? 0 : curv);
	}
	return 0;
}

/* the window: returns 0 when installed (and not restarted) or cancelled after it, 1 cancelled, -1 failed */
static int run_window(void)
{
	int rc = 1, done = 0;
	if (open_window()) { fail(-1, S_R_LIBS); return -1; }
	while (!done) {
		struct IntuiMessage *m;
		WaitPort(win->UserPort);
		while (!done && (m = GT_GetIMsg(win->UserPort)) != 0) {
			u32 cl = m->Class, code = m->Code, id;
			struct Gadget *gad = (struct Gadget *)m->IAddress;
			GT_ReplyIMsg(m);
			if (cl == IDCMP_CLOSEWINDOW) done = 1;
			else if (cl == IDCMP_REFRESHWINDOW) { GT_BeginRefresh(win); GT_EndRefresh(win, 1); }
			if (cl != IDCMP_GADGETUP) continue;
			id = gad->GadgetID;
			if (id == G_WAY) { if ((int)code != way && change_way((int)code)) { fail(-1, S_R_LIBS); rc = -1; done = 1; } }
			else if (id == G_DISK && way == WAY_DISK) { curd = (int)code; sized = 0; defaults(); }
			else if (id == G_DISK) pick_volume((int)code);
			else if (id >= G_SYS && id < G_SYS + MAXSYS) { sy[id - G_SYS].on = (gad->Flags & GFLG_SELECTED) ? 1 : 0; sized = 1; defaults(); }
			else if (id >= G_SIZE && id < G_SIZE + MAXSYS) { sy[id - G_SIZE].size_mb = (u32)((struct StringInfo *)gad->SpecialInfo)->LongInt; sized = 1; show_free(); }
			else if (id == G_CHOOSE) {
				if (!nex) { fail(-1, way == WAY_EXTRAS && curv < 0 ? S_R_NOSYS : S_R_EXTRAS); request(reason, str[S_OK], 0); }
				else if (extras_window() > 0) { picked = 1; defaults(); }
			}
			else if (id == G_CANCEL) done = 1;
			else if (id == G_GO) done = go(&rc);
		}
	}
	close_window();
	return rc;
}

/* SYSTEMS=1,3 SIZES=200,800: numbers separated by commas into v[0..n) */
static int numlist(const char *s, u32 *v, int max)
{
	int n = 0;
	while (s && *s) {
		const char *p = s;
		u32 x = num(&p);
		if (p == s || n >= max) return -1;
		v[n++] = x;
		s = *p == ',' ? p + 1 : p;
		if (*p && *p != ',') return -1;
	}
	return n;
}

static void put_text(const char *s) { if (Output()) PutStr(s); }
static void say(const char *s) { put_text(s); put_text("\n"); }
static void say_status(void) { say(status); }

/* EXTRAS=1,3, ALL or NONE, for the extras that read_states found; -1: not understood */
static int choose_list(const char *s)
{
	u32 v[MAXEX];
	int n, k;
	choose_all(0);
	if (!s || same(s, str[S_NONE])) return 0;
	if (same(s, str[S_ALL])) { choose_all(1); return 0; }
	if ((n = numlist(s, v, MAXEX)) <= 0) return -1;
	for (k = 0; k < n; k++) {
		if (v[k] < 1 || v[k] > (u32)nex) return -1;
		choose((int)v[k] - 1, 1);
	}
	return 0;
}

/* the system on a disk that TO names, by its device or, when only one has it, its volume name, with or without the colon */
static struct vol *find_volume(const char *to)
{
	struct vol *hit = 0;
	char name[32];
	u32 n;
	int k;
	scpy(name, to, sizeof name);
	if ((n = slen(name)) && name[n - 1] == ':') name[n - 1] = 0;
	scan_volumes();
	for (k = 0; k < nvol; k++) if (same(vo[k].dev, name)) return &vo[k];
	for (k = 0; k < nvol; k++) if (same(vo[k].name, name)) { if (hit) return 0; hit = &vo[k]; }
	return hit;
}

/* the Shell's forms, av as in S_TEMPLATE: 0 installed, 10 without some extras, 20 not (reason) */
static s32 shell(const u32 *av)
{
	const char *list = (const char *)av[4];
	show_status = say_status;
	show_output = put_text;
	if (av[5]) {
		struct vol *v;
		if (av[0] || av[1] || av[2] || !list) { fail(-1, S_R_ARGS); return 20; }
		if (!(v = find_volume((const char *)av[5]))) { fail(-1, S_R_VOLUME); return 20; }
		if (read_states(v->dev, v->name, &v->st)) { fail_on(v->name, S_R_EXTRAS, 0, 0); return 20; }
		if (choose_list(list)) { fail(-1, S_R_ARGS); return 20; }
		if (install_extras(v)) return 20;
	} else {
		u32 v[MAXSYS], sz[MAXSYS];
		struct disk *d = 0;
		s32 k, i, n;
		if (!av[0]) { fail(-1, S_R_ARGS); return 20; }
		for (k = 0; k < ndisk; k++) if (dk[k].id == *(s32 *)av[0]) d = &dk[k];
		if (!d) { fail(-1, S_R_NODISK); return 20; }
		n = numlist((const char *)av[1], v, MAXSYS);
		i = av[2] ? numlist((const char *)av[2], sz, MAXSYS) : 0;
		if (n <= 0 || (av[2] && i != n)) { fail(-1, S_R_ARGS); return 20; }
		for (k = 0; k < n; k++) if (v[k] < 1 || v[k] > (u32)nsys) { fail(-1, S_R_ARGS); return 20; }
		if (list && !same(list, str[S_NONE])) for (k = 0; k < n; k++) {
			struct sys *s = &sy[v[k] - 1];
			if (!find_dev(s->start, cdmask, s->dev)) { fail((int)v[k] - 1, S_R_SOURCE); return 20; }
			if (read_states(s->dev, s->title, &s->st)) { fail((int)v[k] - 1, S_R_EXTRAS); return 20; }
		}
		if (choose_list(list)) { fail(-1, S_R_ARGS); return 20; }
		default_sizes(d);
		for (k = 0; k < nsys; k++) sy[k].on = 0;
		for (k = 0; k < n; k++) {
			sy[v[k] - 1].on = 1;
			if (av[2]) sy[v[k] - 1].size_mb = sz[k];
		}
		if (install(d)) return 20;
	}
	if (lacking) return 10;
	if (av[3]) { Delay(100); ColdReboot(); }
	return 0;
}

s32 inst_main(char *args, u32 len)
{
	struct Process *me;
	struct WBStartup *wbm = 0;
	s32 rc = 20;
	(void)args; (void)len;
	SysBase = *(void **)4;
	me = FindTask(0);
	if (!me->pr_CLI) { WaitPort(&me->pr_MsgPort); wbm = GetMsg(&me->pr_MsgPort); }
	DOSBase = OpenLibrary("dos.library", 37);
	IntuitionBase = OpenLibrary("intuition.library", 39);
	GadToolsBase = OpenLibrary("gadtools.library", 39);
	GfxBase = OpenLibrary("graphics.library", 39);
	if (!DOSBase) goto out;
	if (read_systems()) { fail(-1, S_R_SYSTEMS); goto report; }
	if (read_macboot()) { fail(-1, S_R_MACBOOT); goto report; }
	scan_disks();
	if (!wbm) {
		u32 av[6] = { 0, 0, 0, 0, 0, 0 };
		void *ra = ReadArgs(str[S_TEMPLATE], av, 0);
		if (ra && (av[0] || av[4] || av[5])) {
			rc = shell(av);
			FreeArgs(ra);
			if (rc == 20) goto report;
			goto out;
		}
		if (ra) FreeArgs(ra);
	}
	if (!IntuitionBase || !GadToolsBase || !GfxBase) { fail(-1, S_R_LIBS); goto report; }
	if (!ndisk) { scpy(reason, str[S_NODISKS], sizeof reason); request(reason, str[S_OK], 0); goto out; }
	{
		int r = run_window();
		rc = r < 0 ? 20 : 0;
		goto out;
	}
report:
	if (wbm && IntuitionBase) request(reason, str[S_OK], 0);
	else say(reason);
out:
	if (macboot) FreeVec(macboot);
	if (io) DeleteIORequest(io);
	if (port) DeleteMsgPort(port);
	if (ExpansionBase) CloseLibrary(ExpansionBase);
	if (GfxBase) CloseLibrary(GfxBase);
	if (GadToolsBase) CloseLibrary(GadToolsBase);
	if (IntuitionBase) CloseLibrary(IntuitionBase);
	if (DOSBase) CloseLibrary(DOSBase);
	if (wbm) { Forbid(); ReplyMsg(wbm); }
	return rc;
}
