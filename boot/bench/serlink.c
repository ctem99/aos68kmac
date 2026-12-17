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

static void say(const char *s) { if (RTGINFO[8]) ((void (*)(const char *))RTGINFO[8])(s); }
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

__attribute__((section(".text.entry"))) int _start(void)
{
	u8 echo[8], line[8];
	u32 n, k;
	s8 e;
	sys = *(void **)4;
	CALL(sys, -300, 5, 0, 0, CALL(sys, -294, 0, 0, 0, 0));      /* SetTaskPri(FindTask(0), 5): as bench/sertest */
	dos = (void *)CALL(sys, -552, 36, 0, 0, "dos.library");
	if (!dos) return 20;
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
