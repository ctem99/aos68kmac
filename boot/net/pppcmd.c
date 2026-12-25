/* MacPPP - makes an internet connection over a serial port with macppp.device: PPP or SLIP, by a modem that it dials and
 * hangs up, or on a cable to the far end (aos68kmac).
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
 *            INIT=ATZ             sent to the modem first, "OK" awaited for 5 s, twice
 *            DIAL=ATDT5550100     the call, "CONNECT" awaited for 60 s; left out: no modem, a cable
 *            SCRIPT=ogin: name word: "my word"    text awaited (30 s) and text sent, in turn, before the link is made; what
 *                                 has a blank in it stands in quotes, "" awaits nothing or sends an empty line
 *   STOP   ends the connection of the MacPPP that runs (as Ctrl-C does) and returns at once
 * serial.device is opened shared and set, then macppp.device (its unit is the port) makes the link. With the link up
 * SYS:Modem/ppp-up <interface> <local> <peer> <dns1> <dns2> configures AmiTCP (interface macppp0 or macppp1; 0.0.0.0 = no
 * name server); when it has ended, SYS:Modem/ppp-down <interface> takes that back. With DIAL the modem is told to hang up
 * (+++, ATH) as soon as the link has ended; at the serial port nothing else does it: HSKo is up again after the last close.
 * Started from its icon it uses SYS:Modem/Settings and writes into a window, whose close gadget is STOP.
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
#define AbortIO(io)   X(SysBase, -480, 0, 0, 0, 0, 0, 0, (u32)(io), 0, 0)
#define SetSignal(v, m) X(SysBase, -306, (v), (m), 0, 0, 0, 0, 0, 0, 0)
#define FindTask(n)   X(SysBase, -294, 0, 0, 0, 0, 0, 0, (u32)(n), 0, 0)
#define GetMsg(p)     X(SysBase, -372, 0, 0, 0, 0, 0, (u32)(p), 0, 0, 0)
#define ReplyMsg(m)   X(SysBase, -378, 0, 0, 0, 0, 0, 0, (u32)(m), 0, 0)
#define WaitPort(p)   X(SysBase, -384, 0, 0, 0, 0, 0, (u32)(p), 0, 0, 0)
#define SendPkt(k, p, r) X(DOSBase, -246, 0, (u32)(k), (p), (r), 0, 0, 0, 0, 0)
#define SelectInput(f) X(DOSBase, -294, 0, (f), 0, 0, 0, 0, 0, 0, 0)
#define SelectOutput(f) X(DOSBase, -300, 0, (f), 0, 0, 0, 0, 0, 0, 0)
#define Read(f, b, n) X(DOSBase, -42, 0, (u32)(f), (u32)(b), (n), 0, 0, 0, 0, 0)
#define IoErr()       X(DOSBase, -132, 0, 0, 0, 0, 0, 0, 0, 0, 0)
#define Fault(c, b, n) X(DOSBase, -468, 0, (c), 0, (u32)(b), (n), 0, 0, 0, 0)
#define SystemTagList(c, t) X(DOSBase, -606, 0, (u32)(c), (u32)(t), 0, 0, 0, 0, 0, 0)
#define L(a) (*(u32 *)(a))
#define W(a) (*(u16 *)(a))
#define B(a) (*(u8 *)(a))
#define CTRL_C 0x1000u                  /* SIGBREAKF_CTRL_C (dos/dos.h) */
#define PORTNAME "MacPPP"
#define SETTINGS "SYS:Modem/Settings"
#define NIO 88                          /* struct IOSana2Req */
#define NSER 82                         /* struct IOExtSer (devices/serial.h) */
#define SER_RBUF 52
#define SER_BAUD 60
#define SER_READLEN 76
#define SER_FLAGS 79
#define CMD_READ 2
#define CMD_WRITE 3
#define CMD_CLEAR 5
#define SDCMD_QUERY 9
#define SDCMD_SETPARAMS 11
#define SERF_XDISABLED 0x80
#define SERF_SHARED 0x20
#define SERF_7WIRE 0x04
#define RBUF 8192

