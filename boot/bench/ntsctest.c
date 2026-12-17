/* ntsctest: the Agnus the OS and a program see (an NTSC chip set: boot settings HWINFO[17] bit 2, Early Startup Control
 * Hardware Options Agnus; on the -kernel bench qemu -append agnus=ntsc; a program record's Agnus at the takeover; cart/vecs.c
 * agnus_live). Prints on the extension's console (RTGINFO[8]):
 *   "[ntsctest] Agnus id $II, DisplayFlags $FFFF, VBlankFrequency V, PowerSupplyFrequency P, EClockFrequency E"
 *      II: VPOSR bits 8-14 (HRM hard_c "VPOSR": $00 PAL, $10 NTSC, $20 PAL and $30 NTSC hires Agnus; $23, $33 Alice);
 *      graphics' DisplayFlags (gfxbase.h +206: NTSC 1, PAL 4, REALLY_PAL 16), exec's VBlankFrequency (+530) and
 *      PowerSupplyFrequency (+531), which graphics and timer.device set, and ex_EClockFrequency (+568)
 *   "[ntsctest] delay U us: ticks K, E-clock C of F Hz, VERTB N, highest line H"
 *      a timer.device delay of U microseconds (UNIT_MICROHZ, TR_ADDREQUEST through DoIO) and across it the VIA1 ticks
 *      (diag.h D_TICKS, 3916.8 a second), the E-clock (ReadEClock) and the VERTB interrupts (a server on INTB_VERTB);
 *      then the highest line VPOSR/VHPOSR show over 400 ticks
 *   "[ntsctest] takeover: Agnus id $II, cell A, highest line H; after the return: Agnus id $II, cell B, highest line H"
 *      VBR 0 for the CPU from supervisor mode (exec Supervisor), the interrupts let in until 400 VIA1 ticks have come
 *      (the cartridge's tick finds VBR 0 and applies the program record of this command, cart/vbr.c rec_take), then
 *      VPOSR's id, the Agnus cell (diag.h D_NTSC) and the highest line meanwhile; the same after VBR is back (as bench/vbrtest)
 *   "[ntsctest] done"
 * tests/run.py test ntsc checks the figures. Built by "make ntsctest", position independent, one hunk. */
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
#include "../cart/diag.h"

#define RTGINFO ((volatile u32 *)0x00F7F100)
#define VPOSR   (*(volatile u16 *)0xDFF004)
#define VHPOSR  (*(volatile u16 *)0xDFF006)
#define DELAY_S 10
static void say(const char *s) { if (RTGINFO[8]) ((void (*)(const char *))RTGINFO[8])(s); }

/* Library calls: a6 saved and loaded inside the asm (bench/beamtest.c lib: GCC may keep its frame pointer in a6) */
static __attribute__((noinline)) u32 lib(void *base, int lvo, u32 d0v, u32 d1v, void *a0v, void *a1v)
{
	register u32 d0 __asm__("d0") = d0v;
	register u32 d1 __asm__("d1") = d1v;
	register void *a0 __asm__("a0") = a0v;
	register void *a1 __asm__("a1") = a1v;
	__asm__ volatile("move.l %%a6,-(%%sp)\n\tmove.l %[b],%%a6\n\tjsr (%%a6,%[o].l)\n\tmove.l (%%sp)+,%%a6"
	                 : "+d"(d0), "+d"(d1), "+a"(a0), "+a"(a1) : [b] "r"(base), [o] "d"(lvo) : "memory", "cc");
	return d0;
}
static const struct dx_ent *cell(u32 id)                 /* the diagnostic table's entry of a cell, or 0 */
{
	const struct dx_tab *t = (const struct dx_tab *)RTGINFO[DX_SLOT];
	u32 p, i;
	if (!t || t->magic != DX_MAGIC) return 0;
	for (p = 0; p < t->nparts && p < 8; p++)
		for (i = 0; i < t->part[p].n; i++) if (t->part[p].ent[i].id == id) return &t->part[p].ent[i];
	return 0;
}
static u32 value(u32 id)
{
	const struct dx_ent *e = cell(id);
	if (!e) return 0xFFFFFFFF;
	return e->size == 1 ? *(volatile u8 *)e->addr : e->size == 2 ? *(volatile u16 *)e->addr : *(volatile u32 *)e->addr;
}
static __attribute__((noinline)) char *dec(char *p, u32 v)
{
	char t[12];
	int n = 0;
	do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
	while (n) *p++ = t[--n];
	return p;
}
static __attribute__((noinline)) char *hex(char *p, u32 v, int n) { while (n--) *p++ = "0123456789ABCDEF"[(v >> (4 * n)) & 15]; return p; }
static __attribute__((noinline)) char *str(char *p, const char *s) { while (*s) *p++ = *s++; return p; }

