/* A CD's audio tracks through the Mac's sound chip: sectors read as data (READ CD, MMC: 2352 bytes of 16-bit little
 * endian stereo at 44100 Hz, 75 sectors a second) into a ring, from which the cartridge's mixer (cart/devices/audio.c
 * mix) takes its samples beside Paula's. The players are cd.device (cdd.c) and the Akiko module (akiko.c); each lies
 * in memory of its own and is found through the handoff page's CDDA_SLOT.
 *
 * Another program that adds sound to the mixer takes the slot with a hook of its own, whose under names a cell; a CD's
 * player that finds such a hook registers in that cell, and the hook in the slot calls it before it adds its own sound.
 * It puts itself in and out under Disable(); the VIA1 tick (IPL 6) can still come between its two stores and leave it a
 * CD's hook that has just ended or been paused, which takes itself out at its next call (cdda_mix).
 *
 * Level: a track at full scale is as loud as Paula's two channels of a side at full volume, the CD32's own mixture
 * (MAME amiga.cpp: each channel of Paula 0.50, two on a side, the CD 1.00).
 *
 * The user's choice CD Audio (autocfg.h AUTO_CDAUDIO, HWINFO[17] bit 5) puts the drive's own PLAY AUDIO first, heard
 * at the drive's analogue output; the other way is taken when the first is refused. */
#ifndef CDDA_H
#define CDDA_H

#define CDDA_SLOT  19                   /* RTGINFO index ($00F7F14C): struct cdda_hook of the sound now added; 0: none.
                                         * Cleared at every start (cart/vecs.c) */
#define CDDA_MAGIC 0x43444441u          /* 'CDDA': the slot's memory is still a player's */
struct cdda_hook {
	unsigned int magic;
	/* adds n samples to the left and the right sums, 128 to a step of the sound chip (at the VIA1 tick, IPL 6) */
	void (*mix)(struct cdda_hook *h, short *l, short *r, int n);
	volatile unsigned int *under;   /* the cell in which a CD's player registers while this hook has the slot; 0: a CD's player */
};

#ifdef CDDA_PLAYER
#define CDDA_BY_DRIVE() (((volatile unsigned int *)0x00F7F000)[0] == 0x414F5348 && (((volatile unsigned int *)0x00F7F000)[17] & 0x20))
static volatile unsigned int *cdda_cell(void)
{
	volatile unsigned int *s = (volatile unsigned int *)0x00F7F100 + CDDA_SLOT;
	struct cdda_hook *h = (struct cdda_hook *)*s;
	return h && h->magic == CDDA_MAGIC && h->under ? h->under : s;
}
#define CDDA_NOW   (*cdda_cell())       /* the hook of the CD's player: in the slot, or below the one that has it */
#define CDDA_RAW   2352                 /* bytes of a sector, 588 stereo samples of 4 */
#define CDDA_STEP  129867u              /* 44100 / 22254.545 samples a sample of the sound chip, 16.16 */
#define CDDA_FULL  0x7FFF               /* gain: the track as it is */
#define CDDA_STARVE (10 * 22254u)       /* samples without a sector after which the mixer is left alone */

struct cdda {
	struct cdda_hook h;
	unsigned int *ring, mask;               /* its memory; its sectors, a power of two, less one */
	volatile unsigned int in, out, total;   /* sectors read and played since the start, to play */
	unsigned int start;                     /* the first one's address on the disc */
	unsigned int pos, prev;                 /* place in the sector played, 16.16; the sample before the sector */
	unsigned int starved;
	volatile unsigned int heard;            /* samples the mixer asked for: no sound chip, none */
	volatile int gain, goal;
	volatile unsigned int fade;             /* sectors until the gain is at its goal */
	volatile unsigned char hold;            /* paused */
};

/* one CD sample pair (x[i - 1] + x[i]) / 4: the average of two samples keeps what lies above the sound chip's half
 * rate low, and full scale is half the mixer's range */
