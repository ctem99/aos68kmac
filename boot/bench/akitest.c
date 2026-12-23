/* akitest: Akiko (chip set CD32, cd32/akiko.c) as a program uses it, first in user mode under AmigaOS, then with
 * AmigaOS off (supervisor mode, INTENA clear, IPL 7, an own vector table). Each part: the identification
 * by byte, word and long, INTENA's bits, 64 chunky to planar conversions of random pixels by MOVE and by instructions the
 * module does not carry out itself (an index register, ADD) against a conversion bit by bit, 16 bytes of the NVRAM
 * written and read back over the I2C lines; from the CD, over the command and reply rings and the sector transfer: the
 * drive's name, the table of contents, 40 sectors from 16 on (counter, header, checksum of the data printed for
 * tests/run.py to compare with the image), and with AmigaOS off and IPL 0 the interrupt (INT2) of the next sectors.
 * With NV on the command line it only prints the NVRAM's 16 + 16 bytes; with ID only the identification.
 * With SAVE, with AmigaOS off and a vector of its own in page 0 (cart/vbr.c vbr_virtual): a conversion written and not read, INTENA, the rings' bases, then it waits at IPL 0 for the
 * left mouse button and reads them back (a save state is taken and loaded meanwhile).
 * With PLAY, with AmigaOS off and a vector of its own in page 0, IPL 0: track 2 played from its start for 8 s, a tone
 * on Paula's channel 0 (left) after 1.5 s, a pause of 1 s, then the position twice a second until the controller tells the end.
 * Result on the debug console (RTGINFO[8]). Built by "make akitest", position independent, one hunk. */
typedef unsigned int u32;
typedef unsigned short u16;
typedef unsigned char u8;
typedef volatile u32 v32;
#include "../cart/diag.h"
#define RTGINFO ((volatile u32 *)0x00F7F100)
#define A32(o) (*(volatile u32 *)(0xB80000 + (o)))
#define A16(o) (*(volatile u16 *)(0xB80000 + (o)))
#define A8(o)  (*(volatile u8 *)(0xB80000 + (o)))
#define CUST(o) (*(volatile u16 *)(0xDFF000 + (o)))
#define BUF_BYTES (0x10000 + 0x1000 + 0x1000)

struct wk {
	u32 data, misc;                 /* the sector slots (64 KB), the rings (1 KB) */
	u8  tx, rx, seq, os;            /* ring positions, the command's sequence number; os: AmigaOS is on */
	u8  pk[32];                     /* the last reply */
	u32 seed, bad, ints, mode;
	u32 told;                       /* the last packet 4 the controller sent itself: its state, 0 none */
	u32 given;                      /* 0x100 + the reply ring's end a wait without a byte left given, 0 none */
	volatile u32 *vec;              /* an own vector table, never freed: the cartridge keeps it (vbr.c vbr_adopt) */
	char line[160];
};

