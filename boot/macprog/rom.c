/* The copy of the Mac's ROM and what is changed in it. The ROM is the machine's own (at $40800000 on this port) or a file; it is
 * read, copied to RAM, and only the copy is changed. A change is a line of the table below: the place, the words that must stand there
 * before (else the ROM is refused), the words put there. A place whose code only writes or reads chip registers needs none: the chips'
 * addresses are cells of RAM for the Mac task (map.c). So changed are: what waits for a chip's answer, what sets the machine's
 * memory and MMU up, and what this program takes over (clock and parameter RAM, drivers, video's declaration ROM).
 * Words $71nn are gates into this program (gate.c). */
#include "macprog.h"
struct fix { u32 at; u16 n; u16 old[4], neu[10]; };
static const struct fix fixes[] = {
	{ 0x007C0, 2, { 0x7E02, 0x4EFB }, { 0x7E04, 0x4E75 } },                                  /* CPU type: 68040 */
	{ 0x81504, 1, { 0x660C }, { 0x4E71 } },                                                  /* the MMU's set-up ends as on a machine without one */
	{ 0x0010E, 2, { 0x2C6C, 0xFFEC }, { 0x7141, 0x4E71 } },                                  /* the end of RAM as an address: RAM does not begin at 0 */
	{ 0x005FC, 2, { 0x4E75, 0x4E71 }, { 0x7142, 0x4E75 } },                                  /* RAM's sizes behind it */
	{ 0x0023A, 2, { 0x46FC, 0x2000 }, { 0x7143, 0x4E71 } },                                  /* the start lets interrupts in, the drivers' part begins */
	{ 0x00800, 4, { 0x2F38, 0x0064, 0x40E7, 0x007C }, { 0x7140, 0x4E75 } },                  /* loops timed against VIA1's timer: the values from the gate */
	{ 0xB35C6, 2, { 0x40C2, 0x007C }, { 0x7102, 0x4ED5 } },                                  /* clock and parameter RAM, by the serial line of VIA1 */
	{ 0x07460, 2, { 0x205F, 0x301F }, { 0x7150, 0x4E71 } },                                  /* SCSIDispatch: a bus with nothing on it; disks come through the driver */
	{ 0x041FA, 1, { 0xA000 }, { 0x7130 } },                                                  /* the open of .Sony: this program's disk driver in its place */
	{ 0x0A3DC, 3, { 0x48E7, 0x1030, 0x2678 }, { 0x4E71, 0x4E71, 0x4E71 } },                  /* ADBOp: a jump to low.S mp_adbop, below */
	{ 0x01460, 2, { 0x48E7, 0x0420 }, { 0x4E75, 0x4E71 } },                                  /* no waiting for an internal SCSI drive to come up to speed */
	{ 0x0A29A, 3, { 0x137C, 0x0002, 0x1A00 }, { 0x7170, 0x4E71, 0x4E71 } },                  /* the vertical blank's handler, VIA1's flag: the host's input */
	{ 0x01142, 1, { 0xA000 }, { 0x7131 } },                                                  /* the open of .Sound */
};
static void put(u32 at, u32 v) { W(at) = v >> 16; W(at + 2) = v; }

/* The declaration ROM of the display, behind the ROM's end downwards ("Designing Cards and Drivers for the Macintosh Family", chapter 8):
 * a board and one video resource with one mode. */
