/* A Mac program that measures the Mac's time: the date, the Time Manager's tasks, Microseconds, a beep and a sampled sound of one second.
 * Written for the Mac's own calls alone (Inside Macintosh: Processes, "Time Manager"; Sound, "Sound Manager"; Operating System Utilities).
 * The results are drawn, a line each, and stand in memory behind the words "TIMERESULTS!": for a look into the memory from outside.
 * m68k-elf-gcc -m68020 -Os -mpcrel -ffreestanding -fno-builtin -fno-toplevel-reorder -fno-omit-frame-pointer -fno-delete-null-pointer-checks -Wno-array-bounds -nostdlib -Wl,-e,start -Wl,-Ttext=0 -o time.elf time.c; m68k-elf-objcopy -O binary time.elf time.bin; mkapp.py */
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned int u32; typedef short s16; typedef int s32;
__asm__ ("	.text\n	.globl start\nstart:	link	%a6, #-8\n	pea	-4(%a5)\n	.word	0xA86E, 0xA8FE, 0xA912, 0xA930, 0xA9CC, 0xA850\n"
	"	jsr	run(%pc)\n	unlk	%a6\n	.word	0xA9F4\n");
#define TICKS (*(volatile u32 *)0x16A)
#define TIME  (*(volatile u32 *)0x20C)
struct tm { void *link; s16 type; void *addr; s32 count, wake, res; u32 n, every, *buf; } __attribute__((packed));
struct res { char mark[12]; u32 v[20]; };
#define OS(word, a, d) ({ register void *a0 __asm__("a0") = (a); register s32 d0 __asm__("d0") = (d); \
	__asm__ volatile (".word " #word : "+a" (a0), "+d" (d0) : : "d1", "d2", "a1", "memory", "cc"); d0; })
#define PUSHW(x) __asm__ volatile ("move.w %0,-(%%sp)" : : "g" ((s16)(x)) : "memory")
#define PUSHL(x) __asm__ volatile ("move.l %0,-(%%sp)" : : "g" (x) : "memory")
#define TRAP(word) __asm__ volatile (".word " #word : : : "d0", "d1", "d2", "a0", "a1", "memory", "cc")
/* a task's routine: a1 the task (IM Processes 3-22); it counts and primes itself again */
__asm__ ("	.text\ntask:	addq.l	#1, 22(%a1)\n	move.l	26(%a1), %d0\n	beq.s	1f\n	move.l	%a1, %a0\n	.word	0xA05A\n1:	rts\n");
extern u8 task[];
/* the same, with the time of each of the first 1,000 runs (Microseconds) into the buffer at 30(a1); -DLATE */
__asm__ ("	.text\ntaskl:	move.l	%a1, -(%sp)\n	.word	0xA193\n	move.l	(%sp)+, %a1\n	move.l	22(%a1), %d1\n	cmp.l	#1000, %d1\n	bcc.s	1f\n"
	"	move.l	30(%a1), %a0\n	move.l	%d0, (%a0, %d1.l*4)\n	addq.l	#1, 22(%a1)\n	move.l	26(%a1), %d0\n	move.l	%a1, %a0\n	.word	0xA05A\n1:	rts\n");
extern u8 taskl[];
/* a sound channel's routine: (channel, command); the command's param2 is the place for the Ticks */
__asm__ ("	.text\ncall:	move.l	4(%sp), %a0\n	move.l	4(%a0), %a0\n	move.l	0x16A.w, (%a0)\n	move.l	(%sp)+, %a0\n	addq.l	#8, %sp\n	jmp	(%a0)\n");
extern u8 call[];
static void micro(u32 *hl)
{
	__asm__ volatile ("move.l %0,-(%%sp)\n	.word 0xA193\n	move.l (%%sp)+,%%a1\n	move.l %%a0,(%%a1)\n	move.l %%d0,4(%%a1)" : : "g" (hl) : "d0", "d1", "d2", "a0", "a1", "memory", "cc");
}
static s16 snd_new(void **chan, void *cb)
{
	s16 e; PUSHW(0); PUSHL(chan); PUSHW(5); PUSHL(0x80); PUSHL(cb); TRAP(0xA807);          /* SndNewChannel, sampledSynth, initMono */
	__asm__ volatile ("move.w (%%sp)+,%0" : "=g" (e)); return e;
}
struct cmd { u16 c; s16 p1; void *p2; } __attribute__((packed));
static s16 snd_do(void *chan, struct cmd *c)
{
	s16 e; PUSHW(0); PUSHL(chan); PUSHL(c); PUSHW(0); TRAP(0xA803);                         /* SndDoCommand */
	__asm__ volatile ("move.w (%%sp)+,%0" : "=g" (e)); return e;
}
static void snd_away(void *chan) { PUSHW(0); PUSHL(chan); PUSHW(0); TRAP(0xA801); __asm__ volatile ("addq.l #2,%%sp" : : : "memory"); }     /* SndDisposeChannel, not at once */
static u32 loops(u32 ticks) { u32 n = 0, t = TICKS; while (TICKS == t) ; t = TICKS + ticks; while ((s32)(TICKS - t) < 0) n++; return n; }
static void line(u32 i, u32 x)
{
	char s[20]; u32 k, w = 0, z = 1000000000;
	PUSHW(20 + (i & 1) * 250); PUSHW(20 + (i >> 1) * 16); TRAP(0xA893);                     /* MoveTo */
	s[++w] = 'a' + i; s[++w] = ' ';
	for (k = 0; k < 10; k++, z /= 10) if (x >= z || z == 1 || w > 2) s[++w] = '0' + x / z % 10;
	s[0] = w; PUSHL(s); TRAP(0xA884);
}
static struct tm *timer(struct tm *t, s32 count, int x, int again)
{
	t->link = 0; t->type = 0; t->addr = task; t->count = t->wake = t->res = 0; t->n = 0; t->every = again ? count : 0;
	if (x) OS(0xA458, t, 0); else OS(0xA058, t, 0);      /* InsXTime, InsTime */
	OS(0xA05A, t, count);                                 /* PrimeTime */
	return t;
}
void run(void)
{
	static const u16 rect[4] = { 60, 60, 260, 580 };
	struct res *r = (void *)({ register u32 d __asm__("d0") = sizeof *r; register void *a __asm__("a0"); __asm__ volatile (".word 0xA31E" : "=a" (a), "+d" (d) : : "a1", "d1", "d2", "memory"); a; });
	volatile u32 *v = r->v; u32 a[2], b[2], i, t; void *w, *ch = 0; struct tm m; struct cmd c;
	struct { void *at; u32 len, rate, ls, le; u8 enc, base; } __attribute__((packed)) h;
	PUSHL(0); PUSHL(0); PUSHL(rect); PUSHL("\4Time"); PUSHW(0x100); PUSHW(0); PUSHL(-1); PUSHW(0); PUSHL(0); TRAP(0xA913);
	__asm__ volatile ("move.l (%%sp),%0\n	.word 0xA873" : "=a" (w) : : "d0", "d1", "d2", "a1", "memory");
	for (i = 0; i < 12; i++) r->mark[i] = "TIMERESULTS!"[i];
#ifdef LATE
	{
		u32 k, *q = ({ register u32 d __asm__("d0") = 8016; register void *p __asm__("a0"); __asm__ volatile (".word 0xA31E" : "=a" (p), "+d" (d) : : "a1", "d1", "d2", "memory"); p; });
		for (k = 0; k < 2; k++) {
			m.link = 0; m.type = 0; m.addr = taskl; m.count = m.wake = m.res = 0; m.n = 0; m.every = k ? 1 : 10; m.buf = q + 3 + k * 1000;
			OS(0xA458, &m, 0); OS(0xA05A, &m, m.every);
			while (*(volatile u32 *)&m.n < 1000) TRAP(0xA9B4);
			OS(0xA059, &m, 0);
		}
		for (i = 0; i < 12; i++) ((char *)q)[i] = "LATERESULTS!"[i];
		for (;;) TRAP(0xA9B4);
	}
#endif
	v[0] = TIME; t = TICKS;                                                                     /* a: the date */
	timer(&m, 10, 0, 1); i = TICKS; while (TICKS - i < 300) ; OS(0xA059, &m, 0); v[1] = m.n;        /* b: 10 ms, primed anew, in 300 Ticks */
	timer(&m, 10, 1, 1); i = TICKS; while (TICKS - i < 300) ; OS(0xA059, &m, 0); v[2] = m.n;        /* c: the same without drift (InsXTime) */
	timer(&m, 1, 1, 1); i = TICKS; while (TICKS - i < 300) ; OS(0xA059, &m, 0); v[3] = m.n;         /* d: 1 ms */
	micro(a); i = TICKS; while (TICKS - i < 300) ; micro(b); v[4] = b[1] - a[1];                     /* e: Microseconds in 300 Ticks */
	timer(&m, 1000, 0, 0); i = TICKS; while (TICKS - i < 30) ; OS(0xA059, &m, 0); v[5] = -m.count;  /* f: what is left of a second after 30 Ticks */
	v[6] = loops(60);                                                                            /* g: a loop's rounds in 60 Ticks */
	timer(&m, 10, 1, 1); v[7] = loops(60); OS(0xA059, &m, 0);                                       /* h: beside a task of 10 ms */
	timer(&m, 1, 1, 1); v[8] = loops(60); OS(0xA059, &m, 0);                                        /* i: beside one of 1 ms */
	{	/* q, r: the Sound Driver's free-form sound of the same second (Inside Macintosh, volume II, "The Sound Driver"), waited for: Ticks, error. Before the Sound Manager, which leaves $27E set: then the driver takes its
		 * task for installed and never ends */
		u16 p[25]; u8 *f;
		f = ({ register u32 d __asm__("d0") = 22260; register void *a0 __asm__("a0"); __asm__ volatile (".word 0xA31E" : "=a" (a0), "+d" (d) : : "a1", "d1", "d2", "memory"); a0; });
		*(u16 *)f = 0; *(u32 *)(f + 2) = 0x10000; for (i = 0; i < 22254; i++) f[6 + i] = i & 32 ? 0xA0 : 0x60;
		for (i = 0; i < 25; i++) p[i] = 0;
		p[12] = -4; *(void **)(p + 16) = f; *(u32 *)(p + 18) = 22260;
		i = TICKS; OS(0xA003, p, 0); v[16] = TICKS - i; v[17] = p[8];
	}
	i = TICKS; PUSHW(30); TRAP(0xA9C8); v[9] = TICKS - i;                                           /* j: SysBeep, Ticks */
	/* 22254 samples at 22254.5454 Hz: one second */
	h.at = ({ register u32 d __asm__("d0") = 22254; register void *p __asm__("a0"); __asm__ volatile (".word 0xA31E" : "=a" (p), "+d" (d) : : "a1", "d1", "d2", "memory"); p; });
	for (i = 0; i < 22254; i++) ((u8 *)h.at)[i] = i & 32 ? 0xA0 : 0x60;
	h.len = 22254; h.rate = 0x56EE8BA3; h.ls = h.le = 0; h.enc = 0; h.base = 60;
	v[10] = (u16)snd_new(&ch, call);                                                             /* k: its error, 0 */
	v[11] = 0; i = TICKS;
	c.c = 81; c.p1 = 0; c.p2 = &h; v[12] = (u16)snd_do(ch, &c);                                    /* bufferCmd. m: its error, 0 */
	c.c = 13; c.p2 = (void *)(v + 11); snd_do(ch, &c);                                                     /* callBackCmd: l: the Ticks up to it */
	while (!v[11] && TICKS - i < 600) ;
	v[11] = v[11] ? v[11] - i : 9999;
	i = TICKS; c.c = 81; c.p2 = &h; snd_do(ch, &c); snd_away(ch); v[13] = TICKS - i;                /* n: the same waited for by SndDisposeChannel */
	v[14] = TIME - v[0]; v[15] = TICKS - t; 	v[14] = TIME - v[0]; v[15] = TICKS - t;                                                      /* o, p: seconds of the date and Ticks since a */
	for (i = 0; i < 18; i++) line(i, v[i]);
	t = TICKS; while (TICKS - t < 60000) TRAP(0xA9B4);
}
