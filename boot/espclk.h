/* The clock of the Mac's SCSI chip (NCR 53C96), measured, and the chip's set-up by it. Shared by macscsi.device
 * (cart/scsi.c) and the hardware test (hwtest/scsi.c). Plain C, static functions only.
 *
 * Why it is measured. "All timings longer than 400 ns depend on this register correctly agreeing with the CLK frequency" (data
 * sheet of February 1990, Clock Conversion, write address 9), and the clock is not the same on every Mac nor known for each:
 *  - Quadra 800, board drawing 051-0063 rev. C, sheet 16: 20 MHz through R103 or 40 MHz through R101, one of the two fitted.
 *  - Its ROM (F1ACAD13, $D1E3C; SCSIMgrHW96BIOS.a) sets the chip for 25 MHz: factor 5, time-out register 167.
 *  - Mac OS source, HALc96HWInit.a: 25 MHz in the Quadra 700, 15.6672 MHz in the 900, 24 to 25 MHz in others, 40 MHz with a 53CF96.
 *  - Linux mac_esp.c and NetBSD: 16.5 MHz for all.
 * What the ROM has set cannot be read back: conversion factor and time-out are write-only registers (data sheet, table 7).
 *
 * What the chip makes of the two registers (factor F, 0 counts as 8; clock period T):
 *   selection time-out = register x 8192 x F x T; Reset SCSI Bus = 130 x F x T, 25 us at least (table 3).
 *   F by the data sheets: 10 MHz 2, up to 15 3, up to 20 4, up to 25 5, up to 40 8: F x T is then never below 200 ns.
 *   The 53C96 takes 25 MHz at most, the 53CF96 40, with bit 3 of Configuration 3 (FASTCLK) set above 25.
 * Synchronous transfers, whose period counts in T, are not used (offset 0).
 *
 * The measure (espclk_run): a selection of ID 7, the Mac's own, which no device has, with factor 5 and the register at
 * ESPCLK_TO: it ends unanswered after ESPCLK_TO x 8192 x 5 clocks, 40 ms at 16.5 MHz, 33 at 20, 26 at 25, 16 at 40,
 * against VIA1's timer 2 (783360 Hz, running; only read). Nothing but the Mac's own ID appears on the bus. Factor 5 is the
 * ROM's, so the chip is driven meanwhile as the ROM drives it. An interrupt of the processor at the start or the
 * end that blurs the time by more than ESPCLK_BLUR has it done again, ESPCLK_TRIES times at most.
 * No sensible result (a bus that is held: given up after ESPCLK_LIMIT; an emulated chip that answers at once; a clock outside of 14 to 48
 * MHz): the ROM's values. */
#ifndef ESPCLK_H
#define ESPCLK_H
#define ESPCLK_TO    16
#define ESPCLK_LIMIT 47000u              /* VIA clocks, 60 ms */
#define ESPCLK_BLUR  400u                /* VIA clocks, 0.5 ms: 1.6 % of the time at 20 MHz */
#define ESPCLK_TRIES 3
#define ESPCLK_K     513382810u          /* ESPCLK_TO x 8192 x 5 x 783360 / 1000: over the VIA clocks measured, the clock in kHz */

/* the chip as set: VIA clocks of the measure (0: none came to an end), the clock by them in kHz (0: not sensible), the
 * conversion factor, time-out and Configuration 3 registers; set: 0 before the first set-up */
struct espclk { unsigned short via, khz, ccf, to, cfg3, set; };

/* Each row holds from its frequency up to the next one's. The bounds lie nearer to the next clock: the selection may end up to one
 * of its ESPCLK_TO steps early, and Mac OS's source counts 7682 clocks for a step's 8192; both make the clock seem higher, by 14 % at most. */
