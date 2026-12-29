/* Between the cartridge and the chips' module (chips/chips.c, docs/cartridge.md "The chips' module"): the tables of the
 * renderer that both work on, what the module takes from cart/vecs.c (struct ch_cart, one entry of the call table
 * bm_calls.h) and what its entry returns (struct ch_ops; the cartridge's pointer to it is co, 0 without the module).
 * Included after cart/vecs.h.
 * Something added stands under the heading of its subject, here in both structures, in ch_cart's values (cart/vecs.c) and
 * in the module's ops (chips.c), all of them by name; a subject without a line yet has its heading. Both sizes stand at
 * the start of ch_cart, and the module's entry compares them: a cartridge and a module of two builds do not meet. */
#ifndef CHIPS_H
#define CHIPS_H

/* a move of the copper (cart/vecs.c copper_run), in the order the beam meets them */
struct cev { u16 line, reg, val; };     /* reg: bits 8-1 the register, bits 15-9 where on its line (EV_AT), 0: at its start */
#define EV_REG(e) ((e).reg & 0x1FEu)
/* a WAIT with BFD 0 among the moves, where its comparison is met: a move to NO-OP ([HRM] B, $1FE), with a value to know it by */
#define BFD_R 0x1FE
#define BFD_V 0xBFD0
/* reg bit 0: a late move, made so near its line's end that it counts from the start of the next one, where it stands (copper_run);
 * EV_PL is its place on the line before */
#define EV_LATE(e) ((e).reg & 1u)
#define EV_PL(e) ((u32)(e).reg >> 9)
#define EV_AT(e) (EV_LATE(e) ? 0 : EV_PL(e))
#define EV_KEY(e) (((u32)(e).line << 20) ^ ((u32)(e).reg << 16))      /* line, place and register, for the signatures */
#define EV_BIG 17920                            /* moves of a frame at most (cart/vecs.c rnd_alloc) */
struct evl { u32 n; struct cev e[1]; };         /* a list of them (ch_ops cw_merge) */

/* the display window from a line on, in lores pixels of Denise's counter: [hs, he) but for [g0, g1); hs = he: closed (ch_ops dw_run). n: a line with
 * more than one closed part has so many, from g on in the module's list */
struct dw_run { short line, hs, he, g0, g1, g, n; };

/* a copper list kept (cart/vecs.c "Copper list reuse") */
#define CL_K 9                                  /* words of the key */
#define CL_RN 8                                 /* runs of the list kept (more: the list is not kept) */
struct cslot {
	struct cev *ev;                             /* the moves (ev_buf while this list is the one used) */
	struct cim *ci;                             /* the ci moves (ci) */
	u32 key[CL_K];
	u32 n, cin, c2;                             /* moves, ci moves, cop_c2 */
	u32 nr, lo[CL_RN], hi[CL_RN];               /* the bytes read: nr runs [lo, hi); CL_RN + 1: too many */
	u32 sig, esig, ssg;                         /* vecs_render's signatures of the moves (sok bit 0), scr_sig's part (bit 1) */
	u32 top;                                    /* its first moves, made already as the frame began to run it (copper_run) */
	u8 ok, sok, big, bw;                        /* ok: the moves are those of the list in memory; big: more than half the room; bw: a WAIT with BFD 0 among them */
};

/* the frame CLUT (cart/vecs.c, the comment above xm) */
struct xmt { u32 clut[256]; u16 ht[512]; u8 m0[256], map[256], fl[256], dl[256], db[32]; };

