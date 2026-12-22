/* cdtest: cd.device check (cd32/cdd.c) on the disc in the first CD-ROM drive. Prints to the
 * cartridge's serial console (RTGINFO[8] puts_, cart/vecs.c): CD_INFO status, the
 * TOC (CD_TOCLSN), CD_READ of the primary volume descriptor (sector 16, "CD001") and of 100 bytes at an
 * odd offset against it, CD_READXL over three nodes with an IntCode counter, and CD_PLAYTRACK of
 * track 2 (track 1 on a one-track disc) with CD_QCODELSN after 2 s, CD_PAUSE on and off, AbortIO. Commands and
 * structures: devices/cd.h. Built by "make cd32" (bench/), position independent, one hunk.
 * cdtest CHANGE <n>: the disc's volume name, its lead-out and whether 100 bytes at an odd offset are the
 * disc's; then n times (one digit) CD_EJECT with the door open, a wait of up to 10 s for the interrupt of
 * CD_ADDCHANGEINT with a disc in the drive, and the same of the new disc; CD_REMCHANGEINT with the request that was
 * added, as cd.doc has it. cdtest PLAY: tracks 2 and 3 beside a tone of Paula's, for the test cdda of
 * tests/run.py; cdtest END: track 2 to its end. cdtest DRIVE: the drive's own eject and load (macscsi.device TD_EJECT), without cd.device. */
__asm__("\t.section .text.entry,\"ax\"\n"
	"\t.globl\t_start\n"
	"_start:\tmove.l\t%a0, -(%sp)\n"
	"\tbsr.l\tmain_c\n"
	"\taddq.l\t#4, %sp\n"
	"\trts\n"
	"\t.text\n");
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;

#define RTGINFO ((volatile u32 *)0x00F7F100)
/* a line goes to the console in one piece, so that no other output falls into it */
static char line[200];
static int at;
static void say(const char *s)
{
	for (; *s; s++) {
		if (at < (int)sizeof line - 2) line[at++] = *s;
		if (*s != '\n') continue;
		line[at - 1] = '\n'; line[at] = 0; at = 0;
		if (RTGINFO[8]) ((void (*)(const char *))RTGINFO[8])(line);
	}
}
static __attribute__((noinline)) void hx(u32 v, int n)
{
	char t[9];
	int i;
	for (i = 0; i < n; i++) t[i] = "0123456789abcdef"[v >> 4 * (n - 1 - i) & 15];
	t[n] = 0;
	say(t);
}

/* never inlined: a caller with a frame pointer keeps it in a6, which is the library's base here */
static __attribute__((noinline)) u32 ex(int lvo, u32 d0, u32 d1, u32 a0, u32 a1)
{
	register u32 r0 __asm__("d0") = d0;
	register u32 r1 __asm__("d1") = d1;
	register u32 ra0 __asm__("a0") = a0;
	register u32 ra1 __asm__("a1") = a1;
	register u32 a6 __asm__("a6") = *(u32 *)4;
	register int off __asm__("d2") = lvo;
	__asm__ volatile("jsr 0(%%a6,%%d2.l)" : "+d"(r0), "+d"(r1), "+a"(ra0), "+a"(ra1) : "a"(a6), "d"(off) : "memory", "cc");
	return r0;
}
#define L(p, o) (*(volatile u32 *)((u32)(p) + (o)))
#define W(p, o) (*(volatile u16 *)((u32)(p) + (o)))
#define B(p, o) (*(volatile u8 *)((u32)(p) + (o)))

static volatile u32 xl_calls;
static void xl_int(void) { xl_calls++; }

static int run(u32 io, int cmd, u32 data, u32 len, u32 off)
{
	W(io, 28) = (u16)cmd; L(io, 40) = data; L(io, 36) = len; L(io, 44) = off;
	ex(-456, 0, 0, 0, io);                       /* DoIO */
	return (signed char)B(io, 31);
}
static __attribute__((noinline)) void delay_ticks(u32 dos, u32 t)
{
	register u32 d1 __asm__("d1") = t;
	register u32 a6 __asm__("a6") = dos;
	__asm__ volatile("jsr -198(%%a6)" : "+d"(d1) : "a"(a6) : "d0", "a0", "a1", "memory", "cc");
}

static volatile u32 chg_calls;
static void chg_int(void) { chg_calls++; }

