/* SWIM2 floppy controller and its drive (swim2.c) as macfloppy.c uses them: each call is one stretch in supervisor
 * mode at interrupt level 7 (device.S super_call), 20 ms as a rule, 76 at the very most, a step of a format 70 ms. */
#ifndef SWIM2_H
#define SWIM2_H
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef int s32;

#define CYLS     80
#define SIDES    2
#define SECSIZE  512
#define MAXSECS  18                     /* sectors of a track side: 18 on a 1.44 MB disk, 9 on a 720 KB one, 12 to 8 on an 800 KB one */
#define VIA_HZ   783360u                /* VIA1 timer 2 */

/* drive actions and lines: bit 8 the head select line, bits 0-2 the phases */
enum { A_DIRIN = 0x000, A_STEP = 0x001, A_MOTORON = 0x002, A_DIROUT = 0x004, A_MOTOROFF = 0x006, A_EJECT = 0x007,
       A_MFM = 0x101, A_GCR = 0x105 };
enum { L_STEPPING = 0x001, L_MOTORON = 0x002, L_INDEX = 0x004, L_DRIVE = 0x007, L_DISKIN = 0x100, L_WPROT = 0x101,
       L_TRACK0 = 0x102, L_READY = 0x106, L_HD = 0x107 };

/* what a call came to */
enum { SW_OK, SW_SKIP,                  /* a sector moved; the address field of a sector that is not wanted, and no wanted one is near */
       SW_NOHDR, SW_HDRCRC, SW_CYL,     /* no address field in 22 ms (GCR: 24); its CRC wrong; one of another cylinder or side */
       SW_NODATA, SW_DATCRC,            /* no data field after the address field, or it broke off; its CRC wrong */
       SW_UNDERRUN, SW_NOINDEX };       /* a byte came too late for the chip; no index pulse */

struct sector_op {
	u8  cyl, side;
	u8  write;
	u8  n;                              /* sectors of the track side, where any is wanted */
	u8  sec;                            /* result: the sector's number, 1 for the first (GCR: one more than on the disk) */
	u8  format;                         /* result, GCR: the format byte of its address field */
	u32 want;                           /* bit n: sector n + 1 */
	u8  *buf;                           /* the track side, sector 1 first */
	u32 ticks;                          /* result: how long it took, in VIA_HZ */
};
struct format_op {                      /* 18 sectors; all but the first three is 0 at the first step */
	u8  cyl, side;
	const u8 *buf;                      /* the data of its sectors */
	u8  written, turn;                  /* the parts on the disk; index pulses seen */
	u8  lost;                           /* no index pulse came at its time: pos does not count until one is found */
	u16 last;                           /* timer 2 at pos */
	u32 begun;                          /* spent at the last swim_passed */
	u32 pos, spent;                     /* since the index pulse, since the first step, in VIA_HZ */
	u32 rest;                           /* result: us until the next step has something to do */
};

int  swim_probe(void);                  /* 1: a SWIM2 with a drive; it is set up for MFM and nothing is selected */
void swim_select(int on);
int  swim_line(u32 code);               /* 1 = asserted */
void swim_action(u32 code);
int  swim_sector(struct sector_op *op); /* the next sector that comes by, read or written if it is wanted */
void swim_mode(int gcr);                /* sets the chip up for GCR or MFM; the drive has actions of its own for it */
int  swim_format(struct format_op *op); /* a step of writing one track side; SW_SKIP: wait rest us, then the next one */
u16  swim_time(void);                   /* timer 2: VIA_HZ, counts down, wraps after 84 ms */
void swim_passed(struct format_op *op, u32 ticks, u16 now); /* before each step: the time since the last call by another clock, and timer 2 then */

#ifdef SWIM2_CHIP                       /* the chip itself, for swim2.c and gcr.c: in supervisor mode at interrupt level 7 only */
#define SWIM   0x50F1E000u              /* registers $200 apart, the read side at +$1000 */
#define VIA1   0x50F00000u
enum { DATA, MARK, CRC, PARAM, PHASE, SETUP, MODE0, MODE1 };            /* written; MODE0 clears mode bits, MODE1 sets them */
enum { R_DATA, R_MARK, R_ERROR, R_PARAM, R_PHASE, R_SETUP, R_MODE, R_HAND };
#define ORA    (*(volatile u8 *)(VIA1 + 0x1E00))                        /* port A without handshake */
#define ORA_HEADSEL 0x20

/* mode bits */
#define M_CLFIFO 0x01                   /* empties the FIFO while set */
#define M_ACTION 0x08
#define M_WRITE  0x10
#define M_HDSEL  0x20
/* handshake bits */
#define H_MARK   0x01
#define H_CRCNZ  0x02
#define H_SENSE  0x08                   /* the drive's line, 0 = asserted */
#define H_ERROR  0x20
#define H_READY  0x80                   /* reading: a byte is there; writing: there is room for one */

#define US(us) ((us) * (VIA_HZ / 1000) / 1000 + 1)                      /* in timer 2 ticks, rounded up */

/* the nop makes a write reach the chip before the next access (NonSerializedIO in SonyMFM.a) */
static inline void wr(u32 reg, u8 v) { *(volatile u8 *)(SWIM + reg * 0x200) = v; __asm__ volatile ("nop"); }
static inline u8 rd(u32 reg) { return *(volatile u8 *)(SWIM + 0x1000 + reg * 0x200); }

/* timer 2 counts down and is read only, the system's clock uses it too; the high byte is read again as the low one wraps */
static inline u16 t2(void)
{
	volatile u8 *lo = (volatile u8 *)(VIA1 + 0x1000), *hi = (volatile u8 *)(VIA1 + 0x1200);
	u8 h = *hi, l = *lo, h2 = *hi;
	if (h != h2) l = *lo;
	return (u16)(h2 << 8 | l);
}
static inline u16 since(u16 start) { return (u16)(start - t2()); }

static inline void stop(void) { wr(MODE0, M_ACTION | M_WRITE); }

void address(u32 code);                 /* selects a line of the drive; L_INDEX: head 0's read data too, with bit 8 head 1's */
u32  ready(void);                       /* the handshake once the FIFO is ready for the next byte, 0 when it did not come */
u32  ready_by(u16 start, u16 limit);
void read_start(void);
void write_start(void);                 /* then two bytes at most and M_ACTION */
int  wanted_near(const struct sector_op *op, u32 s, u32 interleave, u16 start);
int  put(u32 reg, u8 v);                /* 0 when the chip stopped taking bytes */
u32  gcr_sector(u32 op);                /* struct sector_op */
#endif
#endif
