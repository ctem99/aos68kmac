/* aos68kmac cartridge: shared declarations */
#ifndef VECS_H
#define VECS_H
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned int u32; typedef short s16; typedef int s32;
/* code run once per cold start: gcc optimises a cold function for size (GCC manual, "Common Function
 * Attributes", cold), which keeps the cartridge below $F4DC00 (cart/link.ld) */
#define COLD __attribute__((cold))
/* a function that runs for a device's command, a key or a queued frame, not per tick, pixel or trapped access: made small */
#define SMALL __attribute__((noinline, optimize("Os")))
/* memmap.h's functions in the cartridge: they build tables at a cold start (mm_slot, for faults too, is not among them) */
#define MM_FN static __attribute__((unused, cold))
/* zeroed state behind vbr_tab's page, outside the image (cart/link.ld .hibss, $F4D000-$F4DBFF; vecs.c cart_state
 * clears it at every start): for buffers that need not lie in the image, so that they take none of its room */
#define HIBSS __attribute__((section(".hibss")))
extern u32 crash_sec[];                  /* crash.c */

/* read a custom-chip cell: through the write window too, since the custom page itself traps reads (chip.c) */
#define CR(off)  (*(volatile u16 *)((u32)cw + (off)))
#define CRL(off) (*(volatile u32 *)((u32)cw + (off)))
extern volatile u16 *cw;          /* write window: $DFF000, or the writable alias $DFE000 once the MMU is on */
#define CW(off) (cw[(off) >> 1])
/* a * b / c with the product in 64 bits; the quotient must fit 32 (a * b / 2^32 < c), c not 0. Written as a 64-bit
 * division it brings libgcc's __udivdi3 and __clz_tab into the cartridge, 1418 bytes */
static inline u32 mul_div(u32 a, u32 b, u32 c)
{
	u32 h;
	__asm__("mulu.l %3,%0:%1\n\tdivu.l %4,%0:%1" : "=&d"(h), "=&d"(a) : "1"(a), "dmi"(b), "dmi"(c) : "cc");
	return a;
}
#define CWL(off, v) do { u32 _v = (v); CW(off) = (u16)(_v >> 16); CW((off) + 2) = (u16)_v; } while (0)

/* CIA register windows: CIA-A $BFE001 / CIA-B $BFD000, or their writable aliases $DFD001 / $DFC000
 * once the MMU is on (the CIA pages are write-protected then: chip.c, cia_write in vecs.c) */
extern volatile u8 *ciaa_p, *ciab_p;
void cia_write(int b, u32 reg, u8 v);
void cia_icr_read(int b, int ipl);             /* vecs.c: a read of ICR (before it) */
void icr_out(int ipl);                         /* vecs.c: the ICR cells and INTREQ from the flags pending */
extern u8 beam_rd; extern u32 beam_lag;        /* vecs.c: code below level 3 reads the beam in a loop; the time it is behind it */
void beam_see(u32 pc);
void vb_poll(u32 frame);                       /* vecs.c: INTREQR, DSKBYTR read */
void tod_hi(int b), tod_free(int b);           /* vecs.c: a read of TODHI (before it) or of TODLO (after it) */

extern u16 intena, intreq, dmacon;
/* chip RAM address mask of the custom chips' DMA pointers: $1FFFFE (2 MB, Agnus/Alice's 21 bits), or
 * the end of a larger chip RAM minus 2 (memmap.h; vecs.c vecs_init) */
extern u32 chip_mask;
extern u32 blits_c, wfaults_c, cmfaults_c, trfaults_c, bigblits_c, ciafaults_c, rdfaults_c, lowfaults_c, ciardfaults_c;
void custom_write(u32 off, u16 v);
void cpu_write(u32 off, u16 v);            /* cart.S: a trapped write of the CPU */
extern u32 trap_fr;                 /* the exception frame of such a write (chip.c) */
/* the plain custom registers: nothing but their cell is written and no line on the screen counts, so a write through the alias $DFE000 is the whole
 * write (chip.c cus_plain; vecs.c patch_plain rewrites Kickstart's write sites to them). off even. */