static u8 *dp, *d0;
static u32 at_(void) { return dp - d0; }
static void w_(u32 v) { *dp++ = v >> 8; *dp++ = v; }
static void l_(u32 v) { w_(v >> 16); w_(v); }
static void rs(u32 id, u32 v) { *dp++ = id; *dp++ = v >> 16; *dp++ = v >> 8; *dp++ = v; }
static void of(u32 id, u32 to) { rs(id, (to - at_()) & 0xFFFFFF); }
static void end_(void) { rs(0xFF, 0); }
static void st(const char *s) { while ((*dp++ = *s++)) ; if (at_() & 1) *dp++ = 0; }
static u8 dbuf[2048];
static void declaration(u32 fb, u32 w, u32 h, u32 bpr)
{
	u32 btype, bname, vend, vinf, board, vtype, vname, drv, dir, base, len, par, mode, video, top, i, crc = 0, n;
	d0 = dp = dbuf;
	btype = at_(); w_(1); w_(0); w_(0); w_(0);
	bname = at_(); st("Amiga Display");
	vend = at_(); st("aos68kmac");
	vinf = at_(); of(1, vend); end_();
	board = at_(); of(1, btype); of(2, bname); rs(0x20, 0x4D52); of(0x24, vinf); end_();
	vtype = at_(); w_(3); w_(1); w_(1); w_(0x4D52);
	vname = at_(); st("Display_Video_Amiga");
	drv = at_(); n = drv_video_end - drv_video; l_(n + 4); for (i = 0; i < n; i++) *dp++ = drv_video[i];
	dir = at_(); of(2, drv); end_();
	base = at_(); l_(fb); len = at_(); l_(bpr * h);
	par = at_(); l_(50); l_(0); w_(bpr); w_(0); w_(0); w_(h); w_(w); w_(0); w_(0); l_(0); l_(0x480000); l_(0x480000);
	w_(0); w_(1); w_(1); w_(1); l_(0); l_(0);
	mode = at_(); of(1, par); rs(3, 1); rs(4, 0); end_();
	video = at_(); of(1, vtype); of(2, vname); of(4, dir); rs(8, 0x4D52); of(0x0A, base); of(0x0B, len); rs(0x7D, 6); of(0x80, mode); end_();
	top = at_(); of(1, board); of(0x80, video); end_();
	of(0, top); l_(at_() + 16); l_(0); w_(0x0101); l_(0x5A932BC7); w_(0x000F);
	n = dp - d0;
	for (i = 0; i < n; i++) crc = (crc << 1 | crc >> 31) + d0[i];
	dp[-12] = crc >> 24; dp[-11] = crc >> 16; dp[-10] = crc >> 8; dp[-9] = crc;
	for (i = 0; i < n; i++) B(rom_copy + ROM_SIZE - n + i) = d0[i];
}
/* the record of a machine whose chips the ROM asks the least of (the ROM's own table; its display is on the main board): the 68030 Macs
 * with the display in main memory */
#define UNIV 0x3718
int rom_prepare(u32 fb, u32 w, u32 h, u32 bpr)
{
	u32 i, k, u, nb;
	if (L(rom_copy + 8) != 0x067C4EFA || L(rom_copy + UNIV + 0x10) != 0xDC000505) { mlog("rom: not known: %x %x\n", L(rom_copy), L(rom_copy + 8)); return 0; }
	for (i = 0; i < sizeof fixes / sizeof *fixes; i++) {
		const struct fix *f = fixes + i;
		for (k = 0; k < f->n && k < 4; k++)
			if (W(rom_copy + f->at + k * 2) != f->old[k]) { mlog("rom: other words at %x: %x\n", f->at, W(rom_copy + f->at + k * 2)); return 0; }
		for (k = 0; k < f->n; k++) W(rom_copy + f->at + k * 2) = f->neu[k];
	}
	W(rom_copy + 0xA3DC) = 0x4EF9; put(rom_copy + 0xA3DE, (u32)mp_adbop);
	nb = rom_copy + UNIV + L(rom_copy + UNIV + 12);          /* the slots: 0 has a declaration ROM, the others are empty */
	B(nb) = 3; for (i = 1; i < 16; i++) B(nb + i) = 8;
	declaration(fb, w, h, bpr);
	/* the picture's address: the ROM adds the lower 24 bits of the declaration ROM's to the one in the machine's record (ROM $8C304) */
	put(rom_copy + UNIV + L(rom_copy + UNIV + 8) + 4, fb & 0xFF000000); put(rom_copy + UNIV + L(rom_copy + UNIV + 8) + 8, fb & 0xFF000000);
	/* what the ROM's start has found out when it comes to $FE: the machine's record, its flags, the table of RAM */
	u = ROM_AT + UNIV;
	mp_first[0] = L(rom_copy + UNIV + 0x18); mp_first[1] = L(rom_copy + UNIV + 0x1C); mp_first[2] = L(rom_copy + UNIV + 0x10) | 0x10000000;
	mp_first[8] = u + L(rom_copy + UNIV); mp_first[9] = u;
	mp_first[14] = ram_base + ram_size - 0x1C;
	put(mp_first[14], ram_base); put(mp_first[14] + 4, ram_size); put(mp_first[14] + 8, 0xFFFFFFFF); put(mp_first[14] + 12, 0);
	mp_first[15] = ram_base + ram_size / 2;                    /* away from the system heap: the ROM takes its memory for cleared */
	 mp_first[16] = ROM_AT + 0xFE;
	/* the system heap at the start of the Mac's RAM instead of $2000 */
	put(rom_copy + 0x50A, ram_base); put(rom_copy + 0x50E, ram_base + 0x1800);
	return 1;
}
