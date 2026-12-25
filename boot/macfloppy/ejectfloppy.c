/* EjectFloppy: the disk out of the Mac's floppy drive (macfloppy.device unit 0), which has no eject button.
 * Shell: EjectFloppy   no arguments; return code 0 = ejected, 10 = not (the reason is printed)
 * Workbench: a tool; a failure is shown in a requester, the disk's icon shows that it went.
 * Every filesystem that stands on macfloppy.device first writes what it holds (ACTION_FLUSH) and leaves the drive
 * alone while the disk goes out (ACTION_INHIBIT). CrossDOS refuses the second with ERROR_OBJECT_IN_USE while a file
 * that was made or written to is open on a disk that is not write protected; a file open for reading only does not
 * hold the disk. Such a file has 5 s to be closed, then the disk stays in; a filesystem that refuses for another
 * reason keeps it at once, and the text says so. A filesystem that has not been started
 * (dn_Task 0) holds nothing and is not started for this.
 * Position independent, one hunk, no relocations (bench/mkhunk.py): the strings are arrays in one structure. */
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef int s32;

#define TD_EJECT 23
#define TDERR_DiskChanged 29            /* no disk in the drive */
#define TDERR_BadUnitNum 32             /* the device has found no floppy controller or no drive */
#define DEVICELIST 350                  /* exec/execbase.h DeviceList */
#define ACTION_FLUSH 27
#define ACTION_INHIBIT 31
#define ERROR_OBJECT_IN_USE 202
#define ERROR_ACTION_NOT_KNOWN 209
#define DOSTRUE 0xFFFFFFFF
#define LDF_READ 1
#define LDF_DEVICES 4
#define MAXFS 8                         /* DOS devices on the one drive (PC disks, Mac disks, ...) */

static const struct {
	char dos[12], intuition[18], dev[17];
	char ejected[21], nodisk[52], inuse[60], refused[56], drive[43], nodrive[56], nodev[56], nomem[56];
	char title[12], gadget[9], fmt[3];
} S = {
	"dos.library", "intuition.library", "macfloppy.device",
	"Floppy disk ejected\n",
	"Not ejected: floppy disk (no disk in the drive)\n",
	"Not ejected: floppy disk (a file is open for writing)\n",
	"Not ejected: floppy disk (refused by its filesystem)\n",
	"Not ejected: floppy disk (drive error)\n",
	"Not opened: macfloppy.device (no floppy drive found)\n",
	"Not opened: macfloppy.device (not found in DEVS:)\n",
	"Not opened: macfloppy.device (not enough memory)\n",
	"EjectFloppy", "Continue", "%s",
};

/* u32 lvocall(base, lvo, regs[12] = d0-d7, a0-a3) */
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
	"	movem.l	(%a5), %d0-%d7/%a0-%a3\n"
	"	rts\n"
	"1:	movem.l	(%sp)+, %d2-%d7/%a2-%a6\n"
	"	rts\n");

static void *exec, *dos;
static u32 ca(void *b, s32 lvo, u32 d0, u32 d1, u32 a0, u32 a1)
{ u32 r[12] = { d0, d1, 0, 0, 0, 0, 0, 0, a0, a1 }; return lvocall(b, lvo, r); }
/* dos.library: arguments from d1 on */
static u32 dc(s32 lvo, u32 d1, u32 d2, u32 d3)
{ u32 r[12] = { 0, d1, d2, d3 }; return lvocall(dos, lvo, r); }

static void say(const char *s, int wb, int failed)
{
	void *ib;
	if (!wb) { dc(-948, (u32)s, 0, 0); return; }                       /* PutStr */
	if (!failed) return;
	ib = (void *)ca(exec, -552, 37, 0, 0, (u32)S.intuition);           /* OpenLibrary */
	if (ib) {
		static char m[64];
		u32 es[5] = { 20, 0, (u32)S.title, (u32)S.fmt, (u32)S.gadget }, args[1] = { (u32)m }, r[12] = { 0 };
		u32 i;
		for (i = 0; i < sizeof m - 1 && s[i] && s[i] != '\n'; i++) m[i] = s[i];
		m[i] = 0;
		r[9] = (u32)es; r[11] = (u32)args;
		lvocall(ib, -588, r);                                      /* EasyRequestArgs */
		ca(exec, -414, 0, 0, 0, (u32)ib);                          /* CloseLibrary */
	}
}

static int is_ram(u32 a) { return a && ca(exec, -534, 0, 0, 0, a) != 0; }   /* TypeOfMem */

/* dn_Startup of a DOS device names macfloppy.device. The word is a BPTR to a FileSysStartupMsg only for a disk's
 * filesystem; it may also be a small number or a BSTR, so what it points to is looked at only where there is memory */
static int on_floppy(u32 startup)
{
	u32 a = startup << 2, n, i;
	const u8 *b;
	if (startup >> 30 || !is_ram(a) || !is_ram(a + 15)) return 0;
	n = *(u32 *)(a + 4);                                               /* fssm_Device, a BSTR */
	if (n >> 30 || !is_ram(n << 2) || !is_ram((n << 2) + sizeof S.dev)) return 0;
	b = (const u8 *)(n << 2);
	for (i = 0; S.dev[i]; i++) if (b[1 + i] != (u8)S.dev[i]) return 0;
	return b[0] == i || (b[0] == i + 1 && !b[1 + i]);                  /* its length with or without the end 0 */
}

