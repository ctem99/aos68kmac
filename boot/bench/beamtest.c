/* beamtest: the programmable beam (cart/vecs.c beam_set; HRM hard_c "New BEAMCON0 Register", "Multi-Sync and
 * Bi-Sync Monitors"). After 5 s (the Workbench up), LoadView(NULL), Forbid, VERTB and COPER off in INTENA (polled;
 * graphics' vertical blank server, which writes VTOTAL every frame, does not run), the copper DMA on. Each phase sets
 * the beam registers and samples the beam (measure: CIA-B TOD, which counts one per line, the line from VPOSR and
 * VHPOSR, INTREQR) for 2-4 s of timer.device's E-clock (ReadEClock) from the second new frame on, and prints
 * "[beamtest] <phase>: E-clock E of Q Hz, lines T in N new frames, VERTB V, highest line M". Phases:
 *   pal     BEAMCON0 $0020: 313 lines (a long field: VPOSR LOF set, as graphics keeps it without LACE; cart/vecs.c
 *           beam_set)
 *   ms      the 3.1 Multiscan driver's totals ([V40] workbench/monitors/multiscan.h, kickstart/graphics/
 *           monitor.h:105-106): BEAMCON0 $1B88, HTOTAL 113 (VGA_COLORCLOCKS), VTOTAL 524 (VGA_TOTAL_ROWS): 525
 *           lines of 114 colour clocks; with a copper list that waits past line 255 (WAIT $FF,$DF) for line $40
 *           there (line 320) and moves $8010 to INTREQ (COPER): "[beamtest] copper: COPER at line 320 X times,
 *           elsewhere Y, across frames Z" (raised between two samples of one frame below and from line 320; in a
 *           frame elsewhere; or not placed, a new frame between the samples)
 *   aa      the driver's AA totals (multiscan.h AATOTCLKS 121, AATOTROWS 505): 506 lines of 122 colour clocks
 *   v10     VTOTAL 1100: 1101 lines, V10 set past line 1023
 *   hires480  the renderer over a programmed frame (cart/vecs.c vecs_render, MAXLN; the row mapping): BEAMCON0 $1B88,
 *           HTOTAL 226 (a PAL line's 227 colour clocks, which a hires line of 640 pixels needs), VTOTAL 524: 525 lines;
 *           a copper list that shows 2 hires planes of 640 x 480 from line 20 (DIWHIGH $2100: the stop at line 500)
 *           with a test pattern (pattern, below); sprites off. After 10 new frames "[beamtest] hires480: shown, highest
 *           line M", then the left mouse button (CIA-A PRA bit 6) pressed and let go, or 60 s of E-clock:
 *           "[beamtest] hires480: button" or "...: no button" (tests/run.py takes the Mac screen in between)
 *   hires400  the same with the stop at line 420 (DIWSTOP $A4C1): 400 lines, shown 1:1 in the middle of 480 rows
 *   ntsc    BEAMCON0 $0000 (PAL bit clear): 263 lines (a long field; hard_2 "Vertical Beam Position": 262, 263)
 *   lace    the same with BPLCON0 LACE: 263 (a long field; the port's VPOSR LOF stays set off VBR 0)
 *   back    BEAMCON0 $0020, HTOTAL, VTOTAL, BPLCON0 and the copper list as they were: 313 lines
 * Then BEAMCON0, DMACON, INTENA as found, Permit, the old View, "[beamtest] done".
 * Before those, the beam the system itself sets, measured as found (no register written; VERTB taken by graphics'
 * vertical blank server as always), each with "[beamtest] <phase>: monitor <name of the View's MonitorSpec>,
 * BeamCon0 $xxxx" first:
 *   wb      the Workbench as it comes up (the test volume: on the Mac.card, so the View's monitor is the one
 *           rtg.library made for the card's mode)
 *   chip    a screen of the default monitor in front (OpenScreenTagList, SA_DisplayID HIRES_KEY), closed after
 * tests/run.py test beam checks the figures. Built by "make beamtest", one hunk. */
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;