extern const u32 cus_plain[8];
#define CUS_PLAIN(off) ((off) < 0x200 && (cus_plain[(off) >> 6] >> (((off) >> 1) & 31) & 1))
extern int chip_set, chip_aga, chip_ecs;   /* chip set presented: 0 OCS, 1 ECS, 2 AGA, 3 CD32, 4 Chunky (chip.c) */
/* DIWHIGH's cell ($1E4), bit 15, which the register has no use for: "If this register is written last in a sequence of
 * setting the display window, it sets direct start & stop positions without any implied high order bits as is with DIWSTRT &
 * DIWSTOP" (Commodore's AA specification p. 22). Its write sets the bit, one of DIWSTRT or DIWSTOP clears it, by the CPU
 * (chip.c custom_write) and by the copper (vecs.c vecs_render) alike. OCS has no such register: its cell stays 0 */
#define DIWH_ON 0x8000u
#define DIWH(v) ((u16)(chip_ecs ? (v) | DIWH_ON : 0))
/* BPLCON3 with the colours' bank (bits 15-13) and LOCT (bit 9) of c and the display's bits of v. A picture is drawn before its list has
 * run: the display's bits of the list go into the cell with it, the bank, by which the CPU's colour writes go at their own time,
 * when the beam has passed the list's last move to it (vecs.c con3_see) */
#define CON3_KEPT(c, v) ((u16)(((c) & 0xE200u) | ((v) & 0x1DFFu)))
extern struct sg_ops *sg, *sg_p;           /* chip.c: the Chunky module, and only while its chip set is presented */
u32 pix24(u32 c);                          /* vecs.c: the Mac screen's pixel for a 24-bit colour */
void row_move(u32 d, u32 s, u32 n);        /* vecs.c: n bytes into the frame buffer */
extern struct ak_ops *ak;                        /* chip.c: the Akiko module (cd32/akiko.h) */
extern int (*ak_acc)(u32 *r, u32 frame);
void cs_load(int set);                           /* bootmenu/bm_stub.c */
extern u8 chip_ntsc;                       /* Agnus: 0 PAL, 1 NTSC (chip.c; vecs.c agnus_live) */
extern u32 beam_own;                       /* VIA clocks x 65536 a line of the Amiga's (vecs.c beam_set) */
extern u32 cclk_hz, paula_k;               /* the colour clock in Hz; Paula's 16.16 step x period (chip.c) */
/* Paula's 16.16 step (samples of the channel per output sample of the sound chip at 22254.5 Hz) times the period: the
 * colour clock x 65536 / 22254.5, PAL 3546895 Hz, NTSC 3579545 Hz (HRM hard_2) */
#define PAULA_K_PAL  ((u32)(3546895.0 * 65536.0 / 22254.5))
#define PAULA_K_NTSC ((u32)(3579545.0 * 65536.0 / 22254.5))
void chip_select(int set);
/* joystick layer on port 2 (adb.c): functions, keys (raw ADB codes), state */
enum { JOY_UP, JOY_DOWN, JOY_LEFT, JOY_RIGHT, JOY_RED, JOY_BLUE, JOY_GREEN, JOY_YELLOW, JOY_PLAY, JOY_FWD, JOY_RWD, JOY_N };
extern u8 joy_keys[JOY_N];
extern volatile u8 joy_on, joy_layout;
struct dx_adb;
extern void (*pad_fn)(struct dx_adb *);         /* adb.c: a game pad's module (pad/pad.c), or 0 */
extern volatile u8 ovl_on;          /* status overlay shown (vecs.c ovl_draw; adb.c: Command + Control + O) */
extern volatile u32 joy_bits[4];     /* by place: port 2, port 1, sticks 3 and 4 on the parallel port */
extern u8 joy2_port;
void joy_hook(void);
/* the CD32 pad's serial protocol on port 2 (adb.c): pad_mode while pin 5 is driven low; POTGO written (its other
 * bits too: POTINP, the paddles' START), CIA-A PRA/DDRA written while pad_mode */
