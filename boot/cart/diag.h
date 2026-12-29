/* Cartridge diagnostic table, read by the hardware probe (bench/hwprobe/hwprobe.c, docs/diagnostics.md "Hardware
 * probe"). RTGINFO[15] ($00F7F13C, the handoff page of vecs.c) holds the address of struct dx_tab;
 * 0 = no table. The table holds numbers only: an entry names a cell by id (enum dx_id below), and the
 * probe's string table gives each id its label.
 * Entry: size = bytes of one value (1, 2 or 4; 0 = an address: a function, a buffer, or a structure
 * whose layout is fixed below), count = number of values, the first at addr, the next at
 * addr + stride (struct arrays: one entry per field). Version 1. */
#ifndef DIAG_H
#define DIAG_H
#define DX_MAGIC   0x44494147          /* 'DIAG' */
#define DX_VERSION 1
#define DX_SLOT    15                  /* RTGINFO index */

struct dx_ent { unsigned short id; unsigned char size, count; unsigned int addr; unsigned short stride, grp; };
struct dx_part { const struct dx_ent *ent; unsigned int n; };
struct dx_tab { unsigned int magic; unsigned short version, nparts; struct dx_part part[8]; };

/* virtual CIA timer (vecs.c struct ciat): run flag, last cell value, latch */
struct dx_ciat { unsigned char run; unsigned short last, lat; };
/* ADB transaction log entry (adb.c): VIA tick count, command byte, data length (0xFF = bus timeout),
 * up to 8 data bytes */
#define DX_ADB_N 64
struct dx_adb { unsigned int tick; unsigned char cmd, len, b[8]; unsigned short pad; };
/* trapped custom-register writes (chip.c acc_fault_c; development builds): writes per register (offset / 2),
 * the samples no site holds (chip.c trap_site: slots taken), and the most frequent writing sites, from one write
 * in DX_SITE_SMP. A site: the stacked PC (0: a free slot), its samples, the register offset of its first write,
 * the form (bits 1-0: SSW
 * SIZE, 0 long, 1 byte, 2 word, 3 line; bit 2: MOVEM; bit 3: completed from the frame's write-backs, so the
 * PC is that of an instruction after the writing one, M68040 UM 8.2.1 and 8.4.6). */
#define DX_SITES 64
#define DX_SITE_SMP 7
struct dx_site { unsigned int pc, n; unsigned short reg; unsigned char form, pad; };
struct dx_traps { unsigned int reg[256], lost; struct dx_site site[DX_SITES]; };
/* trapped CIA writes (chip.c cia_note; development builds), recorded while on is not 0
 * (HWProbe SPEED sets it for its Workbench part, so that the trap costs no more elsewhere): writes per register, index
 * 0-15 CIA-A ($BFE001 + $100 x index), 16-31 CIA-B ($BFD000 + $100 x (index - 16)), the samples no site holds, and the
 * sites as in struct dx_traps (reg: the index of the site's first write) */
#define DX_CIA_SITES 32
struct dx_ciatraps { unsigned int on, reg[32], lost; struct dx_site site[DX_CIA_SITES]; };

enum dx_grp { DG_CHIP = 1, DG_RENDER, DG_SYS, DG_MEM, DG_CIA, DG_PAULA, DG_AUDIO, DG_SERIAL, DG_ADB, DG_JOY,
              DG_LOG, DG_SCSI, DG_FUNC };

