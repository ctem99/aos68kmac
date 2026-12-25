/* MacPPP - makes an internet connection over a serial port with macppp.device: PPP or SLIP, on a cable to the far end
 * (a computer, or a terminal server that needs no dialling) (aos68kmac).
 *
 * MacPPP FILE,STOP/S
 *   FILE   the settings, default SYS:Modem/Settings: one NAME=value a line, names in any case, ";" starts a comment line
 *            PORT=modem           modem or printer (serial.device unit 0, 1)
 *            RATE=57600           110 to 57600 baud, 8 data bits, no parity, 1 stop bit
 *            HANDSHAKE=hardware   hardware, xonxoff or none
 *            LINK=ppp             ppp or slip
 *            MTU=576              largest packet, 68 to 1500 bytes
 *            USER=, PASSWORD=     for the far end's login (PAP or CHAP MD5), up to 63 characters each
 *            LOCAL=, PEER=        the IP addresses of the two ends; 0.0.0.0 or left out: given by the far end (PPP)
 *            DNS=                 a name server; 0.0.0.0 or left out: given by the far end (PPP)
 *   STOP   ends the connection of the MacPPP that runs (as Ctrl-C does) and returns at once
 * serial.device is opened shared and set, then macppp.device (its unit is the port) makes the link. With the link up
 * SYS:Modem/ppp-up <interface> <local> <peer> <dns1> <dns2> configures AmiTCP (interface macppp0 or macppp1; 0.0.0.0 = no
 * name server); when it has ended, SYS:Modem/ppp-down <interface> takes that back.
 * Return code: 0 ended by STOP or Ctrl-C, 5 ended otherwise, 10 not connected. */
#include "rt.h"
#include "macppp.h"

#define Forbid()      X(SysBase, -132, 0, 0, 0, 0, 0, 0, 0, 0, 0)
#define Permit()      X(SysBase, -138, 0, 0, 0, 0, 0, 0, 0, 0, 0)
#define Wait(m)       X(SysBase, -318, (m), 0, 0, 0, 0, 0, 0, 0, 0)
#define Signal(t, m)  X(SysBase, -324, (m), 0, 0, 0, 0, 0, (u32)(t), 0, 0)
#define AddPort(p)    X(SysBase, -354, 0, 0, 0, 0, 0, 0, (u32)(p), 0, 0)
#define RemPort(p)    X(SysBase, -360, 0, 0, 0, 0, 0, 0, (u32)(p), 0, 0)
#define FindPort(n)   X(SysBase, -390, 0, 0, 0, 0, 0, 0, (u32)(n), 0, 0)
#define SendIO(io)    X(SysBase, -462, 0, 0, 0, 0, 0, 0, (u32)(io), 0, 0)
#define CheckIO(io)   X(SysBase, -468, 0, 0, 0, 0, 0, 0, (u32)(io), 0, 0)
#define WaitIO(io)    X(SysBase, -474, 0, 0, 0, 0, 0, 0, (u32)(io), 0, 0)
#define Read(f, b, n) X(DOSBase, -42, 0, (u32)(f), (u32)(b), (n), 0, 0, 0, 0, 0)
#define IoErr()       X(DOSBase, -132, 0, 0, 0, 0, 0, 0, 0, 0, 0)
#define Fault(c, b, n) X(DOSBase, -468, 0, (c), 0, (u32)(b), (n), 0, 0, 0, 0)
#define SystemTagList(c, t) X(DOSBase, -606, 0, (u32)(c), (u32)(t), 0, 0, 0, 0, 0, 0)
#define L(a) (*(u32 *)(a))
#define W(a) (*(u16 *)(a))
#define B(a) (*(u8 *)(a))
#define CTRL_C 0x1000u                  /* SIGBREAKF_CTRL_C (dos/dos.h) */
#define PORTNAME "MacPPP"
#define NIO 88                          /* struct IOSana2Req */
#define NSER 82                         /* struct IOExtSer (devices/serial.h) */
#define SER_RBUF 52
#define SER_BAUD 60
#define SER_READLEN 76
#define SER_FLAGS 79
#define SDCMD_SETPARAMS 11
#define SERF_XDISABLED 0x80
#define SERF_SHARED 0x20
#define SERF_7WIRE 0x04
#define RBUF 8192

