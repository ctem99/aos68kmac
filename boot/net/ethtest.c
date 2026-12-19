/* ethtest - test of a SANA-II driver against tests/ethpeer.py on the same network (tests/run.py tests macether, daynaport).
 * ethtest DEVICE/A,UNIT/N,SPARE/S
 * The unit is opened, queried and configured; then frames of type $88B5 are read with 64 requests and done as their first
 * data byte says: E send the data back to the sender; B count; S answer with the counts (below); O offline, a write that is
 * to be refused, online, then answer; M and m add and delete the multicast address in the data and answer; Q answer, end.
 * An answer goes to the sender as a write: the byte, the frames counted as B, struct Sana2DeviceStats without LastStart,
 * the result of the command (0: as wanted). SPARE: a second task that only counts, at the Shell's priority.
 * Output on the cartridge's console ([ethtest] ...). */
#include "rt.h"

#define Wait(m)       X(SysBase, -318, (m), 0, 0, 0, 0, 0, 0, 0, 0)
#define GetMsg(p)     X(SysBase, -372, 0, 0, 0, 0, 0, (u32)(p), 0, 0, 0)
#define SendIO(io)    X(SysBase, -462, 0, 0, 0, 0, 0, 0, (u32)(io), 0, 0)
#define AbortIO(io)   X(SysBase, -480, 0, 0, 0, 0, 0, 0, (u32)(io), 0, 0)
#define WaitIO(io)    X(SysBase, -474, 0, 0, 0, 0, 0, 0, (u32)(io), 0, 0)
#define AllocVec(n, f) X(SysBase, -684, (n), (f), 0, 0, 0, 0, 0, 0, 0)
#define FreeVec(p)    X(SysBase, -690, 0, 0, 0, 0, 0, 0, (u32)(p), 0, 0)
#define L(a) (*(u32 *)(a))
#define W(a) (*(u16 *)(a))
#define B(a) (*(u8 *)(a))
#define TYPE 0x88B5
#define NR 64
#define NW 8

static u8 (*rbuf)[1520], (*wbuf)[1520];                        /* NR and NW buffers */
static u32 rio[NR], wio[NW], tags[6], gstats[9];
static int wbusy[NW];

static void say(const char *f, u32 a, u32 b, u32 c, u32 d, u32 e, u32 g)
{
	static char s[200];
	char *p = s;
	u32 v[6], i = 0, h = *(volatile u32 *)0x00F7F120;          /* bench/reboot.c: RTGINFO[8], the console's print */
	v[0] = a; v[1] = b; v[2] = c; v[3] = d; v[4] = e; v[5] = g;
	for (; *f; f++) {
		if (*f == '%' && f[1] == 'd') { p = catnum(p, v[i++]); f++; }
		else if (*f == '%' && f[1] == 's') { p = cat(p, (const char *)v[i++]); f++; }
		else if (*f == '%' && f[1] == 'x') { u32 x = v[i++]; *p++ = "0123456789abcdef"[x >> 4 & 15]; *p++ = "0123456789abcdef"[x & 15]; f++; }
		else *p++ = *f;
	}
	*p = 0;
	if (h) ((void (*)(const char *))h)(s);
	PutStr(s);
}

/* SANA-II buffer hooks (a0 = to, a1 = from, d0 = n), register arguments */
__asm__("	.text\n"
"hook:	move.l	%d0, %d1\n"
"	beq.s	2f\n"
"1:	move.b	(%a1)+, (%a0)+\n"
"	subq.l	#1, %d1\n"
"	bne.s	1b\n"
"2:	moveq	#1, %d0\n"
"	rts\n");
extern void hook(void);

static int wfree(void)
{
	int i;
	for (;;) {
		for (i = 0; i < NW; i++) {
			if (wbusy[i] && B(wio[i] + 8) != 5) { WaitIO(wio[i]); wbusy[i] = 0; }      /* ln_Type NT_MESSAGE: under way */
			if (!wbusy[i]) return i;
		}
		Delay(1);
	}
}
static void drain(void) { int i; for (i = 0; i < NW; i++) if (wbusy[i]) { WaitIO(wio[i]); wbusy[i] = 0; } }
static void put(const u8 *to, const u8 *data, u32 n)
{
	int i = wfree();
	u32 w = wio[i];
	mcpy(wbuf[i], data, n);
	W(w + 28) = 3; B(w + 30) = 0;                                  /* CMD_WRITE */
	mset((void *)(w + 56), 0, 16); mcpy((void *)(w + 56), to, 6);
	L(w + 36) = TYPE; L(w + 72) = n; L(w + 76) = (u32)wbuf[i];
	SendIO(w); wbusy[i] = 1;
}
static int cmd(u32 io, int c) { W(io + 28) = (u16)c; B(io + 30) = 0; DoIO(io); return (s32)(signed char)B(io + 31); }
static void read_on(int i) { W(rio[i] + 28) = 2; B(rio[i] + 30) = 0; L(rio[i] + 36) = TYPE; L(rio[i] + 76) = (u32)rbuf[i]; SendIO(rio[i]); }

