/* aos68kmac: Paula's four audio channels (Amiga HRM "Audio Hardware"), played on the Mac sound chip.
 *
 * custom_write (chip.c) hands over DMACON (AUDxEN, DMAEN), ADKCON, INTREQ's clears and every AUDx register. The channels
 * run on the machine's clock (the VIA's, vecs.c clk_c), each at its own output sample t: a write first brings its channel,
 * and those that modulate it, up to the sample at which it comes (bring), then takes effect; a tick brings all of them
 * up to its own time when an interrupt of theirs is due or 48 samples (2.2 ms) have gathered (paula_tick). A copper move
 * has the time of its line (vecs.c ci_clk). Channel state machine after the HRM ("Audio State Machine") and WinUAE
 * audio.cpp (audio_state_channel2):
 *  - DMA (AUDxEN with DMAEN): on 0->1 the channel latches AUDxLC/AUDxLEN (LEN 0 = 65536 words), and two samples (90 us,
 *    two lines: a word fetched in each) later it raises its interrupt (INTREQ bit 7+x, level 4) and starts; it plays 2
 *    samples per word, high byte first, 8-bit signed, each for AUDxPER colour clocks (3546895 Hz PAL, 3579545 Hz NTSC:
 *    vecs.c agnus_live; 0 = 65536), but never more than two samples a line: the DMA has one word per channel and line, so
 *    a period below 113.5 plays as 113.5 (HRM "Limitations on Selection of Sampling Period"). When the last word starts it
 *    latches AUDxLC/AUDxLEN for what follows and raises the interrupt again (HRM: "The request goes out just as the last
 *    word of the waveform starts its output").
 *    1->0: it plays the word in hand to its end, and one more with its interrupt when no request is set by then (HRM; WinUAE
 *    case 3). A read of INTREQR brings the channels up to its time (paula_poll): Worms' player sets AUDxPER 1, clears the
 *    request, ends the DMA and waits for it at IPL 6, where no tick comes.
 *  - by hand (DMA off): an AUDxDAT write to an idle channel starts it and raises the interrupt, at once with the request
 *    clear, else when the CPU clears the request; at the word's end it takes the next one and raises the interrupt again.
 *    A word's time counts for the CPU without the ticks and renders in it (paula_held): only after that is a request
 *    left set the end (idle), a word not rewritten played again (word). A channel that waited goes on where its last word
 *    ended, in the samples not yet played. The write is remembered (dw), as WinUAE's dat_written: a program that writes the
 *    word and then clears the request (bench/paulatest C2) starts the channel by the clear.
 *  - idle, the channel holds its last sample, as the chip does, times AUDxVOL; fading out in 92 ms, for the Amiga's output
 *    passes no constant level on. A write of AUDxVOL begins the 92 ms again.
 *  - AUDxVOL: bits 0-6, above 64 = 64. AUDxPER applies to the sample in hand too.
 *  - ADKCON attach (USExVy bit x, USExPy bit x+4): channel x is silent and its words, by DMA or by hand, set channel
 *    x+1's volume (bits 0-6) or period as each starts, one word per 2 periods; with both bits the words alternate
 *    volume, period, one per period. Channel 3 attached is only silent (no channel 4).
 *
 * Output: a ring of 2048 stereo samples at 22254.5 Hz, left = channels 0 and 3, right = 1 and 2 as on the Amiga, from which
 * audio.c's mixer takes what the sound chip asks for (paula_render); it adds the audio.device channels. A Paula channel
 * at volume 64 has the level of an audio.device channel at 64; the sum is clipped to 8 bits. The interrupts keep the
 * machine's time and the sound chip only plays what was made: the ring is held at 256 samples, 11.5 ms, by the length of an
 * output sample in VIA clocks, which moves by 0.16 % at most (3 cents). A sound chip that asks for more than has been made is kept
 * waiting on its FIFO (paula_short), and what a tick held off for up to 76 ms has to make up for finds room. Until audio.device
 * starts the mixer (paula_mixer = 0) the channels run silently.
 * Levels (Early Startup Control ▸ Hardware Options, Paula; HWX[3], autocfg.h PAULA_*):
 *  - Disabled: the channels run (DMA, interrupts) but add nothing to the output;
 *  - Minimum: the Paula sample current at each output sample (no interpolation), through the LED filter while it is on;
 *  - Standard: DMA channels interpolate linearly between a sample and the next (8-bit sample times
 *    6-bit volume kept at 8 more bits, so the mix keeps Paula's precision), and audio.c dithers the
 *    sum to the chip's 8 bits (triangular dither of one LSB); words by hand stay unchanged; the LED filter as above;
 *  - Maximum: Standard, with the fixed low-pass of the A500 (one pole, 4.9 kHz) in front of the LED filter.
 * LED filter: two poles, 3.3 kHz, on while CIA-A PRA bit 1, /LED, is 0 (HRM, "Low-Pass Filter"; lowpass below).
 * Cost: audio.c measures the VIA clocks spent in the tick's sync and in paula_render while a channel plays
 * and logs it per level (docs/bootmenu.md "Paula levels"); a channel at volume 0 only advances its pointer. */