static const struct { unsigned short khz; unsigned char ccf, to, cfg3; } espclk_tab[] = {
	{     0, 5, 167, 0 },                /* the ROM's */
	{ 14000, 4, 126, 0 },                /* 15.7 and 16.5 MHz: 250 ms at 16.5 */
	{ 19000, 4, 153, 0 },                /* 20 MHz */
	{ 23500, 5, 153, 0 },                /* 24 and 25 MHz */
	{ 32000, 0, 153, 8 },                /* 40 MHz: a 53CF96, FASTCLK */
	{ 48000, 5, 167, 0 },
};
static __attribute__((cold)) void espclk_pick(struct espclk *k, unsigned int via)
{
	unsigned int khz = via ? ESPCLK_K / via : 0, i = sizeof espclk_tab / sizeof espclk_tab[0] - 1;
	while (khz < espclk_tab[i].khz) i--;
	k->via = (unsigned short)via;
	k->khz = (unsigned short)(espclk_tab[i].to == espclk_tab[0].to ? 0 : khz);
	k->ccf = espclk_tab[i].ccf; k->to = espclk_tab[i].to; k->cfg3 = espclk_tab[i].cfg3;
	k->set = 1;
}

#define ESPCLK_W(r, v) (e[(r) * 16] = (unsigned char)(v))
#define ESPCLK_R(r)    (e[(r) * 16])
static unsigned short espclk_t2(volatile unsigned char *via1)
{
	unsigned char h1 = via1[0x1200], l = via1[0x1000], h2 = via1[0x1200];
	if (h1 != h2) l = via1[0x1000];
	return (unsigned short)((h2 << 8) | l);
}
static void espclk_reset(volatile unsigned char *e)
{
	ESPCLK_W(3, 0x02);                   /* Reset Chip; a NOP must follow */
	ESPCLK_W(3, 0x00);
}
/* VIA clocks of one selection; 0: not ended or answered, 1: blurred */
static __attribute__((cold)) unsigned int espclk_run(volatile unsigned char *e, volatile unsigned char *via1)
{
	unsigned short t0, t1, now, last;
	int i;
	ESPCLK_W(3, 0x01);                   /* Flush FIFO */
	ESPCLK_W(4, 7);
	ESPCLK_W(5, ESPCLK_TO);
	for (i = 0; i < 6; i++) ESPCLK_W(2, 0);   /* TEST UNIT READY, never sent */
	t0 = espclk_t2(via1);
	ESPCLK_W(3, 0x41);                   /* Select without ATN */
	last = t1 = espclk_t2(via1);
	for (;;) {
		unsigned char s = ESPCLK_R(4);
		now = espclk_t2(via1);
		if (s & 0x80) break;
		if ((unsigned short)(t1 - now) > ESPCLK_LIMIT) return 0;
		last = now;
	}
	(void)ESPCLK_R(6);
	if (!(ESPCLK_R(5) & 0x20)) return 0;                /* not Disconnected */
	if ((unsigned short)(t0 - t1) + (unsigned short)(last - now) > ESPCLK_BLUR) return 1;
	now = (unsigned short)(t1 - now);
	return now > 1 ? now : 2;
}

/* Resets the chip and sets it up (Configuration 1 cfg1, asynchronous); the first time for this k with the measure before. The
 * caller drops an interrupt still pending. */
static __attribute__((cold)) void espclk_init(volatile unsigned char *e, volatile unsigned char *via1, unsigned char cfg1, struct espclk *k)
{
	int i;
	espclk_reset(e);
	ESPCLK_W(8, cfg1);
	ESPCLK_W(6, 0); ESPCLK_W(7, 0);      /* asynchronous */
	ESPCLK_W(11, 0); ESPCLK_W(12, 0);
	if (!k->set) {
		unsigned int via = 1;
		ESPCLK_W(9, espclk_tab[0].ccf);
		for (i = 0; i < ESPCLK_TRIES && via == 1; i++) via = espclk_run(e, via1);
		espclk_pick(k, via == 1 ? 0 : via);
		espclk_reset(e);                 /* a selection that did not end is dropped */
		ESPCLK_W(8, cfg1);
		ESPCLK_W(6, 0); ESPCLK_W(7, 0);
		ESPCLK_W(11, 0);
	}
	ESPCLK_W(9, k->ccf);
	ESPCLK_W(5, k->to);
	ESPCLK_W(12, k->cfg3);
	ESPCLK_W(0, 0); ESPCLK_W(1, 0);
	ESPCLK_W(3, 0x01);
}
#endif