ENTRY int _start(void)
{
	static u32 args[3];
	static const char tmpl[] = "DEVICE/A,UNIT/N,SPARE/S";
	u32 rd, rport, port, c, unit, q[9], counted = 0, n;
	int i, e, rc = 20, end = 0;
	u8 mac[6], a[80];
	SysBase = *(void **)4;
	DOSBase = (void *)OpenLibrary("dos.library", 37);
	if (!DOSBase) return 20;
	mset(args, 0, sizeof args);
	if (!(rd = ReadArgs(tmpl, args, 0))) return 20;
	unit = args[1] ? *(u32 *)args[1] : 0;
	if (args[2]) for (;;) (*(volatile u32 *)&args[2])++;           /* started on its own as a load */
	if (!(rbuf = (void *)AllocVec((NR + NW) * 1520, 0x10001))) return 20;
	wbuf = rbuf + NR;
	rport = CreateMsgPort(); port = CreateMsgPort();
	c = CreateIORequest(port, 88);
	tags[0] = 0x800B0001; tags[1] = (u32)hook; tags[2] = 0x800B0002; tags[3] = (u32)hook; tags[4] = 0;
	L(c + 84) = (u32)tags;
	if (OpenDevice((const char *)args[0], unit, c, 0)) { say("[ethtest] not opened: %s\n", args[0], 0, 0, 0, 0, 0); goto out; }
	for (i = 0; i < NR; i++) { rio[i] = CreateIORequest(rport, 88); mcpy((void *)(rio[i] + 20), (void *)(c + 20), 8); L(rio[i] + 84) = L(c + 84); }
	for (i = 0; i < NW; i++) { wio[i] = CreateIORequest(port, 88); mcpy((void *)(wio[i] + 20), (void *)(c + 20), 8); L(wio[i] + 84) = L(c + 84); }
	mset(q, 0, sizeof q); q[0] = 34; L(c + 80) = (u32)q;
	e = cmd(c, 9);                                                 /* S2_DEVICEQUERY */
	say("[ethtest] query %d: %d bytes, MTU %d, %d bit/s, type %d\n", (u32)e, q[1], *(u32 *)((u32)q + 18), *(u32 *)((u32)q + 22), *(u32 *)((u32)q + 26), 0);
	e = cmd(c, 10); mcpy(mac, (void *)(c + 40), 6);                /* S2_GETSTATIONADDRESS */
	e |= cmd(c, 11);                                               /* S2_CONFIGINTERFACE */
	i = cmd(c, 11);                                                /* again: S2ERR_BAD_STATE 4 */
	for (n = 0; n < NR; n++) read_on((int)n);
	say("[ethtest] ready %x:%x:%x:%x:%x:%x", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
	say(" (%d, %d)\n", (u32)e, (u32)i, 0, 0, 0, 0);
	while (!end) {
		u32 m, k;
		Wait(1u << B(rport + 15));
		while ((m = GetMsg(rport)) != 0) {
			u8 *d = (u8 *)L(m + 76), op = d[0], from[6];
			n = L(m + 72);
			for (k = 0; k < NR && rio[k] != m; k++) ;
			if (B(m + 31)) { if (B(m + 31) != 0xFE) read_on((int)k); continue; }          /* IOERR_ABORTED: ended below */
			mcpy(from, (void *)(m + 40), 6);
			if (op == 'E') put(from, d, n);
			else if (op == 'B') counted++;
			else {
				e = 0;
				if (op == 'O') {
					drain();
					e |= cmd(c, 26) ? 1 : 0;                       /* S2_OFFLINE */
					W(c + 28) = 3; mset((void *)(c + 56), 0xff, 6); L(c + 36) = TYPE; L(c + 72) = 4; L(c + 76) = (u32)d;
					DoIO(c); e |= B(c + 31) == 10 && L(c + 32) == 3 ? 0 : 2;       /* S2ERR_OUTOFSERVICE, S2WERR_UNIT_OFFLINE */
					Delay(50);
					e |= cmd(c, 25) ? 4 : 0;                       /* S2_ONLINE */
				} else if (op == 'M' || op == 'm') {
					mcpy((void *)(c + 40), d + 1, 6);
					e = cmd(c, op == 'M' ? 14 : 15);
				} else if (op == 'Q') end = 1;
				L(c + 80) = (u32)gstats; cmd(c, 22);               /* S2_GETGLOBALSTATS */
				mset(a, 0, sizeof a);
				a[0] = op; mcpy(a + 4, &counted, 4); mcpy(a + 8, gstats, 28); mcpy(a + 36, &e, 4);
				put(from, a, 40);
				say("[ethtest] %s: %d\n", (u32)(op == 'O' ? "offline, online" : op == 'M' ? "multicast added" : op == 'm' ? "multicast deleted" : op == 'Q' ? "end" : "counts"), (u32)e, 0, 0, 0, 0);
				if (op == 'S') counted = 0;
			}
			read_on((int)k);
		}
	}
	drain();
	for (i = 0; i < NR; i++) { AbortIO(rio[i]); WaitIO(rio[i]); DeleteIORequest(rio[i]); }
	for (i = 0; i < NW; i++) DeleteIORequest(wio[i]);
	CloseDevice(c);
	say("[ethtest] closed\n", 0, 0, 0, 0, 0, 0);
	rc = 0;
out:
	DeleteIORequest(c); DeleteMsgPort(port); DeleteMsgPort(rport);
	FreeVec(rbuf);
	FreeArgs(rd);
	CloseLibrary(DOSBase);
	return rc;
}
