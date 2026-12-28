/* macsound.audio: AHI's sound through the Mac's sound chip. The chip belongs to the cartridge's mixer
 * (cart/devices/audio.c), which makes its samples from Paula's channels and from a hook that a player registers in the
 * handoff page (cd32/cdda.h). The driver is such a hook: AHI's mixing routine fills a ring in a software interrupt,
 * the mixer takes the samples out of it, and Paula, a CD's audio track and AHI are heard together.
 * What a driver has to do: ahi_sub.doc. docs/ahi.md. */
#define AHI_DRIVER
#include "ahidrv.h"

#define SLOT    ((volatile u32 *)0x00F7F100 + CDDA_SLOT)
#define HANDOFF ((volatile u32 *)0x00F7F000)
#define AOSH    0x414F5348u     /* the handoff page is the cartridge's (cdda.h CDDA_BY_DRIVE) */

#define LEVEL   720             /* samples kept in the ring, 32.4 ms. The mixer fills the chip's empty FIFO in one go, up to
				 * 512 + 47 samples (audio.c FIFO, CHUNK), while no software interrupt comes; from one
				 * vertical blank to the next (20 ms) qemu's sound chip takes three pieces of 10 ms, 667 */
#define PASS_US 3000            /* from the end of one pass to the next */
#define LEAD_US 5000            /* from Start to the first pass: the mixer has by then filled the chip's empty FIFO with
				 * silence, and does not take 512 samples at once from the first tone */
#define LATE    100             /* the timer's reply is late when the mixer has asked for as many samples, 4.5 ms, since the request */
#define TEST_US 60000           /* in which the mixer has to ask for a sample */
#define CLIP    32512           /* the mixer's clip (cdda.h cdda_add) */

static struct macsound snd;             /* the hook in the slot */
static volatile u32 below;              /* the hook of a CD's player, called before this one's samples are added */
static struct ctrl *owner;
static s16 *ring;                       /* pairs, left and right */
static u32 mask;                        /* their number, a power of two, less one */
static volatile u32 in, out;            /* pairs mixed and played since Start */
static s16 *buf;                        /* AHI's mixing routine writes here */
static s32 volume = 0x10000;
static volatile u8 playing, pending, fed;       /* pending: the timer has the request; fed: the first pass is over */
static u32 sent;                        /* the samples the mixer had asked for when the request went out */
static struct port tport;
static struct intr tint, vint;          /* the software interrupt; the vertical blank's server */
static struct treq treq;

static u32 ex(s32 lvo, u32 d0, u32 d1, u32 a0, u32 a1)
{
	u32 r[4] = { d0, d1, a0, a1 };
	return lvo_call(EXECBASE, lvo, r);
}
#define Disable()               ex(-120, 0, 0, 0, 0)
#define Enable()                ex(-126, 0, 0, 0, 0)
#define Forbid()                ex(-132, 0, 0, 0, 0)
#define Permit()                ex(-138, 0, 0, 0, 0)
#define AddIntServer(n, i)      ex(-168, (n), 0, 0, (u32)(i))
#define RemIntServer(n, i)      ex(-174, (n), 0, 0, (u32)(i))
#define Cause(i)                ex(-180, 0, 0, 0, (u32)(i))
#define FindName(l, n)          ex(-276, 0, 0, (l), (u32)(n))
#define GetMsg(p)               ex(-372, 0, 0, (u32)(p), 0)
#define OpenDevice(n, u, r)     ex(-444, (u), 0, (u32)(n), (u32)(r))
#define CloseDevice(r)          ex(-450, 0, 0, 0, (u32)(r))
#define DoIO(r)                 ex(-456, 0, 0, 0, (u32)(r))
#define AbortIO(r)              ex(-480, 0, 0, 0, (u32)(r))
#define CreateMsgPort()         ex(-666, 0, 0, 0, 0)
#define DeleteMsgPort(p)        ex(-672, 0, 0, (p), 0)
#define AllocVec(n)             ex(-684, (n), MEMF_PUBLIC, 0, 0)
#define FreeVec(p)              ex(-690, 0, 0, 0, (u32)(p))

/* ---- the slot ---- */
/* Disable() keeps every task and every player's interrupt out, the VIA1 tick alone (IPL 6) can come between the two
 * stores (cdda.h). What the slot holds goes into the cell, 0 as well: a CD that has ended leaves nothing behind. */
static void enter(void)
{
	Disable();
	if (*SLOT != (u32)&snd) { below = *SLOT; *SLOT = (u32)&snd; }
	Enable();
}
static void leave(void)
{
	Disable();
	if (*SLOT == (u32)&snd) { *SLOT = below; below = 0; }
	Enable();
}