extern volatile u8 pad_mode;
void pad_potgo(u16 v);
void pad_clock(void);
void ports_tick(void);              /* the VIA1 tick: both ports' lines and the parallel port's */
extern u32 pot_t0;                  /* the clock at START, 0 while the counters stand */
void pot_tick(u32 now);             /* the paddles' counters, counted up to the VIA clock now */
extern u32 beam_lq;                 /* vecs.c: VIA clocks a line, 16.16 */
static inline __attribute__((unused)) u16 sr_raise(void) { u16 s; __asm__ volatile("move.w %%sr,%0\n\tori.w #0x0700,%%sr" : "=d"(s) :: "memory"); return s; }
static inline __attribute__((unused)) void sr_restore(u16 s) { __asm__ volatile("move.w %0,%%sr" :: "d"(s) : "memory"); }
u32 clk_now(void);                  /* vecs.c: the VIA clock, at any IPL */
void par_write(int b, u32 reg, u8 v);   /* a parallel port register of CIA b written */
void joy_dat(void);                 /* JOY0DAT and JOY1DAT */
extern u16 joy1_hi;                 /* vecs.c joy_test */
extern u8 pra_pins;                 /* vecs.c: CIA-A PRA input pin levels, and pra_apply puts them into the cells */
void pra_apply(void);
int adb_from_amiga(u8 raw);         /* adb.c: ADB key code of an Amiga raw key code, $FF none */
extern u32 aga_pal[256], pal_gen; /* palette, 24-bit RGB, and its change counter (chip.c) */
int aga_setcol(u32 *pal, u32 n, u16 v, u16 bplcon3, u16 bplcon2);
/* sprites (sprite.c), used by the renderer line by line */
extern u8 spr_arm;                  /* sprites armed by CPU writes (chip.c custom_write) */
extern u16 spr_clx;                 /* collisions of the frame being rendered (CLXDAT bits) */
extern u16 *spr_sv;                 /* the sprites' line, in exec memory (vecs.c rnd_alloc) */
void spr_frame(const u16 *r, u32 arm);
void spr_fmode(u16 f);
void spr_move(u16 reg, u16 v);
#define SPR_NP 64                        /* sprite.c: entries of a line, the 8 sprites and pieces: a move takes 4 of its 227 colour clocks */
#define SPR_CQ 24576                     /* bytes of the lines kept for CLXDAT (spr_cq) */
#define SPR_ENT (SPR_NP * 9 + 82 * 4)     /* longs of the entries and of a line's sprites by groups */
extern u8 *spr_cq;                       /* sprite.c Collisions on demand */
extern int spr_cqm;
extern u32 *spr_ent;                     /* in exec memory (vecs.c rnd_alloc) */
void spr_cut(u16 reg, u16 v, int p);
extern int spr_atn;
extern u16 spr_atm;
void spr_attach(int m);
int spr_attd(u16 reg, u16 v);
int spr_cut_end(void);
extern int spr_ln;                      /* the line of spr_move's moves */
int spr_dma(int y, int on);
extern int spr_dnx, spr_dm, spr_don;   /* spr_dma: up to line spr_dnx (DMA on as spr_don) the armed sprites stay spr_dm */
#define spr_dmaq(y, on) ((int)(y) < spr_dnx && (on) == spr_don ? spr_dm : spr_dma((int)(y), (on)))
extern int spr_cqn;                  /* sprite.c Collisions on demand: lines kept for the next CLXDAT read (bytes; 0: none) */
extern u8 clx_rd, spr_cqp;           /* the program has read CLXDAT since the takeover; planes among the lines kept */
#define CX_DPF 1                         /* spr_later fl */
#define CX_B0 2
#define CX_ES 4
struct cx;                               /* chips/chips.h */
struct cx *spr_later(int m, int w, int g0, int g1, int x0, int res, int pw, u32 clx, int fl, const u8 *px, u8 am,
               const u32 *pt, int planes, int a, int b, int o1, int o2, int lim, int y);