enum dx_id {
	D_NONE,
	/* chip.c */
	D_INTENA, D_INTREQ, D_DMACON, D_ADKCON, D_CHIPSET, D_BLITS, D_BIGBLITS, D_WFAULTS, D_CMFAULTS, D_TRFAULTS,
	D_DIRTY_N, D_PAL_GEN, D_PTE_CUSTOM, D_MMU_PTR_NEXT, D_MMU_PT_NEXT,
	/* vecs.c: renderer */
	D_FRAMES, D_TICKS, D_RENDERS, D_RND_CLK, D_RND_ROWS, D_RND_FULL, D_RND_MAX, D_RENDER_DIV, D_CLUT_MODE,
	D_CLUT_OWN, D_CLUT_DIRECT, D_FB, D_FBROW, D_FBW, D_FBH, D_FBDEPTH, D_COP_C2, D_LASTCOP, D_LASTC2,
	D_LASTCON, D_LASTN, D_FIRSTP, D_LASTP, D_HAM, D_MULTI, D_SFM, D_DIRECT, D_EHB, D_GFXBASE, D_VPOS,
	D_DISP_SR, D_RTG_OFF,
	/* vecs.c: system */
	D_HAVE_HW, D_DUAL_SCC, D_CONS_OFF, D_SCC_BASE, D_RAM_SIZE, D_FAST_LIMIT, D_EXC_COUNT, D_MACIRQ, D_L5,
	D_ASC_IRQ_ST, D_ASC_DEAD, D_DEV_LOCK,
	/* vecs.c: memory */
	D_CK, D_CK_N, D_RES_LO, D_RES_HI, D_RES_N,
	/* vecs.c: virtual CIAs */
	D_CIA_TA_A, D_CIA_TB_A, D_CIA_TA_B, D_CIA_TB_B, D_CIA_MASK_A, D_CIA_MASK_B, D_CIA_PEND_A, D_CIA_PEND_B,
	D_CIA_DELIV_A, D_CIA_DELIV_B, D_KEYS_DELIVERED, D_T2_ACC, D_CIA_ACC,
	/* paula.c */
	D_P_POS, D_P_END, D_P_PER, D_P_VOL, D_P_MODE, D_P_STARVED, D_P_MQR, D_P_MQW, D_PAULA_MIXER, D_PAULA_LAG,
	D_AUD_IRQS, D_PAULA_UNDER,
	/* devices/audio.c */
	D_A_CUR, D_A_QH, D_A_PTR, D_A_LEN, D_A_IDX, D_A_STEP, D_A_VOL, D_A_CYCLES, D_A_KEY, D_A_PREC, D_A_STOPPED,
	D_A_ALLOCQ, D_A_NEXTKEY, D_ASC_UP, D_ASC_ON, D_ASC_BM, D_ROM_VOL, D_ROM_FIFO, D_ASC_VOL, D_TIME_PACE,
	D_SAMPLES, D_WRITES, D_LEVEL_EST, D_PACE_ACC, D_SINCE,
	/* devices/serial.c */
	D_S_ON, D_S_OPENS, D_S_BAUD, D_S_READLEN, D_S_STOPBITS, D_S_SERFLAGS, D_S_WR3, D_S_WR4, D_S_WR5, D_S_TC,
	D_S_RBSIZE, D_S_RBH, D_S_RBT, D_S_ERR, D_S_OVR, D_S_RXOFF, D_S_TXOFF, D_S_STOPPED, D_S_RR0, D_UNIT1_OK,
	D_DEF_BAUD, D_SER_RX, D_SER_TX,
	/* adb.c */
	D_ADB_KEYS, D_ADB_MOUSE, D_ADB_SR, D_ADB_REPLIES, D_ADB_BTN, D_ADB_LAST_STATUS, D_ADB_LAST_STATE,
	D_ADB_STATE, D_ADB_LAST_POLL, D_MOUSE_X, D_MOUSE_Y, D_MOUSE_LEFT, D_MOUSE_RIGHT, D_ADB_LOG, D_ADB_LOG_N,
	D_ADB_REQ, D_JOY_ON, D_JOY_LAYOUT, D_JOY_BITS, D_JOY_KEYS, D_LL_CALLS, D_LL_BASE,
	/* vecs.c: RAM log */
	D_BLOG_BUF, D_BLOG_POS, D_BLOG_SIZE,
	/* scsi.c */
	D_ESP_OK, D_NBOOTVOL,
	/* functions */
	D_FN_SNDVARIANT,
	/* devices/serial.c: receive interrupt */
	D_SER_IRQ, D_SER_RXI, D_SER_STORM,
	/* devices/serial.c: MIDI mode */
	D_S_WR11, D_S_MIDICLK, D_S_MIDI,
	/* devices/serial.c: Paula's serial port */
	D_S_PAULA, D_PS_CH, D_PS_DR, D_PS_PER, D_PS_RX, D_PS_TX, D_PS_DROP,
	/* paula.c: the level (autocfg.h PAULA_*; HWProbe SPEED sets it for its measurement) */
	D_PAULA_LEVEL,
	/* chip.c: trapped writes by register and site (struct dx_traps; development builds) */
	D_TRAPS,
	/* vecs.c: the renderer's parts (VIA clocks: copper run and signatures, line loop; rows the rolling band
	 * alone drew and their clocks; lines gone through for sprites alone) */
	D_RND_COPCLK, D_RND_LINECLK, D_RND_BANDROWS, D_RND_BANDCLK, D_RND_SPRLINES,
	/* chip.c: trapped writes into page 0; vecs.c: interrupts per Mac level that no source of the extension claimed
	 * (index 0: the spurious interrupt, vector 24; 7: the level 7 autovector, passed on to the Amiga table) */
	D_LOWFAULTS, D_IRQ_UNEXP,
	/* vbr.c: the Amiga table (vbr_amiga: 0, or the table a program moved VBR to; HWProbe NMI puts its level 7
	 * handler into slot 31 there) */
	D_VBR_AMIGA,
	/* chip.c: bus errors resumed by the fix-up table (cart.S fix_tab: the pseudo-DMA moves of scsi.c esp_blind) */
	D_FIX_TEA,
	/* chip.c: access fault loops given up (the fault-loop guard, acc_fault_c); development builds: the address whose
	 * fault is taken doing nothing, so that it comes back (bench/crashtest's loop step) */
	D_FAULT_LOOPS, D_LOOP_TEST,
	/* chip.c: not 0: every descriptor change of the trap paths flushes with PFLUSHA instead of PFLUSH (An) of its page;
	 * bit 0 the cell's own (HWProbe SPEED measures both), bit 1 set with 24-bit user tables */
	D_FLUSH_ALL,
	/* chip.c: the M bit self-check at the start (mbit_check: 1 right, 2 M clear after a write that followed a read, 3
	 * M set by a read, 0 not run) and the modified-page collector u32 chip_mod_pages(u32 lo, u32 hi, u32 *bm),
	 * supervisor mode: the pages written since its last call, a user of its own of the
	 * M-bit collector (chip.c mb_take), so that it takes no page from the renderer or rtg_shadow */
	D_MBIT_SELF, D_FN_MOD_PAGES,
	/* vecs.c: the renderer on the M bits: bit 0 the rolling band instead (A/B), bit 1 no
	 * frame reuse for scrolling (A/B), bit 2 no copper list reuse (A/B, vecs.c "Copper list reuse"), bit 3 no idle frames
	 * (A/B, vecs.c "Idle frames"), bit 4 a new buffer drawn whole (A/B, vecs.c line_f), bit 5 the lines in the blits'
	 * ranges drawn with M bits too (A/B, vecs.c "Render policy"); the written pages it
	 * found and the lines it drew for a changed row signature */
	D_RND_BAND, D_RND_MPAGES, D_RND_MLINES,
	/* vecs.c: frame reuse for scrolling (cart/vecs.c "Scrolling", scr_move): renders whose rows were reused, rows moved */
	D_RND_SCROLL, D_RND_SCRROWS,
	/* vbr.c: the interrupt stack: its address (IST_SIZE bytes, the lowest 64 the canary),
	 * its deepest use in bytes (from its fill pattern), the overflows found (canary overwritten); development builds:
	 * the entries of each ISTACKM slot (cart.S: l6_sp, acc_sp, trace_sp, scc_sp, al_sp, exc_sp) that found it in use */
	D_ISTACK, D_ISTACK_DEEP, D_ISTACK_OVER, D_ISTACKM_REENT,
	/* vbr.c: Line-A sites (cart.S aline_hook): the writes carried out (Kickstart's sites', G5b,
	 * among them), the sites in the set (programs' only), and
	 * u32 aline_site(u32 pc, u32 on), supervisor mode: on 1 makes the write at pc a site, 0 puts it back; 1 done */
	D_ALINE_N, D_ALINE_SITES, D_FN_ALINE,
	/* move16.h: not 0 = no MOVE16 in the renderer's row copies and fills, rtg_shadow and Mac.card
	 * (for comparison: HWProbe SPEED measures both); the cell is RTGINFO[16] ($00F7F140), which Mac.card reads too */
	D_MOVE16,
	/* vbr.c: the program records' table (struct rc_tab below; 0: none), written by C:LoadRecords, cleared at every start */
	D_RECORDS,
	/* vecs.c: the c2p shortcut: u32 c2p_site(u32 pc, struct dx_c2p *t), supervisor mode */
	D_FN_C2P,
	/* vecs.c: the render's parts without the interrupts nested in it (VIA clocks, RP_* below)
	 * and the laps that closed each; D_RND_LPARTS (1) only in a build that clocks the line loop's parts as well
	 * (make RNDLAPS=1; each lap's own cost in the part it closes) */
	D_RND_PART, D_RND_PARTN, D_RND_LPARTS,
	/* scsi.c: the network console (development builds; docs/diagnostics.md "Network console"): u32[6], the switch (1 on,
	 * 0 off), the DaynaPORT's SCSI ID (~0: none), frames sent, ticks that found the bus held, log bytes lost, sends failed */
	D_NETLOG,
	/* vecs.c: renders that found the frame the last drawn one again and drew nothing (cart/vecs.c "Idle frames") */
	D_RND_IDLE,
	/* devices/serial.c: unit 0 on the Wi-Fi link (u8 per unit), bytes received while unit 0 was closed; scsi.c: the
	 * serial link over Wi-Fi (docs/serial-midi.md "Serial link over Wi-Fi"): u32[14], on, the DaynaPORT's SCSI ID, frames
	 * sent, taken, lost, dropped, not taken, bytes sent, taken, ARP answers, READ(6) commands, bus held, failed, the
	 * peer's IPv4 */
	D_S_LINK, D_SL_DROP, D_SERLINK,
	/* chip.c: trapped CIA writes since the start (ciafaults_c); by register and site (struct dx_ciatraps; development
	 * builds) */
	D_CIAFAULTS, D_CIA_TRAPS,
	/* vecs.c: the rate in effect: 1 every frame, 2 every second; with D_RENDER_DIV 3, Display Updates Automatic, by the
	 * render time 1, 3 (two frames of 3) or 5 (two of 5) (cart/vecs.c render_cur) */
	D_RENDER_CUR,
	/* chip.c: Agnus, 0 PAL, 1 NTSC (vecs.c agnus_live; a program record's "Agnus") */
	D_NTSC,
	/* adb.c: ADB transactions given up because no interrupt came (ADB_WAIT); development builds: 1 or 2 makes the next
	 * interrupt in A_SENDING or A_READING one that did not come (bench/adbtest) */
	D_ADB_LOST, D_ADB_DROP,
	/* scsi.c: the SCSI chip's clock (espclk.h struct espclk): VIA clocks of the measure, kHz by them (0: none), the conversion
	 * factor, time-out and Configuration 3 registers as set */
	D_ESP_CLK,
	/* scsi.c: the disk cache (diskcache/diskcache.h DC_ON to DC_DROPS): u32[8], the switch (1 on, 0 off), bytes held, reads, reads served
	 * without a command, read commands, 512-byte blocks read ahead, times the memory was given back, times a drive's blocks were dropped */
	D_DCACHE,
	D_COUNT
};
/* the render's parts (D_RND_PART), in their order: its entry, the registers and the copper run; the signatures and the
 * frame scan; the frame setup up to the line loop (CLUT, redraw choice, dirty ranges, sprites, palette); the line loop
 * (with RNDLAPS: its rest after the last lap); after the lines (rows left, overlay, CLXDAT); the VIA ticks nested in
 * renders (from their entry to their return in vecs_service). With RNDLAPS also the line loop's, line by line: the line
 * before's end (plane pointers moved on) and the copper moves up to this one; sprite DMA (sprite.c spr_dma); the layout;
 * on a display line the window test and its rows on the Mac screen; on the first, the frame's work there (the row
 * mapping, the M-bit page look, pg_frame); the blitter's dirty ranges, the M bits (line_m) and the c2p copy (c2p_at);
 * the sprite signature (spr_sig); the redraw choice's rest (rolling band, collision test, pf_test); on a line gone
 * through (drawn, or with sprites for their collisions) its playfield pixels (c2p_line); its sprite pixels and
 * collisions (spr_bplcol, spr_pixels); its output and rows */
