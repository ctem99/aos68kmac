/* SWIM2 floppy controller and its drive (swim2.c) as macfloppy.c uses them: each call is one stretch in supervisor
 * mode at interrupt level 7 (device.S super_call), 31 ms at most, a format of one track side up to 450 ms. */
#ifndef SWIM2_H
#define SWIM2_H
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef int s32;

#define CYLS     80
#define SIDES    2
#define SECSIZE  512
#define MAXSECS  18                     /* sectors of a track side: 18 on a 1.44 MB disk, 9 on a 720 KB one */
#define VIA_HZ   783360u                /* VIA1 timer 2 */

/* drive actions and lines: bit 8 the head select line, bits 0-2 the phases */
enum { A_DIRIN = 0x000, A_STEP = 0x001, A_MOTORON = 0x002, A_DIROUT = 0x004, A_MOTOROFF = 0x006, A_EJECT = 0x007,
       A_MFM = 0x101 };
enum { L_STEPPING = 0x001, L_MOTORON = 0x002, L_INDEX = 0x004, L_DRIVE = 0x007, L_DISKIN = 0x100, L_WPROT = 0x101,
       L_TRACK0 = 0x102, L_READY = 0x106, L_HD = 0x107 };

/* what a call came to */
enum { SW_OK, SW_SKIP,                  /* a sector moved; the address field of a sector that is not wanted */
       SW_NOHDR, SW_HDRCRC, SW_CYL,     /* no address field in 22 ms; its CRC wrong; one of another cylinder or side */
       SW_NODATA, SW_DATCRC,            /* no data field after the address field, or it broke off; its CRC wrong */
       SW_UNDERRUN, SW_NOINDEX };       /* a byte came too late for the chip; no index pulse */

struct sector_op {
	u8  cyl, side;
	u8  write;
	u8  sec;                            /* result: the sector's number, 1 for the first */
	u32 want;                           /* bit n: sector n + 1 */
	u8  *buf;                           /* the track side, sector 1 first */
	u32 ticks;                          /* result: how long it took, in VIA_HZ */
};
struct format_op {
	u8  cyl, side, secs, gap3;
	const u8 *buf;                      /* the data of its sectors */
};

int  swim_probe(void);                  /* 1: a SWIM2 with a drive; it is set up for MFM and nothing is selected */
void swim_select(int on);
int  swim_line(u32 code);               /* 1 = asserted */
void swim_action(u32 code);
int  swim_sector(struct sector_op *op); /* the next sector that comes by, read or written if it is wanted */
int  swim_format(struct format_op *op); /* one track side from index to index */
#endif
