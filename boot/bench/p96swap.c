/* p96swap: Picasso96 screens beyond the board memory. Opens three screens like the Workbench (each
 * as large as the Workbench screen), fills each with its own pen, brings each to the front in turn and
 * reads the video RAM where the DAFB displays from (its video base: byte offset from $F9000000, bits
 * 20:9 at $F9800000 and bits 8:5 at $F9800004, Apple HardwarePrivateEqu.a DAFB_VidBaseHi/Lo; the
 * cartridge sets it to the frame buffer base, RTGINFO[1], and Mac.card moves it with SetPanning) to see
 * whether the screen in front is the one shown; fills a screen while it is behind and checks it when it comes back. Logs
 * through the debug console (RTGINFO[8]/[9]); "[p96swap] done, errors n". 8, 16, 24 and 32 bits (at 8
 * bits the pen is the pixel value; see the main loop for the direct modes). Then chunky pixels into a planar bitmap
 * (planar), the mode a program is given for the display's depth (bestmode) and a screen written whole all the time (whole). Run it from S:User-Startup. Built by "make p96swap" (bench/), position
 * independent, one hunk. LVOs: exec OpenLibrary -552, CloseLibrary -414; intuition
 * OpenScreenTagList -612, CloseScreen -66, ScreenToFront -252; graphics SetRast -234; dos Delay -198.
 * struct Screen: sc_RastPort at 84 (intuition/screens.h). */
typedef unsigned int u32;
#define RTGINFO ((volatile u32 *)0x00F7F100)
#define TAG_USER 0x80000000u
#define SA_Quiet (TAG_USER + 32 + 0x18)
#define SA_LikeWorkbench (TAG_USER + 32 + 0x27)
static void say(const char *s) { if (RTGINFO[8]) ((void (*)(const char *))RTGINFO[8])(s); }
static void hx(u32 v) { if (RTGINFO[9]) ((void (*)(u32, int))RTGINFO[9])(v, 8); }
/* library call with d0-d7/a0-a2 from r[0..10]; its d0 (an assembler stub: a6 as a register variable in C is lost
 * where the compiler takes a6 as its frame pointer, bench/paulatest.c) */
u32 calla(u32 base, int lvo, const u32 *r);
__asm__(".text\n\t.even\ncalla:\n\tmovem.l %d2-%d7/%a2-%a6,-(%sp)\n\tmove.l 48(%sp),%a6\n\tmove.l 52(%sp),%a5\n"
	"\tmove.l 56(%sp),%a4\n\tmovem.l (%a4),%d0-%d7/%a0-%a2\n\tjsr 0(%a6,%a5.l)\n"
	"\tmovem.l (%sp)+,%d2-%d7/%a2-%a6\n\trts\n");
static u32 call(u32 base, int lvo, u32 d0, u32 d1, u32 a0, u32 a1)
{
	u32 r[11] = { d0, d1, 0, 0, 0, 0, 0, 0, a0, a1, 0 };
	return calla(base, lvo, r);
}
#define CALL(b, l, d0, d1, a0, a1) call(b, l, d0, d1, a0, a1)
/* Chunky pixels into a planar bitmap, every first column 0-15 of a word and every width to 32, by graphics
 * WriteChunkyPixels -1056 (V40) and cybergraphics WritePixelArray -126 (RECTFMT_LUT8 3), read back with ReadPixel
 * -318: rtg.library 40.3945 took the wrong code for writes within columns 8-15 (p96/card.c patch_c2p). AllocBitMap
 * -918 (BMF_CLEAR 1), FreeBitMap -924, InitRastPort -198 */