static char text[4096], line[256];
static struct ppplink link, last;
static u32 unit, flags = SERF_7WIRE | SERF_XDISABLED, tags[6];

static int copyfn(void) { return 1; }   /* SANA-II buffer hooks: no packets are read or written here */

/* the n-th of the strings that stand one after the other in s */
static const char *nth(const char *s, u32 n) { while (n) { while (*s) s++; s++; n--; } return s; }

static int upper(int c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }
static int same(const char *a, const char *b)
{
	while (*a && upper(*a) == upper(*b)) { a++; b++; }
	return upper(*a) == upper(*b);
}
/* the place of the word w among the strings that stand one after the other in s, up to an empty one; -1: not there */
static int find(const char *s, const char *w)
{
	int i;
	for (i = 0; *s; i++, s = nth(s, 1)) if (same(s, w)) return i;
	return -1;
}
static int number(const char *s, u32 *v)
{
	u32 n = 0;
	if (!*s) return 0;
	for (; *s >= '0' && *s <= '9'; s++) if ((n = 10 * n + (u32)(*s - '0')) > 99999) return 0;
	*v = n;
	return !*s;
}
static int address(const char *s, u32 *v)
{
	u32 a = 0, n, i;
	for (i = 0; i < 4; i++) {
		if (*s < '0' || *s > '9') return 0;
		for (n = 0; *s >= '0' && *s <= '9'; s++) if ((n = 10 * n + (u32)(*s - '0')) > 255) return 0;
		a = a << 8 | n;
		if (*s++ != (i < 3 ? '.' : 0)) return 0;
	}
	*v = a;
	return 1;
}
static int word(const char *s, char *d) { if (slen(s) > 63) return 0; (void)cat(d, s); return 1; }

/* one line of the settings: 1 = understood */
static int setting(char *s)
{
	char *v = s, *e;
	int name, k;
	while (*s == ' ' || *s == '\t') s++;
	if (!*s || *s == ';') return 1;
	for (v = s; *v && *v != '='; v++) ;
	if (!*v) return 0;
	for (e = v; e > s && (e[-1] == ' ' || e[-1] == '\t'); e--) ;
	*e = 0; v++;
	name = find("PORT\0RATE\0HANDSHAKE\0LINK\0MTU\0USER\0PASSWORD\0LOCAL\0PEER\0DNS\0", s);
	if (name != 5 && name != 6) {           /* every character of a name or password counts */
		while (*v == ' ' || *v == '\t') v++;
		for (e = v + slen(v); e > v && (e[-1] == ' ' || e[-1] == '\t'); e--) ;
		*e = 0;
	}
	switch (name) {
	case 0: k = find("modem\0printer\0", v); unit = (u32)k; return k >= 0;
	case 1: return number(v, &link.baud) && link.baud >= 110 && link.baud <= 57600;
	case 2:
		k = find("hardware\0xonxoff\0none\0", v);
		flags = k == 0 ? SERF_7WIRE | SERF_XDISABLED : k == 1 ? 0 : SERF_XDISABLED;
		return k >= 0;
	case 3: k = find("ppp\0slip\0", v); link.mode = (u32)k; return k >= 0;
	case 4: return number(v, &link.mtu) && link.mtu >= 68 && link.mtu <= 1500;
	case 5: return word(v, link.user);
	case 6: return word(v, link.password);
	case 7: return address(v, &link.local);
	case 8: return address(v, &link.peer);
	case 9: return address(v, &link.dns[0]);
	}
	return 0;
}