#define CUST(o) (*(volatile u16 *)(0xDFF000 + (o)))
#define CUSTL(o) (*(volatile u32 *)(0xDFF000 + (o)))
#define CIAB(o) (*(volatile u8 *)(0xBFD000 + (o)))
#define CIAA_PRA (*(volatile u8 *)0xBFE001)
#define RTGINFO ((volatile u32 *)0x00F7F100)
static void say(const char *s) { if (RTGINFO[8]) ((void (*)(const char *))RTGINFO[8])(s); }

/* Library calls: a6 is saved and loaded inside the asm. With a6 bound as a register variable, GCC 16.2 used a6 as
 * measure()'s frame pointer as well and addressed the frame through the library base after loading it (objdump of
 * the build of 2026-12-11): ReadEClock then wrote below timer.device's base. */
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
#define open_lib(e, n, v)    ((void *)lib(e, -552, v, 0, 0, (void *)(n)))
#define close_lib(e, l)      lib(e, -414, 0, 0, 0, l)
#define alloc_mem(e, n, f)   ((void *)lib(e, -198, n, f, 0, 0))
#define free_mem(e, p, n)    lib(e, -210, n, 0, 0, p)
#define exec_call(e, lvo)    lib(e, lvo, 0, 0, 0, 0)            /* Forbid -132, Permit -138 */
#define open_dev(e, n, u, io) lib(e, -444, u, 0, (void *)(n), io)
#define close_dev(e, io)     lib(e, -450, 0, 0, 0, io)
#define load_view(g, v)      lib(g, -222, 0, 0, 0, v)
#define wait_tof(g)          lib(g, -270, 0, 0, 0, 0)
#define dos_delay(d, t)      lib(d, -198, 0, t, 0, 0)
static void *timer_base;
static u32 eclock(u32 *freq)                             /* timer.device ReadEClock (-60): the low long */
{
	u32 ev[2], f = lib(timer_base, -60, 0, 0, ev, 0);
	if (freq) *freq = f;
	return ev[1];
}

static __attribute__((noinline)) char *dec(char *p, u32 v)
{
	char t[12];
	int n = 0;
	do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
	while (n) *p++ = t[--n];
	return p;
}
static __attribute__((noinline)) char *str(char *p, const char *s) { while (*s) *p++ = *s++; return p; }
static __attribute__((noinline)) char *hex4(char *p, u32 v)
{
	int i;
	for (i = 12; i >= 0; i -= 4) *p++ = "0123456789ABCDEF"[(v >> i) & 15];
	return p;
}

/* the beam's line: V10-V8 from VPOSR, V7-V0 from VHPOSR (read as one long) */
static u32 vline(void) { u32 l = CUSTL(0x004); return ((l >> 16) & 7) << 8 | ((l >> 8) & 0xFF); }
/* CIA-B TOD read HI, MID, LO: reading HI latches all three until LO is read (8520; HRM appendix F; cart/vecs.c) */
static u32 tod_b(void)
{
	u32 h = CIAB(0xA00), m = CIAB(0x900), l = CIAB(0x800);
	return h << 16 | m << 8 | l;
}
/* A sample: TOD-B, the line (a), INTREQR, the line again (v). A read of the custom page traps and gives the line as
 * the beam stands, and carries out the copper's moves up to it (cart/chip.c, vecs.c beam_live); CIA-B TOD moves at
 * the tick. A new frame: the line lower than the sample before. COPER first seen in a sample was raised by one of
 * the reads from the sample before's INTREQR read on, so at a line from that sample's a to this one's v. */