#include "vecs.h"

typedef signed char s8;
#define RN    2048u             /* the ring, stereo samples: a tick held off for 76 ms fits (sync) */
#define FILL  256               /* what the servo holds in it */
#define SPC   2306867u          /* VIA clocks x 65536 per output sample: 783360 / 22254.5 = 35.2 */
#define FADE  2048              /* samples an idle channel's last value takes to fade */
#define SMAX  (4u << 24)        /* no channel takes more samples per output sample (run: 60 x 4 < 256) */
#define PAT   16                /* after more than so many words in time a late one is waited for (word) ... */
#define LATE  100               /* ... for so many samples, 4.5 ms: the ring has them */
enum { P_IDLE, P_DMA, P_MAN };

struct pch {
	const u8 *pos, *end;        /* next byte, end of the buffer; by hand: in w */
	const u8 *npos, *nend;      /* DMA: the buffer latched for after it */
	const u16 *mlast;           /* modulator: word last applied */
	u32 frac, step;             /* samples x 2^24: into the one at pos, per output sample */
	u32 per;                    /* period, 1..65536 */
	u32 t;                      /* the output sample it has come to */
	u32 dl;                     /* by hand: the CPU's time (cpu_now) for the word is over */
	u16 vol, w, fade;           /* 0-64; the word in hand; idle: output samples of the held value left */
	u8 mode, alt;               /* alt: attach both, the next word is a period */
	u8 last, dw;                /* DMA: the last word is out, npos holds what follows (2: a start, its interrupt due); by hand: the word
	                             * is out, the next one waited for; AUDxDAT written */
	u8 good, late;              /* by hand: words that were there in time, up to 120; by how many samples the last one was not */
};
/* the ring lies in exec memory with the renderer's tables (vecs.c rnd_alloc): the cartridge has no room for it. None
 * before it, or without memory: silence */
static s16 (*ring)[2];
static __attribute__((used)) struct pst {
	u32 now, rd;                /* output samples made (paula_sync's), taken by the mixer */
	u32 acc;                    /* VIA clocks x 65536 into the next one */
	u32 live;                   /* time runs up to this output sample: 4096 after the last sound */
	u32 spc, k, smax;           /* VIA clocks x 65536 per output sample; channel samples x 2^24 x period in one; the DMA's most */
	s32 fill, favg, top;        /* the ring's filling: at the last sync, averaged x 256, before the mixer takes from it */
	s32 f[2][3];                /* filters, per side */
	u8 roll, led;               /* the mixer takes samples; the LED filter was on (so far in a save state) */
	u8 wait, planned;           /* ticks the mixer has waited (paula_short) */
	u16 pl_ie;                  /* INTENA at that plan (paula_next) */
	u32 k0, b0;                 /* rates: worked out for these */
	u32 rclk, due, evt;         /* the VIA clock of the write or tick at work; the next interrupt that must be seen; that of an enabled channel */
	struct pch pc[4];
	u32 pclk;                   /* the VIA clock of now */
} pa_v;
#define PA struct pst *a; __asm__("lea pa_v,%0" : "=a"(a))         /* its address in a register: short code */
COLD void paula_mem(u16 *q) { ring = (s16 (*)[2])q; }
COLD void paula_follow(u32 clk) { PA; a->pclk = clk; a->planned = 0; }     /* a state was loaded (vecs.c sav_follow): its time goes on from here */
u8 paula_mixer;                 /* audio.c takes Paula's samples */
u8 paula_level = 1;             /* autocfg.h PAULA_*: 0 Disabled .. 3 Maximum (vecs.c boot settings) */
u8 paula_busy_tick;             /* Paula's time runs, by the last tick or a start since (chip.c, audio.c macaudio_tick) */
u8 paula_man;                   /* a channel is fed by hand: vecs.c keeps paula_held */
u32 paula_held, paula_t0;       /* VIA clocks spent in ticks meanwhile; the VIA clock at which the tick at work began, or 0 */
u32 paula_spent;                /* VIA clocks of the ticks' syncs since audio.c took them */
u32 aud_irqs_c, paula_under_c;  /* AUDx interrupts raised; the ring run dry while time ran */