void spr_late(void);
struct ch_ops;                           /* chips/chips.h */
extern const struct ch_ops *co;          /* vecs.c: the chips' module, or 0 */
void cx_work(const struct cx *q);
extern u16 *spr_clxp;                    /* where cx_work and spr_bplcol put what they find: spr_clx, or the line's word (chips/chips.c) */
u32 spr_sig(int m);
extern u8 spr_fr;                     /* the SPRxCTL of the sprites that it was called with, ORed */
#define SPR_PGN 16                       /* sprite.c spr_pg: pages the sprite DMA read in a frame, at most */
extern u16 spr_pg[SPR_PGN];          /* their page numbers (address >> 12, within the chip RAM size), for idle frames (vecs.c) */
extern int spr_pgn;                  /* their number; SPR_PGN + 1: more */
int spr_pixels(int m, const u8 *L, int w, int g0, int g1, int x0, int res, int pw, u16 con2, u16 con4,
               int dpf, u8 bplam, u16 *px, u8 *pc, int max);
void spr_bplcol(const u8 *L, int w, u16 clx);
int spr_ecs_shres(int m, u8 *L, int w, int g0, int g1, int x0, u16 con2, u16 *px, u8 *pc, int max);
extern volatile u32 dr_lo[], dr_hi[];
extern volatile int dr_n;
void chip_init(void);
int mmu_enable(void);
/* Paula's audio channels (paula.c) */
extern u16 adkcon;
int  paula_tick(u32 clk);                        /* tick: the channels up to clk; 1: the next interrupt has a new time */
u32  paula_next(u32 clk);                        /* its VIA clock (vecs.c ev_next) */
void paula_poll(int held);                       /* INTREQR is read (IPL 7), held: by a program at IPL 6 or 7 */
void paula_sync(u32 mask);                       /* channels up to now, before a write changes what they run by */
void paula_adk(u16 v);                           /* ADKCON becomes v */
int  paula_short(int n);                         /* 1: the mixer is to wait with its next n samples */
void aud_irq(u16 bit), ev_aud(int now);          /* vecs.c: INTREQ bit set; the next interrupt has a new time (now: one was raised) */
void paula_dmacon(u16 old, u16 now);
void paula_reg(u32 off, u16 v);                  /* AUDxLC, AUDxLEN, AUDxPER, AUDxVOL, AUDxDAT: the cell too */
void paula_ack(u16 intreq_clr);
int  paula_busy(void);
void paula_dev_irq(int c);                       /* audio.device's channel c at a buffer's end */
extern u8 paula_busy_tick, paula_man;
extern u32 paula_held, paula_t0, paula_spent;   /* VIA clocks: in ticks while paula_man, the tick at work; in paula_tick (audio.c) */
void paula_render(s16 *l, s16 *r, int n);        /* the next n samples at 22254.5 Hz, filtered as on the Amiga */
extern u8 paula_mixer, paula_level;          /* paula_level: autocfg.h PAULA_* */
/* the last blit's finish (chip.c blit_start); on: 1 under way, 2 waits for its DMA, 3 its rows are being moved; hw: lines << 16 | words, 0: only
 * its time is left; ipl: its program's, 8: the copper's; try: vecs.c ev_next; n: its time; hw to n are part of a save state (sav.c); fr: the frame of the program that waits for its rows; mk: the rows between two gaps, less 1;
 * go: vecs.c blit_gaps; -1 while a gap is open */
extern u8 rnd_on;                                /* vecs.c: a render is begun and not through */
void rnd_drop(void);                             /* vecs.c: it is given up */
extern struct blt { u32 end, irq, pc, hw; u8 on, hold, try, ipl; u32 n, fr; u8 mk; signed char go; } blt;
_Static_assert(__builtin_offsetof(struct blt, go) == 29, "cart.S FIRSTINSN");
#define BLT ({ struct blt *b_; __asm__("lea blt,%0" : "=a"(b_)); b_; })          /* its address in a register: short code */
void ir_show(void), blit_done(void), blit_step(void), blit_park(void), blit_all(void); int blit_look(void);
u32 blit_size(u32 reg, u32 v, u32 sv), blit_cc(u32 con0, u32 con1, u32 hw);
u32 clk_now(void), ci_clk(int b); void ev_blit(void); extern u8 ci_in;           /* vecs.c */
u16  vecs_t2(void);                              /* vecs.c: VIA1 T2 now (783360 Hz down-counter) */
extern u32 aud_irqs_c, paula_under_c;

/* private vector table (vbr.c): the CPU's table, the Amiga table programs see, the dispatch to a
 * program's own autovector (cart.S l6_handler) */