static int settings(const char *file)
{
	u32 fh = Open(file, MODE_OLDFILE), at = 0;
	s32 n;
	char *s = text;
	int number;
	if (fh) {
		while ((n = (s32)Read(fh, text + at, sizeof text - 1 - at)) > 0) at += (u32)n;
		Close(fh);
	}
	if (!fh) {
		Fault(IoErr(), line, sizeof line);
		pf("Not read: %s (%s)\n", (u32)file, (u32)line, 0, 0, 0, 0);
		return 0;
	}
	link.mtu = 576; link.baud = 57600;
	for (number = 1; s < text + at; number++) {
		char *e = s;
		int ok;
		while (*e && *e != '\n') e++;
		*e = 0;
		if (e > s && e[-1] == '\r') e[-1] = 0;
		ok = setting(s);
		if (!ok) {
			pf("Not started: line %ld of %s is not understood\n", (u32)number, (u32)file, 0, 0, 0, 0);
			return 0;
		}
		s = e + 1;
	}
	if (link.mode == LINK_SLIP && !flags) { PutStr("Not started: SLIP with XON/XOFF\n"); return 0; }
	if (link.mode == LINK_SLIP && (!link.local || !link.peer)) { PutStr("Not started: SLIP needs LOCAL and PEER\n"); return 0; }
	return 1;
}

static void script(const char *name, int up)
{
	char *q = cat(line, "C:Execute SYS:Modem/");
	char a[16];
	q = cat(q, name); q = cat(q, " macppp"); q = catnum(q, unit);
	if (up) {
		q = cat(cat(q, " "), ipstr(link.local, a)); q = cat(cat(q, " "), ipstr(link.peer, a));
		q = cat(cat(q, " "), ipstr(link.dns[0], a)); q = cat(cat(q, " "), ipstr(link.dns[1], a));
	}
	tags[0] = 0;                                /* TAG_DONE: this program's input and output, waited for */
	if (SystemTagList(line, tags)) pf("Not run without an error: SYS:Modem/%s\n", (u32)name, 0, 0, 0, 0, 0);
}

/* why there is no link (any more): the ENDED_* numbers */
static const char *why(u32 reason)
{
	return nth("?\0serial port not opened\0no answer from the far end\0login refused\0login method not supported\0"
	           "no address from the far end\0ended by the far end\0line lost\0stopped\0", reason);
}

/* command cmd kept by the device, meanwhile Ctrl-C ends the link: 1 = Ctrl-C came */
static int kept(u32 io, u32 stop, u16 cmd, struct ppplink *l)
{
	u32 sig = 1u << B(L(io + 14) + 15);         /* mn_ReplyPort, mp_SigBit */
	int c = 0;
	W(io + 28) = cmd; L(io + 76) = (u32)l;
	SendIO(io);
	while (!CheckIO(io)) {
		if (!(Wait(sig | (c ? 0 : CTRL_C)) & CTRL_C) || c) continue;
		c = 1;
		W(stop + 28) = PPP_STOP; L(stop + 76) = (u32)&last;
		SendIO(stop);
	}
	WaitIO(io);
	if (c) WaitIO(stop);
	return c;
}