enum { RP_COPPER, RP_SIG, RP_SETUP, RP_LOOP, RP_END, RP_NEST, RP_LEND, RP_LSPR, RP_LLAY, RP_LMAP, RP_LFIRST, RP_LDIRTY,
       RP_LSSIG, RP_LSEL, RP_LPF, RP_LSP, RP_LPIX, RP_N };

/* Program records (docs/bootmenu.md "Program records"): C:LoadRecords (amiga/loadrecords.c) reads ENV:Records and
 * builds this table in exec memory (MEMF_PUBLIC, kept until the next start); its address goes into the cell D_RECORDS,
 * which the extension clears at every start (vecs.c cart_state). A record names its program by key (a WHDLoad slave's
 * file name or a command name, as written in the file) and carries settings: each the cell it sets (enum dx_id above)
 * and the cell's value (amiga/records.h: the settings, their cells and their values). A second run of LoadRecords puts
 * its table in place under Forbid and frees the one before (its size in the header), so a reader in supervisor mode
 * takes what it needs from the table while it runs and keeps no pointer into it: the extension reads it at a
 * program's takeover (cart/vbr.c rec_take) and at its start under the OS (vbr.c rec_cmd_start, rec_task_start, under
 * Forbid), taking only records.h's cells and values. The one pointer it keeps is to a record's c2p routine (struct
 * rc_c2p below), from the takeover to the return, while no program under the OS runs LoadRecords. */