struct smp { u32 t, a, ir, v; };
static void sample(struct smp *s) { s->t = tod_b(); s->a = vline(); s->ir = CUST(0x01E); s->v = vline(); }
static u32 found;                                        /* measuring the beam as found: INTREQ left to the system */
static u32 cop_in, cop_out, cop_x;                        /* COPER: raised between lines below and from 320 of one frame;
                                                           * elsewhere in one frame; across frames (not placed) */
/* secs seconds of E-clock from the second new frame on; L: the lines a frame should have. Run under qemu -icount
 * (tests/run.py test beam), so no host load holds a tick back. The E-clock is read in the middle of a frame (the first
 * sample at line L / 2 or later), each time with the sample just taken: the virtual CIAs count nothing while the
 * cartridge draws, which it does at the start of a frame here (no bitplanes: the render waits for no display line),
 * and catch up in the ticks after (vecs.c cia_count). */
static void measure(const char *name, u32 secs, u32 L)
{
	struct smp a, s, z, m;
	u32 e0, e1 = 0, q = 0, top = 0, vb = 0, n = 0, nm = 0, mid;
	char b[200], *p = b;
	sample(&a);
	while (n < 2) { sample(&s); if (s.v < a.v) n++; a = s; }            /* past the frame the registers changed in */
	do sample(&a); while (a.v < L / 2);
	e1 = e0 = eclock(&q);
	if (!found) CUST(0x09C) = 0x0030;
	z = m = a; n = 0; mid = 1;
	do {
		sample(&s);
		if (s.v > top) top = s.v;
		if (s.v < z.v) { n++; mid = 0; }
		if (found) ;
		else if (s.ir & 0x0010) {
			CUST(0x09C) = 0x0010;
			if (s.v < z.v) cop_x++;
			else if (z.a < 320 && s.v >= 320) cop_in++;
			else cop_out++;
		}
		if (!found && (s.ir & 0x0020)) { CUST(0x09C) = 0x0020; vb++; }
		if (!mid && s.v >= L / 2) { e1 = eclock(0); m = s; nm = n; mid = 1; }   /* once a frame: ReadEClock runs Disable()d */
		z = s;
	} while (e1 - e0 < secs * q);
	p = str(p, "[beamtest] "); p = str(p, name); p = str(p, ": E-clock "); p = dec(p, e1 - e0); p = str(p, " of "); p = dec(p, q);
	p = str(p, " Hz, lines "); p = dec(p, (m.t - a.t) & 0xFFFFFF); p = str(p, " in "); p = dec(p, nm);
	p = str(p, " new frames, VERTB "); p = dec(p, vb); p = str(p, ", highest line "); p = dec(p, top); p = str(p, "\n"); *p = 0;
	say(b);
}

/* "[beamtest] <name>: monitor <ms_Node.xln_Name>, BeamCon0 $xxxx": the MonitorSpec of graphics' View (gb_ActiView
 * +34; its ViewExtra by GfxLookUp, -702; ViewExtra.Monitor +28; MonitorSpec name +10, BeamCon0 +40: offsets of the
 * NDK v40 headers) */
static void say_monitor(void *gfx, const char *name)
{
	u8 *v = *(u8 **)((u8 *)gfx + 34), *ve = 0, *ms = 0;
	char b[120], *p;
	const char *mn = "(none)";
	if (v && (*(u16 *)(v + 16) & 0x1000)) ve = (u8 *)lib(gfx, -702, 0, 0, v, 0);   /* Modes EXTEND_VSTRUCT */
	if (ve) ms = *(u8 **)(ve + 28);
	if (ms && *(char **)(ms + 10)) mn = *(char **)(ms + 10);
	p = str(str(str(b, "[beamtest] "), name), ": monitor ");
	p = str(p, mn); p = hex4(str(p, ", BeamCon0 $"), ms ? *(u16 *)(ms + 40) : 0xFFFF);
	p = str(p, "\n"); *p = 0; say(b);
}
/* The 480-line frame's planes (80 bytes x 480 rows each; colours 0 black, 1 red, 2 blue, 3 white): plane 0 on every
 * odd row (red and black lines in turn: a row drawn twice or left out breaks them), plane 1 a checkerboard of 64 x 64
 * pixels (its squares change every 64 rows, so each row's place shows), rows 0 and 479 and the first and last pixel of
 * each row white. A Mac screen of 480 rows shows the 480 lines 1:1. */