/* a whole line at IPL 7 (vbrtest.c say7), from user mode through exec Supervisor() (LVO -30) */
void say(const char *s) { if (RTGINFO[8]) ((void (*)(const char *))RTGINFO[8])(s); }
void super(void (*f)(void *), void *arg);
__asm__(
"	.globl	super\n"
"super:\n"
"	movem.l	%d2-%d7/%a2-%a6, -(%sp)\n"
"	move.l	48(%sp), %d2\n"
"	move.l	52(%sp), %d3\n"
"	move.l	4.w, %a6\n"
"	lea	1f(%pc), %a5\n"
"	jsr	-30(%a6)\n"
"	movem.l	(%sp)+, %d2-%d7/%a2-%a6\n"
"	rts\n"
"1:	move.l	%d3, -(%sp)\n"
"	move.l	%d2, %a0\n"
"	jsr	(%a0)\n"
"	addq.l	#4, %sp\n"
"	rte\n");
static void say7(void *s)
{
	u16 sr;
	__asm__ volatile("move.w %%sr, %0\n\tori.w #0x0700, %%sr" : "=d"(sr) :: "memory", "cc");
	say((const char *)s);
	__asm__ volatile("move.w %0, %%sr" :: "d"(sr) : "memory", "cc");
}
/* "[akitest] <os|off> <s> <n values>": ok or BAD after it with ok 0 or 1, -1 nothing */
static void out(struct wk *w, const char *s, int ok, u32 n, const u32 *v)
{
	char *p = w->line;
	const char *q;
	u32 i, k;
	for (q = "[akitest] "; *q; ) *p++ = *q++;
	for (q = w->os ? "os " : "off "; *q; ) *p++ = *q++;
	while (*s) *p++ = *s++;
	for (i = 0; i < n; i++) { *p++ = ' '; for (k = 0; k < 8; k++) *p++ = "0123456789abcdef"[v[i] >> (28 - 4 * k) & 15]; }
	if (ok >= 0) for (q = ok ? " ok" : " BAD"; *q; ) *p++ = *q++;
	if (!ok) w->bad++;
	*p++ = '\n'; *p = 0;
	if (w->os) super(say7, w->line); else say7(w->line);
}
static u32 rnd(struct wk *w) { u32 x = w->seed; x ^= x << 13; x ^= x >> 17; x ^= x << 5; return w->seed = x; }
/* PAL frames by the beam counter: 1/50 s */
static void frames(u32 n)               /* by the line's fall to 0, seen whatever a tick takes; one certain line can be missed */
{
	u32 at = *(volatile u32 *)0xDFF004 >> 8 & 0x1FF, last = at, l;
	for (; n; last = l) if ((l = *(volatile u32 *)0xDFF004 >> 8 & 0x1FF) < last) n--;
	for (; l < at && l >= last; last = l) l = *(volatile u32 *)0xDFF004 >> 8 & 0x1FF;
}

/* CIA-B timer A one-shot, 716 counts of the E-clock (about 1 ms), awaited n times by its START bit; the scan lines gone
 * by, 0 none within 2^20 reads. At IPL 7 no tick of the cartridge counts it */
static u32 ciawait(u32 n)
{
	volatile u8 *cra = (volatile u8 *)0xBFDE00;
	u32 k, l0 = CUST(0x006) >> 8 | (CUST(0x004) & 1) << 8;
	while (n--) {
		*cra = 8; *(volatile u8 *)0xBFD400 = 0xCC; *(volatile u8 *)0xBFD500 = 2;
		for (k = 0; *cra & 1; ) if (++k >> 20) return 0;
	}
	return ((CUST(0x006) >> 8 | (CUST(0x004) & 1) << 8) + 312 - l0) % 312 + 1;
}
/* ---------------- identification, INTENA, chunky to planar ---------------- */
static void t_regs(struct wk *w)
{
	u32 v[4];
	v[0] = A32(0); v[1] = (u32)A16(0) << 16 | A16(2); v[2] = (u32)A8(1) << 16 | A8(3);
	out(w, "id", v[0] == 0xC0CACAFE && v[1] == 0xC0CACAFE && v[2] == 0x00CA00FE, 3, v);
	A32(8) = 0x02345678; v[0] = A32(8); v[1] = A32(0x0C);
	A8(8) = 0; v[2] = A32(8);
	out(w, "intena", v[0] == 0x02000000 && v[1] == 0x02000000 && v[2] == 0, 3, v);
}
static void t_c2p(struct wk *w)
{
	u32 in[8], ref[8], got[8], k, i, p, bad = 0, v[3];
	v32 *a = &A32(0x38);
	for (k = 0; k < 64; k++) {
		for (i = 0; i < 8; i++) { in[i] = rnd(w); ref[i] = 0; }
		for (i = 0; i < 32; i++)
			for (p = 0; p < 8; p++) ref[p] |= (in[i >> 2] >> (24 - 8 * (i & 3)) >> p & 1) << (31 - i);
		if (k & 1) {            /* not a MOVE the module carries out: indexed; ADD reads */
			for (i = 0; i < 8; i++) __asm__ volatile("move.l %0, (%1,%2.l)" :: "d"(in[i]), "a"(a), "d"(0) : "cc", "memory");
			for (i = 0; i < 8; i++) { u32 x = 5; __asm__ volatile("add.l (%1), %0" : "+d"(x) : "a"(a) : "cc", "memory"); got[i] = x - 5; }
		} else {
			u32 *s = in, *d = got;
			__asm__ volatile(
				"move.l (%0)+,(%2)\n\tmove.l (%0)+,(%2)\n\tmove.l (%0)+,(%2)\n\tmove.l (%0)+,(%2)\n\t"
				"move.l (%0)+,(%2)\n\tmove.l (%0)+,(%2)\n\tmove.l (%0)+,(%2)\n\tmove.l (%0)+,(%2)\n\t"
				"move.l (%2),(%1)+\n\tmove.l (%2),(%1)+\n\tmove.l (%2),(%1)+\n\tmove.l (%2),(%1)+\n\t"
				"move.l (%2),(%1)+\n\tmove.l (%2),(%1)+\n\tmove.l (%2),(%1)+\n\tmove.l (%2),(%1)+"
				: "+a"(s), "+a"(d) : "a"(a) : "cc", "memory");
		}
		for (i = 0; i < 8; i++) if (got[i] != ref[i]) { if (!bad++) { v[0] = k << 8 | i; v[1] = ref[i]; v[2] = got[i]; } }
	}
	out(w, "c2p", !bad, bad ? 3 : 0, v);
}

