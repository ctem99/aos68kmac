/* What the CD32 has in its ROM beside the filesystem, for a disc that starts from the CD-ROM drive: part of the handler on the boot
 * disk alone (Makefile MacFileSystem.boot; drives/drives.c CdDisc). A resident of the class RTF_AFTERDOS, which dos.library
 * starts in the first process once SYS: and its assigns stand and before S:Startup-Sequence (3.1 source cli_init.c 278), after ramlib. Where SYS:
 * is the disc this handler was loaded for:
 *  - lowlevel.library and nonvolatile.library, which the disc expects in the ROM, are opened from the Libs drawer of the volume that
 *    would have started without the disc, and stay: OpenLibrary finds them before any of the disc's own (ramlib.asm RLOpenLibrary),
 *    as it finds the ROM's. Nothing else of that drawer is offered: SetPatch on the disc would load the 68040.library from it, which
 *    moves VBR to a table of its own, and a program written for the CD32's 68EC020 with VBR 0 puts its vectors into page 0 (the
 *    music of Zool 2: its level 6 handler was never entered, CIA-B's timer was never stopped and asked at every tick);
 *  - cd.device and freeanim.library (cd32/) are made here and depend on no installation;
 *  - the display's DMA is on. The first open of intuition.library turns bitplanes and sprites off, its first screen turns them on
 *    (3.1 source intuition/isupport.c 637, view.c 867), and on the CD32 the boot animation is that screen (cdui/cdui.c 142). A disc
 *    that shows a View of its own and opens no screen relies on it (cdgsxl, which plays the introduction of many).
 * DEVS: stays the disc's: dos.library reads DEVS:system-configuration next, and the hard disk's is not the disc's. */
#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/resident.h>
#include <dos/dosextens.h>
#include <dos/filehandler.h>
#include "macfs.h"
#include "amiga.h"
#define BADDR_(x) ((void *)((u32)(x) << 2))

extern const struct Resident cdd_romtag, fa_romtag;        /* cd32/cdd.S, cd32/freeanim.S */
extern u32 _start[];

#define LDF_LIST (LDF_DEVICES | LDF_READ)
#define NCAND 8
static u32 cdboot_init(void)
{
	void *sys = *(void **)4, *dos = (void *)X(sys, -552, 37, 0, 0, 0, (u32)"dos.library");      /* OpenLibrary */
	struct Process *me = (struct Process *)X(sys, -294, 0, 0, 0, 0, 0);                         /* FindTask */
	APTR win = me->pr_WindowPtr;
	struct { s32 pri; char name[32]; } c[NCAND], t;
	static const char lib[2][20] = { "lowlevel.library", "nonvolatile.library" }, libs[] = ":Libs/";
	char path[60];
	struct DeviceNode *dn, *own = 0;
	const struct FileSysStartupMsg *fs;
	const u32 *env;
	const u8 *b;
	u32 lock = 0, i, k, n = 0;
	if (!dos) return 0;
	me->pr_WindowPtr = (APTR)-1;                                   /* no requester for a volume that does not answer */
	/* the devices of the start: expansion's MountList is empty by now, the DOS list has them */
	dn = (struct DeviceNode *)X(dos, -654, 0, LDF_LIST, 0, 0, 0);                               /* LockDosList */
	while ((dn = (struct DeviceNode *)X(dos, -690, 0, (u32)dn, LDF_LIST, 0, 0))) {              /* NextDosEntry */
		if (dn->dn_SegList == (BPTR)((u32)_start >> 2)) { own = dn; continue; }
		if (dn->dn_Startup <= 64 || !(fs = BADDR_(dn->dn_Startup))->fssm_Environ || !(env = BADDR_(fs->fssm_Environ)) ||
		    env[DE_TABLESIZE] < DE_BOOTPRI || env[DE_TABLESIZE] > 64 || n == NCAND || !(b = BADDR_(dn->dn_Name))) continue;
		for (i = 0; i < b[0] && i < 30 && b[1 + i]; i++) c[n].name[i] = (char)b[1 + i];
		c[n].name[i] = 0;
		c[n].pri = (s32)env[DE_BOOTPRI];
		for (k = n++; k && c[k].pri > c[k - 1].pri; k--) { t = c[k]; c[k] = c[k - 1]; c[k - 1] = t; }
	}
	X(dos, -660, 0, LDF_LIST, 0, 0, 0);                            /* UnLockDosList */
	lock = X(dos, -84, 0, (u32)"SYS:", ACCESS_READ, 0, 0);         /* Lock */
	if (!own || !lock || ((struct FileLock *)BADDR_(lock))->fl_Task != own->dn_Task) goto out;
	/* what would have started without the disc: the highest boot priority below its own (the floppy drives stand above it) */
	env = BADDR_(((struct FileSysStartupMsg *)BADDR_(own->dn_Startup))->fssm_Environ);
	for (k = 0; k < 2; k++) for (i = 0; i < n; i++) {
		char *q = path;
		const char *f;
		if (c[i].pri >= (s32)env[DE_BOOTPRI]) continue;
		for (f = c[i].name; *f; ) *q++ = *f++;
		for (f = libs; *f; ) *q++ = *f++;
		for (f = lib[k]; (*q++ = *f++); ) ;
		if (X(sys, -552, 40, 0, 0, 0, (u32)path)) {            /* OpenLibrary, left open */
			sys_log("CD32 disc: in place of the ROM's:");
			sys_log(path);
			break;
		}
	}
	X(sys, -102, 0, 0, 0, 0, (u32)&cdd_romtag);                    /* InitResident */
	X(sys, -102, 0, 0, 0, 0, (u32)&fa_romtag);
	sys_log("CD32 disc: cd.device and freeanim.library made");
	/* left open: intuition does it again at the next open when nobody has it */
	if (X(sys, -552, 37, 0, 0, 0, (u32)"intuition.library")) *(volatile u16 *)0xDFF096 = 0x8120;      /* DMACON: SETCLR, BPLEN, SPREN */
out:
	if (lock) X(dos, -90, 0, lock, 0, 0, 0);
	me->pr_WindowPtr = win;
	X(sys, -414, 0, 0, 0, 0, (u32)dos);                            /* CloseLibrary */
	return 0;
}

/* behind the handler's entry (start.S), where the drives module looks for it */
static const char name[] = "CD32 disc", id[] = "CD32 disc 1.0 (25.12.2026)\r\n";
const char endcode[2] __attribute__((aligned(2))) = { 0 };        /* RT_ENDSKIP of the three */
__attribute__((section(".text.entry"), used)) const struct Resident cdboot_tag = {
	RTC_MATCHWORD, (struct Resident *)&cdboot_tag, (APTR)endcode, RTF_AFTERDOS, 1, NT_UNKNOWN, 0, (char *)name, (char *)id, (APTR)cdboot_init
};