#define RC_MAGIC   0x52454353          /* 'RECS' */
#define RC_VERSION 2
#define RC_KEY     32                  /* key bytes with the closing 0 */
#define RC_SETS    8                   /* settings per record at most */
struct rc_set { unsigned short id, pad; unsigned int val; };
/* c2p: 0, or the record's c2p routine (struct rc_c2p below), in the same block as the table */
struct rc_ent { char key[RC_KEY]; unsigned short n, pad; unsigned int line; struct rc_set set[RC_SETS]; unsigned int c2p; };
/* size: bytes allocated; lines: lines of ENV:Records read; bad: lines not taken (LoadRecords named each on the console) */
struct rc_tab { unsigned int magic; unsigned short version, pad; unsigned int n, size, lines, bad; struct rc_ent ent[]; };

/* The c2p shortcut (docs/cartridge.md "c2p shortcut"). c2p_site(pc, t) makes the first word of
 * a program's chunky-to-planar routine at pc the A-line word $A800 (a Line-A site, cart.S aline_hook): a call of the
 * routine then copies the chunky buffer into one of the program's record buffers and returns to the caller as its
 * RTS would, without writing the planes; the renderer shows that copy on the lines whose plane pointers lie in the
 * record's planes. t = 0 puts the routine's word back. One table at a time, in the program's memory until it is
 * taken back. Registers: 0-7 d0-d7, 8-15 a0-a7, as they are at the routine's entry. A routine that takes its buffers
 * from a context in memory (a structure its caller set up) names it: cbase, the register or the routine's own address
 * it lies at (cofs bytes on), and the values read there (struct dx_c2p_val); every field from cbase on 0: none (the
 * registers and the sizes above, as HWProbe SPEED uses it). */
