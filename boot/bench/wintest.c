/* wintest: a frame of two display windows, as Gloom shows its title: a 5-line hires bar whose window
 * DIWHIGH ends at line $23 (DIWSTRT $1E81, DIWSTOP $23C1, DIWHIGH $2000), then from line $24 a lores
 * view with DIWSTRT $2A81 / DIWSTOP $22C1 (lines $2A-$121; writing DIWSTRT/DIWSTOP drops DIWHIGH's
 * high bits, AGA "DIWHIGH"). The bar is colour 1 = red ($F00), the view colour 1 = green ($0F0), one
 * plane of ones each. The renderer (vecs.c vecs_render) scales the frame by the span of its lines with
 * bitplanes, so the view fills the middle of the Mac screen (tests/run.py test windows). Past line 255
 * the copper's WAIT rule (vecs.c copper_run): WAIT $FF07, then WAIT $FE,$DF, which the copper passes
 * at once (V7-V0 $FF is past $FE), and colour 1 blue ($00F) from line $FF; then WAIT $FF,$DF and WAIT
 * $10,$07, which waits for line $110, and colour 1 magenta ($F0F) from there. On each of the lines $60-$67 colour 1 is
 * cyan ($0FF) from HP $40 and red from HP $D8, 8 colour clocks before the window's right edge: the line shows cyan
 * (vecs.c cop_lines: a move that late shows from the next line). It takes the
 * display over 10 s after its start ("[wintest] shown" on the debug console, RTGINFO[8], each such line
 * written before the list it names is set: the renderer's "[vecs] frame" line, which the new list brings
 * at its next frame, would otherwise fall into it), keeps it
 * 10 s, then shows a second frame for 10 s ("[wintest] wrapped"): a display window whose stop lies
 * below its start (DIWSTRT $2C81, DIWSTOP $2C21, then DIWHIGH $0100, which clears stop H8 and keeps
 * stop V8: stop $021, start $081, lines $2C-$12B; DIWHIGH $0000 would clear stop V8 as well and leave
 * no line), as a screen wider than its display gets (its stop past $1FF). The stop is not met after
 * the start, so the window stays open to the line's end (Minimig Denise.v, WinUAE drawing.cpp
 * calchdiw): a lores view of one plane of ones, colour 1 yellow ($FF0) across the screen. Then a third
 * frame for 10 s ("[wintest] wrapped sprites"): DIWSTRT $2CC1, DIWSTOP $2CA1, DIWHIGH $0100 (start $0C1,
 * stop $0A1), the same fetch from $81: on the lines after the window's first it is open from the fetch's
 * start to $A0 and from $C1 to the line's end, closed (colour 0) between; sprite DMA on (DMACON $8220),
 * sprite 0 at H $B0 (inside the closed part) and sprite 1 at H $E0 (in the open part), each 16 pixels of
 * colour 1 (register 17, red $F00) on lines $40-$4F. Sprites are clipped to the display window (HRM
 * "Sprite Hardware", "Horizontal Position"; vecs.c vecs_render, sprite.c spr_pixels): sprite 0 is not
 * shown, sprite 1 is. Then two frames
 * of 6 s each with a copper gradient (the renderer's frame CLUT in the 8-bit mode, analysis/gap-plan.md
 * G6; vecs.c xm_build): a lores view of lines $2C-$12B, one plane, its left half ones and its right half
 * zeros; "[wintest] gradient": colour 0 set every second line to one of 128 colours (grad0) and colour 1
 * every fourth line to one of 64 (grad1), 192 colours that a 2-colour screen's free CLUT entries hold:
 * shown exactly; "[wintest] gradient, too many": both set every line to one of 256 each (over0, over1),
 * more than the CLUT holds: shown through the RGB332 CLUT; its
 * DDFSTOP $0100 is $00 to Agnus, never met: the fetch runs to the hard stop at $D8, 21 words a line (vecs.c ddf_stop). Then lists rewritten in place between frames, which the
 * renderer must read again although COP1LC stays (vecs.c "Copper list reuse": the M bits of the list's pages): a lores
 * view of lines $2C-$12B, one plane of ones, colour 1 cyan ($0FF) for 6 s ("[wintest] rewritten list"), then its
 * colour word written to orange ($F80) in place ("[wintest] rewritten list, changed", 6 s); then two such lists in
 * one 4 KB page, colour 1 light blue ($08F), switched every frame for 6 s ("[wintest] two lists": both kept), then
 * both colour words written to lime ($8F0), the switching kept on for 1 s and the second list left set
 * ("[wintest] two lists, changed", 6 s): a list kept while the other was in use is read again too. Then a copper loop
 * ("[wintest] copper loop", 6 s; vecs.c cop_meet): from line $40 on COP2LC's list again and again, colour 1 cyan, orange
 * after a WAIT for V2 alone, the end of the block by WAITs for V2-V0 and for HP $E0 of any line, a SKIP over the COPJMP2
 * from line $74 on: white above, four lines cyan and four orange on $40-$77, green below; its
 * window is open over the whole frame, and the list has the bitplane DMA on for lines $2C-$12B, which fill the screen;
 * above them 8 planes and 1200 moves, in time only while the copper loses no cycles to planes whose DMA is off (the CPU busy). Then idle frames (vecs.c
 * "Idle frames": a render that finds the last drawn frame again draws nothing): a list of the plane pointer alone, the
 * lores view's other registers written by the CPU, colour 1 white ("[wintest] idle"); after 6 s of unchanged frames each
 * change is a CPU write, held 6 s: COLOR01 magenta ("[wintest] idle colour"); colour 1 white again and sprite 2 armed
 * by the CPU at H $C1, 16 pixels of colour 21 red on every line ("[wintest] idle sprite"), then moved to H $121 by a
 * write of SPR2POS alone ("[wintest] idle sprite moved"); sprite 2 disarmed, a list with the sprite pointers and sprite
 * DMA on, sprite 2 at H $C1 on lines $80-$8F from its data in a page of its own ("[wintest] idle sprite data"), then its
 * POS word in chip RAM written (H $121, "[wintest] idle sprite data moved"); sprite DMA off, the first list again
 * ("[wintest] idle window"), then DIWSTRT $2CA1 and DDFSTRT $48 written: a window 32 lores pixels narrower at the left,
 * centred, colour 0 at both sides ("[wintest] idle window changed"). Then two windows as games have them, colour 1 white
 * and sprite 2 (DMA, red) on lines $80-$8F: a window from $81 with DDFSTRT $38 and scroll 15 (BPLCON1 $00FF; Cannon
 * Fodder), its first 15 pixels colour 0, the sprite at H $80 over them ("[wintest] scrolled window"); one of 352 lores pixels
 * (DIWSTRT $2C61, DIWSTOP $2CC1, DDFSTRT $28, DDFSTOP $D0; Project-X has 334), doubled and cropped by 16 at each side,
 * the sprite at H $80 ("[wintest] overscan window"). Then bitplane DMA switched by DMACON BPLEN: a list
 * (DDFSTRT $38, DDFSTOP $A0: 14 words) that switches it off at line $44 and on again at HP $C0 of line $47, behind that
 * line's fetch, as Guardian CD32 does (its COP2 list); the plane's rows 24-27 have their right half ones, the others
 * their left half: lines $44-$47 are colour 0 and, as the pointers stood, lines $48-$4B show rows 24-27 ("[wintest] bitplane
 * DMA in a list"); then a view in white whose BPLEN the CPU clears after 6 s of unchanged frames: colour 0 ("[wintest]
 * bitplane DMA off"). Then the border: the narrower window again with colour 0 blue at both sides ("[wintest] border"),
 * then BPLCON0 ECSENA and BPLCON3 BRDRBLNK: black there ("[wintest] border blank", Rise of the Robots). Then a
 * sprite whose POS and CTL the copper moves, its pointer to its data alone, sprite DMA off to line $2C (Worms): shown at H $C1,
 * lines $80-$8F ("[wintest] sprite data alone"). Then a window on lines $05-$13F whose list has the plane on for lines
 * $2C-$F3 alone, by BPLCON0 (Monkey Island): the lines at the height of the normal display's ("[wintest] tall window").
 * Then the vertical window as a flip-flop: a view of lines $2C-$12B whose list writes DIWHIGH $2000 at line $60, its stop
 * $02C then passed: open to the frame's end ("[wintest] stop passed", vAmigaTS diwsub); and one whose stop lies above
 * its start (DIWSTRT $A081, DIWSTOP $80C1): open from line $A0 to the frame's end ("[wintest] stop above start").
 * Then the NTSC beam (BEAMCON0 $0000) and a window on lines $15-$F3 with sprite 2 by DMA on lines $16-$25: its control
 * words are fetched on line $14 there, $19 on PAL ("[wintest] ntsc sprite"); BEAMCON0 back to $0020.
 * Then two buffers shown in turn (vecs.c line_f): alike but for rows 20-27 ("[wintest] new buffer"); rows written by the CPU
 * and the blitter into the one not shown, then it is ("[wintest] new buffer, written"); the first again, written before and
 * while it is shown ("[wintest] new buffer, written while shown"); one each frame for 4 s, a bar moving down ("[wintest]
 * new buffer each frame").
 * Then it gives the display back ("[wintest] done").
 * Built by "make wintest" (bench/), one hunk. */
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;

