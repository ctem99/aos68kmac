/* p96ptr: the pointer on an RTG Workbench for tests/run.py p96sprite (Mac.card's virtual hardware sprite, docs/p96.md
 * "Pointer"). Moves the pointer by input events (input.device IND_WRITEEVENT 11, as bench/hwprobe/speed.c: devices/
 * inputevent.h ie_Class +4, ie_SubClass +5, ie_Code +6, ie_Qualifier +8, ie_X/ie_Y or ie_EventAddress +10;
 * IECLASS_NEWPOINTERPOS $13 with IESUBCLASS_PIXEL 1 and struct IEPointerPixel: screen, x, y; IECLASS_RAWMOUSE 2) and
 * logs through the debug console (RTGINFO[8]/[9]) where the Workbench screen has it (struct Screen MouseY +16, MouseX
 * +18), each time waiting 3 s for the test's screendump:
 * - "[p96ptr] at <i> <x> <y>": the pointer put at nine places, the edges and corners among them;
 * - "[p96ptr] busy <x> <y>": a window of its own active with the busy pointer (SetWindowPointerA WA_BusyPointer:
 *   another image); "[p96ptr] drag" ... "[p96ptr] dragged <x> <y>": the normal pointer again and the window dragged by
 *   its title bar, 80 moves of 2, 1 pixels with the button held, one each 20 ms (the window's frame drawn under the
 *   pointer at each); "[p96ptr] closed <x> <y>" after the window closed;
 * - "[p96ptr] moving" ... "[p96ptr] moved": 400 relative moves of 3, 2 pixels, one each 20 ms, in a zigzag around
 *   the middle of the screen (the test's screendumps meanwhile);
 * then "[p96ptr] done". When the Workbench is not on Mac.card (its mode not the card's, $50001000, p96/card.c DISPLAY_ID:
 * at 24 bits the test volume's Workbench is a chip set screen), all this on a screen of its own on the card, at the
 * card's depth (24 bits for the 32-bit frame buffer), filled with squares of 20 x 20 pixels in pens 0 to 3 (a background
 * that shows a rectangle put back wrong). Run it from S:User-Startup. Built by "make p96ptr" (bench/), position independent, one hunk.
 * LVOs: exec OpenLibrary -552, OpenDevice -444, CloseDevice -450, DoIO -456, CreateMsgPort -666, DeleteMsgPort -672;
 * intuition LockPubScreen -510, UnlockPubScreen -516, OpenWindowTagList -606, CloseWindow -72, SetWindowPointerA
 * -816, OpenScreenTagList -612, CloseScreen -66; graphics GetVPModeID -792, NextDisplayInfo -732, SetAPen -342, RectFill
 * -306 (struct Screen RastPort +84) (struct Screen ViewPort +44); dos Delay -198
 * (SDK 54.25 pragmas). Tags (intuition/intuition.h): WA_Left $80000064, WA_Top $80000065,
 * WA_Width $80000066, WA_Height $80000067, WA_Title $8000006E, WA_CustomScreen $80000070, WA_DragBar $80000082, WA_Activate $80000089,
 * WA_BusyPointer $80000098; SA_Depth $80000025, SA_Title $80000028, SA_DisplayID $80000032 (intuition/screens.h). */
