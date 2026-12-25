/* ADB game pads (stage 2; pad/pad.h: the types and the result in HWINFO[22]).
 * A pad starts as a keyboard, a mouse or a device of its own and is switched to its pad mode by a request of the
 * driver its maker shipped. It is looked for here, while the Mac's ADB Manager runs: the cartridge's own ADB driver
 * asks only the keyboard at address 2 and the mouse at 3 and can send no data.
 * The devices' answers are those of https://github.com/lampmerchant/tashnotes, macintosh/adb/protocols (measured on
 * the devices by its authors, no maker's document); none was tried on a real pad here.
 * Asking is harmless: a device ignores a request for a handler ID it does not know and goes on with its own (Inside
 * Macintosh: Devices, chapter 5, "Default ADB Device Address and Device Handler Identification"), and Talk R3 after each
 * request says what it did.
 * A Mac's only keyboard and its only mouse are not asked: a pad in their place stays the keyboard or mouse. */
#include "s2video.h"
#include "pad/pad.h"

extern long mac_countadbs(void);           /* mactrap.inc */
extern long mac_getindadb(u32 index, void *blk);
extern long mac_adbop(u32 cmd, u8 *buf, volatile u8 *done);

#define TICKS     LM32(0x16A)
#define ADB_WAIT  10                       /* Ticks for one transaction */
#define ADB_FREE0 8                        /* addresses 8 to 14: for devices moved from their own */
#define ADB_FREE1 14
#define LISTEN    0x8
#define TALK      0xC
#define H_MOVE    0xFE                     /* handler ID of a Listen R3: take the address, if no collision was seen */

struct dev { u8 handler, orig, addr; };    /* handler and original address as the Mac ROM found them */
static struct dev dv[16];
static int dv_n;
static u8 buf[12];                         /* length, then up to 8 data bytes */
static volatile u8 done;
static u8 dead;                            /* the ADB Manager did not finish a transaction: nothing is sent any more */

static int op(u32 addr, u32 cmd)
{
	u32 t, n = 0;
	if (dead) return 0;
	done = 0;
	t = TICKS;
	if (mac_adbop(addr << 4 | cmd, buf, &done)) { dead = 1; return 0; }
	while (!done && TICKS - t < ADB_WAIT && ++n < 100000000) ;   /* n: Ticks stands still */
	if (!done) { dead = 1; return 0; }
	return 1;
}

/* the reply's length; its bytes from buf[1] on */
static u32 talk(u32 addr, u32 reg) { return op(addr, TALK | reg) ? buf[0] : 0; }

/* the handler ID, 0: no device */
static u32 r3(u32 addr) { return talk(addr, 3) >= 2 ? buf[2] : 0; }

/* Listen R3 with the device's own upper bits (service request enable), read just before, and the address given: the one
 * in the reply of Talk R3 is random. */
static int set_r3(u32 at, u32 addr, u32 handler)
{
	if (!r3(at)) return 0;
	buf[0] = 2; buf[1] = (u8)((buf[1] & 0xF0) | addr); buf[2] = (u8)handler;
	return op(at, LISTEN | 3);
}

static int ask(u32 addr, u32 handler) { return set_r3(addr, addr, handler) && r3(addr) == handler; }

/* one device to a free address, confirmed by both addresses */
static int move(u32 from, u32 to)
{
	u32 h = r3(from);
	return h && set_r3(from, to, H_MOVE) && r3(to) == h && !r3(from) && !dead;
}

/* The pad at address own (2 or 3) goes to the free address to, the keyboard or mouse at oth to own. 0: not confirmed,
 * and the moves made are undone. */
static int swap(u32 own, u32 oth, u32 to)
{
	if (!move(own, to)) { if (!r3(own)) move(to, own); return 0; }
	if (move(oth, own)) return 1;
	if (!r3(oth)) move(own, oth);
	move(to, own);
	return 0;
}

static int same3(u32 a, u32 b, u32 c) { return buf[1] == a && buf[2] == b && buf[3] == c; }

