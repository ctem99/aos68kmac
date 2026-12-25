/* MacSerial: serial.device follows the system's Serial preferences (C:MacSerial, started in S:User-Startup;
 * amiga/serial_install.py).
 *   MacSerial [QUIET]          every first open of a port takes the settings of the Serial preferences
 *   MacSerial PRINTER 0|1      the port of a serial printer: 0 modem port, 1 printer port
 * The port's serial.device (cart/devices/serial.c) opens a port with the rate of the Early Startup Control, 8N1 and
 * xON/xOFF. The command puts a wrapper before its Open and Close (exec SetFunction; the jump table is in RAM,
 * cart/devices/romdev.c dev_add): a first open that succeeded is followed by intuition's GetPrefs and an
 * SDCMD_SETPARAMS with the caller's own request, as the original device reads the preferences in its Open
 * (AmigaOS 3.1 source, devs/serial/begin.asm serBufPrep). A program that sends its own SDCMD_SETPARAMS comes later and
 * keeps its settings. The wrapper stays until the next restart: a block of public memory with a public semaphore named
 * MacSerial, by which a second start finds it.
 * PRINTER writes the unit number into the PUNT chunk (prefs/printertxt.h struct PrinterUnitPrefs) of
 * ENVARC:Sys/printer.prefs and ENV:Sys/printer.prefs; IPrefs passes the change in ENV: to printer.device.
 * Return code: 0 done or already in place, 10 not.
 * Library calls: register arguments per the AmigaOS 3.1 autodocs (v40/fd), through lc(); one HUNK_CODE with
 * RELOC32 (p96/elf2hunk.py). The wrapper (section .text.res) is copied and so has no relocation: the Makefile checks it. */
#include <exec/types.h>
#include <exec/memory.h>
#include <exec/execbase.h>
#include <exec/semaphores.h>
#include <exec/devices.h>
#include <devices/serial.h>
#include <intuition/preferences.h>
#include <dos/dos.h>

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef int s32;

/* ---- the wrapper ---- */
struct res {
	struct SignalSemaphore sem;          /* public; held while prefs is in use */
	char name[10];
	u32 open, close;                     /* the device's own vectors */
	void *intuition;
	u32 opens[2];                        /* by unit; the device has none open when the wrapper goes in */
	struct Unit *unit[2];                /* io_Unit of each */
	u16 baud[7], buf[6];
	struct Preferences prefs;
};
#define RES __attribute__((section(".text.res"), used, noinline)) static
#define IN  static inline __attribute__((always_inline))

__asm__(
	"\t.section .text.res,\"ax\"\n"
	"\t.even\n"
	"res_code:\n"
	"res_ptr:\t.long 0\n"                /* struct res of this copy */
	"res_open:\n"                        /* a6 device, a1 request, d0 unit, d1 flags */
	"\tmovem.l\t%d0-%d1/%a1/%a6, -(%sp)\n"
	"\tmove.l\tres_ptr(%pc), -(%sp)\n"
	"\tbsr.w\topened\n"
	"\tlea\t20(%sp), %sp\n"
	"\trts\n"
	"res_close:\n"                       /* a6 device, a1 request */
	"\tmovem.l\t%a1/%a6, -(%sp)\n"
	"\tmove.l\tres_ptr(%pc), -(%sp)\n"
	"\tbsr.w\tclosed\n"
	"\tlea\t12(%sp), %sp\n"
	"\trts\n"
	"\t.text\n");
extern u8 res_code[] __asm__("res_code"), res_open[] __asm__("res_open"), res_close[] __asm__("res_close"), res_end[] __asm__("res_end");

/* fn with the registers of a library or device call: position independent, unlike lc() below. a6 is saved here: the
 * compiler may hold a frame in it */
IN u32 at(u32 fn, void *base, u32 d0, u32 d1, void *a0, void *a1)
{
	register u32 r0 __asm__("d0") = d0, r1 __asm__("d1") = d1;
	register void *p0 __asm__("a0") = a0, *p1 __asm__("a1") = a1;
	register u32 f __asm__("a2") = fn;
	register void *b __asm__("a3") = base;
	__asm__ volatile("move.l %%a6, -(%%sp)\n\tmove.l %5, %%a6\n\tjsr (%4)\n\tmove.l (%%sp)+, %%a6" : "+d"(r0), "+d"(r1), "+a"(p0), "+a"(p1) : "a"(f), "a"(b) : "cc", "memory");
	return r0;
}
#define LVO(base, n) ((u32)(base) + (u32)(n))

IN void setparams(void *dev, struct IOExtSer *io)
{
	io->IOSer.io_Command = SDCMD_SETPARAMS;
	io->IOSer.io_Flags = IOF_QUICK;
	at(LVO(dev, -30), dev, 0, 0, 0, io);                 /* BeginIO: done when it returns */
}