static void raise_irq(int c) { if (!(intreq & (0x80 << c))) { aud_irqs_c++; aud_irq((u16)(0x80 << c)); } }

/* audio.c: an audio.device channel begins its buffer again or ends it. On Paula the device's sound is DMA too and
 * raises the channel's interrupt there; a program may take that over (SetIntVector) and follow its buffer by it
 * (Quake68k 2.30 waits for it for ever). Raised only while the program has it enabled: the device needs none itself,
 * and a request left set would keep a channel used by hand afterwards from starting (kick) */
void paula_dev_irq(int c) { if (intena & (0x80 << c)) raise_irq(c); }

/* ---- rates ---- */
static void rates(void);
static void rate(struct pch *p)
{
	PA;
	u32 s, m = p->mode == P_DMA ? a->smax : SMAX;
	if (!a->k) { rates(); return; }                          /* the first sound: all four */
	s = a->k / p->per;
	if (s > SMAX) s = SMAX;
	if ((adkcon >> (p - a->pc) & 0x11) == 0x11) s += s;       /* attach both: a word per period */
	p->step = s > m ? m : s;
}
/* after the ring's filling, the Agnus (paula_k, vecs.h PAULA_K_PAL) and the line's length */
static void rates(void)
{
	PA;
	s32 x;
	u32 s;
	int c;
	if (!a->k) { a->spc = SPC; a->favg = FILL << 8; a->top = FILL + 64; }
	x = (a->favg >> 8) - FILL;
	if (x > 16) x = 16; else if (x < -16) x = -16;           /* 0.16 % at most, not to be heard */
	s = a->roll ? SPC + (u32)((x * 231) & ~1023) : a->spc;
	if (a->k && s == a->spc && a->k0 == paula_k && a->b0 == beam_own) return;
	a->spc = s; a->k0 = paula_k; a->b0 = beam_own;
	a->k = mul_div(a->k0 << 8, s, SPC);
	a->smax = mul_div(2u << 24, s, a->b0);                      /* two samples a line */
	if (a->smax > SMAX) a->smax = SMAX;
	for (c = 0; c < 4; c++) { if (!a->pc[c].per) a->pc[c].per = 124; rate(&a->pc[c]); }       /* 124: none was written yet */
}

/* ---- the channels ---- */
static u32 vol_of(u32 w) { w &= 127; return w > 64 ? 64 : w; }
static void latch(struct pch *p, int c)
{
	u32 len = CR(0x0A4 + c * 16);
	p->npos = (const u8 *)(CRL(0x0A0 + c * 16) & chip_mask & ~1u);      /* chip RAM (chip_mask, vecs.h) */
	p->nend = p->npos + (len ? len : 65536) * 2;
}
/* the CPU's own clock, which stands in a tick and the render in it; it still has time until x of it, and a value from another
 * time (a loaded state) is over at once */
static u32 cpu(void) { PA; return (paula_t0 ? paula_t0 : a->rclk) - paula_held; }
static int waits(u32 x) { return x - cpu() - 1 < 60000; }
/* By hand, the word is out: the next one, the same again, or idle; 0: the CPU's answer is waited for. It has the word's time by its own
 * clock, as on the chip. A program that was in time with the words before gets LATE samples more, for an interrupt's handler
 * between its polls takes longer here than on an Amiga: what it writes then goes on behind the last word, not played yet, and it
 * catches up. One that does not, later with every word, writes by a clock of its own (a timer): each word starts as it comes */
