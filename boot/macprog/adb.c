/* The keyboard and the mouse as the Mac has them: ADBOp, and what the host process has put into inq handed on at each vertical blank. */
#include "macprog.h"
static const u16 t_DoVBLTask[] = { 0xA072, 0x4E75 };
/* the keyboard and the mouse as the bus has them ("Guide to the Macintosh Family Hardware", chapter 8): address, handler */
static u8 adb_dev[2][2] = { { 2, 2 }, { 3, 1 } };
static void adb_op(u32 *r)
{
	u32 c = r[0] & 0xFF, pb = r[8], buf = ML(pb), i, reg = c & 3, len = 0;
	r[8] = buf; r[9] = ML(pb + 4); r[10] = ML(pb + 8); r[0] = c;
	if ((c & 15) == 0) { adb_dev[0][0] = 2; adb_dev[1][0] = 3; return; }           /* SendReset */
	for (i = 0; i < 2; i++) {
		if (adb_dev[i][0] != c >> 4) continue;
		if ((c & 12) == 12 && reg == 3) { len = 2; MB(buf + 1) = 0x60 | adb_dev[i][0]; MB(buf + 2) = adb_dev[i][1]; }
		if ((c & 12) == 12 && reg == 2 && !i) { len = 2; MB(buf + 1) = 0xFF; MB(buf + 2) = 0xFF; }
		if ((c & 12) == 8 && reg == 3 && (MB(buf + 2) == 0xFE || !MB(buf + 2))) { adb_dev[i][0] = MB(buf + 1) & 15; return; }
	}
	if ((c & 12) == 12) MB(buf) = len;
}
/* the keys' codes: what the Amiga's raw key code is on the Mac's bus (the reverse of ../cart/adb.c adb2ami) */
static const u8 ami2adb[128] = {
	0x32, 0x12, 0x13, 0x14, 0x15, 0x17, 0x16, 0x1A, 0x1C, 0x19, 0x1D, 0x1B, 0x18, 0x2A, 0xFF, 0x52,
	0x0C, 0x0D, 0x0E, 0x0F, 0x11, 0x10, 0x20, 0x22, 0x1F, 0x23, 0x21, 0x1E, 0xFF, 0x53, 0x54, 0x55,
	0x00, 0x01, 0x02, 0x03, 0x05, 0x04, 0x26, 0x28, 0x25, 0x29, 0x27, 0xFF, 0xFF, 0x56, 0x57, 0x58,
	0x0A, 0x06, 0x07, 0x08, 0x09, 0x0B, 0x2D, 0x2E, 0x2B, 0x2F, 0x2C, 0xFF, 0x41, 0x59, 0x5B, 0x5C,
	0x31, 0x33, 0x30, 0x4C, 0x24, 0x35, 0x75, 0xFF, 0xFF, 0xFF, 0x4E, 0xFF, 0x3E, 0x3D, 0x3C, 0x3B,
	0x7A, 0x78, 0x63, 0x76, 0x60, 0x61, 0x62, 0x64, 0x65, 0x6D, 0x47, 0x51, 0x4B, 0x43, 0x45, 0x72,
	0x38, 0x38, 0x39, 0x36, 0x3A, 0x3A, 0x37, 0x37, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
	0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
/* what the bus's device at address a would have sent: its service routine is called as the Mac's ADB Manager does (Inside Macintosh: Devices,
 * "ADB Manager Reference": d0 the command, a0 the data with its length, a1 the routine, a2 its data area). The device table, 16 entries of 12
 * bytes behind the pointer at $CF8, by ROM $A37A */
static void adb_send(u32 a, u32 b1, u32 b2)
{
	static u8 buf[4]; u32 t = ML(0xCF8), i, j[16];
	if (t - ram_base >= ram_size - 192) return;            /* the Mac's start has not made it yet */
	for (i = 0; i < 16; i++, t += 12) if (MB(t) && MB(t + 2) == a) {
		if (!ML(t + 4)) return;
		buf[0] = 2; buf[1] = b1; buf[2] = b2;
		for (u32 k = 0; k < 16; k++) j[k] = 0;
		j[0] = a << 4 | 0x0C; j[8] = (u32)buf; j[9] = ML(t + 4); j[10] = ML(t + 8); j[13] = ML(0x904); j[15] = mac_sp;
		mac_jsr(j, j[9]);
		return;
	}
}
static void input(void)
{
	u8 moved = in_move;
	if (in_move) {                     /* the pointer: its place on the screen into MTemp and RawMouse, and CrsrNew for the cursor's task */
		in_move = 0;
		MW(0x828) = in_y; MW(0x82A) = in_x; MW(0x82C) = in_y; MW(0x82E) = in_x; MB(0x8CE) = MB(0x8CF);
	}
	while (in_t != in_h) {
		struct inp e = inq[in_t & 63]; in_t++;
		if (e.key == 3) { MW(0x828) = MW(0x82C) = MW(0x830) = e.y; MW(0x82A) = MW(0x82E) = MW(0x832) = e.x; MB(0x8CE) = MB(0x8CF); }        /* MTemp, RawMouse, Mouse, CrsrNew */
		else if (e.key == 2) adb_send(3, e.code, 0x80);
		else if (ami2adb[e.code & 127] != 0xFF) adb_send(2, ami2adb[e.code & 127] | (e.code & 128), 0xFF);
	}
	mac_trap(t_DoVBLTask, 0, 0);               /* the vertical blank tasks of the display's slot, 0: the pointer is drawn in one (a display card's interrupt calls them) */
	if (moved && !win_on) screen_now();
}
void adb_gate(struct gate *g) { if (g->op & 15) { via_ack(2); input(); } else adb_op(g->r); }