/* the VERTB server: is_Data in a1, Z set (D0 0) so that the chain goes on (exec autodocs AddIntServer) */
void vb_code(void);
__asm__(
"	.globl	vb_code\n"
"vb_code:\n"
"	addq.l	#1, (%a1)\n"
"	moveq	#0, %d0\n"
"	rts\n");
/* .data, in the hunk: struct Interrupt (exec/interrupts.h: ln_Type +8 NT_INTERRUPT 2, ln_Name +10, is_Data +14,
 * is_Code +18), the VERTB count, struct timerequest (40 bytes: mn_ReplyPort +14, mn_Length +18, io_Device +20,
 * io_Command +28, tv_secs +32, tv_micro +36), the takeover's readings (before unused, during VBR 0, after) */
u8 vb_int[22] = { 0, 0, 0, 0, 0, 0, 0, 0, 2 };
volatile u32 vb_n = 1;
u32 tio[10] = { 1 };
u32 tk[3][3] = { { 1 } };
/* supervisor mode, from take: IPL 0 until 400 VIA1 ticks have gone by (at most 2^24 loops), the highest line
 * VPOSR/VHPOSR show meanwhile, IPL 7 again; VPOSR's id, the Agnus cell and that line into tk[k] */
void tk_read(u32 k)
{
	u32 t0 = value(D_TICKS), n = 0, hi = 0, l;
	__asm__ volatile("move.w #0x2000, %%sr" ::: "memory");
	while (value(D_TICKS) - t0 < 400 && ++n < 0x1000000) {
		l = (u32)(VPOSR & 7) << 8 | VHPOSR >> 8;
		if (l > hi) hi = l;
	}
	__asm__ volatile("ori.w #0x0700, %%sr" ::: "memory");
	tk[k][0] = (VPOSR >> 8) & 0x7F;
	tk[k][1] = value(D_NTSC);
	tk[k][2] = hi;
}
void take(void);
__asm__(
"	.globl	take\n"
"take:\n"
"	movem.l	%d2-%d6/%a2-%a6, -(%sp)\n"
"	move.l	4.w, %a6\n"
"	lea	1f(%pc), %a5\n"
"	jsr	-30(%a6)\n"
"	movem.l	(%sp)+, %d2-%d6/%a2-%a6\n"
"	rts\n"
"1:	move.w	%sr, %d6\n"
"	ori.w	#0x0700, %sr\n"
"	movec	%vbr, %d2\n"
"	moveq	#0, %d0\n"
"	movec	%d0, %vbr\n"
"	pea	1.w\n"
"	bsr	tk_read\n"
"	addq.l	#4, %sp\n"
"	movec	%d2, %vbr\n"
"	pea	2.w\n"
"	bsr	tk_read\n"
"	addq.l	#4, %sp\n"
"	move.w	%d6, %sr\n"
"	rte\n");