static int word(struct pch *p, int c, u32 lag)
{
	u32 wt = p->per * 28948u >> 16;                          /* two periods in VIA clocks: 2 x 783360 / 3546895 */
	int set = intreq & (0x80 << c);
	u32 m = 50;                                              /* played from where the last word ended, if no further back */
	if (set || !p->dw) {
		if (waits(p->dl) || (p->good > PAT && lag < LATE)) { p->last = 1; return 0; }
		p->good = 0; if (!set) p->dw = 1;
	} else {
		if (!p->last) lag = 0;                             /* it was there when the last word ended */
		if (!lag || (p->good > PAT && lag < p->late)) { if (p->good < 120) p->good++; }
		else if (p->good <= PAT) p->good = 0;
		else if (lag > p->late) p->good--;
		p->late = (u8)lag;
		m = p->good ? 200 : 0;
	}
	p->last = 0;
	if (set || lag > m) {                                    /* idle, up to now at least (run) */
		p->mode = P_IDLE; p->fade = FADE;
		return 1;
	}
	if ((adkcon >> c & 0x11) == 0x11) wt >>= 1;
	p->w = CR(0x0AA + c * 16);
	p->pos = (const u8 *)&p->w + (p->pos > p->end);
	p->end = (const u8 *)&p->w + 2;
	p->mlast = 0; p->dw = 0; p->dl = cpu() + wt;
	raise_irq(c);
	return 1;
}
/* where sample t goes in the ring, for *n samples at most; 0: nowhere, it is played already or the ring is full */
static s16 *slot(int c, u32 t, u32 *n)
{
	PA;
	u32 i = t - a->rd, k = RN - (t & (RN - 1));
	if (i >= RN) { if (-i < *n) *n = -i; return 0; }
	if (k > RN - i) k = RN - i;
	if (k < *n) *n = k;
	return &ring[t & (RN - 1)][c == 1 || c == 2];
}
/* n > 0 samples of p from its place into the ring */
static __attribute__((noinline, optimize("O2"))) void play(const struct pch *p, s16 *o, u32 n)
{
	const s8 *b = (const s8 *)p->pos;
	unsigned long long f = p->frac << 8, st = (unsigned long long)p->step << 8;      /* the place from b, x 2^32 */
	u32 e = (u32)(p->end - p->pos) - 1, i = 0;
	s16 vol = (s16)p->vol;
	if (paula_level >= 2 && p->mode == P_DMA)                    /* Standard, Maximum: linear interpolation */
		do {
			s16 s0 = b[i], d = i < e ? b[i + 1] - s0 : 0;
			*o += (s16)(((s16)((s0 << 8) + d * (s16)((u16)((u32)f >> 16) >> 8)) * vol) >> 8);
			f += st; i = (u32)(f >> 32); o += 2;
		} while (--n);
	else
		do { *o += (s16)(b[i] * vol); f += st; i = (u32)(f >> 32); o += 2; } while (--n);
}
/* channel c up to output sample s */
static void run(int c, u32 s)
{
	PA;
	struct pch *p = &a->pc[c];
	const u16 bit = (u16)(0x80 << c), *r = (const u16 *)&CR(0x0A0 + c * 16);
	u8 att = (u8)(adkcon >> c & 0x11);
	int mute = !p->vol || att || !paula_level || !paula_mixer || !ring;
	s32 m, rem;
	while ((m = (s32)(s - p->t)) >= 0) {
		const u8 *e = p->end;
		u32 n, x, i;
		s16 *o;
		if (m > 60) m = 60;
		n = (u32)m;
		if (p->mode == P_IDLE) {
			if (!p->fade || !m) {
				p->t = s;
				if (!p->dw || intreq & bit) return;
				if (!p->fade) p->good = 2 * PAT;
				p->mode = P_MAN; p->last = 0; p->pos = p->end; p->frac = 0; paula_man = 1; rate(p);       /* by hand: it starts */
				continue;
			}
			if (n > p->fade) n = p->fade;
			if (!mute && (o = slot(c, p->t, &n))) {
				s16 y = (s16)(((s8)p->w * (s32)p->vol * (p->fade >> 3)) >> 8);
				for (i = n; i; i--, o += 2) *o += y;
			}
			p->fade = (u16)(p->fade - n); p->t += n;
			continue;
		}
		/* a few silent words over and over (what a player leaves a channel at behind a sound), the request set already:
		 * all of the time at once */
		if (p->mode == P_DMA && m && !att && (u32)((x = r[2]) - 1) < 8 && intreq & bit && p->last < 2) {
			const u8 *b = e - (x += x);
			if ((mute || (x == 2 && !*(const u16 *)b)) && (*(const u32 *)r & chip_mask & ~1u) == (u32)b
			    && (u32)(p->pos - b) < x && (!p->last || (p->npos == b && p->nend == e))) {
				i = p->frac + n * p->step;
				p->pos = b + ((u32)(p->pos - b) + (i >> 24)) % x; p->frac = i & 0xFFFFFF; p->t += n; p->last = 0;
				continue;
			}
		}
		if (p->mode == P_DMA && !p->last) e -= 2;
		if (att && c < 3 && p->pos < p->end) {                /* a modulator's word is applied as it starts */
			const u16 *wa = (const u16 *)((u32)p->pos & ~1u);
			if (wa != p->mlast) {
				run(c + 1, p->t);
				if (att == 0x10 || (att == 0x11 && p->alt)) { p[1].per = *wa ? *wa : 65536; rate(p + 1); }
				else p[1].vol = (u16)vol_of(*wa);
				p->alt ^= 1; p->mlast = wa;
			}
			if ((const u8 *)(wa + 1) < e) e = (const u8 *)(wa + 1);
		}
		rem = e - p->pos;
		if (rem <= 0) {
			if (p->mode == P_MAN) { if (!word(p, c, s - p->t)) return; continue; }
			if (!p->last) { latch(p, c); p->last = 1; raise_irq(c); continue; }      /* the last word starts */
			i = (u32)(p->pos - p->end);
			e = p->npos; p->end = p->nend; p->pos = e + i; p->mlast = 0;
			if (p->last == 2) raise_irq(c);
			p->last = 0;
			continue;
		}
		if (!m) return;
		if (rem < 4 * m) {                                     /* output samples to e */
			x = (((u32)rem << 24) - p->frac + p->step - 1) / p->step;
			if (x < n) n = x;
		}
		if (!mute && (o = slot(c, p->t, &n))) play(p, o, n);
		x = p->frac + n * p->step;
		p->pos += x >> 24; p->frac = x & 0xFFFFFF; p->t += n;
	}
}
static void bring(int c, u32 s)         /* with those that modulate it, first of them first */
{
	int k = c;
	while (k && adkcon >> (k - 1) & 0x11) k--;
	for (; k <= c; k++) run(k, s);
}
static u32 smp(void)                    /* the output sample at rclk */
{
	PA;
	u32 d = a->rclk - a->pclk;
	if (!a->k) rates();
	if ((s32)d <= 0) return a->now;
	if (d > 60000) d = 60000;
	return a->now + ((d << 16) + a->acc) / a->spc;
}
static int runs(void) { PA; return (s32)(a->live - a->now) > 0; }