static void disc(u32 io)
{
	static u8 buf[2048], odd[100], toc[6];
	int e = run(io, 2, (u32)odd, 100, 16 * 2048 + 1), i;      /* first: from cd.device's read-ahead, were it the old disc's */
	int e2 = run(io, 2, (u32)buf, 2048, 16 * 2048), e3 = run(io, 35, (u32)toc, 1, 0);
	for (i = 0; i < 100 && odd[i] == buf[i + 1]; i++) ;
	buf[72] = 0;
	say("[cdtest] disc err "); hx(e, 2); hx(e2, 2); hx(e3, 2); say(" leadout "); hx(L(toc, 2), 8);
	say(i == 100 ? " same" : " differs"); say(" volume "); say((char *)buf + 40); say("\n");
}
static int change(u32 port, u32 io, u32 dos, int n)
{
	static u32 is[6];
	u32 ci = ex(-654, 48, 0, port, 0), i, had, num;
	int e, left;
	for (i = 20; i < 28; i++) B(ci, i) = B(io, i);
	B(is, 8) = 2; L(is, 18) = (u32)chg_int;                    /* struct Interrupt: NT_INTERRUPT, is_Code */
	W(ci, 28) = 20; L(ci, 36) = 22; L(ci, 40) = (u32)is;
	ex(-462, 0, 0, 0, ci);                                     /* SendIO CD_ADDCHANGEINT */
	disc(io);
	for (; n > 0; n--) {
		had = chg_calls;
		run(io, 13, 0, 0, 0); num = L(io, 32);                 /* CD_CHANGENUM */
		e = run(io, 23, 0, 1, 0);                              /* CD_EJECT, door open */
		say("[cdtest] CD_EJECT err "); hx(e, 2); say(" was "); hx(L(io, 32), 2);
		for (left = 100; left; left--) {
			delay_ticks(dos, 5);
			if (chg_calls != had && !run(io, 14, 0, 0, 0) && !L(io, 32)) break;       /* CD_CHANGESTATE: a disc */
		}
		run(io, 13, 0, 0, 0);
		say(left ? " interrupt" : " no interrupt"); say(L(io, 32) != num ? " changed\n" : " unchanged\n");
		disc(io);
	}
	W(ci, 28) = 21;                                            /* CD_REMCHANGEINT with the request added */
	ex(-456, 0, 0, 0, ci);
	say("[cdtest] CD_REMCHANGEINT err "); hx(B(ci, 31), 2);
	had = chg_calls;
	run(io, 23, 0, 1, 0);
	delay_ticks(dos, 300);
	say(chg_calls == had ? " removed\n" : " still called\n");
	disc(io);
	return 0;
}

/* the play's place: CD_QCODELSN's address on the disc and in the track, the track, CD_INFO's status */
static void place(u32 io, const char *s)
{
	static u8 q[12], info[34];
	int e = run(io, 43, (u32)q, 12, 0);
	run(io, 32, (u32)info, 34, 0);
	say("[cdtest] "); say(s); say(" err "); hx(e, 2); say(" at "); hx(L(q, 8), 8); say(" rel "); hx(L(q, 4), 8);
	say(" track "); hx(q[1], 2); say(" status "); hx(W(info, 24), 4); say("\n");
}
static void ended(u32 io2)
{
	ex(-474, 0, 0, 0, io2);                      /* WaitIO */
	say("[cdtest] play ended err "); hx(B(io2, 31), 2); say("\n");
}
static void play_send(u32 io2, int cmd, u32 off, u32 len)
{
	W(io2, 28) = (u16)cmd; L(io2, 44) = off; L(io2, 36) = len;
	ex(-462, 0, 0, 0, io2);                      /* SendIO */
}
/* track 2 (9 s): 1.5 s, half a second of a 554.2 Hz sine on Paula's channel 0 (left, as loud as one voice gets), a
 * pause of 1 s, half the level, the full one again within 1 s, the end; then track 3 from its 75th sector, aborted */