#define MAXROWS 1024
#define MAXW 2048                               /* pixels in one fetched line (super-hires overscan is < 1500) */
#define MAXSP 2048                              /* visible sprite pixels in one line (8 sprites x 64 x 4 super-hires pixels) */
#define CW_NOLN 0xFFFFu                         /* ch_cart cop_ln */
#define BD_NONE 0xFF00FF01u                     /* ch_ops row, bd_rows: no pixel, at any depth */
/* The renderer's tables, in exec memory (cart/vecs.c rnd_alloc) */
struct rtab {
	u32 fpal[256], refpal[256];             /* vecs_render: the palette along the frame; at its first display line */
	u32 pal0[256], pal[256];                /* vecs_render: the frame's palette at its top; the line palette's pixels */
	u32 t4[256];                            /* ecs_shres_line: a lores pixel's 4 playfield pixels to colour indexes */
	u32 clut[256];                          /* clut_cur: the colours in the DAFB's CLUT */
	u32 raw32[MAXW / 4 + 8];                /* vecs_render: one line of chunky pixels (colour indexes), 32-bit aligned */
	u16 r[256];                             /* vecs_render: the registers at the line */
	u8 dpf[256];                            /* dpf_map's table */
	u16 row_x0[MAXROWS], row_x1[MAXROWS];   /* row_span (below) */
	u16 spx[MAXSP];                         /* vecs_render: the line's sprite pixels' positions (spc: colours) */
	u16 sv[MAXW + 64];                      /* sprite.c spr_sv */
	u32 ent[SPR_ENT];                       /* sprite.c spr_ent */
	u16 mq[2 * 2048];                       /* paula.c: the output ring, 2048 stereo samples (paula_mem) */
};

struct fdhw; struct fdrive;                     /* cart/floppy/fd.h */
struct cop_ln;                                  /* cart/vecs.c line_cop */
/* a strobe of the copper by the CPU in the picture: the list from there on (bit 0: by COPJMP2), its line and its place on that (EV_AT) */
struct cop_s { unsigned int lc; unsigned short line, at; };
struct cop_j { struct cop_s s; unsigned int fr; unsigned short was; unsigned char n, pad; };    /* expected in the next n frames; the last one's frame and line; s.line 0: none */
#define CJ_N 16
/* a colour changed within the line being drawn (vecs_render's list; chips.c "colours within a line"): the colour before and after, the move's
 * place (EV_PL), the colour's index, the move's number in the frame's list. A move takes 4 of a line's 227 colour clocks at least */
#define LCOL_N 64
struct lcol { u32 rgb, nw, at, n, e; };
/* lc_set's kind: bits 0-1 as pal_ehb (EHB, HAM6, HAM8), and */
#define LC_HB 4                                 /* HAM in bytes (8-bit video with RGB332 colours) */
#define LC_ES 8                                 /* ECS super-hires, */
#define LC_DEC 16                               /* shown 2:1 */
/* registers changed within the line being drawn (chips.c "registers within a line"): the move's number in the frame's list, the value before it */
#define RG_N 60                                 /* a move takes 4 of a line's 227 colour clocks at least */
struct rg_note { u32 e; u16 old; };
struct rg_out { int hs, he, planes, cut, fine, pal; u32 pt[8]; };        /* the line's window and planes; a move counts from half a lores pixel on;
                                                 * rtab's pal and t4 have other colours now; the plane pointers behind it */
struct rg_in {
	u8 *raw; int skip, w, x0, res;                  /* the line: w pixels from raw + skip on, the first at x0 in 35 ns from the counter's 0; */
	int hs, sm, clx, b0, out;                       /* the window's start; the sprites; collisions wanted, bit 0 with them; to be shown */
	int bs, e0, e1, nlc, hb;                        /* BRDSPRT with the window's pixels [e0, e1); lc_set's moves; HAM in bytes */
	const u32 *lp;                                  /* the palette at the line's end, */
	u32 pg;                                         /* and a number that is another when it has changed within the frame */
};
#define SPR_AT 8
struct spr_at { short p; u16 m; };              /* a pair's attach bit moved at lores pixel p: the four pairs' from there on, bits 0-3 */
extern struct spr_at spr_at[];           /* cart/sprite.c */
/* the lines without bitplanes that are drawn for their sprites: from line y on n of them; on: 0, the scanned frame has none, whatever
 * its sprites do; dat: 9 when its moves write BPL1DAT, which makes BPLxDAT part of the frame's signature, else 0 */
struct sp_lines { int y, n; unsigned char on, dat; };
/* a shown line kept for CLXDAT (cart/sprite.c Collisions on demand) */
struct cx {
	u16 len;                      /* the record's bytes: this, a long per plane looked at, the sprites (sprite.c struct cxs) */
	u8 ns, np;                    /* sprites, planes */
	u8 fl, en, mv, am;            /* CX_*; planes looked at and their values (CLXCON); px: XORed with this */
	s16 x0, w, g0, g1;            /* as spr_pixels */
	s16 a, b;                     /* the pixels [a, b) that show planes; bits 0 outside */
	s16 o1, o2, lim;              /* the bit of the odd, even planes' fetch at pixel 0; bits fetched, 0 outside */
	u8 res, pw;
	s16 y, n;                     /* its line; the lines from it on that are the same: no sprites, bit 0 looked for (vecs_render) */
	s32 v[2];                     /* n > 1: the odd, even planes' way from line to line */
	const u8 *px;
};
#define CX_MAX (int)(sizeof(struct cx) + 8 * 4 + SPR_NP * 16)     /* the longest record */