/* ---- the next interrupt ---- */
/* The VIA clock of the next interrupt of a channel enabled in INTENA (vecs.c ev_next), at most $E000 clocks from clk; due:
 * that of any whose request is clear too, for a program that polls INTREQR */
u32 paula_next(u32 clk)
{
	PA;
	int c;
	if (a->planned && a->pl_ie == intena) return a->evt;
	a->planned = 1; a->pl_ie = intena;
	a->evt = a->due = clk + 0xE000;
	for (c = 0; c < 4 && runs(); c++) {
		struct pch *p = &a->pc[c];
		int set = intreq >> (7 + c) & 1, on = intena >> (7 + c) & 1;
		s32 rem = p->end - p->pos, n = (s32)(p->t - a->now);
		u32 x;
		if (p->mode == P_IDLE || (set && (p->mode == P_MAN ? p->last : !on))) continue;
		if (p->mode == P_DMA) rem = p->last == 2 ? 0 : p->last ? rem + (p->nend - p->npos) - 2 : rem - 2;
		if (rem > 7000) continue;
		if (rem > 0) { u32 st = p->step >> 8; n += (s32)((((u32)rem << 16) - (p->frac >> 8) + st - 1) / st); }
		if (n > 1600) continue;
		if (p->mode == P_MAN && rem <= 0 && p->good > PAT) n += LATE;
		x = n > 0 ? a->pclk + (((u32)n * a->spc - a->acc + 0xFFFF) >> 16) : a->pclk;
		if (p->mode == P_MAN && rem <= 0) {                    /* when word waits no more (30: the tick's rest) */
			u32 y = p->dl + paula_held + (paula_t0 ? clk - paula_t0 + 30 : 1);
			if ((s32)(x - y) < 0) x = y;
		}
		if ((s32)(x - clk) < 0) x = clk;
		if ((s32)(x - a->due) < 0) a->due = x;
		if (on && (s32)(x - a->evt) < 0) a->evt = x;
	}
	return a->evt;
}

