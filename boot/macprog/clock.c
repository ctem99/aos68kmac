/* Date and time, parameter RAM; the Mac's sound driver is not opened. */
#include "macprog.h"
static u8 pram[256];
static u32 mac_time;                      /* seconds since 1904 */
static const char *clock_start(void)
{
	static const u8 p[] = { 0xA8, 0, 0, 0x22, 0xCC, 0x0A, 0xCC, 0x0A, 0, 0, 0, 0, 0, 2, 0x63, 0 };
	u32 i;
	for (i = 0; i < 16; i++) pram[0x10 + i] = p[i];
	pram[0x0C] = 'N'; pram[0x0D] = 'u'; pram[0x0E] = 'M'; pram[0x0F] = 'c';
	pram[8] = 0x13; pram[9] = 0x88; pram[0x0B] = 0x4C;
	mac_time = 0xB0000000;
	pram[0x8A] = 5;                   /* 32-bit addressing */
	                                  /* $78-$7B, the default startup drive: 0, any in the drive queue */
	video_pram(pram);
	return 0;
}
static void clock_tick(u32 n) { if (n % 60 == 0) mac_time++; }
/* clock and parameter RAM: d1 the command, d2 the value; the answer in d1 (the command's form: "Guide to the Macintosh Family Hardware") */
static void clock(u32 *r)
{
	u32 c = r[1] & 0xFF, a, rd = c & 0x80, v = 0;
	if ((c & 0x78) == 0x38) {
		a = (c & 7) << 5 | (r[1] >> 10 & 31);
		if (rd) v = pram[a]; else pram[a] = r[2];
	} else {
		a = c >> 2 & 31;
		if (a < 8) v = mac_time >> (a & 3) * 8 & 0xFF;
		else if (a >= 16 || a < 12) { if (rd) v = pram[a]; else pram[a] = r[2]; }
	}
	r[0] = 0; r[1] = rd ? v : r[2] & 0xFF;
}
void clock_gate(struct gate *g)
{
	switch (g->op & 15) {
	case 2: clock(g->r); break;
	case 3: g->r[0] = -43; break;                /* the open of .Sound */
	default: mac_stop("a gate word without a meaning");
	}
}
const struct part clock_part = { 0, clock_start, clock_tick, 0 };
