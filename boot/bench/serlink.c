/* serlink: test of the serial link over Wi-Fi (cart/scsi.c serlink_tick, cart/devices/serial.c "Wi-Fi link";
 * docs/serial-midi.md "Serial link over Wi-Fi"), against bench/serlink_peer.py, a host UDP peer on qemu's
 * -netdev dgram (test seriallink). Run it from S:User-Startup ("Run >NIL: serlink") with the modem port on the
 * Wi-Fi link; results go to the debug console as "[serlink] ..." lines, ending with "[serlink] done, errors N".
 * Steps (the peer's part in brackets):
 *  1. serial.device unit 0 opened, SDCMD_SETPARAMS: xON/xOFF off (binary data), a 16 KB receive buffer; "SLGO\n"
 *     written [the peer answers from then on];
 *  2. 32768 bytes read (LCG seed 7: s = s * 1103515245 + 12345, byte = s >> 16, as bench/sertest's SEND) and
 *     compared [sent in frames of 512 bytes, with a frame number skipped, a frame sent twice, a frame from another
 *     host and one with a wrong UDP checksum among them];
 *  3. 32768 bytes written (LCG seed 3) [compared there];
 *  4. 100 rounds of 8 bytes read (one CMD_READ that waits for them) and written back [the peer times each round];
 *  5. unit 0 closed (serial.device logs the link's counters); Paula's serial port: SERPER 372, "PAULA\n" through
 *     SERDAT with SERDATR TBE polled, 32 bytes read with SERDATR RBF polled and INTREQ RBF cleared after each
 *     [LCG seed 9], written back; "SLEND\n" [the peer's verdict, "SLOK\n" or "SLBAD\n"] read the same way.
 * "serlink PAIR A" and "serlink PAIR B": two machines linked (test seriallink's two-machine and bridge phases;
 * docs/serial-midi.md "Two machines"), each through serial.device unit 0, whether that is the Wi-Fi link or the SCC:
 *  1. in step: each writes "H" every 200 ms until a byte of the other comes, then "A" once; done when the other's "A"
 *     came; then "S", and what comes up to the other's "S" is left;
 *  2. A writes 32768 bytes (LCG seed 3), B reads and compares them and writes 32768 back (LCG seed 7), A compares;
 *     A times the whole (E-clock, timer.device ReadEClock);
 *  3. echoes: for 1, 8, 64 and 512 bytes, 32 rounds each: A writes the bytes and reads them back (one CMD_READ that
 *     waits for them), timed by the E-clock; B reads and writes them back; A prints min, median and max per size.
 * Lines go to the debug console ("[serlink] pair A: ...") and to the Shell (PutStr), the last "[serlink] pair A done,
 * errors N". "serlink SAY <text>" puts "[serlink] <text>" on the debug console (a test's progress mark).
 * The debug console is written only when the cartridge is there (HWINFO[0] 'AOSH', RTGINFO[8] set).
 * Built by "make serlink" (position-independent code in one hunk, like bench/sertest.c). */
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef signed char s8;
typedef int s32;

struct node { struct node *succ, *pred; u8 type; s8 pri; const char *name; };
struct msg  { struct node n; void *port; u16 len; };
struct ioser { struct msg m; void *device, *unit; u16 cmd; u8 flags; s8 error; u32 actual, length; u8 *data; u32 offset;
               u32 ctlchar, rbuflen, extflags, baud, brktime; u8 term[8]; u8 readlen, writelen, stopbits, serflags; u16 status; };
_Static_assert(sizeof(struct ioser) == 82, "struct IOExtSer");

#define CMD_READ  2
#define CMD_WRITE 3
#define SDCMD_QUERY 9
#define SDCMD_SETPARAMS 11
#define SERF_XDISABLED 0x80
#define N_DATA 32768
#define CUST(o)  (*(volatile u16 *)(0x00DFF000 + (o)))
#define SERDATR 0x018
#define SERDAT  0x030
#define SERPER  0x032
#define INTREQ  0x09C
#define RTGINFO ((volatile u32 *)0x00F7F100)
#define HWINFO  ((volatile u32 *)0x00F7F000)
#define CMD_CLEAR 5
#define N_ECHO 32

u32 lvo(void *base, int off, u32 d0, u32 d1, u32 a0, u32 a1);
__asm__("	.text\n"
	"	.globl	lvo\n"
	"lvo:	movem.l	%d2/%a6, -(%sp)\n"
	"	move.l	12(%sp), %a6\n"
	"	move.l	16(%sp), %d2\n"
	"	movem.l	20(%sp), %d0-%d1\n"
	"	movem.l	28(%sp), %a0-%a1\n"
	"	jsr	0(%a6,%d2.l)\n"
	"	movem.l	(%sp)+, %d2/%a6\n"
	"	rts\n");
