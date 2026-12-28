/* Gates: what this program does itself when the Mac's code comes to a word $71nn (rom.c, the drivers in low.S). In the Mac task, user mode,
 * this program's stack, the system's address map: the Mac's RAM lies at its own addresses, its low memory and ROM go through ha() (MB, MW, ML).
 * AmigaOS is not called here but for Signal and Wait: what needs it goes to the host process (host.c). */
#include "macprog.h"
static u8 pram[256];
u32 gate_n[64], mac_time;
static u32 disk_ref, mac_sp, trap_a0;           /* mac_sp: the Mac's stack at the running gate */
void gate_reset(void)
{
	static const u8 p[] = { 0xA8, 0, 0, 0x22, 0xCC, 0x0A, 0xCC, 0x0A, 0, 0, 0, 0, 0, 2, 0x63, 0 };
	u32 i;
	for (i = 0; i < 16; i++) pram[0x10 + i] = p[i];
	pram[0x0C] = 'N'; pram[0x0D] = 'u'; pram[0x0E] = 'M'; pram[0x0F] = 'c';
	pram[8] = 0x13; pram[9] = 0x88; pram[0x0B] = 0x4C;
	pram[0x8A] = 5;                   /* 32-bit addressing */
	                               /* $78-$7B, the default startup drive: 0, any in the drive queue */
}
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
static void name(u32 p, char *b) { u32 i, n = p ? MB(p) : 0; for (i = 0; i < n && i < 31; i++) b[i] = MB(p + 1 + i); b[i] = 0; }
static const u16 t_DrvrInstall[] = { 0xA43D, 0x4E75 }, t_AddDrive[] = { 0xA04E, 0x4E75 }, t_NewPtrSysClear[] = { 0xA71E, 0x4E75 },
	t_DoVBLTask[] = { 0xA072, 0x4E75 };
static u32 trap(const u16 *t, u32 a0, u32 d0)     /* an Operating System trap of the Mac's: d0 back, its a0 in trap_a0 */
{
	u32 j[16], i;
	for (i = 0; i < 16; i++) j[i] = 0;
	j[8] = a0; j[0] = d0; j[13] = ML(0x904); j[15] = mac_sp;
	mac_jsr(j, (u32)t);
	trap_a0 = j[8];
	return j[0];
}
static void install(u32 *r)
{
	u32 tab = ML(0x11C), i, dce, q;
	char b[32];
	name(ML(r[8] + 0x12), b); mlog("gate: open of %s\n", b);
	for (i = 48; i < 64 && ML(tab + i * 4); i++) ;
	disk_ref = ~i;
	mlog("gate: disk driver, unit %d: %d\n", i, trap(t_DrvrInstall, (u32)drv_disk, disk_ref));
	dce = ML(ML(tab + i * 4));
	ML(dce) = (u32)drv_disk; MW(dce + 4) = (W((u32)drv_disk) & ~0x40) | 0x20;      /* a pointer, not a handle; open */
	for (i = 0; i < 2; i++) if (vols[i].blocks) {
		trap(t_NewPtrSysClear, 0, 32); q = trap_a0;       /* the drive queue's element, behind its four flag bytes */
		ML(q) = 0x00080000;                /* not ejectable, in place */
		MW(q + 4 + 4) = 1; MW(q + 4 + 10) = 0; MW(q + 4 + 12) = vols[i].blocks; MW(q + 4 + 14) = vols[i].blocks >> 16;
		mlog("gate: drive %d, %d blocks: %d\n", 5 + i, vols[i].blocks, trap(t_AddDrive, q + 4, (5 + i) << 16 | (disk_ref & 0xFFFF)));
	}
	r[0] = -43;
}
static u32 disk(u32 op, u32 pb, u32 dce)
{
	u32 off, len, to, c;
	s32 e;
	if (op == 0) return 0;
	if (op == 1) {
		off = ML(dce + 16); len = ML(pb + 36); to = ML(pb + 32);
		c = MW(pb + 22) - 5;                               /* the drive */
		if (c > 1 || !vols[c].blocks) return -56;
		e = host_disk(c, (MB(pb + 7) & 0xFF) == 3, off, len, ha(to));
		ML(pb + 40) = e ? 0 : len; if (!e) ML(dce + 16) = off + len;
		return e;
	}
	c = MW(pb + 26);
	mlog("disk: %s %d\n", op == 2 ? "control" : "status", c);
	return op == 2 ? (c == 65 ? 0 : -17) : -18;
}
static u32 video(u32 op, u32 pb, u32 dce)
{
	u32 c = MW(pb + 26), t = ML(pb + 28), i;
	(void)dce;
	if (op == 0) return 0;
	if (op == 1) return -20;
	if (op == 2) {
		if (c == 5) for (i = 0; i < fb_bpr * fb_h; i++) MB(fb_base + i) = (i / fb_bpr & 1) ? 0x55 : 0xAA;
		if (c == 2 || c == 0) { MW(t + 6) = 0; ML(t + 8) = fb_base; }
		if (c <= 9) return 0;
		mlog("video: control %d\n", c); return -17;
	}
	if (c == 2) { MW(t) = 0x80; MW(t + 6) = 0; ML(t + 8) = fb_base; return 0; }
	if (c == 4) { MW(t + 6) = 1; return 0; }
	if (c == 5) { ML(t + 8) = fb_base; return 0; }
	if (c == 9) { MW(t) = 0x80; return 0; }
	mlog("video: status %d\n", c); return -18;
}
/* SCSIDispatch (Inside Macintosh: Devices, "SCSI Manager Reference"): on the stack the return address, the selector, the arguments, the
 * place of the result (a word) */