/* ---------------- the NVRAM: a 24C08 on SCL (bit 7) and SDA (bit 6) of $B80030, directions at $B80032 ---------------- */
static void bus(u32 scl, u32 sda) { A8(0x30) = (u8)(scl << 7 | sda << 6); }
static u32 xbit(u32 b)          /* a bit out (1: also the line let go), the line while SCL is high */
{
	u32 r;
	A8(0x32) = b ? 0x80 : 0xC0;
	bus(0, b); bus(1, b);
	r = A8(0x30) >> 6 & 1;
	bus(0, b);
	return r;
}
static u32 xbyte(u32 b) { u32 i, r = 0; for (i = 0; i < 8; i++) r = r << 1 | xbit(b >> (7 - i) & 1); return r; }
static void start(void) { A8(0x32) = 0xC0; bus(0, 1); bus(1, 1); bus(1, 0); bus(0, 0); }
static void halt(void) { A8(0x32) = 0xC0; bus(0, 0); bus(1, 0); bus(1, 1); }
static u32 nv_put(u32 at, const u8 *d, u32 n)
{
	u32 i, nak = 0;
	start(); xbyte(0xA0 | (at >> 7 & 6)); nak |= xbit(1); xbyte(at & 255); nak |= xbit(1);
	for (i = 0; i < n; i++) { xbyte(d[i]); nak |= xbit(1); }
	halt();
	return nak;
}
static u32 nv_get(u32 at, u8 *d, u32 n)
{
	u32 i, nak = 0;
	start(); xbyte(0xA0 | (at >> 7 & 6)); nak |= xbit(1); xbyte(at & 255); nak |= xbit(1);
	start(); xbyte(0xA1 | (at >> 7 & 6)); nak |= xbit(1);
	for (i = 0; i < n; i++) { d[i] = (u8)xbyte(0xFF); xbit(i == n - 1); }
	halt();
	return nak;
}
static void t_nv(struct wk *w)
{
	u32 at = w->os ? 0x120 : 0x3F0, i, nak, old[4], x[4], y[4], same = 1;
	nak = nv_get(at, (u8 *)old, 16);
	for (i = 0; i < 4; i++) x[i] = rnd(w);
	nak |= nv_put(at, (const u8 *)x, 16) << 1;
	nak |= nv_get(at, (u8 *)y, 16) << 2;
	for (i = 0; i < 4; i++) if (x[i] != y[i]) same = 0;
	out(w, "nvram", same && !nak, 4, y);
	if (nak) out(w, "nvram no acknowledge", 0, 1, &nak);
}