extern u32 vbr_tab[], vbr_init_tab[], vbr_chain[], vbr_fault_c;
#define VBR_EXEC 768                             /* vbr_exec_tab: the Amiga table's handlers at start (exec's), in */
#define vbr_exec_tab (vbr_tab + VBR_EXEC)        /* vbr_tab's page behind the Line-A sites (vbr.c) */
extern volatile u32 *vbr_w, *vbr_amiga, rec_tab;
extern volatile u16 disp_sr, disp_vec;
extern u32 disp_prog, disp_whd;
void vbr_init(void);
#define IST_SIZE   16384                         /* istack (vbr.c): bytes, cart.S ISTACK_SIZE */
#define IST_FILL   0x4953544Bu                   /* 'ISTK': istack's fill pattern */
#define IST_CANARY 16                            /* longs at its bottom: the canary (64 bytes) */
#define CO_BLIT    (IST_CANARY * 4 + 2048)       /* a long blit's rows run below this offset in it, */
#define CO_RND     (CO_BLIT + 6144)              /* a render below this one (cart.S co_new); the handlers have the rest */
extern void co_new(u32 *sp, void (*fn)(void), u32 top), co_sw(u32 *sp);
extern u32 istack[], ist_deep, ist_over_c;
#ifndef RELEASE
extern u32 ist_reent[6];                         /* cart.S: ISTACKM slots entered while in use */
#endif
void istack_fill(void);                          /* vbr.c: the pattern, at each cold start */
void istack_check(u32 pc);                       /* vbr.c: from the VIA1 tick */
void crash_istack(u32 pc, u32 lo, u32 deep);     /* crash.c: an interrupt stack overflow recorded */
void vbr_set(int n, u32 handler);
#define AL_SET 1024                              /* Line-A sites (vbr.c, cart.S aline_hook): their set at vbr_tab + AL_SET, */
#define AL_N   256                               /* AL_N entries of 8 bytes */
extern u32 aline_n, aline_sites;
u32 aline_site(u32 pc, u32 on);                  /* vbr.c: the write at pc made a Line-A site (1) or put back (0) */
u16 al_word(u16 op);                             /* vbr.c: the A-line word of a MOVE, 0 for another instruction */
u16 al_orig(u16 w);                              /* vbr.c: the MOVE whose A-line word w is */
void aline_wb(u32 a, u32 d, u32 size, u32 sr);   /* chip.c: a Line-A site's write that is not a plain register */
void vbr_wrote(int n, u32 v);
void vbr_adopt(u32 table);
int  vbr_ours(int n, u32 v);
u32  vbr_get(int n);                             /* slot n of the Amiga table (guarded slots of page 0 included) */
void vbr_put(int n, u32 v);
void vbr_guard_low(volatile u32 *alias);
void vbr_low_fix(int after);                    /* around a write into page 0 */
void vbr_low_enter(void);
extern volatile u32 *vbr_low_w;
int  vecs_prog_ram(u32 a);                       /* vecs.c: a lies in RAM a program can own */
int  vecs_exec_ram(u32 a);                       /* the same, or the port's own in it (own) */
extern u32 own[]; extern u8 own_n;               /* sav.c */
extern u8 low_back;                              /* chip.c: page 0 write protected again at the next tick: */
void low_close(void);                            /* by this */
extern volatile u32 *cm_d; extern u32 cm_v;      /* chip.c: a program's own MMU tables are on: its descriptor of page $1000, as last seen */
void mmu_modes(void);                            /* chip.c: chip RAM takes the cache modes of a program's MMU tables, in a takeover */
extern u32 mmu_v[16];                            /* vbr.c: what programs wrote to the MMU's registers */
u32 prot_set(u32 unused);                        /* chip.c: Kickstart and code write protected */
void crash_prot(u32 pc, u32 sr, u32 a, u32 n);       /* crash.c: a write dropped there, recorded once for each place */
void low_open(void);                             /* chip.c: page 0 writable (the program's own memory) */
u32 chip_mod_pages(u32 lo, u32 hi, u32 *bm);     /* chip.c: pages of [lo, hi) written since the last call (M bits) */
/* chip.c: the M-bit collector: users (bits of a byte per page) over regions, in exec
 * memory (vecs.c mb_alloc); mb_take: the pages of [lo, hi) written since user id took them last */