static void scsi(struct gate *g)
{
	static const u8 args[] = { 0, 0, 2, 6, 12, 4, 4, 0, 4, 4, 0, 2, 4, 2, 0 };
	u32 sp = g->r[15], sel = MW(sp + 4), n = sel < 15 ? args[sel] : 0;
	g->pc = ML(sp);
	g->r[15] = sp + 6 + n;
	MW(g->r[15]) = sel == 0 || sel == 1 || sel == 10 || sel == 14 ? 0 : 2;       /* scCommErr: no device answers */
}
/* the keyboard and the mouse as the bus has them ("Guide to the Macintosh Family Hardware", chapter 8): address, handler */
static u8 adb_dev[2][2] = { { 2, 2 }, { 3, 1 } };
static void adb(u32 *r)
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
	if (in_move) {                     /* the pointer: its place on the screen into MTemp and RawMouse, and CrsrNew for the cursor's task */
		in_move = 0;
		MW(0x828) = in_y; MW(0x82A) = in_x; MW(0x82C) = in_y; MW(0x82E) = in_x; MB(0x8CE) = MB(0x8CF);
	}
	while (in_t != in_h) {
		struct inp e = inq[in_t & 63]; in_t++;
		if (e.key == 2) adb_send(3, e.code, 0x80);
		else if (ami2adb[e.code & 127] != 0xFF) adb_send(2, ami2adb[e.code & 127] | (e.code & 128), 0xFF);
	}
	trap(t_DoVBLTask, 0, 0);               /* the vertical blank tasks of the display's slot, 0: the pointer is drawn in one (a display card's interrupt calls them) */
}
void gate_c(struct gate *g)
{
	u32 op = g->op & 0xFF, keep = mac_sp, *r = g->r;
	mac_sp = r[15];
	gate_n[op & 63]++;
	switch (op) {
	case 0x02: clock(r); break;
	case 0x10: case 0x11: case 0x12: case 0x13: r[0] = disk(op & 15, r[8], r[9]); break;
	case 0x20: case 0x21: case 0x22: case 0x23: r[0] = video(op & 15, r[8], r[9]); break;
	case 0x30: install(r); break;
	case 0x31: r[0] = -43; break;
	case 0x50: scsi(g); break;
	case 0x61: adb(r); break;
	case 0x70: input(); break;
	case 0x72: host_idle(); break;
	case 0x40: MW(0xD00) = 5000; MW(0xD02) = 2500; MW(0xB24) = 2500; MW(0xCEA) = 5000; break;     /* TimeDBRA, TimeSCCDB, TimeSCSIDB, TimeRAMDB */
	case 0x41:                         /* a4: what the MMU's set-up has written of the memory */
		r[14] = ram_base + ram_size; ML(r[12] - 0x14) = r[14];
		MB(r[12] - 0x1A) = 0; MB(r[12] - 0x19) = 1;          /* no MMU for the Mac; addresses of 32 bits */
		break;
	case 0x42: ML(0x1EF8) = ram_size; ML(0x1EF4) = ram_size - (ram_base + ram_size - ML(0x10C)); break;
	case 0x43: mp_srh = 0x20; mp_go = 1; break;
	default: mlog("gate: %x at %x\n", op, g->pc); mac_stop("a gate word without a meaning");
	}
	mac_sp = keep;
}
