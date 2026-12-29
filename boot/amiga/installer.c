/* Install: the installer of the install CD (mkcd.py). It partitions hard drives the way mkimage.py builds a boot disk
 * (the Mac part: driver descriptor map, partition map, driver, HFS boot volume, payload), adds one AOS31_FFS
 * partition per Workbench or Work partition chosen and one Apple_HFS partition per Mac volume, formats each with FFS or
 * HFS (machfs.c), copies a release of Workbench from its
 * partition on the CD with Copy ALL CLONE QUIET (names, dates, protection bits, comments), and leaves the drive bootable:
 * the Mac ROM loads its driver and boot blocks, and the first AmigaDOS partition boots (macscsi.device, cart/scsi.c).
 *
 * Files (the install system, SYS:): Install/Mac Boot (the Mac part without the zeros of the save states' slot files,
 * which a table in its block 63 names: mkcd.py leave_out, read_runs below), Install/Systems (one line per release:
 * first block on the CD, blocks, KB in files, volume name, TAB, title).
 * Workbench (or a Shell without arguments): a window that goes step by step: Hard Drives, Partitions, Compatibility, Summary,
 * the progress, the result. Nothing is written before the last Proceed ("window" below).
 * Shell: Install <ID>[,<ID>...] SYSTEMS=<list>[/<list>...] [SIZES=<list>[/<list>...]] [EXTRAS=<list>[/<list>...]] [START=<n>] [RESTART]
 *        Install TO=<device or volume> EXTRAS=<list> [RESTART]
 *        Install FORMAT=<ID> AS=AMIGA|MAC NAME=<name> [SIZE=<MB>] [RESTART]
 *   ID: SCSI IDs of the drives that are partitioned anew; SYSTEMS: for each of them, divided by "/", its partitions: line numbers
 *   of Install/Systems (1 = the first), 0 a Work partition, M a Mac volume; SIZES: their MB in the same order (default as in the window);
 *   EXTRAS: a list is <n>[,<n>...], line numbers of Install/Extras/List, the ones these need and the essential ones with them, or ALL,
 *   RECOMMENDED (the window's choice at the start) or NONE (the essential ones alone; default): one list for all Workbench
 *   partitions, or one for each in the order of SYSTEMS; START: the number in SYSTEMS of the boot partition (default: the first
 *   Workbench partition of each drive);
 *   TO: a Workbench partition that gets the extras, nothing partitioned or formatted; FORMAT: one drive partitioned anew with a single
 *   volume, Work (AMIGA) or Mac, of SIZE MB (default: all there is); RESTART: ColdReboot when done
 *   and nothing is missing. Return code 0, 10 (extras not installed, named in the output), 20.
 * Extras: the command Install/InstallExtras (extras.c) describes them for a partition (LIST) and puts them on it. What an
 * extra is, when it counts as installed and what it needs is told by LIST's lines only.
 * Partitions: from the first 1 MB boundary after the Mac part, each a whole number of MB, anywhere on the drive and none
 * larger than 4 GB (FFS of Kickstart 3.1 addresses bytes with 32 bits; one that ends past the drive's first 4 GB is on a
 * unit of its own, ../partunit.h). A drive with Mac volumes only does not boot: it gets the partition map and
 * the Mac disk driver alone, and its volumes start at 1 MB. A Mac volume's unit of macscsi.device is made when the port starts
 * (cart/scsi.c add_macpart), so AmigaOS has it after a restart. The source partitions are found among the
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
#include <intuition/screens.h>
#include <intuition/gadgetclass.h>
#include <graphics/rastport.h>
#include <graphics/text.h>
#include <devices/inputevent.h>
#include <libraries/gadtools.h>
#include <workbench/startup.h>
#include <utility/tagitem.h>
#include "machfs.h"
#include "../partunit.h"

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef int s32;
typedef signed char s8;
typedef unsigned long long set;        /* a bit per extra */
#define ADNF_STARTPROC 1        /* libraries/expansion.h */