/* ---------------- the CD controller ---------------- */
static int wait_req(u32 bits, u32 n)            /* until one of INTREQ's bits is set, at most n frames; 0 not */
{
	u32 last = CUST(0x006) >> 8, l;
	while (!(A32(4) & bits)) {
		l = CUST(0x006) >> 8;
		if (l < last && !n--) return 0;
		last = l;
	}
	return 1;
}
/* n bytes of the reply ring into pk + at. After a wait that found none the ring's end is given already: a byte that came since
 * has raised its request, which giving the end again takes back, so then the controller's index is waited for */
static int take(struct wk *w, u32 at, u32 n, u32 fr)
{
	u8 e = (u8)(w->rx + n);
	u32 last, l;
	if (w->given == 0x100 + e) {
		for (last = CUST(0x006) >> 8; A8(0x1A) != e; last = l) {
			l = CUST(0x006) >> 8;
			if (l < last && !fr--) return 0;
		}
	} else {
		A8(0x1F) = e;
		w->given = 0x100 + e;
		if (!wait_req(0x10000000, fr)) return 0;
	}
	w->given = 0;
	while (n--) w->pk[at++] = *(volatile u8 *)(w->misc + w->rx++);
	return 1;
}
/* the next packet within fr frames: its length with the checksum, 0 none, -1 wrong */
static int packet(struct wk *w, u32 fr)
{
	static const u8 len[16] = { 1, 2, 2, 2, 2, 2, 15, 20, 0, 0, 2 };
	u32 n, i, sum = 0;
	if (!take(w, 0, 1, fr)) return 0;
	n = len[w->pk[0] & 15];
	if (!n || !take(w, 1, n, fr)) return -1;
	for (i = 0; i <= n; i++) sum += w->pk[i];
	return (sum & 255) == 255 ? (int)n + 1 : -1;
}
static void send(struct wk *w, const u8 *c, u32 n)
{
	u32 i, sum = 0;
	w->seq = (u8)(w->seq == 15 ? 1 : w->seq + 1);
	for (i = 0; i <= n; i++) {
		u8 b = (u8)(i == n ? 255 - sum : i ? c[i] : c[0] | w->seq << 4);
		sum += b;
		*(volatile u8 *)(w->misc + 0x200 + ((w->tx + i) & 255)) = b;
	}
	w->tx = (u8)(w->tx + n + 1);
	A8(0x1D) = w->tx;
}
/* a command and its own reply; packets the controller sends itself (0x0A) are passed over */
static int ask(struct wk *w, const u8 *c, u32 n)
{
	int k, i;
	send(w, c, n);
	for (i = 0; i < 8; i++) {
		k = packet(w, 200);
		if (k <= 0) return k;
		if (w->pk[0] == (c[0] | w->seq << 4)) return k;
		if (w->pk[0] == 4) w->told = w->pk[1];
	}
	return -1;
}
static u8 bcd(u32 v) { return (u8)(v / 10 << 4 | v % 10); }
static void msf(u8 *d, u32 l) { l += 150; d[0] = bcd(l / 4500); d[1] = bcd(l / 75 % 60); d[2] = bcd(l % 75); }
static u32 long_at(const u8 *p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }
/* an own handler of INT2 (level 2), with AmigaOS off: Akiko's interrupts counted, its INTENA cleared, INTREQ's PORTS too */
extern u32 int_wk;
void int2(void);
__asm__(
"	.globl	int2, int_wk\n"
"int2:	movem.l	%d0/%a0, -(%sp)\n"
"	move.l	int_wk(%pc), %a0\n"
"	move.l	0xB80004, %d0\n"
"	and.l	0xB80008, %d0\n"
"	beq.s	1f\n"
"	addq.l	#1, (%a0)\n"
"	clr.l	0xB80008\n"
"1:	move.w	#0x0008, 0xDFF09C\n"
"	movem.l	(%sp)+, %d0/%a0\n"
"	rte\n"
"	.balign	4\n"
"int_wk: .long	0x5A\n");
static void t_cd(struct wk *w)
{
	static const u8 info[1] = { 7 }, toc[12] = { 4, 0, 0, 0, 0, 0, 0, 0, 0x03, 0, 0, 0 }, pause[1] = { 2 }, cont[1] = { 3 };
	u8 rd[12];
	u32 v[4], i, k, n, seen = 0, sum = 0, bad = 0, first = 0xFFFFFFFF;
	int r;
	A32(8) = 0;
	A32(0x24) = 0x68000000;                 /* CONFIG: both rings by DMA, slots */
	A32(0x10) = w->data; A32(0x14) = w->misc;
	w->tx = A8(0x19); w->rx = A8(0x1A);
	while ((r = packet(w, 10)) != 0 && r > 0) ;     /* what the controller sent before */
	A8(0x1F) = w->rx; w->given = 0;
	r = ask(w, info, 1);
	v[0] = (u32)r; v[1] = long_at(w->pk + 2); v[2] = long_at(w->pk + 6);
	out(w, "info", r == 21 && v[1] == 0x4348494E, 3, v);            /* "CHIN" */
	/* the table of contents: a packet 6 each 1/75 s from the lead-in, points A0 (first track), A1 (last), A2 (its end) */
	r = ask(w, toc, 12);
	for (i = 0; i < 400 && seen != 15; i++) {
		r = packet(w, 100);
		if (r <= 0) break;
		if ((w->pk[0] & 15) != 6) continue;
		k = w->pk[5];
		if (k == 0xA0) { seen |= 1; v[0] = w->pk[10]; }
		if (k == 0xA1) { seen |= 2; v[1] = w->pk[10]; }
		if (k == 0xA2) { seen |= 4; v[2] = (u32)w->pk[10] << 16 | (u32)w->pk[11] << 8 | w->pk[12]; }
		if (k == 1) { seen |= 8; v[3] = (u32)w->pk[3] << 24 | (u32)w->pk[10] << 16 | (u32)w->pk[11] << 8 | w->pk[12]; }
	}
	out(w, "toc", seen == 15, 4, v);
	(void)ask(w, pause, 1); (void)ask(w, cont, 1);
	/* sectors 16-55 at double speed, all slots given again as they come */
	for (i = 0; i < 12; i++) rd[i] = 0;
	rd[0] = 4; msf(rd + 1, 16); msf(rd + 4, 4000); rd[7] = 0x80; rd[8] = 0x40;
	r = ask(w, rd, 12);
	A32(0x24) = 0x6C000000;                 /* and the transfer */
	A16(0x20) = 0xFFFF;
	for (n = 0; n < 40; ) {                         /* by their counters: a slot given back may be filled before a lower one */
		if (!wait_req(0x04000000, 200)) break;
		k = A16(0x20) ^ 0xFFFF;                 /* the slots filled */
		for (i = 0; i < 16 && n < 40; i++) {
			const u32 *q = (const u32 *)(w->data + i * 4096);
			u8 h[4];
			u32 j;
			if (!(k >> i & 1) || (q[0] & 31) != (n & 31)) continue;
			msf(h, 16 + n); h[3] = 1;
			if (first == 0xFFFFFFFF) first = q[3];
			if (q[3] != long_at(h)) bad++;
			for (j = 0; j < 512; j++) sum = (sum << 1 | sum >> 31) + q[4 + j];
			n++;
			A16(0x20) = (u16)(1 << i);
			k &= ~(1u << i);
			i = ~0u;                        /* the next one: from slot 0 again */
		}
		if (k && n < 40) { bad += 0x100; break; }
	}
	v[0] = n; v[1] = bad; v[2] = first; v[3] = sum;
	out(w, "sectors", n == 40 && !bad, 4, v);
	if (!w->os) {           /* the interrupt: level 2, IPL 0 */
		u32 old;
		volatile u32 *vec = w->vec;
		CUST(0x09C) = 0x0008; CUST(0x09A) = 0xC008;
		*(&int_wk) = (u32)&w->ints;
		u32 i;
		volatile u32 *v0;
		__asm__ volatile("movec %%vbr, %0" : "=a"(v0));
		for (i = 0; i < 256; i++) vec[i] = v0[i];
		__asm__ volatile("movec %0, %%vbr\n\tmove.w #0x2000, %%sr" :: "a"(vec) : "memory");
		frames(2);                                      /* the cartridge fills in the system's handlers */
		__asm__ volatile("ori.w #0x0700, %%sr" ::: "memory");
		old = vec[26]; vec[26] = (u32)int2;
		A16(0x20) = 0xFFFF;
		A32(8) = 0x04000000;
		__asm__ volatile("move.w #0x2000, %%sr" ::: "memory");
		frames(25);
		__asm__ volatile("ori.w #0x0700, %%sr" ::: "memory");
		CUST(0x09A) = 0x7FFF;
		vec[26] = old;
		v[0] = w->ints;
		out(w, "interrupt", w->ints == 1, 1, v);
	}
	A32(0x24) = 0; A32(8) = 0;
	(void)A32(4);
}

