/* ADB game pads on the Amiga's joystick port 2, or where the user has put the pad (HWINFO[17] bits 10-11; docs/devices.md "Game pads (ADB)"). A module of the boot disk
 * (cart/bootmenu/bm_calls.h BMOD_PAD), loaded only when stage 2 found a pad (s2pad.c, pad.h) and kept.
 *
 * The cartridge's ADB driver asks the keyboard at address 2 and the mouse at 3; it calls pad_event at the end of every
 * transaction (cart/adb.c adb_logit, pad_fn), at IPL 6. pad_event has the pad asked after the mouse, through the driver's
 * one-shot request (diag.h D_ADB_REQ). What the pad answers goes into joy_bits, which every way
 * to read the port is made from (JOY1DAT, CIA-A PRA bit 7, POTINP, the CD32 pad's serial protocol, lowlevel.library).
 *
 * The replies are those of https://github.com/lampmerchant/tashnotes, macintosh/adb/protocols (measured on the devices
 * by its authors, no maker's document); none was tried on a real pad here. */
#include "../cart/bootmenu/bm_calls.h"
#include "../cart/diag.h"
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef short s16;
#include "pad.h"

/* cart/vecs.h: the bits of joy_bits */
enum { JOY_UP, JOY_DOWN, JOY_LEFT, JOY_RIGHT, JOY_RED, JOY_BLUE, JOY_GREEN, JOY_YELLOW, JOY_PLAY, JOY_FWD, JOY_RWD, JOY_N };
#define JOY_ON_PAD 2                       /* cart/adb.c joy_on: bit 0 the keyboard's layer, bit 1 a pad */
#define TALK0(a)   ((u8)((a) << 4 | 0x0C))

/* Talk R0 of each type: its length and the bit of each direction and button, 0 = down; bit 0 is the last bit of the
 * reply, NO: has none. Sticks and the SideWinder's hat: stick() */
#define NO 0xFF
static const struct { u8 len, bit[JOY_N]; } fmt[] = {
	/*                    up  dn  lt  rt  red blu grn yel ply fwd rwd */
	{ 0, { 0 } },
	[PAD_GAMEPAD]    = { 2, { 11,  9,  8, 10, 13, 12, 14, 15, NO, NO, NO } },
	[PAD_MOUSESTICK] = { 7, { NO, NO, NO, NO,  2,  0,  1,  3,  4, NO, NO } },      /* or 3 bytes, the buttons last too */
	[PAD_BLACKHAWK]  = { 8, { NO, NO, NO, NO, 43, 42, 41, 40, NO, NO, NO } },
	[PAD_FIREBIRD]   = { 8, { 43, 44, 47, 40, 42, 45, 46, 41, NO, NO, NO } },      /* the directions: its hat */
	[PAD_MACALLY]    = { 5, { NO, NO, NO, NO,  0,  1, NO, NO, NO, NO, NO } },
	[PAD_SIDEWINDER] = { 7, { NO, NO, NO, NO, 12, 13, 14, 15, 52, 53, 54 } },
	[PAD_PIPPIN]     = { 4, { 10, 13, 11, 12, 14,  8, 15,  9,  1, 23, 31 } },
};
#define TYPES (sizeof fmt / sizeof fmt[0])

static volatile u8 *adb_req, *joy_on, *joy_layout;
static volatile u32 *joy_bits;
static u32 last;                           /* the bits of joy_bits the pad holds */
static u8 type, talk, port;                /* port: the pad's place (cart/adb.c joy_bits) */