struct ch_cart {
	unsigned short size, ops;                       /* of this structure and of struct ch_ops */
	/* the frame and its tables */
	struct rtab **rtab;
	struct xmt **xm;                                /* 0: no frame CLUT; ht and clut are free while the frame has one palette */
	unsigned char *xum;                             /* the colour indexes the frame's lines can show, as bits */
	unsigned int *rows_shown, *rows_now;            /* the Mac rows with a display line, as bits: up to the last frame, in this one */
	unsigned int *rlim;                             /* the Mac rows the picture may write */
	unsigned int *rnd_nl;                           /* the frame's lines */
	unsigned int *last_sig;                         /* 0: the next frame is scanned and drawn whole */
	unsigned char *beam_var, *beam_pal;             /* a beam of the program's own; the fixed PAL beam */
	int *chip_ecs, *chip_aga;
	void (*fill_span)(unsigned int row, unsigned int xa, unsigned int xb, unsigned int v);
	int (*m16_fill)(unsigned int d, unsigned int v, unsigned int n, unsigned int h, unsigned int bpr);     /* move16.h */
	int (*aga_setcol)(unsigned int *pal, unsigned int n, unsigned short v, unsigned short bplcon3, unsigned short bplcon2);
	unsigned int (*ecs_shres24)(unsigned int rgb, int lo);
	/* colours on 8-bit video */
	const unsigned char **clut_inv;                 /* ch_ops hp_inv while the frame's palette is in the CLUT, else 0 */

	/* the border */

	/* the display window */
	int *idl_left;                                  /* so many idle frames from now one goes through its lines all the same; 0: none */

	/* the board's picture or the chips' (p96/front.h) */
	unsigned int *cop_st;                           /* the copper's list */

	/* colours within a line */
	unsigned int **rgbl;                            /* a line of long pixels, and free for the border when the frame is drawn */
	unsigned char **spc;                            /* the colour indexes of the line's sprite pixels (rtab's spx: their places) */

	/* CPU writes at their line */
	void (*beam_live)(void);
	unsigned int *trap_fr;                          /* the frame of the write trap at work: the writer's SR first */
	int *s_firstp, *s_lastp;                        /* the picture's first and last line in the frame scanned last, -1: none */
	unsigned char *vbr_virt0;                       /* a takeover: a read of the beam traps and is exact */
	unsigned short *cop_ln;                         /* the line of the copper's move that set COPER in INTREQ, CW_NOLN: none since */
	struct cop_j *cop_j;                            /* CJ_N of them */
	unsigned int *aga_pal, *pal_gen;
	unsigned char *spr_arm, *ci_off;                /* ci_off: the copper's DMA was off as the list was read */
	struct cslot **cl_s;                            /* the two lists kept, 0: none */

	/* moves behind a WAIT for the blitter */
	const struct blt *blt;                          /* the last blit */
	const volatile unsigned int *clk_c;             /* the VIA clock at the last tick, */
	const unsigned short *vpos_c;                   /* the beam's line then, */
	const unsigned int *t2_acc, *beam_lq;           /* the part of it gone, a line: VIA clocks x 65536; */
	const unsigned short *beam_hcc;                 /* a line's colour clocks */

	/* sprites */
	struct sp_lines *sp_r;
	const struct cop_ln *(*line_cop)(const unsigned short *r, unsigned short dm, unsigned int y);    /* the copper's cycles of line y */
	int (*cop_at)(const struct cop_ln *l, int s);   /* the colour clock of the copper's cycle s (EV_AT less 1) on a line like l */
	int (*spr_pixels)(int m, const u8 *L, int w, int g0, int g1, int x0, int res, int pw, u16 con2, u16 con4, int dpf, u8 bplam, u16 *px, u8 *pc, int max);
	void (*spr_attach)(int m);                      /* the pairs' attach bits from here on */
	struct spr_at *spr_at; int *spr_atn; u16 *spr_atm;      /* the line's changes of them; before the first */

