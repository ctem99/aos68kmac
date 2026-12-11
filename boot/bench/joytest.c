/* joytest: game pad layer test (cart/adb.c). Prints to the cartridge's serial console (RTGINFO[8]
 * puts_, RTGINFO[9] hex at $F7F100, cart/vecs.c) every change of lowlevel.library ReadJoyPort(1),
 * JOY1DAT ($DFF00C), CIA-A PRA ($BFE001) and POTINP ($DFF016), polling every 20 ms for 240 s;
 * ReadJoyPort(0) once at the start. Each poll also reads the CD32 pad on port 2 through its serial
 * protocol, as lowlevel.library ReadJoyPort does (3.1 source v40_src/kickstart/lowlevel/a/
 * readjoyport.asm 454-512, port 1: clock CIA-A PRA bit 7, pin 5 through potgo.resource WritePotgo
 * with OUTRX/DATRX $3000, data POTINP DATRY $4000), and prints every change of the nine bits
 * ("pad", as that code collects them in d3: bit 8 the first read, a bit set for a line read low;
 * blue $100, red $80, yellow $40, green $20, forward $10, reverse $08, play $04, then the two ID
 * bits: $02 clear and $01 set for a pad). lowlevel.library's ReadJoyPort(1) holds the pot bits
 * (AllocPotBits at its first call); WritePotgo writes whatever it is given.
 * Run it from S:User-Startup with "Run >NIL: joytest".
 * Built by "make joytest" (bench/), position independent, one hunk, no relocations. */
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;

#define RTGINFO ((volatile u32 *)0x00F7F100)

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
static void delay(void *dos, u32 ticks)
{
	register void *a6 __asm__("a6") = dos;
	register u32 d1 __asm__("d1") = ticks;
	__asm__ volatile("jsr -198(%%a6)" : "+d"(d1) : "a"(a6) : "d0", "a0", "a1", "memory", "cc");
}
static u32 read_joy_port(void *ll, u32 port)
{
	register void *a6 __asm__("a6") = ll;
	register u32 d0 __asm__("d0") = port;
	__asm__ volatile("jsr -30(%%a6)" : "+d"(d0) : "a"(a6) : "d1", "a0", "a1", "memory", "cc");
	return d0;
}
static void *open_res(void *exec, const char *name)
{
	register void *a6 __asm__("a6") = exec;
	register const char *a1 __asm__("a1") = name;
	register u32 d0 __asm__("d0");
	__asm__ volatile("jsr -498(%%a6)" : "=d"(d0), "+a"(a1) : "a"(a6) : "d1", "a0", "memory", "cc");
	return (void *)d0;
}
static void write_potgo(void *potgo, u32 word, u32 mask)
{
	register void *a6 __asm__("a6") = potgo;
	register u32 d0 __asm__("d0") = word;
	register u32 d1 __asm__("d1") = mask;
	__asm__ volatile("jsr -18(%%a6)" : "+d"(d0), "+d"(d1) : "a"(a6) : "a0", "a1", "memory", "cc");
}
/* the pad's nine bits, read as readjoyport.asm RJP_Clock_Game_Ctlr does for port 1 */
static u32 read_pad(void *potgo)
{
	volatile u8 *pra = (volatile u8 *)0xBFE001, *ddra = (volatile u8 *)0xBFE201;
	volatile u16 *potinp = (volatile u16 *)0xDFF016;
	u32 d3 = 0;
	int n;
	__asm__ volatile("bset #7,(%0)" :: "a"(ddra) : "memory", "cc");    /* fire line an output */
	__asm__ volatile("bclr #7,(%0)" :: "a"(pra) : "memory", "cc");     /* clock low */
	write_potgo(potgo, 0x2000, 0x3000);                                   /* pin 5 driven low */
	for (n = 8; n >= 0; n--) {
		u16 d2 = *potinp;
		__asm__ volatile("bset #7,(%0)\n\tbclr #7,(%0)" :: "a"(pra) : "memory", "cc");   /* clock high, low */
		if (!(d2 & 0x4000)) d3 |= 1u << n;                               /* active low */
	}
	write_potgo(potgo, 0x3000, 0x3000);                                   /* pin 5 driven high */
	__asm__ volatile("bclr #7,(%0)" :: "a"(ddra) : "memory", "cc");    /* fire line an input again */
	return d3 & 0x1FF;
}
static void say(const char *s) { if (RTGINFO[8]) ((void (*)(const char *))RTGINFO[8])(s); }
static void hx(u32 v, int n) { if (RTGINFO[9]) ((void (*)(u32, int))RTGINFO[9])(v, n); }

int _start(void)
{
	void *exec = *(void **)4, *dos = open_lib(exec, "dos.library", 36), *ll = open_lib(exec, "lowlevel.library", 40);
	void *potgo = open_res(exec, "potgo.resource");
	u32 i, last_r = 0xFFFFFFFF, last_j = 0x10000, last_p = 0x100, last_o = 0x10000, last_pad = 0x10000;
	say("[joytest] start, lowlevel.library "); hx((u32)ll, 8);
	if (ll) { say(" ReadJoyPort(0) "); hx(read_joy_port(ll, 0), 8); }
	say("\n");
	for (i = 0; dos && i < 12000; i++) {
		u32 r = ll ? read_joy_port(ll, 1) : 0, j = *(volatile u16 *)0xDFF00C, p = *(volatile u8 *)0xBFE001 & 0xC0, o = *(volatile u16 *)0xDFF016 & 0x5500;
		if (r != last_r || j != last_j || p != last_p || o != last_o) {
			say("[joytest] t "); hx(i, 4); say(" ReadJoyPort(1) "); hx(r, 8); say(" JOY1DAT "); hx(j, 4);
			say(" PRA "); hx(p, 2); say(" POTINP "); hx(o, 4); say("\n");
			last_r = r; last_j = j; last_p = p; last_o = o;
		}
		if (potgo) {
			u32 pad = read_pad(potgo);
			if (pad != last_pad) { say("[joytest] t "); hx(i, 4); say(" pad "); hx(pad, 3); say("\n"); last_pad = pad; }
		}
		delay(dos, 1);
	}
	say("[joytest] end\n");
	if (ll) close_lib(exec, ll);
	if (dos) close_lib(exec, dos);
	return 0;
}