typedef unsigned int u32;
typedef unsigned short u16;
typedef unsigned char u8;
#define RTGINFO ((volatile u32 *)0x00F7F100)
static void say(const char *s) { if (RTGINFO[8]) ((void (*)(const char *))RTGINFO[8])(s); }
static void hx(u32 v) { if (RTGINFO[9]) ((void (*)(u32, int))RTGINFO[9])(v, 8); }
static u32 call4(u32 base, int lvo, u32 d0, u32 d1, u32 d2, u32 d3, u32 a0, u32 a1)
{
	register u32 r0 __asm__("d0") = d0;
	register u32 r1 __asm__("d1") = d1;
	register u32 r2 __asm__("d2") = d2;
	register u32 r3 __asm__("d3") = d3;
	register u32 ra0 __asm__("a0") = a0;
	register u32 ra1 __asm__("a1") = a1;
	register u32 a6 __asm__("a6") = base;
	__asm__ volatile("jsr %c8(%%a6)" : "+d"(r0), "+d"(r1), "+d"(r2), "+d"(r3), "+a"(ra0), "+a"(ra1) : "a"(a6), "i"(0), "i"(lvo) : "memory", "cc");
	return r0;
}
#define call(b, l, d0, d1, a0, a1) call4(b, l, d0, d1, 0, 0, a0, a1)
static u32 exec, intui, dos, scr, io[12];
static u8 ev[24];
static u32 ppix[2];
static void send(u8 cls, u8 sub, u16 code, u16 qual, u32 xy)
{
	u32 i;
	for (i = 0; i < 24; i++) ev[i] = 0;
	ev[4] = cls; ev[5] = sub; *(u16 *)(ev + 6) = code; *(u16 *)(ev + 8) = qual; *(u32 *)(ev + 10) = xy;
	*(u16 *)((u8 *)io + 28) = 11; *(u32 *)((u8 *)io + 36) = 22; *(u32 *)((u8 *)io + 40) = (u32)ev;
	call(exec, -456, 0, 0, 0, (u32)io);
}
static void ptr_at(int x, int y) { ppix[0] = scr; ppix[1] = ((u32)(u16)x << 16) | (u16)y; send(0x13, 1, 0xFF, 0, (u32)ppix); }
static void ptr_rel(int dx, int dy, int btn) { send(2, 0, 0xFF, (u16)(0x8000 | (btn ? 0x4000 : 0)), ((u32)(u16)dx << 16) | (u16)dy); }
static void button(int down) { send(2, 0, down ? 0x68 : 0xE8, (u16)(0x8000 | (down ? 0x4000 : 0)), 0); }
static void delay(u32 t) { call(dos, -198, 0, t, 0, 0); }
static void where(const char *what)
{
	say(what); hx(*(volatile short *)(scr + 18)); say(" "); hx(*(volatile short *)(scr + 16)); say("\n");
}
__attribute__((section(".text.entry"))) int _start(void)
{
	static const char in[] = "intuition.library", dn[] = "dos.library", inp[] = "input.device", wbn[] = "Workbench", title[] = "p96ptr";
	static const char gn[] = "graphics.library";
	static u32 wtags[] = { 0x80000064, 120, 0x80000065, 100, 0x80000066, 260, 0x80000067, 140, 0x8000006E, 0,
	                       0x80000082, 1, 0x80000089, 1, 0, 0, 0, 0 };
	static u32 stags[] = { 0x80000032, 0x50001000, 0x80000025, 8, 0x80000028, 0, 0, 0 };
	static u32 btags[] = { 0x80000098, 1, 0, 0 };
	u32 port, w, h, i, win, gfx, wb, own = 0;
	static char at[] = "[p96ptr] at 0 ";
	exec = *(volatile u32 *)4;
	intui = call(exec, -552, 39, 0, 0, (u32)in);
	dos = call(exec, -552, 0, 0, 0, (u32)dn);
	if (!intui || !dos) { say("[p96ptr] not run (libraries)\n"); return 0; }
	gfx = call(exec, -552, 39, 0, 0, (u32)gn);
	scr = wb = call(intui, -510, 0, 0, (u32)wbn, 0);
	if (gfx && wb && call(gfx, -792, 0, 0, wb + 44, 0) != 0x50001000) {
		stags[3] = RTGINFO[5] == 8 ? 8 : RTGINFO[5] == 16 ? 15 : 24;
		stags[5] = (u32)title;
		{	/* the modes of the display database (NextDisplayInfo) on Mac.card ($5000xxxx), each tried at that depth */
			u32 id = 0xFFFFFFFF;
			while (!own && (id = call(gfx, -732, id, 0, 0, 0)) != 0xFFFFFFFF) {
				if ((id >> 16) != 0x5000) continue;
				stags[1] = id;
				own = call(intui, -612, 0, 0, 0, (u32)stags);
				say("[p96ptr] mode "); hx(id); say(own ? " opened\n" : " not opened\n");
			}
		}
		scr = own;
		if (own) {
			u32 x, y, sw = *(volatile u16 *)(own + 12), sh = *(volatile u16 *)(own + 14);
			for (y = 0; y < sh; y += 20)
				for (x = 0; x < sw; x += 20) {
					call(gfx, -342, (x / 20 + y / 20) & 3, 0, 0, own + 84);
					call4(gfx, -306, x, y, x + 19 < sw ? x + 19 : sw - 1, y + 19 < sh ? y + 19 : sh - 1, 0, own + 84);
				}
		}
		wtags[14] = 0x80000070; wtags[15] = own;
	}
	port = call(exec, -666, 0, 0, 0, 0);
	if (!scr || !port) { say("[p96ptr] not run (screen or port)\n"); return 0; }
	((u8 *)io)[8] = 5; *(u32 *)((u8 *)io + 14) = port; *(u16 *)((u8 *)io + 18) = 48;
	if (call(exec, -444, 0, 0, (u32)inp, (u32)io)) { say("[p96ptr] not run (input.device)\n"); return 0; }
	w = *(volatile u16 *)(scr + 12); h = *(volatile u16 *)(scr + 14);
	say(own ? "[p96ptr] start, own screen " : "[p96ptr] start, screen "); hx(w); say(" "); hx(h); say(" depth "); hx(RTGINFO[5]); say(" sprite block "); hx(RTGINFO[17]); say("\n");
	{
		/* x and y in 1/12 of the width and height less 1/12 (-1: the last pixel), and pixels added */
		static const signed char fx[9] = { 3, 6, 0, 0, 12, 12, 4, 6, 9 }, ax[9] = { 0, 0, 5, 0, -4, -1, 0, 1, 0 };
		static const signed char fy[9] = { 3, 6, 0, 0, 12, 4, 12, 6, 9 }, ay[9] = { 0, 0, 30, 0, -4, 0, -1, 1, 0 };
		for (i = 0; i < 9; i++) {
			ptr_at((int)w * fx[i] / 12 + ax[i], (int)h * fy[i] / 12 + ay[i]);
			delay(25);
			at[12] = (char)('0' + i);
			where(at);
			delay(150);
		}
	}
	wtags[9] = (u32)title;
	win = call(intui, -606, 0, 0, 0, (u32)wtags);
	if (win) {
		delay(50);
		call(intui, -816, 0, 0, win, (u32)btags);
		ptr_at(200, 150);
		delay(50);
		where("[p96ptr] busy ");
		delay(150);
		btags[1] = 0;
		call(intui, -816, 0, 0, win, (u32)btags);
		ptr_at(200, 104);
		delay(25);
		say("[p96ptr] drag\n");
		delay(50);
		button(1);
		for (i = 0; i < 80; i++) { ptr_rel(2, 1, 1); delay(1); }
		button(0);
		delay(25);
		where("[p96ptr] dragged ");
		delay(150);
		call(intui, -72, 0, 0, win, 0);
		ptr_at(420, 330);
		delay(50);
		where("[p96ptr] closed ");
		delay(150);
	} else say("[p96ptr] no window\n");
	ptr_at((int)w / 2 - 60, (int)h / 2 - 40);
	delay(25);
	say("[p96ptr] moving\n");
	for (i = 0; i < 400; i++) {
		ptr_rel((i / 40) & 1 ? -3 : 3, (i / 20) & 1 ? -2 : 2, 0);
		delay(1);
	}
	where("[p96ptr] moved ");
	call(exec, -450, 0, 0, 0, (u32)io);
	call(exec, -672, 0, 0, port, 0);
	if (own) call(intui, -66, 0, 0, own, 0);
	if (wb) call(intui, -516, 0, 0, 0, wb);
	say("[p96ptr] done\n");
	return 0;
}