#define CALL(base, off, D0, D1, A0, A1) lvo((void *)(base), (off), (u32)(D0), (u32)(D1), (u32)(A0), (u32)(A1))

static void *sys, *dos, *port;
static struct ioser *io;
static u32 errors;
static u8 *buf, *want;                       /* N_DATA bytes each (AllocMem: beyond the reach of pc-relative code) */

static void *timer;                          /* timer.device's base (ReadEClock); 0: not opened */
static int to_shell;                         /* PAIR: lines also to the Shell */
static void say(const char *s)
{
	if (HWINFO[0] == 0x414F5348 && RTGINFO[8]) ((void (*)(const char *))RTGINFO[8])(s);
	if (to_shell) CALL(dos, -948, 0, s, 0, 0);                /* PutStr(d1) */
}
static void sayd(u32 v)                      /* v in decimal */
{
	char b[12], *p = b + 11;
	*p = 0;
	do { *--p = (char)('0' + v % 10); v /= 10; } while (v);
	say(p);
}
static void sayx(const char *s, u32 v)
{
	static const char h[] = "0123456789abcdef";
	char b[12];
	int i;
	for (i = 0; i < 8; i++) b[i] = h[(v >> (28 - 4 * i)) & 15];
	b[8] = '\n'; b[9] = 0;
	say(s); say(b);
}
static void check(int ok, const char *what) { say(ok ? "[serlink] ok: " : "[serlink] FAIL: "); say(what); say("\n"); if (!ok) errors++; }
static void delay(u32 ticks) { CALL(dos, -198, 0, ticks, 0, 0); }     /* Delay(d1), 1/50 s */
static s8 cmd(u16 c, void *data, u32 len)
{
	io->cmd = c; io->data = data; io->length = len; io->actual = 0; io->flags = 0;
	return (s8)CALL(sys, -456, 0, 0, 0, io);                     /* DoIO */
}
static void lcg(u8 *p, u32 n, u32 s) { u32 i; for (i = 0; i < n; i++) { s = s * 1103515245u + 12345u; p[i] = (u8)(s >> 16); } }
static int same(const u8 *a, const u8 *b, u32 n) { u32 i; for (i = 0; i < n; i++) if (a[i] != b[i]) return 0; return 1; }

/* n bytes in QUERY-sized reads, within ticks (1/50 s) of no byte coming; the count read */
static u32 rd(u8 *p, u32 n, u32 ticks)
{
	u32 got = 0, idle = 0;
	while (got < n) {
		u32 k;
		cmd(SDCMD_QUERY, 0, 0);
		k = io->actual;
		if (!k) { if (++idle > ticks) break; delay(1); continue; }
		idle = 0;
		if (k > n - got) k = n - got;
		if (cmd(CMD_READ, p + got, k)) { sayx("[serlink] read error ", (u32)(s32)io->error); break; }
		got += io->actual;
	}
	return got;
}

/* Paula's serial port, polled */
static void ps_put(const u8 *p, u32 n)
{
	u32 i, t;
	for (i = 0; i < n; i++) {
		for (t = 0; t < 500 && !(CUST(SERDATR) & 0x2000); t++) delay(1);   /* TBE */
		CUST(SERDAT) = (u16)(0x100 | p[i]);
	}
}
static u32 ps_get(u8 *p, u32 n, u32 ticks)
{
	u32 got = 0, idle = 0;
	while (got < n) {
		u16 d = CUST(SERDATR);
		if (!(d & 0x4000)) { if (++idle > ticks) break; delay(1); continue; }
		idle = 0;
		p[got++] = (u8)d;
		CUST(INTREQ) = 0x0800;                                   /* RBF cleared: the next character */
	}
	return got;
}

/* the E-clock's low long and its frequency (timer.device ReadEClock, LVO -60, as bench/eclocktest.c) */
static u32 freq;
static u32 eclock(void) { u32 ev[2]; freq = CALL(timer, -60, 0, 0, ev, 0); return ev[1]; }
static u32 us_of(u32 t) { return freq >= 1000 ? t * 1000u / (freq / 1000u) : 0; }   /* below 6 s: t * 1000 in 32 bits */

