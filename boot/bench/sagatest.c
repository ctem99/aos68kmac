/* sagatest: SAGA's chunky plane (chip set SAGA, saga/saga.c) as a program uses it, from a CLI. Each phase of ph[] draws
 * a picture into fast RAM, sets BPLHPT, BPLHMOD and GFXMODE, reads them back at $DFE1xx, says so on the debug console
 * (RTGINFO[8]) and waits for the left mouse button; tests/run.py saga compares the screen with the same picture.
 * The picture: at x, y red x ^ y, green x + 2y, blue 3x + y; in the 8-bit format colour 3x + 5y, colour i being red i,
 * green 255 - i, blue i with its nibbles swapped (written through $DFF388).
 * With ID on the command line the board number, and a chunky plane for half a second. With SAVE, with AmigaOS off (IPL 0,
 * INTENA clear, VBR 0 as under WHDLoad: run as C:WHDLoad, cart/vbr.c vbr_whd_enter) phase 1, and after the button another picture, palette and mode
 * (a save state is taken before and loaded after). With RENDER the time of the cartridge's render for phase 1's picture: VIA clocks
 * a render over 50 frames, unchanged and with all its pages written each frame (cart/diag.h D_RND_CLK, D_RENDERS). Built by "make sagatest", position independent, one hunk. */
#include "../cart/diag.h"
typedef unsigned int u32;
typedef unsigned short u16;
typedef unsigned char u8;
typedef short s16;
#define RTGINFO ((volatile u32 *)0x00F7F100)
#define CUST(o)  (*(volatile u16 *)(0xDFF000 + (o)))
#define CUSTL(o) (*(volatile u32 *)(0xDFF000 + (o)))
#define BACK(o)  (*(volatile u16 *)(0xDFE000 + (o)))
#define BACKL(o) (*(volatile u32 *)(0xDFE000 + (o)))
#define BUF_BYTES (1280 * 720 * 4 + 4096)

struct phase { u16 mode, w, h; s16 mod; u8 flip; };     /* flip: from the last row up, by a negative modulo */
static const struct phase ph[] = {
	{ 0x0301, 320, 256, 0, 0 }, { 0x0302, 320, 256, 64, 0 }, { 0x0203, 320, 240, 0, 0 }, { 0x0504, 640, 480, 0, 0 },
	{ 0x0505, 640, 480, 0, 0 }, { 0x0A05, 1280, 720, 0, 0 }, { 0x0501, 640, 480, -1280, 1 }, { 0x0503, 640, 480, 0, 0 },
};
#define PHASES (sizeof ph / sizeof ph[0])
struct wk { u32 buf, bad, mode; char line[120]; };