static u32 planar(u32 exec, u32 gfx)
{
	static const char cn[] = "cybergraphics.library";
	static unsigned char src[32];
	static u32 rp[25];
	u32 cgx = CALL(exec, -552, 40, 0, 0, (u32)cn), bm, x, w, i, k, bad = 0, n = 0, a[11] = { 64, 2, 8, 1 };
	bm = calla(gfx, -918, a);
	if (!cgx || !bm) { say("[p96swap] FAIL planar: no library or bitmap\n"); return 1; }
	CALL(gfx, -198, 0, 0, 0, (u32)rp);
	rp[1] = bm;                                /* rp_BitMap */
	for (k = 0; k < 2; k++)
		for (x = 0; x < 16; x++)
			for (w = 1; w <= 32; w++, n++) {
				u32 g[11] = { x, 0, x + w - 1, 0, 32, 0, 0, 0, (u32)rp, 0, (u32)src };
				u32 c[11] = { 0, 0, 32, x, 0, w, 1, 3, (u32)src, (u32)rp, 0 };
				CALL(gfx, -234, 0xA5, 0, 0, (u32)rp);
				for (i = 0; i < 32; i++) src[i] = (unsigned char)(17 + 7 * i + x + 5 * w + 64 * k);
				if (k) calla(cgx, -126, c); else calla(gfx, -1056, g);
				for (i = 0; i < 64; i++)
					if ((CALL(gfx, -318, i, 0, 0, (u32)rp) & 255) != (i >= x && i < x + w ? src[i - x] : 0xA5)) { bad++; break; }
			}
	CALL(gfx, -924, 0, 0, bm, 0);
	CALL(exec, -414, 0, 0, 0, cgx);
	say(bad ? "[p96swap] FAIL planar writes: " : "[p96swap] planar writes ok: "); hx(n); say(" bad "); hx(bad); say("\n");
	return bad ? 1 : 0;
}
/* The best mode of 640x480 at the display's depth, cybergraphics BestCModeIDTagList -60 (CYBRBIDTG_Depth $80050000,
 * _NominalWidth, _NominalHeight): a card's mode ($5000xxxx). INVALID_ID with a board type past Picasso96's tables
 * (p96/card.h BT_uaegfx) */
static u32 bestmode(u32 exec, u32 d)
{
	static const char cn[] = "cybergraphics.library";
	u32 t[7] = { 0x80050001u, 640, 0x80050002u, 480, 0x80050000u, d, 0 }, id, cgx = CALL(exec, -552, 40, 0, 0, (u32)cn);
	if (!cgx) { say("[p96swap] FAIL best mode: no library\n"); return 1; }
	id = CALL(cgx, -60, 0, 0, (u32)t, 0);
	CALL(exec, -414, 0, 0, 0, cgx);
	say(id >> 16 == 0x5000 ? "[p96swap] best mode ok: " : "[p96swap] FAIL best mode: "); hx(id); say("\n");
	return id >> 16 != 0x5000;
}
static u32 shown(void)
{
	volatile u32 *dafb = (volatile u32 *)0xF9800000;
	return 0xF9000000u + ((dafb[0] & 0xFFF) << 9) + ((dafb[1] & 15) << 5);
}
/* the displayed pixel at (50, 50): its byte at 8 bits, its word at 16, its long at 24 and 32 */
static u32 pixel(void)
{
	u32 d = RTGINFO[5], a = shown() + 50 * RTGINFO[2] + 50 * (d == 8 ? 1 : d == 16 ? 2 : 4);
	return d == 8 ? *(volatile unsigned char *)a : d == 16 ? *(volatile unsigned short *)a : *(volatile u32 *)a;
}
/* Board memory in system RAM (RTGINFO[13], the bitmap in front; [2] bytes a row, [4] rows): the whole of it written over and
 * over for 2 seconds (dos DateStamp -192, 1/50 s), faster than the cartridge copies it into the video RAM (chip.c
 * rtg_shadow, a limited number of pages a tick); the longest time the video RAM's last row stood still, in 1/50 s: half
 * a second at most */