static int music(u32 io, u32 io2, u32 dos)
{
	static const signed char sine[32] = { 0, 25, 49, 71, 90, 106, 117, 125, 127, 125, 117, 106, 90, 71, 49, 25, 0, -25, -49, -71, -90, -106, -117, -125, -127, -125, -117, -106, -90, -71, -49, -25 };
	u32 chip = ex(-198, 32, 2, 0, 0), i;         /* AllocMem, MEMF_CHIP */
	static u8 toc[12];
	if (!chip) return 20;
	for (i = 0; i < 32; i++) B(chip, i) = (u8)sine[i];
	run(io, 35, (u32)toc, 1, 3);
	play_send(io2, 37, 2, 1);                    /* CD_PLAYTRACK */
	delay_ticks(dos, 75);
	L(0xDFF000, 0xA0) = chip; W(0xDFF000, 0xA4) = 16; W(0xDFF000, 0xA6) = 200; W(0xDFF000, 0xA8) = 64;
	W(0xDFF000, 0x96) = 0x8201;
	place(io, "tone");
	delay_ticks(dos, 25);
	W(0xDFF000, 0x96) = 0x0001; W(0xDFF000, 0xA8) = 0;
	delay_ticks(dos, 25);
	run(io, 40, 0, 1, 0);                        /* CD_PAUSE */
	place(io, "paused");
	delay_ticks(dos, 50);
	place(io, "still paused");
	run(io, 40, 0, 0, 0);
	delay_ticks(dos, 25);
	i = (u32)run(io, 44, 0, 0, 0x3FFF);          /* CD_ATTENUATE */
	delay_ticks(dos, 50);
	run(io, 44, 0, 75, 0x7FFF);
	say("[cdtest] CD_ATTENUATE err "); hx(i, 2); say("\n");
	delay_ticks(dos, 100);
	run(io, 44, 0, 0, 0xFFFFFFFF);
	say("[cdtest] CD_ATTENUATE at "); hx(L(io, 32), 4); say("\n");
	place(io, "louder");
	ended(io2);
	place(io, "after the end");
	play_send(io2, 39, L(toc, 2) + 75, 100000);  /* CD_PLAYLSN */
	delay_ticks(dos, 50);
	place(io, "track 3");
	ex(-480, 0, 0, 0, io2);                      /* AbortIO */
	ended(io2);
	ex(-210, 32, 0, 0, chip);                    /* FreeMem */
	return 0;
}