/* a stick's position: a direction from half of the way on */
static u32 axes(int x, int y, int lo, int hi)
{
	return (y < lo ? 1u << JOY_UP : y > hi ? 1u << JOY_DOWN : 0) | (x < lo ? 1u << JOY_LEFT : x > hi ? 1u << JOY_RIGHT : 0);
}
static u32 stick(const u8 *b, u32 len)
{
	/* centre, up, up-right, right ... up-left */
	static const u8 hat[9] = { 0, 1, 9, 8, 10, 2, 6, 4, 5 };
	u32 h;
	switch (type) {
	case PAD_MOUSESTICK:                   /* 16 bits, signed, about 600 each way; the short form 8 bits, $80 the centre */
		if (len < 7) return axes(b[0], b[1], 0x40, 0xBF);
		return axes((s16)(b[2] << 8 | b[3]), (s16)(b[4] << 8 | b[5]), -300, 300);
	case PAD_BLACKHAWK:
	case PAD_FIREBIRD:
		return axes(b[3], b[4], 0x40, 0xBF);
	case PAD_MACALLY:
		return axes(b[3] << 8 | b[1], b[2] << 8 | b[0], 0x100, 0x2FF);
	case PAD_SIDEWINDER:
		h = b[3] >> 4;
		return axes((b[0] & 15) << 6 | b[1] >> 2, (b[1] & 3) << 8 | b[2], 0x100, 0x2FF) | (h < 9 ? hat[h] : 0);
	}
	return 0;
}

/* a reply's directions and buttons; of a reply longer than the table's the first bytes count */
static u32 decode(const u8 *b, u32 len)
{
	u32 i, n = fmt[type].len, r;
	if (type == PAD_MOUSESTICK && len < 7) n = 3;
	r = stick(b, len);
	for (i = 0; i < JOY_N; i++) {
		u32 k = fmt[type].bit[i];
		if (k != NO && !(b[n - 1 - (k >> 3)] >> (k & 7) & 1)) r |= 1u << i;
	}
	/* the buttons the layout has, as cart/adb.c joy_fn */
	return r & (*joy_layout == 0 ? (1u << JOY_BLUE) - 1 : *joy_layout == 1 ? (1u << JOY_GREEN) - 1 : (1u << JOY_N) - 1);
}

static void pad_event(struct dx_adb *e)
{
	/* the layer was set anew, by its key or a program's record (adb.c joy_set): what the pad holds is down still */
	if (!port) *joy_on |= JOY_ON_PAD;
	*joy_bits |= last;
	/* no data: nothing has changed since the reply before */
	if (e->cmd == talk && e->len != 0xFF && e->len >= (type == PAD_MOUSESTICK ? 3 : fmt[type].len)) {
		u32 now = decode(e->b, e->len);
		*joy_bits = (*joy_bits & ~last) | now;
		last = now;
	}
	/* the pad after the mouse; the driver goes on with the keyboard by itself, and to the mouse after a pause (PAD_WAIT) */
	if (e->cmd == TALK0(3) && !*adb_req) *adb_req = talk;
}

/* a cell of the diagnostic table with a value of size bytes, or 0 */
static void *cell(const struct dx_tab *t, u32 id, u32 size)
{
	u32 p, i;
	if (t && t->magic == DX_MAGIC && t->version == DX_VERSION)
		for (p = 0; p < t->nparts && p < 8; p++)
			for (i = 0; i < t->part[p].n; i++)
				if (t->part[p].ent[i].id == id) return t->part[p].ent[i].size == size ? (void *)t->part[p].ent[i].addr : 0;
	return 0;
}

__attribute__((section(".text.entry"))) void *pad_init(const struct bm_calls *c)
{
	u32 w = c->hwinfo[22];
	type = (u8)PAD_HW_TYPE(w);
	talk = TALK0(PAD_HW_ADDR(w));
	adb_req = cell(c->dx_tab, D_ADB_REQ, 1);
	joy_on = cell(c->dx_tab, D_JOY_ON, 1);
	joy_layout = cell(c->dx_tab, D_JOY_LAYOUT, 1);
	joy_bits = cell(c->dx_tab, D_JOY_BITS, 4);
	port = (u8)(c->hwinfo[17] >> 10 & 3);
	if (!type || type >= TYPES || !PAD_HW_ADDR(w) || !adb_req || !joy_on || !joy_layout || !joy_bits) return 0;
#ifndef RELEASE
	c->puts("[pad] type "); c->dec(type); c->puts(", address "); c->dec(PAD_HW_ADDR(w)); c->puts(!port ? ": on port 2\n" : port == 1 ? ": on port 1\n" : port == 2 ? ": stick 3\n" : ": stick 4\n");
#endif
	joy_bits += port;
	return pad_event;
}