/* the pad type of a device, which is in its pad mode then; other: a second device has the same original address */
static u32 pad_type(const struct dev *d, int other)
{
	u32 a = d->addr, h;
	if (d->orig == 4) return d->handler == 0x5D ? PAD_SIDEWINDER : 0;
	if (d->orig == 5) {
		if (d->handler != 0x03) return 0;
		/* Register 1: $5555 mouse mode, $AAAA joystick mode. Writing $5555 in mouse mode switches, in joystick mode it
		 * changes nothing. */
		buf[0] = 2; buf[1] = buf[2] = 0x55;
		if (!op(a, LISTEN | 1)) return 0;
		return talk(a, 1) == 2 && buf[1] == 0xAA && buf[2] == 0xAA ? PAD_MACALLY : 0;
	}
	if (!other) return 0;
	/* the handler ID asked for counts as well as the original one: a pad may keep it over a restart */
	if (d->orig == 2)
		return (d->handler == 0x02 || d->handler == 0x34) && ask(a, 0x34) ? PAD_GAMEPAD : 0;
	if (d->orig != 3 || (d->handler != 0x01 && d->handler != 0x4E && d->handler != 0x23 && d->handler != 0x46)) return 0;
	h = r3(a);                         /* as it is now: the Mac ROM tries 4 and 2 on every mouse (CrsrDev.a) */
	if (!h) return 0;
	if (ask(a, 0x4E)) {
		if (talk(a, 1) == 3) {
			if (same3(0x0A, 0x06, 0x01)) return PAD_BLACKHAWK;
			if (same3(0x0A, 0x01, 0x30)) return PAD_FIREBIRD;
		}
		ask(a, h);
		return 0;
	}
	if (ask(a, 0x23)) return PAD_MOUSESTICK;
	if (ask(a, 0x46)) return PAD_PIPPIN;
	return 0;
}

#ifdef RELEASE
#define pad_name(type) 0
#else
static const char *pad_name(u32 type)
{
	switch (type) {
	case PAD_GAMEPAD:    return "Gravis GamePad";
	case PAD_MOUSESTICK: return "Gravis MouseStick II";
	case PAD_BLACKHAWK:  return "Gravis Blackhawk";
	case PAD_FIREBIRD:   return "Gravis Firebird";
	case PAD_MACALLY:    return "MacAlly JoyStick";
	case PAD_SIDEWINDER: return "Microsoft SideWinder 3D Pro";
	default:             return "Pippin controller";
	}
}
#endif

/* The first pad found, in its pad mode and at an address of its own: its bits of HWINFO[22], 0: none. */
u32 pad_search(void)
{
	long n = mac_countadbs(), i, a;
	u32 used = 0, type = 0, to;
	int k, j, other;
	u8 blk[10];                        /* ADBDataBlock: handler ID, original address, service routine, data area */

	for (i = 1; i <= n && dv_n < 16; i++) {
		a = mac_getindadb((u32)i, blk);
		if (a <= 0 || a > 15) continue;
		dv[dv_n].handler = blk[0]; dv[dv_n].orig = blk[1]; dv[dv_n].addr = (u8)a; dv_n++;
		used |= 1u << a;
	}
	for (k = 0; k < dv_n && !dead; k++) {
		struct dev *d = &dv[k];
		u32 h;
		for (other = -1, j = 0; j < dv_n; j++)
			if (j != k && dv[j].orig == d->orig && other < 0) other = j;
#ifdef PADSIM
		/* test build: of two devices with original address 3 the one at 3 counts as that pad, without being asked */
		h = 0;
		type = d->orig == 3 && d->addr == 3 && other >= 0 ? PADSIM : 0;
#else
		h = d->orig == 2 || d->orig == 3 ? r3(d->addr) : 0;
		type = pad_type(d, other >= 0);
#endif
		if (!type) continue;
		/* the cartridge's driver looks for the keyboard at 2 and the mouse at 3 */
		if ((d->orig != 2 && d->orig != 3) || d->addr != d->orig) break;
		for (to = ADB_FREE0; to <= ADB_FREE1 && ((used >> to & 1) || r3(to)); to++) ;
		if (to <= ADB_FREE1 && swap(d->addr, dv[other].addr, to)) { d->addr = (u8)to; break; }
		if (h) ask(d->addr, h);        /* the keyboard or mouse it was */
		type = 0;
	}
	if (dead) type = 0;
	puts_("[s2] ADB pad: ");
	if (type) { puts_(pad_name(type)); puts_(", address "); dec(dv[k].addr); puts_("\n"); return PAD_HW(dv[k].addr, type); }
	puts_(dead ? "none (no answer from the ADB Manager)\n" : "none\n");
	return 0;
}