/* ---------------- an audio play ---------------- */
/* the position (command 6): the reply's first 16 bytes */
static void place(struct wk *w, const char *s)
{
	static const u8 sub[1] = { 6 };
	u32 v[4], i;
	int r = ask(w, sub, 1);
	for (i = 0; i < 4; i++) v[i] = long_at(w->pk + 4 * i);
	out(w, s, r == 16, 4, v);
}
static void t_play(struct wk *w)
{
	static const signed char sine[32] = { 0, 25, 49, 71, 90, 106, 117, 125, 127, 125, 117, 106, 90, 71, 49, 25, 0, -25, -49, -71, -90, -106, -117, -125, -127, -125, -117, -106, -90, -71, -49, -25 };
	static const u8 info[1] = { 7 }, toc[12] = { 4, 0, 0, 0, 0, 0, 0, 0, 0x03, 0, 0, 0 }, pause[1] = { 2 }, cont[1] = { 3 };
	u8 pl[12];
	u32 v[4], i, l3 = *(volatile u32 *)0x6C, a = 0;
	int r;
	*(volatile u32 *)0x6C = (u32)int2;
	A32(8) = 0; A32(0x24) = 0x68000000;             /* at IPL 7: page 0 becomes the vectors here, a save state can be taken */
	A32(0x10) = w->data; A32(0x14) = w->misc;
	__asm__ volatile("move.w #0x2000, %%sr" ::: "memory");
	w->tx = A8(0x19); w->rx = A8(0x1A);
	while ((r = packet(w, 10)) != 0 && r > 0) ;
	A8(0x1F) = w->rx; w->given = 0;
	(void)ask(w, info, 1);
	(void)ask(w, toc, 12);
	for (i = 0; i < 400 && (r = packet(w, 100)) > 0; i++)
		if ((w->pk[0] & 15) == 6 && w->pk[5] == 2) { a = (u32)w->pk[10] << 16 | (u32)w->pk[11] << 8 | w->pk[12]; break; }
	out(w, "play: track 2", a != 0, 1, &a);
	(void)ask(w, pause, 1); (void)ask(w, cont, 1);
	while (packet(w, 10) > 0) ;                     /* the table's packets on their way */
	for (i = 0; i < 12; i++) pl[i] = 0;
	pl[0] = 4; pl[1] = (u8)(a >> 16); pl[2] = (u8)(a >> 8); pl[3] = (u8)a;
	i = (pl[1] >> 4) * 45000 + (pl[1] & 15) * 4500 + ((pl[2] >> 4) * 10 + (pl[2] & 15)) * 75 + (pl[3] >> 4) * 10 + (pl[3] & 15);
	msf(pl + 4, i - 150 + 600); pl[10] = 4;
	r = ask(w, pl, 12); v[0] = long_at(w->pk);
	r = r == 3 ? packet(w, 200) : -1; v[1] = long_at(w->pk);
	out(w, "play: started", r == 3 && w->pk[1] == 0x0B, 2, v);
	frames(75);
	for (i = 0; i < 32; i++) *(volatile u8 *)(w->misc + 0x400 + i) = (u8)sine[i];
	*(volatile u32 *)0xDFF0A0 = w->misc + 0x400; CUST(0x0A4) = 16; CUST(0x0A6) = 200; CUST(0x0A8) = 64;
	CUST(0x096) = 0x8201;
	place(w, "play: tone");
	frames(25);
	CUST(0x096) = 0x0001; CUST(0x0A8) = 0;
	frames(25);
	(void)ask(w, pause, 1);
	place(w, "play: paused");
	frames(50);
	place(w, "play: still paused");
	(void)ask(w, cont, 1);
	for (w->told = 0, i = 0; i < 40 && !w->told; i++) {
		if (packet(w, 25) == 3 && w->pk[0] == 4) w->told = w->pk[1];
		else place(w, "play: at");
	}
	out(w, "play: ended", w->told == 1, 1, &w->told);
	__asm__ volatile("ori.w #0x0700, %%sr" ::: "memory");
	A32(0x24) = 0;
	*(volatile u32 *)0x6C = l3;
	__asm__ volatile("move.w #0x2000, %%sr" ::: "memory");
	frames(2);
	__asm__ volatile("ori.w #0x0700, %%sr" ::: "memory");
}