enum { MBU_RND, MBU_DX, MBU_RTG, MBU_COP, MBU_RND2, MBU_SAV, MBU_CHUNKY };   /* renderer, diagnostic table (chip_mod_pages), rtg_shadow,
                                                       * copper list reuse, idle frames (sprite pages), save states
                                                       * (sav.c); 6-7 free */
#define MB_REGIONS 2                             /* chip RAM with its mirrors below 2 MB; Picasso96 board memory in RAM */
struct mb_reg { u32 lo, n; u8 *b; };             /* pages [lo, lo + n * 4096), a byte each; n 0: none */
struct mb_set {
	u32 cend;                                    /* r[0] (chip RAM, from 0) ends here: n * 4096 */
	struct mb_reg r[MB_REGIONS];
	volatile u32 **pt;                           /* chip RAM: the descriptor of each 256 KB's first page (chip.c mb_tables) */
};
void mb_tables(struct mb_set *s);                /* chip.c: fills s->pt (cend >> 18 entries) */
extern struct mb_set *mb_set;                    /* 0: none (before mb_alloc, or no memory) */
extern struct mb_reg mb_xr;                      /* chip.c: a region of the cartridge's (sav.c: fast RAM during a takeover) */
u32 mb_take(u32 id, u32 lo, u32 hi, u32 *bm);
extern u32 mbit_self;                            /* chip.c: M bit self-check at the start, 1 right */
void crash_super(void (*fn)(void));              /* crash.c: fn in supervisor mode at IPL 7 (exec Supervisor) */
struct rpt_ent;
extern u8 vbr_virt0; extern u32 whd_keys;         /* vbr.c: a takeover, a program's own vectors in use; WHDLoad's key handler */
extern u8 vbr_lost;                              /* cart.S acc_low: the CPU was on VBR 0 */
void vbr_movec(u32 *regs, u32 frame);           /* vbr.c: a rerouted MOVEC (exc_report) */
void vbr_tick(u32 v, u32 pc);                    /* vbr.c: the tick found VBR at v, or a level handler in an adopted table */
extern u32 vbr_res_a;                            /* vbr.c: the program's unused vectors still to clear (vbr_res_clear) */
void vbr_res_clear(void);
extern volatile u32 *vbr_os;
void rec_take(int on, u32 anchor);               /* vbr.c: program records at the takeover (1) and the return (0) */
struct rc_c2p;
void c2p_rec(struct rc_c2p *c);                  /* vecs.c: a record's c2p routine looked for from the takeover on (0: none) */
/* save states under WHDLoad (sav.c; docs/cartridge.md "Save states"): a part of the state the port keeps beside the
 * cells, in a table per file (sv_vecs, sv_paula; sav.c sv_chip) ending with id 0; SVF_LIVE: it changes with time alone */