	/* registers within a line */
	const u32 *chip_mask;
	int (*ddf_n)(int *d, u16 ds, u16 de, u16 c0, int res, int bw);
	void (*c2p_line)(u32 *out, const u32 *base, int planes, int n8, u32 x32);
	const u8 *(*dpf_map)(u16 c2, u16 c3, u16 c4);
	void (*ham_tab)(const u32 *p24, int ham8, int all);

	/* collisions (cart/sprite.c) */
	unsigned short *spr_clx, **spr_clxp;            /* what is found without its line; where cx_work puts what it finds */
	unsigned char **spr_cq;                         /* the lines kept: struct cx (their bytes: bm_calls.h spr_cqn), */
	int *spr_cqm;                                   /* the room for them, */
	unsigned char *spr_cqp, *clx_rd;                /* planes among them; the program has read CLXDAT */
	void (*cx_work)(const struct cx *q);
	struct cx *(*spr_later)(int m, int w, int g0, int g1, int x0, int res, int pw, u32 clx, int fl, const u8 *px, u8 am, const u32 *pt, int planes, int a, int b, int o1, int o2, int lim, int y);
	unsigned int *ci_frame;                         /* the beam's frame, as beam_live leaves it */
	unsigned char *rnd_on; int *rnd_y;              /* a render is under way, left at this line */

	/* the floppy disk's tracks (cart/floppy/) */
	struct fdhw *fd_hw;
	struct fdrive *fd;
	unsigned short *adkcon;
	volatile unsigned char *dev_lock;
	void (*dev_enter)(void), (*dev_leave)(void);
	void (*mfm_encode_track)(unsigned short *out, const unsigned char *data, int track);
	void (*fd_handoff_write)(int u);
};

struct ch_ops {
	void (*cw_write)(unsigned int off, unsigned short v);           /* the first entry (cart/cart.S cpu_write): custom_write for a write of the CPU, $08E-$095 or from $0E0 on */

	/* colours on 8-bit video: the palette of a frame whose own the CLUT cannot hold; bd_runs makes it */
	const unsigned char *hp_inv;                    /* a colour of 5 bits a gun (x1555) to its entry */
	const unsigned int *hp_clut;
	void (*hp_ham)(unsigned char *p, int skip, int w, int nsp, const unsigned int *lp, int ham8);        /* a HAM line's w pixels behind skip, with its sprites, to entries */
	void (*hp_see)(const unsigned char *p, int n, const unsigned int *lp, int ehb);      /* another line's n indexes of the palette lp, not drawn yet */
	void (*mx_dec)(unsigned char *p, int n, const unsigned int *lp);        /* super-hires 2:1: 2 n pixels mixed in pairs, entries (lp: indexes for lp) */

	/* the border: COLOR00 and BRDRBLNK line by line */
	unsigned int (*row)[2];                         /* each Mac row's border: the pixel left and right of the picture, BD_NONE: not known */
	int (*bd_runs)(const struct cev *ev, unsigned int nev, const unsigned short *r, int direct, unsigned int dm);  /* the scanned frame's colours; 1: rows to fill */
	void (*bd_rows)(unsigned int y0, unsigned int y1, unsigned int v);      /* rows [y0, y1) were filled with v whole (BD_NONE: with anything) */
	void (*bd_fill)(const int *map, int full);      /* the frame is drawn: its border, where it differs; its place (dw_line) */

	/* the display window */
	const int *(*dw_line)(int at, int wd, int xs, int s, int over);         /* a line's place on the Mac screen: {ox, cx, wd} (chips.c) */
	void (*dw_scan)(const struct cev *ev, unsigned int a, unsigned int b, const unsigned short *r, unsigned int dm);
	                                                /* the scanned frame's windows; ev[a, b): from the first move of DIWSTRT, DIWSTOP or DIWHIGH to the last */
	const struct dw_run *dw_run;                    /* they: from line to line, behind the last one a line that no frame has */

	/* the board's picture or the chips' */
	int (*rf_look)(unsigned int dm);                /* before each render, dm DMACON: may change RTGINFO[6]; 1: the picture shown was switched since the last one */