#define DX_C2P_REC 4
#define DX_C2P_PC  17                   /* cbase: the context lies at the routine's entry + cofs (PC-relative) */
struct dx_c2p_rec {
	unsigned int pl[8];                 /* the planes the routine was last given (masked to chip RAM; the context's offset added) */
	unsigned int gen, shown;            /* the copy's number (cartridge), the number the renderer last drew */
	unsigned char *buf;                 /* w * h bytes of the table, 16-byte aligned (the program's) */
	unsigned short w, h;                /* the last copy's pixels a row and rows (cartridge) */
};
/* a value of the context: the 2 or 4 bytes (size) at the context + off, shifted left by shl; size 0: none */
struct dx_c2p_val { short off; unsigned char size, shl; };
struct dx_c2p {
	unsigned char rck, rpl, depth, nrec;     /* register of the chunky buffer, of the planes; planes (1-8); records (1-DX_C2P_REC) */
	unsigned short w, h, cmod, bpr;          /* pixels a row (a multiple of 32), rows (with a context: the largest copy a
	                                          * record holds), chunky bytes from row to row (0: the copy's width), plane
	                                          * bytes from row to row */
	unsigned int pstep;                      /* bytes from plane to plane; 0: register rpl holds the address of the plane pointers */
	unsigned int calls;                      /* calls the cartridge took */
	struct dx_c2p_rec rec[DX_C2P_REC];
	unsigned char cbase;                     /* the context: 0 none, 1-16 register cbase - 1 at the entry, DX_C2P_PC the entry */
	unsigned char cmask, cval;               /* a call is taken when (the context's byte at cif & cmask) == cval (cmask 0: always) */
	unsigned char cxm, cym, pad;             /* the copy's pixels doubled across when that byte & cxm is not 0 (width then
	                                          * counts the planes' pixels, the chunky buffer's rows hold half), its rows
	                                          * doubled when that byte & cym is not 0 (rows counts the chunky buffer's) */
	short cif;
	int cofs;                                /* the context's address: the base + cofs */
	struct dx_c2p_val ck, cw, ch, cpo;       /* from the context (size 0: the register rck, w, h, 0): the chunky buffer, the
	                                          * copy's width (a multiple of 16, at most w) and rows (at most h), the bytes
	                                          * from each plane's start to the copy's first byte */
	unsigned int tramp;                      /* a call not taken goes on here (the routine's first instructions, then a jump
	                                          * to the rest); 0: such a call returns as a taken one, with no copy */
	unsigned int skipped;                    /* calls not taken (cartridge) */
};

