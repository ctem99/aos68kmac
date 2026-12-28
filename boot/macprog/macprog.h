/* this program: shared declarations. How the parts work together: trap.c, map.c, rom.c, host.c. */
#ifndef MACPROG_H
#define MACPROG_H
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

struct map { u32 urp, itt0, itt1, dtt0, dtt1; };
/* low.S */
u32 lc(void *base, s32 lvo, u32 d0, u32 d1, u32 d2, u32 d3, u32 a0, u32 a1, u32 a2, u32 a3);
u32 super(u32 (*fn)(u32), u32 arg);
u32 mmu_read(u32 v), cache_push(u32 v);
u32 map_load(struct map *m);
void do_fsave(void *b), do_frest(void *b), mac_jsr(u32 *r, u32 pc);
extern void mp_launch(void), mp_switch(void), mp_trap(void), mp_gend(void), mp_jret(void), mp_adbop(void), mac_entry(void);
extern u8 drv_disk[], drv_disk_end[], drv_video[], drv_video_end[];
extern u32 mp_usp, mp_regs[16], mp_first[18], mp_low, mp_hsp, mp_nal, mp_nsw, mp_ring[256];
extern struct map mp_sys, mp_mac, *mp_cur;
extern volatile u8 mp_go;                 /* the Mac's start has come to its interrupts */
extern volatile u8 mp_srh, mp_pend, mp_host, mp_polls, mp_sleep;
extern u16 mp_ri;

/* map.c */
extern u32 rom_copy, io_cells, tab_mem;
int map_make(void);
extern u32 rom_spare;
void rom_lend(u32 a, int on);

/* rom.c */
int rom_prepare(u32 fb, u32 w, u32 h, u32 bpr);

/* host.c */
extern u32 ram_base, ram_size, ram_blocks, fb_base, fb_w, fb_h, fb_bpr;
void mlog(const char *f, ...);
int host_disk(u32 vol, u32 wr, u32 off, u32 len, u32 to);
extern struct vol { u32 off, blocks; } vols[2];
void mac_stop(const char *why);
void host_idle(void);
extern struct inp { u8 key, code; } inq[64];           /* the host's input: key 1 a key (bit 7: up), 2 the button (bit 7: up) */
extern volatile u8 in_h, in_t; extern volatile u16 in_x, in_y; extern volatile u8 in_move;

/* trap.c: where supervisor mode and the gates find an address of the Mac's: low memory, the ROM and the chips lie elsewhere for them */
u32 ha(u32 a);
#define MB(a) B(ha(a))
#define MW(a) W(ha(a))
#define ML(a) L(ha(a))
/* a gate's registers: d0-d7, a0-a7 of the Mac's code, its flags, the gate word, the place it goes on at. gate_c may change them */
struct gate { u32 r[16]; u16 sr, op; u32 pc; };

/* gate.c */
void gate_c(struct gate *g);
void gate_reset(void);
#endif