/* ---- strings ---- */
enum {
	S_TITLE, S_PROCEED, S_BACK, S_HELP, S_ABORT, S_GO, S_RESTART, S_CONTINUE, S_NEW, S_DELETE, S_WHOLE, S_FIT,
	S_ALL, S_NONE, S_RECOMMENDED, S_VOLNAME, S_SIZE, S_OK, S_H_START, S_H_DISKS, S_H_PARTS, S_H_COMPAT, S_H_SUMMARY,
	S_WAY_DISK, S_WAY_ADD, S_P_NOVOL, S_NOTYET, S_NOERASE, S_FRESH, S_KEPT, S_DISKLINE, S_DISKLINE2, S_STATEMB, S_IDMB,
	S_MBWRONG, S_NUMBER, S_NUMBERED, S_NUMBEREDSYS, S_NAMEN, S_WORK, S_EMPTY, S_UNREAD, S_NONAME, S_BADNAME, S_TWICE,
	S_MB, S_KB, S_LEAST, S_MOST, S_NOROOM, S_B_MAC, S_B_FREE, S_B_KEPT, S_LARGE, S_NOWON, S_ANEW, S_I_USED, S_I_EMPTY,
	S_LEFT, S_LEFTBOOT, S_LEFTBOOTON, S_STARTSIT, S_STARTSON, S_NOSTART, S_P_NODISK, S_P_NOVOLUME, S_P_SIZE, S_P_WRONG,
	S_P_FULL, S_P_NOLIST, S_ALLSYS, S_STAR, S_SOME, S_IN, S_NEEDS, S_ALWAYS, S_LACKS, S_NODISKS, S_X_START1, S_X_START2,
	S_X_DISKS1, S_X_DISKS2, S_X_PARTS1, S_X_PARTS2, S_X_PARTS3, S_X_PARTS4, S_X_COMP1, S_X_COMP2, S_X_COMP3, S_X_SUM1,
	S_X_KEYS, S_T_KEEP, S_T_ERASE, S_T_SYS, S_T_EMPTY, S_T_ALLX, S_T_RECX, S_T_ESSX, S_T_SOMEX, S_T_WITHOUT, S_T_ONLY,
	S_T_KEPT, S_T_DISK, S_W_STEP, S_W_PERCENT, S_W_FULL, S_W_NOW, S_W_IN, S_W_MADE, S_W_LACKS, S_PART, S_FORMAT, S_COPY, S_READING,
	S_ADDING, S_DONE, S_NOT, S_R_NODISK, S_R_NOSYS, S_R_TOOBIG, S_R_MACBOOT, S_R_SYSTEMS, S_R_WRITE, S_R_MOUNT,
	S_R_FORMAT, S_R_COPY, S_R_SOURCE, S_R_LIBS, S_R_MEM, S_R_ARGS, S_R_SMALL, S_R_EXTRAS, S_R_NOEXTRA, S_R_FULL,
	S_R_VOLUME, S_E_X, S_E_XOF, S_E_ADDED, S_E_ADDEDOF, S_E_EMPTY, S_E_WHY, S_E_NOTREACHED, S_E_NOTHING, S_E_BOOT,
	S_E_CD, S_WORKER, S_TEMPLATE, S_ARG_ALL, S_ARG_NONE, S_ARG_REC, S_COPYCMD, S_NIL, S_MACBOOT, S_SYSTEMS, S_MACSCSI,
	S_INSTNAME, S_DEVNAME, S_LISTCMD, S_PUTCMD, S_OUT, S_STARTUP, S_COLON, S_XINSTALLED, S_XOPEN, S_XDID, S_XSAME,
	S_XNOT, S_XNOTE, S_MAC, S_MACDATA, S_I_MAC, S_T_MAC, S_E_MAC, S_E_READONLY, S_LONG, S_BADCHAR, S_U_SEL, S_U_KIND, S_U_NOMEDIUM,
	S_U_BLOCK, S_U_SMALL, S_U_PROT, S_U_RUNS, S_NOTF, S_DONEF, S_HDID, S_R_NOTFOUND, S_R_FORMATARGS, S_ARG_AMIGA, S_ARG_MAC, S_MACENTRY, S_MACCTL, S_MACCTLW, S_HIDDEN, S_BACKDROP, S_L_ESSENTIAL, S_L_RECOMMENDED, S_L_NETWORK, S_DAYNA, S_L_TOOLBOX, S_BLUESCSI, S_LISTSEP, S_DOTS,
	S_BLANKS, S_D_EMPTY, S_D_PARTS, S_D_AMIGA, S_D_DATA, S_D_NONAME, S_D_UNREAD, S_BOOTVOL, S_T_PAY, S_T_HFS, S_COUNT
};
static const char *const str[S_COUNT] = {
	[S_TITLE] = "Install",
	[S_PROCEED] = "_Proceed",
	[S_BACK] = "_Back",
	[S_HELP] = "_Help...",
	[S_ABORT] = "_Abort Install",
	[S_GO] = "_Proceed With Install",
	[S_RESTART] = "_Restart",
	[S_CONTINUE] = "_Continue",
	[S_NEW] = "_New Partition",
	[S_DELETE] = "_Delete Partition",
	[S_WHOLE] = "_Use Entire Drive",
	[S_FIT] = "_Fit Sizes",
	[S_ALL] = "A_ll",
	[S_NONE] = "N_one",
	[S_RECOMMENDED] = "_Recommended",
	[S_VOLNAME] = "Na_me:",
	[S_SIZE] = "Si_ze (MB):",
	[S_OK] = "Continue",
	[S_H_START] = "Installation",
	[S_H_DISKS] = "Hard Drives (marked: partitioned anew)",
	[S_H_PARTS] = "Partitions (marked: boot partition)",
	[S_H_COMPAT] = "Compatibility (* recommended)",
	[S_H_SUMMARY] = "Summary",
	[S_WAY_DISK] = "Install Workbench",
	[S_WAY_ADD] = "Add Compatibility",
	[S_P_NOVOL] = "No Workbench partition on the hard drives",
	[S_NOTYET] = "Nothing is written before Proceed With Install",
	[S_NOERASE] = "Nothing is erased",
	[S_FRESH] = "Partitioned anew",
	[S_KEPT] = "Kept",
	[S_DISKLINE] = "ID %ld: %s (%s)",
	[S_DISKLINE2] = "ID %ld: %s",
	[S_STATEMB] = "%s  %ld MB",
	[S_IDMB] = "ID %ld  %ld MB",
	[S_MBWRONG] = "%ld MB, %s",
	[S_NUMBER] = "%ld",
	[S_NUMBERED] = "%ld %s",
	[S_NUMBEREDSYS] = "%ld %s (%s)",
	[S_NAMEN] = "%s_%ld",
	[S_WORK] = "Work",
	[S_EMPTY] = "Work (empty)",
	[S_MAC] = "Macintosh",
	[S_MACDATA] = "Macintosh (HFS)",
	[S_LONG] = "name longer than 27 characters",
	[S_BADCHAR] = "character unknown to Mac OS",
	[S_U_SEL] = "Not usable: ID %ld (%s)",
	[S_U_KIND] = "not a hard drive",
	[S_U_NOMEDIUM] = "no medium",
	[S_U_BLOCK] = "blocks of %ld bytes, not 512",
	[S_U_SMALL] = "smaller than 32 MB",
	[S_U_PROT] = "write-protected",
	[S_U_RUNS] = "holds the running Workbench",
	[S_HDID] = "ID %ld",
	[S_UNREAD] = "not readable",
	[S_NONAME] = "no name",
	[S_BADNAME] = "\":\" or \"/\" in the name",
	[S_TWICE] = "name used twice",
	[S_MB] = "%ld MB",
	[S_KB] = "%ld KB",
	[S_LEAST] = "at least %ld MB",
	[S_LARGE] = "at most %ld MB",
	[S_MOST] = "%ld MB too much",
	[S_NOROOM] = "no room for it",
	[S_B_MAC] = "Macintosh part",
	[S_B_FREE] = "Unused",
	[S_B_KEPT] = "Kept",
	[S_NOWON] = "On ID %ld, %s:",
	[S_ANEW] = "Hard drives partitioned anew: %ld, kept: %ld",
	[S_I_USED] = "%ld %s: %ld MB, %ld MB in use",
	[S_I_EMPTY] = "%ld %s: %ld MB, empty",
	[S_I_MAC] = "%ld %s: %ld MB, Macintosh volume, empty",
	[S_LEFT] = "%ld MB free",
	[S_LEFTBOOT] = "%ld MB unused on ID %ld. Boot partition: %s",
	[S_LEFTBOOTON] = "%ld MB unused on ID %ld. Boot partition: %s. Startup disk: ID %ld",
	[S_STARTSIT] = "Boot partition: %s",
	[S_STARTSON] = "Boot partition: %s. Startup disk: ID %ld",
	[S_NOSTART] = "No Workbench partition: the hard drives do not boot",
	[S_P_NODISK] = "No hard drive marked",
	[S_P_NOVOLUME] = "No partition on the hard drive with ID %ld",
	[S_P_SIZE] = "%ld %s: %s, for %ld MB of files",
	[S_P_WRONG] = "%ld %s: %s",
	[S_P_FULL] = "Not enough room: %ld KB free, %ld KB needed",
	[S_P_NOLIST] = "Compatibility of %s not read",
	[S_ALLSYS] = "All Workbench Partitions",
	[S_STAR] = "*",
	[S_SOME] = "some",
	[S_IN] = "installed",
	[S_NEEDS] = "%s. Needs: %s",
	[S_ALWAYS] = "%s. Always installed",
	[S_LACKS] = "%s. %s",
	[S_NODISKS] = "Not found: a hard drive (macscsi.device units 0-6)",
	[S_X_START1] = "Install Workbench: one or more hard drives are partitioned anew, and everything on them is erased. Contents of a partition: a release of Workbench from this CD, or an empty Work or Macintosh volume.",
	[S_X_START2] = "Add Compatibility: additions are installed on an existing Workbench partition. Nothing is erased.",
	[S_X_DISKS1] = "Marked hard drives are partitioned anew, and everything on them is erased. Nothing is written to the others.",
	[S_X_DISKS2] = "Lower list: contents of the selected hard drive. A hard drive that cannot be used is listed with the reason.",
	[S_X_PARTS1] = "Contents, on the right, apply to the selected partition. Workbench: system files, one entry for each release on this CD. Work: data. Macintosh: data, shared with Mac OS; the volume can be used after the restart, and the Workbench partitions installed with it write to Macintosh volumes.",
	[S_X_PARTS2] = "Bar: the hard drive of the selected partition; the filled strip is the part in use. The right edge of a partition can be dragged: it takes unused space first, then space of the partition beside it. New Partition: a further Work partition. Use Entire Drive: equal parts for all partitions. Fit Sizes: corrects sizes that are too small, and takes what is too much from Work.",
	[S_X_PARTS3] = "Mark in the list: the boot partition, which becomes the first partition of its hard drive. Each hard drive with a Workbench partition boots on its own; the Startup Disk control panel of the Macintosh sets which one.",
	[S_X_PARTS4] = "A partition has at most 4 GB (4095 MB). A larger hard drive takes several partitions.",
	[S_X_COMP1] = "Additions are chosen for one Workbench partition or for all of them. Essential additions are always installed. \"some\" marks an addition chosen for a part of the partitions.",
	[S_X_COMP2] = "Each addition can be installed alone, also later. The text below the lists names what is missing for the selected one.",
	[S_X_COMP3] = "All, None and Recommended apply to the selection on the left.",
	[S_X_SUM1] = "Proceed With Install erases the hard drives listed and installs. Nothing is written before.",
	[S_X_KEYS] = "Keys: underlined letters: gadgets. Cursor up, down: line. Cursor left, right: list. Space bar: mark.",
	[S_T_KEEP] = "Compatibility for %s (ID %ld, %ld MB). Nothing is erased.",
	[S_T_ERASE] = "ID %ld, %ld MB, is erased (%s) and gets:",
	[S_T_SYS] = "%s: %ld MB",
	[S_T_EMPTY] = "%s: %ld MB, empty",
	[S_T_MAC] = "%s: %ld MB, Macintosh volume, empty",
	[S_T_ALLX] = "All %ld additions",
	[S_T_RECX] = "The %ld recommended additions",
	[S_T_ESSX] = "The %ld essential additions",
	[S_T_SOMEX] = "%ld of %ld additions",
	[S_T_WITHOUT] = "%s, without %s",
	[S_T_ONLY] = "%s: %s",
	[S_T_KEPT] = "Kept:",
	[S_T_DISK] = "ID %ld, %ld MB: %s",
	[S_W_STEP] = "Partition %ld of %ld: %s",
	[S_W_PERCENT] = "%3ld %%",
	[S_W_FULL] = "100 %",
	[S_W_NOW] = "being installed",
	[S_W_IN] = "installed",
	[S_W_MADE] = "formatted",
	[S_W_LACKS] = "installed, additions missing: %ld",
	[S_PART] = "Partitioning the hard drive with ID %ld",
	[S_FORMAT] = "Formatting %s",
	[S_COPY] = "Copying %s",
	[S_READING] = "Reading the additions for %s",
	[S_ADDING] = "Adding Compatibility to %s",
	[S_DONE] = "Installed",
	[S_DONEF] = "Formatted",
	[S_NOT] = "Not installed: %s (%s)",
	[S_NOTF] = "Not formatted: %s (%s)",
	[S_R_NODISK] = "no hard drive chosen",
	[S_R_FORMATARGS] = "FORMAT, AS, NAME or SIZE not understood",
	[S_R_NOTFOUND] = "hard drive not found",
	[S_R_NOSYS] = "no Workbench partition chosen",
	[S_R_TOOBIG] = "partitions larger than the hard drive",
	[S_R_MACBOOT] = "Install/Mac Boot not read",
	[S_R_SYSTEMS] = "Install/Systems not read",
	[S_R_WRITE] = "hard drive with ID %ld not written",
	[S_R_MOUNT] = "partition not mounted",
	[S_R_FORMAT] = "partition not formatted",
	[S_R_COPY] = "copy failed",
	[S_R_SOURCE] = "its partition on the CD not mounted",
	[S_R_LIBS] = "gadtools.library or intuition.library not opened",
	[S_R_MEM] = "no free memory",
	[S_R_ARGS] = "DISK, SYSTEMS, SIZES, EXTRAS, START or TO not understood",
	[S_R_SMALL] = "Size below %ld MB",
	[S_R_EXTRAS] = "Install/Extras not read",
	[S_R_NOEXTRA] = "no addition chosen",
	[S_R_FULL] = "%ld KB free, %ld KB needed",
	[S_R_VOLUME] = "no Workbench partition, or more than one, of the name in TO",
	[S_E_X] = "%s: installed, %ld additions",
	[S_E_XOF] = "%s: installed, %ld of %ld additions",
	[S_E_ADDED] = "%s: %ld additions installed",
	[S_E_ADDEDOF] = "%s: %ld of %ld additions installed",
	[S_E_EMPTY] = "%s: formatted, empty",
	[S_E_MAC] = "%s: formatted, empty. The volume can be used after the restart.",
	[S_E_READONLY] = "Not set: writing to Macintosh volumes (%s)",
	[S_E_WHY] = "Not installed: %s (%s)",
	[S_E_NOTREACHED] = "Not installed: %s",
	[S_E_NOTHING] = "Nothing was written.",
	[S_E_BOOT] = "The hard drive with ID %ld boots %s.",
	[S_E_CD] = "The CD is to be removed before the restart.",
	[S_WORKER] = "Install command",
	[S_TEMPLATE] = "DISK,SYSTEMS/K,SIZES/K,RESTART/S,EXTRAS/K,TO/K,START/K/N,FORMAT/K/N,AS/K,NAME/K,SIZE/K/N",
	[S_ARG_ALL] = "ALL",
	[S_ARG_NONE] = "NONE",
	[S_ARG_REC] = "RECOMMENDED",
	[S_ARG_AMIGA] = "AMIGA",
	[S_ARG_MAC] = "MAC",
	[S_COPYCMD] = "C:Copy %s: TO %s: ALL CLONE QUIET",
	[S_NIL] = "NIL:",
	[S_MACBOOT] = "SYS:Install/Mac Boot",
	[S_SYSTEMS] = "SYS:Install/Systems",
	[S_MACSCSI] = "macscsi.device",
	[S_INSTNAME] = "INST%ld",
	[S_DEVNAME] = "AOS31_FFS",
	[S_LISTCMD] = "SYS:Install/InstallExtras TO %s: LIST",
	[S_PUTCMD] = "SYS:Install/InstallExtras TO %s:",
	[S_OUT] = "RAM:InstallExtras.out",
	/* cdfs/install.py: the mount entries of the Mac volumes */
	[S_MACENTRY] = "%s:Devs/DOSDrivers/MAC%ld",
	[S_MACCTL] = "\"HFSFIRST\"",
	[S_MACCTLW] = "\"HFSFIRST WRITE\"",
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
	[S_L_ESSENTIAL] = "essential",
	[S_L_RECOMMENDED] = "recommended",
	[S_L_NETWORK] = "network",
	[S_DAYNA] = "Dayna",
	[S_L_TOOLBOX] = "toolbox",
	[S_BLUESCSI] = "BlueSCSI",
	[S_LISTSEP] = ", ",
	[S_DOTS] = "...",
	[S_BLANKS] = "        ",
	[S_D_EMPTY] = "Unused",
	[S_D_PARTS] = "partitions, no volume known",
	[S_D_AMIGA] = "an Amiga hard drive, not mounted",
	[S_D_DATA] = "unknown data",
	[S_D_NONAME] = "a Macintosh volume",
	[S_D_UNREAD] = "not readable",
	[S_BOOTVOL] = "AmigaOS",
	[S_T_PAY] = "AOS31_Payload",
	[S_T_HFS] = "Apple_HFS",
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
#define CreateNewProc(t)    DS(-498, t, 0, 0, 0)
#define OpenWindowTagList(n, t) (struct Window *)IN(-606, 0, n, t, 0, 0)
#define CloseWindow(w)      IN(-72, 0, w, 0, 0, 0)
#define RefreshWindowFrame(w)      IN(-456, 0, w, 0, 0, 0)
#define EasyRequestArgs(w, e, i, a) (s32)IN(-588, 0, w, e, i, a)
#define LockPubScreen(n)    (struct Screen *)IN(-510, 0, n, 0, 0, 0)
#define UnlockPubScreen(n, s) IN(-516, 0, n, s, 0, 0)
#define SetWindowPointerA(w, t) IN(-816, 0, w, t, 0, 0)
#define AddGList(w, g)      lc(IntuitionBase, -438, 0xFFFF, (u32)-1, 0, 0, 0, (u32)(w), (u32)(g), 0, 0)   /* at the end, the whole list */
#define RemoveGList(w, g)   IN(-444, -1, w, g, 0, 0)
#define RefreshGList(g, w)  IN(-432, -1, g, w, 0, 0)
#define GetScreenDrawInfo(s) (struct DrawInfo *)IN(-690, 0, s, 0, 0, 0)
#define FreeScreenDrawInfo(s, d) IN(-696, 0, s, d, 0, 0)
#define SetAPen(r, p)       lc(GfxBase, -342, (u32)(p), 0, 0, 0, 0, 0, (u32)(r), 0, 0)
#define RectFill(r, x0, y0, x1, y1) lc(GfxBase, -306, (u32)(x0), (u32)(y0), (u32)(x1), (u32)(y1), 0, 0, (u32)(r), 0, 0)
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
#define DrawBevelBoxA(r, x, y, w, h, t) lc(GadToolsBase, -120, (u32)(x), (u32)(y), (u32)(w), (u32)(h), 0, (u32)(r), (u32)(t), 0, 0)
#define ReportMouse(on, w)  IN(-234, on, w, 0, 0, 0)
#define ActivateGadget(g, w) IN(-462, 0, g, w, 0, 0)
#define GR(lvo, d0, d1, a0, a1) lc(GfxBase, lvo, (u32)(d0), (u32)(d1), 0, 0, 0, (u32)(a0), (u32)(a1), 0, 0)
#define TextLength(r, s, n) (signed short)GR(-54, n, 0, s, r)
#define Text(r, s, n)       GR(-60, n, 0, s, r)
#define SetFont(r, f)       GR(-66, 0, 0, f, r)
#define OpenFont(a)         (struct TextFont *)GR(-72, 0, 0, a, 0)
#define CloseFont(f)        GR(-78, 0, 0, 0, f)
#define InitRastPort(r)     GR(-198, 0, 0, 0, r)
#define Move(r, x, y)       GR(-240, x, y, 0, r)
#define Draw(r, x, y)       GR(-246, x, y, 0, r)
#define SetBPen(r, p)       GR(-348, p, 0, 0, r)
#define SetDrMd(r, m)       GR(-354, m, 0, 0, r)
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
/* the compiler's call for structures */
void *memcpy(void *to, const void *from, unsigned long n);       /* macfs/libc.c */
static char low(char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }
static int same(const char *a, const char *b) { while (*a && low(*a) == low(*b)) a++, b++; return !*a && !*b; }
static void cat(char *d, const char *s, u32 max) { u32 n = slen(d); scpy(d + n, s, max - n); }
/* s of at most n characters, what is longer ends with "..." */
static void cut(char *s, u32 n) { if (slen(s) > n) scpy(s + n - 3, str[S_DOTS], 4); }
/* does s start with t; then what follows it, else 0 */
static const char *after(const char *s, const char *t) { while (*t && *s == *t) s++, t++; return *t ? 0 : s; }

/* ---- the releases of Workbench on the CD (Install/Systems) ---- */
#define MAXSYS 63                        /* a partition map's entries */
#define MAXEX 63                         /* extras.c MAXEXTRA; the bits of a set */
/* of a Workbench partition's extras, a bit each: on it already, not to be chosen at the start (why: index of the reason in whys),
 * chosen, always chosen; read: 1, or -1 when LIST failed */
struct states { int read; set in, open, on, must; u8 why[MAXEX]; };
struct sys { u32 start, blocks, kb; char vol[32], title[48], dev[8]; struct states st; };
static struct sys *sy;                   /* [MAXSYS] */
static int nsys;
#define FILEBUF 32768
static u8 *filebuf;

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
	n = Read(fh, filebuf, FILEBUF - 1);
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
#define MAXDEV (7 * 63)
struct dev { char name[8]; s32 unit; u32 start; void *task; };     /* unit: the drive's; start: the first block on it; task: its handler's port */
static struct dev *devs;                 /* [MAXDEV] */
static s32 part_cmd(s32 unit, u32 cmd, u32 *at, u32 count);
static int list_devs(u32 mask, int amiga)
{
	struct DosList *dl = LockDosList(LDF_DEVICES | LDF_READ);
	int n = 0, k;
	while (n < MAXDEV && (dl = NextDosEntry(dl, LDF_DEVICES)) != 0) {
		struct FileSysStartupMsg *fs = (struct FileSysStartupMsg *)BADDR(dl->dol_misc.dol_handler.dol_Startup);
		struct DosEnvec *de;
		const u8 *p;
		u32 i, l;
		if ((u32)fs < 0x400 || !fs->fssm_Device || !bstr_eq(fs->fssm_Device, str[S_MACSCSI])) continue;
		de = (struct DosEnvec *)BADDR(fs->fssm_Environ);
		if (!de || de->de_TableSize < 10) continue;
		i = fs->fssm_Unit < PU_FIRST ? fs->fssm_Unit : PU_DRIVE(fs->fssm_Unit);
		if (i > 31 || !(mask & (1u << i))) continue;
		if (amiga && (de->de_TableSize < DE_DOSTYPE || de->de_DosType >> 8 != ID_DOS_DISK >> 8)) continue;
		p = (const u8 *)BADDR(dl->dol_Name);
		l = p[0] < 7 ? p[0] : 7;
		for (i = 0; i < l; i++) devs[n].name[i] = (char)p[1 + i];
		devs[n].name[l] = 0;
		devs[n].unit = (s32)fs->fssm_Unit;
		devs[n].task = dl->dol_Task;
		devs[n++].start = de->de_LowCyl * de->de_Surfaces * de->de_BlocksPerTrack;
	}
	UnLockDosList(LDF_DEVICES | LDF_READ);
	for (k = 0; k < n; k++) if (devs[k].unit >= PU_FIRST) {
		u32 at = 0;
		(void)part_cmd(devs[k].unit, PU_PLACE, &at, 0);
		devs[k].start += at; devs[k].unit = PU_DRIVE(devs[k].unit);
	}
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
/* blocks: of 512 bytes; why: the reason that it can not be used (a string with the number whyn), 0: it can; on: what is on it,
 * empty: nothing; fresh: it is partitioned anew, own: with sizes that the user has set */
struct disk { s32 id; u32 blocks, whyn; int why, empty, fresh, own; char name[40], on[400]; };
static struct disk dk[MAXDISK];
static int ndisk;
static u32 cdmask;                       /* units of CD-ROM drives: the sources */
static int network;                      /* a DaynaPORT on the bus: the BlueSCSI's Wi-Fi (net/dayna.c inquiry_ok) */
static int toolbox;                      /* a BlueSCSI with its Toolbox on (toolboxfs/card.c is_toolbox) */
static struct MsgPort *port;
static struct IOStdReq *io;

static int dev_open(s32 unit)
{
	if (!port && !(port = CreateMsgPort())) return -1;
	if (!io && !(io = CreateIORequest(port, sizeof(struct IOStdReq)))) return -1;
	return OpenDevice(str[S_MACSCSI], unit, io, 0) ? -1 : 0;
}

/* a command of partunit.h on a unit, with a request of its own (io may be open): *at the first block, given and
 * returned in io_Offset and io_Actual; 0, or the error */
static s32 part_cmd(s32 unit, u32 cmd, u32 *at, u32 count)
{
	struct IOStdReq *q;
	s32 e = -1;
	if (!port && !(port = CreateMsgPort())) return -1;
	if (!(q = CreateIORequest(port, sizeof *q))) return -1;
	if (!OpenDevice(str[S_MACSCSI], unit, q, 0)) {
		q->io_Command = (UWORD)cmd; q->io_Offset = *at; q->io_Length = count;
		if (!(e = DoIO(q))) *at = q->io_Actual;
		CloseDevice(q);
	}
	DeleteIORequest(q);
	return e;
}

/* bytes from block lba on: TD_READ64 and TD_WRITE64, the offset's high part in io_Actual, past the first 4 GB */
static s32 move_blocks(int write, u32 lba, APTR buf, u32 bytes)
{
	u32 hi = lba >> 23;
	io->io_Command = hi ? (write ? 25 : 24) : write ? CMD_WRITE : CMD_READ;
	io->io_Data = buf; io->io_Length = bytes; io->io_Offset = lba << 9; io->io_Actual = hi;
	return DoIO(io);
}
static s32 read_blocks(u32 lba, u8 *buf, u32 bytes) { return move_blocks(0, lba, buf, bytes); }
/* a SCSI command of six bytes that reads up to 36 bytes into to: the bytes read, 0 when it fails */
static u32 scsi_in(u8 op, u8 pagecode, u8 *to)
{
	struct SCSICmd sc;
	u8 cdb[6] = { op, 0, pagecode, 0, 36, 0 };
	zero(&sc, sizeof sc); zero(to, 36);
	sc.scsi_Data = (UWORD *)to; sc.scsi_Length = 36; sc.scsi_Command = cdb; sc.scsi_CmdLength = 6; sc.scsi_Flags = SCSIF_READ;
	io->io_Command = HD_SCSICMD; io->io_Data = &sc; io->io_Length = sizeof sc;
	return DoIO(io) ? 0 : sc.scsi_Actual;
}
/* the drive is write-protected: the device says so, or MODE SENSE(6) for all pages, WP: bit 7 of the header's third byte (SCSI-2, 8.2.10 and 9.3.3) */
static int protected(void)
{
	u8 head[36];
	io->io_Command = TD_PROTSTATUS;
	if (!DoIO(io) && io->io_Actual) return 1;
	return scsi_in(0x1A, 0x3F, head) >= 4 && (head[2] & 0x80);
}
/* the unit that SYS: is on, -1: none of macscsi.device */
static s32 sys_unit(void)
{
	u32 l = Lock("SYS:", SHARED_LOCK);
	void *task = l ? ((struct FileLock *)BADDR(l))->fl_Task : 0;
	int n = list_devs(0x7F, 0), k;
	if (l) UnLock(l);
	for (k = 0; k < n; k++) if (task && devs[k].task == task) return devs[k].unit;
	return -1;
}

/* the drives of the bus; nothing is written */
static void scan_disks(void)
{
	s32 u, runs = sys_unit();
	for (u = 0; u < 7; u++) {
		struct DriveGeometry g;
		u8 inq[36], page[36];
		struct disk *d = &dk[ndisk];
		u32 i, n;
		int bad, type;
		if (dev_open(u)) continue;
		scsi_in(0x12, 0, inq);
		type = inq[0] & 31;
		if (type == 3 && after((const char *)inq + 8, str[S_DAYNA])) network = 1;
		/* MODE SENSE(6), the BlueSCSI's page $31 behind the header and the block descriptors: its text */
		n = scsi_in(0x1A, 0x31, page);
		i = 4u + page[3];
		if (n >= i + 10 && (page[i] & 0x3F) == 0x31 && after((const char *)page + i + 2, str[S_BLUESCSI])) toolbox = 1;
		zero(&g, sizeof g);
		io->io_Command = TD_GETGEOMETRY; io->io_Data = &g; io->io_Length = sizeof g;
		bad = DoIO(io) != 0;
		if (!bad) type = g.dg_DeviceType;
		if (type == 5) cdmask |= 1u << u;
		if (type != 0 && type != 7) { CloseDevice(io); continue; }       /* 7: optical memory */
		zero(d, sizeof *d);
		if (type) d->why = S_U_KIND;
		else if (!bad && !g.dg_TotalSectors && (g.dg_Flags & DGF_REMOVABLE)) d->why = S_U_NOMEDIUM;
		else if (bad || !g.dg_TotalSectors) d->why = S_UNREAD;
		else if (u == runs) d->why = S_U_RUNS;                           /* before what else may be wrong with it */
		else if (g.dg_SectorSize != 512) { d->why = S_U_BLOCK; d->whyn = g.dg_SectorSize; }
		else if (g.dg_TotalSectors < 65536) d->why = S_U_SMALL;
		else if (read_blocks(0, filebuf, 4096)) d->why = S_UNREAD;
		else if (protected()) d->why = S_U_PROT;
		CloseDevice(io);
		for (i = 0, n = 0; i < 24 && i + 8 < 36; i++) {
			char c = (char)inq[8 + i];
			if (c < 32 || c > 126) c = ' ';
			if (c == ' ' && (n == 0 || d->name[n - 1] == ' ')) continue;
			d->name[n++] = c;
		}
		while (n && d->name[n - 1] == ' ') n--;
		d->name[n] = 0;
		d->id = u; d->blocks = g.dg_SectorSize >= 512 ? g.dg_TotalSectors * (g.dg_SectorSize / 512) : g.dg_TotalSectors;
		ndisk++;
	}
}
static int any_disk(void) { int d; for (d = 0; d < ndisk; d++) if (!dk[d].why) return 1; return 0; }
static void why_not(const struct disk *d, char *to) { u32 a[1] = { d->whyn }; fmt(to, str[d->why], a); }

static u32 be32(const u8 *p) { return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | p[3]; }
static void pbe32(u8 *p, u32 v) { p[0] = (u8)(v >> 24); p[1] = (u8)(v >> 16); p[2] = (u8)(v >> 8); p[3] = (u8)v; }

static void add_name(char *list, const char *s, u32 max) { if (list[0]) cat(list, str[S_LISTSEP], max); cat(list, s, max); }

/* the name of the volume on an AmigaDOS device (without colon), its lock's data in fib; 0: no volume */
static struct FileInfoBlock fib __attribute__((aligned(4)));
static int volume_on(const char *dev)
{
	char path[12];
	u32 a[1] = { (u32)dev }, l;
	int ok;
	fmt(path, str[S_COLON], a);
	if (!(l = Lock(path, SHARED_LOCK))) return 0;
	ok = Examine(l, &fib) != 0;
	UnLock(l);
	return ok;
}

/* the names of the Mac volumes of a disk added to list: its Apple_HFS partitions (Inside Macintosh: Files, "Master
 * Directory Blocks": block 2 of the volume, drSigWord 'BD', drVN at +36), and a volume on a disk without a map; the boot
 * volume of this port is not named. map: the disk's first MAP_BYTES; returns 1 when there is a partition map */
#define MAP_BYTES 32768
static int mac_volumes(const u8 *map, char *list, u32 max)
{
	static u8 mdb[512];
	u32 n = 0, i, k;
	int own = 0, pm = map[512] == 'P' && map[513] == 'M';
	if (pm) n = be32(map + 512 + 4);
	if (n > 63) n = 63;
	for (i = 1; i <= n; i++) if (same((const char *)map + 512 * i + 48, str[S_T_PAY])) own = 1;
	for (i = pm ? 1 : 0; i <= n; i++) {
		char name[28];
		u32 at = pm ? be32(map + 512 * i + 8) : 0;
		if (pm && !same((const char *)map + 512 * i + 48, str[S_T_HFS])) continue;
		if (read_blocks(at + 2, mdb, 512)) continue;
		if (mdb[0] == 'H' && (mdb[1] == '+' || mdb[1] == 'X')) { add_name(list, str[S_D_NONAME], max); continue; }
		if (mdb[0] != 'B' || mdb[1] != 'D' || mdb[36] > 27) continue;
		for (k = 0; k < mdb[36]; k++) { u8 c = mdb[37 + k]; name[k] = (char)(c >= 32 && c < 127 ? c : '?'); }
		name[k] = 0;
		if (!own || !same(name, str[S_BOOTVOL])) add_name(list, name, max);
	}
	return pm;
}

/* what is on the disks, by their mounted AmigaDOS volumes, their partition maps and first blocks; nothing is written */
static void describe_disks(void)
{
	struct Process *me = FindTask(0);
	APTR window = me->pr_WindowPtr;
	u8 *map = AllocVec(MAP_BYTES, MEMF_PUBLIC);
	int n = list_devs(0x7F & ~cdmask, 1), i, k;
	me->pr_WindowPtr = (APTR)-1;                     /* a partition without a volume opens no requester */
	for (i = 0; i < ndisk; i++) {
		struct disk *d = &dk[i];
		u32 b;
		d->on[0] = 0; d->empty = 0;
		for (k = 0; k < n; k++) if (devs[k].unit == d->id && volume_on(devs[k].name)) add_name(d->on, (char *)fib.fib_FileName, sizeof d->on);
		if (map && !dev_open(d->id)) {
			if (read_blocks(0, map, MAP_BYTES)) { if (!d->on[0]) scpy(d->on, str[S_D_UNREAD], sizeof d->on); }
			else {
				int pm = mac_volumes(map, d->on, sizeof d->on), rdb = 0, used = 0;
				for (b = 0; b < MAP_BYTES; b++) if (map[b]) { used = 1; break; }
				for (b = 0; b < 16; b++) if (be32(map + 512 * b) == 0x5244534B) rdb = 1;      /* devices/hardblocks.h IDNAME_RIGIDDISK */
				d->empty = !d->on[0] && !used;
				if (!d->on[0]) scpy(d->on, str[pm ? S_D_PARTS : rdb ? S_D_AMIGA : used ? S_D_DATA : S_D_EMPTY], sizeof d->on);
			}
			CloseDevice(io);
		}
	}
	me->pr_WindowPtr = window;
	if (map) FreeVec(map);
}

/* ---- the installation ---- */
#define MB_HEAD 65536                    /* bytes of the file kept in memory: the maps and the driver */
#define MB_TABLE 63                      /* its block with the table of the runs left out, the map's last */
#define MAXRUN 61
static u8 *macboot;
static u32 macboot_blocks, macboot_nmap; /* the Mac part's blocks on the disk; its map entries: the installer adds its own after them */
static struct { u32 first, blocks; } run[MAXRUN];   /* blocks of zeros that the file leaves out */
static u32 nrun;
static char status[96];
static void (*show_status)(void);
static void (*progress)(u32 kb);         /* the window's bar: KB of the step at hand that are written */
static u32 written;                      /* something was written to the disk */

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

static int write_blocks(u32 lba, const u8 *buf, u32 bytes)
{
	while (bytes) {
		u32 n = bytes > 65536 ? 65536 : bytes;
		if (move_blocks(1, lba, (APTR)buf, n)) return -1;
		buf += n; bytes -= n; lba += n / 512;
	}
	io->io_Command = CMD_UPDATE; io->io_Length = 0; (void)DoIO(io);
	return 0;
}

/* INSTn: on blocks [start, start + count) of drive id; unit and DosEnvec as cart/scsi.c mount_part1: cylinders of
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
	if (PU_PAST(start, count)) {
		if (part_cmd(id, PU_MAKE, &start, count)) return -1;
		id = (s32)start; start = 0;
	}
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
static char reason[160], subject[12];      /* subject: what it says when nothing else is named, "": the program */
static int formatting;                   /* the Shell's FORMAT */
static int fail_on(const char *what, int rid, u32 a, u32 b)
{
	char why[96];
	u32 v[2] = { a, b }, w[2] = { (u32)(what ? what : subject[0] ? subject : str[S_TITLE]), (u32)why };
	fmt(why, str[rid], v);
	fmt(reason, str[formatting ? S_NOTF : S_NOT], w);
	return -1;
}
static int fail_text(const char *what, const char *why)
{
	u32 w[2] = { (u32)what, (u32)why };
	fmt(reason, str[formatting ? S_NOTF : S_NOT], w);
	return -1;
}
static int fail(int sysi, int rid) { return fail_on(sysi >= 0 ? sy[sysi].title : 0, rid, 0, 0); }

/* ---- commands ---- */
static struct Window *win;
static void drain(void);
static void measure(void);
/* a command in a Shell of its own, its output in the file out; its return code, -1 when it did not start. With the window
 * open a process of its own waits for it, so that the window is redrawn and its bar moves */
static struct { const char *cmd; struct TagItem t[3]; s32 rc; volatile int done; } job;
static void worker(void)
{
	job.rc = SystemTagList(job.cmd, job.t);
	Forbid();                                /* until this process is gone: nothing of it runs in the program any more */
	job.done = 1;
}
static s32 run_command(const char *cmd, const char *out)
{
	u32 in = Open(str[S_NIL], MODE_OLDFILE), o = Open(out, MODE_NEWFILE), n;
	struct TagItem w[4] = { { NP_Entry, (u32)worker }, { NP_StackSize, 8192 }, { NP_Name, (u32)str[S_WORKER] }, { TAG_END, 0 } };
	job.cmd = cmd; job.rc = -1; job.done = 0;
	job.t[0].ti_Tag = SYS_Input; job.t[0].ti_Data = in;
	job.t[1].ti_Tag = SYS_Output; job.t[1].ti_Data = o;
	job.t[2].ti_Tag = TAG_END;
	if (o) {
		if (win && CreateNewProc(w)) for (n = 1; !job.done; n++) {
			Delay(5);
			drain();
			if (n % 5 == 0) measure();
		} else job.rc = SystemTagList(cmd, job.t);
	}
	if (in) Close(in);
	if (o) Close(o);
	return job.rc;
}

/* ---- extras (docs/install.md "InstallExtras") ---- */
enum { L_OPTIONAL, L_RECOMMENDED, L_ESSENTIAL };
/* need: what it needs; beside: those of which one has to be with it for its use, and lack the text for a partition without any */
struct extra { char key[24], title[48], text[128], group[24], needs[24], besides[96], lack[128]; u32 kb, place; int level; set need, beside; };
static struct extra *ex;                 /* [MAXEX] */
static int nex;
#define MAXWHY 32
static char whys[MAXWHY][96];            /* the reasons of "open", each once */
static int nwhy;

static u32 bits(set m) { u32 n = 0; for (; m; m &= m - 1) n++; return n; }
static set all_extras(void) { return ((set)1 << nex) - 1; }

/* InstallExtras with that command line; its output in filebuf */
static s32 run_extras(const char *cmd)
{
	s32 rc = run_command(cmd, str[S_OUT]), n = 0;
	u32 fh = Open(str[S_OUT], MODE_OLDFILE);
	if (fh) { n = Read(fh, filebuf, FILEBUF - 1); Close(fh); }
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

static int first_of(set m) { int i; for (i = 0; i < nex - 1 && !(m >> i & 1); i++) ; return i; }
/* an extra chosen brings what it needs, one no longer chosen takes away those that need it; the essential ones stay */
static void choose(struct states *st, int i, int on)
{
	int k;
	if (on) { st->on |= (set)1 << i; if (ex[i].need && !(st->on & ex[i].need)) choose(st, first_of(ex[i].need), 1); }
	else {
		st->on &= ~((set)1 << i);
		for (k = 0; k < nex; k++) if ((st->on >> k & 1) && ex[k].need && !(st->on & ex[k].need)) choose(st, k, 0);
		st->on |= st->must;
	}
}
/* chosen or on the partition, and nothing there of what has to be beside it: a stack of another kind (open) counts too */
static int lacks(const struct states *st, int i)
{
	return ((st->on | st->in) >> i & 1) && ex[i].beside && !((st->on | st->in | st->open) & ex[i].beside);
}

/* the choice made by level: CH_NONE the essential ones alone, CH_RECOMMENDED all essential and recommended ones but those not to be
 * chosen there (the choice at the start), CH_ALL all, those not to be chosen as they are */
enum { CH_NONE, CH_RECOMMENDED, CH_ALL };
static void choose_level(struct states *st, int which)
{
	set was = st->on;
	int i;
	st->on = st->must;
	if (which != CH_NONE) for (i = 0; i < nex; i++) {
		if (which == CH_RECOMMENDED && ex[i].level < L_RECOMMENDED) continue;
		if (!(st->open >> i & 1) || (which == CH_ALL && (was >> i & 1))) choose(st, i, 1);
	}
}
static set recommended(const struct states *st) { struct states t = *st; choose_level(&t, CH_RECOMMENDED); return t.on; }

/* the extras whose keys stand in o, divided by commas */
static set set_of(const char *o)
{
	set m = 0;
	while (*o) {
		char key[24];
		u32 c = 0;
		int k;
		while (*o && *o != ',') { if (c < sizeof key - 1) key[c++] = *o; o++; }
		key[c] = 0;
		if (*o) o++;
		for (k = 0; k < nex; k++) if (same(ex[k].key, key)) m |= (set)1 << k;
	}
	return m;
}

/* LIST for the Workbench partition on the device dev: the states of its extras in st, chosen as at the start; and the extras
 * themselves, whose order is the same for every partition */
static int read_states(const char *dev, const char *title, struct states *st)
{
	char cmd[64], *p = (char *)filebuf, *l;
	u32 a[1] = { (u32)dev };
	int n = 0, i, k;
	if (st->read > 0) return 0;
	st->in = st->open = st->on = st->must = 0; st->read = -1;
	set_status(S_READING, title);
	fmt(cmd, str[S_LISTCMD], a);
	if (run_extras(cmd)) return -1;
	while (n < MAXEX && (l = next_line(&p)) != 0) {
		char *f[12];
		const char *q;
		struct extra *x = &ex[n];
		for (k = 0; k < 12; k++) {
			f[k] = l;
			while (*l && *l != '\t') l++;
			if (*l) *l++ = 0;
		}
		scpy(x->key, f[0], sizeof x->key);
		q = f[2]; x->kb = num(&q);
		scpy(x->title, f[3], sizeof x->title);
		scpy(x->text, f[4], sizeof x->text);
		scpy(x->needs, f[5], sizeof x->needs);
		q = f[6]; x->place = num(&q);
		scpy(x->group, f[7], sizeof x->group);
		x->level = same(f[8], str[S_L_ESSENTIAL]) ? L_ESSENTIAL : same(f[8], str[S_L_RECOMMENDED]) || (network && same(f[8], str[S_L_NETWORK])) ||
		           (toolbox && same(f[8], str[S_L_TOOLBOX])) ? L_RECOMMENDED : L_OPTIONAL;
		scpy(x->besides, f[9], sizeof x->besides);
		scpy(x->lack, f[10], sizeof x->lack);
		if (same(f[1], str[S_XOPEN])) {
			for (k = 0; k < nwhy && !same(whys[k], f[11]); k++) ;
			if (k == nwhy && nwhy < MAXWHY) scpy(whys[nwhy++], f[11], sizeof whys[0]);
			st->open |= (set)1 << n; st->why[n] = (u8)(k < MAXWHY ? k : MAXWHY - 1);
		}
		if (same(f[1], str[S_XINSTALLED])) st->in |= (set)1 << n;
		if (x->level == L_ESSENTIAL) st->must |= (set)1 << n;
		n++;
	}
	if (!n) return -1;
	nex = n;
	for (i = 0; i < n; i++) {
		ex[i].need = set_of(ex[i].needs);
		ex[i].beside = set_of(ex[i].besides);
	}
	choose_level(st, CH_RECOMMENDED);
	st->read = 1;
	return 0;
}

/* KB that the chosen extras add to a partition; of all that are chosen */
static u32 kb_of(set m) { u32 kb = 0; int i; for (i = 0; i < nex; i++) if (m >> i & 1) kb += ex[i].kb; return kb; }
static u32 extras_kb(const struct states *st) { return kb_of(st->on & ~st->in); }

/* ---- text of the summary, the result and Help: paragraphs, broken into lines where they are shown ---- */
#define MAXPARA 1500
#define POOL 65536
static struct { const char *s; u32 in; } *para;          /* [MAXPARA]; in: its first column */
static char *pool;                                       /* [POOL] */
static int npara;
static u32 pooled;
static void no_text(void) { npara = 0; pooled = 0; }
static void add_text(u32 in, const char *s)
{
	u32 n = slen(s) + 1;
	if (npara == MAXPARA || pooled + n > POOL) return;
	para[npara].s = pool + pooled; para[npara++].in = in;
	scpy(pool + pooled, s, n);
	pooled += n;
}
static void add_fmt(u32 in, int id, u32 a, u32 b, u32 c)
{
	static char t[900];
	u32 v[3] = { a, b, c };
	fmt(t, str[id], v);
	add_text(in, t);
}

/* the chosen extras of st put on the Workbench partition title on the device dev, and its lines in the text: how many are on it, and each
 * that is not, with the reason. Returns the number of these. An extra is on it when a line of the output says so; added:
 * it was there before */
static int lacking;
static void (*show_output)(const char *);
static int put_extras(const char *dev, const char *title, const struct states *st, int added)
{
	static char cmd[MAXEX * 25 + 64], *bad[MAXEX];
	char *p, *l, *note[4];
	const char *last = 0;
	u32 a[1] = { (u32)dev }, n, done = 0, want = bits(st->on), miss;
	int i, k, nbad = 0, nnote = 0;
	fmt(cmd, str[S_PUTCMD], a);
	for (i = 0, n = slen(cmd); i < nex; i++) if (st->on >> i & 1) { cmd[n++] = ' '; scpy(cmd + n, ex[i].key, sizeof cmd - n); n += slen(cmd + n); }
	set_status(S_ADDING, title);
	run_extras(cmd);
	if (show_output) show_output((char *)filebuf);
	for (p = (char *)filebuf; (l = next_line(&p)) != 0; ) {
		const char *r;
		if ((r = after(l, str[S_XDID])) || (r = after(l, str[S_XSAME]))) {
			for (i = 0; i < nex; i++) if (same(r, ex[i].title)) done |= 1u << i;
		} else if (after(l, str[S_XNOTE])) { if (nnote < 4) note[nnote++] = l; }
		else if (after(l, str[S_XNOT]) && nbad < MAXEX) bad[nbad++] = l;
		else last = l;
	}
	miss = bits(st->on & ~done);
	if (miss) add_fmt(0, added ? S_E_ADDEDOF : S_E_XOF, (u32)title, want - miss, want);
	else add_fmt(0, added ? S_E_ADDED : S_E_X, (u32)title, want, 0);
	for (i = 0; i < nex; i++) if ((st->on & ~done) >> i & 1) {
		for (k = 0; k < nbad; k++) { const char *t = after(after(bad[k], str[S_XNOT]), ex[i].title); if (t && *t == ' ') break; }
		if (k < nbad) add_text(2, bad[k]);
		else add_fmt(2, S_E_WHY, (u32)ex[i].title, (u32)(last ? last : str[S_R_EXTRAS]), 0);
	}
	for (i = 0; i < nnote; i++) add_text(2, note[i]);
	lacking += (int)miss;
	return (int)miss;
}

/* ---- the partitions to be made ----
 * One list for all hard drives that are partitioned anew, a drive's partitions next to each other: each with a release of the CD
 * (sy: a Workbench partition) or an empty volume for data, Work (FFS) or Mac (HFS). The rest of a drive is unused, after its last partition. A
 * partition's number in the window is its place in the list */
enum { WORK = -1, MAC = -2 };            /* part.sys of the empty volumes */
#define MAXPART (7 * 63)                 /* the partition maps of seven drives */
#define EMPTY_MB 2                       /* the smallest empty volume */
#define PART_MB 4095                     /* the largest partition: 4 GB, 1 MB less */
struct part {
	int disk, sys;                   /* the disk (dk), the release (sy), WORK or MAC */
	int named, starts;               /* the user gave the name; this is the boot partition */
	u32 mb;
	char name[32];
	struct states st;                /* what is put on it */
};
static struct part *pt;                  /* [MAXPART] */
static int npart;

/* a partition in the messages: its release, or its own name where more than one gets that release */
static const char *part_title(const struct part *p)
{
	int k;
	for (k = 0; k < npart; k++) if (&pt[k] != p && pt[k].sys == p->sys) return p->name;
	return p->sys >= 0 ? sy[p->sys].title : p->name;
}

/* MB of a release on its partition with the chosen extras; the smallest partition that takes it: 1 % for the bitmap and
 * the extension blocks of large files, 2 MB for what the extras replace until it is deleted and for what AmigaOS writes */
static u32 need_mb(const struct part *p) { return p->sys < 0 ? 0 : (2 * (sy[p->sys].kb + extras_kb(&p->st)) + 2047) / 2048; }
static u32 smallest_mb(const struct part *p) { u32 n = need_mb(p); return p->sys < 0 ? EMPTY_MB : n + n / 100 + 2; }
/* default: twice the files plus 100 MB, in 10 MB steps; a Work partition as it is */
static u32 used_mb(const struct part *p) { return (sy[p->sys].blocks + 2 * extras_kb(&p->st) + 2047) / 2048; }
static u32 default_mb(const struct part *p) { u32 n = p->sys < 0 ? p->mb : (2 * used_mb(p) + 100 + 9) / 10 * 10; return n < PART_MB ? n : PART_MB; }
/* a disk with Mac volumes only: it gets the partition map and the Mac disk driver, not the rest of the Mac part */
static int mac_only(int d)
{
	int n = 0, k;
	for (k = 0; k < npart; k++) if (pt[k].disk == d) { if (pt[k].sys != MAC) return 0; n++; }
	return n;
}
/* blocks before its volumes; the first volume starts at the next 2048-block (1 MB) boundary */
static u32 head_blocks(int d) { return mac_only(d) ? 2048 : macboot_blocks; }
static u32 first_block(int d) { return (head_blocks(d) + 2047) / 2048 * 2048; }
/* MB of a disk for volumes: after the Mac part; what is left of them, below 0 when there is too much */
static u32 room_mb(int d)
{
	u32 fb = macboot && d >= 0 ? first_block(d) / 2048 : 0, all = d >= 0 ? dk[d].blocks / 2048 : 0;
	return all > fb ? all - fb : 0;
}
static s32 left_mb(int d)
{
	s32 left = (s32)room_mb(d);
	int k;
	for (k = 0; k < npart; k++) if (pt[k].disk == d) left -= (s32)pt[k].mb;
	return left;
}
static int count_on(int d) { int n = 0, k; for (k = 0; k < npart; k++) if (pt[k].disk == d) n++; return n; }
static int first_on(int d) { int k; for (k = 0; k < npart; k++) if (pt[k].disk == d) return k; return -1; }
/* a disk's partition map and the list have room for one more */
static int room_for_one(int d) { return npart < MAXPART && count_on(d) + (int)macboot_nmap < 63; }

/* ord[0..n): the volumes of a disk in the order of their partitions, the one from which the disk starts first: the boot
 * partition, or else the disk's first Workbench partition; then the others as in the list */
static int ord[MAXPART];
static int order(int d, int *to)
{
	int n = 0, k, f = -1;
	for (k = npart - 1; k >= 0; k--) if (pt[k].disk == d && pt[k].sys >= 0 && (f < 0 || !pt[f].starts)) f = k;
	if (f >= 0) to[n++] = f;
	for (k = 0; k < npart; k++) if (pt[k].disk == d && k != f) to[n++] = k;
	return n;
}
/* one of the Workbench partitions is the boot partition, when there is one: returns it */
static int starter(void)
{
	int k, f = -1;
	for (k = 0; k < npart; k++) if (pt[k].starts) { if (pt[k].sys >= 0 && f < 0) f = k; else pt[k].starts = 0; }
	for (k = 0; k < npart && f < 0; k++) if (pt[k].sys >= 0) { f = k; pt[k].starts = 1; }
	return f;
}

/* name, with _2 and so on when another volume has it */
static void give_name(struct part *p, const char *name)
{
	char base[32];
	u32 a[2] = { (u32)base, 2 };
	int k;
	scpy(base, name, p->sys == MAC ? MAC_NAME - 3 : 27);
	scpy(p->name, base, sizeof p->name);
	for (k = 0; k < npart; k++) if (&pt[k] != p && same(pt[k].name, p->name)) { fmt(p->name, str[S_NAMEN], a); a[1]++; k = -1; }
}
static void set_system(struct part *p, int s)
{
	p->sys = s;
	if (s >= 0) p->st = sy[s].st; else zero(&p->st, sizeof p->st);
	if (!p->named) give_name(p, s >= 0 ? sy[s].vol : str[s == MAC ? S_MAC : S_WORK]);
	starter();
}
/* a volume after the last one of its disk: its index, -1 when there is no room for it in the list or the map */
static int add_part(int d, int s, u32 mb)
{
	struct part *p;
	int k, at;
	if (!room_for_one(d)) return -1;
	for (at = 0; at < npart && pt[at].disk <= d; at++) ;
	for (k = npart++; k > at; k--) pt[k] = pt[k - 1];
	p = &pt[at];
	zero(p, sizeof *p);
	p->disk = d; p->mb = mb;
	set_system(p, s);
	return at;
}
static void drop_part(int at)
{
	int k;
	for (k = at, npart--; k < npart; k++) pt[k] = pt[k + 1];
	zero(&pt[npart], sizeof pt[0]);
	starter();
}

/* the sizes of a drive on which the user has set none: the default ones for the Workbench partitions and the rest in equal parts for
 * Work and Mac, none above PART_MB; where that is too much the smallest ones and a part of the rest, as large as what each lacks; the smallest ones when not
 * even these fit */
static void auto_sizes(int d)
{
	u32 room = room_mb(d), want = 0, least = 0, m, rest, works = 0;
	int k;
	if (dk[d].own) return;
	for (k = 0; k < npart; k++) if (pt[k].disk == d) {
		least += smallest_mb(&pt[k]);
		if (pt[k].sys < 0) { works++; want += EMPTY_MB; } else want += default_mb(&pt[k]);
	}
	rest = want <= room ? room - want : 0;
	for (k = 0; k < npart; k++) if (pt[k].disk == d) {
		m = smallest_mb(&pt[k]);
		if (pt[k].sys < 0) { pt[k].mb = m + rest / works; rest -= rest / works; works--; if (pt[k].mb > PART_MB) pt[k].mb = PART_MB; }
		else pt[k].mb = want <= room ? default_mb(&pt[k]) : least >= room ? m : m + (default_mb(&pt[k]) - m) * (room - least) / (want - least);
	}
}
/* the room of a disk in equal parts, none below its smallest size, none above PART_MB */
static void whole_disk(int d)
{
	u32 left = room_mb(d), n = (u32)count_on(d);
	if (left > n * PART_MB) left = n * PART_MB;
	int k, again;
	dk[d].own = 1;
	for (k = 0; k < npart; k++) if (pt[k].disk == d) pt[k].mb = 0;           /* not given yet */
	do for (k = 0, again = 0; k < npart; k++) if (pt[k].disk == d && !pt[k].mb && n && smallest_mb(&pt[k]) > left / n) {
		pt[k].mb = smallest_mb(&pt[k]);
		left = left > pt[k].mb ? left - pt[k].mb : 0; n--; again = 1;
	} while (again);
	for (k = 0; k < npart; k++) if (pt[k].disk == d && !pt[k].mb) { pt[k].mb = (left + n - 1) / n; left -= pt[k].mb; n--; }
}
static int sel = -1;
/* the sizes of a drive made right: those too small grown to the smallest size, those too large cut to PART_MB; what is too much taken from Work, then from the
 * others, and from the partition selected, whose size the user has just given, last */
static u32 give_up(int k, u32 over)
{
	u32 least = smallest_mb(&pt[k]), has = pt[k].mb > least ? pt[k].mb - least : 0;
	if (has > over) has = over;
	pt[k].mb -= has;
	return over - has;
}
static void fit_sizes(int d)
{
	u32 sum = 0, room = room_mb(d), over;
	int k, pass, named = -1;
	for (k = 0; k < npart; k++) if (pt[k].disk == d) {
		u32 m = smallest_mb(&pt[k]);
		if (pt[k].mb > PART_MB) { pt[k].mb = PART_MB; dk[d].own = 1; }
		if (pt[k].mb < m) { pt[k].mb = m; dk[d].own = 1; }
		sum += pt[k].mb;
		named = k;
	}
	if (sum <= room) return;
	if (sel >= 0 && sel < npart && pt[sel].disk == d) named = sel;
	dk[d].own = 1;
	over = sum - room;
	for (pass = 0; pass < 2; pass++) for (k = npart - 1; k >= 0 && over; k--) if (pt[k].disk == d && k != named && (pt[k].sys < 0) == !pass) over = give_up(k, over);
	give_up(named, over);
}

/* a drive that is to be partitioned anew, as Commodore's HDSetup does it: a Workbench partition with the first release of the CD, when
 * none of the drives has one yet and it has room, and Work on the rest. 0 when the list has no room for it */
static int propose(int d)
{
	int k;
	if (dk[d].why) return 0;
	dk[d].own = 0;
	for (k = 0; k < npart && pt[k].sys < 0; k++) ;
	if (k == npart && nsys && sy[0].st.read > 0 && (k = add_part(d, 0, 0)) >= 0 && smallest_mb(&pt[k]) + EMPTY_MB > room_mb(d)) drop_part(k);
	if (room_mb(d) >= EMPTY_MB) add_part(d, WORK, EMPTY_MB);
	dk[d].fresh = count_on(d) > 0;
	auto_sizes(d);
	return dk[d].fresh;
}
static void keep_disk(int d)
{
	int k;
	for (k = npart - 1; k >= 0; k--) if (pt[k].disk == d) drop_part(k);
	dk[d].fresh = 0;
}
/* a further Work partition: of all that is unused, PART_MB at most; on a drive whose sizes are not the user's, one more part of what is left for Work */
static int can_add(int d)
{
	u32 least = EMPTY_MB;
	int k;
	if (d < 0 || !dk[d].fresh || !room_for_one(d)) return 0;
	if (dk[d].own) return left_mb(d) >= EMPTY_MB;
	for (k = 0; k < npart; k++) if (pt[k].disk == d) least += smallest_mb(&pt[k]);
	return least <= room_mb(d);
}
static int new_part(int d)
{
	u32 left;
	if (!can_add(d)) return -1;
	left = (u32)left_mb(d);
	return add_part(d, WORK, !dk[d].own ? EMPTY_MB : left < PART_MB ? left : PART_MB);
}

/* what is wrong with a volume, as text (why) with a number; 0: nothing. sel: the volume selected, which has the message when
 * all of a disk together are too large */
static int wrong(int k, u32 *a)
{
	const struct part *p = &pt[k];
	u32 least = smallest_mb(p), i;
	s32 left = left_mb(p->disk);
	int last = -1, j;
	a[0] = least;
	if (p->sys >= 0 && p->st.read <= 0) return S_UNREAD;
	if (!p->name[0]) return S_NONAME;
	for (i = 0; p->name[i]; i++) if (p->name[i] == ':' || p->name[i] == '/') return S_BADNAME;
	if (p->sys == MAC && i > MAC_NAME) return S_LONG;
	if (p->sys == MAC && mac_name(p->name)) return S_BADCHAR;
	for (j = 0; j < npart; j++) {
		if (j != k && same(pt[j].name, p->name)) return S_TWICE;
		if (pt[j].disk == p->disk) last = j;
	}
	if (p->mb < least) return S_LEAST;
	if (p->mb > PART_MB) { a[0] = PART_MB; return S_LARGE; }
	if (sel >= 0 && sel < npart && pt[sel].disk == p->disk) last = sel;
	if (left >= 0 || k != last) return 0;
	a[0] = (u32)((s32)p->mb + left);
	for (i = 0, j = 0; j < npart; j++) if (pt[j].disk == p->disk) i += smallest_mb(&pt[j]);
	a[0] = (u32)-left;
	return i <= room_mb(p->disk) ? S_MOST : S_NOROOM;
}

/* the Mac part with the partition map grown by one entry per volume pt[to[0..n)], AOS31_FFS or Apple_HFS (Inside Macintosh:
 * Devices, "Partition Map Entry": pmSig 'PM', pmMapBlkCnt +4, pmPyPartStart +8, pmPartBlkCnt +12, pmPartName +16,
 * pmParType +48, pmDataCnt +84, pmPartStatus +88, as mkimage.py pm_entry's); the driver descriptor map's sbBlkCount (+4) = the
 * disk. The file's rest goes through the same buffer, MB_HEAD bytes at a time, with zeros for the runs left out. A disk with Mac
 * volumes only gets the maps and the driver (blocks 0 to 95: mkimage.py HFS_START) without the entries of the boot volume and
 * the payload, and zeros up to its first volume */
#define MB_VOLUMES 96
static int is_mac(const u8 *e) { return same((const char *)e + 48, str[S_T_HFS]); }
static int partition(int d, const int *to, int n)
{
	u32 nmap = 0, k, at = first_block(d), i, fh = 0, left, r = 0, all = head_blocks(d);
	u8 *buf = AllocVec(MB_HEAD, MEMF_PUBLIC);
	int rc = 0, zeros = 0, o, bare = mac_only(d);
	if (!buf) return -1;
	memcpy(buf, macboot, MB_HEAD);
	if (bare) zero(buf + 512 * MB_VOLUMES, MB_HEAD - 512 * MB_VOLUMES);
	for (i = 1; i <= macboot_nmap; i++) {
		const u8 *e = macboot + 512 * i;
		if (bare && (is_mac(e) || same((const char *)e + 48, str[S_T_PAY]))) continue;
		memcpy(buf + 512 * ++nmap, e, 512);
	}
	if (nmap + n > 63 || (!bare && !(fh = Open(str[S_MACBOOT], MODE_OLDFILE)))) { FreeVec(buf); return -1; }
	zero(buf + 512 * (1 + nmap), 512 * (63 - nmap));
	pbe32(buf + 4, dk[d].blocks);
	for (o = 0; o < n; o++) {
		const struct part *p = &pt[to[o]];
		u8 *e = buf + 512 * ++nmap;
		e[0] = 'P'; e[1] = 'M';
		pbe32(e + 8, at); pbe32(e + 12, p->mb * 2048); pbe32(e + 84, p->mb * 2048);
		scpy((char *)e + 16, part_title(p), 32);
		scpy((char *)e + 48, str[p->sys == MAC ? S_T_HFS : S_DEVNAME], 32);
		e[91] = p->sys == MAC ? 0xB7 : 0x33;
		at += p->mb * 2048;
	}
	for (i = 1; i <= nmap; i++) pbe32(buf + 512 * i + 4, nmap);
	written = 1;
	if (write_blocks(0, buf, MB_HEAD)) rc = -1;
	if (fh) Seek(fh, MB_HEAD, OFFSET_BEGINNING);
	for (at = MB_HEAD / 512; at < all && !rc; at += k) {
		int out = bare || (r < nrun && at >= run[r].first);
		left = (bare ? all : out ? run[r].first + run[r].blocks : r < nrun ? run[r].first : all) - at;
		k = left < MB_HEAD / 512 ? left : MB_HEAD / 512;
		if (out) {
			if (!zeros) zero(buf, MB_HEAD);
			if (k == left) r++;
		} else if (Read(fh, buf, k * 512) != (s32)(k * 512)) rc = -1;
		zeros = out;
		if (!rc && write_blocks(at, buf, k * 512)) rc = -1;
		if (progress) progress((at + k) / 2);
	}
	FreeVec(buf);
	if (fh) Close(fh);
	return rc;
}

/* ---- Workbench partitions that are on a hard drive: the AmigaDOS volumes with S/Startup-Sequence ---- */
struct vol { char dev[8], name[32]; s32 id; u32 mb, free_kb; struct states st; };
static struct vol *vo;                   /* [MAXDEV] */
static int nvol;

static void scan_volumes(void)
{
	static struct InfoData inf __attribute__((aligned(4)));
	struct Process *me = FindTask(0);
	APTR window = me->pr_WindowPtr;
	int n = list_devs(0x7F & ~cdmask, 1), k;
	me->pr_WindowPtr = (APTR)-1;                     /* a partition without a volume opens no requester */
	for (k = nvol = 0; k < n; k++) {
		struct vol *v = &vo[nvol];
		char path[32];
		u32 a[1] = { (u32)devs[k].name }, l;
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
		nvol++;
	}
	me->pr_WindowPtr = window;
}
/* KB that a volume needs free for its chosen extras: with extension blocks and drawers */
static u32 vol_need(const struct vol *v) { u32 kb = extras_kb(&v->st); return kb ? kb + kb / 50 + 16 : 0; }

/* the file .backdrop of a release copied to dev (the icons that its Workbench shows outside their windows), which has another
 * name on the CD, so that the install system's Workbench does not show them; a release without one is as it should be */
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
/* for the window: the number of volumes (ord), the one at hand (from 1 on, 0: not begun), how many are done, and how many extras
 * are not on each of them */
static struct { int n, at, in, miss[MAXPART]; } work;
static void (*next_step)(u32 kb);        /* the step at hand is done, the next one writes about kb KB */
static void (*watch)(const char *dev);   /* the bar follows what is written to that volume */
static void step(u32 kb) { if (next_step) next_step(kb); }
static void look_at(const char *dev) { if (watch) watch(dev); }

/* ord for all disks that are set up anew, disk after disk: the number of volumes */
static int work_order(void)
{
	int d, n = 0;
	for (d = 0; d < ndisk; d++) if (dk[d].fresh) n += order(d, ord + n);
	return n;
}

/* is the disk still the one that was chosen: a disk of that size at that ID */
static int same_disk(const struct disk *d)
{
	struct DriveGeometry g;
	zero(&g, sizeof g);
	io->io_Command = TD_GETGEOMETRY; io->io_Data = &g; io->io_Length = sizeof g;
	return !DoIO(io) && g.dg_DeviceType == 0 && g.dg_SectorSize == 512 && g.dg_TotalSectors == d->blocks;
}

/* a Mac volume made on its partition at block at */
static int mac_read(u32 lba, u8 *to, u32 bytes) { return read_blocks(lba, to, bytes); }
static int make_mac(const struct part *p, u32 at)
{
	struct mac_medium m = { at, p->mb * 2048, mac_read, write_blocks, progress };
	int rc;
	set_status(S_FORMAT, p->name);
	if (dev_open(dk[p->disk].id)) return fail_on(p->name, S_R_FORMAT, 0, 0);
	rc = mac_format(&m, p->name);
	CloseDevice(io);
	if (rc) return fail_on(p->name, S_R_FORMAT, 0, 0);
	add_fmt(0, S_E_MAC, (u32)p->name, 0, 0);
	return 0;
}
/* the mount entries of the Mac volumes on the Workbench partition on dev with the text from in them, each changed to have the text to
 * instead when that is not 0: how many. With the handler's option WRITE (docs/cd-hfs.md) beside HFSFIRST they take writes */
#define MACENTRIES 4
static int mac_entries(const char *dev, const char *from, const char *to)
{
	static char path[40];
	u32 a[2] = { (u32)dev, 0 };
	int n = 0;
	for (; a[1] < MACENTRIES; a[1]++) {
		u32 fh;
		s32 got = 0, k, tail;
		const char *rest = 0;
		fmt(path, str[S_MACENTRY], a);
		if ((fh = Open(path, MODE_OLDFILE)) != 0) { got = Read(fh, filebuf, FILEBUF - 1); Close(fh); }
		filebuf[got > 0 ? got : 0] = 0;
		for (k = 0; k < got && !(rest = after((char *)filebuf + k, from)); k++) ;
		if (!rest) continue;
		if (!to) { n++; continue; }
		tail = got - (s32)(rest - (char *)filebuf);
		if (!(fh = Open(path, MODE_NEWFILE))) continue;
		if (Write(fh, filebuf, k) == k && Write(fh, to, slen(to)) == (s32)slen(to) && Write(fh, rest, tail) == tail) n++;
		Close(fh);
	}
	return n;
}
static void mac_writes(const char *dev, const char *title)
{
	if (mac_entries(dev, str[S_MACCTL], str[S_MACCTLW]) < MACENTRIES) add_fmt(2, S_E_READONLY, (u32)title, 0, 0);
}

/* a volume made on its partition at block at: formatted, and its release with what is chosen for it */
static int make_volume(int o, u32 at)
{
	static char cmd[64], colon[12], name[8];
	struct part *p = &pt[ord[o]];
	struct sys *s = p->sys >= 0 ? &sy[p->sys] : 0;
	u32 a[2] = { (u32)name };
	s32 rc;
	int k;
	if (p->sys == MAC) return make_mac(p, at);
	if (mount(dk[p->disk].id, at, p->mb * 2048, mounted++, name)) return fail_on(part_title(p), S_R_MOUNT, 0, 0);
	fmt(colon, str[S_COLON], a);
	set_status(S_FORMAT, p->name);
	Delay(50);                               /* the handler process starts */
	Inhibit(colon, DOSTRUE);
	rc = (s32)Format(colon, p->name, ID_FFS_DISK);
	Inhibit(colon, DOSFALSE);
	if (!rc) return fail_on(part_title(p), S_R_FORMAT, 0, 0);
	if (!s) { add_fmt(0, S_E_EMPTY, (u32)p->name, 0, 0); return 0; }
	set_status(S_COPY, s->title);
	a[0] = (u32)s->dev; a[1] = (u32)name;
	fmt(cmd, str[S_COPYCMD], a);
	look_at(name);
	rc = run_command(cmd, str[S_NIL]);
	look_at(0);
	if (rc < 0 || rc > 5 || put_backdrop(name)) return fail_on(s->title, S_R_COPY, 0, 0);
	step(extras_kb(&p->st));
	look_at(name);
	work.miss[o] = put_extras(name, s->title, &p->st, 0);
	for (k = 0; k < npart && pt[k].sys != MAC; k++) ;
	if (k < npart) mac_writes(name, s->title);
	look_at(0);
	return 0;
}

/* the disks chosen set up anew, one after the other; nothing is written to another one. All that can be checked is
 * checked before the first write; result text in status/reason */
static int install(void)
{
	int d, k, o, disks = 0;
	lacking = 0; written = 0; work.n = work_order(); work.at = work.in = 0;
	for (d = 0; d < ndisk; d++) if (dk[d].fresh) { disks++; if (!count_on(d)) return fail_on(0, S_P_NOVOLUME, (u32)dk[d].id, 0); }
	if (!disks) return fail(-1, S_R_NODISK);
	for (k = 0; k < npart; k++) {
		struct part *p = &pt[k];
		struct sys *s = p->sys >= 0 ? &sy[p->sys] : 0;
		u32 a[1];
		int id;
		if (!dk[p->disk].fresh) return fail(-1, S_R_NODISK);
		if (s && !find_dev(s->start, cdmask, s->dev)) return fail(p->sys, S_R_SOURCE);
		if (!(id = wrong(k, a))) continue;
		if (id == S_MOST || id == S_NOROOM) return fail(-1, S_R_TOOBIG);
		return fail_on(part_title(p), id == S_LEAST ? S_R_SMALL : id, a[0], 0);
	}
	for (d = 0, o = 0; d < ndisk; d++) {
		u32 at;
		int m = count_on(d), bad;
		if (!dk[d].fresh) continue;
		at = first_block(d);
		work.at = o + 1;
		set_status(S_PART, (char *)dk[d].id);
		step(head_blocks(d) / 2);
		if (dev_open(dk[d].id)) return fail_on(0, S_R_WRITE, (u32)dk[d].id, 0);
		bad = !same_disk(&dk[d]);
		if (!bad) { inhibit_unit(dk[d].id); bad = partition(d, ord + o, m); }
		CloseDevice(io);
		if (bad) return fail_on(0, S_R_WRITE, (u32)dk[d].id, 0);
		for (; m--; o++) {
			const struct part *p = &pt[ord[o]];
			work.at = o + 1; work.miss[o] = 0;
			step(p->sys >= 0 ? sy[p->sys].kb : p->sys == MAC ? MAC_KB(p->mb) : 0);
			if (make_volume(o, at)) return -1;
			work.in = o + 1;
			at += p->mb * 2048;
		}
	}
	step(0);
	set_status(formatting ? S_DONEF : S_DONE, 0);
	return 0;
}

/* the chosen extras on a Workbench partition that is there */
static int install_extras(struct vol *v)
{
	int writes;
	lacking = 0; written = 0; work.n = work.at = 1; work.in = work.miss[0] = 0;
	if (!v) return fail(-1, S_R_NOSYS);
	if (v->st.read <= 0 && read_states(v->dev, v->name, &v->st)) return fail_on(v->name, S_R_EXTRAS, 0, 0);
	if (!v->st.on) return fail_on(v->name, S_R_NOEXTRA, 0, 0);
	if (vol_need(v) > v->free_kb) return fail_on(v->name, S_R_FULL, v->free_kb, vol_need(v));
	writes = mac_entries(v->dev, str[S_MACCTLW], 0) > 0;     /* InstallExtras puts the CD's entries in their place */
	written = 1;
	step(extras_kb(&v->st));
	look_at(v->dev);
	work.miss[0] = put_extras(v->dev, v->name, &v->st, 1);
	if (writes) mac_writes(v->dev, v->name);
	look_at(0);
	work.in = 1;
	step(0);
	set_status(S_DONE, 0);
	return 0;
}

/* a release's extras as they can be had from the CD (sy[k].st): 0, or -1 with the reason */
static int read_system(int k)
{
	if (!find_dev(sy[k].start, cdmask, sy[k].dev)) return fail(k, S_R_SOURCE);
	return read_states(sy[k].dev, sy[k].title, &sy[k].st) ? fail(k, S_R_EXTRAS) : 0;
}

/* ---- window ----
 * The same on every page: one or two lists of what there is, beside or below them the details of the line selected, below these
 * what stands in the way, and the buttons. Every place is computed from the font and the window's size (measure_font, the make_
 * functions); the lists take the room that is left, a longer one scrolls. GadTools makes the buttons, the fields and the scrollers,
 * the rest is drawn here: lists (marks, groups, ghosted lines), the band, lines of text */
enum { G_PROCEED = 1, G_BACK, G_ABORT, G_HELP, G_NEW, G_DELETE, G_WHOLE, G_FIT, G_ALL, G_NONE, G_REC, G_NAME, G_SIZE, G_FIRST, G_SECOND, G_LIST };
/* the window's pages: the steps in their order, then the progress, and a text with one or two buttons (ask) */
enum { P_START, P_DISKS, P_PARTS, P_COMPAT, P_SUMMARY, P_WORK, P_TEXT };
enum { WAY_DISK, WAY_ADD };
#define GAP 6                            /* between things, and to the window's border */
static struct Gadget *glist, *g_proceed, *g_new, *g_delete, *g_whole, *g_fit, *g_name, *g_size;
static void *vi;
static struct TextAttr topaz8 = { (STRPTR)"topaz.font", 8, 0, 0 }, *attr = &topaz8;
static struct TextFont *font;
static int fh, lh, bh;                      /* heights: the font, a line of a list, a button */
static int ix, iy, iw, ih;                  /* the window's inside */
static int page = P_TEXT, way, curd = -1, curv = -1;     /* the page, the way, the disk shown, the Workbench partition that is there */
static u32 fillpen = 3, filltext = 1, shinepen = 2, textpen = 1, highpen = 2;
static int problem;                         /* Proceed can not be used */

static int tw(const char *s)
{
	static struct RastPort rp;
	if (!rp.Font || rp.Font != font) { InitRastPort(&rp); SetFont(&rp, font); }
	return (int)TextLength(&rp, s, slen(s));
}
static int button_w(int id) { return tw(str[id]) - tw("_") + 2 * GAP + 4; }
static int sum_w(const int *id, int n) { int w = GAP, k; for (k = 0; k < n; k++) w += button_w(id[k]) + GAP; return w; }
static const int steps_row[4] = { S_GO, S_BACK, S_HELP, S_ABORT }, volume_row[4] = { S_NEW, S_DELETE, S_WHOLE, S_FIT }, choice_row[4] = { S_ALL, S_NONE, S_RECOMMENDED, S_FIT };
#define BAND_H (2 * lh + 12)
/* the heights that follow from the font; the smallest inside of the window, with lists of five lines on the page
 * Partitions */
static void measure_font(int *w, int *h)
{
	int a = sum_w(steps_row, 4), b = sum_w(volume_row, 4), c = sum_w(choice_row, 4), d = tw(str[S_VOLNAME]) + tw(str[S_SIZE]) + 26 * tw("0") + 6 * GAP;
	fh = font->tf_YSize; lh = fh + 1; bh = fh + 6;
	*w = a > b ? a : b;
	if (c > *w) *w = c;
	if (d > *w) *w = d;
	*h = fh + 4 + 5 * lh + 10 + BAND_H + 2 + fh + 2 + 2 * (bh + 2) + fh + 4 + bh + 3;
}

static void set_attr(struct Gadget *g, u32 tag, u32 val)
{
	struct TagItem tg[2] = { { tag, val }, { TAG_END, 0 } };
	if (win && g) GT_SetGadgetAttrsA(g, win, 0, tg);
}
static void ghost(struct Gadget *g, int off) { if (g && ((g->Flags & GFLG_DISABLED) != 0) != (off != 0)) set_attr(g, GA_Disabled, (u32)(off != 0)); }

/* ---- drawing: text, boxes */
static void fill(int x0, int y0, int x1, int y1, u32 pen)
{
	if (x1 < x0 || y1 < y0) return;
	SetAPen(win->RPort, pen);
	RectFill(win->RPort, x0, y0, x1, y1);
}
static void box(int x0, int y0, int x1, int y1, u32 pen)
{
	fill(x0, y0, x1, y0, pen); fill(x0, y1, x1, y1, pen);
	fill(x0, y0, x0, y1, pen); fill(x1, y0, x1, y1, pen);
}
/* s at x, y (top of the letters) in at most w pixels, what does not fit cut with "..."; returns its width */
static int draw_text(int x, int y, int w, const char *s, u32 pen)
{
	struct RastPort *rp = win->RPort;
	u32 n = slen(s);
	int dots = tw(str[S_DOTS]), all = (int)TextLength(rp, s, n), cut_off = all > w;
	if (cut_off) { while (n && (int)TextLength(rp, s, n) + dots > w) n--; }
	if (cut_off && !n) return 0;
	SetAPen(rp, pen); SetDrMd(rp, 0);
	Move(rp, x, y + font->tf_Baseline);
	Text(rp, s, n);
	if (cut_off) Text(rp, str[S_DOTS], 3);
	SetDrMd(rp, 1);
	return cut_off ? w : all;
}
static u32 hash(u32 h, const char *s) { while (*s) h = h * 33 + (u8)*s++; return h * 33 + 1; }

/* lines of text in places of their own, each drawn again only when it is another one */
enum { T_HEAD, T_INFO, T_ABOUT1, T_ABOUT2, T_STATUS, T_PERCENT, T_COUNT };
static struct { int x, y, w; char s[160]; u32 drawn; } txt[T_COUNT];
static void draw_line(int t, int whole)
{
	u32 h = hash(7, txt[t].s);
	if (!txt[t].w || (!whole && h == txt[t].drawn)) return;
	txt[t].drawn = h;
	if (!whole) fill(txt[t].x, txt[t].y, txt[t].x + txt[t].w - 1, txt[t].y + fh - 1, 0);
	draw_text(txt[t].x, txt[t].y, txt[t].w, txt[t].s, t == T_HEAD ? highpen : textpen);
}
static void set_line(int t, const char *s) { scpy(txt[t].s, s, sizeof txt[t].s); if (win) draw_line(t, 0); }
static void line_at(int t, int x, int y, int w) { txt[t].x = x; txt[t].y = y; txt[t].w = w; txt[t].s[0] = 0; txt[t].drawn = 0; }

/* ---- lists */
enum { M_NONE, M_BOX, M_BOXED, M_RADIO, M_RADIOED, M_PLACE };         /* a line's mark: not ticked, ticked; M_PLACE: room for one */
struct row { int mark, ghost, head, indent, star; char left[200], right[72]; };
#define MAXVIS 160                       /* lines in view */
struct list {
	int x, y, w, rows;               /* its frame and its lines in view; rows 0: the page has no such list */
	int n, top, sel;                 /* lines, the first in view, the one selected (-1: none, the list is only read) */
	void (*row)(int i, struct row *r);
	struct Gadget *scroller;
	u32 drawn[MAXVIS];
};
static struct list li[2];
static int focus;                           /* the list that the cursor keys move in */
#define MARK_W (fh + 6)

static void the_row(struct list *l, int i, struct row *r)
{
	r->mark = r->ghost = r->head = r->indent = r->star = 0; r->left[0] = r->right[0] = 0;
	l->row(i, r);
}
/* an ellipse of w x h pixels, filled; w, h below 200 */
static void disc(int x, int y, int w, int h, u32 pen)
{
	int j, n;
	for (j = 0; j < h; j++) {
		int dy = (2 * j + 1 - h) * w, most = w * h;
		for (n = 0; 2 * n < w - 1; n++) { int dx = (2 * n + 1 - w) * h; if ((u32)(dx * dx) / 4 + (u32)(dy * dy) / 4 <= (u32)(most * most) / 4) break; }
		fill(x + n, y + j, x + w - 1 - n, y + j, pen);
	}
}
static void draw_mark(int x, int y, const struct row *r, u32 pen, u32 back)
{
	int w = fh + 2, b = y + fh - 1, k;
	if (r->mark == M_NONE || r->mark == M_PLACE) return;
	if (r->mark == M_RADIO || r->mark == M_RADIOED) {
		disc(x, y, w, fh, pen);
		disc(x + 1, y + 1, w - 2, fh - 2, back);
		if (r->mark == M_RADIOED) disc(x + 3, y + 2, w - 6, fh - 4, pen);
		return;
	}
	box(x, y, x + w - 1, b, pen);
	if (r->mark != M_BOXED) return;
	for (k = 0; k < 2; k++) {
		Move(win->RPort, x + 2 + k, y + fh / 2); Draw(win->RPort, x + w / 2 - 2 + k, b - 2); Draw(win->RPort, x + w - 4 + k, y + 2);
	}
}
static void draw_list(int which, int whole)
{
	static struct row r;
	struct list *l = &li[which];
	int v;
	if (!l->rows) return;
	if (whole) {
		struct TagItem tg[3] = { { GT_VisualInfo, (u32)vi }, { GTBB_Recessed, 1 }, { TAG_END, 0 } };
		DrawBevelBoxA(win->RPort, l->x, l->y, l->w, l->rows * lh + 4, tg);
	}
	for (v = 0; v < l->rows; v++) {
		static UWORD shade[2] = { 0x8888, 0x2222 };
		int i = l->top + v, x0 = l->x + 2, x1 = l->x + l->w - 3, y = l->y + 2 + v * lh, x, w, on = i == l->sel && l->sel >= 0, full = on && which == focus;
		int next = l->sel >= 0 && i + 1 == l->sel && which != focus;      /* the frame of the next line is in this one's last row */
		u32 h = 5, pen = full ? filltext : textpen;
		if (i < l->n) {
			the_row(l, i, &r);
			h = hash(hash(h * 16 + (u32)r.star * 8 + (u32)r.mark, r.left) * 4 + (u32)r.ghost * 2 + (u32)r.head, r.right) * 8 + (u32)next * 4 + (u32)on * 2 + (u32)full;
		}
		if (!whole && h == l->drawn[v]) continue;
		l->drawn[v] = h;
		fill(x0, y, x1, y + lh - 1, full ? fillpen : 0);
		if (!v) fill(x0, y - 1, x1, y - 1, 0);
		if (i >= l->n) continue;
		x = x0 + 4 + r.indent * MARK_W;
		if (r.head && !full) pen = highpen;
		if (r.star) draw_text(x0 + 4, y, MARK_W, str[S_STAR], pen);
		draw_mark(x, y, &r, pen, full ? fillpen : 0);
		if (r.mark) x += MARK_W;
		w = tw(r.right);
		if (w) draw_text(x1 - 3 - w, y, w, r.right, pen);
		draw_text(x, y, x1 - 3 - w - (w ? GAP : 0) - x, r.left, pen);
		if (r.ghost) {
			struct RastPort *rp = win->RPort;
			SetAPen(rp, full ? fillpen : 0); SetDrMd(rp, 0);
			rp->AreaPtrn = shade; rp->AreaPtSz = 1;
			RectFill(rp, x0 + 1, y, x1 - 1, y + lh - 1);
			rp->AreaPtrn = 0; rp->AreaPtSz = 0; SetDrMd(rp, 1);
		}
	}
	v = l->sel - l->top;                     /* the selected line of the list without the keys: a frame around its text */
	if (which != focus && l->sel >= 0 && l->sel < l->n && v >= 0 && v < l->rows) box(l->x + 2, l->y + 1 + v * lh, l->x + l->w - 3, l->y + 1 + (v + 1) * lh, textpen);
	SetAPen(win->RPort, textpen);
}
/* the list with another number of lines, or its selected line brought into view */
static void list_to(struct list *l, int n, int sel_line, int view)
{
	int top = l->top;
	l->n = n; l->sel = sel_line < n ? sel_line : n - 1;
	if (view && l->sel >= 0) {
		if (l->sel < top) top = l->sel;
		if (l->sel == 1 && top == 1) top = 0;            /* a group's name above the first line */
		if (l->sel >= top + l->rows) top = l->sel - l->rows + 1;
	}
	if (top > n - l->rows) top = n - l->rows;
	l->top = top < 0 ? 0 : top;
	if (win && l->scroller) {
		struct TagItem tg[4] = { { GTSC_Top, (u32)l->top }, { GTSC_Total, (u32)n }, { GTSC_Visible, (u32)l->rows }, { TAG_END, 0 } };
		GT_SetGadgetAttrsA(l->scroller, win, 0, tg);
	}
}
/* the line at x, y, or -1; mark: on its mark */
static int list_hit(const struct list *l, int x, int y, int *mark)
{
	static struct row r;
	int v = (y - l->y - 2) / lh, i = l->top + v;
	if (!l->rows || l->sel < 0 || y < l->y + 2 || v >= l->rows || i >= l->n || x < l->x || x >= l->x + l->w) return -1;
	the_row((struct list *)l, i, &r);
	if (r.head) return -1;
	*mark = r.mark && x < l->x + 6 + (r.indent + 1) * MARK_W;
	return i;
}
/* the selected line d lines further, group names passed over */
static int list_step(struct list *l, int d)
{
	static struct row r;
	int i = l->sel, to = i, left = d < 0 ? -d : d, one = d < 0 ? -1 : 1;
	for (i += one; left && i >= 0 && i < l->n; i += one) {
		the_row(l, i, &r);
		if (!r.head) { to = i; left--; }
	}
	return to;
}

/* ---- the band: a disk over the window's width, its parts as blocks in their order, each as wide as its share and none
 * narrower than BAND_MIN. Told apart by pattern: what is fixed is dotted, a volume white with a strip below whose filled
 * part is the part of it that is in use, a Mac volume with a striped strip, free room plain, what can not be used striped; the selected block has a thick outline.
 * The right edge of a volume can be dragged: it grows into the free room, down to its smallest size. The caller has the
 * sizes: it fills the list (n = 0, band_add for each), draws, and takes what band_press and band_drag return */
enum { B_FIXED, B_PART, B_MAC, B_FREE, B_KEPT };
#define IS_VOLUME(kind) ((kind) == B_PART || (kind) == B_MAC)
struct block { int kind, no; const char *name; u32 mb, filled, least; };     /* no: its number, 0: none */
#define MAXBLOCK 68                      /* a partition map of 63 entries, and what is not in it */
#define BAND_MIN 12
struct band {
	struct block b[MAXBLOCK];
	int n, selected;                         /* the block with the thick outline, -1: none */
	int x, y, w, h;                          /* in the window */
	int edge[MAXBLOCK + 1];                  /* left edges of the blocks, and the end */
	u32 mb, px;                              /* MB for so many pixels, the narrowest blocks left out */
	int held, from;                          /* the block whose right edge is dragged, -1: none; the pointer at the start */
	u32 held_mb, held_room, held_scale, held_px;      /* at the start: its MB, the free ones, mb and px */
	int next;                                /* the partition beside the one held, which gives what is not free, -1: none */
	u32 next_mb;                             /* its MB at the start */
	u32 drawn;
};

static void band_add(struct band *d, int kind, int no, const char *name, u32 mb, u32 filled, u32 least)
{
	struct block *b = &d->b[d->n];
	if (!mb || d->n >= MAXBLOCK) return;
	b->kind = kind; b->no = no; b->name = name; b->mb = mb; b->filled = filled; b->least = least;
	d->n++;
}

static void band_layout(struct band *d)
{
	static int width[MAXBLOCK];
	int k, again;
	u32 mb = 0, px = (u32)d->w, narrow = px / (u32)(d->n ? d->n : 1);
	if (narrow > BAND_MIN) narrow = BAND_MIN;
	for (k = 0; k < d->n; k++) { mb += d->b[k].mb; width[k] = 0; }
	do for (k = 0, again = 0; k < d->n; k++) if (!width[k] && mb && d->b[k].mb * px / mb < narrow) {
		width[k] = (int)narrow; px -= narrow; mb -= d->b[k].mb; again = 1;
	} while (again);
	d->mb = mb; d->px = px;
	for (k = 0, d->edge[0] = d->x; k < d->n; k++) {
		if (!width[k]) { width[k] = (int)(d->b[k].mb * px / mb); px -= (u32)width[k]; mb -= d->b[k].mb; }
		d->edge[k + 1] = d->edge[k] + width[k];
	}
}

static void band_draw(struct band *d, int whole)
{
	static UWORD dots[2] = { 0x5555, 0xAAAA }, stripes[4] = { 0x1111, 0x2222, 0x4444, 0x8888 };
	struct RastPort *rp = win->RPort;
	u32 h = (u32)d->selected + 9;
	int k;
	for (k = 0; k < d->n; k++) h = (hash(h, d->b[k].name) * 33 + d->b[k].mb) * 33 + d->b[k].filled * 8 + (u32)d->b[k].kind;
	if (!whole && h == d->drawn) return;
	d->drawn = h;
	band_layout(d);
	for (k = 0; k < d->n; k++) {
		const struct block *b = &d->b[k];
		int l = d->edge[k], e = d->edge[k + 1] - 1, t = k == d->selected ? 2 : 1, y = d->y, f = y + d->h - 1, room = e - l - 5;
		u32 a[2] = { b->mb };
		char mb[12], no[8], name[48];
		box(l, y, e, f, textpen);
		if (t > 1) box(l + 1, y + 1, e - 1, f - 1, textpen);
		if (e - l < 2 * t) continue;
		SetBPen(rp, 0);
		SetAPen(rp, IS_VOLUME(b->kind) ? shinepen : b->kind == B_FREE || b->kind == B_KEPT ? 0 : textpen);
		if (b->kind == B_FIXED) { rp->AreaPtrn = dots; rp->AreaPtSz = 1; }
		RectFill(rp, l + t, y + t, e - t, IS_VOLUME(b->kind) ? f - 8 : f - t);
		rp->AreaPtrn = 0; rp->AreaPtSz = 0;
		if (b->kind == B_PART) {
			int in = e - l + 1 - 2 * t, w = b->filled >= b->mb ? in : (int)((u32)in * b->filled / b->mb);
			if (!w && b->filled) w = 1;
			fill(l + t, f - 7, e - t, f - 7, textpen);
			fill(l + t, f - 6, l + t + w - 1, f - t, fillpen);
			fill(l + t + w, f - 6, e - t, f - t, 0);
		}
		if (b->kind == B_MAC) {
			fill(l + t, f - 7, e - t, f - 7, textpen);
			SetAPen(rp, textpen);
			rp->AreaPtrn = stripes; rp->AreaPtSz = 2;
			RectFill(rp, l + t, f - 6, e - t, f - t);
			rp->AreaPtrn = 0; rp->AreaPtSz = 0;
		}
		if (b->kind == B_FIXED) continue;        /* no text on the dots */
		fmt(mb, str[S_MB], a);
		a[0] = (u32)b->no; a[1] = (u32)b->name;
		fmt(no, str[S_NUMBER], a);
		if (b->no) fmt(name, str[S_NUMBERED], a); else { scpy(name, b->name, sizeof name); no[0] = 0; }
		if (tw(name) <= room || room >= 10 * tw("0")) draw_text(l + 4, y + 3, room, name, textpen);
		else if (tw(no) <= room + 2) draw_text(l + 4, y + 3, room + 2, no, textpen);
		if (tw(mb) <= room) draw_text(l + 4, y + 3 + lh, room, mb, textpen);
	}
	SetAPen(rp, textpen);
}

/* the button pressed at x, y: the block there (-1: not on the band), and the drag begun when it is on the edge of one */
static int band_press(struct band *d, int x, int y)
{
	int k, hit = -1, best = 5;
	d->held = -1;
	if (y < d->y || y >= d->y + d->h || x < d->x - 4 || x > d->x + d->w + 4) return -1;
	for (k = 0; k < d->n; k++) {
		int off = x - d->edge[k + 1];
		if (x >= d->edge[k] && x < d->edge[k + 1]) hit = k;
		if (off < 0) off = -off;
		if (IS_VOLUME(d->b[k].kind) && off < best) { best = off; d->held = k; }
	}
	if (d->held < 0) return hit;
	d->from = x; d->held_mb = d->b[d->held].mb; d->held_scale = d->mb; d->held_px = d->px ? d->px : 1;
	for (k = 0, d->held_room = 0; k < d->n; k++) if (d->b[k].kind == B_FREE) d->held_room += d->b[k].mb;
	d->next = d->held + 1 < d->n && IS_VOLUME(d->b[d->held + 1].kind) ? d->held + 1 : -1;
	d->next_mb = d->next >= 0 ? d->b[d->next].mb : 0;
	return d->held;
}
/* the MB of the block whose edge is dragged, with the pointer at x */
static u32 band_drag(const struct band *d, int x)
{
	s32 mb = (s32)d->held_mb + (s32)((long long)(x - d->from) * (s32)d->held_scale / (s32)d->held_px), most = (s32)(d->held_mb + d->held_room);
	u32 least = d->b[d->held].least;
	if (d->next >= 0 && d->next_mb > d->b[d->next].least) most += (s32)(d->next_mb - d->b[d->next].least);
	if (most > PART_MB) most = PART_MB;
	if (mb > most) mb = most;
	return mb < (s32)least ? least : (u32)mb;
}

/* ---- the bar of the progress: written of all that is to be written, in KB */
static int bar_x, bar_y, bar_w;
static u32 bar_total, bar_before, bar_step, bar_at, bar_px;       /* before the step at hand, the step, the farthest so far, drawn */
static void draw_bar(int whole)
{
	u32 px = bar_total ? bar_at * ((u32)(bar_w - 4) / 4) / bar_total * 4 : 0;
	u32 a[1] = { bar_total ? bar_at / ((bar_total + 99) / 100) : 0 };
	char t[8];
	if (whole) {
		struct TagItem tg[3] = { { GT_VisualInfo, (u32)vi }, { GTBB_Recessed, 1 }, { TAG_END, 0 } };
		DrawBevelBoxA(win->RPort, bar_x, bar_y, bar_w, bh, tg);
	}
	if (px && (whole || px > bar_px)) fill(bar_x + 2, bar_y + 1, bar_x + 1 + (int)px, bar_y + bh - 2, fillpen);
	bar_px = px;
	if (bar_total && bar_at >= bar_total) a[0] = 100;
	fmt(t, str[S_W_PERCENT], a);
	set_line(T_PERCENT, t);
}
static void bar_to(u32 kb)
{
	kb = bar_before + (kb < bar_step ? kb : bar_step);
	if (kb <= bar_at) return;
	bar_at = kb;
	draw_bar(0);
}
static void show_work(void)
{
	if (page != P_WORK) return;
	list_to(&li[0], work.n, -1, 0);
	if (work.at > li[0].top + li[0].rows || work.at <= li[0].top) { li[0].top = work.at > li[0].rows ? work.at - li[0].rows : 0; list_to(&li[0], work.n, -1, 0); }
	draw_list(0, 0);
}
static void bar_step_on(u32 kb)
{
	bar_to(bar_step);
	bar_before += bar_step; bar_step = kb;
	show_work();
}
static void bar_wrote(u32 kb) { drain(); bar_to(kb); }

static u32 watch_lock, watch_base;
static struct InfoData watch_info __attribute__((aligned(4)));
static u32 watch_kb(void)
{
	if (!watch_lock || !Info(watch_lock, &watch_info)) return 0;
	return (u32)watch_info.id_NumBlocksUsed / 2 * ((u32)watch_info.id_BytesPerBlock / 512);
}
static void watch_volume(const char *dev)
{
	char path[12];
	u32 a[1] = { (u32)dev };
	if (watch_lock) { measure(); UnLock(watch_lock); }
	watch_lock = 0;
	if (!dev) return;
	fmt(path, str[S_COLON], a);
	watch_lock = Lock(path, SHARED_LOCK);
	watch_base = watch_kb();
}
static void measure(void)
{
	u32 kb = watch_kb();
	if (kb > watch_base) bar_to(kb - watch_base);
}
static void show_status_win(void)
{
	u32 a[3] = { (u32)work.at, (u32)work.n, (u32)status };
	char t[160];
	if (page != P_WORK) { set_line(T_STATUS, status); return; }
	if (work.at && way == WAY_DISK) fmt(t, str[S_W_STEP], a); else scpy(t, status, sizeof t);
	set_line(T_HEAD, t);
	show_work();
}

/* ---- the lines of the lists */
/* what is to be done: install on disks, or one of the Workbench partitions on them */
static void row_start(int i, struct row *r)
{
	if (i == 0) { r->mark = way == WAY_DISK ? M_RADIOED : M_RADIO; scpy(r->left, str[S_WAY_DISK], sizeof r->left); return; }
	if (i == 1) { r->head = 1; scpy(r->left, str[S_WAY_ADD], sizeof r->left); return; }
	if (!nvol) { r->head = r->ghost = r->indent = 1; scpy(r->left, str[S_P_NOVOL], sizeof r->left); return; }
	{
		const struct vol *v = &vo[i - 2];
		u32 a[2] = { (u32)v->id, v->mb };
		r->mark = way == WAY_ADD && curv == i - 2 ? M_RADIOED : M_RADIO;
		scpy(r->left, v->name, sizeof r->left);
		fmt(r->right, str[S_IDMB], a);
	}
}
static void row_disk(int i, struct row *r)
{
	const struct disk *d = &dk[i];
	u32 a[3] = { (u32)d->id, (u32)d->on, (u32)d->name }, b[2] = { (u32)str[d->fresh ? S_FRESH : S_KEPT], d->blocks / 2048 };
	static char t[600];
	char why[40];
	r->mark = d->fresh ? M_BOXED : M_BOX;
	if (d->why) { why_not(d, why); b[0] = (u32)why; r->mark = M_PLACE; r->ghost = 1; }
	fmt(t, str[d->name[0] ? S_DISKLINE : S_DISKLINE2], a);
	scpy(r->left, t, sizeof r->left);
	fmt(r->right, str[S_STATEMB], b);
}
static int copies(int s) { int n = 0, k; for (k = 0; k < npart; k++) if (pt[k].sys == s) n++; return n; }
static void part_name(int k, char *to, u32 max)
{
	static char t[120];
	const char *title = pt[k].sys >= 0 ? sy[pt[k].sys].title : pt[k].sys == MAC ? str[S_MAC] : 0;
	u32 a[3] = { (u32)(k + 1), (u32)pt[k].name, (u32)title };
	fmt(t, str[title && !same(title, pt[k].name) ? S_NUMBEREDSYS : S_NUMBERED], a);
	scpy(to, t, max);
}
/* a partition, with the boot partition's mark */
static void row_part(int k, struct row *r)
{
	u32 a[2], b[2] = { pt[k].mb };
	int id = wrong(k, a);
	char why[40];
	part_name(k, r->left, sizeof r->left);
	if (id) { fmt(why, str[id], a); b[1] = (u32)why; fmt(r->right, str[S_MBWRONG], b); }
	else { b[0] = (u32)dk[pt[k].disk].id; b[1] = pt[k].mb; fmt(r->right, str[S_IDMB], b); }
	r->mark = pt[k].sys < 0 ? M_PLACE : pt[k].starts ? M_RADIOED : M_RADIO;
}
/* what is on the drive selected now: the names in its line, one a line */
static int on_line(int i, char *to, u32 max)
{
	const char *s = curd >= 0 ? dk[curd].on : "", *e;
	int n = 0;
	for (; *s; n++) {
		u32 k;
		for (e = s; *e && !after(e, str[S_LISTSEP]); e++) ;
		k = (u32)(e - s);
		if (n == i && to) scpy(to, s, k + 1 < max ? k + 1 : max);
		s = *e ? after(e, str[S_LISTSEP]) : e;
	}
	return n;
}
static void row_on(int i, struct row *r) { on_line(i, r->left, sizeof r->left); }
/* the contents that the partition selected can have: Work, Mac or a release of the CD; the line of each, and back */
static int line_of(int s) { return s == WORK ? 0 : s == MAC ? 1 : s + 2; }
static int contents_of(int i) { return i == 0 ? WORK : i == 1 ? MAC : i - 2; }
static void row_contents(int i, struct row *r)
{
	u32 a[1];
	int s = contents_of(i);
	r->mark = sel >= 0 && pt[sel].sys == s ? M_RADIOED : M_RADIO;
	if (s < 0) { scpy(r->left, str[s == MAC ? S_MACDATA : S_EMPTY], sizeof r->left); return; }
	a[0] = (sy[s].kb + 1023) / 1024;
	scpy(r->left, sy[s].title, sizeof r->left);
	if (sy[s].st.read > 0) fmt(r->right, str[S_MB], a);
	else { r->ghost = 1; scpy(r->right, str[S_UNREAD], sizeof r->right); }
}

/* the Workbench partitions of the page Compatibility: those to be installed, or the one on a disk; "All Workbench Partitions" first
 * when there are more. col_at: the one selected, -1: all */
static int cols[MAXPART], ncol, col_at;
static struct states *col_st(int c) { return way == WAY_ADD ? &vo[curv].st : &pt[cols[c]].st; }
static int columns(void)
{
	int k;
	ncol = 0;
	if (way == WAY_ADD) ncol = 1;
	else for (k = 0; k < npart; k++) if (pt[k].sys >= 0) cols[ncol++] = k;
	if (col_at >= ncol) col_at = -1;
	if (col_at < 0 && ncol == 1) col_at = 0;
	return ncol;
}
static int all_row(void) { return ncol > 1; }
static void row_column(int i, struct row *r)
{
	int c = i - all_row();
	u32 a[1];
	if (c < 0) { scpy(r->left, str[S_ALLSYS], sizeof r->left); return; }
	if (way == WAY_ADD) scpy(r->left, vo[curv].name, sizeof r->left);
	else if (copies(pt[cols[c]].sys) > 1) part_name(cols[c], r->left, sizeof r->left);
	else { u32 b[2] = { (u32)cols[c] + 1, (u32)sy[pt[cols[c]].sys].title }; fmt(r->left, str[S_NUMBERED], b); }
	a[0] = kb_of(col_st(c)->on);
	fmt(r->right, str[S_KB], a);
}
/* the extras' lines: by their place in the window, a line with the group's name before the first of each */
static s8 vis[2 * MAXEX];                /* an extra, or -1 - the first one of a group */
static int nvis;
static void make_vis(void)
{
	const char *group = "";
	u32 last = 0;
	int i;
	for (nvis = 0; ; ) {
		int next = -1;
		for (i = 0; i < nex; i++) if (ex[i].place > last && (next < 0 || ex[i].place < ex[next].place)) next = i;
		if (next < 0) return;
		last = ex[next].place;
		if (!same(group, ex[next].group)) { group = ex[next].group; vis[nvis++] = (s8)(-1 - next); }
		vis[nvis++] = (s8)next;
	}
}
/* how many of the partitions shown have the extra chosen, and have it ghosted */
static int col_first(void) { return col_at < 0 ? 0 : col_at; }
static int col_end(void) { return col_at < 0 ? ncol : col_at + 1; }
static void row_extra(int v, struct row *r)
{
	int i = vis[v], c, on = 0, off = 0, in = 0, n = col_end() - col_first();
	u32 a[1];
	if (i < 0) { r->head = 1; scpy(r->left, ex[-1 - i].group, sizeof r->left); return; }
	for (c = col_first(); c < col_end(); c++) {
		const struct states *st = col_st(c);
		if (st->on >> i & 1) on++;
		if (st->must >> i & 1) off++;
		if (st->in >> i & 1) in++;
	}
	r->indent = 1;
	r->mark = on == n ? M_BOXED : M_BOX;
	r->ghost = off == n;
	r->star = ex[i].level == L_RECOMMENDED;          /* before the mark, where the line is indented: the title has the width */
	scpy(r->left, ex[i].title, sizeof r->left);
	a[0] = ex[i].kb;
	if (on && on < n) scpy(r->right, str[S_SOME], sizeof r->right);
	else if (in == n) scpy(r->right, str[S_IN], sizeof r->right);
	else fmt(r->right, str[S_KB], a);
}

/* the work: the volumes, and how far each is */
static void row_work(int o, struct row *r)
{
	u32 a[1] = { work.miss[o] };
	if (way == WAY_DISK) part_name(ord[o], r->left, sizeof r->left); else scpy(r->left, vo[curv].name, sizeof r->left);
	if (o < work.in) fmt(r->right, str[work.miss[o] ? S_W_LACKS : way == WAY_DISK && pt[ord[o]].sys < 0 ? S_W_MADE : S_W_IN], a);
	else if (o + 1 == work.at) scpy(r->right, str[S_W_NOW], sizeof r->right);
}

/* the text's lines: its paragraphs broken where the list ends */
#define MAXLINE 2000
static struct { const char *s; u16 n, in; } *tline;       /* [MAXLINE] */
static int nline;
static void row_text(int i, struct row *r)
{
	r->indent = 0;
	scpy(r->left, str[S_BLANKS], tline[i].in + 1u);
	{ u32 at = slen(r->left), n = tline[i].n; if (n > sizeof r->left - 1 - at) n = sizeof r->left - 1 - at; scpy(r->left + at, tline[i].s, n + 1); }
}
static void break_text(int w)
{
	int p, blank = tw(str[S_BLANKS]) / (int)slen(str[S_BLANKS]);
	for (p = nline = 0; p < npara; p++) {
		const char *s = para[p].s;
		u32 in = para[p].in;
		do {
			u32 n = slen(s), k = n;
			while (n && (int)TextLength(win->RPort, s, n) > w - (int)in * blank) { for (k = n - 1; k && s[k] != ' '; k--) ; n = k ? k : n - 1; }
			if (nline == MAXLINE) return;
			tline[nline].s = s; tline[nline].n = (u16)n; tline[nline++].in = (u16)in;
			s += n;
			while (*s == ' ') s++;
			in = para[p].in + 2u;
		} while (*s);
	}
}

/* ---- the disk shown as a band, on the page Partitions: the Mac part, its partitions, what is unused */
static struct band disk_band;
static int block_part[MAXBLOCK];            /* the volume of a block, or -1 */
static void draw_disk(int whole)
{
	static int at[MAXPART];
	struct band *d = &disk_band;
	u32 all = curd >= 0 ? dk[curd].blocks / 2048 : 0;
	int o, n;
	s32 left;
	if (page != P_PARTS || !all) return;
	n = order(curd, at); left = left_mb(curd);
	d->n = 0; d->selected = -1;
	for (o = 0; o < MAXBLOCK; o++) block_part[o] = -1;
	if (!dk[curd].fresh) band_add(d, B_KEPT, 0, str[S_B_KEPT], all, 0, 0);
	else {
		band_add(d, B_FIXED, 0, str[S_B_MAC], first_block(curd) / 2048, 0, 0);
		for (o = 0; o < n; o++) {
			const struct part *p = &pt[at[o]];
			if (at[o] == sel) d->selected = d->n;
			block_part[d->n] = at[o];
			band_add(d, p->sys == MAC ? B_MAC : B_PART, at[o] + 1, p->name, p->mb ? p->mb : 1, need_mb(p), smallest_mb(p));
		}
		if (left > 0) band_add(d, B_FREE, 0, str[S_B_FREE], (u32)left, 0, 0);
	}
	band_draw(d, whole);
}

/* ---- the page as things are: lists, fields, lines, buttons */
static const char *field(struct Gadget *g) { return (const char *)((struct StringInfo *)g->SpecialInfo)->Buffer; }
static int same_text(const char *a, const char *b) { while (*a && *a == *b) a++, b++; return *a == *b; }

/* of the extra selected: what it is for and what it needs, why it is not chosen, what is missing beside it */
static void show_about(void)
{
	static char t[320], l[320];
	int i = li[1].sel >= 0 && li[1].sel < nvis ? vis[li[1].sel] : -1, k;
	const struct states *st = col_st(col_first());
	u32 a[2], n;
	const char *s;
	if (i < 0) { set_line(T_ABOUT1, ""); set_line(T_ABOUT2, ""); return; }
	a[0] = (u32)ex[i].text; a[1] = ex[i].need ? (u32)ex[first_of(ex[i].need)].title : 0;
	scpy(t, ex[i].text, sizeof t);
	if (ex[i].level == L_ESSENTIAL) fmt(t, str[S_ALWAYS], a);
	else if ((st->open & ~st->on) >> i & 1) scpy(t, whys[st->why[i]], sizeof t);
	else if (ex[i].need) fmt(t, str[S_NEEDS], a);
	a[1] = (u32)ex[i].lack;
	for (k = col_first(); k < col_end(); k++) if (lacks(col_st(k), i)) { fmt(t, str[S_LACKS], a); break; }
	for (n = slen(t), k = (int)n; n && (int)TextLength(win->RPort, t, n) > txt[T_ABOUT1].w; n = (u32)k) { for (k = (int)n - 1; k && t[k] != ' '; k--) ; }
	scpy(l, t, n + 1); set_line(T_ABOUT1, l);
	s = t + n; while (*s == ' ') s++;
	set_line(T_ABOUT2, s);
}

/* the line below the band, the status line and what can not be used now */
static void show_state(void)
{
	char t[200], why[40];
	u32 a[4];
	int bad = 0, k, d, spoiled = 0, disks = 0, with = 0, s;
	t[0] = 0;
	if (page == P_START) {
		if (way == WAY_DISK && curd < 0) { bad = 1; scpy(t, str[S_NODISKS], sizeof t); }
		else scpy(t, str[way == WAY_DISK ? S_NOTYET : S_NOERASE], sizeof t);
	} else if (way == WAY_ADD) {
		const struct vol *v = &vo[curv];
		u32 need = vol_need(v);
		a[0] = v->free_kb > need ? (v->free_kb - need) / 1024 : 0;
		fmt(t, str[S_LEFT], a);
		if (need > v->free_kb) { bad = 1; a[0] = v->free_kb; a[1] = need; fmt(t, str[S_P_FULL], a); }
	} else if (page <= P_COMPAT) {
		for (d = 0; d < ndisk; d++) if (dk[d].fresh) disks++;
		if (!disks) { bad = 1; scpy(t, str[S_P_NODISK], sizeof t); }
		for (k = 0; k < npart; k++) {
			int id = wrong(k, a);
			if (id == S_LEAST || id == S_LARGE || id == S_MOST) spoiled = 1;
			if (!id || bad) continue;
			bad = 1;
			fmt(why, str[id], a);
			a[0] = (u32)k + 1; a[1] = (u32)pt[k].name; a[2] = (u32)why; a[3] = need_mb(&pt[k]);
			fmt(t, str[id == S_LEAST && pt[k].sys >= 0 ? S_P_SIZE : S_P_WRONG], a);
		}
		for (d = 0; d < ndisk; d++) if (dk[d].fresh && !bad && !count_on(d)) { bad = 1; a[0] = (u32)dk[d].id; fmt(t, str[S_P_NOVOLUME], a); }
		s = starter();
		for (d = 0; d < ndisk; d++) { for (k = 0; k < npart && !(pt[k].disk == d && pt[k].sys >= 0); k++) ; if (k < npart) with++; }
		if (!bad) {
			a[0] = dk[curd].fresh ? (u32)left_mb(curd) : 0; a[1] = (u32)dk[curd].id;
			if (s < 0) scpy(t, str[S_NOSTART], sizeof t);
			else { a[2] = (u32)pt[s].name; a[3] = (u32)dk[pt[s].disk].id; fmt(t, str[with > 1 ? S_LEFTBOOTON : S_LEFTBOOT], a); }
		}
		ghost(g_fit, !spoiled);
		for (k = -1, d = 0; d < ndisk; d++) if (dk[d].fresh && !count_on(d)) k = d;
		ghost(g_new, !can_add(k >= 0 ? k : curd));
		ghost(g_delete, sel < 0);
		ghost(g_whole, !(dk[curd].fresh && count_on(curd)));
		if (sel >= 0) {
			a[0] = (u32)sel + 1; a[1] = (u32)pt[sel].name; a[2] = pt[sel].mb; a[3] = need_mb(&pt[sel]);
			{ char u[160]; fmt(u, str[pt[sel].sys >= 0 ? S_I_USED : pt[sel].sys == MAC ? S_I_MAC : S_I_EMPTY], a); set_line(T_INFO, u); }
		} else set_line(T_INFO, "");
		if (page == P_DISKS && curd >= 0) { char u[160]; a[0] = (u32)dk[curd].id; a[1] = (u32)dk[curd].name; fmt(u, str[S_NOWON], a); set_line(T_INFO, u); }
		if (page == P_DISKS && !bad) { a[0] = (u32)disks; a[1] = (u32)(ndisk - disks); fmt(t, str[S_ANEW], a); }
		if (page == P_DISKS && curd >= 0 && dk[curd].why) { why_not(&dk[curd], why); a[0] = (u32)dk[curd].id; a[1] = (u32)why; fmt(t, str[S_U_SEL], a); }
	}
	set_line(T_STATUS, t);
	problem = bad;
	ghost(g_proceed, bad);
}

/* view: the selected lines are brought into view */
static void show(int view)
{
	int d, k;
	if (page >= P_SUMMARY) return;
	if (way == WAY_DISK) for (d = 0; d < ndisk; d++) if (dk[d].fresh) auto_sizes(d);
	if (sel >= npart) sel = npart - 1;
	if (page == P_START) list_to(&li[0], nvol ? nvol + 2 : 3, way == WAY_DISK ? 0 : curv + 2, view);
	if (page == P_DISKS) {
		list_to(&li[0], ndisk, curd, view);
		list_to(&li[1], on_line(-1, 0, 0), -1, 0);
	}
	if (page == P_PARTS) {
		if (sel >= 0) curd = pt[sel].disk;
		list_to(&li[0], npart, sel, view);
		list_to(&li[1], nsys + 2, sel < 0 ? -1 : line_of(pt[sel].sys), view);
	}
	if (page == P_COMPAT) {
		columns();
		list_to(&li[0], ncol + all_row(), col_at + all_row(), view);
		list_to(&li[1], nvis, li[1].sel < 1 ? 1 : li[1].sel, view);
		show_about();
	}
	if (g_size) {
		const char *q = field(g_size);
		ghost(g_name, sel < 0); ghost(g_size, sel < 0);
		k = sel >= 0 ? (int)pt[sel].mb : 0;
		if ((int)num(&q) != k || !field(g_size)[0]) set_attr(g_size, GTIN_Number, (u32)k);
		if (!same_text(field(g_name), sel >= 0 ? pt[sel].name : "")) set_attr(g_name, GTST_String, sel >= 0 ? (u32)pt[sel].name : (u32)"");
	}
	show_state();
	draw_list(0, 0); draw_list(1, 0);
	draw_disk(0);
}

/* the fields as they stand there, also while something is being entered */
static void read_fields(void)
{
	const char *q;
	u32 mb;
	if (!g_size || sel < 0) return;
	q = field(g_size); mb = num(&q);
	if (mb == pt[sel].mb && same_text(field(g_name), pt[sel].name)) return;
	if (mb != pt[sel].mb) { pt[sel].mb = mb; dk[pt[sel].disk].own = 1; }
	if (!same_text(field(g_name), pt[sel].name)) { scpy(pt[sel].name, field(g_name), sizeof pt[sel].name); pt[sel].named = 1; }
	show_state();
	draw_list(0, 0); draw_list(1, 0);
	draw_disk(0);
}

static void paint(void)
{
	int t;
	SetFont(win->RPort, font);
	for (t = 0; t < T_COUNT; t++) draw_line(t, 1);
	draw_list(0, 1); draw_list(1, 1);
	draw_disk(1);
	if (page == P_WORK) draw_bar(1);
}
static void redraw(void)
{
	GT_BeginRefresh(win);
	paint();
	GT_EndRefresh(win, 1);
}
/* the messages while something runs: the window is redrawn, and takes nothing else */
static int resized;
static void drain(void)
{
	struct IntuiMessage *m;
	while (win && (m = GT_GetIMsg(win->UserPort)) != 0) {
		u32 cl = m->Class;
		GT_ReplyIMsg(m);
		if (cl == IDCMP_REFRESHWINDOW) redraw();
		if (cl == IDCMP_NEWSIZE) resized = 1;
	}
}

/* ---- the pages: where things are */
static struct NewGadget ng;
static struct Gadget *mk(u32 kind, struct Gadget *prev, int x, int y, int w, int h, int text, u32 flags, u32 id, u32 tag, u32 val, u32 tag2, u32 val2, u32 tag3, u32 val3)
{
	struct TagItem t[5] = { { tag, val }, { tag2, val2 }, { tag3, val3 }, { GT_Underscore, '_' }, { TAG_END, 0 } };
	ng.ng_LeftEdge = (WORD)x; ng.ng_TopEdge = (WORD)y; ng.ng_Width = (WORD)w; ng.ng_Height = (WORD)h;
	ng.ng_GadgetText = (UBYTE *)(text >= 0 ? str[text] : 0); ng.ng_Flags = flags; ng.ng_GadgetID = (UWORD)id;
	ng.ng_TextAttr = attr; ng.ng_VisualInfo = vi;
	return CreateGadgetA(kind, prev, &ng, t);
}
static struct Gadget *button(struct Gadget *g, int x, int y, int text, u32 id)
{
	return mk(BUTTON_KIND, g, x, y, button_w(text), bh, text, PLACETEXT_IN, id, TAG_IGNORE, 0, TAG_IGNORE, 0, TAG_IGNORE, 0);
}
/* list which from x, y, w wide, in h pixels: as many lines as fit, the scroller at its right */
#define SCROLL_W 16
static struct Gadget *place_list(struct Gadget *g, int which, int x, int y, int w, int h, void (*row)(int, struct row *))
{
	struct list *l = &li[which];
	l->rows = (h - 4) / lh;
	if (l->rows < 1) l->rows = 1;
	if (l->rows > MAXVIS) l->rows = MAXVIS;
	l->x = x; l->y = y; l->w = w - SCROLL_W; l->row = row;
	return l->scroller = mk(SCROLLER_KIND, g, x + w - SCROLL_W, y, SCROLL_W, l->rows * lh + 4, -1, 0, G_LIST + (u32)which,
	                        GTSC_Arrows, (u32)(fh + 1), PGA_Freedom, LORIENT_VERT, GA_RelVerify, 1);
}

/* the window's inside: page to in place of the one before, or the same one again */
static void summary(void);
static int button1, button2;                /* of a text: one or two (0: none) */
static int show_page(int to)
{
	static const int heading[P_WORK] = { S_H_START, S_H_DISKS, S_H_PARTS, S_H_COMPAT, S_H_SUMMARY };
	struct Gadget *g;
	int k, again = to == page, x, y, top, bottom, left;
	if (glist) {
		RemoveGList(win, glist);
		drain();                                 /* no message of a gadget that is gone */
		FreeGadgets(glist); glist = 0;
	}
	resized = 0;
	ix = win->BorderLeft; iy = win->BorderTop; iw = win->Width - win->BorderRight - ix; ih = win->Height - win->BorderBottom - iy;
	fill(ix, iy, ix + iw - 1, iy + ih - 1, 0);
	if (again) RefreshWindowFrame(win);      /* made smaller: a refresh before NEWSIZE has drawn the wider page over the border */
	SetAPen(win->RPort, textpen); SetBPen(win->RPort, 0); SetDrMd(win->RPort, 1); SetFont(win->RPort, font);
	g_proceed = g_new = g_delete = g_whole = g_fit = g_name = g_size = 0;
	for (k = 0; k < 2; k++) { li[k].rows = 0; li[k].scroller = 0; if (!again) { li[k].top = 0; li[k].sel = -1; } }
	for (k = 0; k < T_COUNT; k++) txt[k].w = 0;
	if (!again) focus = 0;
	disk_band.held = -1;
	page = to;
	x = ix + GAP; left = iw - 2 * GAP;
	top = iy + 2; bottom = iy + ih - 3 - bh;
	g = CreateContext(&glist);
	line_at(T_HEAD, x, top, left);
	if (page < P_WORK) {
		scpy(txt[T_HEAD].s, str[heading[page]], sizeof txt[0].s);
		g = g_proceed = button(g, x, bottom, page == P_SUMMARY ? S_GO : S_PROCEED, G_PROCEED);
		k = x + button_w(S_GO) + GAP;            /* the others where they are on every page */
		if (page > P_START) g = button(g, k, bottom, S_BACK, G_BACK);
		g = button(g, k + button_w(S_BACK) + GAP, bottom, S_HELP, G_HELP);
		g = button(g, ix + iw - GAP - button_w(S_ABORT), bottom, S_ABORT, G_ABORT);
		if (page < P_SUMMARY) { bottom -= fh + 4; line_at(T_STATUS, x, bottom, left); }
	} else if (page == P_TEXT) {
		if (button1) g = button(g, x, bottom, button1, G_FIRST);
		g = button(g, ix + iw - GAP - button_w(button2), bottom, button2, G_SECOND);
	} else bottom += bh;
	top += fh + 2; bottom -= 3;              /* what is between the heading and the status line */
	if (page == P_PARTS || page == P_COMPAT) {
		static const int id[4] = { G_NEW, G_DELETE, G_WHOLE, G_FIT }, id3[4] = { G_ALL, G_NONE, G_REC, G_FIT };
		struct Gadget *b[4];
		bottom -= bh + 1;
		for (k = 0, y = x; k < 4; k++) {
			int text = page == P_COMPAT ? choice_row[k] : volume_row[k];
			b[k] = 0;
			if (page == P_COMPAT && k == 3 && way == WAY_ADD) break;
			g = b[k] = button(g, y, bottom, text, (u32)(page == P_COMPAT ? id3[k] : id[k]));
			y += button_w(text) + GAP;
		}
		if (page != P_COMPAT) { g_new = b[0]; g_delete = b[1]; g_whole = b[2]; }
		g_fit = b[3];
		bottom -= 2;
	}
	if (page == P_START || page == P_SUMMARY || page == P_TEXT) {
		if (page == P_SUMMARY) summary();
		if (page != P_START) break_text(left - SCROLL_W - 10);
		g = place_list(g, 0, x, top, left, bottom - top, page == P_START ? row_start : row_text);
	} else if (page == P_WORK) {
		bar_x = x; bar_y = top + 2; bar_w = left - tw(str[S_W_FULL]) - GAP;
		line_at(T_PERCENT, x + bar_w + GAP, bar_y + 3, left - bar_w - GAP);
		top += bh + 6;
		g = place_list(g, 0, x, top, left, bottom - top, row_work);
	} else if (page == P_COMPAT) {
		int w = left * 2 / 5 - GAP / 2, need = 0, most = left * 7 / 10;
		for (k = 0; k < nex; k++) if (tw(ex[k].title) > need) need = tw(ex[k].title);
		need += 2 * MARK_W + 9 + 2 * GAP + tw(str[S_IN]) + SCROLL_W;     /* the list on the right: its widest title whole beside its state, up to 7/10 of the page */
		if (need > most) need = most;
		if (left - GAP - need < w) w = left - GAP - need;
		bottom -= lh; line_at(T_ABOUT2, x, bottom, left);
		bottom -= lh; line_at(T_ABOUT1, x, bottom, left);
		bottom -= 2;
		g = place_list(g, 0, x, top, w, bottom - top, row_column);
		g = place_list(g, 1, x + w + GAP, top, left - w - GAP, bottom - top, row_extra);
	} else if (page == P_DISKS) {
		int h = bottom - top - lh - 2;           /* the drives take what they need, up to two thirds */
		k = ndisk * lh + 4;
		if (k < 4 * lh + 4) k = 4 * lh + 4;
		if (k > h * 2 / 3) k = h * 2 / 3;
		g = place_list(g, 0, x, top, left, k, row_disk);
		top += li[0].rows * lh + 4 + 3;
		line_at(T_INFO, x, top, left);
		top += lh + 1;
		g = place_list(g, 1, x, top, left, bottom - top, row_on);
	} else {
		int nw = tw(str[S_VOLNAME]) + GAP, sw = tw(str[S_SIZE]) + GAP, w = left * 3 / 5 - GAP / 2;
		bottom -= bh + 1;
		g = g_name = mk(STRING_KIND, g, x + nw, bottom, 20 * tw("0"), bh, S_VOLNAME, PLACETEXT_LEFT, G_NAME, GTST_MaxChars, 30, GTST_String, (u32)"", TAG_IGNORE, 0);
		g = g_size = mk(INTEGER_KIND, g, x + nw + 20 * tw("0") + 2 * GAP + sw, bottom, 6 * tw("0"), bh, S_SIZE, PLACETEXT_LEFT, G_SIZE, GTIN_MaxChars, 4, TAG_IGNORE, 0, TAG_IGNORE, 0);
		disk_band.x = x; disk_band.y = top; disk_band.w = left; disk_band.h = BAND_H;
		top += BAND_H + 2;
		line_at(T_INFO, x, top, left);
		top += fh + 2; bottom -= 3;
		g = place_list(g, 0, x, top, w, bottom - top, row_part);
		g = place_list(g, 1, x + w + GAP, top, left - w - GAP, bottom - top, row_contents);
	}
	if (!g) return -1;
	if (page == P_SUMMARY || page == P_TEXT) list_to(&li[0], nline, -1, 0);
	if (page == P_WORK) list_to(&li[0], work.n, -1, 0);
	AddGList(win, glist);
	RefreshGList(glist, win);
	GT_RefreshWindow(win, 0);
	if (page == P_SUMMARY) problem = 0;
	show(1);
	paint();
	return 0;
}

static char key_of(int id) { const char *s = str[id]; while (*s && *s != '_') s++; return *s ? low(s[1]) : 0; }
static void busy(int on)
{
	struct TagItem t[2] = { { WA_BusyPointer, (u32)on }, { TAG_END, 0 } };
	if (win) SetWindowPointerA(win, t);
}
static void close_window(void)
{
	show_status = 0;
	if (win) CloseWindow(win);
	win = 0;
	FreeGadgets(glist); glist = 0;
	if (vi) FreeVisualInfo(vi);
	vi = 0;
	if (font) CloseFont(font);
	font = 0;
}
static s32 request(const char *text, const char *gads, const u32 *args)
{
	struct EasyStruct es = { sizeof(struct EasyStruct), 0, (UBYTE *)str[S_TITLE], (UBYTE *)text, (UBYTE *)gads };
	return EasyRequestArgs(win, &es, 0, (APTR)args);
}

/* line i of a list: what is selected there */
static void pick(int which, int i)
{
	if (i < 0) return;
	if (page == P_START) { way = i ? WAY_ADD : WAY_DISK; if (i) curv = i - 2; }
	if (page == P_DISKS) { curd = i; sel = first_on(i); }
	if (page == P_PARTS && which == 0) sel = i;
	if (page == P_PARTS && which == 1 && sel >= 0 && pt[sel].sys != contents_of(i) && (contents_of(i) < 0 || sy[contents_of(i)].st.read > 0)) set_system(&pt[sel], contents_of(i));
	if (page == P_COMPAT && which == 0) col_at = i - all_row();
	if (page == P_COMPAT && which == 1) li[1].sel = i;
	show(1);
}
/* the mark of that line changed */
static void tick(int which, int i)
{
	int k, c;
	if (i < 0) return;
	if (page == P_DISKS) { if (dk[i].fresh) keep_disk(i); else propose(i); }
	if (page == P_PARTS && which == 0 && pt[i].sys >= 0) for (k = 0; k < npart; k++) pt[k].starts = k == i;
	if (page == P_COMPAT && which == 1 && vis[i] >= 0) {
		int on = 1;
		for (c = col_first(); c < col_end(); c++) if (!((col_st(c)->on | col_st(c)->must) >> vis[i] & 1)) on = 0;
		for (c = col_first(); c < col_end(); c++) if (!(col_st(c)->must >> vis[i] & 1)) choose(col_st(c), vis[i], !on);
	}
	pick(which, i);
}

/* a message for the lists: the mouse, the scrollers, the cursor keys, Tab and the space bar. 1: it was one of these */
static int list_input(const struct IntuiMessage *m)
{
	u32 cl = m->Class, code = m->Code;
	int k, i, mark, to, d;
	for (k = 0; k < 2; k++) if (li[k].rows && li[k].scroller && m->IAddress == (APTR)li[k].scroller) {
		if (li[k].top != (int)code) { li[k].top = (int)code; draw_list(k, 0); }
		return 1;
	}
	if (cl == IDCMP_MOUSEBUTTONS && code == SELECTDOWN) {
		for (k = 0; k < 2; k++) if ((i = list_hit(&li[k], win->MouseX, win->MouseY, &mark)) >= 0) {
			focus = k;
			if (mark) tick(k, i); else pick(k, i);
			return 1;
		}
		return 0;
	}
	if (cl == IDCMP_VANILLAKEY && code == 9 && li[1].rows) { focus = li[1].sel >= 0 && !focus; show(0); return 1; }
	if (cl == IDCMP_VANILLAKEY && code == 32 && li[focus].sel >= 0) { tick(focus, li[focus].sel); return 1; }
	if (cl != IDCMP_RAWKEY || (code != CURSORUP && code != CURSORDOWN && code != CURSORLEFT && code != CURSORRIGHT)) return 0;
	if (code == CURSORLEFT || code == CURSORRIGHT) { if (li[1].rows) { focus = code == CURSORRIGHT && li[1].sel >= 0; show(0); } return 1; }
	d = (m->Qualifier & (IEQUALIFIER_LSHIFT | IEQUALIFIER_RSHIFT)) ? li[focus].rows - 1 : 1;
	if (d < 1) d = 1;
	if (code == CURSORUP) d = -d;
	if (li[focus].sel < 0) { to = li[focus].top + d; li[focus].top = to < 0 ? 0 : to; list_to(&li[focus], li[focus].n, -1, 0); draw_list(focus, 0); }
	else pick(focus, list_step(&li[focus], d));
	return 1;
}
/* the mouse on the band: the block's partition is the one selected, its edge is dragged */
static void band_mouse(u32 cl, u32 code)
{
	struct band *d = &disk_band;
	int k;
	if (page != P_PARTS || curd < 0) return;
	if (cl == IDCMP_MOUSEBUTTONS && code == SELECTDOWN) {
		k = band_press(d, win->MouseX, win->MouseY);
		if (k >= 0 && block_part[k] >= 0) { sel = block_part[k]; show(1); }
		if (d->held >= 0) ReportMouse(1, win);
	} else if (d->held >= 0) {
		u32 mb = band_drag(d, win->MouseX);
		k = block_part[d->held];
		if (k >= 0 && mb != pt[k].mb) {
			u32 has = d->held_mb + d->held_room;
			dk[curd].own = 1; pt[k].mb = mb;
			if (d->next >= 0) pt[block_part[d->next]].mb = d->next_mb - (mb > has ? mb - has : 0);
			show(0);
		}
		if (cl == IDCMP_MOUSEBUTTONS) { d->held = -1; ReportMouse(0, win); }
	}
}

/* the text with those buttons until one is pressed: 1 the first, 0 the second, the close gadget or Esc, -1 not shown */
static int ask(int b1, int b2)
{
	int done = -2;
	button1 = b1; button2 = b2;
	page = P_WORK;                                   /* the text from its first line on */
	if (show_page(P_TEXT)) return -1;
	while (done == -2) {
		struct IntuiMessage *m;
		WaitPort(win->UserPort);
		while (done == -2 && (m = GT_GetIMsg(win->UserPort)) != 0) {
			u32 cl = m->Class, code = m->Code, id = cl == IDCMP_GADGETUP ? ((struct Gadget *)m->IAddress)->GadgetID : 0;
			int taken = list_input(m);
			GT_ReplyIMsg(m);
			if (taken) continue;
			if (cl == IDCMP_REFRESHWINDOW) redraw();
			else if (cl == IDCMP_NEWSIZE) { if (show_page(P_TEXT)) return -1; }
			else if (cl == IDCMP_CLOSEWINDOW) done = 0;
			else if (cl == IDCMP_VANILLAKEY) {
				if (b1 && low((char)code) == key_of(b1)) done = 1;
				else if (code == 27 || low((char)code) == key_of(b2)) done = 0;
			} else if (id == G_FIRST) done = 1;
			else if (id == G_SECOND) done = 0;
		}
	}
	return done;
}
static int help(void)
{
	static const int text[P_WORK][6] = { { S_X_START1, S_X_START2, S_X_KEYS }, { S_X_DISKS1, S_X_DISKS2, S_X_KEYS }, { S_X_PARTS1, S_X_PARTS2, S_X_PARTS3, S_X_PARTS4, S_X_KEYS },
		{ S_X_COMP1, S_X_COMP2, S_X_COMP3, S_X_KEYS }, { S_X_SUM1 } };
	int from = page, k, at[2], was[2];
	for (k = 0; k < 2; k++) { at[k] = li[k].top; was[k] = li[k].sel; }
	no_text();
	for (k = 0; k < 6 && (k == 0 || text[from][k]); k++) { if (k) add_text(0, ""); add_text(0, str[text[from][k]]); }
	if (ask(0, S_CONTINUE) < 0) return -1;
	for (k = 0; k < 2; k++) { li[k].top = at[k]; li[k].sel = was[k]; }
	page = from;                                     /* as it was */
	return show_page(from);
}

/* the window: with the screen's font where that has room, or else with topaz 8; larger than the smallest one where the screen is */
static int open_window(void)
{
	struct Screen *scr = LockPubScreen(0);
	struct DrawInfo *dri;
	int k, w, h, aw, ah, side, ends;
	if (!scr) return -1;
	vi = GetVisualInfoA(scr, 0);
	if ((dri = GetScreenDrawInfo(scr)) != 0) {
		fillpen = dri->dri_Pens[FILLPEN]; filltext = dri->dri_Pens[FILLTEXTPEN]; shinepen = dri->dri_Pens[SHINEPEN];
		textpen = dri->dri_Pens[TEXTPEN]; highpen = dri->dri_Pens[HIGHLIGHTTEXTPEN];
		FreeScreenDrawInfo(scr, dri);
	}
	side = scr->WBorLeft + 18; ends = scr->WBorTop + scr->Font->ta_YSize + 1 + scr->WBorBottom;      /* 18: the size gadget's border */
	aw = scr->Width - side; ah = scr->Height - ends;
	attr = scr->Font;
	font = OpenFont(attr);
	if (font) measure_font(&w, &h);
	if (!font || w > aw || h > ah) {
		if (font) CloseFont(font);
		attr = &topaz8;
		if (!(font = OpenFont(attr))) { UnlockPubScreen(0, scr); return -1; }
		measure_font(&w, &h);
	}
	{
		int ww = 76 * tw("0"), hh = h + 14 * lh;         /* with more room: long names, and all of the extras in view */
		if (ww < w) ww = w;
		if (ww > aw) ww = aw;
		if (hh > ah) hh = ah;
		struct TagItem wt[] = {
			{ WA_Title, (u32)str[S_TITLE] }, { WA_InnerWidth, (u32)ww }, { WA_InnerHeight, (u32)hh }, { WA_Left, (u32)(aw - ww) / 2 }, { WA_Top, (u32)(ah - hh) / 2 },
			{ WA_MinWidth, (u32)(w + side) }, { WA_MinHeight, (u32)(h + ends) }, { WA_MaxWidth, (u32)-1 }, { WA_MaxHeight, (u32)-1 },
			{ WA_DragBar, 1 }, { WA_DepthGadget, 1 }, { WA_CloseGadget, 1 }, { WA_SizeGadget, 1 }, { WA_Activate, 1 }, { WA_PubScreen, (u32)scr }, { WA_SimpleRefresh, 1 },
			{ WA_IDCMP, IDCMP_CLOSEWINDOW | IDCMP_REFRESHWINDOW | IDCMP_NEWSIZE | IDCMP_VANILLAKEY | IDCMP_RAWKEY | SCROLLERIDCMP | ARROWIDCMP |
			            INTEGERIDCMP | STRINGIDCMP | BUTTONIDCMP | IDCMP_INTUITICKS | IDCMP_MOUSEBUTTONS | IDCMP_MOUSEMOVE }, { TAG_END, 0 } };
		win = OpenWindowTagList(0, wt);
	}
	UnlockPubScreen(0, scr);
	if (!win || !vi || show_page(P_START)) { close_window(); return -1; }
	show_status = show_status_win;
	busy(1);
	describe_disks();
	scan_volumes();
	show(0);
	for (k = 0; k < nsys; k++) read_system(k);       /* one that is not read is told on the page Partitions */
	make_vis();
	for (k = 0; k < ndisk && (dk[k].why || !dk[k].empty); k++) ;
	if (k == ndisk) for (k = 0; k < ndisk && dk[k].why; k++) ;
	curd = k < ndisk ? k : ndisk ? 0 : -1;           /* the proposal: the first unused drive, or else the first one that can be used */
	if (curd >= 0) propose(curd);
	sel = curd >= 0 ? first_on(curd) : -1;
	if (!any_disk() && nvol) { way = WAY_ADD; curv = 0; }
	show(1);
	busy(0);
	drain();
	return resized ? show_page(page) : 0;
}

/* the titles of those extras without what stands in parentheses */
static const char *names_of(set m)
{
	static char t[512];
	int i;
	t[0] = 0;
	for (i = 0; i < nex; i++) if (m >> i & 1) {
		char n[48];
		u32 k;
		scpy(n, ex[i].title, sizeof n);
		for (k = 0; n[k]; k++) if (n[k] == ' ' && n[k + 1] == '(') n[k] = 0;
		add_name(t, n, sizeof t);
	}
	return t;
}
static void add_choice(u32 in, const struct states *st)
{
	set on = st->on, off = all_extras() & ~on;
	u32 a[2] = { bits(on), (u32)nex };
	char t[60];
	int id = !off ? S_T_ALLX : on == st->must ? S_T_ESSX : on == recommended(st) ? S_T_RECX : S_T_SOMEX;
	fmt(t, str[id], a);
	if (id != S_T_SOMEX) { add_text(in, t); return; }
	add_fmt(in, bits(off) <= bits(on) ? S_T_WITHOUT : S_T_ONLY, (u32)t, (u32)names_of(bits(off) <= bits(on) ? off : on), 0);
}

/* what is to be done, before anything is written */
static void summary(void)
{
	static int at[MAXPART];
	int o, n, d, kept = 0, s = starter(), with = 0;
	char name[120];
	no_text();
	if (way == WAY_ADD) {
		const struct vol *v = &vo[curv];
		add_fmt(0, S_T_KEEP, (u32)v->name, (u32)v->id, v->mb);
		for (o = 0; o < nex; o++) if (v->st.on >> o & 1) add_text(2, ex[o].title);
		return;
	}
	for (d = 0; d < ndisk; d++) if (dk[d].fresh) {
		add_fmt(0, S_T_ERASE, (u32)dk[d].id, dk[d].blocks / 2048, (u32)dk[d].on);
		for (o = 0, n = order(d, at); o < n; o++) {
			const struct part *p = &pt[at[o]];
			part_name(at[o], name, sizeof name);
			add_fmt(2, p->sys == MAC ? S_T_MAC : p->sys < 0 ? S_T_EMPTY : S_T_SYS, (u32)name, p->mb, 0);
			if (p->sys >= 0) add_choice(4, &p->st);
		}
		if (n && pt[at[0]].sys >= 0) with++;
		add_text(0, "");
	}
	for (d = 0; d < ndisk; d++) if (!dk[d].fresh) {
		if (!kept++) add_text(0, str[S_T_KEPT]);
		add_fmt(2, S_T_DISK, (u32)dk[d].id, dk[d].blocks / 2048, (u32)dk[d].on);
	}
	if (kept) add_text(0, "");
	if (s >= 0) add_fmt(0, with > 1 ? S_STARTSON : S_STARTSIT, (u32)pt[s].name, (u32)dk[pt[s].disk].id, 0);
}

/* Proceed With Install: the work, the result, then the first page again; -1 when the window can not be shown, with *rc for the program */
static int go(int *rc)
{
	int r, o, n, d;
	no_text();
	work.n = n = way == WAY_DISK ? work_order() : 1;
	work.at = work.in = 0;
	for (o = 0; o < MAXPART; o++) work.miss[o] = 0;
	bar_total = bar_before = bar_step = bar_at = bar_px = 0;
	if (way == WAY_DISK) {
		for (d = 0; d < ndisk; d++) if (dk[d].fresh) bar_total += head_blocks(d) / 2;
		for (o = 0; o < n; o++) if (pt[ord[o]].sys == MAC) bar_total += MAC_KB(pt[ord[o]].mb); else if (pt[ord[o]].sys >= 0) bar_total += sy[pt[ord[o]].sys].kb + extras_kb(&pt[ord[o]].st);
	} else bar_total = extras_kb(&vo[curv].st);
	if (show_page(P_WORK)) return -1;
	busy(1);
	next_step = bar_step_on; progress = bar_wrote; watch = watch_volume;
	r = way == WAY_DISK ? install() : install_extras(&vo[curv]);
	watch_volume(0);
	next_step = 0; progress = 0; watch = 0;
	busy(0);
	*rc = r ? -1 : 0;
	if (r) {
		add_text(0, reason);
		if (way == WAY_DISK && written) for (o = work.at; o < n; o++) add_fmt(0, S_E_NOTREACHED, (u32)part_title(&pt[ord[o]]), 0, 0);
		if (!written) { add_text(0, ""); add_text(0, str[S_E_NOTHING]); }
	}
	if (way == WAY_DISK) for (d = 0, o = 0, n = 0; d < ndisk; d++) if (dk[d].fresh) {     /* the boot partitions, of those made */
		if (o < work.in && pt[ord[o]].sys >= 0) { if (!n++) add_text(0, ""); add_fmt(0, S_E_BOOT, (u32)dk[d].id, (u32)pt[ord[o]].name, 0); }
		o += count_on(d);
	}
	if (way == WAY_DISK && work.in) add_text(0, str[S_E_CD]);
	r = ask(work.in ? S_RESTART : 0, S_CONTINUE);
	if (r < 0) return -1;
	if (r) { Delay(100); ColdReboot(); }
	busy(1);
	if (way == WAY_DISK) describe_disks();           /* the same choice again, with what is on the drives now */
	scan_volumes();
	way = !any_disk() && nvol ? WAY_ADD : WAY_DISK;
	curv = way == WAY_ADD ? 0 : -1;
	busy(0);
	return show_page(P_START);
}

/* another page: from the one shown forwards, or back; -1 when the window can not be shown */
static int turn(int on, int *rc)
{
	int to = page;
	if (on) {
		show_state();
		if (problem) return 0;
		if (page == P_SUMMARY) return go(rc);
		if (page == P_START && way == WAY_ADD) {
			int bad;
			busy(1);
			bad = read_states(vo[curv].dev, vo[curv].name, &vo[curv].st);
			make_vis();
			busy(0);
			if (bad) { char t[96]; u32 a[1] = { (u32)vo[curv].name }; fmt(t, str[S_P_NOLIST], a); set_line(T_STATUS, t); return 0; }
			to = P_COMPAT; col_at = 0;
		} else to = page + 1;
		if (to == P_PARTS && (sel < 0 || pt[sel].disk != curd)) {        /* the drive selected, when it is partitioned anew */
			int d;
			for (d = 0; d < ndisk && !dk[d].fresh; d++) ;
			if (curd < 0 || !dk[curd].fresh) curd = d;
			sel = first_on(curd);
		}
	} else if (page > P_START) to = page == P_COMPAT && way == WAY_ADD ? P_START : page - 1;
	if (to == P_COMPAT && !columns()) to += on ? 1 : -1;     /* Work partitions alone */
	return to == page ? 0 : show_page(to);
}

/* the window until the user leaves it: 0 when something was installed last or nothing at all, -1 failed */
static int run_window(void)
{
	static const struct { int text, id; } keys[] = { { S_PROCEED, G_PROCEED }, { S_BACK, G_BACK }, { S_HELP, G_HELP }, { S_ABORT, G_ABORT }, { S_NEW, G_NEW },
		{ S_DELETE, G_DELETE }, { S_WHOLE, G_WHOLE }, { S_FIT, G_FIT }, { S_ALL, G_ALL }, { S_NONE, G_NONE }, { S_RECOMMENDED, G_REC }, { S_VOLNAME, G_NAME }, { S_SIZE, G_SIZE } };
	int rc = 0, done = 0, k, c;
	if (open_window()) { fail(-1, S_R_LIBS); return -1; }
	while (!done) {
		struct IntuiMessage *m;
		WaitPort(win->UserPort);
		while (!done && (m = GT_GetIMsg(win->UserPort)) != 0) {
			u32 cl = m->Class, code = m->Code, id = 0;
			struct Gadget *g;
			int taken;
			if (cl == IDCMP_GADGETUP) id = ((struct Gadget *)m->IAddress)->GadgetID;
			read_fields();                           /* also while something is being entered: IDCMP_INTUITICKS */
			taken = list_input(m);
			GT_ReplyIMsg(m);
			if (taken) continue;
			if (cl == IDCMP_CLOSEWINDOW) id = G_ABORT;
			else if (cl == IDCMP_REFRESHWINDOW) redraw();
			else if (cl == IDCMP_NEWSIZE) { if (show_page(page)) done = -1; }
			else if (cl == IDCMP_MOUSEBUTTONS || cl == IDCMP_MOUSEMOVE) band_mouse(cl, code);
			if (cl == IDCMP_VANILLAKEY) for (k = 0; k < (int)(sizeof keys / sizeof keys[0]); k++) if (low((char)code) == key_of(keys[k].text)) {
				for (g = glist; g && !(g->GadgetID == keys[k].id && !(g->Flags & GFLG_DISABLED)); g = g->NextGadget) ;
				if (!g) continue;                /* not on this page, or not to be used now */
				if (keys[k].id == G_NAME || keys[k].id == G_SIZE) ActivateGadget(g, win);
				else id = (u32)keys[k].id;
				break;
			}
			if (id == G_PROCEED || id == G_BACK) { if (turn(id == G_PROCEED, &rc)) done = -1; }
			else if (id == G_HELP) { if (help()) done = -1; }
			else if (id == G_ABORT) done = 1;
			else if (id == G_NEW) {                  /* on a drive that has none yet, or the one shown */
				for (k = 0; k < ndisk && !(dk[k].fresh && !count_on(k)); k++) ;
				if ((k = new_part(k < ndisk ? k : curd)) >= 0) sel = k;
				show(1);
			} else if (id == G_DELETE && sel >= 0) {
				k = sel;
				drop_part(k);
				sel = k < npart && pt[k].disk == curd ? k : first_on(curd);
				show(1);
			} else if (id == G_WHOLE) { whole_disk(curd); show(0); }
			else if (id == G_FIT) { for (k = 0; k < ndisk; k++) if (dk[k].fresh) fit_sizes(k); show(0); }
			else if (id == G_ALL || id == G_NONE || id == G_REC) {
				for (c = col_first(); c < col_end(); c++) choose_level(col_st(c), id == G_ALL ? CH_ALL : id == G_NONE ? CH_NONE : CH_RECOMMENDED);
				show(0);
			}
		}
	}
	close_window();
	if (done < 0) { fail(-1, S_R_LIBS); return -1; }
	return rc;
}

/* SYSTEMS=1,3,M SIZES=200,800: numbers separated by commas into v[0..n); M gives MAC */
static int numlist(const char *s, u32 *v, int max)
{
	int n = 0;
	while (s && *s) {
		const char *p = s;
		u32 x = num(&p);
		if (p == s && low(*p) == 'm') { x = (u32)MAC; p++; }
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

/* the i-th part of a text that "/" divides (a single one counts for every i) into out; returns the number of parts */
static int part_of(const char *s, int i, char *out, u32 max)
{
	int n = 1;
	const char *p, *from = s;
	u32 k = 0;
	for (p = s; *p; p++) if (*p == '/') { if (n++ == i) from = p + 1; }
	if (i < n || n == 1) while (from[k] && from[k] != '/' && k + 1 < max) { out[k] = from[k]; k++; }
	out[k] = 0;
	return n;
}

/* 1,3, ALL, RECOMMENDED or NONE for a Workbench partition whose extras read_states found; -1: not understood */
static int choose_list(struct states *st, const char *s)
{
	static u32 v[MAXEX];
	int n, k, all = same(s, str[S_ARG_ALL]), rec = same(s, str[S_ARG_REC]);
	choose_level(st, all ? CH_ALL : rec ? CH_RECOMMENDED : CH_NONE);
	if (all || rec || same(s, str[S_ARG_NONE])) return 0;
	if ((n = numlist(s, v, MAXEX)) <= 0) return -1;
	for (k = 0; k < n; k++) {
		if (v[k] < 1 || v[k] > (u32)nex) return -1;
		choose(st, (int)v[k] - 1, 1);
	}
	return 0;
}

/* the Workbench partition that TO names, by its device or, when only one has it, its volume name, with or without the colon */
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

static int unusable(int d)
{
	char id[12], why[40];
	u32 a[1] = { (u32)dk[d].id };
	if (!dk[d].why) return 0;
	fmt(id, str[S_HDID], a);
	why_not(&dk[d], why);
	return fail_text(id, why);
}
/* FORMAT=<ID> AS=<kind> NAME=<name> [SIZE=<MB>]: that drive with one volume, into pt; 0, or -1 (reason) */
static int named_volume(const u32 *av)
{
	const char *as = (const char *)av[8], *name = (const char *)av[9];
	s32 id = av[7] ? *(s32 *)av[7] : -1;
	u32 a[1] = { (u32)id };
	int d, s = as && same(as, str[S_ARG_MAC]) ? MAC : WORK;
	formatting = 1;
	if (av[7]) fmt(subject, str[S_HDID], a);
	if (!av[7] || av[0] || av[1] || av[2] || av[4] || av[5] || av[6] || !as || !name || (s == WORK && !same(as, str[S_ARG_AMIGA])) ||
	    slen(name) > 30) return fail(-1, S_R_FORMATARGS);
	for (d = 0; d < ndisk && dk[d].id != id; d++) ;
	if (d == ndisk) return fail(-1, S_R_NOTFOUND);
	if (unusable(d)) return -1;
	add_part(d, s, EMPTY_MB);
	scpy(pt[0].name, name, sizeof pt[0].name);
	pt[0].named = dk[d].fresh = 1;
	if (av[10]) { dk[d].own = 1; pt[0].mb = *(s32 *)av[10] > 0 ? *(u32 *)av[10] : 0; }
	auto_sizes(d);
	return 0;
}

/* the partitions that the Shell's arguments name, into pt; 0, or -1 (reason) */
static int named_parts(const u32 *av)
{
	static u32 v[MAXSYS], sz[MAXSYS];
	static char one[256];
	const char *systems = (const char *)av[1], *sizes = (const char *)av[2], *list = av[4] ? (const char *)av[4] : str[S_ARG_NONE];
	u32 id[MAXDISK];
	int nd, i, k, n, d, c, lists, done = 0;
	if (!av[0] || !systems || (nd = numlist((const char *)av[0], id, MAXDISK)) <= 0 || part_of(systems, 0, one, sizeof one) != nd ||
	    (sizes && part_of(sizes, 0, one, sizeof one) != nd)) return fail(-1, S_R_ARGS);
	for (i = 0; i < nd; i++) {
		for (d = 0; d < ndisk && dk[d].id != (s32)id[i]; d++) ;
		if (d == ndisk) return fail(-1, S_R_NODISK);
		if (dk[d].fresh) return fail(-1, S_R_ARGS);      /* named twice */
		if (unusable(d)) return -1;
		part_of(systems, i, one, sizeof one);
		n = numlist(one, v, MAXSYS);
		if (n <= 0) return fail(-1, S_R_ARGS);
		if (sizes) { part_of(sizes, i, one, sizeof one); if (numlist(one, sz, MAXSYS) != n) return fail(-1, S_R_ARGS); }
		dk[d].fresh = 1;
		for (k = 0; k < n; k++) {
			int s = v[k] == (u32)MAC ? MAC : (int)v[k] - 1;
			if (s >= nsys) return fail(-1, S_R_ARGS);
			if (s >= 0 && read_system(s)) return -1;
			if (add_part(d, s, sizes ? sz[k] : EMPTY_MB) < 0) return fail(-1, S_R_TOOBIG);
		}
		dk[d].own = sizes != 0;
	}
	for (c = 0, k = 0; k < npart; k++) if (pt[k].sys >= 0) c++;
	if ((lists = part_of(list, 0, one, sizeof one)) > 1 && lists != c) return fail(-1, S_R_ARGS);
	for (i = 0, c = 0; i < nd; i++) {                /* the lists are in the order of SYSTEMS, pt in that of the drives */
		for (d = 0; dk[d].id != (s32)id[i]; d++) ;
		for (k = 0; k < npart; k++) if (pt[k].disk == d && pt[k].sys >= 0) {
			part_of(list, c++, one, sizeof one);
			if (choose_list(&pt[k].st, one)) return fail(-1, S_R_ARGS);
		}
	}
	if (av[6]) for (k = 0; k < npart; k++) { pt[k].starts = !done && pt[k].sys + 1 == *(s32 *)av[6] && pt[k].sys >= 0; done |= pt[k].starts; }
	if (av[6] && !done) return fail(-1, S_R_ARGS);
	starter();
	for (d = 0; d < ndisk; d++) if (dk[d].fresh) auto_sizes(d);
	return 0;
}

/* the Shell's forms, av as in S_TEMPLATE: 0 installed, 10 without some extras, 20 not (reason) */
static s32 shell(const u32 *av)
{
	static char one[256];
	const char *list = (const char *)av[4];
	show_status = say_status;
	show_output = put_text;
	if (av[5]) {
		struct vol *v;
		if (av[0] || av[1] || av[2] || av[6] || !list || part_of(list, 0, one, sizeof one) > 1) { fail(-1, S_R_ARGS); return 20; }
		if (!(v = find_volume((const char *)av[5]))) { fail(-1, S_R_VOLUME); return 20; }
		if (read_states(v->dev, v->name, &v->st)) { fail_on(v->name, S_R_EXTRAS, 0, 0); return 20; }
		if (choose_list(&v->st, one)) { fail(-1, S_R_ARGS); return 20; }
		if (install_extras(v)) return 20;
	} else if (av[7] || av[8] || av[9] || av[10]) {
		int k;
		if (named_volume(av) || install()) return 20;
		for (k = 0; k < npara; k++) say(para[k].s);
	} else if (named_parts(av) || install()) return 20;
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
	mac_init(SysBase, DOSBase);
	if (!DOSBase) goto out;
	if (!(filebuf = AllocVec(FILEBUF, MEMF_CLEAR)) || !(sy = AllocVec(MAXSYS * sizeof *sy, MEMF_CLEAR)) || !(ex = AllocVec(MAXEX * sizeof *ex, MEMF_CLEAR)) ||
	    !(devs = AllocVec(MAXDEV * sizeof *devs, MEMF_CLEAR)) || !(vo = AllocVec(MAXDEV * sizeof *vo, MEMF_CLEAR)) || !(pt = AllocVec(MAXPART * sizeof *pt, MEMF_CLEAR)) ||
	    !(para = AllocVec(MAXPARA * sizeof *para, MEMF_CLEAR)) || !(pool = AllocVec(POOL, MEMF_CLEAR)) || !(tline = AllocVec(MAXLINE * sizeof *tline, MEMF_CLEAR))) {
		fail(-1, S_R_MEM); goto report;
	}
	if (read_systems()) { fail(-1, S_R_SYSTEMS); goto report; }
	if (read_macboot()) { fail(-1, S_R_MACBOOT); goto report; }
	scan_disks();
	if (!wbm) {
		u32 av[11] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
		void *ra = ReadArgs(str[S_TEMPLATE], av, 0);
		if (ra && (av[0] || av[4] || av[5] || av[6] || av[7] || av[8] || av[9] || av[10])) {
			rc = shell(av);
			FreeArgs(ra);
			if (rc == 20) goto report;
			goto out;
		}
		if (ra) FreeArgs(ra);
	}
	if (!IntuitionBase || !GadToolsBase || !GfxBase) { fail(-1, S_R_LIBS); goto report; }
	{
		int r = run_window();
		rc = r < 0 ? 20 : 0;
		goto out;
	}
report:
	if (wbm && IntuitionBase) request(reason, str[S_OK], 0);
	else say(reason);
out:
	{
		void *p[10] = { macboot, filebuf, sy, ex, devs, vo, pt, para, pool, tline };
		u32 k;
		for (k = 0; k < 10; k++) if (p[k]) FreeVec(p[k]);
	}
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
