/* MacRun: shared declarations. How the parts work together: trap.c, map.c, rom.c, host.c. */
#ifndef MACRUN_H
#define MACRUN_H
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef signed char s8;
typedef short s16;
typedef int s32;
#define B(a) (*(volatile u8 *)(a))
#define W(a) (*(volatile u16 *)(a))
#define L(a) (*(volatile u32 *)(a))

#define ROM_AT   0x40800000u              /* where the ROM lies for the Mac's code, as on the machine */
#define ROM_SIZE 0x100000u
#define IO_AT    0x50F00000u              /* the chips' addresses: cells of RAM for the Mac's code */
#define IO_SIZE  0x40000u
#define LOW_SIZE 0x2000u                  /* the Mac's low memory: pages 0 and 1 */

/* low.S */
u32 lc(void *base, s32 lvo, u32 d0, u32 d1, u32 d2, u32 d3, u32 a0, u32 a1, u32 a2, u32 a3);
u32 super(u32 (*fn)(u32), u32 arg);
u32 mmu_read(u32 v), cache_push(u32 v);
void do_fsave(void *b), do_frest(void *b), mac_jsr(u32 *r, u32 pc);
extern void mr_launch(void), mr_switch(void), mr_trap(void), mr_except(void), mr_gate(void), mac_entry(void);
extern u8 drv_disk[], drv_disk_end[], drv_video[], drv_video_end[];
extern u32 mr_regs[16], mr_first[18], mr_low, mr_hsp, mr_nal, mr_nsw, mr_ring[256];
extern struct map { u32 urp, itt0, itt1, dtt0, dtt1; } mr_sys, mr_mac;
extern volatile u8 mr_srh, mr_pend, mr_host;
extern u16 mr_ri;

/* map.c */
extern u32 rom_copy, io_cells, tab_mem;
int map_make(void);

/* rom.c */
int rom_prepare(u32 fb, u32 w, u32 h, u32 bpr);

/* host.c */
extern u32 ram_base, ram_size, fb_base, fb_w, fb_h, fb_bpr;
void mlog(const char *f, ...);
int host_read(u32 off, u32 len, u32 to);
extern u32 vol_off, vol_blocks;
void mac_stop(const char *why);

/* gate.c */
void gate_reset(void);
#endif