/* the preferences' settings for the port that io has just opened (its fields hold the port's settings) */
RES void follow(struct res *r, void *dev, struct IOExtSer *io)
{
	void *sys = *(void **)4;
	u16 cmd = io->IOSer.io_Command, rate;
	u8 flags = io->IOSer.io_Flags, type = io->IOSer.io_Message.mn_Node.ln_Type;
	u32 rbuf = io->io_RBufLen, ext = io->io_ExtFlags, baud = io->io_Baud;
	u8 rl = io->io_ReadLen, wl = io->io_WriteLen, sb = io->io_StopBits, sf = io->io_SerFlags, par, shk;

	at(LVO(sys, -564), sys, 0, 0, &r->sem, 0);           /* ObtainSemaphore */
	at(LVO(r->intuition, -132), r->intuition, sizeof r->prefs, 0, &r->prefs, 0);   /* GetPrefs */
	rate = r->prefs.BaudRate;
	if (rate < 7) io->io_Baud = r->baud[rate];           /* BAUD_MIDI: the port's rate stays */
	io->io_ReadLen = (u8)(8 - (r->prefs.SerRWBits >> 4));
	io->io_WriteLen = (u8)(8 - (r->prefs.SerRWBits & SWRITE_BITS));
	io->io_StopBits = (u8)((r->prefs.SerStopBuf >> 4) + 1);
	if ((r->prefs.SerStopBuf & SBUFSIZE_BITS) < 6) io->io_RBufLen = r->buf[r->prefs.SerStopBuf & SBUFSIZE_BITS];
	par = r->prefs.SerParShk >> 4;
	shk = r->prefs.SerParShk & SHSHAKE_BITS;
	at(LVO(sys, -570), sys, 0, 0, &r->sem, 0);           /* ReleaseSemaphore */

	io->io_ExtFlags = ext & ~(SEXTF_MSPON | SEXTF_MARK);
	if (par == SPARITY_MARK) io->io_ExtFlags |= SEXTF_MSPON | SEXTF_MARK;
	if (par == SPARITY_SPACE) io->io_ExtFlags |= SEXTF_MSPON;
	io->io_SerFlags = (u8)(sf & ~(SERF_PARTY_ON | SERF_PARTY_ODD | SERF_XDISABLED));   /* the opener's 7WIRE stays */
	if (par) io->io_SerFlags |= SERF_PARTY_ON;
	if (par == SPARITY_ODD) io->io_SerFlags |= SERF_PARTY_ODD;
	if (shk != SHSHAKE_XON) io->io_SerFlags |= SERF_XDISABLED;
	if (shk == SHSHAKE_RTS) io->io_SerFlags |= SERF_7WIRE;
	setparams(dev, io);
	if (io->IOSer.io_Error) {                            /* not accepted: the port as the device opened it */
		io->io_Baud = baud; io->io_RBufLen = rbuf; io->io_ExtFlags = ext;
		io->io_ReadLen = rl; io->io_WriteLen = wl; io->io_StopBits = sb; io->io_SerFlags = sf;
		setparams(dev, io);
	}
	io->IOSer.io_Error = 0;
	io->IOSer.io_Command = cmd;
	io->IOSer.io_Flags = flags;
	io->IOSer.io_Message.mn_Node.ln_Type = type;
}

RES u32 opened(struct res *r, u32 unit, u32 flags, struct IOExtSer *io, void *dev)
{
	u32 e = at(r->open, dev, unit, flags, 0, io);
	if (!io->IOSer.io_Error && unit < 2) {
		r->unit[unit] = io->IOSer.io_Unit;
		if (!r->opens[unit]++) follow(r, dev, io);
	}
	return e;
}

RES u32 closed(struct res *r, struct IOExtSer *io, void *dev)
{
	u32 u;
	for (u = 0; u < 2; u++)
		if (r->opens[u] && r->unit[u] == io->IOSer.io_Unit) { r->opens[u]--; break; }
	return at(r->close, dev, 0, 0, 0, io);
}
__asm__("\t.section .text.res,\"ax\"\n\t.balign 4\nres_end:\n\t.text\n");

/* ---- entry and library calls ---- */
s32 ms_main(void);
__asm__(
	"\t.section .text.entry,\"ax\"\n"
	"\t.globl\t_start\n"
	"_start:\n"
	"\tmovem.l\t%d2-%d7/%a2-%a6, -(%sp)\n"
	"\tjsr\tms_main\n"
	"\tmovem.l\t(%sp)+, %d2-%d7/%a2-%a6\n"
	"\trts\n"
	"\t.text\n"
	/* u32 lc(base, lvo, d0, d1, d2, d3, a0, a1) */
	"\t.globl\tlc\n"
	"lc:\n"
	"\tmovem.l\t%d2-%d7/%a2-%a6, -(%sp)\n"
	"\tmove.l\t48(%sp), %a6\n"
	"\tmove.l\t52(%sp), %d7\n"
	"\tmovem.l\t56(%sp), %d0-%d3/%a0-%a1\n"
	"\tjsr\t0(%a6, %d7.l)\n"
	"\tmovem.l\t(%sp)+, %d2-%d7/%a2-%a6\n"
	"\trts\n");