/* channel p was started, its rate changed or its request was cleared at sample s: time runs, the next interrupt is worked out again */
static void wake(struct pch *p, u32 s)
{
	PA;
	a->live = s + 2 * FADE; a->planned = 0; paula_busy_tick = 1;
	(void)paula_next(a->rclk);
	if (intena & (0x80 << (p - a->pc))) ev_aud(0);
}

/* ---- the tick (IPL 6), or a read of INTREQR ---- */
static void sync(void)
{
	PA;
	u16 t0 = vecs_t2();
	u32 d = a->rclk - a->pclk, q, c;
	if ((s32)d > 0) {
		if (d > 60000) d = 60000;
		d = (d << 16) + a->acc; q = d / a->spc;
		a->acc = d - q * a->spc; a->now += q; a->pclk = a->rclk;
	}
	for (paula_man = 0, c = 0; c < 4; c++) {
		run((int)c, a->now);
		if (a->pc[c].mode | a->pc[c].fade) a->live = a->now + 2 * FADE;
		if (a->pc[c].mode == P_MAN) paula_man = 1;
	}
	a->fill = (s32)(a->now - a->rd);
	if (a->fill > (s32)RN) {                                 /* nobody takes the samples */
		if (ring) for (c = 0; c < RN; c++) *(u32 *)ring[c] = 0;
		a->rd = a->now; a->roll = 0;
	}
	if (a->roll) a->favg += ((a->fill << 8) - a->favg) >> 7;
	rates();
	a->planned = 0; (void)paula_next(a->rclk);
	paula_spent += (u16)(t0 - vecs_t2());
}
int paula_tick(u32 clk)                 /* 1: the next interrupt was worked out again */
{
	PA;
	if (!(paula_busy_tick = (u8)runs())) {
		a->pclk = clk; a->rd = a->now; a->roll = 0; a->planned = 0;
		return 0;
	}
	if ((s32)(clk - a->due) < 0 && clk - a->pclk < 48 * 35 && !sav_req) return 0;      /* a state holds Paula up to its tick */
	a->rclk = clk; sync();
	return 1;
}
void paula_poll(int hi)               /* INTREQR is read (hi: at IPL 6-7): an interrupt due since the last tick shows */
{
	PA;
	u32 n = aud_irqs_c;
	if (!hi && (s32)(a->due - a->pclk) > 0x4000) return;    /* a tick has been within 21 ms: no look at the clock */
	a->rclk = ci_clk(0);
	if ((s32)(a->rclk - a->due) >= 0) { sync(); if (intena & 0x0780) ev_aud(n != aud_irqs_c); }
}

/* ---- custom_write (IPL 7) ---- */
/* nothing ends before rclk, and p's word is still out: the request's clear changes nothing now, nor does the next word (with the
 * request set it waits for the clear) */