/* ---------------- save state ---------------- */
static void t_save(struct wk *w)
{
	u32 i, v[4], bad = 0, l3 = *(volatile u32 *)0x6C;
	*(volatile u32 *)0x6C = (u32)int2;
	A32(0x10) = w->data; A32(0x14) = w->misc; A32(8) = 0x02000000;
	for (i = 0; i < 8; i++) A32(0x38) = 0xFF00FF00;         /* pixels FF, 00: every plane $AAAAAAAA */
	out(w, "save: waiting for the left mouse button", -1, 0, v);
	__asm__ volatile("move.w #0x2000, %%sr" ::: "memory");
	while (*(volatile u8 *)0xBFE001 & 0x40) ;
	while (!(*(volatile u8 *)0xBFE001 & 0x40)) ;
	__asm__ volatile("ori.w #0x0700, %%sr" ::: "memory");
	for (i = 0; i < 8; i++) if (A32(0x38) != 0xAAAAAAAA) bad++;
	v[0] = bad; v[1] = A32(8);
	out(w, "save: after the button", !bad && v[1] == 0x02000000, 2, v);
	/* another state for a load to undo, and the button again */
	A32(8) = 0;
	for (i = 0; i < 8; i++) A32(0x38) = 0x0F0F0F0F;
	__asm__ volatile("move.w #0x2000, %%sr" ::: "memory");
	out(w, "save: changed", -1, 0, v);
	while (*(volatile u8 *)0xBFE001 & 0x40) ;
	while (!(*(volatile u8 *)0xBFE001 & 0x40)) ;
	__asm__ volatile("ori.w #0x0700, %%sr" ::: "memory");
	out(w, "save: end", -1, 0, v);
	*(volatile u32 *)0x6C = l3;
	__asm__ volatile("move.w #0x2000, %%sr" ::: "memory");
	frames(2);                              /* the cartridge finds the system's vector again */
	__asm__ volatile("ori.w #0x0700, %%sr" ::: "memory");
}

