/* ahitest: a tone through AHI and the driver macsound.audio (ahi/, docs/ahi.md). Names the driver's modes in AHI's
 * list, opens ahi.device unit 0 (the mode of AHI's settings for that unit) and plays 1700 Hz for 3 s, then for 1 s at half
 * the volume, the second request linked to the first (ahi.doc CMD_WRITE). While it sounds the handoff page's
 * CDDA_SLOT holds the driver's hook (ahidrv.h struct macsound); its counts are printed at the end: samples the mixer
 * asked for and samples not mixed in time. A host side records qemu's sound output with -audiodev wav and
 * checks pitch, level and gaps, beside audtest and cdtest PLAY.
 * AHIRequest (devices/ahi.h, 80 bytes): IOStdReq 48 (io_Device 20, io_Command 28, io_Error 31, io_Length 36, io_Data 40),
 * ahir_Version 48, ahir_Type 60, ahir_Frequency 64, ahir_Volume 68, ahir_Position 72, ahir_Link 76.
 * Built by "make ahitest" (bench/), position independent, one hunk, no relocations. */
#include "../ahi/ahidrv.h"
typedef unsigned char u8;
typedef unsigned short u16;
typedef short s16;
typedef unsigned int u32;
typedef int s32;

#define RTGINFO ((volatile u32 *)0x00F7F100)
#define TONE    (3 * RATE)              /* samples of the first request */
#define ALL     (4 * RATE)
#define COS     952425490               /* of 2 pi 1700 / RATE, 2.30 */
#define SIN     495789462

/* a line goes to the console in one piece, so that no other output falls into it */
static char line[160];
static int at;
static void ch(char c)
{
	if (at < (int)sizeof line - 1) line[at++] = c;
	if (c != '\n') return;
	line[at - 1] = '\n'; line[at] = 0; at = 0;
	if (RTGINFO[8]) ((void (*)(const char *))RTGINFO[8])(line);
}
static void say(const char *s) { while (*s) ch(*s++); }
static void hx(u32 v, int n) { while (n--) ch("0123456789abcdef"[v >> 4 * n & 15]); }

/* a call with the registers d0, d1, a0, a1, a2 */
static u32 call(u32 base, s32 lvo, u32 d0, u32 a0, u32 a1, u32 a2)
{
	register u32 r0 __asm__("d0") = d0;
	register u32 r1 __asm__("d1") = 0;
	register u32 ra0 __asm__("a0") = a0;
	register u32 ra1 __asm__("a1") = a1;
	register u32 ra2 __asm__("a2") = a2;
	register u32 a6 __asm__("a6") = base;
	__asm__ volatile("jsr (%%a6,%4:l)" : "+d"(r0), "+d"(r1), "+a"(ra0), "+a"(ra1) : "r"(lvo), "a"(a6), "a"(ra2) : "memory", "cc");
	return r0;
}
#define EXEC    (*(volatile u32 *)4)
#define L(p, o) (*(u32 *)((p) + (o)))
#define H(p, o) (*(u16 *)((p) + (o)))

static u8 io[2][80] __attribute__((aligned(4)));
static char name[64], driver[32];

/* AHI_NextAudioID -102 (D0), AHI_GetAudioAttrsA -108 (D0 mode, A1 tags, A2 0) */
static void modes(u32 ahi)
{
	static u32 t[7];        /* not on the stack: the compiler takes its address from a6, which call() loads */
	u32 id = ~0u, n = 0, mine = 0;
	while (n < 1000 && (id = call(ahi, -102, id, 0, 0, 0)) != ~0u) {
		n++;
		driver[0] = name[0] = 0;
		t[0] = 0x8000007A; t[1] = sizeof driver;        /* AHIDB_BufferLen, for the strings that follow */
		t[2] = 0x80008065; t[3] = (u32)driver;          /* AHIDB_Driver */
		t[4] = 0x8000806D; t[5] = (u32)name;            /* AHIDB_Name */
		t[6] = 0;
		call(ahi, -108, id, 0, (u32)t, 0);
		if (driver[0] != 'm' || driver[3] != 's' || driver[7] != 'd' || driver[8]) continue;    /* macsound */
		mine++;
		say("[ahitest] mode "); hx(id, 8); say(" "); say(name); say("\n");
	}
	say("[ahitest] modes "); hx(n, 4); say(", of the driver "); hx(mine, 4); say("\n");
}

