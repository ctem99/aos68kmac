/* What stage2.c and s2video.c share: the console, the Mac's video modes and the calls of its video drivers. */
#ifndef S2VIDEO_H
#define S2VIDEO_H
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned int u32; typedef short s16;
#include "bootcfg.h"

#define LM8(a)  (*(volatile u8 *)(a))
#define LM16(a) (*(volatile u16 *)(a))
#define LM32(a) (*(volatile u32 *)(a))

/* RELEASE: the console calls reduce to the evaluation of their arguments (no log text in the binary) */
#ifdef RELEASE
#define putc_(c) ((void)(c))
#define puts_(s) ((void)(s))
#define hex(v, n) ((void)(v), (void)(n))
#define dec(v) ((void)(v))
#define kv(k, v) ((void)(k), (void)(v))
#else
void putc_(char c), puts_(const char *s), hex(u32 v, int n), dec(u32 v), kv(const char *k, u32 v);
#endif

/* stage2.c */
extern u32 fb, fbrow, fbw, fbh, fbdepth;   /* the main screen */
extern u32 caps[];                         /* the capability table, then HWX (autocfg.h) */
extern u32 ck[];                           /* physical RAM chunks: start, size (sorted, merged) */
extern int ck_n;
u32 phys(u32 a);                           /* 0xFFFFFFFF: not mapped */

/* a mode of a video sResource: its id, DrSW and DrHW, the mode ($80..), whether the video RAM holds it, size, depth, bytes
 * per row, offset in the video RAM, MinorLength (0: not known) */
#define MAXVM 32
struct vmode { u8 sid, mode, fits; u16 sw, hw; u32 w, h, d, row, off, vram; };
extern struct vmode vm[MAXVM];
extern int vm_n;
#define VMS_ALL     7                      /* spParamData (Slots.a): fall | foneslot | fnext, disabled sResources too */
#define VMS_ENABLED 6                      /* foneslot | fnext: those the card's PrimaryInit left enabled */
int vm_scan(u8 slot, u32 flags);           /* fills vm[]; the number of video sResources */

/* the Slot Manager's parameter block (Slots.a spBlock) */
extern u8 spb[64];
#define SPL(o) (*(u32 *)(spb + (o)))
#define SPW(o) (*(u16 *)(spb + (o)))
long slot_call(u32 sel);

extern u8 vrec[16];                        /* the parameter record of a video driver's call */
void vrec_clear(void);
long vid_call(s16 refnum, int ctl, s16 code);
u32 vid_dce(s16 refnum);                   /* the open driver's device control entry, 0: none */
long set_clut(s16 refnum, int depth, u32 *mode);
#define BO_RAM 53868                      /* its work memory */
int boing_start(int first, u8 *ram, u32 at, u32 row, u32 w, u32 h, u32 d);   /* s2boing.c: the countdown's picture */
void boing_move(u32 n);
void splash_poll(void);                   /* stage2.c: the picture goes on */
void boing_colours(const u8 *g);
const u8 *boing_entry(int k, int depth, u32 *at);

/* s2video.c */
void vid_boards(s16 *refnum, const struct cfg *c, u32 *vram_rel);
#endif