static short add(int sum, int s)
{
	sum += s >> 1;                  /* 128 to a step of the chip: full scale is its 127 steps */
	return (short)(sum > CLIP ? CLIP : sum < -CLIP ? -CLIP : sum);
}
/* the mixer's call (IPL 6; no exec function here) */
static void mix(struct cdda_hook *h, short *l, short *r, int n)
{
	struct cdda_hook *cd = (struct cdda_hook *)below;
	u32 o = out, k = in - o;
	int i;
	snd.heard += (u32)n;
	if (cd && cd != h && cd->magic == CDDA_MAGIC) cd->mix(cd, l, r, n);
	if (k > (u32)n) k = (u32)n;
	for (i = 0; i < (int)k; i++) {
		const s16 *s = ring + 2 * ((o + (u32)i) & mask);
		l[i] = add(l[i], s[0]);
		r[i] = add(r[i], s[1]);
	}
	out = o + k;
	if (k < (u32)n && playing && fed) snd.missed += (u32)n - k;
}

/* ---- the software interrupt ---- */
static void send(u32 us)
{
	u32 r[4] = { 0, 0, 0, (u32)&treq };
	pending = 1; sent = snd.heard;
	treq.command = TR_ADDREQUEST; treq.flags = 0; treq.error = 0;
	treq.secs = 0; treq.micros = us;
	lvo_call(treq.device, -30, r);  /* BeginIO: allowed in an interrupt (timer.doc TR_ADDREQUEST) */
}
/* The timer's reply can come up to 92 ms late, when CIA-A's timer B wraps: with fewer than 20 counts left to a request's
 * end timer.device starts no timer but sets TimerINT and INTREQ's PORTS ([V40] kickstart/timer/micro.asm
 * RethinkMicroTimer), and set from within the PORTS chain both wait for the next interrupt of that level, because
 * cia.resource looks at TimerINT once and exec clears PORTS after the chain ([V40] kickstart/cia/resource.asm
 * Dispatcher, kickstart/exec/interrupts.asm IntServer, "This is really a bug"). So the vertical blank causes the
 * software interrupt when the reply is late, and a pass fills the ring whichever of the two it comes from. */
void drv_vblank(void)
{
	if (playing && pending && snd.heard - sent > LATE) Cause(&tint);
}
/* Fills the ring up to LEVEL. AHI's limit for the processor's time is taken for a filling as a whole: PreTimer compares
 * the time from the last PreTimer to PostTimer with the time since that PreTimer (ahi.device 4.180), and around each piece of
 * a filling, one straight after the other, that is nearly 1 as soon as the mixer's interrupt falls into a piece. A
 * mixing routine slower than the sound stops at 2 * LEVEL samples, and the tasks get PASS_US before the next pass. */
static void fill(struct ctrl *c)
{
	u32 k = !(u16)ctrl_call(c->pre_timer, c), all = 0;      /* 0: too much of the processor is used, silence */
	while (playing && in - out < LEVEL && all < 2 * LEVEL) {
		u32 n, i, o = in;
		hook_call(c->player_func, c, 0);
		if (k) hook_call(c->mixer_func, c, buf);
		n = c->buff_samples;
		if (n > c->max_buff_samples) n = c->max_buff_samples;
		for (i = 0; i < n; i++) {
			s16 *d = ring + 2 * ((o + i) & mask);
			const s16 *s = c->buff_type == AHIST_S16S ? buf + 2 * i : buf + i;
			d[0] = k ? (s16)(s[0] * volume >> 16) : 0;
			d[1] = k ? (s16)(s[c->buff_type == AHIST_S16S] * volume >> 16) : 0;
		}
		in = o + n; all += n;
		if (!n) break;
	}
	ctrl_call(c->post_timer, c);
	fed = 1;
}
void drv_pass(void)
{
	if (GetMsg(&tport)) pending = 0;
	if (!playing) return;
	enter();                        /* a CD's player that stored late has taken the slot */
	if (in - out < LEVEL) fill(owner);
	if (playing && !pending) send(PASS_US);
}