/* "serlink PAIR A|B": the two-machine test of the header (unit 0 open, SETPARAMS done) */
static void pair(int a)
{
	static const u32 size[4] = { 1, 8, 64, 512 };
	const char *me = a ? "[serlink] pair A" : "[serlink] pair B";
	u32 t[N_ECHO], tries, k, n, i, j, s, t0;
	int got_any = 0, got_ack = 0, sent_ack = 0;
	u8 c;
	/* 1: in step */
	t0 = eclock();
	for (tries = 0; !(got_ack && sent_ack) && tries < 15000; tries++) {      /* 15000 x 40 ms: 10 minutes */
		cmd(SDCMD_QUERY, 0, 0);
		for (n = io->actual; n; n--) {
			if (cmd(CMD_READ, &c, 1)) break;
			if (c == 'H' || c == 'A') got_any = 1;
			if (c == 'A') { got_ack = 1; break; }             /* what follows it is the other's "S" and on */
		}
		if (got_any && !sent_ack) { cmd(CMD_WRITE, "A", 1); sent_ack = 1; }
		else if (!sent_ack && tries % 5 == 0) cmd(CMD_WRITE, "H", 1);
		if (!(got_ack && sent_ack)) delay(2);
	}
	say(me); say(": in step with the other machine after "); sayd(us_of(eclock() - t0) / 1000); say(" ms (E-clock ");
	sayd(freq); say(" Hz)\n");
	check(got_ack && sent_ack, "in step with the other machine");
	if (!(got_ack && sent_ack)) return;
	cmd(CMD_WRITE, "S", 1);
	for (k = 0; k < 64; k++) if (rd(&c, 1, 500) != 1 || c == 'S') break;
	check(k < 64 && c == 'S', "the other machine's S after the step bytes");
	/* 2: 32768 bytes each way */
	t0 = eclock();
	if (a) {
		lcg(buf, N_DATA, 3);
		check(!cmd(CMD_WRITE, buf, N_DATA), "32768 bytes written (LCG seed 3)");
		n = rd(buf, N_DATA, 1500);
		lcg(want, N_DATA, 7);
		check(n == N_DATA && same(buf, want, N_DATA), "32768 bytes from B equal (LCG seed 7)");
		s = eclock() - t0;
		k = s / (freq / 1000u);                                   /* ms */
		say(me); say(": 32768 bytes each way in "); sayd(k); say(" ms ("); sayd(k ? 65536000u / k : 0);
		say(" bytes a second through both ways)\n");
	} else {
		n = rd(buf, N_DATA, 1500);
		lcg(want, N_DATA, 3);
		check(n == N_DATA && same(buf, want, N_DATA), "32768 bytes from A equal (LCG seed 3)");
		lcg(buf, N_DATA, 7);
		check(!cmd(CMD_WRITE, buf, N_DATA), "32768 bytes written (LCG seed 7)");
	}
	/* 3: echoes */
	for (i = 0; i < 4; i++) {
		n = size[i];
		for (k = 0; k < N_ECHO; k++) {
			if (a) {
				lcg(want, n, 100 * i + k);
				t0 = eclock();
				if (cmd(CMD_WRITE, want, n) || cmd(CMD_READ, buf, n) || io->actual != n) break;
				t[k] = us_of(eclock() - t0);
				if (!same(buf, want, n)) break;
			} else if (cmd(CMD_READ, buf, n) || io->actual != n || cmd(CMD_WRITE, buf, n)) break;
		}
		check(k == N_ECHO, a ? "echo rounds: the bytes back equal" : "echo rounds: the bytes written back");
		if (!a || k != N_ECHO) continue;
		for (j = 1; j < N_ECHO; j++) for (k = j; k && t[k - 1] > t[k]; k--) { s = t[k]; t[k] = t[k - 1]; t[k - 1] = s; }
		say(me); say(": echo "); sayd(n); say(" bytes: min "); sayd(t[0]); say(" us, median "); sayd(t[N_ECHO / 2]);
		say(" us, max "); sayd(t[N_ECHO - 1]); say(" us ("); sayd(N_ECHO); say(" rounds)\n");
	}
	delay(25);                                                   /* the last bytes out before the close */
}

static int word(const char *a, const char *w)    /* a starts with w (upper case), then a space or the end */
{
	while (*w) { if ((*a & 0xDF) != *w) return 0; a++; w++; }
	return *a == ' ' || *a == '\n' || *a == 0;
}