/* the handler ports of the drive's filesystems. Packets are sent after the list is free again: a handler may need it */
static u32 filesystems(u32 *port)
{
	u32 n = 0, i, p, dl = dc(-654, LDF_DEVICES | LDF_READ, 0, 0);      /* LockDosList */
	while ((dl = dc(-690, dl, LDF_DEVICES, 0)) != 0 && n < MAXFS) {    /* NextDosEntry */
		p = *(volatile u32 *)(dl + 8);                             /* dn_Task */
		if (!p || !on_floppy(*(volatile u32 *)(dl + 28))) continue;   /* dn_Startup */
		for (i = 0; i < n && port[i] != p; i++) ;
		if (i == n) port[n++] = p;
	}
	dc(-660, LDF_DEVICES | LDF_READ, 0, 0);                            /* UnLockDosList */
	return n;
}

static u32 packet(u32 port, u32 type, u32 arg) { return dc(-240, port, type, arg); }   /* DoPkt */

/* 1 = the filesystem is off the drive, 0 = it knows no ACTION_INHIBIT, -1 = a file is open, -2 = refused otherwise */
static int inhibit(u32 port)
{
	u32 i, e;
	for (i = 0; i < 50; i++) {
		if (packet(port, ACTION_INHIBIT, DOSTRUE)) return 1;
		e = dc(-132, 0, 0, 0);                                     /* IoErr */
		if (e == ERROR_ACTION_NOT_KNOWN) return 0;
		if (e != ERROR_OBJECT_IN_USE) return -2;
		dc(-198, 5, 0, 0);                                         /* Delay(0.1 s) */
	}
	return -1;
}

/* why the device did not open. Its own "nothing there" is TDERR_BadUnitNum; every other failure is IOERR_OPENFAIL, from exec
 * for a device that is not there, or from the device, which then stands in the list, for want of memory */
static const char *unopened(u8 err)
{
	u32 there;
	if (err == TDERR_BadUnitNum) return S.nodrive;
	ca(exec, -132, 0, 0, 0, 0);                                        /* Forbid */
	there = ca(exec, -276, 0, 0, (u32)exec + DEVICELIST, (u32)S.dev);  /* FindName */
	ca(exec, -138, 0, 0, 0, 0);                                        /* Permit */
	return there ? S.nomem : S.nodev;
}

static const char *eject(void)
{
	const char *m = S.nomem;
	u32 mp = ca(exec, -666, 0, 0, 0, 0), port[MAXFS], n, i;            /* CreateMsgPort */
	u8 *io = mp ? (u8 *)ca(exec, -654, 48, 0, mp, 0) : 0, held[MAXFS]; /* CreateIORequest(port, sizeof IOStdReq) */
	int e;
	if (io && !ca(exec, -444, 0, 0, (u32)S.dev, (u32)io)) {            /* OpenDevice(name, 0, io, 0) */
		n = filesystems(port);
		m = 0;
		for (i = 0; i < n; i++) {
			packet(port[i], ACTION_FLUSH, 0);
			e = inhibit(port[i]);
			held[i] = e > 0;
			if (e < 0) { m = e == -1 ? S.inuse : S.refused; n = i; }
		}
		if (!m) {
			*(u16 *)(io + 28) = TD_EJECT; io[30] = 0;
			*(u32 *)(io + 36) = 1; *(u32 *)(io + 40) = 0; *(u32 *)(io + 44) = 0;   /* io_Length 1: out */
			ca(exec, -456, 0, 0, 0, (u32)io);                          /* DoIO */
			m = !io[31] ? S.ejected : io[31] == TDERR_DiskChanged ? S.nodisk : S.drive;
		}
		while (n--) if (held[n]) packet(port[n], ACTION_INHIBIT, 0);
		ca(exec, -450, 0, 0, 0, (u32)io);                          /* CloseDevice */
	} else if (io) m = unopened(io[31]);
	if (io) ca(exec, -660, 0, 0, (u32)io, 0);                          /* DeleteIORequest */
	if (mp) ca(exec, -672, 0, 0, mp, 0);                               /* DeleteMsgPort */
	return m;
}

__attribute__((section(".text.entry"))) int _start(void)
{
	u32 proc, wbmsg = 0;
	int rc = 20;
	exec = *(void **)4;
	proc = ca(exec, -294, 0, 0, 0, 0);                                  /* FindTask(NULL) */
	if (!*(volatile u32 *)(proc + 172)) {                              /* pr_CLI 0: Workbench start */
		ca(exec, -384, 0, 0, proc + 92, 0);                         /* WaitPort(&pr_MsgPort) */
		wbmsg = ca(exec, -372, 0, 0, proc + 92, 0);                 /* GetMsg: the WBStartup */
	}
	dos = (void *)ca(exec, -552, 37, 0, 0, (u32)S.dos);
	if (dos) {
		const char *m = eject();
		rc = m == S.ejected ? 0 : 10;
		say(m, wbmsg != 0, rc);
		ca(exec, -414, 0, 0, 0, (u32)dos);
	}
	if (wbmsg) { ca(exec, -132, 0, 0, 0, 0); ca(exec, -378, 0, 0, 0, wbmsg); }   /* Forbid, ReplyMsg */
	return rc;
}