#define CUST(o) (*(volatile u16 *)(0xDFF000 + (o)))
#define CUSTL(o) (*(volatile u32 *)(0xDFF000 + (o)))
#define RTGINFO ((volatile u32 *)0x00F7F100)
static void say(const char *s) { if (RTGINFO[8]) ((void (*)(const char *))RTGINFO[8])(s); }

static void *open_lib(void *exec, const char *name, u32 ver)
{
	register void *a6 __asm__("a6") = exec;
	register const char *a1 __asm__("a1") = name;
	register u32 d0 __asm__("d0") = ver;
	__asm__ volatile("jsr -552(%%a6)" : "+d"(d0), "+a"(a1) : "a"(a6) : "d1", "a0", "memory", "cc");
	return (void *)d0;
}
static void close_lib(void *exec, void *lib)
{
	register void *a6 __asm__("a6") = exec;
	register void *a1 __asm__("a1") = lib;
	__asm__ volatile("jsr -414(%%a6)" : "+a"(a1) : "a"(a6) : "d0", "d1", "a0", "memory", "cc");
}
static void *alloc_mem(void *exec, u32 size, u32 flags)
{
	register void *a6 __asm__("a6") = exec;
	register u32 d0 __asm__("d0") = size;
	register u32 d1 __asm__("d1") = flags;
	__asm__ volatile("jsr -198(%%a6)" : "+d"(d0), "+d"(d1) : "a"(a6) : "a0", "a1", "memory", "cc");
	return (void *)d0;
}
static void free_mem(void *exec, void *p, u32 size)
{
	register void *a6 __asm__("a6") = exec;
	register void *a1 __asm__("a1") = p;
	register u32 d0 __asm__("d0") = size;
	__asm__ volatile("jsr -210(%%a6)" : "+d"(d0), "+a"(a1) : "a"(a6) : "d1", "a0", "memory", "cc");
}
static void load_view(void *gfx, void *view)
{
	register void *a6 __asm__("a6") = gfx;
	register void *a1 __asm__("a1") = view;
	__asm__ volatile("jsr -222(%%a6)" : "+a"(a1) : "a"(a6) : "d0", "d1", "a0", "memory", "cc");
}
static void wait_tof(void *gfx)
{
	register void *a6 __asm__("a6") = gfx;
	__asm__ volatile("jsr -270(%%a6)" : : "a"(a6) : "d0", "d1", "a0", "a1", "memory", "cc");
}
static void dos_delay(void *dos, u32 ticks)
{
	register void *a6 __asm__("a6") = dos;
	register u32 d1 __asm__("d1") = ticks;
	__asm__ volatile("jsr -198(%%a6)" : "+d"(d1) : "a"(a6) : "d0", "a0", "a1", "memory", "cc");
}