struct sv_ent { u8 id, flags; u16 bytes; const void *at; };
#define SVF_LIVE 1
#define SVF_PTR  2                               /* at: the address of a pointer to it */
extern const struct sv_ent sv_vecs[], sv_paula[], sv_m68k[];
void paula_follow(u32 clk);                         /* a state was loaded: Paula's time goes on from now */
void paula_mem(u16 *q);                          /* paula.c: the output ring's memory (vecs.c rnd_alloc) */
extern volatile u8 sav_req;                      /* adb.c: 1 the save key, 2 the load key, + 16 * file slot */
void sav_c2p(void), sav_follow(void);            /* vecs.c: before a save or load; after a load's cells */
void sav_base(u32 anchor), sav_end(void);        /* vbr.c: the takeover, an address in the code that set VBR; the return */
void sav_hold(u32 task), sav_drop(u32 task);    /* vbr.c: WHDLoad's start and end (its task) */
void own_del(u32 lo);
extern u8 ln_due;                               /* vecs.c: the beam has more lines than the renderer's per-line tables */
void ln_fit(u32 sr, u32 pc);
void own_add(u32 lo, u32 size);                  /* vecs.c exec_alloc: exec memory the cartridge keeps, in no state */
void rec_hook(void);                             /* vbr.c: program records at a program's start under the OS */
void joy_set(int on);                            /* adb.c: the joystick layer on or off */
extern u8 rec_on;                                /* vbr.c: a takeover is going on */
void chip_live(int set);                         /* vecs.c: chip set changed while programs run (program records) */
void agnus_live(int ntsc);                       /* vecs.c: Agnus PAL or NTSC, its clocks (boot settings, program records) */
int vbr_search(u32 at);                          /* vbr.c: a program's MOVEC VBR and MMU instructions near at rerouted */
extern u16 irq_soft;
extern u16 irq_late;                                    /* vecs.c vecs_enable: an interrupt that waits for one instruction, its INTREQ bits */
#define LATE_T1   0x4000                                /* that one is let through and traced, its trace has not come */
extern signed char irq_new;                              /* chip.c custom_write: INTENA or INTREQ written with SET */
int  vecs_disp(int ipl, int bit);                /* vecs.c: INTREQ bit set up for cart.S l6_disp from another interrupt, or -1 */
void beam_live(void);                            /* vecs.c: VPOSR/VHPOSR cells from the VIA clock now */
void cop_stop(u16 v);                       /* vecs.c: DMACON is written with v: the copper's DMA goes on or off (before dmacon changes) */
void cop_go(u32 off);                       /* vecs.c: COPJMP1, COPJMP2 (off) strobed; 0: DMACON written while cop_idle is set */
extern u8 cop_idle;                         /* vecs.c: the copper was started with its DMA off */
void beam_set(void);                             /* vecs.c: the beam's lines and line time from BEAMCON0, HTOTAL, VTOTAL */
void beam_vposw(u16 v);                          /* vecs.c: VPOSW written by the CPU (LOF) */
void joy_test(u16 v);                            /* vecs.c: JOYTEST written by the CPU (the four counters' bits 7-2) */
void cus_late(void);                             /* vecs.c: cia_live for a read at IPL 6 or 7; at a frame's end the frame's too */
void cia_live(void);                             /* vecs.c: CIA timers, TODs, ICR cells, INTREQ now */
void cia_poll(u32 a);                            /* vecs.c: the same before a program's access to a CIA from TALO on */
void clk_hook(void);                             /* vecs.c: timer.device's ReadEClock and GetSysTime through cia_now */

/* 68000 compatibility and CPU Options (m68k.c) */
int  m68k_compat(u32 frame, u32 vec);
void m68k_patch_handler(u32 h);
void cpu_settings(u32 hwinfo17);
void cpu_apply(u32 execbase);
void cpu_rom_restore(void);
/* vecs.c kept_exec: the exec.library kept in RAM that this start patched, [lo, hi) and the longword that keeps its sum (0: none) */
struct kept_exec { u32 lo, hi, fit; };
extern struct kept_exec kept_x;
u32  kept_sum(void);
void kept_fit(u32 s);
u32  m68k_handler(int n);
extern int cache_mode, cpu_sel, m68k_on;   /* CPU Caches 0-4 (chip.c), CPU 0-6, 68000 Compatibility */
extern u32 cpu_attn_real, cc_allow, cc_orig;
extern const u8 cpu_cache_default[7];
void cc_hook(void);

#define BLOG_SIZE 16384                 /* RAM log ring (vecs.c blog_put, bootlog.c), power of 2; must match cart/link.ld BLOG_RING (0, no ring, in RELEASE=1) */
/* Debug console (vecs.c). RELEASE: each call reduces to the evaluation of its arguments, so no log
 * text reaches the binary; the messages of events.h become events. */
#include "events.h"
#ifdef RELEASE
#define puts_(s) ev_text(s)
#define hex(v, n) ((void)(v), (void)(n))
#define dec_(v) ((void)(v))
static inline __attribute__((unused)) void logf_(const char *f, ...) { (void)f; }
#else
void puts_(const char *s);
void hex(u32 v, int n);
void dec_(u32 v);
void logf_(const char *f, ...);                  /* vecs.c: several of them in one call, which takes less room */
#endif
#endif
