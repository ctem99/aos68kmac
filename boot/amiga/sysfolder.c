/* SystemFolder: the system folder without the folder filesystem (C:SystemFolder, first line of the
 * boot partition's S:Startup-Sequence; amiga/sysfolder_install.py). When the partition's root is the
 * boot volume although the drives record (../drives.h, handoff page $F7F200) names a system folder on it or
 * on the Mac's HFS partition (the folder filesystem is not on the boot disk, or was not started), the command
 *  1. assigns C:, S:, L:, LIBS:, DEVS:, FONTS:, LOCALE:, HELP: and ENVARC: to the folder's drawers that
 *     exist (ENVARC: to Prefs/Env-Archive), and SYS: to the folder (dos.library AssignLock);
 *  2. makes the folder's S:Startup-Sequence the shell's command file (dos/dosextens.h struct
 *     CommandLineInterface: cli_CurrentInput +32; the file read until now is closed unless it is
 *     cli_StandardInput +28), so the shell goes on in the folder's script.
 * Return code 0 when the folder's system starts, 5 when there is none to start: the partition's own
 * Startup-Sequence goes on. Workbench then shows the partition as the disk: the assigns are the limit
 * of this way (docs/drives.md "System folders").
 * A system folder that holds the command in its own Startup-Sequence (a copy of the partition's system)
 * runs it again: as the boot volume of the folder filesystem (SYS: is then served by the handler of a
 * device node with the DosType 'FOLD', drives/drives.c Folder), or after the assigns (SYS: is then the
 * folder: SameLock). Both times the command returns 5 without a message.
 * A folder of the AmigaDOS partition is named from the root of the current directory's volume (":" and the
 * record's path): the boot Shell's current directory stays on the partition when SYS: is assigned. One on
 * the Mac's HFS partition is named from the device of the DosType 'MAC\0' ("MAC0:" and the path), which the
 * drives module makes before it looks for the folder filesystem (drives/drives.c MacNode); as the first line
 * of the Startup-Sequence the command runs before any mount entry makes another.
 * Position independent, one hunk, no relocations (bench/mkhunk.py), so no pointer tables: the
 * strings are arrays in one structure. */
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef int s32;
#include "../drives.h"

#define NASSIGN 9
static const struct {
	char dos[12], sys[5], sysname[4], script[19], root[2];
	char name[NASSIGN][7], sub[NASSIGN][18];
	char nofolder[26], noscript[45], nl[2];
} S = {
	"dos.library", "SYS:", "SYS", "S:Startup-Sequence", ":",
	{ "C", "S", "L", "LIBS", "DEVS", "FONTS", "LOCALE", "HELP", "ENVARC" },
	{ "C", "S", "L", "Libs", "Devs", "Fonts", "Locale", "Help", "Prefs/Env-Archive" },
	"Not found: system folder ", "Not found: S:Startup-Sequence of the folder\n", "\n",
};

/* u32 lvocall(base, lvo, regs[10] = d0-d7, a0, a1) */
u32 lvocall(void *base, s32 lvo, u32 *r);
__asm__(
	"	.globl	lvocall\n"
	"lvocall:\n"
	"	movem.l	%d2-%d7/%a2-%a6, -(%sp)\n"
	"	move.l	48(%sp), %a6\n"
	"	move.l	52(%sp), %d0\n"
	"	move.l	56(%sp), %a5\n"
	"	pea	1f(%pc)\n"
	"	pea	0(%a6, %d0.l)\n"
	"	movem.l	(%a5), %d0-%d7/%a0-%a1\n"
	"	rts\n"
	"1:	movem.l	(%sp)+, %d2-%d7/%a2-%a6\n"
	"	rts\n");

static u32 call(void *base, s32 lvo, u32 d0, u32 d1, u32 d2, u32 d3, u32 a0, u32 a1)
{
	u32 r[10] = { d0, d1, d2, d3, 0, 0, 0, 0, a0, a1 };
	return lvocall(base, lvo, r);
}
static u32 slen(const char *s) { u32 n = 0; while (s[n]) n++; return n; }
static char *sput(char *d, const char *s) { while (*s) *d++ = *s++; *d = 0; return d; }
static void out(void *dos, const char *s)
{
	u32 fh = call(dos, -60, 0, 0, 0, 0, 0, 0);                       /* Output() */
	if (fh) call(dos, -48, 0, fh, (u32)s, slen(s), 0, 0);            /* Write */
}
#define Lock_(n)          call(dos, -84, 0, (u32)(n), (u32)-2, 0, 0, 0)       /* SHARED_LOCK */
#define UnLock_(l)        call(dos, -90, 0, (l), 0, 0, 0, 0)
#define AssignLock_(n, l) call(dos, -612, 0, (u32)(n), (l), 0, 0, 0)