/* supervisor mode with AmigaOS off: IPL 7, INTENA clear */
static void off(void *arg)
{
	struct wk *w = arg;
	u32 v;
	u16 sr, e = CUST(0x01C);
	__asm__ volatile("move.w %%sr, %0\n\tori.w #0x0700, %%sr" : "=d"(sr) :: "memory", "cc");
	CUST(0x09A) = 0x7FFF;
	w->os = 0;
	if (w->mode == 1) t_save(w);
	else if (w->mode == 2) t_play(w);
	else { t_regs(w); v = ciawait(8); out(w, "cia timer", v > 100 && v < 260, 1, &v); t_c2p(w); t_nv(w); t_cd(w); }
	CUST(0x09A) = (u16)(0x8000 | e);
	__asm__ volatile("move.w %0, %%sr" :: "d"(sr) : "memory", "cc");
}

/* exec AllocMem (LVO -198), FreeMem (-210), CacheClearU (-636): as in vbrtest.c; CAPE includes/AllSyms.i */
static u32 alloc_mem(u32 size, u32 req)
{
	register u32 d0 __asm__("d0") = size;
	register u32 d1 __asm__("d1") = req;
	register u32 a6 __asm__("a6") = *(volatile u32 *)4;
	__asm__ volatile("jsr -198(%%a6)" : "+d"(d0), "+d"(d1) : "a"(a6) : "a0", "a1", "memory", "cc");
	return d0;
}
static void free_mem(u32 p, u32 size)
{
	register u32 d0 __asm__("d0") = size;
	register u32 a1 __asm__("a1") = p;
	register u32 a6 __asm__("a6") = *(volatile u32 *)4;
	if (p) __asm__ volatile("jsr -210(%%a6)" : "+d"(d0), "+a"(a1) : "a"(a6) : "d1", "a0", "memory", "cc");
}
/* offset 0: the load file's entry (mkhunk.py); a0 the command line, d0 its length (dos RunCommand) */
__asm__(
"	.section .text.entry, \"ax\"\n"
"	.globl	_start\n"
"_start:\n"
"	move.l	%d0, -(%sp)\n"
"	move.l	%a0, -(%sp)\n"
"	bsr	amain\n"
"	addq.l	#8, %sp\n"
"	rts\n"
"	.text\n");
int amain(const char *args, u32 len)
{
	struct wk *w = (struct wk *)alloc_mem(sizeof *w, 0x10004);      /* MEMF_CLEAR | MEMF_FAST */
	u32 b = alloc_mem(BUF_BYTES, 0x10002), v[4];                    /* MEMF_CLEAR | MEMF_CHIP */
	char a0 = len >= 2 ? (char)(args[0] | 0x20) : 0;
	if (!w || !b) { super(say7, "[akitest] no memory\n"); return 20; }
	w->os = 1;
	w->seed = 0x1234567 ^ (u32)CUST(0x006) << 8 ^ *(volatile u8 *)0xBFE801;
	if (!w->seed) w->seed = 1;
	w->vec = (volatile u32 *)alloc_mem(1024, 0x10004);
	w->data = (b + 0xFFF) & ~0xFFFu; w->misc = w->data + 0x10000;
	if (a0 == 'i') { v[0] = A32(0); out(w, "id", -1, 1, v); }
	else if (a0 == 'n') { nv_get(0x120, (u8 *)v, 16); out(w, "nvram", -1, 4, v); nv_get(0x3F0, (u8 *)v, 16); w->os = 1; out(w, "nvram2", -1, 4, v); }
	else if (a0 == 's' || a0 == 'p') { w->mode = a0 == 's' ? 1 : 2; super(off, w); }
	else {
		t_regs(w); t_c2p(w); t_nv(w); t_cd(w);
		super(off, w);
		w->os = 1;
	}
	v[0] = w->bad;
	w->os = 1;
	out(w, "end", -1, 1, v);
	free_mem(b, BUF_BYTES); free_mem((u32)w, sizeof *w);
	return 0;
}