void say(const char *s) { if (RTGINFO[8]) ((void (*)(const char *))RTGINFO[8])(s); }
void super(void (*f)(void *), void *arg);                /* exec Supervisor() (LVO -30) */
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
static u32 alloc_mem(u32 size, u32 flags)
{
	register void *a6 __asm__("a6") = *(void **)4;
	register u32 d0 __asm__("d0") = size;
	register u32 d1 __asm__("d1") = flags;
	__asm__ volatile("jsr -198(%%a6)" : "+d"(d0), "+d"(d1) : "a"(a6) : "a0", "a1", "memory", "cc");
	return d0;
}
static void free_mem(u32 p, u32 size)
{
	register void *a6 __asm__("a6") = *(void **)4;
	register u32 a1 __asm__("a1") = p;
	register u32 d0 __asm__("d0") = size;
	__asm__ volatile("jsr -210(%%a6)" : "+d"(d0), "+a"(a1) : "a"(a6) : "d1", "a0", "memory", "cc");
}
static void say7(void *s)                                /* a whole line at IPL 7 */
{
	u16 sr;
	__asm__ volatile("move.w %%sr, %0\n\tori.w #0x0700, %%sr" : "=d"(sr) :: "memory", "cc");
	say((const char *)s);
	__asm__ volatile("move.w %0, %%sr" :: "d"(sr) : "memory", "cc");
}
/* "[sagatest] <s> <v>": ok or BAD after it with ok 0 or 1, -1 nothing */
static void out(struct wk *w, const char *s, u32 v, int ok)
{
	char *p = w->line;
	const char *q;
	u32 k;
	for (q = "[sagatest] "; *q; ) *p++ = *q++;
	while (*s) *p++ = *s++;
	*p++ = ' ';
	for (k = 0; k < 8; k++) *p++ = "0123456789abcdef"[v >> (28 - 4 * k) & 15];
	if (ok >= 0) for (q = ok ? " ok" : " BAD"; *q; ) *p++ = *q++;
	if (!ok) w->bad++;
	*p++ = '\n'; *p = 0;
	if (w->mode) say7(w->line); else super(say7, w->line);
}
static void frames(u32 n)
{
	while (n--) { while (CUST(0x006) >> 8 != 0x40) ; while (CUST(0x006) >> 8 == 0x40) ; }
}
static void button(void)
{
	while (*(volatile u8 *)0xBFE001 & 0x40) ;
	while (!(*(volatile u8 *)0xBFE001 & 0x40)) ;
}
static void palette(u32 x)
{
	u32 i, k;
	for (i = 0; i < 256; i++) { k = i ^ x; CUSTL(0x388) = i << 24 | k << 16 | (255 - k) << 8 | ((k << 4 | k >> 4) & 255); }
}
/* the rows from y0 to y1 of phase p, the colours of the 8-bit format XOR x */
static void draw(u32 buf, const struct phase *p, u32 y0, u32 y1, u32 x)
{
	const u32 f = p->mode & 255, b = f == 1 ? 1 : f == 4 ? 3 : f == 5 ? 4 : 2;
	u32 i, y, r, g, c;
	for (y = y0; y < y1; y++) {
		u8 *d = (u8 *)buf + (p->flip ? p->h - 1 - y : y) * (p->w * b + (p->flip ? 0 : (u32)p->mod));
		for (i = 0; i < p->w; i++, d += b) {
			r = (i ^ y) & 255; g = (i + 2 * y) & 255; c = (3 * i + y) & 255;
			switch (f) {
			case 1: *d = (u8)((3 * i + 5 * y) ^ x); break;
			case 2: *(u16 *)d = (u16)(r >> 3 << 11 | g >> 2 << 5 | c >> 3); break;
			case 3: *(u16 *)d = (u16)(0x8000 | r >> 3 << 10 | g >> 3 << 5 | c >> 3); break;
			case 4: d[0] = (u8)r; d[1] = (u8)g; d[2] = (u8)c; break;
			default: *(u32 *)d = 0xFF000000 | r << 16 | g << 8 | c;
			}
		}
	}
}
static u32 show(u32 buf, const struct phase *p)
{
	const u32 a = p->flip ? buf + (p->h - 1u) * p->w : buf;        /* flip: the 8-bit format only */
	CUST(0x1E6) = (u16)p->mod;
	CUSTL(0x1EC) = a;
	CUST(0x1F4) = p->mode;
	return BACKL(0x1EC) == a && BACK(0x1E6) == (u16)p->mod && BACK(0x1F4) == p->mode;
}
static void phases(struct wk *w)
{
	u32 i;
	palette(0);
	for (i = 0; i < PHASES; i++) {
		draw(w->buf, &ph[i], 0, ph[i].h, 0);
		out(w, "phase", i + 1, (int)show(w->buf, &ph[i]));
		button();
		if (i == 6) {                   /* rows 100-139 written while it is shown, then colour 7 */
			draw(w->buf, &ph[i], 100, 140, 0x55);
			out(w, "rows", i + 1, -1);
			button();
			CUSTL(0x388) = 0x07FFFFFF;
			out(w, "colour", i + 1, -1);
			button();
		}
	}
	CUST(0x1F4) = 0x0706;                   /* YUV: no picture here */
	out(w, "none", 0x0706, -1);
	button();
	CUST(0x1F4) = 0;
}
static volatile u32 *cell(u32 id)                        /* a cell of the diagnostic table, 0 when it is not there */
{
	const struct dx_tab *t = (const struct dx_tab *)RTGINFO[DX_SLOT];
	u32 p, i;
	if (!t || t->magic != DX_MAGIC) return 0;
	for (p = 0; p < t->nparts && p < 8; p++)
		for (i = 0; i < t->part[p].n; i++)
			if (t->part[p].ent[i].id == id) return (volatile u32 *)t->part[p].ent[i].addr;
	return 0;
}
static void render(struct wk *w)
{
	volatile u32 *const clk = cell(D_RND_CLK), *const cnt = cell(D_RENDERS);
	u32 k, i, a, c0, n0;
	if (!clk || !cnt) { out(w, "render", 0, 0); return; }
	palette(0);
	draw(w->buf, &ph[0], 0, 256, 0);
	(void)show(w->buf, &ph[0]);
	for (k = 0; k < 2; k++) {
		frames(5);
		c0 = *clk; n0 = *cnt;
		for (i = 0; i < 50; i++) {
			if (k) for (a = 0; a < 320 * 256; a += 1024) ((volatile u8 *)w->buf)[a] = (u8)i;
			frames(1);
		}
		n0 = *cnt - n0;
		out(w, k ? "written" : "unchanged", n0 ? (*clk - c0) / n0 : 0, -1);
	}
	CUST(0x1F4) = 0;
}
static void save(void *arg)
{
	struct wk *w = arg;
	const u16 e = CUST(0x01C);
	u32 vbr;
	u16 sr;
	__asm__ volatile("move.w %%sr, %0\n\tori.w #0x0700, %%sr" : "=d"(sr) :: "memory", "cc");
	CUST(0x09A) = 0x7FFF;
	__asm__ volatile("movec %%vbr, %0" : "=d"(vbr));
	__asm__ volatile("movec %0, %%vbr" :: "d"(0));    /* the takeover, seen by the next tick (cart/vecs.c vecs_service1) */
	w->mode = 1;
	palette(0);
	draw(w->buf, &ph[0], 0, 256, 0);
	(void)show(w->buf, &ph[0]);
	__asm__ volatile("move.w #0x2000, %%sr" ::: "memory");
	frames(5);
	out(w, "save", 1, BACK(0x1F4) == ph[0].mode);
	button();
	palette(0xFF);
	draw(w->buf, &ph[0], 0, 256, 0x33);
	CUST(0x1F4) = 0x0201;
	out(w, "changed", 2, -1);
	button();
	CUST(0x1F4) = 0;
	__asm__ volatile("ori.w #0x0700, %%sr" ::: "memory");
	__asm__ volatile("movec %0, %%vbr" :: "d"(vbr));
	CUST(0x09A) = (u16)(0x8000 | e);
	w->mode = 0;
	__asm__ volatile("move.w %0, %%sr" :: "d"(sr) : "memory", "cc");
}
__asm__(
"	.section .text.entry, \"ax\"\n"
"	.globl	_start\n"
"_start:\n"
"	move.l	%d0, -(%sp)\n"
"	move.l	%a0, -(%sp)\n"
"	bsr	smain\n"
"	addq.l	#8, %sp\n"
"	rts\n"
"	.text\n");
int smain(const char *args, u32 len)
{
	struct wk *w = (struct wk *)alloc_mem(sizeof *w, 0x10001);       /* MEMF_PUBLIC | MEMF_CLEAR */
	const char a0 = len >= 2 ? (char)(args[0] | 0x20) : 0;
	u32 b = alloc_mem(BUF_BYTES, 0x10004);                          /* MEMF_FAST | MEMF_CLEAR */
	if (!w || !b) { super(say7, "[sagatest] no memory\n"); return 20; }
	w->buf = b;
	if (a0 == 'i') {
		draw(b, &ph[0], 0, 256, 0);
		CUST(0x1E6) = 0; CUSTL(0x1EC) = b; CUST(0x1F4) = 0x0301;
		frames(25);
		CUST(0x1F4) = 0;
		out(w, "id", CUST(0x3FC), -1);
	} else if (a0 == 's') super(save, w);
	else if (a0 == 'r') render(w);
	else {
		out(w, "id", CUST(0x3FC), CUST(0x3FC) >> 8 == 5);
		phases(w);
	}
	out(w, "end", w->bad, -1);
	free_mem(b, BUF_BYTES); free_mem((u32)w, sizeof *w);
	return 0;
}