static u32 whole(u32 dos)
{
	volatile u32 *b = (volatile u32 *)RTGINFO[13];
	u32 n = RTGINFO[4] * RTGINFO[2], ds[3], t, t0, tl, gap = 0, v = 0, seen, i, k = 0;
	const volatile u32 *f = (const volatile u32 *)(RTGINFO[1] + n - RTGINFO[2]);
	if (!RTGINFO[11] || !b) return 0;
	CALL(dos, -192, 0, (u32)ds, 0, 0);
	t0 = tl = ds[1] * 3000 + ds[2]; seen = *f;
	do {
		for (v += 0x01010101, i = 0; i < n >> 2; i++) b[i] = v;
		k++;
		CALL(dos, -192, 0, (u32)ds, 0, 0);
		t = ds[1] * 3000 + ds[2];
		if (*f != seen) { seen = *f; tl = t; }
		if (t - tl > gap) gap = t - tl;
	} while (t - t0 < 100);
	say(gap <= 25 ? "[p96swap] whole writes ok: " : "[p96swap] FAIL whole writes: "); hx(k); say(" longest stand "); hx(gap); say("\n");
	return gap > 25;
}
__attribute__((section(".text.entry"))) int _start(void)
{
	u32 exec = *(volatile u32 *)4, intui, gfx, dos, i, r, err = 0, v, want, d = RTGINFO[5];
	static u32 scr[3], first[3];
	static const char in[] = "intuition.library", gn[] = "graphics.library", dn[] = "dos.library";
	static u32 tags[] = { SA_LikeWorkbench, 1, SA_Quiet, 1, 0, 0 };
	say("[p96swap] start\n");
	intui = CALL(exec, -552, 39, 0, 0, (u32)in);
	gfx = CALL(exec, -552, 39, 0, 0, (u32)gn);
	dos = CALL(exec, -552, 0, 0, 0, (u32)dn);
	if (!intui || !gfx || !dos || (d != 8 && d != 16 && d != 24 && d != 32)) { say("[p96swap] not run (libraries or depth)\n"); return 0; }
	say("[p96swap] board memory "); hx(RTGINFO[11]); say(" fb "); hx(RTGINFO[1]); say(" shown "); hx(shown());
	say(" depth "); hx(d); say("\n");
	for (i = 0; i < 3; i++) {
		scr[i] = CALL(intui, -612, 0, 0, 0, (u32)tags);
		if (!scr[i]) { say("[p96swap] FAIL screen not opened\n"); err++; continue; }
		CALL(gfx, -234, 1 + i, 0, 0, scr[i] + 84);
	}
	/* 8 bits: the pixel is the pen; screen 0 is filled with pen 5 while behind. 16, 24 and 32 bits: the
	 * pens' colours of the first round differ from screen to screen and the second round shows them
	 * again; screen 0 is filled with pen 2 while behind and shows screen 1's colour then (pen 5 has the
	 * colour of pen 1 in the Workbench palette) */
	for (r = 0; r < 2; r++)
		for (i = 0; i < 3; i++) {
			int ok;
			if (!scr[i]) continue;
			if (r == 1 && i == 0) CALL(gfx, -234, d == 8 ? 5 : 2, 0, 0, scr[0] + 84);   /* drawn while behind */
			CALL(intui, -252, 0, 0, scr[i], 0);
			CALL(dos, -198, 0, 25, 0, 0);
			v = pixel();
			want = r == 1 && i == 0 ? 5 : 1 + i;
			if (d == 8) ok = v == want;
			else if (r == 0) { first[i] = v; ok = !i || (v != first[0] && (i < 2 || v != first[1])); }
			else ok = v == first[i ? i : 1];
			say(ok ? "[p96swap] ok " : "[p96swap] FAIL "); say("screen "); hx(i);
			say(" in front, shown "); hx(shown()); say(" pixel "); hx(v); say("\n");
			if (!ok) err++;
		}
	err += whole(dos);
	for (i = 3; i-- > 0;) if (scr[i]) CALL(intui, -66, 0, 0, scr[i], 0);
	err += planar(exec, gfx);
	err += bestmode(exec, d);
	say("[p96swap] done, errors "); hx(err); say("\n");
	return 0;
}
