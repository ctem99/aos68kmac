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
	{ 0x041FA, 1, { 0xA000 }, { 0x7114 } },                                                  /* the open of .Sony: this program's disk driver in its place */
	{ 0x0A3DC, 3, { 0x48E7, 0x1030, 0x2678 }, { 0x4E71, 0x4E71, 0x4E71 } },                  /* ADBOp: a jump to low.S mp_adbop, below */
	{ 0x01460, 2, { 0x48E7, 0x0420 }, { 0x4E75, 0x4E71 } },                                  /* no waiting for an internal SCSI drive to come up to speed */
	{ 0x0A29A, 3, { 0x137C, 0x0002, 0x1A00 }, { 0x7161, 0x4E71, 0x4E71 } },                  /* the vertical blank's handler, VIA1's flag: the host's input */
	{ 0x02720, 3, { 0x48F8, 0xFFFF, 0x0C30 }, { 0x7145, 0x4E71, 0x4E71 } },                  /* SysError, where the System and its Process Manager have not taken it */
	{ 0x0000A, 2, { 0x4EFA, 0x0080 }, { 0x7146, 0x4E71 } },                                  /* a restart: ROMBase + 10 */
	{ 0x09E16, 2, { 0x6100, 0x002A }, { 0x7147, 0x4E71 } },                                  /* PowerOff */
	{ 0x0B086, 2, { 0x2278, 0x01D4 }, { 0x7105, 0x4E71 } },                                  /* the Time Manager sets VIA1's timer */
	{ 0x01142, 1, { 0xA000 }, { 0x7103 } },                                                  /* the open of .Sound */
};
static void put(u32 at, u32 v) { W(at) = v >> 16; W(at + 2) = v; }

/* the record of a machine whose chips the ROM asks the least of (the ROM's own table; its display is on the main board): the 68030 Macs
 * with the display in main memory */
#define UNIV 0x3718
int rom_prepare(void)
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
	video_declaration();
	/* the picture's address: the ROM adds the lower 24 bits of the declaration ROM's to the one in the machine's record (ROM $8C304) */
	put(rom_copy + UNIV + L(rom_copy + UNIV + 8) + 4, fb_base & 0xFF000000); put(rom_copy + UNIV + L(rom_copy + UNIV + 8) + 8, fb_base & 0xFF000000);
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