#define BAR 400                                   /* 80 bytes x 5 lines, hires */
#define VIEW (40 * 256)                           /* lores 320 x 256 (248 lines in the first frame) */
#define COPG (2 * 256 * 16 + 256)                 /* a gradient list: per line a WAIT and two MOVEs, the setup */
/* the gradients' colours (tests/run.py test windows has the same) */
static u16 grad0(u32 j) { return (u16)((j >> 3) << 8 | (15 - (j >> 3)) << 4 | ((j & 7) + 4)); }
static u16 grad1(u32 j) { return (u16)((15 - (j >> 2)) << 8 | ((j & 3) * 4 + 1) << 4 | 9); }
static u16 over0(u32 j) { return (u16)((j >> 4) << 8 | (j & 15) << 4 | 3); }
static u16 over1(u32 j) { return (u16)((15 - (j >> 4)) << 8 | 5 << 4 | (j & 15)); }
/* a lores view of lines $2C-$12B, one plane at pl; colour 0 and 1 set every d0 and d1 lines from c0(L / d0) and
 * c1(L / d1) for display line L */
/* a lores view of lines $2C-$12B, one plane at pl, colour 1 col; returns the address of col's word */
static u16 *one_list(u16 *c, u8 *pl, u16 col)
{
	*c++ = 0x096; *c++ = 0x0020;
	*c++ = 0x100; *c++ = 0x1200; *c++ = 0x102; *c++ = 0; *c++ = 0x104; *c++ = 0x0024;
	*c++ = 0x106; *c++ = 0x0C00; *c++ = 0x10C; *c++ = 0x0011; *c++ = 0x1FC; *c++ = 0;
	*c++ = 0x08E; *c++ = 0x2C81; *c++ = 0x090; *c++ = 0x2CC1;
	*c++ = 0x092; *c++ = 0x0038; *c++ = 0x094; *c++ = 0x00D0; *c++ = 0x108; *c++ = 0; *c++ = 0x10A; *c++ = 0;
	*c++ = 0x0E0; *c++ = (u16)((u32)pl >> 16); *c++ = 0x0E2; *c++ = (u16)(u32)pl;
	*c++ = 0x180; *c++ = 0x0000; *c++ = 0x182; *c++ = col;
	c[0] = 0xFFFF; c[1] = 0xFFFE;
	return c - 1;
}
static u16 *grad_list(u16 *c, u8 *pl, u16 (*c0)(u32), u32 d0, u16 (*c1)(u32), u32 d1)
{
	u32 l, v;
	*c++ = 0x096; *c++ = 0x0020;
	*c++ = 0x100; *c++ = 0x1200; *c++ = 0x102; *c++ = 0; *c++ = 0x104; *c++ = 0x0024;
	*c++ = 0x106; *c++ = 0x0C00; *c++ = 0x10C; *c++ = 0x0011; *c++ = 0x1FC; *c++ = 0;
	*c++ = 0x08E; *c++ = 0x2C81; *c++ = 0x090; *c++ = 0x2CC1;                /* DIWHIGH not written: stop $12C */
	*c++ = 0x092; *c++ = 0x0038; *c++ = 0x094; *c++ = d1 == 1 ? 0x0100 : 0x00D0;      /* $100: no stop, 21 words to $D8 */
	*c++ = 0x108; *c++ = d1 == 1 ? 0xFFFE : 0; *c++ = 0x10A; *c++ = 0;
	*c++ = 0x0E0; *c++ = (u16)((u32)pl >> 16); *c++ = 0x0E2; *c++ = (u16)(u32)pl;
	for (l = 0; l < 256; l++) {
		v = 0x2C + l;
		if (v == 0x100) { *c++ = 0xFFDF; *c++ = 0xFFFE; }                      /* late on line $FF: the next WAIT */
		*c++ = (u16)((v & 0xFF) << 8 | 0x07); *c++ = 0xFFFE;
		if (!(l % d0)) { *c++ = 0x180; *c++ = c0(l / d0); }
		if (!(l % d1)) { *c++ = 0x182; *c++ = c1(l / d1); }
	}
	*c++ = 0xFFFF; *c++ = 0xFFFE;
	return c;
}
/* rows y0 to y1 of a 40-byte plane: bytes b0 to b1 set to v by the CPU, or words by the blitter (D alone, all ones or none) */
static void cpu_rows(u8 *pl, u32 y0, u32 y1, u32 b0, u32 b1, u8 v)
{
	u32 y, b;
	for (y = y0; y <= y1; y++) for (b = b0; b <= b1; b++) pl[y * 40 + b] = v;
}
static void blit(u8 *pl, u32 y0, u32 y1, u32 b0, u32 b1, u8 v)
{
	while (CUST(0x002) & 0x4000) ;
	CUST(0x096) = 0x8240;
	CUST(0x040) = v ? 0x01FF : 0x0100; CUST(0x042) = 0; CUST(0x044) = 0xFFFF; CUST(0x046) = 0xFFFF;
	CUST(0x066) = (u16)(40 - (b1 + 1 - b0));
	CUSTL(0x054) = (u32)(pl + y0 * 40 + b0);
	CUST(0x058) = (u16)((y1 + 1 - y0) << 6 | (b1 + 1 - b0) / 2);
	while (CUST(0x002) & 0x4000) ;
}
__attribute__((section(".text.entry"))) int _start(void)
{
	void *exec = *(void **)4, *gfx, *dos, *oldview;
	u8 *mem, *bar, *view;
	u16 *cop, *cop2, *cop3, *cop4, *c;
	u8 *gpl;
	u16 *cop5, *spr, *rw, *ca, *cb, *lr, *la, *lb, *il, *il2, *sd, *lp, *bl;
	u32 size = BAR + VIEW + 1024 + VIEW + 2 * COPG + 16384, i, j;
	gfx = open_lib(exec, "graphics.library", 39);
	dos = open_lib(exec, "dos.library", 36);
	if (!gfx || !dos) return 20;
	mem = alloc_mem(exec, size, 0x10002);                                   /* MEMF_CHIP | MEMF_CLEAR */
	if (!mem) return 20;
	bar = mem; view = bar + BAR; cop = (u16 *)(view + VIEW);
	for (i = 0; i < BAR + VIEW; i++) mem[i] = 0xFF;
	gpl = view + VIEW + 1024;                                               /* the gradients' plane: left half ones */
	for (i = 0; i < VIEW; i++) gpl[i] = (i % 40) < 20 ? 0xFF : 0x00;
	cop3 = (u16 *)(gpl + VIEW);
	cop4 = grad_list(cop3, gpl, grad0, 2, grad1, 4);
	grad_list(cop4, gpl, over0, 1, over1, 1);
	rw = (u16 *)(((u32)cop3 + 2 * COPG + 0xFFF) & ~0xFFFu);                /* a page of its own for the three lists */
	ca = rw + 64; cb = ca + 64;
	lr = one_list(rw, view, 0x0FF);
	la = one_list(ca, view, 0x08F); lb = one_list(cb, view, 0x08F);
	/* idle frames: a list of the plane pointer alone (the rest written by the CPU), and one with the sprite pointers too:
	 * sprite 2's DMA data in a page of its own inside the gradients' plane (no list or shown plane in it once the
	 * gradients are over), the other sprites at its end words */
	il = cb + 64; il2 = il + 8; sd = (u16 *)(((u32)gpl + 4096 + 0xFFF) & ~0xFFFu);
	il[0] = 0x0E0; il[1] = (u16)((u32)view >> 16); il[2] = 0x0E2; il[3] = (u16)(u32)view; il[4] = 0xFFFF; il[5] = 0xFFFE;
	c = il2; *c++ = 0x0E0; *c++ = (u16)((u32)view >> 16); *c++ = 0x0E2; *c++ = (u16)(u32)view;
	for (i = 0; i < 8; i++) {
		u16 *s = i == 2 ? sd : sd + 34;
		*c++ = (u16)(0x120 + 4 * i); *c++ = (u16)((u32)s >> 16); *c++ = (u16)(0x122 + 4 * i); *c++ = (u16)(u32)s;
	}
	c[0] = 0xFFFF; c[1] = 0xFFFE;
	lp = c + 4;                                                              /* the copper loop, from the three lists' page on */
	c = one_list(lp, view, 0x0FFF) + 1;
	*c++ = 0x08E; *c++ = 0x0081; *c++ = 0x090; *c++ = 0x70C1;              /* the window open over the whole frame */
	*c++ = 0x100; *c++ = 0x0210;                                            /* 8 planes, their DMA off: 1200 moves in 22 lines */
	for (i = 0; i < 1200; i++) { *c++ = 0x1FE; *c++ = 0; }
	*c++ = 0x100; *c++ = 0x1200;
	*c++ = 0x2C01; *c++ = 0xFFFE; *c++ = 0x096; *c++ = 0x8100;              /* the bitplane DMA on lines $2C-$12B */
	*c++ = 0x4001; *c++ = 0xFFFE;
	i = (u32)(c + 4);
	*c++ = 0x084; *c++ = (u16)(i >> 16); *c++ = 0x086; *c++ = (u16)i;
	*c++ = 0x182; *c++ = 0x00FF;                                            /* COP2LC: cyan */
	*c++ = 0x0401; *c++ = 0x8400; *c++ = 0x182; *c++ = 0x0F80;              /* V2 set: orange */
	*c++ = 0x0701; *c++ = 0x8700; *c++ = 0x00E1; *c++ = 0x80FE;             /* the end of a line with V2-V0 set */
	*c++ = 0x7401; *c++ = 0xFFFF; *c++ = 0x08A; *c++ = 0;                   /* again but from line $74 on */
	*c++ = 0x182; *c++ = 0x00F0;                                            /* green */
	*c++ = 0xFFE1; *c++ = 0xFFFE; *c++ = 0x2C01; *c++ = 0xFFFE; *c++ = 0x096; *c++ = 0x0100;
	*c++ = 0xFFFF; *c++ = 0xFFFE;
	bl = c + 4;                                                             /* bitplane DMA off and on in a list */
	c = one_list(bl, gpl, 0x0FFF) + 1;
	bl[21] = 0x00A0; bl[23] = 12;                                           /* DDFSTOP, BPL1MOD: 14 of the 20 words */
	*c++ = 0x4401; *c++ = 0xFFFE; *c++ = 0x096; *c++ = 0x0100;
	*c++ = 0x47C1; *c++ = 0xFFFE; *c++ = 0x096; *c++ = 0x8100;
	c[0] = 0xFFFF; c[1] = 0xFFFE;
	c = cop;
	*c++ = 0x096; *c++ = 0x0020;                                            /* sprites off */
	*c++ = 0x100; *c++ = 0x9200; *c++ = 0x102; *c++ = 0; *c++ = 0x104; *c++ = 0x0024;
	*c++ = 0x106; *c++ = 0x0C00; *c++ = 0x10C; *c++ = 0x0011; *c++ = 0x1FC; *c++ = 0;
	*c++ = 0x08E; *c++ = 0x1E81; *c++ = 0x090; *c++ = 0x23C1; *c++ = 0x1E4; *c++ = 0x2000;
	*c++ = 0x092; *c++ = 0x003C; *c++ = 0x094; *c++ = 0x00D4; *c++ = 0x108; *c++ = 0; *c++ = 0x10A; *c++ = 0;
	*c++ = 0x0E0; *c++ = (u16)((u32)bar >> 16); *c++ = 0x0E2; *c++ = (u16)(u32)bar;
	*c++ = 0x180; *c++ = 0x0000; *c++ = 0x182; *c++ = 0x0F00;
	*c++ = 0x2401; *c++ = 0xFFFE;
	*c++ = 0x100; *c++ = 0x1200; *c++ = 0x092; *c++ = 0x0038; *c++ = 0x094; *c++ = 0x00D0;
	*c++ = 0x08E; *c++ = 0x2A81; *c++ = 0x090; *c++ = 0x22C1;
	*c++ = 0x0E0; *c++ = (u16)((u32)view >> 16); *c++ = 0x0E2; *c++ = (u16)(u32)view;
	*c++ = 0x182; *c++ = 0x00F0;
	for (i = 0x60; i < 0x68; i++) {
		*c++ = (u16)(i << 8 | 0x41); *c++ = 0xFFFE; *c++ = 0x182; *c++ = 0x00FF;
		*c++ = (u16)(i << 8 | 0xD9); *c++ = 0xFFFE; *c++ = 0x182; *c++ = 0x0F00;
	}
	*c++ = 0x6807; *c++ = 0xFFFE; *c++ = 0x182; *c++ = 0x00F0;
	*c++ = 0xFF07; *c++ = 0xFFFE;                                           /* line $FF */
	*c++ = 0xFEDF; *c++ = 0xFFFE;                                           /* passed at once (Turrican 3) */
	*c++ = 0x182; *c++ = 0x000F;
	*c++ = 0xFFDF; *c++ = 0xFFFE;                                           /* late on line $FF: the next WAIT */
	*c++ = 0x1007; *c++ = 0xFFFE;                                           /* counts from line $100: $110 */
	*c++ = 0x182; *c++ = 0x0F0F;
	*c++ = 0xFFFF; *c++ = 0xFFFE;
	cop2 = c;                                                               /* the wrapped window */
	*c++ = 0x096; *c++ = 0x0020;
	*c++ = 0x100; *c++ = 0x1200; *c++ = 0x102; *c++ = 0; *c++ = 0x104; *c++ = 0x0024;
	*c++ = 0x106; *c++ = 0x0C00; *c++ = 0x10C; *c++ = 0x0011; *c++ = 0x1FC; *c++ = 0;
	*c++ = 0x08E; *c++ = 0x2C81; *c++ = 0x090; *c++ = 0x2C21; *c++ = 0x1E4; *c++ = 0x0100;
	*c++ = 0x092; *c++ = 0x0038; *c++ = 0x094; *c++ = 0x00D0; *c++ = 0x108; *c++ = 0; *c++ = 0x10A; *c++ = 0;
	*c++ = 0x0E0; *c++ = (u16)((u32)view >> 16); *c++ = 0x0E2; *c++ = (u16)(u32)view;
	*c++ = 0x180; *c++ = 0x0000; *c++ = 0x182; *c++ = 0x0FF0;
	*c++ = 0xFFFF; *c++ = 0xFFFE;
	/* the wrapped window with sprites: sprite 0 at H $B0, sprite 1 at H $E0, lines $40-$4F (SPRxPOS $40 | H >> 1,
	 * SPRxCTL $50 << 8 | H & 1), 16 pixels of colour 1 each (SPRxDATA $FFFF, SPRxDATB 0); sprites 2-7 empty */
	spr = c + 2 * 64;                                                       /* after the list below */
	for (i = 0; i < 2; i++) {
		u16 *s = spr + i * 36;
		s[0] = (u16)(0x4000 | (i ? 0xE0 : 0xB0) >> 1); s[1] = 0x5000;
		for (j = 0; j < 16; j++) { s[2 + 2 * j] = 0xFFFF; s[3 + 2 * j] = 0; }
		s[34] = 0; s[35] = 0;
	}
	cop5 = c;
	*c++ = 0x096; *c++ = 0x8220;
	*c++ = 0x100; *c++ = 0x1200; *c++ = 0x102; *c++ = 0; *c++ = 0x104; *c++ = 0x0024;
	*c++ = 0x106; *c++ = 0x0C00; *c++ = 0x10C; *c++ = 0x0011; *c++ = 0x1FC; *c++ = 0;
	*c++ = 0x08E; *c++ = 0x2CC1; *c++ = 0x090; *c++ = 0x2CA1; *c++ = 0x1E4; *c++ = 0x0100;
	*c++ = 0x092; *c++ = 0x0038; *c++ = 0x094; *c++ = 0x00D0; *c++ = 0x108; *c++ = 0; *c++ = 0x10A; *c++ = 0;
	*c++ = 0x0E0; *c++ = (u16)((u32)view >> 16); *c++ = 0x0E2; *c++ = (u16)(u32)view;
	for (i = 0; i < 8; i++) {
		u16 *s = spr + (i < 2 ? i * 36 : 34);                               /* 2-7: sprite 0's end words, 0/0 */
		*c++ = (u16)(0x120 + 4 * i); *c++ = (u16)((u32)s >> 16); *c++ = (u16)(0x122 + 4 * i); *c++ = (u16)(u32)s;
	}
	*c++ = 0x180; *c++ = 0x0000; *c++ = 0x182; *c++ = 0x0FF0; *c++ = 0x1A2; *c++ = 0x0F00;
	*c++ = 0xFFFF; *c++ = 0xFFFE;
	if (c > spr || (u8 *)(spr + 72) > gpl) {                                /* the list and the sprites fit */
		free_mem(exec, mem, size); close_lib(exec, dos); close_lib(exec, gfx);
		say("[wintest] no room for the sprites\n");
		return 20;
	}
	dos_delay(dos, 10 * 50);
	oldview = *(void **)((u8 *)gfx + 34);                                   /* gb_ActiView */
	load_view(gfx, 0);
	wait_tof(gfx); wait_tof(gfx);
	say("[wintest] shown\n");                                              /* before the switch: the renderer's line */
	CUSTL(0x080) = (u32)cop; CUST(0x088) = 0;                              /* on the new list comes after it */
	dos_delay(dos, 10 * 50);
	say("[wintest] wrapped\n");
	CUSTL(0x080) = (u32)cop2; CUST(0x088) = 0;
	dos_delay(dos, 10 * 50);
	say("[wintest] wrapped sprites\n");
	CUSTL(0x080) = (u32)cop5; CUST(0x088) = 0;
	dos_delay(dos, 10 * 50);
	say("[wintest] gradient\n");
	CUSTL(0x080) = (u32)cop3; CUST(0x088) = 0;
	dos_delay(dos, 6 * 50);
	say("[wintest] gradient, too many\n");
	CUSTL(0x080) = (u32)cop4; CUST(0x088) = 0;
	dos_delay(dos, 6 * 50);
	say("[wintest] rewritten list\n");
	CUSTL(0x080) = (u32)rw; CUST(0x088) = 0;
	dos_delay(dos, 6 * 50);
	say("[wintest] rewritten list, changed\n");                            /* COP1LC stays */
	*lr = 0x0F80;
	dos_delay(dos, 6 * 50);
	say("[wintest] two lists\n");
	for (i = 0; i < 6 * 50; i++) { wait_tof(gfx); CUSTL(0x080) = (u32)(i & 1 ? cb : ca); CUST(0x088) = 0; }
	wait_tof(gfx); wait_tof(gfx); wait_tof(gfx);                           /* the last one set: no "[vecs] frame" line now */
	say("[wintest] two lists, changed\n");
	*la = 0x08F0; *lb = 0x08F0;
	for (i = 0; i < 50; i++) { wait_tof(gfx); CUSTL(0x080) = (u32)(i & 1 ? cb : ca); CUST(0x088) = 0; }
	dos_delay(dos, 6 * 50);                                                 /* i 49: the second list set */
	say("[wintest] copper loop\n");
	CUSTL(0x080) = (u32)lp; CUST(0x088) = 0;
	/* 6 s of CIA-A's TOD without a wait: such a frame is drawn, and its list read, with the display begun already */
	for (i = j = 0; i < 6 * 50; ) { u32 t = *(volatile u8 *)0x00BFE801; if (t != j) { j = t; i++; } }
	/* idle frames (cart/vecs.c "Idle frames"): each change made by a CPU write after 6 s of frames without one */
	say("[wintest] idle\n");
	CUSTL(0x080) = (u32)il; CUST(0x088) = 0;
	CUST(0x096) = 0x0020; CUST(0x096) = 0x8100;                            /* sprite DMA off, bitplane DMA on */
	CUST(0x100) = 0x1200; CUST(0x102) = 0; CUST(0x104) = 0x0024; CUST(0x106) = 0x0C00; CUST(0x10C) = 0x0011; CUST(0x1FC) = 0;
	CUST(0x08E) = 0x2C81; CUST(0x090) = 0x2CC1; CUST(0x092) = 0x0038; CUST(0x094) = 0x00D0; CUST(0x108) = 0; CUST(0x10A) = 0;
	CUST(0x180) = 0x0000; CUST(0x182) = 0x0FFF; CUST(0x1AA) = 0x0F00;      /* colour 1 white, colour 21 red */
	dos_delay(dos, 6 * 50);
	say("[wintest] idle colour\n");
	CUST(0x182) = 0x0F0F;                                                   /* magenta */
	dos_delay(dos, 6 * 50);
	CUST(0x182) = 0x0FFF;
	say("[wintest] idle sprite\n");
	CUST(0x150) = 0x2C60; CUST(0x152) = 0x3001; CUST(0x156) = 0; CUST(0x154) = 0xFFFF;   /* sprite 2 armed at H $C1 */
	dos_delay(dos, 6 * 50);
	say("[wintest] idle sprite moved\n");
	CUST(0x150) = 0x2C90;                                                   /* SPR2POS alone: H $121 */
	dos_delay(dos, 6 * 50);
	CUST(0x152) = 0;                                                        /* disarmed */
	sd[0] = 0x8060; sd[1] = 0x9001;                                         /* H $C1, lines $80-$8F, 16 pixels of colour 21 */
	for (j = 0; j < 16; j++) { sd[2 + 2 * j] = 0xFFFF; sd[3 + 2 * j] = 0; }
	sd[34] = 0; sd[35] = 0;
	say("[wintest] idle sprite data\n");
	CUSTL(0x080) = (u32)il2; CUST(0x088) = 0;
	CUST(0x096) = 0x8220;                                                   /* sprite DMA on */
	dos_delay(dos, 6 * 50);
	say("[wintest] idle sprite data moved\n");
	sd[0] = 0x8090;                                                         /* its POS word in chip RAM: H $121 */
	dos_delay(dos, 6 * 50);
	CUST(0x096) = 0x0020;
	say("[wintest] idle window\n");
	CUSTL(0x080) = (u32)il; CUST(0x088) = 0;
	dos_delay(dos, 6 * 50);
	say("[wintest] idle window changed\n");
	CUST(0x08E) = 0x2CA1; CUST(0x092) = 0x0048;                              /* 32 lores pixels narrower at the left */
	dos_delay(dos, 6 * 50);
	say("[wintest] scrolled window\n");
	sd[0] = 0x8040; sd[1] = 0x9000;                                         /* H $80 */
	CUSTL(0x080) = (u32)il2; CUST(0x088) = 0;
	CUST(0x08E) = 0x2C81; CUST(0x092) = 0x0038; CUST(0x102) = 0x00FF;
	CUST(0x096) = 0x8220;
	dos_delay(dos, 6 * 50);
	say("[wintest] overscan window\n");
	CUST(0x08E) = 0x2C61; CUST(0x092) = 0x0028; CUST(0x102) = 0;
	CUST(0x108) = 0xFFFC; CUST(0x10A) = 0xFFFC;                              /* 44 bytes a line, 40 on */
	dos_delay(dos, 6 * 50);
	CUST(0x096) = 0x0020;
	for (i = 0; i < 64 * 40; i++) gpl[i] = (i % 40 < 14) == (i / 40 < 24 || i / 40 > 27) ? 0xFF : 0;
	say("[wintest] bitplane DMA in a list\n");
	CUSTL(0x080) = (u32)bl; CUST(0x088) = 0;
	dos_delay(dos, 6 * 50);
	say("[wintest] bitplane DMA on\n");
	*lr = 0x0FFF;
	CUSTL(0x080) = (u32)rw; CUST(0x088) = 0;
	dos_delay(dos, 6 * 50);
	say("[wintest] bitplane DMA off\n");
	CUST(0x096) = 0x0100;
	dos_delay(dos, 6 * 50);
	CUST(0x096) = 0x8100;
	say("[wintest] border\n");
	CUSTL(0x080) = (u32)il; CUST(0x088) = 0;
	CUST(0x08E) = 0x2CA1; CUST(0x092) = 0x0048; CUST(0x180) = 0x000F;
	dos_delay(dos, 6 * 50);
	say("[wintest] border blank\n");
	CUST(0x100) = 0x1201; CUST(0x106) = 0x0C20;
	dos_delay(dos, 6 * 50);
	CUST(0x100) = 0x1200; CUST(0x106) = 0x0C00; CUST(0x180) = 0;
	for (j = 0; j < 17; j++) { sd[2 * j] = 0xFFFF; sd[2 * j + 1] = 0; }    /* in place of the control words: data */
	c = one_list(bl, view, 0x0FFF) + 1;
	*c++ = 0x1AA; *c++ = 0x0F00;
	*c++ = 0x150; *c++ = 0x8060; *c++ = 0x152; *c++ = 0x9001;
	*c++ = 0x128; *c++ = (u16)((u32)sd >> 16); *c++ = 0x12A; *c++ = (u16)(u32)sd;
	*c++ = 0x2C01; *c++ = 0xFFFE; *c++ = 0x096; *c++ = 0x8220;
	c[0] = 0xFFFF; c[1] = 0xFFFE;
	say("[wintest] sprite data alone\n");
	CUSTL(0x080) = (u32)bl; CUST(0x088) = 0;
	dos_delay(dos, 6 * 50);
	CUST(0x096) = 0x0020;
	c = one_list(lp, view, 0x0FFF) + 1;
	*c++ = 0x100; *c++ = 0x0200; *c++ = 0x08E; *c++ = 0x0581; *c++ = 0x090; *c++ = 0x40C1;
	*c++ = 0x2C01; *c++ = 0xFFFE; *c++ = 0x100; *c++ = 0x1200;
	*c++ = 0xF401; *c++ = 0xFFFE; *c++ = 0x100; *c++ = 0x0200;
	c[0] = 0xFFFF; c[1] = 0xFFFE;
	say("[wintest] tall window\n");
	CUSTL(0x080) = (u32)lp; CUST(0x088) = 0;
	dos_delay(dos, 6 * 50);
	/* the vertical window a flip-flop (cart/vecs.c vecs_render, vw): DIWHIGH $2000 from line $60 makes the stop $02C, which the beam
	 * has passed: the window stays open to the frame's end (vAmigaTS diwsub) */
	c = one_list(lp, view, 0x0FFF) + 1;
	*c++ = 0x6001; *c++ = 0xFFFE; *c++ = 0x1E4; *c++ = 0x2000;
	c[0] = 0xFFFF; c[1] = 0xFFFE;
	say("[wintest] stop passed\n");
	CUSTL(0x080) = (u32)lp; CUST(0x088) = 0;
	dos_delay(dos, 6 * 50);
	/* a stop above the start (DIWSTRT $A081, DIWSTOP $80C1: stop $080): open from line $A0 to the frame's end */
	c = one_list(lp, view, 0x0FFF) + 1;
	*c++ = 0x08E; *c++ = 0xA081; *c++ = 0x090; *c++ = 0x80C1;
	c[0] = 0xFFFF; c[1] = 0xFFFE;
	say("[wintest] stop above start\n");
	CUSTL(0x080) = (u32)lp; CUST(0x088) = 0;
	dos_delay(dos, 6 * 50);
	/* the NTSC beam: sprite 2 from line $16, its control words read on line $14 (cart/sprite.c vbe) */
	sd[0] = 0x1660; sd[1] = 0x2601;
	for (j = 1; j < 17; j++) { sd[2 * j] = 0xFFFF; sd[2 * j + 1] = 0; }
	for (j = 34; j < 40; j++) sd[j] = 0;
	c = one_list(lp, view, 0x0FFF) + 1;
	*c++ = 0x08E; *c++ = 0x1581; *c++ = 0x090; *c++ = 0xF4C1; *c++ = 0x1AA; *c++ = 0x0F00;
	for (i = 0; i < 8; i++) {
		u16 *s = i == 2 ? sd : sd + 36;
		*c++ = (u16)(0x120 + 4 * i); *c++ = (u16)((u32)s >> 16); *c++ = (u16)(0x122 + 4 * i); *c++ = (u16)(u32)s;
	}
	*c++ = 0x096; *c++ = 0x8220;
	c[0] = 0xFFFF; c[1] = 0xFFFE;
	say("[wintest] ntsc sprite\n");
	CUSTL(0x080) = (u32)lp; CUST(0x088) = 0; CUST(0x1DC) = 0x0000;
	dos_delay(dos, 6 * 50);
	CUST(0x1DC) = 0x0020; CUST(0x096) = 0x0020;
	/* two buffers shown in turn (cart/vecs.c line_f), one plane, the left half ones: rows 20-27 with 8 pixels more, at 176 in
	 * one buffer and 27 to the right in the other (5 bits on in the next long: a row signature that rotates by 5 and
	 * combines by EOR alone takes the two rows for the same) */
	one_list(rw, view, 0x0FFF); one_list(ca, gpl, 0x0FFF);
	for (i = 0; i < 2; i++) { u8 *p = i ? gpl : view; cpu_rows(p, 0, 255, 0, 19, 0xFF); cpu_rows(p, 0, 255, 20, 39, 0); }
	cpu_rows(view, 20, 27, 22, 22, 0xFF);
	cpu_rows(gpl, 20, 27, 25, 25, 0x1F); cpu_rows(gpl, 20, 27, 26, 26, 0xE0);
	for (i = 0; i < 20; i++) { CUSTL(0x080) = (u32)(i & 1 ? ca : rw); CUST(0x088) = 0; for (j = 0; j < 5; j++) wait_tof(gfx); }
	say("[wintest] new buffer\n");                                         /* gpl shown */
	dos_delay(dos, 6 * 50);
	cpu_rows(view, 40, 59, 20, 39, 0xFF); blit(view, 100, 119, 20, 39, 0xFF);    /* into the one not shown, then that one */
	CUSTL(0x080) = (u32)rw; CUST(0x088) = 0;
	say("[wintest] new buffer, written\n");
	dos_delay(dos, 6 * 50);
	blit(gpl, 160, 179, 20, 39, 0xFF);
	CUSTL(0x080) = (u32)ca; CUST(0x088) = 0;
	for (j = 0; j < 5; j++) wait_tof(gfx);
	cpu_rows(gpl, 200, 203, 20, 39, 0xFF); blit(gpl, 204, 207, 20, 39, 0xFF);    /* into the one shown */
	blit(gpl, 0, 19, 0, 19, 0);
	say("[wintest] new buffer, written while shown\n");
	dos_delay(dos, 6 * 50);
	/* a new buffer each frame, a bar of 8 rows further down in each, the one of two frames before cleared by the blitter */
	for (i = 0; i < 2; i++) cpu_rows(i ? gpl : view, 0, 255, 20, 39, 0);
	for (i = 0; i < 200; i++) {
		u8 *p = i & 1 ? gpl : view;
		if (i > 1) blit(p, (i - 2) % 25 * 8, (i - 2) % 25 * 8 + 7, 20, 39, 0);
		if (i & 2) cpu_rows(p, i % 25 * 8, i % 25 * 8 + 7, 20, 39, 0xFF); else blit(p, i % 25 * 8, i % 25 * 8 + 7, 20, 39, 0xFF);
		CUSTL(0x080) = (u32)(i & 1 ? ca : rw); CUST(0x088) = 0;
		wait_tof(gfx);
	}
	say("[wintest] new buffer each frame\n");                              /* i 199: rows 192-199 */
	dos_delay(dos, 6 * 50);
	CUSTL(0x080) = *(u32 *)((u8 *)gfx + 38); CUST(0x088) = 0;              /* gb_copinit */
	load_view(gfx, oldview);
	wait_tof(gfx); wait_tof(gfx);
	free_mem(exec, mem, size);
	close_lib(exec, dos);
	close_lib(exec, gfx);
	say("[wintest] done\n");
	return 0;
}