/* A program record's c2p routine (docs/bootmenu.md "Program records", C2P=): found by its first bytes (sig) during the
 * program's takeover, then made the site of table t (cart/vecs.c c2p_seek, c2p_site). tlen: of those bytes, the whole
 * instructions a call not taken runs at tramp (written by the cartridge: those bytes and a JMP to the routine's rest;
 * at most RC_TLEN); 0: none. The records' buffers lie in the table's block (C:LoadRecords). */
#define RC_SIG  32
#define RC_TLEN 10
struct rc_c2p {
	unsigned char sig[RC_SIG];
	unsigned char nsig, tlen, pad[2];
	unsigned short tramp[8];
	struct dx_c2p t;
};

/* entry initialisers: a variable, an array, a field of a struct array, a function or buffer address */
#define DX_V(id, v, g)     { id, sizeof(v), 1, (unsigned int)&(v), 0, g }
#define DX_A(id, a, g)     { id, sizeof((a)[0]), sizeof(a) / sizeof((a)[0]), (unsigned int)(a), sizeof((a)[0]), g }
#define DX_F(id, a, f, g)  { id, sizeof((a)[0].f), sizeof(a) / sizeof((a)[0]), (unsigned int)&(a)[0].f, sizeof((a)[0]), g }
#define DX_S(id, v, g)     { id, 0, 1, (unsigned int)&(v), sizeof(v), g }
#define DX_P(id, p, g)     { id, 0, 1, (unsigned int)(p), 0, g }
#define DX_N(a)            (sizeof(a) / sizeof((a)[0]))
#endif