#define PL_ROW 80
#define PL_ROWS 480
#define PL_SZ (PL_ROW * PL_ROWS)
static void pattern(u8 *p0)
{
	u8 *p1 = p0 + PL_SZ;
	u32 x, y;
	for (y = 0; y < PL_ROWS; y++)
		for (x = 0; x < PL_ROW; x++) {
			u8 a = (y & 1) ? 0xFF : 0x00, b = (((x >> 3) ^ (y >> 6)) & 1) ? 0xFF : 0x00;
			if (y == 0 || y == PL_ROWS - 1) a = b = 0xFF;
			if (x == 0) { a |= 0x80; b |= 0x80; }
			if (x == PL_ROW - 1) { a |= 0x01; b |= 0x01; }
			p0[y * PL_ROW + x] = a; p1[y * PL_ROW + x] = b;
		}
}
/* the frame shown: 10 new frames (the renderer has drawn it), "shown" with the highest line seen, then the left mouse
 * button down and up again within 60 s of E-clock each */
static void show(const char *name)
{
	struct smp a, s;
	u32 n = 0, top = 0, q, e0, ok = 1;
	char b[100], *p;
	sample(&a);
	while (n < 10) { sample(&s); if (s.v > top) top = s.v; if (s.v < a.v) n++; a = s; }
	p = str(str(str(b, "[beamtest] "), name), ": shown, highest line "); p = dec(p, top); p = str(p, "\n"); *p = 0; say(b);
	e0 = eclock(&q);
	while ((CIAA_PRA & 0x40) && ok) ok = eclock(0) - e0 < 60 * q;
	e0 = eclock(0);
	while (!(CIAA_PRA & 0x40) && ok) ok = eclock(0) - e0 < 60 * q;
	p = str(str(str(b, "[beamtest] "), name), ok ? ": button\n" : ": no button\n"); *p = 0; say(b);
}

/* the beam as the system set it: under Forbid (no task changes the display), interrupts on */
static void measure_found(void *exec, void *gfx, const char *name, u32 secs, u32 L)
{
	say_monitor(gfx, name);
	found = 1;
	exec_call(exec, -132);                                /* Forbid */
	measure(name, secs, L);
	exec_call(exec, -138);                                /* Permit */
	found = 0;
}