	/* colours within a line */
	struct lcol *lcol;                              /* the moves of colours on a line, LCOL_N (vecs_render) */
	int (*lc_set)(int n, unsigned int y, unsigned int e, unsigned int dm, int w, int hs, int res, int kind);
	                                                /* how many moves show within the line's w pixels, the first at Denise's hs, in pixels of res; */
	int (*lc_draw)(unsigned char *raw, int skip, int nsp);          /* then: colours for its indexes; 0: in place, a byte each, 1: longs in rgbl */
	unsigned int (*lc_top)(const struct cev *ev, unsigned int k, const unsigned short *r, unsigned int hs, unsigned short *c);
	                                                /* the frame's first line with colours changes some within it (its moves end before ev[k]): refpal
	                                                 * and c, BPLCON2 and 3, as the line begins; its first move + 1, else 0 */

	/* registers within a line */
	struct rg_note *rg_note;                        /* the line's moves, RG_N (vecs_render) */
	const struct rg_out *rg_out;
	int (*rg_line)(int n, unsigned int y, unsigned int e, unsigned short *r, unsigned int dm, const unsigned int *pt, int hs, int he, const struct dw_run *dq, int force);
	                                                /* 1: line y is drawn by rg_draw: r is set for its layout, until rg_end, and rg_out for it */
	int (*rg_draw)(const struct rg_in *g);          /* its pixels: 1 longs in rgbl, 0 bytes in place, for the screen */
	int (*rg_at)(unsigned int e, unsigned int at);  /* the colour clock of the move e of this line at its place at */
	void (*rg_end)(unsigned short *r);

	/* CPU writes at their line */
	void (*cw_irq)(int b);                          /* the handler of INTREQ bit b is entered now */
	const struct evl *(*cw_merge)(const struct cev *ev, unsigned int nev, unsigned short *r);      /* the copper's moves with the CPU's among them, r and
	                                                 * the palette as at the frame's top; 0: the copper's alone, nothing changed */
	int (*cw_line)(struct cop_s *s);                /* a strobe of the copper is at work: its line and place into s, which has the list, the line of the one
	                                                 * expected next (0: none) and the place of the move that raised COPER last; 0: the frame's top; -1: hidden by a redraw.
	                                                 * No s: the strobe is through (a write that follows at once has its line) */
	void (*cw_back)(void);                          /* after it, before the lines are drawn: the cells and the palette as they are now */

	/* moves behind a WAIT for the blitter */
	const struct evl *(*bf_hold)(const struct cev *ev, unsigned int nev);        /* the copper's moves as the last blit holds them, before cw_merge; 0: it holds none */

	/* sprites: the lines without bitplanes that are drawn all the same (sp_r) */
	int (*sp_line)(int y, int sm, unsigned int e, const unsigned short *r, unsigned short dm, int vw);
	                                                /* 0: line y is none; 1: its sprites show all along, 2: it has a playfield, 4: the sprites are new */
	int (*sp_fill)(unsigned char *L, int a, int b, int w, int x0, int res, unsigned int am, int out);        /* then: its pixels */

	/* collisions: those of each line, given out as the beam passes it */
	unsigned short *(*cx_new)(void);                /* a frame is about to be drawn: a word for each of its lines, or 0 */
	void (*cx_pin)(void);                           /* the kept lines with planes worked out; none kept: all is forgotten */
	void (*cx_read)(void);                          /* CLXDAT is read: its cell, with the beam's cells up to now */

	/* the floppy disk's tracks: a drive with an extended image (fdrive.ext) */
	unsigned int (*rt_check)(const unsigned char *b, unsigned int len);     /* 0: no such image; else for fd_insert's wprot */
	void (*rt_dma)(struct fdrive *f);
	void (*rt_spin)(struct fdrive *f, unsigned int via_clocks, int nest);
	unsigned short (*rt_byte)(struct fdrive *f);
	int  (*rt_commit)(struct fdrive *f);
	int  (*rt_raw)(struct fdrive *f, unsigned short *b, unsigned int words, int flags, int write);
	int  (*rt_rw)(struct fdrive *f, unsigned int off, unsigned char *data, unsigned int len, int write);
};
extern const struct ch_ops *co;          /* cart/vecs.c */
#endif