static char text[4096], line[256];
static struct ppplink link, last;
static u32 unit, flags = SERF_7WIRE | SERF_XDISABLED, tags[6];
static const char *init, *call, *script;    /* INIT, DIAL; SCRIPT's words one after the other, words of them */
static u32 words, ser;                      /* the request of the open serial port */
static int online, ending;                  /* a call is made; Ctrl-C no longer counts */
static u32 con, conport, packet[17] __attribute__((aligned(4)));  /* the window of a start from the icon; struct StandardPacket (dos/dosextens.h) */
static int closed;                          /* its close gadget was hit */
static char typed[80];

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
/* SCRIPT's line into words, each with its 0 behind it, in its own place */
static int pairs(char *s)
{
	char *d = s, *w;
	script = s;
	for (words = 0; ; words++) {
		char end = ' ';
		while (*s == ' ' || *s == '\t') s++;
		if (!*s) return 1;
		if (*s == '"') { end = '"'; s++; }
		for (w = d; *s && *s != end && (end == '"' || *s != '\t'); ) *d++ = *s++;
		if (*s) s++;
		else if (end == '"') return 0;
		*d++ = 0;
		if (slen(w) > 63) return 0;
	}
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
	name = find("PORT\0RATE\0HANDSHAKE\0LINK\0MTU\0USER\0PASSWORD\0LOCAL\0PEER\0DNS\0INIT\0DIAL\0SCRIPT\0", s);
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
	case 10: init = *v ? v : 0; return 1;
	case 11: call = *v ? v : 0; return 1;
	case 12: return pairs(v);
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

static void run(const char *name, int up)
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

/* the window's next read, which its close gadget ends with nothing read */
static void ask(void)
{
	u32 fh = con << 2;
	L((u32)packet + 10) = (u32)&packet[5];      /* ln_Name: the packet; dp_Link: the message */
	packet[5] = (u32)packet;
	packet[7] = 'R'; packet[10] = L(fh + 36); packet[11] = (u32)typed; packet[12] = sizeof typed;   /* fh_Arg1 */
	SendPkt(&packet[5], L(fh + 8), conport);    /* fh_Type */
}
static int shut(void)
{
	if (con && !closed && GetMsg(conport)) {
		if ((s32)packet[8] > 0) ask(); else closed = 1;     /* dp_Res1: characters read */
	}
	return closed;
}
/* whether the user ends the connection */
static int stopped(void) { return !ending && (shut() || SetSignal(0, CTRL_C) & CTRL_C); }

/* ---------------- the modem ---------------- */
/* waits up to ticks fiftieths of a second for one of the n strings that stand one after the other in list: its place there,
 * -1 none came, -2 ended by the user. What the line sent behind it is not read. */
static int await(const char *list, int n, u32 ticks)
{
	char seen[64], c;
	const char *w;
	u32 t, left, i, len;
	int k;
	mset(seen, 0, sizeof seen);
	for (t = 0; ; t += 5) {
		W(ser + 28) = SDCMD_QUERY; DoIO(ser);
		for (left = L(ser + 32); left; left--) {
			W(ser + 28) = CMD_READ; L(ser + 36) = 1; L(ser + 40) = (u32)&c;
			if (DoIO(ser) & 0xff) continue;
			for (i = 0; i < sizeof seen - 1; i++) seen[i] = seen[i + 1];
			seen[i] = (char)(c & 0x7f);             /* a login prompt may come with parity */
			for (k = 0; k < n; k++) {
				w = nth(list, (u32)k); len = slen(w);
				for (i = 0; i < len && seen[sizeof seen - len + i] == w[i]; i++) ;
				if (i == len) return k;
			}
		}
		if (stopped()) return -2;
		if (t >= ticks) return -1;
		Delay(5);
	}
}

/* text and end sent: 0; -1 the line does not take them (the modem is off), -2 ended by the user */
static int tell(const char *text, const char *end)
{
	const char *s = text;
	int i, k = 0;
	for (i = 0; i < 2 && !k; i++, s = end) {
		u32 t;
		if (!*s) continue;
		W(ser + 28) = CMD_WRITE; L(ser + 36) = slen(s); L(ser + 40) = (u32)s;
		SendIO(ser);
		for (t = 0; !k && !CheckIO(ser); t += 2) {
			if (stopped()) k = -2;
			else if (t >= 250) k = -1;
			else Delay(2);
		}
		if (k) AbortIO(ser);
		WaitIO(ser);
	}
	return k;
}

/* the call ended: the escape with its second of silence before it, then the command; a modem that lost the carrier says so */
static void hangup(void)
{
	int k;
	if (!online) return;
	online = 0; ending = 1;
	if (await("NO CARRIER", 1, 75) == 0) return;
	(void)tell("+++", "");
	k = await("OK\0NO CARRIER", 2, 150);
	if (k == 1) return;
	(void)tell(k ? "\rATH" : "ATH", "\r");       /* no OK: the call was over before, and the modem has a line "+++" begun */
	if (await("OK\0NO CARRIER", 2, 150) < 0) PutStr("Not hung up: no answer from the modem\n");
}

static int failed(int k)
{
	pf("Not connected: %s\n", (u32)(k == -2 ? "stopped" : "no answer from the modem"), 0, 0, 0, 0, 0);
	return 0;
}

/* INIT, DIAL and SCRIPT: 1 = the link can be made */
static int dial(void)
{
	const char *w;
	int i, k = 0;
	u32 n;
	W(ser + 28) = CMD_CLEAR; DoIO(ser);
	if (init) {
		for (i = 0, k = -1; i < 2 && k == -1; i++) if (!(k = tell(init, "\r"))) k = await("OK\0ERROR", 2, 250);
		if (k < 0) return failed(k);
		if (k) { pf("Not connected: %s refused by the modem\n", (u32)init, 0, 0, 0, 0, 0); return 0; }
		(void)await("\n", 1, 50);               /* the rest of its line */
	}
	if (call) {
		pf("Modem: %s\n", (u32)call, 0, 0, 0, 0, 0);
		if (!(k = tell(call, "\r"))) k = await("CONNECT\0BUSY\0NO CARRIER\0NO DIALTONE\0NO DIAL TONE\0NO ANSWER\0ERROR", 7, 3000);
		if (k > 0) {
			pf("Not connected: %s\n", (u32)nth("busy\0no carrier\0no dial tone\0no dial tone\0no answer\0"
			   "number refused by the modem", (u32)k - 1), 0, 0, 0, 0, 0);
			return 0;
		}
		if (k < 0) {                            /* a character ends the call that is being made */
			(void)failed(k);
			ending = 1;
			if (!tell("\r", "")) online = await("OK\0NO CARRIER\0CONNECT", 3, 150) == 2;
			return 0;
		}
		online = 1;
		(void)await("\n", 1, 50);
		Delay(50);
	}
	for (n = 0; n < words; n += 2) {
		w = nth(script, n);
		if (*w && (k = await(w, 1, 1500)) < 0) {
			if (k == -2) return failed(k);
			pf("Not connected: \"%s\" of SCRIPT did not come\n", (u32)w, 0, 0, 0, 0, 0);
			return 0;
		}
		if (n + 1 < words && (k = tell(nth(script, n + 1), "\r"))) return failed(k);
	}
	return 1;
}

/* command cmd kept by the device, meanwhile the user can end the link: 1 = so ended */
static int kept(u32 io, u32 stop, u16 cmd, struct ppplink *l)
{
	u32 sig = 1u << B(L(io + 14) + 15), user = CTRL_C | (con ? 1u << B(conport + 15) : 0), got;   /* mn_ReplyPort, mp_SigBit */
	int c = 0;
	W(io + 28) = cmd; L(io + 76) = (u32)l;
	SendIO(io);
	for (got = 0; !CheckIO(io); got = Wait(sig | (c ? 0 : user))) {
		if (c || !(got & CTRL_C || stopped())) continue;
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
	if (!dial()) goto shut;
	link.accm = flags & SERF_XDISABLED ? 0 : 0x000A0000;    /* XON, XOFF: $11, $13 */
	c = kept(io, stop, PPP_START, &link);
	e = B(io + 31);
	if (e || link.reason) {
		if (e) pf("Not connected: unit %ld is in use\n", unit, 0, 0, 0, 0, 0);
		else pf("Not connected: %s\n", (u32)why(link.reason), 0, 0, 0, 0, 0);
		goto shut;
	}
	pf("Connected: %ld baud, %s, address %s, far end %s\n", link.baud, (u32)nth("PPP\0SLIP\0", link.mode),
	   (u32)ipstr(link.local, a), (u32)ipstr(link.peer, b), 0, 0);
	if (!c) run("ppp-up", 1);
	c |= kept(io, stop, PPP_WAIT, &last);
	hangup();
	run("ppp-down", 0);
	if (c) { PutStr("Disconnected\n"); rc = 0; }
	else { pf("Disconnected: %s\n", (u32)why(last.reason), 0, 0, 0, 0, 0); rc = 5; }
shut:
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
	else { ser = io; rc = connection(port); hangup(); }
	CloseDevice(io);
out:
	DeleteIORequest(io);
	return rc;
}

/* MacPPP's one run at a time: its port, whose task STOP signals */
static u32 only(const char *file, int stop)
{
	u32 port = stop ? 0 : CreateMsgPort(), other, rc = 10;
	Forbid();
	other = FindPort(PORTNAME);
	if (other && stop) Signal(L(other + 16), CTRL_C);           /* mp_SigTask */
	if (!other && port) { L(port + 10) = (u32)PORTNAME; AddPort(port); }
	Permit();
	if (stop) {
		rc = other ? 0 : 5;
		if (!other) PutStr("Not stopped: MacPPP does not run\n");
	} else if (other) PutStr("Not started: MacPPP already runs\n");
	else if (port) {
		if (settings(file)) rc = serial(port);
		RemPort(port);
	}
	if (port) DeleteMsgPort(port);
	return rc;
}

/* started from the icon: input from NIL:, output into a window that stays until its close gadget is hit */
static u32 window(void)
{
	u32 rc = 20, nil = Open("NIL:", MODE_OLDFILE), in, out;
	con = Open("CON:0/20/600/120/Internet by Modem/CLOSE", MODE_NEWFILE);
	conport = CreateMsgPort();
	if (nil && con && conport) {
		in = SelectInput(nil); out = SelectOutput(con);
		ask();
		rc = only(SETTINGS, 0);
		while (!shut()) WaitPort(conport);
		(void)SelectInput(in); (void)SelectOutput(out);
	}
	if (conport) DeleteMsgPort(conport);
	if (con) Close(con);
	if (nil) Close(nil);
	return rc;
}

ENTRY int _start(void)
{
	u32 args[2], rd, me, start = 0, rc = 10;
	SysBase = *(void **)4;
	me = FindTask(0);
	if (!L(me + 172)) {                                         /* pr_CLI 0: the Workbench's message comes first */
		(void)WaitPort(me + 92);                            /* pr_MsgPort */
		start = GetMsg(me + 92);
	}
	DOSBase = (void *)OpenLibrary("dos.library", 37);
	if (!DOSBase) rc = 20;
	else if (start) rc = window();
	else {
		args[0] = args[1] = 0;
		rd = ReadArgs("FILE,STOP/S", args, 0);
		if (rd) {
			rc = only(args[0] ? (const char *)args[0] : SETTINGS, args[1] != 0);
			FreeArgs(rd);
		} else {
			Fault(IoErr(), line, sizeof line);
			pf("MacPPP: %s\n", (u32)line, 0, 0, 0, 0, 0);
		}
	}
	if (DOSBase) CloseLibrary(DOSBase);
	if (start) { Forbid(); ReplyMsg(start); }                   /* the Workbench unloads this program after it */
	return (int)rc;
}