__attribute__((section(".text.entry"))) int _start(void)
{
	void *exec = *(void **)4, *gfx, *timer, *port;
	u32 ev[2], f, t0, t1, e0, e1, v0, v1, hi = 0, l, k;
	u16 df = 0;
	char b[200], *p;
	gfx = (void *)lib(exec, -552, 0, 0, 0, (void *)"graphics.library");         /* OpenLibrary */
	if (gfx) { df = *(volatile u16 *)((u8 *)gfx + 206); lib(exec, -414, 0, 0, 0, gfx); }
	p = str(b, "[ntsctest] Agnus id $"); p = hex(p, (VPOSR >> 8) & 0x7F, 2);
	p = str(p, ", DisplayFlags $"); p = hex(p, df, 4);
	p = str(p, ", VBlankFrequency "); p = dec(p, *((volatile u8 *)exec + 530));
	p = str(p, ", PowerSupplyFrequency "); p = dec(p, *((volatile u8 *)exec + 531));
	p = str(p, ", EClockFrequency "); p = dec(p, *(volatile u32 *)((u8 *)exec + 568)); p = str(p, "\n"); *p = 0;
	say(b);
	port = (void *)lib(exec, -666, 0, 0, 0, 0);                                  /* CreateMsgPort */
	*(void **)((u8 *)tio + 14) = port; *(u16 *)((u8 *)tio + 18) = 40;
	if (!port || lib(exec, -444, 0, 0, (void *)"timer.device", tio)) { say("[ntsctest] timer.device not opened\n"); return 20; }   /* OpenDevice, UNIT_MICROHZ */
	timer = (void *)tio[5];
	*(const char **)(vb_int + 10) = "ntsctest"; *(volatile u32 **)(vb_int + 14) = &vb_n; *(void (**)(void))(vb_int + 18) = vb_code;
	lib(exec, -168, 5, 0, 0, vb_int);                                            /* AddIntServer INTB_VERTB */
	*(u16 *)((u8 *)tio + 28) = 9; tio[8] = DELAY_S; tio[9] = 0;                  /* TR_ADDREQUEST */
	t0 = value(D_TICKS); f = lib(timer, -60, 0, 0, ev, 0); e0 = ev[1]; v0 = vb_n;
	lib(exec, -456, 0, 0, 0, tio);                                               /* DoIO */
	t1 = value(D_TICKS); lib(timer, -60, 0, 0, ev, 0); e1 = ev[1]; v1 = vb_n;
	lib(exec, -174, 5, 0, 0, vb_int);                                            /* RemIntServer */
	for (k = value(D_TICKS); value(D_TICKS) - k < 400; ) {
		l = (u32)(VPOSR & 7) << 8 | VHPOSR >> 8;
		if (l > hi) hi = l;
	}
	p = str(b, "[ntsctest] delay "); p = dec(p, DELAY_S * 1000000); p = str(p, " us: ticks "); p = dec(p, t1 - t0);
	p = str(p, ", E-clock "); p = dec(p, e1 - e0); p = str(p, " of "); p = dec(p, f);
	p = str(p, " Hz, VERTB "); p = dec(p, v1 - v0);
	p = str(p, ", highest line "); p = dec(p, hi); p = str(p, "\n"); *p = 0;
	say(b);
	lib(exec, -450, 0, 0, 0, tio);                                               /* CloseDevice */
	lib(exec, -672, 0, 0, port, 0);                                              /* DeleteMsgPort */
	take();
	p = str(b, "[ntsctest] takeover: Agnus id $"); p = hex(p, tk[1][0], 2); p = str(p, ", cell "); p = dec(p, tk[1][1]);
	p = str(p, ", highest line "); p = dec(p, tk[1][2]);
	p = str(p, "; after the return: Agnus id $"); p = hex(p, tk[2][0], 2); p = str(p, ", cell "); p = dec(p, tk[2][1]);
	p = str(p, ", highest line "); p = dec(p, tk[2][2]);
	p = str(p, "\n"); *p = 0;
	say(b);
	say("[ntsctest] done\n");
	return 0;
}