static int early(void) { PA; return a->planned && (s32)(a->rclk - a->due) < 0; }
static int plays(const struct pch *p) { return p->mode == P_MAN && !p->last && early(); }
void paula_sync(u32 m)                  /* before AUDx requests are cleared, or ADKCON changes (31): the channels of mask m up to now */
{
	PA;
	int c;
	if (!runs()) return;
	a->rclk = ci_clk(0);
	if (m < 16 && early()) return;
	for (c = 0; c < 4; c++) if (m >> c & 1) bring(c, smp());
}
void paula_adk(u16 v)
{
	PA;
	int c;
	if (!((v ^ adkcon) & 0x00FF)) { adkcon = v; return; }
	paula_sync(31); adkcon = v;
	for (c = 0; c < 4; c++) rate(&a->pc[c]);
	a->due = a->rclk; a->planned = 0; ev_aud(0);
}
/* by hand: AUDxDAT was written or the request cleared: an idle channel starts (run), one that waits goes on */
static void kick(int c, int ack)
{
	PA;
	struct pch *p = &a->pc[c];
	u32 s;
	if (plays(p)) return;
	if (p->mode == P_DMA) {                                 /* the next end counts for a program that polls */
		if (!(intena & (0x80 << c))) { a->planned = 0; (void)paula_next(a->rclk); }
		return;
	}
	if (!runs()) a->rclk = ci_clk(0);
	s = smp();
	if (p->mode == P_IDLE && (!p->dw || intreq & (0x80 << c))) return;
	run(c, s);
	if (ack || !p->dw) wake(p, s);          /* written while a word plays, it changes no time */
}
void paula_ack(u16 v) { int c; for (c = 0; c < 4; c++) if (v & (0x80 << c)) kick(c, 1); }      /* behind paula_sync */
void paula_dmacon(u16 old, u16 now)
{
	PA;
	u32 s;
	int c;
	if (!(old & 0x200)) old = 0;
	if (!(now & 0x200)) now = 0;
	if (!((old ^ now) & 15)) return;
	a->rclk = ci_clk(0); s = smp();
	for (c = 0; c < 4; c++) {
		struct pch *p = &a->pc[c];
		if (!((old ^ now) >> c & 1)) continue;
		bring(c, s);
		p->dw = p->good = 0;                    /* a word from before DMA starts nothing (run) */
		if (now >> c & 1) {
			if (p->mode == P_IDLE) run(c, s + 2);       /* the held sample stays until the first word is there */
			latch(p, c);
			p->mode = P_DMA; p->pos = p->end = p->npos; p->last = 2;
			p->frac = 0; p->alt = 0; p->fade = 0; p->t = s + 2;
		} else if (p->last == 2) p->mode = P_IDLE;       /* not begun */
		else {                                  /* the word in hand and the one fetched behind it (AUDxDAT) */
			const u16 *a = (const u16 *)((u32)p->pos & ~1u);
			u32 odd = (u32)p->pos & 1;
			CW(0x0AA + c * 16) = (const u8 *)(a + 1) < p->end ? a[1] : *(const u16 *)p->npos;
			p->w = *a; p->pos = (const u8 *)&p->w + odd; p->end = (const u8 *)&p->w + 2;
			p->mode = P_MAN; p->last = 0; p->dw = 1; p->dl = cpu() - 65536u;
		}
		rate(p);
		wake(p, s);
	}
}
void paula_reg(u32 off, u16 v)          /* AUDxLC, AUDxLEN, AUDxPER, AUDxVOL, AUDxDAT; the cell is written here */
{
	PA;
	int c = (int)((off - 0x0A0) >> 4);
	struct pch *p = &a->pc[c];
	u32 s;
	a->rclk = runs() ? ci_clk(0) : a->pclk;
	if ((off & 15) == 10 && p->mode == P_MAN && (intreq & (0x80 << c) || plays(p))) { CW(off) = v; p->dw = 1; return; }
	s = smp();
	bring(c, s);
	CW(off) = v;
	switch (off & 15) {
	case 6: p->per = v ? v : 65536; rate(p); if (p->mode) wake(p, s); break;
	case 8:
		p->vol = (u16)vol_of(v);
		if (p->mode == P_IDLE && (s8)p->w) { p->fade = FADE; a->live = s + 2 * FADE; }
		break;
	case 10: if (p->mode != P_DMA) { p->dw = 1; kick(c, 0); } break;
	}
}

/* ---- audio.c's mixer (tick) ---- */
int paula_busy(void) { PA; return a->pc[0].mode | a->pc[1].mode | a->pc[2].mode | a->pc[3].mode; }
/* Filters, by shifts (a 68040's multiplication takes 16 to 20 clocks): the A500's fixed low-pass a += 3/4 (x - a), 1 - exp(-2 pi
 * 4900 / fs) = 0.749; the LED's a += 5/8 (x - b), b += 5/8 (a - b): within 0.9 dB of a Butterworth low-pass of 3275 Hz up to
 * 6 kHz, -13.8 dB at 8 kHz (the analogue one: -15.6) */
