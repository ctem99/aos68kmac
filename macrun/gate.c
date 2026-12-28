/* Gates: what MacRun does itself when the Mac's code comes to a word $71nn (rom.c, the drivers in low.S). In the Mac task, user mode,
 * MacRun's stack; the Mac's memory is read at its own addresses. AmigaOS is not called here but for Signal and Wait: what needs it goes
 * to the host process (host.c). */
#include "macrun.h"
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
	pram[0x78] = pram[0x79] = 0; pram[0x7A] = pram[0x7B] = 0xFF;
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
static void name(u32 p, char *b) { u32 i, n = p ? B(p) : 0; for (i = 0; i < n && i < 31; i++) b[i] = B(p + 1 + i); b[i] = 0; }
static const u16 t_DrvrInstall[] = { 0xA43D, 0x4E75 }, t_AddDrive[] = { 0xA04E, 0x4E75 };
static u32 trap(const u16 *t, u32 a0, u32 d0)     /* an Operating System trap of the Mac's: d0 back, its a0 in trap_a0 */
{
	u32 j[16], i;
	for (i = 0; i < 16; i++) j[i] = 0;
	j[8] = a0; j[0] = d0; j[13] = L(0x904); j[15] = mac_sp;
	mac_jsr(j, (u32)t);
	trap_a0 = j[8];
	return j[0];
}
static u32 drive_q[8];                    /* the drive queue's element, behind its four flag bytes */
static void install(u32 *r)
{
	u32 tab = L(0x11C), i, dce;
	char b[32];
	name(L(r[8] + 0x12), b); mlog("gate: open of %s\n", b);
	for (i = 48; i < 64 && L(tab + i * 4); i++) ;
	disk_ref = ~i;
	mlog("gate: disk driver, unit %d: %d\n", i, trap(t_DrvrInstall, (u32)drv_disk, disk_ref));      /* DrvrInstall */
	dce = L(L(tab + i * 4));
	L(dce) = (u32)drv_disk; W(dce + 4) = W((u32)drv_disk) & ~0x40;
	drive_q[0] = 0x00080000;          /* not ejectable, in place */
	W((u32)drive_q + 4 + 10) = 0;      /* dQFSID: the Mac's own file system */
	W((u32)drive_q + 4 + 12) = vol_blocks; W((u32)drive_q + 4 + 14) = vol_blocks >> 16; W((u32)drive_q + 4 + 4) = 1;
	mlog("gate: drive 5, %d blocks: %d\n", vol_blocks, trap(t_AddDrive, (u32)drive_q + 4, 5 << 16 | (disk_ref & 0xFFFF)));   /* AddDrive */
	r[0] = -43;
}
static u32 disk(u32 op, u32 pb, u32 dce)
{
	u32 off, len, to, c;
	s32 e;
	if (op == 0) return 0;
	if (op == 1) {
		off = L(dce + 16); len = L(pb + 36); to = L(pb + 32);
		if ((B(pb + 7) & 0xFF) == 3) return -44;         /* a write: the layer of changes comes with its row */
		e = host_read(off, len, to);
		L(pb + 40) = e ? 0 : len; if (!e) L(dce + 16) = off + len;
		return e;
	}
	c = W(pb + 26);
	mlog("disk: %s %d\n", op == 2 ? "control" : "status", c);
	return op == 2 ? (c == 65 ? 0 : -17) : -18;
}
static u32 video(u32 op, u32 pb, u32 dce)
{
	u32 c = W(pb + 26), t = L(pb + 28), i;
	(void)dce;
	if (op == 0) return 0;
	if (op == 1) return -20;
	if (op == 2) {
		if (c == 5) for (i = 0; i < fb_bpr * fb_h; i++) B(fb_base + i) = (i / fb_bpr & 1) ? 0x55 : 0xAA;
		if (c == 2 || c == 0) { W(t + 6) = 0; L(t + 8) = fb_base; }
		if (c <= 9) return 0;
		mlog("video: control %d\n", c); return -17;
	}
	if (c == 2) { W(t) = 0x80; W(t + 6) = 0; L(t + 8) = fb_base; return 0; }
	if (c == 4) { W(t + 6) = 1; return 0; }
	if (c == 5) { L(t + 8) = fb_base; return 0; }
	if (c == 9) { W(t) = 0x80; return 0; }
	mlog("video: status %d\n", c); return -18;
}
void gate_c(u32 *r)
{
	u32 op = W((u32)r + 62) & 0xFF, keep = mac_sp;
	mac_sp = (u32)r;
	gate_n[op & 63]++;
	switch (op) {
	case 0x02: clock(r); break;
	case 0x10: case 0x11: case 0x12: case 0x13: r[0] = disk(op & 15, r[8], r[9]); break;
	case 0x20: case 0x21: case 0x22: case 0x23: r[0] = video(op & 15, r[8], r[9]); break;
	case 0x30: install(r); break;
	case 0x40: W(0xD00) = 5000; W(0xD02) = 2500; W(0xB24) = 2500; W(0xCEA) = 5000; break;     /* TimeDBRA, TimeSCCDB, TimeSCSIDB, TimeRAMDB */
	default: mlog("gate: %x at %x\n", op, L((u32)r + 64)); mac_stop("a gate word without a meaning");
	}
	mac_sp = keep;
}