static void put(u8 *r, const s16 *data, u32 samples, u32 vol, u8 *link)
{
	H(r, 28) = 3; r[30] = 0;                                /* CMD_WRITE */
	L(r, 36) = samples * 2; L(r, 40) = (u32)data; L(r, 44) = 0;
	L(r, 60) = 1; L(r, 64) = RATE; L(r, 68) = vol; L(r, 72) = 0x8000; L(r, 76) = (u32)link; /* AHIST_M16S, in the middle */
	call(EXEC, -462, 0, 0, (u32)r, 0);                      /* SendIO */
}

__attribute__((section(".text.entry"))) int _start(void)
{
	volatile struct macsound *m = 0;
	u32 i, port, e, rc = 20;
	s32 c = 16000 << 15, s = 0;
	s16 *wave;
	for (i = 0; i < 80; i++) io[0][i] = 0;
	port = call(EXEC, -666, 0, 0, 0, 0);                    /* CreateMsgPort */
	wave = (s16 *)call(EXEC, -684, 2 * ALL, 0, 0, 0);       /* AllocVec */
	if (!port || !wave) goto out;
	for (i = 0; i < ALL; i++) {
		s32 d = (s32)(((long long)c * COS - (long long)s * SIN) >> 30);
		wave[i] = (s16)(s >> 15);
		s = (s32)(((long long)s * COS + (long long)c * SIN) >> 30);
		c = d;
	}
	L(io[0], 14) = port; H(io[0], 18) = 80; H(io[0], 48) = 4;
	e = call(EXEC, -444, 0, (u32)"ahi.device", (u32)io[0], 0);      /* OpenDevice */
	say("[ahitest] ahi.device open "); hx(e, 8); say("\n");
	if (e) goto out;
	modes(L(io[0], 20));
	for (i = 0; i < 80; i++) io[1][i] = io[0][i];
	say("[ahitest] tone 1700 Hz, 3 s, then 1 s at half the volume\n");
	put(io[0], wave, TONE, 0x10000, 0);
	put(io[1], wave + TONE, ALL - TONE, 0x8000, io[0]);
	call(EXEC, -474, 0, 0, (u32)io[0], 0);                  /* WaitIO */
	m = (volatile struct macsound *)RTGINFO[CDDA_SLOT];
	if (m && (m->h.magic != CDDA_MAGIC || !m->h.under)) m = 0;
	say("[ahitest] slot "); hx((u32)m, 8); say(" below it "); hx(m ? *m->h.under : 0, 8); say("\n");
	call(EXEC, -474, 0, 0, (u32)io[1], 0);
	say("[ahitest] errors "); hx(io[0][31], 2); hx(io[1][31], 2);
	if (m) { say(" heard "); hx(m->heard, 8); say(" missed "); hx(m->missed, 8); }  /* the driver stays in memory */
	else say(" not the driver macsound");
	say("\n");
	rc = m && !io[0][31] && !io[1][31] && !m->missed ? 0 : 5;
	call(EXEC, -450, 0, 0, (u32)io[0], 0);                  /* CloseDevice */
	say("[ahitest] end "); hx(rc, 2); say("\n");
out:
	if (wave) call(EXEC, -690, 0, 0, (u32)wave, 0);         /* FreeVec */
	if (port) call(EXEC, -672, 0, port, 0, 0);              /* DeleteMsgPort */
	return (int)rc;
}