u32 lc(void *base, s32 lvo, u32 d0, u32 d1, u32 d2, u32 d3, u32 a0, u32 a1);
static struct ExecBase *SysBase;
static void *DOSBase;
#define EX(lvo, d0, d1, a0, a1)  lc(SysBase, lvo, (u32)(d0), (u32)(d1), 0, 0, (u32)(a0), (u32)(a1))
#define DS(lvo, d1, d2, d3)      lc(DOSBase, lvo, 0, (u32)(d1), (u32)(d2), (u32)(d3), 0, 0)
#define Forbid()          EX(-132, 0, 0, 0, 0)
#define Permit()          EX(-138, 0, 0, 0, 0)
#define FindName(l, n)    (void *)EX(-276, 0, 0, l, n)
#define CloseLibrary(b)   EX(-414, 0, 0, 0, b)
#define SetFunction(b, o, f) lc(SysBase, -420, (u32)(f), 0, 0, 0, (u32)(o), (u32)(b))
#define OpenLibrary(n, v) (void *)EX(-552, v, 0, 0, n)
#define FindSemaphore(n)  (void *)EX(-594, 0, 0, 0, n)
#define AddSemaphore(s)   EX(-600, 0, 0, 0, s)
#define CacheClearU()     EX(-636, 0, 0, 0, 0)
#define AllocVec(n, f)    (void *)EX(-684, n, f, 0, 0)
#define FreeVec(p)        EX(-690, 0, 0, 0, p)
#define Open(n, m)        DS(-30, n, m, 0)
#define Close(f)          DS(-36, f, 0, 0)
#define Read(f, b, n)     (s32)DS(-42, f, b, n)
#define Write(f, b, n)    (s32)DS(-48, f, b, n)
#define DeleteFile(n)     (s32)DS(-72, n, 0, 0)
#define Rename(a, b)      (s32)DS(-78, a, b, 0)
#define ReadArgs(t, a)    DS(-798, t, a, 0)
#define FreeArgs(r)       DS(-858, r, 0, 0)
#define PutStr(s)         DS(-948, s, 0, 0)

static s32 not(const char *a, const char *b) { PutStr(a); PutStr(b); PutStr("\n"); return RETURN_ERROR; }

/* ---- the wrapper's installation ---- */
static s32 start(int quiet)
{
	static const u16 baud[7] = { 110, 300, 1200, 2400, 4800, 9600, 19200 }, buf[6] = { 512, 1024, 2048, 4096, 8000, 16000 };
	static const char name[10] = "MacSerial";
	const char *why = 0;
	u32 n = (u32)(res_end - res_code), i;
	struct Library *dev, *intuition = OpenLibrary("intuition.library", 37);
	struct res *r;
	u8 *code;

	if (!intuition) return not("Not started: MacSerial (", "intuition.library not opened)");
	r = AllocVec(sizeof *r + 4 + n, MEMF_PUBLIC | MEMF_CLEAR);
	if (!r) { CloseLibrary(intuition); return not("Not started: MacSerial (", "no free memory)"); }
	code = (u8 *)(((u32)(r + 1) + 3) & ~3u);
	for (i = 0; i < n; i++) code[i] = res_code[i];
	*(struct res **)code = r;
	for (i = 0; i < 7; i++) r->baud[i] = baud[i];
	for (i = 0; i < 6; i++) r->buf[i] = buf[i];
	for (i = 0; i < 10; i++) r->name[i] = name[i];
	r->sem.ss_Link.ln_Name = r->name;
	r->intuition = intuition;                            /* stays open with the wrapper */
	CacheClearU();

	Forbid();
	if (FindSemaphore(name)) why = "";
	else if (!(dev = FindName(&SysBase->DeviceList, "serial.device"))) why = "serial.device not found)";
	else if (dev->lib_OpenCnt) why = "serial.device in use)";
	else {
		AddSemaphore(&r->sem);
		r->open = *(u32 *)((u8 *)dev - 4);               /* before the new vector can be called */
		r->close = *(u32 *)((u8 *)dev - 10);
		SetFunction(dev, -6, code + (res_open - res_code));
		SetFunction(dev, -12, code + (res_close - res_code));
	}
	Permit();
	if (why) { FreeVec(r); CloseLibrary(intuition); }
	if (why && *why) return not("Not started: MacSerial (", why);
	if (!quiet) PutStr(why ? "No change: serial.device follows the Serial preferences already\n"
	                       : "Started: serial.device follows the Serial preferences\n");
	return RETURN_OK;
}