/* ---- the driver's functions ---- */
/* allowed in the player's function, which runs in the software interrupt: nothing is freed */
void drv_stop(u32 flags)
{
	if (!(flags & AHISF_PLAY)) return;
	playing = 0;
	leave();
}
static void free_buffers(void)
{
	if (buf) FreeVec(buf);
	if (ring) FreeVec(ring);
	buf = ring = 0;
}
void drv_free(struct ctrl *c)
{
	if (!c || c != owner) return;   /* AllocAudio has failed, or was not called */
	drv_stop(AHISF_PLAY);
	if (treq.device) {
		if (pending) AbortIO(&treq);
		while (pending) ;       /* the reply comes through the software interrupt */
		CloseDevice(&treq);
		RemIntServer(INTB_VERTB, &vint);
		treq.device = 0;
	}
	free_buffers();
	owner = 0;
}
/* 1: the mixer has asked for samples, there is a sound chip in use */
static int mixer_runs(void)
{
	struct treq t = treq;
	u32 p = CreateMsgPort(), h = snd.heard;
	if (!p) return 0;
	in = out = 0;
	enter();
	t.port = p; t.command = TR_ADDREQUEST; t.secs = 0; t.micros = TEST_US;
	DoIO(&t);
	leave();
	DeleteMsgPort(p);
	return snd.heard != h;
}
u32 drv_alloc(struct ctrl *c)
{
	u32 dev, taken;
	if (HANDOFF[0] != AOSH) return AHISF_ERROR;
	Forbid();
	dev = FindName(EXECBASE + DEVICELIST, "ahi.device");
	taken = owner || (dev && *(u16 *)(dev + 20) < 4);       /* LIB_VERSION: PreTimer and PostTimer */
	if (!taken) owner = c;
	Permit();
	if (taken) return AHISF_ERROR;
	snd.h.magic = CDDA_MAGIC; snd.h.mix = mix; snd.h.under = &below;
	tint.type = NT_INTERRUPT; tint.name = (u32)idstring; tint.code = (u32)softint_entry;
	tport.type = NT_MSGPORT; tport.flags = PA_SOFTINT; tport.softint = (u32)&tint;
	tport.head = (u32)&tport.tail; tport.tail = 0; tport.tailpred = (u32)&tport.head;
	treq.port = (u32)&tport; treq.length = sizeof treq;
	if (OpenDevice("timer.device", UNIT_MICROHZ, &treq)) { treq.device = 0; owner = 0; return AHISF_ERROR; }
	vint.type = NT_INTERRUPT; vint.name = (u32)idstring; vint.code = (u32)vblank_entry;
	AddIntServer(INTB_VERTB, &vint);
	if (!mixer_runs()) { drv_free(c); return AHISF_ERROR; }
	snd.heard = snd.missed = 0;
	volume = 0x10000;               /* the last program's volume is not the next one's */
	c->mix_freq = RATE;
	return AHISF_MIXING | AHISF_TIMING | AHISF_KNOWSTEREO;
}
u32 drv_start(u32 flags, struct ctrl *c)
{
	u32 n;
	if (!(flags & AHISF_PLAY)) return AHIE_OK;      /* it does not record */
	drv_stop(AHISF_PLAY);
	free_buffers();
	for (n = 512; n < LEVEL + c->max_buff_samples + 1; n <<= 1) ;
	buf = (s16 *)AllocVec(c->buff_size);
	ring = (s16 *)AllocVec(n * 4);
	if (!buf || !ring) { free_buffers(); return AHIE_NOMEM; }
	mask = n - 1; in = out = 0; fed = 0;
	Disable();
	playing = 1;
	enter();
	if (!pending) send(LEAD_US);
	Enable();
	return AHIE_OK;
}
u32 drv_getattr(u32 attr, u32 arg, u32 def, struct ctrl *c)
{
	(void)arg;                      /* there is one rate and one output */
	switch (attr) {
	case AHIDB_BITS:                return 8;
	case AHIDB_FREQUENCIES:         return 1;
	case AHIDB_FREQUENCY:           return RATE;
	case AHIDB_INDEX:               return 0;
	case AHIDB_AUTHOR:              return (u32)"";     /* no project name on the Amiga side (docs/release.md) */
	case AHIDB_COPYRIGHT:           return (u32)"";
	case AHIDB_VERSION:             return (u32)idstring;
	case AHIDB_ANNOTATION:          return (u32)"Mixed with the sound of Paula and of audio CDs";
	case AHIDB_RECORD:
	case AHIDB_FULLDUPLEX:          return 0;
	case AHIDB_REALTIME:            return 1;
	case AHIDB_MAXPLAYSAMPLES:      return LEVEL + (c ? c->max_buff_samples : 0);   /* c may be 0 (ahi_sub.doc) */
	case AHIDB_MINOUTPUTVOLUME:     return 0;
	case AHIDB_MAXOUTPUTVOLUME:     return 0x10000;
	case AHIDB_OUTPUTS:             return 1;
	case AHIDB_OUTPUT:              return (u32)"Macintosh sound output";
	}
	return def;
}
u32 drv_control(u32 attr, u32 arg)
{
	if (attr == AHIC_OUTPUTVOLUME) {
		s32 v = (s32)arg;
		volume = v < 0 ? 0 : v > 0x10000 ? 0x10000 : v;
		return 1;
	}
	return attr == AHIC_OUTPUTVOLUME_QUERY ? (u32)volume : 0;
}