__attribute__((used)) int main_c(const char *arg)
{
	static u8 buf[4096], odd[100], info[34], toc[6 * 101], q[12];
	static u32 nodes[3][7], list[3], tags[4];
	u32 port = ex(-666, 0, 0, 0, 0), io = port ? ex(-654, 48, 0, port, 0) : 0;
	u32 io2 = port ? ex(-654, 48, 0, port, 0) : 0, dos = ex(-552, 36, 0, 0, (u32)"dos.library"), i;
	int e, ntr;
	say("[cdtest] start\n");
	if (arg && arg[0] == 'D' && arg[1] == 'R') {
		int e2;
		if (!io || ex(-444, 7, 0, (u32)"macscsi.device", io)) { say("[cdtest] Not opened: macscsi.device\n"); return 20; }
		e = run(io, 23, 0, 1, 0); e2 = run(io, 23, 0, 0, 0);    /* TD_EJECT: eject, load */
		say("[cdtest] TD_EJECT err "); hx(e, 2); hx(e2, 2); say("\n");
		ex(-450, 0, 0, 0, io);
		return 0;
	}
	if (!io || !io2 || ex(-444, 0, 0, (u32)"cd.device", io)) { say("[cdtest] Not opened: cd.device\n"); return 20; }
	for (i = 20; i < 48; i++) B(io2, i) = B(io, i);
	if (arg && arg[0] == 'C' && arg[1] == 'H') {
		for (i = 0; arg[i] >= ' ' && !(arg[i] >= '0' && arg[i] <= '9'); i++) ;
		change(port, io, dos, arg[i] >= '0' ? arg[i] - '0' : 1);
		ex(-450, 0, 0, 0, io);
		say("[cdtest] end\n");
		return 0;
	}
	if (arg && (arg[0] == 'P' || arg[0] == 'E') && (arg[1] == 'L' || arg[1] == 'N')) {
		if (arg[0] == 'P') music(io, io2, dos);
		else { play_send(io2, 37, 2, 1); say("[cdtest] playing\n"); ended(io2); }
		ex(-450, 0, 0, 0, io);
		say("[cdtest] end\n");
		return 0;
	}
	e = run(io, 32, (u32)info, 34, 0);
	say("[cdtest] CD_INFO err "); hx(e, 2); say(" status "); hx(W(info, 24), 4); say(" xlspeed "); hx(W(info, 4), 4); say("\n");
	e = run(io, 35, (u32)toc, 101, 0);
	ntr = toc[1];
	say("[cdtest] CD_TOCLSN err "); hx(e, 2); say(" entries "); hx(L(io, 32), 2); say(" first "); hx(toc[0], 2);
	say(" last "); hx(toc[1], 2); say(" leadout "); hx(L(toc, 2), 8); say("\n");
	for (i = 1; i <= (u32)ntr && i < 100; i++) {
		say("[cdtest]   track "); hx(toc[6 * i + 1], 2); say(" ctladr "); hx(toc[6 * i], 2);
		say(" lsn "); hx(L(toc, 6 * i + 2), 8); say("\n");
	}
	e = run(io, 2, (u32)buf, 2048, 16 * 2048);
	say("[cdtest] CD_READ pvd err "); hx(e, 2); say(" id ");
	say(buf[1] == 'C' && buf[2] == 'D' && buf[3] == '0' && buf[4] == '0' && buf[5] == '1' ? "CD001" : "wrong");
	buf[72] = 0; say(" volume "); say((char *)buf + 40); say("\n");
	e = run(io, 2, (u32)odd, 100, 16 * 2048 + 1);
	for (i = 0; i < 100 && odd[i] == buf[i + 1]; i++) ;
	say("[cdtest] CD_READ odd offset err "); hx(e, 2); say(i == 100 ? " same\n" : " differs\n");
	tags[0] = 3; tags[1] = 150; tags[2] = 0; tags[3] = 0;              /* TAGCD_READXLSPEED 150 */
	e = run(io, 33, (u32)tags, 0, 0);
	say("[cdtest] CD_CONFIG err "); hx(e, 2); say("\n");
	/* list: lh_Head, lh_Tail (0), lh_TailPred; nodes: succ, pred, Buffer, Length, Actual, IntData, IntCode */
	for (i = 0; i < 3; i++) {
		nodes[i][0] = i < 2 ? (u32)nodes[i + 1] : (u32)&list[1];
		nodes[i][2] = (u32)buf + 1000 * i; nodes[i][3] = 1000; nodes[i][4] = 0; nodes[i][5] = 0; nodes[i][6] = (u32)xl_int;
	}
	list[0] = (u32)nodes[0]; list[1] = 0; list[2] = (u32)nodes[2];
	e = run(io, 36, (u32)list, 0, 16 * 2048);
	say("[cdtest] CD_READXL err "); hx(e, 2); say(" actual "); hx(L(io, 32), 8); say(" intcode calls "); hx(xl_calls, 2);
	say(buf[1] == 'C' && buf[5] == '1' ? " data ok\n" : " data wrong\n");
	if (ntr >= 1) {                              /* track 2, or the data track 1: a timed play */
		W(io2, 28) = 37; L(io2, 44) = ntr >= 2 ? 2 : 1; L(io2, 36) = 1;
		ex(-462, 0, 0, 0, io2);                  /* SendIO CD_PLAYTRACK */
		say("[cdtest] CD_PLAYTRACK sent\n");
		delay_ticks(dos, 100);
		e = run(io, 43, (u32)q, 12, 0);
		say("[cdtest] CD_QCODELSN err "); hx(e, 2); say(" track "); hx(q[1], 2); say(" rel "); hx(L(q, 4), 8); say(" abs "); hx(L(q, 8), 8); say("\n");
		e = run(io, 40, 0, 1, 0);
		say("[cdtest] CD_PAUSE on err "); hx(e, 2); say("\n");
		delay_ticks(dos, 50);
		e = run(io, 40, 0, 0, 0);
		say("[cdtest] CD_PAUSE off err "); hx(e, 2); say(" was "); hx(L(io, 32), 2); say("\n");
		e = run(io, 32, (u32)info, 34, 0);
		say("[cdtest] CD_INFO status "); hx(W(info, 24), 4); say("\n");
		say("[cdtest] CheckIO "); hx(ex(-468, 0, 0, 0, io2), 8); say("\n");
		ex(-480, 0, 0, 0, io2);                  /* AbortIO */
		ex(-474, 0, 0, 0, io2);                  /* WaitIO */
		say("[cdtest] CD_PLAYTRACK after AbortIO err "); hx(B(io2, 31), 2); say("\n");
	}
	ex(-450, 0, 0, 0, io);                       /* CloseDevice */
	say("[cdtest] end\n");
	return 0;
}