static __attribute__((noinline, optimize("O2"))) void lowpass(s16 *o, int n, s32 *f, int led)
{
	s32 a = f[0], b = f[1], t;
	if (!led) for (; n; n--) { t = *o - a; a += t - (t >> 2); *o++ = (s16)a; }
	else for (; n; n--) {
		t = *o - b; a += (t >> 1) + (t >> 3);
		t = a - b; b += (t >> 1) + (t >> 3);
		*o++ = (s16)(b + 1);                             /* the shifts round down: silence stays at 0 */
	}
	f[0] = a; f[1] = b;
}
/* The sound chip asks for more than has been made (at a sound's start, or behind a tick held off): the channels up to now, then the
 * mixer waits, for its FIFO is filled ahead; after 32 ticks (8 ms) there is a gap */
int paula_short(int n)
{
	PA;
	if (a->roll && (int)(a->now - a->rd) < n) {
		a->rclk = ci_clk(0); sync();
		if ((int)(a->now - a->rd) < n && ++a->wait < 32) return 1;
	}
	a->wait = 0;
	return 0;
}
/* the ring's next n samples, silence where it has none, through the filters at work: the LED's at every level that is heard,
 * the A500's fixed one at Maximum */
void paula_render(s16 *l, s16 *r, int n)
{
	PA;
	int k = (int)(a->now - a->rd), x = a->top - k, m = n, on;
	s16 *sd[2] = { l, r };
	u32 rd = a->rd, *g = (u32 *)ring;
	if (!a->roll) {                                          /* begins where it was filled as far as it is while it runs: */
		if (x > n || !ring) x = n;                       /* the servo has nothing to make up, the pitch is right at once */
		a->roll = x < n;
		for (; x > 0; x--, n--) *l++ = *r++ = 0;
	} else a->top = x < 0 ? k : a->top - (x >> 5);
	on = a->roll;
	if (k < n) { a->roll = 0; paula_under_c++; } else k = n;
	for (n -= k; k > 0; k--) {
		u32 *o = &g[rd++ & (RN - 1)], w = *o;
		*o = 0; *l++ = (s16)(w >> 16); *r++ = (s16)w;
	}
	for (; n > 0; n--) *l++ = *r++ = 0;
	a->rd = rd;
	x = on && paula_level && !(ciaa_p[0] & 2);
	for (k = 0; on && k < 2; k++) {
		if (paula_level > 2) lowpass(sd[k], m, a->f[k], 0);
		if (x) {
			if (!a->led) a->f[k][1] = a->f[k][2] = *sd[k];           /* comes on: from the level it finds */
			lowpass(sd[k], m, &a->f[k][1], 1);
		}
	}
	a->led = (u8)x;
}

/* diagnostic table part (diag.h) */
#include "diag.h"
static const struct dx_ent dx_paula[] = {
	DX_F(D_P_POS, pa_v.pc, pos, DG_PAULA), DX_F(D_P_END, pa_v.pc, end, DG_PAULA), DX_F(D_P_PER, pa_v.pc, per, DG_PAULA),
	DX_F(D_P_VOL, pa_v.pc, vol, DG_PAULA), DX_F(D_P_MODE, pa_v.pc, mode, DG_PAULA), DX_V(D_PAULA_MIXER, paula_mixer, DG_PAULA),
	DX_V(D_PAULA_LAG, pa_v.fill, DG_PAULA), DX_V(D_AUD_IRQS, aud_irqs_c, DG_PAULA), DX_V(D_PAULA_UNDER, paula_under_c, DG_PAULA),
	DX_V(D_PAULA_LEVEL, paula_level, DG_PAULA),
};
const struct dx_part dx_part_paula = { dx_paula, DX_N(dx_paula) };

/* save states (sav.c; docs/cartridge.md "Save states"): the channels (DMA place and fraction, period, volume, the
 * word in hand), the ring, and the output's clock with the filters */
const struct sv_ent sv_paula[] = {
	{ 0x60, SVF_LIVE, sizeof pa_v.pc, pa_v.pc }, { 0x61, SVF_PTR, RN * 4, &ring }, { 0x62, SVF_LIVE, __builtin_offsetof(struct pst, wait), &pa_v }, { 0 }
};