/* ---- the printer's port ---- */
#define PREFMAX 8192
#define PUNT_LEN 56u                                     /* struct PrinterUnitPrefs: 4 LONG reserved, unit, flags, name[32] */
#define L4(a, b, c, d) ((u32)(a) << 24 | (u32)(b) << 16 | (u32)(c) << 8 | (u32)(d))
static u32 rd(const u8 *p) { return L4(p[0], p[1], p[2], p[3]); }
static void wrl(u8 *p, u32 v) { p[0] = (u8)(v >> 24); p[1] = (u8)(v >> 16); p[2] = (u8)(v >> 8); p[3] = (u8)v; }

/* the file whole at p (PREFMAX bytes); its length, -1: no such file or not read */
static s32 load(const char *path, u8 *p)
{
	u32 f = Open(path, MODE_OLDFILE);
	s32 n;
	if (!f) return -1;
	n = Read(f, p, PREFMAX);
	Close(f);
	return n;
}
static int save(const char *path, const u8 *p, s32 n)
{
	u32 f = Open(path, MODE_NEWFILE);
	s32 w;
	if (!f) return 0;
	w = Write(f, p, n);
	return Close(f) && w == n;
}
/* the unit into the n bytes of an IFF PREF file; the new length, 0: not one */
static s32 set_unit(u8 *p, s32 n, u32 unit)
{
	u32 end, at, len, i;
	if (n < 12 || n > PREFMAX - 8 - (s32)PUNT_LEN || rd(p) != L4('F', 'O', 'R', 'M') || rd(p + 8) != L4('P', 'R', 'E', 'F')) return 0;
	end = rd(p + 4);
	if (end < 4 || end > (u32)n - 8) return 0;
	end += 8;
	for (at = 12; at + 8 <= end; at += 8 + len + (len & 1)) {
		len = rd(p + at + 4);
		if (len > end - at - 8) return 0;
		if (rd(p + at) == L4('P', 'U', 'N', 'T') && len >= 20) { wrl(p + at + 24, unit); return n; }
	}
	end += end & 1;
	for (i = 0; i < 8 + PUNT_LEN; i++) p[end + i] = 0;
	wrl(p + end, L4('P', 'U', 'N', 'T'));
	wrl(p + end + 4, PUNT_LEN);
	wrl(p + end + 24, unit);
	end += 8 + PUNT_LEN;
	wrl(p + 4, end - 8);
	return (s32)end;
}
static s32 printer(u32 unit, int quiet)
{
	static const char arc[] = "ENVARC:Sys/printer.prefs", new[] = "ENVARC:Sys/printer.new", env[] = "ENV:Sys/printer.prefs";
	u8 *p = AllocVec(2 * PREFMAX, MEMF_PUBLIC), *q = p + PREFMAX;
	const char *a = 0, *b = arc;
	s32 n, m;

	if (!p) return not("Not set: the printer's port", " (no free memory)");
	if ((n = load(arc, p)) < 0) a = "Not found: ";
	else if (!(n = set_unit(p, n, unit))) a = "Not understood: ";
	else if (!save(new, p, n)) { DeleteFile(new); a = "Not written: "; }
	else {                                               /* the old file goes only when the new one is whole */
		DeleteFile(arc);
		if (!Rename(new, arc)) a = "Not written: ";
	}
	if (!a) {                                            /* ENV:'s own settings stay; without the file there ENVARC:'s are copied */
		if ((m = load(env, q)) >= 0 && (m = set_unit(q, m, unit))) { if (!save(env, q, m)) a = "Not written: ", b = env; }
		else if (!save(env, p, n)) a = "Not written: ", b = env;
	}
	FreeVec(p);
	if (a) return not(a, b);
	if (!quiet) PutStr(unit ? "Printer: printer port\n" : "Printer: modem port\n");
	return RETURN_OK;
}

s32 ms_main(void)
{
	s32 arg[2] = { 0, 0 }, rc;
	u32 ra;
	SysBase = *(struct ExecBase **)4;
	if (!(DOSBase = OpenLibrary("dos.library", 37))) return RETURN_FAIL;
	if (!(ra = ReadArgs("PRINTER/N/K,QUIET/S", arg))) rc = not("Not understood: ", "the arguments (PRINTER/N/K,QUIET/S)");
	else {
		if (!arg[0]) rc = start(arg[1] != 0);
		else if (*(u32 *)arg[0] > 1) rc = not("Not understood: ", "PRINTER (0 modem port, 1 printer port)");
		else rc = printer(*(u32 *)arg[0], arg[1] != 0);
		FreeArgs(ra);
	}
	CloseLibrary(DOSBase);
	return rc;
}