__attribute__((section(".text.entry"))) int _start(void)
{
	u8 echo[8], line[8];
	const char *arg;
	u32 tio[10] = { 0 };                                         /* struct timerequest (40 bytes) */
	int role = -1;
	u32 n, k;
	s8 e;
	sys = *(void **)4;
	CALL(sys, -300, 5, 0, 0, CALL(sys, -294, 0, 0, 0, 0));      /* SetTaskPri(FindTask(0), 5): as bench/sertest */
	dos = (void *)CALL(sys, -552, 36, 0, 0, "dos.library");
	if (!dos) return 20;
	arg = (const char *)CALL(dos, -534, 0, 0, 0, 0);            /* GetArgStr */
	while (arg && *arg == ' ') arg++;
	if (arg && word(arg, "SAY")) {
		const char *p = arg + 3;
		char l[80];
		u32 i = 0;
		while (*p == ' ') p++;
		while (*p && *p != '\n' && i < sizeof l - 2) l[i++] = *p++;
		l[i++] = '\n'; l[i] = 0;
		say("[serlink] "); say(l);
		CALL(sys, -414, 0, 0, 0, dos);
		return 0;
	}
	if (arg && word(arg, "PAIR")) {
		const char *p = arg + 4;
		while (*p == ' ') p++;
		role = (*p & 0xDF) == 'A' ? 1 : (*p & 0xDF) == 'B' ? 0 : -1;
		if (role < 0) { to_shell = 1; say("serlink PAIR A or serlink PAIR B\n"); CALL(sys, -414, 0, 0, 0, dos); return 20; }
		to_shell = 1;
		if (CALL(sys, -444, 2, 0, "timer.device", tio)) { say("[serlink] timer.device not opened\n"); return 20; }   /* UNIT_ECLOCK */
		timer = (void *)tio[5];                                  /* io_Device */
	}
	port = (void *)CALL(sys, -666, 0, 0, 0, 0);                  /* CreateMsgPort */
	io = (struct ioser *)CALL(sys, -198, sizeof *io, 0x10001, 0, 0);      /* AllocMem: MEMF_PUBLIC | MEMF_CLEAR */
	buf = (u8 *)CALL(sys, -198, 2 * N_DATA, 0x10001, 0, 0);
	want = buf + N_DATA;
	if (!port || !io || !buf) { say("[serlink] no memory\n"); return 20; }
	io->m.n.type = 5; io->m.port = port; io->m.len = sizeof *io;
	e = (s8)CALL(sys, -444, 0, 0, "serial.device", io);         /* OpenDevice unit 0 */
	if (e) { sayx("[serlink] OpenDevice unit 0 error ", (u32)(s32)e); sayx("[serlink] done, errors ", 1); return 20; }
	io->serflags = SERF_XDISABLED; io->rbuflen = 16384; io->baud = 57600;
	e = cmd(SDCMD_SETPARAMS, 0, 0);
	check(!e, "SETPARAMS: xON/xOFF off, 16 KB receive buffer");
	if (role >= 0) {
		pair(role);
		CALL(sys, -450, 0, 0, 0, io);                            /* CloseDevice */
		CALL(sys, -450, 0, 0, 0, tio);
		say(role ? "[serlink] pair A done, errors " : "[serlink] pair B done, errors "); sayd(errors); say("\n");
		CALL(sys, -210, 2 * N_DATA, 0, 0, buf);
		CALL(sys, -210, sizeof *io, 0, 0, io);
		CALL(sys, -672, 0, 0, port, 0);
		CALL(sys, -414, 0, 0, 0, dos);
		return errors ? 10 : 0;
	}

	/* 1, 2: the peer's data */
	check(!cmd(CMD_WRITE, "SLGO\n", 5), "SLGO written");
	n = rd(buf, N_DATA, 1500);
	sayx("[serlink] bytes received ", n);
	lcg(want, N_DATA, 7);
	check(n == N_DATA && same(buf, want, N_DATA), "32768 bytes from the peer equal (LCG seed 7)");
	/* 3: ours */
	lcg(buf, N_DATA, 3);
	check(!cmd(CMD_WRITE, buf, N_DATA), "32768 bytes written (LCG seed 3)");
	/* 4: echoes */
	for (k = 0; k < 100; k++) {                                  /* a read that waits: the round trip is the link's */
		if (cmd(CMD_READ, echo, 8) || io->actual != 8) break;
		if (cmd(CMD_WRITE, echo, 8)) break;
	}
	check(k == 100, "100 rounds of 8 bytes echoed");
	delay(25);                                                   /* the last echo out before the close */
	CALL(sys, -450, 0, 0, 0, io);                                /* CloseDevice: the link's counters on the console */

	/* 5: Paula's serial port on the link */
	CUST(SERPER) = 372;
	ps_put((const u8 *)"PAULA\n", 6);
	n = ps_get(buf, 32, 500);
	lcg(want, 32, 9);
	check(n == 32 && same(buf, want, 32), "Paula's serial port: 32 bytes from the peer equal (LCG seed 9)");
	ps_put(buf, n);
	ps_put((const u8 *)"SLEND\n", 6);
	n = ps_get(line, 5, 500);
	check(n == 5 && same(line, (const u8 *)"SLOK\n", 5), "the peer's verdict SLOK");
	sayx("[serlink] done, errors ", errors);
	CALL(sys, -210, 2 * N_DATA, 0, 0, buf);                      /* FreeMem */
	CALL(sys, -210, sizeof *io, 0, 0, io);
	CALL(sys, -672, 0, 0, port, 0);                              /* DeleteMsgPort */
	CALL(sys, -414, 0, 0, 0, dos);
	return 0;
}