static int cdda_pair(unsigned short a, unsigned short b)
{
	return ((short)(a << 8 | a >> 8) + (short)(b << 8 | b >> 8)) >> 2;
}
static short cdda_add(int sum, int x, int gain)
{
	if (gain != CDDA_FULL) x = x * gain >> 15;
	x += sum;
	return (short)(x > 32512 ? 32512 : x < -32512 ? -32512 : x);    /* room for the mixer's dither */
}
static void cdda_mix(struct cdda_hook *h, short *l, short *r, int n)
{
	struct cdda *d = (struct cdda *)h;
	if (d->hold) { CDDA_NOW = 0; return; }
	d->heard += (unsigned int)n;
	while (n) {
		const unsigned int *s = d->ring + (d->out & d->mask) * (CDDA_RAW / 4);
		unsigned int p = d->pos;
		int g = d->gain;
		if (d->out == d->total) { CDDA_NOW = 0; return; }
		if (d->out == d->in) {
			if ((d->starved += (unsigned int)n) > CDDA_STARVE) CDDA_NOW = 0;
			return;
		}
		d->starved = 0;
		for (; n && p < 588u << 16; n--, p += CDDA_STEP) {
			unsigned int i = p >> 16, a = s[i], b = i ? s[i - 1] : d->prev;
			*l = cdda_add(*l, cdda_pair((unsigned short)(a >> 16), (unsigned short)(b >> 16)), g); l++;
			*r = cdda_add(*r, cdda_pair((unsigned short)a, (unsigned short)b), g); r++;
		}
		if (p >= 588u << 16) {
			p -= 588u << 16;
			d->prev = s[587];
			d->out++;
			if (d->fade) { d->gain = g + (d->goal - g) / (int)d->fade; d->fade--; }
		}
		d->pos = p;
	}
}

/* sectors [lsn, lsn + n) to play, none read yet; heard from the first cdda_got on */
static void cdda_start(struct cdda *d, unsigned int lsn, unsigned int n)
{
	CDDA_NOW = 0;
	d->h.magic = CDDA_MAGIC; d->h.mix = cdda_mix; d->h.under = 0;
	d->in = d->out = 0; d->total = n; d->start = lsn;
	d->pos = d->prev = d->starved = d->heard = 0;
}
static void cdda_stop(struct cdda *d)
{
	if (CDDA_NOW == (unsigned int)d) CDDA_NOW = 0;
	d->total = d->in = d->out;
}
static void cdda_hold(struct cdda *d, int on)
{
	d->hold = (unsigned char)on;
	if (on) { if (CDDA_NOW == (unsigned int)d) CDDA_NOW = 0; }
	else if (d->in != d->out) CDDA_NOW = (unsigned int)d;
}
/* sectors to read next, k (a divisor of the ring) or the last ones; 0: no room, or all read */
static unsigned int cdda_room(const struct cdda *d, unsigned int k)
{
	unsigned int n = d->total - d->in;
	if (n > k) n = k;
	return d->mask + 1 - (d->in - d->out) >= n ? n : 0;
}
static void *cdda_at(const struct cdda *d) { return d->ring + (d->in & d->mask) * (CDDA_RAW / 4); }
/* READ CD (12 bytes): sector type CD-DA, the user data only, no subchannel */
static void cdda_cdb(const struct cdda *d, unsigned char *cdb, unsigned int n)
{
	unsigned int a = d->start + d->in;
	cdb[0] = 0xBE; cdb[1] = 1 << 2;
	cdb[2] = (unsigned char)(a >> 24); cdb[3] = (unsigned char)(a >> 16); cdb[4] = (unsigned char)(a >> 8); cdb[5] = (unsigned char)a;
	cdb[6] = 0; cdb[7] = (unsigned char)(n >> 8); cdb[8] = (unsigned char)n;
	cdb[9] = 0x10; cdb[10] = 0; cdb[11] = 0;
}
static void cdda_got(struct cdda *d, unsigned int n)
{
	d->in += n;
	if (!d->hold && !CDDA_NOW) CDDA_NOW = (unsigned int)d;
}
#endif
#endif