__attribute__((section(".text.entry"))) int _start(void)
{
	void *exec = *(void **)4, *gfx, *dos, *oldview, *ib, *scr;
	u32 tags[] = { 0x80000032, 0x8000, 0x80000023, 640, 0x80000024, 256, 0x80000025, 1, 0 };  /* SA_DisplayID HIRES_KEY,
	                                                       * SA_Width, SA_Height, SA_Depth (intuition/screens.h), TAG_DONE */
	u32 tio[10] = { 0 };                                  /* struct timerequest (40 bytes) */
	u16 *cop, *c, intena, dmacon, bc, ht, vt, con0;
	u8 *pl;
	char b[96], *p;
	gfx = open_lib(exec, "graphics.library", 39);
	dos = open_lib(exec, "dos.library", 36);
	ib = open_lib(exec, "intuition.library", 39);
	if (!gfx || !dos || !ib) return 20;
	dos_delay(dos, 5 * 50);                               /* the Workbench up first (IPrefs, LoadWB) */
	if (open_dev(exec, "timer.device", 2, tio)) { close_lib(exec, gfx); return 20; }   /* UNIT_ECLOCK */
	timer_base = (void *)tio[5];                          /* io_Device */
	cop = alloc_mem(exec, 64, 0x10002);                   /* MEMF_CHIP | MEMF_CLEAR */
	if (!cop) { close_dev(exec, tio); close_lib(exec, gfx); return 20; }
	c = cop;
	*c++ = 0x100; *c++ = 0x0200; *c++ = 0x180; *c++ = 0x0000;
	*c++ = 0xFFDF; *c++ = 0xFFFE;                         /* late on line 255: the next WAIT counts from 256 */
	*c++ = 0x4007; *c++ = 0xFFFE;                         /* line $140 = 320, past PAL's 313 */
	*c++ = 0x09C; *c++ = 0x8010;                          /* INTREQ: COPER */
	*c++ = 0xFFFF; *c++ = 0xFFFE;
	bc = CUST(0x1DC); ht = CUST(0x1C0); vt = CUST(0x1C8); con0 = CUST(0x100);   /* the port's cells hold them */
	p = hex4(str(b, "[beamtest] start: BEAMCON0 $"), bc);
	p = hex4(str(p, ", DisplayFlags $"), *(u16 *)((u8 *)gfx + 206));       /* gb_DisplayFlags: PAL 4, NTSC 1, GENLOC 2 */
	p = hex4(str(p, ", system_bplcon0 $"), *(u16 *)((u8 *)gfx + 164));     /* gb_system_bplcon0: ERSY 2, GAUD $100 */
	p = str(p, "\n"); *p = 0; say(b);
	measure_found(exec, gfx, "wb", 3, 263);
	scr = (void *)lib(ib, -612, 0, 0, 0, tags);           /* OpenScreenTagList: in front */
	if (scr) {
		wait_tof(gfx); wait_tof(gfx); wait_tof(gfx);
		measure_found(exec, gfx, "chip", 3, 313);
		lib(ib, -66, 0, 0, scr, 0);                       /* CloseScreen */
		wait_tof(gfx); wait_tof(gfx);
	} else say("[beamtest] chip: no screen\n");
	bc = CUST(0x1DC);
	oldview = *(void **)((u8 *)gfx + 34);                 /* gb_ActiView */
	load_view(gfx, 0);
	wait_tof(gfx); wait_tof(gfx);
	exec_call(exec, -132);                                /* Forbid */
	intena = CUST(0x01C); dmacon = CUST(0x002);
	CUST(0x09A) = 0x0030;                                 /* VERTB and COPER off: polled */
	CUST(0x096) = 0x8280;                                 /* DMAEN, COPEN: the copper on, whatever the display had */
	CUST(0x1DC) = 0x0020;                                 /* PAL (what LoadView left may differ: a View's monitor) */
	measure("pal", 4, 313);
	CUSTL(0x080) = (u32)cop; CUST(0x088) = 0;
	CUST(0x1C0) = 113; CUST(0x1C8) = 524; CUST(0x1DC) = 0x1B88;
	cop_in = cop_out = cop_x = 0;
	measure("ms", 4, 525);
	p = str(b, "[beamtest] copper: COPER at line 320 "); p = dec(p, cop_in); p = str(p, " times, elsewhere "); p = dec(p, cop_out);
	p = str(p, ", across frames "); p = dec(p, cop_x); p = str(p, "\n"); *p = 0; say(b);
	CUST(0x1C0) = 121; CUST(0x1C8) = 505; CUST(0x1DC) = 0x1B88;
	measure("aa", 4, 506);
	CUST(0x1C0) = 113; CUST(0x1C8) = 1100; CUST(0x1DC) = 0x1B88;
	measure("v10", 3, 1101);
	pl = alloc_mem(exec, 2 * PL_SZ + 128, 0x10002);       /* MEMF_CHIP | MEMF_CLEAR: the planes, the copper list */
	if (pl) {
		u32 p0 = (u32)pl, p1 = p0 + PL_SZ, i;
		u16 *stop;
		pattern(pl);
		c = (u16 *)(pl + 2 * PL_SZ);
		*c++ = 0x100; *c++ = 0xA200;                      /* BPLCON0: HIRES, 2 planes, COLOR */
		*c++ = 0x102; *c++ = 0; *c++ = 0x104; *c++ = 0; *c++ = 0x1FC; *c++ = 0;   /* BPLCON1, BPLCON2, FMODE */
		*c++ = 0x08E; *c++ = 0x1481;                      /* DIWSTRT: line 20, H $81 */
		*c++ = 0x090; stop = c; *c++ = 0xF4C1;            /* DIWSTOP: line $F4 + 256 (DIWHIGH) = 500, H $1C1 */
		*c++ = 0x1E4; *c++ = 0x2100;                      /* DIWHIGH: stop V8 (bit 8) and H8 (bit 13), start V8 clear */
		*c++ = 0x092; *c++ = 0x003C; *c++ = 0x094; *c++ = 0x00D0;   /* DDFSTRT, DDFSTOP: hires 640 */
		*c++ = 0x108; *c++ = 0; *c++ = 0x10A; *c++ = 0;
		*c++ = 0x0E0; *c++ = (u16)(p0 >> 16); *c++ = 0x0E2; *c++ = (u16)p0;
		*c++ = 0x0E4; *c++ = (u16)(p1 >> 16); *c++ = 0x0E6; *c++ = (u16)p1;
		*c++ = 0x180; *c++ = 0x000; *c++ = 0x182; *c++ = 0xF00; *c++ = 0x184; *c++ = 0x00F; *c++ = 0x186; *c++ = 0xFFF;
		for (i = 0; i < 8; i++) { *c++ = (u16)(0x142 + 8 * i); *c++ = 0; }   /* SPRxCTL: no sprite armed */
		*c++ = 0xFFFF; *c++ = 0xFFFE;
		CUSTL(0x080) = (u32)(pl + 2 * PL_SZ); CUST(0x088) = 0;
		CUST(0x096) = 0x0020; CUST(0x096) = 0x8100;      /* sprite DMA off, bitplane DMA on */
		CUST(0x1C0) = 226; CUST(0x1C8) = 524; CUST(0x1DC) = 0x1B88;
		show("hires480");
		*stop = 0xA4C1;                                   /* line $A4 + 256 = 420: 400 lines */
		show("hires400");
		CUSTL(0x080) = (u32)cop; CUST(0x088) = 0;
		CUST(0x096) = (u16)(0x8000 | (dmacon & 0x0120)); CUST(0x096) = (u16)(0x0120 & ~dmacon);   /* as found */
	} else say("[beamtest] hires480: no memory\n");
	CUST(0x1DC) = 0x0000;
	measure("ntsc", 4, 263);
	CUST(0x100) = (u16)(con0 | 0x0004);
	measure("lace", 4, 263);
	CUST(0x100) = con0;
	CUST(0x1C0) = ht; CUST(0x1C8) = vt; CUST(0x1DC) = 0x0020;
	CUSTL(0x080) = *(u32 *)((u8 *)gfx + 38); CUST(0x088) = 0;    /* gb_copinit */
	measure("back", 2, 313);
	CUST(0x1DC) = bc;                                     /* as found */
	CUST(0x096) = (u16)(0x0280 & ~dmacon);
	CUST(0x09C) = 0x0030;
	CUST(0x09A) = (u16)(0x8000 | (intena & 0x0030));
	exec_call(exec, -138);                                /* Permit */
	load_view(gfx, oldview);
	wait_tof(gfx); wait_tof(gfx);
	free_mem(exec, cop, 64);
	if (pl) free_mem(exec, pl, 2 * PL_SZ + 128);
	close_dev(exec, tio);
	close_lib(exec, dos);
	close_lib(exec, ib);
	close_lib(exec, gfx);
	say("[beamtest] done\n");
	return 0;
}