static u32 connection(u32 port)
{
	u32 io = CreateIORequest(port, NIO), stop = CreateIORequest(port, NIO), rc = 10, e;
	char a[16], b[16];
	int c;
	if (!io || !stop) { PutStr("Not started: no memory\n"); goto out; }
	tags[0] = 0x800B0001; tags[1] = (u32)copyfn;       /* S2_CopyToBuff, S2_CopyFromBuff (devices/sana2.h) */
	tags[2] = 0x800B0002; tags[3] = (u32)copyfn;
	tags[4] = 0;
	L(io + 84) = (u32)tags;
	if (OpenDevice("DEVS:Networks/macppp.device", unit, io, 0)) { PutStr("Not opened: DEVS:Networks/macppp.device\n"); goto out; }
	mcpy((void *)stop, (void *)io, NIO);
	link.accm = flags & SERF_XDISABLED ? 0 : 0x000A0000;    /* XON, XOFF: $11, $13 */
	c = kept(io, stop, PPP_START, &link);
	e = B(io + 31);
	if (e || link.reason) {
		if (e) pf("Not connected: unit %ld is in use\n", unit, 0, 0, 0, 0, 0);
		else pf("Not connected: %s\n", (u32)why(link.reason), 0, 0, 0, 0, 0);
		goto closed;
	}
	pf("Connected: %ld baud, %s, address %s, far end %s\n", link.baud, (u32)nth("PPP\0SLIP\0", link.mode),
	   (u32)ipstr(link.local, a), (u32)ipstr(link.peer, b), 0, 0);
	if (!c) script("ppp-up", 1);
	c |= kept(io, stop, PPP_WAIT, &last);
	script("ppp-down", 0);
	if (c) { PutStr("Disconnected\n"); rc = 0; }
	else { pf("Disconnected: %s\n", (u32)why(last.reason), 0, 0, 0, 0, 0); rc = 5; }
closed:
	CloseDevice(io);
out:
	if (io) DeleteIORequest(io);
	if (stop) DeleteIORequest(stop);
	return rc;
}

/* the serial port, held open with its parameters set as long as the link is there */
static u32 serial(u32 port)
{
	u32 io = CreateIORequest(port, NSER), rc = 10, e;
	if (!io) { PutStr("Not started: no memory\n"); return rc; }
	B(io + SER_FLAGS) = (u8)(SERF_SHARED | flags);
	e = OpenDevice("serial.device", unit, io, 0) & 0xff;
	if (e) {
		pf(e == 1 ? "Not opened: serial.device unit %ld (in use)\n" : "Not opened: serial.device unit %ld (error %ld)\n",
		   unit, e, 0, 0, 0, 0);
		goto out;
	}
	W(io + 28) = SDCMD_SETPARAMS;
	L(io + SER_RBUF) = RBUF; L(io + SER_BAUD) = link.baud;
	B(io + SER_READLEN) = 8; B(io + SER_READLEN + 1) = 8; B(io + SER_READLEN + 2) = 1;   /* io_WriteLen, io_StopBits */
	B(io + SER_FLAGS) = (u8)(SERF_SHARED | flags);
	e = DoIO(io) & 0xff;
	if (e) pf("Not set: %ld baud on serial.device unit %ld (error %ld)\n", link.baud, unit, e, 0, 0, 0);
	else rc = connection(port);
	CloseDevice(io);
out:
	DeleteIORequest(io);
	return rc;
}

ENTRY int _start(void)
{
	u32 args[2], rd, port, other, rc = 10;
	const char *file;
	SysBase = *(void **)4;
	DOSBase = (void *)OpenLibrary("dos.library", 37);
	if (!DOSBase) return 20;
	args[0] = args[1] = 0;
	rd = ReadArgs("FILE,STOP/S", args, 0);
	if (!rd) {
		Fault(IoErr(), line, sizeof line);
		pf("MacPPP: %s\n", (u32)line, 0, 0, 0, 0, 0);
		CloseLibrary(DOSBase);
		return 10;
	}
	file = args[0] ? (const char *)args[0] : "SYS:Modem/Settings";
	port = args[1] ? 0 : CreateMsgPort();
	Forbid();
	other = FindPort(PORTNAME);
	if (other && args[1]) Signal(L(other + 16), CTRL_C);        /* mp_SigTask */
	if (!other && port) { L(port + 10) = (u32)PORTNAME; AddPort(port); }
	Permit();
	if (args[1]) {
		rc = other ? 0 : 5;
		if (!other) PutStr("Not stopped: MacPPP does not run\n");
	} else if (other) PutStr("Not started: MacPPP already runs\n");
	else if (port) {
		if (settings(file)) rc = serial(port);
		RemPort(port);
	}
	if (port) DeleteMsgPort(port);
	FreeArgs(rd);
	CloseLibrary(DOSBase);
	return (int)rc;
}