/* A device node of the DosType type (dos/dosextens.h struct DosList dol_Task +8, dol_Startup +28, dol_Name +40;
 * dos/filehandler.h struct FileSysStartupMsg fssm_Environ +8, DosEnvec de_TableSize +0, de_DosType +64), with
 * port only the one of that handler port; name (32 bytes, or 0): its name with ":". The startup of a handler
 * that is no filesystem may be a number or a string: an environment is read only in RAM (exec TypeOfMem) */
static int find_dev(void *dos, u32 type, u32 port, char *name)
{
	u32 dl, st, env, i;
	const u8 *b;
	int r = 0;

	dl = call(dos, -654, 0, 5, 0, 0, 0, 0);                          /* LockDosList(LDF_DEVICES | LDF_READ) */
	while (!r && (dl = call(dos, -690, 0, dl, 4, 0, 0, 0)))          /* NextDosEntry(, LDF_DEVICES) */
		if ((!port || *(u32 *)(dl + 8) == port) && (st = *(u32 *)(dl + 28)) > 64 && (env = *(u32 *)((st << 2) + 8)) &&
		    call(*(void **)4, -534, 0, 0, 0, 0, 0, env << 2) && *(u32 *)(env << 2) >= 16 && *(u32 *)((env << 2) + 64) == type) {
			r = 1;
			if (name) {
				b = (const u8 *)(*(u32 *)(dl + 40) << 2);
				for (i = 0; i < b[0] && i < 30; i++) name[i] = b[i + 1];
				name[i] = ':'; name[i + 1] = 0;
			}
		}
	call(dos, -660, 0, 5, 0, 0, 0, 0);                               /* UnLockDosList */
	return r;
}

/* SYS: on a folder disk of the drives module: the node whose handler port is the port of a lock on SYS:
 * (struct FileLock fl_Task +12) has the DosType 'FOLD' */
static int on_folder(void *dos)
{
	u32 l, port;

	if (!(l = Lock_(S.sys))) return 0;
	port = *(u32 *)((l << 2) + 12);
	UnLock_(l);
	return find_dev(dos, 0x464F4C44, port, 0);
}

__attribute__((section(".text.entry"))) int _start(void)
{
	const struct drv_rec *r = (const struct drv_rec *)DRV_ADDR;
	void *sys = *(void **)4, *dos;
	char path[160], dev[32], *end;             /* 31 + 93 + 1 + 17 characters at most */
	u32 root, l, i, cli, fh, old;

	if (!drv_valid(r) || (r->sys_kind != DRV_FFS && r->sys_kind != DRV_HFS) || !r->sys_path[0]) return 5;
	if (!(dos = (void *)call(sys, -552, 37, 0, 0, 0, 0, (u32)S.dos))) return 5;   /* OpenLibrary */
	if (on_folder(dos)) {
		call(sys, -414, 0, 0, 0, 0, 0, (u32)dos);
		return 5;
	}
	sput(dev, S.root);
	i = r->sys_kind == DRV_FFS || find_dev(dos, 0x4D414300, 0, dev);
	end = sput(sput(path, dev), r->sys_path);
	if (!i || !(root = Lock_(path))) {
		out(dos, S.nofolder); out(dos, path[0] == ':' ? path + 1 : path); out(dos, S.nl);
		call(sys, -414, 0, 0, 0, 0, 0, (u32)dos);                    /* CloseLibrary */
		return 5;
	}
	if ((l = Lock_(S.sys))) {
		i = call(dos, -420, 0, l, root, 0, 0, 0);                    /* SameLock: LOCK_SAME 0 */
		UnLock_(l);
		if (!i) {
			UnLock_(root);
			call(sys, -414, 0, 0, 0, 0, 0, (u32)dos);
			return 5;
		}
	}
	for (i = 0; i < NASSIGN; i++) {
		sput(sput(end, "/"), S.sub[i]);
		if ((l = Lock_(path)) && !AssignLock_(S.name[i], l)) UnLock_(l);
	}
	if (!AssignLock_(S.sysname, root)) UnLock_(root);
	if ((cli = call(dos, -492, 0, 0, 0, 0, 0, 0))) {                 /* Cli() */
		if ((fh = call(dos, -30, 0, (u32)S.script, 1005, 0, 0, 0))) {    /* Open, MODE_OLDFILE */
			old = *(u32 *)(cli + 32);
			*(u32 *)(cli + 32) = fh;
			if (old && old != *(u32 *)(cli + 28)) call(dos, -36, 0, old, 0, 0, 0, 0);   /* Close */
		} else out(dos, S.noscript);
	}
	call(sys, -414, 0, 0, 0, 0, 0, (u32)dos);
	return 0;
}
