/* The chips' module (docs/cartridge.md "The chips' module"): parts of the emulation of the custom chips for which the
 * cartridge has no room and which no trap or tick needs. A module of the boot disk (cart/bootmenu/bm_calls.h BMOD_CHIPS),
 * loaded into fast RAM at every cold start and kept (bm_stub.c dv_stub_init). The cartridge calls it through struct
 * ch_ops; what it takes from the cartridge comes through struct ch_cart (chips.h) and the call table, under the
 * cartridge's names (the defines below). Without it, a boot disk that has none or a machine without fast RAM, the
 * cartridge does what stands beside each call.
 * Its parts stand under the headings that chips.h has. */
#include "../cart/vecs.h"
#include "../cart/bootmenu/bm_cart.h"
#include "../move16.h"
#include "chips.h"

const struct bm_calls *bmc;
static const struct ch_cart *cc;
#define RTGINFO       ((volatile u32 *)0x00F7F100)         /* the frame buffer (cart/vecs.c vecs_init) */
#define fb            (RTGINFO[1])
#define fbrow         (RTGINFO[2])
#define fbw           (RTGINFO[3])
#define fbh           (RTGINFO[4])
#define fbdepth       (RTGINFO[5])
#define pix24(c)      bmc->pix24(c)
#define cw            ((volatile u16 *)0x00DFE000)         /* CR(): the registers as the CPU wrote them (cart/chip.c) */
#define VF_NONE       (-0x8000)                            /* cart/vecs.c: a frame without a display line */

/* ---- the border ----
 * COLOR00 "shows in any area on the display where there is no other object present and is also displayed outside the
 * defined display window, in the border area" (HRM 3, Forming a Basic Playfield, The Background Color), and BRDRBLNK
 * (BPLCON3 bit 5, with BPLCON0's ENBPLCN3) makes that area black (HRM C). Both hold from the place where the copper writes
 * them, and a line without bitplanes is border from end to end (vAmigaTS Denise/Registers/BPLCON3 brdrblnk1 and 2, with an
 * A1200's photographs). bd_runs makes the border's colours of a scanned frame a list of runs: a first line, and the pixel
 * left and right of the picture, which are the colour at EV_AT 28 (what cart/vecs.c takes as a line's start, LCOL_N) and
 * the one at the line's end. bd_row knows what each row of the Mac screen shows there, and bd_fill writes only the rows
 * where a run says otherwise: nothing when neither the colours nor the picture's rows changed.
 * On 8 bits with a palette of our own a colour the picture does not have takes an entry of the CLUT that no line shows,
 * the last ones first, in the order of the lines: colours that change from frame to frame keep their entries, so that the
 * CLUT alone is written. Without a free entry the nearest one is shown. */
#define BD_RUNS 640
#define BD_NEAR 32                              /* searches for the nearest entry a frame (some 0.2 ms each); then the run before it */
static struct bd_run { u32 line, px[2]; } bd_run[BD_RUNS];
static u32 bd_n;                                /* 0: no frame scanned yet */
static u32 bd_row[MAXROWS][2];
static u32 bd_lo, bd_hi = MAXROWS;              /* the rows to be looked at: all others have what the runs say */
static u8 bd_side;                              /* a run with two pixels */
static int bd_map[5];
static s32 bd_free;                             /* the next entry to look at for a free one */
static u32 bd_near;

static u16 *xm_at(struct xmt *x, u32 v)         /* cart/vecs.c xm_at */
{
	u32 h = (v * 2654435761u) >> 23;
	while (x->ht[h] && x->clut[x->ht[h] - 1] != v) h = (h + 1) & 511;
	return &x->ht[h];
}
static u32 bd_dist(u32 a, u32 b)
{
	s32 r = (s32)(a >> 16) - (s32)(b >> 16), g = (s32)((a >> 8) & 255) - (s32)((b >> 8) & 255), l = (s32)(a & 255) - (s32)(b & 255);
	return (u32)((r < 0 ? -r : r) * 3 + (g < 0 ? -g : g) * 6 + (l < 0 ? -l : l));
}
/* the pixel of the border colour v; direct: as vecs_render's; last: the pixel of the colour before */
static u32 bd_px(u32 v, int direct, u32 last)
{
	struct xmt *x = *cc->xm;
	u32 *c = (*cc->rtab)->refpal, n, b, d, m;
	const u8 *used = cc->xum;
	u16 *h;
	if (!direct) return pix24(v);
	if (direct == 1) {
		if (c[0] == v) return 0;
		if (x && bd_free > 255) {                       /* the first one: the colours of the lines shown */
			typedef u32 __attribute__((may_alias)) u32a;
			for (n = 0; n < 256; n++) ((u32a *)x->ht)[n] = 0;
			for (n = 0; n < 256; n++) {
				if (!used[n >> 3]) { n |= 7; continue; }
				if (used[n >> 3] >> (n & 7) & 1) { x->clut[n] = c[n]; *xm_at(x, c[n]) = (u16)(n + 1); }
			}
		}
	}
	if (bd_free > 255) bd_free = 255;
	if (x) {
		h = xm_at(x, v);
		if (*h) return *h - 1u;
		for (; bd_free > 0; bd_free--) {
			n = (u32)bd_free;
			if (used[n >> 3] >> (n & 7) & 1) continue;
			if (*cc->chip_ecs && !*cc->chip_aga && n >= 64 && n < 128) continue;    /* ECS super-hires' (cart/vecs.c ecs_shres_pal) */
			if (*xm_at(x, x->clut[n]) == n + 1) continue;           /* the frame CLUT gave it a colour (xm_new) */
			bd_free--;
			x->clut[n] = v; *h = (u16)(n + 1);
			if (direct == 1) c[n] = v;
			return n;
		}
	}
	if (direct == 2) c = x->clut;
	if (bd_near >= BD_NEAR) return last;
	bd_near++;
	for (n = b = 0, m = ~0u; n < 256 && m; n++) if ((d = bd_dist(c[n], v)) < m) { m = d; b = n; }
	return b;
}
static void bd_look(u32 y0, u32 y1)             /* rows y0 to y1 - 1 are to be looked at as well */
{
	if (y0 < bd_lo) bd_lo = y0;
	if (y1 > bd_hi) bd_hi = y1;
}
/* the runs being made: how many, the last one's colours and pixels, whether one differs from the frame's before */
static struct { u32 n, rgb[2], px[2]; int direct; u8 chg, side; } bw;
static u32 bd_long(u32 v)                       /* the pixel of colour v as a long of whole pixels, as bd_rows gets it */
{
	if (v == bw.rgb[1]) return bw.px[1];
	if (v == bw.rgb[0]) return bw.px[0];
	v = bd_px(v, bw.direct, bw.px[1]);
	return fbdepth == 8 ? (v & 0xFF) * 0x01010101u : fbdepth == 16 ? (v & 0xFFFF) * 0x10001u : v;
}
static void bd_line(u32 y, u32 l, u32 r)        /* from line y on the colours l and r */
{
	struct bd_run *q = &bd_run[bw.n];
	u32 pl, pr;
	if ((l == bw.rgb[0] && r == bw.rgb[1]) || bw.n >= BD_RUNS) return;
	pl = bd_long(l); pr = r == l ? pl : bd_long(r);
	bw.rgb[0] = l; bw.rgb[1] = r;
	if (bw.n && pl == bw.px[0] && pr == bw.px[1]) return;
	bw.px[0] = pl; bw.px[1] = pr;
	bw.side |= pl != pr;
	if (++bw.n > bd_n || q->line != y || q->px[0] != pl || q->px[1] != pr) { q->line = y; q->px[0] = pl; q->px[1] = pr; bw.chg = 1; }
}
#define SP_BORD(c0, c3) (((c3) & 0x22) == 2 && ((c0) & 1) && *cc->chip_aga)
static int bd_runs(const struct cev *ev, u32 nev, const u16 *r, int direct)
{
	const struct cev *e = ev, *const end = ev + nev;
	u32 c = (*cc->rtab)->pal0[0], y = 0, line, reg = 0, l, q;
	u16 c0 = r[0x100 >> 1], c2 = r[0x104 >> 1], c3 = r[0x106 >> 1];
#define BD_NOW (!*cc->chip_ecs ? c : (c0 & 1) && (c3 & 0x20) ? 0 : (c0 & 0x40) && !*cc->chip_aga ? cc->ecs_shres24(c, 1) : c)
	bd_free = 256; bd_near = 0;
	bw.n = bw.chg = bw.side = 0; bw.rgb[0] = bw.rgb[1] = ~0u; bw.px[0] = bw.px[1] = 0; bw.direct = direct;
	l = q = BD_NOW;                                 /* the line's colours */
	cc->sp_r->on = SP_BORD(c0, c3) != 0; cc->sp_r->dat = 0;
	for (;; e++) {
		for (; e < end; e++) { reg = EV_REG(*e); if (reg == 0x180 || ((reg & 0x1F8) == 0x100 && reg != 0x102) || reg == 0x110) break; }
		line = e < end ? e->line : ~0u;
		if (line > y) {                         /* line y is whole; those up to the next with a move keep its last colour */
			bd_line(y, l, q);
			if (line > y + 1) bd_line(y + 1, q, q);
			if (e >= end) break;
			y = line; l = q;
		}
		if (reg == 0x180) { if (!*cc->chip_aga || !(c3 >> 13)) cc->aga_setcol(&c, 0, e->val, c3, c2); }
		else if (reg == 0x100) c0 = e->val;
		else if (reg == 0x104) c2 = e->val;
		else if (reg == 0x106) c3 = e->val;
		else if (EV_AT(*e)) cc->sp_r->on = cc->sp_r->dat = 9;
		if (SP_BORD(c0, c3)) cc->sp_r->on |= 1;
		q = BD_NOW;
		if (EV_AT(*e) <= 28) l = q;
	}
	if (bw.n != bd_n) { bd_n = bw.n; bw.chg = 1; }
	bd_side = bw.side;
	if (bw.chg) bd_look(0, MAXROWS);
	return bd_lo < bd_hi;
}

static void bd_rows(u32 y0, u32 y1, u32 v)
{
	if (y1 > MAXROWS) y1 = MAXROWS;
	if (y0 >= y1) return;
	bd_look(y0, y1);
	for (; y0 < y1; y0++) bd_row[y0][0] = bd_row[y0][1] = v;
}

/* the rows' fill, rows alike joined into one block */
struct bd_blk { u32 a, b, xa, xb, v; };
static void bd_out(struct bd_blk *q)
{
	u32 n = fbdepth >= 24 ? 4 : fbdepth >> 3, y;
	if (q->a < q->b && !(n && m16_fb(fb) && cc->m16_fill(fb + q->a * fbrow + q->xa * n, q->v, (q->xb - q->xa) * n, q->b - q->a, fbrow)))
		for (y = q->a; y < q->b; y++) cc->fill_span(fb + y * fbrow, q->xa, q->xb, q->v);
	q->b = q->a;
}
static void bd_add(struct bd_blk *q, u32 y, u32 xa, u32 xb, u32 v)
{
	if (q->a >= q->b || q->b != y || q->xa != xa || q->xb != xb || q->v != v) {
		bd_out(q);
		q->a = y; q->xa = xa; q->xb = xb; q->v = v;
	}
	q->b = y + 1;
}
/* m: the frame's lines on the Mac rows (vecs_render's lmap: first line, lines, lines drawn, first row or -1, fields, field) */
static __attribute__((noinline)) void bd_draw(const int *m, int full)
{
	struct rtab *const T = *cc->rtab;
	int vf = m[0], hf = m[1], lace = m[4] == 2, s, a, b, lim;
	const u32 h = fbh, w = fbw;
	const struct bd_run *q = bd_run, *const qe = bd_run + bd_n;
	struct bd_blk l = { 0, 0, 0, 0, 0 }, t = { 0, 0, 0, 0, 0 };
	u32 i, k, g, p0, p1;
	if (!bd_n) { *cc->last_sig = 0; return; }       /* loaded since the last scan */
	/* the lines lie on other rows: all the same to a border of one run */
	for (i = 0; i < 5; i++) if (bd_map[i] != m[i]) { bd_map[i] = m[i]; if (bd_n > 1) bd_look(0, MAXROWS); }
	/* rows that the picture has left: border from end to end (vecs_render finds none left to fill) */
	if (full) for (i = 0; i < MAXROWS / 32; i++)
		if ((g = cc->rows_shown[i] & ~cc->rows_now[i])) {
			cc->rows_shown[i] &= ~g;
			for (k = i * 32; g; k++, g >>= 1) if (g & 1) { T->row_x0[k] = T->row_x1[k] = 0; bd_rows(k, k + 1, BD_NONE); }
		}
	if (bd_lo >= bd_hi && !bd_side) return;
	if (vf == VF_NONE) {                            /* no picture: the whole of a beam of its own, else the screen's lines */
		vf = *cc->beam_var ? 0 : 0x2C; hf = *cc->beam_var ? (int)*cc->rnd_nl : *cc->beam_pal ? 256 : 200; lace = 0;
	}
	lim = (int)(*cc->rlim < MAXROWS ? *cc->rlim : MAXROWS);
	/* run by run, its rows: those of its lines (with two fields: of the field rows), the first run's from the top row on;
	 * cart/vecs.c line_rows */
#define BD_R(s) (m[0] != VF_NONE && m[3] >= 0 ? m[3] + (s) : lace ? (s) * (int)h / (2 * m[2]) : (s) * (int)h / hf)
	for (a = 0; q < qe && a < lim; q++, a = b) {
		b = lim;
		if (q + 1 < qe) {
			s = ((int)q[1].line - vf) * (lace ? 2 : 1);
			s = BD_R(s);
			if (s < b) b = s < a ? a : s;
		}
		p0 = q->px[0]; p1 = q->px[1];
		i = (u32)a; k = (u32)b;
		if (p0 == p1) {                         /* else all: a row that has a picture now needs its right side */
			if (i < bd_lo) i = bd_lo;
			if (k > bd_hi) k = bd_hi;
		}
		for (; i < k; i++) {
			u32 *c = bd_row[i], x0, x1;
			if (c[0] == p0 && c[1] == p0 && p0 == p1) continue;
			x0 = T->row_x0[i]; x1 = T->row_x1[i];
			if (x0 >= x1) {
				if (c[0] != p0 || c[1] != p0) bd_add(&l, i, 0, w, p0);
				c[0] = c[1] = p0;
				continue;
			}
			if (c[0] != p0) { c[0] = p0; if (x0) bd_add(&l, i, 0, x0, p0); }
			if (c[1] != p1) { c[1] = p1; if (x1 < w) bd_add(&t, i, x1, w, p1); }
		}
	}
	bd_out(&l); bd_out(&t);
	bd_lo = MAXROWS; bd_hi = 0;
}
static void dw_end(void);                       /* the display window */
/* the frame drawn: nothing to look at when neither the display's setup nor a run changed */
static void sp_end(void);
static void bd_fill(const int *m, int full) { sp_end(); if (full || bd_lo < bd_hi) bd_draw(m, full); dw_end(); }

/* ---- the display window ----
 * DIWSTRT's horizontal start is a place on the screen: "A starting position of ($81,$2C) centers a normal size display"
 * (HRM 3, Bitplanes and Windows of All Sizes), 320 lores pixels from $81 on, so that the Mac screen's middle column is place
 * $81 + 160 and each line starts as far from it as its window does. A monitor shows more than a Mac screen of 640 pixels,
 * 368 lores pixels at most (HRM 3, Table 3-14; taken as lying about the same middle): what reaches past the Mac screen's
 * side moves the whole picture as far as it needs, as the monitor's knob would; a picture wider than the Mac screen is
 * cropped evenly, to whole lores pixels. That shift is one for all lines, from the outermost places of the last 8 to 16
 * frames drawn, so that lists shown in turn, or a window that moves, have one; while the older of them move the picture
 * otherwise than the last alone would, that many frames without a change end them (idl_left: they come not here). A beam of the
 * program's own (VARBEAMEN) has no such place: each line in the middle. */
#define DW_MID ((0x81 + 160) * 4)               /* in 35 ns */
#define DW_HALF (184 * 4)
#define DW_KEEP 8
static struct dw_ext { s32 lo, hi; } dw_now = { 9999, -9999 }, dw_new = { 9999, -9999 }, dw_old = { 9999, -9999 };
static s32 dw_shift, dw_n, dw_wait;         /* dw_wait: idl_left is counting */

/* a line's place: at the window's first shown pixel in 35 ns, wd pixels, each xs Mac pixels and 1 << s 35 ns wide.
 * {the first Mac column, the pixels cropped at the left, the pixels shown (0 or less: none)} */
static const int *dw_line(int at, int wd, int xs, int s)
{
	static int out[3];
	int w = (int)fbw, ox, cx = 0, a, b, k;
	if (*cc->beam_var) ox = (w - wd * xs) / 2;
	else {
		a = ((at - DW_MID) >> s) * xs; b = a + wd * xs; k = (DW_HALF >> s) * xs;
		ox = w / 2 + a + dw_shift;
		if (a < -k) a = -k;
		if (b > k) b = k;
		if (a < b) { if (a < dw_now.lo) dw_now.lo = a; if (b > dw_now.hi) dw_now.hi = b; }
	}
	if (ox < 0) { cx = (xs - 1 - ox) / xs; wd -= cx; ox += cx * xs; }
	if (ox + wd * xs > w) wd = (w - ox) / xs;
	out[0] = ox; out[1] = cx; out[2] = wd;
	return out;
}
static void dw_join(struct dw_ext *d, const struct dw_ext *s) { if (s->lo < d->lo) d->lo = s->lo; if (s->hi > d->hi) d->hi = s->hi; }
static s32 dw_move(const struct dw_ext *e)
{
	s32 h = (s32)fbw / 2;
	return e->hi - e->lo > 2 * h ? -(e->lo + e->hi) / 4 * 2 : e->lo < -h ? -h - e->lo : e->hi > h ? h - e->hi : 0;
}
/* the frame is drawn: the shift for the next one, which is drawn whole when it changed */
static void dw_end(void)
{
	static const struct dw_ext none = { 9999, -9999 };
	struct dw_ext e;
	s32 s;
	if (dw_now.lo >= dw_now.hi) return;
	if (dw_wait && !*cc->idl_left) dw_old = dw_new = none;
	dw_join(&dw_new, &dw_now);
	e = dw_new; dw_join(&e, &dw_old);
	s = dw_move(&e);
	dw_wait = s != dw_move(&dw_now);
	*cc->idl_left = dw_wait ? 2 * DW_KEEP : 0;
	dw_now = none;
	if (s != dw_shift) { dw_shift = s; *cc->last_sig = 0; }
	if (++dw_n >= DW_KEEP) { dw_n = 0; dw_old = dw_new; dw_new = none; }
}

/* ---- colours within a line ---- */

/* ---- CPU writes at their line ---- */

/* ---- sprites ----
 * Lines without bitplanes that show more than the border, for cart/vecs.c vecs_render, which draws them as its others.
 * 1: BPLCON3 BRDSPRT "allows sprites to be visible in border areas" (Commodore's AA specification of 06/07/91 p. 4), with
 * BPLCON0's ECSENA and without BRDRBLNK (WinUAE drawing.cpp bordersprite): above and below the window too, and inside it where no
 * plane is fetched.
 * 2: a playfield written by the copper. A write to BPL1DAT loads the shifters, bitplane DMA or not (HRM 3, "the parallel-
 * to-serial conversion"; Minimig denise_bitplanes.v), and opens the display to the sprites until the line's end. The words of all
 * BPLxDAT go in at once, at the next place of the line that the scroll value of BPLCON1 names, a fetch width (FMODE)
 * apart, are shown once, and leave colour 0 behind them. With a wide FMODE the word stands in each 16 bits of the width.
 * The place was measured on vAmigaTS' Denise/Registers/BPL0DAT bpl0dat2 and its A1200 photograph: a colour moved in the same copper
 * cycle shows from lores pixel H on; the word's first pixel is the first such place from 2 1/2 lores pixels behind H on. The
 * sprites are open 1 1/2 pixels before that (WinUAE drawing.cpp; inferred).
 * Not modelled: the playfield by hand in ECS super-hires, with HAM or half-brite, on a programmed beam, or beside a
 * fetch; sprites in the border of a programmed beam.
 * sp_r: a palette that changes down the frame has the colours of these lines too (vecs_render's frame scan, s_c0); it grows
 * by 32 lines at a time, each time with one frame drawn whole, and is given up when no such line came for SP_IDLE frames. */
#define SP_IDLE 250
static u8 sp_had[512];                          /* the line stands on the screen with sprites */
static u32 sp_n;                                /* frames since the last of these lines */
static struct { const struct cev *e; const u16 *r; int y; u16 dm; } sp_l;        /* the line for sp_fill; e 0: no playfield */
/* line y, vw: in the window's lines; sm: its sprites; e: the first move after it, r, dm: the registers
 * and DMACON then */
static int sp_line(int y, int sm, u32 en, const u16 *r, u16 dm, int vw)
{
	u16 c0 = r[0x100 >> 1];
	const struct cev *e = *cc->ev + en;
	struct sp_lines *g = cc->sp_r;
	int n = 0, a = y < 32 ? 0x15 : y & ~31, b = (y | 31) + 1;     /* $15: behind the vertical blank */
	if (!(sm | sp_had[y & 511] | g->dat) || *cc->beam_var) return 0;
	sp_l.e = 0; sp_l.r = r; sp_l.y = y; sp_l.dm = dm;
	if ((sm || sp_had[y & 511]) && SP_BORD(c0, r[0x106 >> 1])) n = 1;
	if (vw && g->dat && !((c0 & 0x40) && *cc->chip_ecs && !*cc->chip_aga))
		for (; e > *cc->ev && e[-1].line == (u16)y; e--) {
			if (!sp_l.e) sp_l.e = e;
			if (EV_REG(e[-1]) == 0x110 && EV_AT(e[-1])) { n |= 2; break; }
		}
	if (!n) return 0;
	if (!(n & 2)) sp_l.e = 0;
	if (sm && !sp_had[y & 511]) n |= 4;
	sp_had[y & 511] = sm != 0;
	sp_n = 0;
	if (g->n) {
		if (g->y < a) a = g->y;
		if (g->y + g->n > b) b = g->y + g->n;
	}
	if (a != g->y || b - a != g->n) { g->y = a; g->n = b - a; *cc->last_sig = 0; }
	return n;
}
static void sp_end(void) { if (cc->sp_r->n && ++sp_n > SP_IDLE) { cc->sp_r->n = 0; *cc->last_sig = 0; } }
/* the line's w pixels L, the window's [a, b), without out up to w; x0: L[0]'s place in 35 ns units as the sprites count (one lores pixel less), res: 0 lores to 2
 * super-hires; am: BPLAM, out: the pixels outside have it too (vecs_render takes it back there). Returns the pixel from which the
 * sprites are open */
static int sp_fill(u8 *L, int a, int b, int w, int x0, int res, u32 am, int out)
{
	static const u8 bws[4] = { 0, 1, 1, 2 };
	const struct cev *const ev = *cc->ev, *const e = sp_l.e, *f, *q;
	const u16 *const r = sp_l.r;
	const struct cop_ln *l;
	const int aga = *cc->chip_aga, bw = aga ? bws[r[0x1FC >> 1] & 3] : 0, per = (64 << bw) >> res;
	u16 d[8], v[8], c0 = r[0x100 >> 1], c1 = r[0x102 >> 1];
	int i, j, k, n, t, at[2] = { -1, -1 }, dl[2], open;
	u32 m, reg;
	if (!out) b = w;
	open = b;
	n = out && !e ? (int)am : 0;
	for (k = 0; k < w && ((u32)(L + k) & 3); k++) L[k] = (u8)n;
	for (; k + 4 <= w; k += 4) *(u32 *)(void *)(L + k) = (u32)n * 0x01010101u;
	for (; k < w; k++) L[k] = (u8)n;
	if (!e) return b;
	l = cc->line_cop(r, sp_l.dm, (u32)sp_l.y);
	dl[0] = (c1 & 15) << 2; dl[1] = ((c1 >> 4) & 15) << 2;
	if (aga) { dl[0] |= ((c1 >> 8) & 3) | ((c1 >> 10) & 3) << 6; dl[1] |= ((c1 >> 12) & 3) | ((c1 >> 14) & 3) << 6; }
#define SP_BIT(reg) ((reg) == 0x100 ? 0x100u : (reg) >= 0x110 && (reg) < 0x120 ? 1u << (((reg) - 0x110) >> 1) : 0u)
	/* f: the line's first move; the registers as it found them, from the moves before */
	for (m = 0, f = e; f > ev && f[-1].line == e[-1].line; ) { f--; m |= SP_BIT(EV_REG(*f)); }
	for (i = 0; i < 8; i++) d[i] = v[i] = m >> i & 1 ? CR(0x110 + 2 * i) : r[(0x110 >> 1) + i];
	if (m & 0x100) c0 = CR(0x100);
	for (q = f; m && q > ev; ) {
		reg = EV_REG(*--q);
		if (!(k = (int)(SP_BIT(reg) & m))) continue;
		m &= ~(u32)k;
		if (reg == 0x100) c0 = q->val; else d[(reg - 0x110) >> 1] = q->val;
	}
	for (q = f;; q++) {
		reg = q < e ? EV_REG(*q) : 0x110;
		if (!SP_BIT(reg)) continue;
		t = q >= e ? 1 << 20 : EV_AT(*q) ? 8 * cc->cop_at(l, (int)EV_AT(*q) - 1) + 10 : 0;
		/* the words whose place comes before this move's */
		n = (c0 >> 12) & 7;
		if (aga && (c0 & 0x10)) n = n ? 0 : 8;
		for (j = 0; j < 2; j++) {
			if (at[j] < 0 || at[j] >= t) continue;
			k = (at[j] - x0 - 4) >> (2 - res);
			for (i = 16 << bw; i--; k++) {
				if (k < a || k >= b) continue;
				for (m = (u32)j; (int)m < n; m += 2) if (v[m] >> (i & 15) & 1) L[k] |= (u8)(1 << m);
			}
			at[j] = -1;
		}
		if (q >= e) break;
		if (reg == 0x100) { c0 = q->val; continue; }
		d[(reg - 0x110) >> 1] = q->val;
		if (reg != 0x110 || !t) continue;
		for (i = 0; i < 8; i++) v[i] = d[i];
		for (j = 0; j < 2; j++) at[j] = t + ((4 + dl[j] - t) & (per - 1));
		if (open == b) { open = (t - 6 - x0 - 4) >> (2 - res); if (open < a) open = a; if (open > b) open = b; }
	}
	if (am) for (k = out ? 0 : open; k < (out ? w : b); k++) L[k] ^= (u8)am;
	return open;
}

/* ---- collisions ----
 * CLXDAT: "This address reads (and clears) the collision detection register" (HRM A; hard_7: its "contents are automatically
 * cleared to 0 after it is read"), and the chip sets its bits as it shows the pixels. So a read gives what the lines between
 * the read before and the beam have: a line counts once the beam has left it. cx_hit holds the drawn frame's lines, beside
 * the ones that cart/sprite.c keeps (struct cx) to work them out when they are asked for: a sprite with a sprite is found
 * from the record alone, at the read. Planes may be drawn over before that: the lines of sprites that look at planes are
 * worked out behind the render (cx_pin), and for bit 0 those down to the first that has it. The lines below that one are
 * looked at by the read that needs them, with the planes as they stand then: a read with that line behind it needs none.
 * A frame that is not drawn has the hits of the last drawn one. What a frame has behind its last read is taken over
 * when the next one is drawn (cx_new): of CX_KEEP frames after a read, so that a program which read CLXDAT once, at its start,
 * does not pay for it ever after; a later read has the hits of those and of the last drawn frame.
 * A program's first read has no read before it: it gives the whole frame as it was drawn, and the next frame goes through
 * the renderer even if nothing changed, for its lines' words. */
#define CX_KEEP 50
#define cw ((volatile u16 *)0x00DFE000)                    /* the custom page's writable alias (cart/chip.c) */
static u16 cx_hit[MAXROWS];                                /* per line: the bits found */
static u16 cx_acc;                                         /* those the next read gives already, */
static u32 cx_f, cx_n;                                     /* of the lines before line cx_n of frame cx_f */
static u32 cx_rd;                                          /* the last read's frame */
static const u8 *cx_at;                                    /* the first kept line that ends behind line cx_al, or 0: they lie in */
static int cx_al;                                          /* the order of their lines, and a read goes on from there */
static u16 *cx_clear(void)
{
	typedef u32 __attribute__((may_alias)) u32a;
	u32 i;
	for (i = 0; i < MAXROWS / 2; i++) ((u32a *)(void *)cx_hit)[i] = 0;
	return cx_hit;
}
/* the record of same lines k lines on */
static void cx_down(struct cx *c, int k)
{
	u32 *p = (u32 *)(void *)(c + 1);
	int i;
	c->y = (s16)(c->y + k); c->n = (s16)(c->n - k);
	for (i = 0; i < 8; i++) if ((c->en >> i) & 1) { *p = (*p + (u32)(k * c->v[i & 1])) & *bmc->chip_mask; p++; }
}
/* the lines [a, b) of the drawn frame added to cx_acc */
static __attribute__((noinline)) void cx_add(int a, int b)
{
	const u8 *q = *cc->spr_cq, *const e = q + *bmc->spr_cqn;
	int y;
	if (b > MAXROWS) b = MAXROWS;
	if (cx_at && a >= cx_al) q = cx_at;
	for (; q < e; q += ((const struct cx *)(const void *)q)->len)
		if (((const struct cx *)(const void *)q)->y + ((const struct cx *)(const void *)q)->n > a) break;
	cx_at = q; cx_al = a;
	for (y = a; y < b; y++) cx_acc |= cx_hit[y];
	*cc->spr_clxp = &cx_acc;
	for (; q < e; q += ((const struct cx *)(const void *)q)->len) {
		const struct cx *const c = (const struct cx *)(const void *)q;
		if (c->y >= b) break;
		if (c->ns) cc->cx_work(c);
		else if ((c->fl & CX_B0) && !(cx_acc & 1)) {
			u32 t[CX_MAX / 4 + 1];
			struct cx *const l = (struct cx *)(void *)t;
			for (y = 0; y < c->len; y += 4) t[y >> 2] = *(const u32 *)(const void *)(q + y);
			if (a > c->y) cx_down(l, a - c->y);
			for (; l->n && l->y < b && !(cx_acc & 1); cx_down(l, 1)) cc->cx_work(l);
		}
	}
}
/* the lines from the place reached to line n of frame f */
static void cx_to(u32 f, int n)
{
	const int at = (int)cx_n;
	if (f == cx_f) { if (n <= at) return; cx_add(at, n); }
	else if (f - cx_f > 1 || n >= at) cx_add(0, MAXROWS);
	else { cx_add(at, MAXROWS); cx_add(0, n); }
	cx_f = f; cx_n = (u32)n;
}
static u16 *cx_new(void)
{
	const u32 f = *cc->ci_frame;
	u16 *h = 0;
	if (*cc->clx_rd) {
		if (f != cx_f && f - cx_rd < CX_KEEP) cx_to(f, 0);
		h = cx_clear();
	}
	cx_at = 0;
	*cc->spr_clxp = cc->spr_clx;
	return h;
}
static void cx_pin(void)
{
	u8 *q = *cc->spr_cq, *const e = q + *bmc->spr_cqn;
	const int all = e - q > *cc->spr_cqm - CX_MAX;     /* no room for the next line: none stays */
	u16 *const at = *cc->spr_clxp;
	int b0 = 0;
	cx_at = 0;
	if (q == e) { cx_clear(); cx_acc = 0; return; }
	for (; q < e; q += ((struct cx *)(void *)q)->len) {
		struct cx *const c = (struct cx *)(void *)q;
		if (!all && !c->np) continue;
		if (c->ns) {
			const u8 fl = c->fl;
			if (b0 && !all) c->fl = fl & (u8)~CX_B0;       /* looked for when it is asked for */
			*cc->spr_clxp = &cx_hit[c->y]; cc->cx_work(c);
			c->ns = 0;
			if (b0) c->fl = fl;
			else { c->fl = fl & (u8)~CX_B0; if (fl & CX_B0) b0 = cx_hit[c->y] & 1; }
		} else if (c->fl & CX_B0)
			while (c->n && (!b0 || all)) { *cc->spr_clxp = &cx_hit[c->y]; cc->cx_work(c); b0 = cx_hit[c->y] & 1; cx_down(c, 1); }
	}
	*cc->spr_clxp = at;
	*cc->spr_cqp = 0;
	if (all) *bmc->spr_cqn = 0;
}
static void cx_read(void)
{
	const u32 f = *cc->ci_frame;
	if (!*cc->clx_rd) {
		*cc->clx_rd = 1; *cc->last_sig = 0;
		cx_clear(); cx_acc = *cc->spr_clx; cx_f = f - 2;
	}
	if (*cc->spr_cqp) cx_pin();
	cx_to(f, (int)(*(volatile u32 *)&CW(0x004) >> 8 & 0x7FF));
	cx_rd = f;
	CW(0x00E) = cx_acc | 0x8000;                       /* bit 15: "not used" */
	cx_acc = 0;
}
#undef cw

static const struct ch_ops ops = {
	/* the border */
	.row = bd_row, .bd_runs = bd_runs, .bd_rows = bd_rows, .bd_fill = bd_fill,

	/* the display window */
	.dw_line = dw_line,

	/* colours within a line */

	/* CPU writes at their line */

	/* sprites */
	.sp_line = sp_line, .sp_fill = sp_fill,

	/* collisions */
	.cx_new = cx_new, .cx_pin = cx_pin, .cx_read = cx_read,
};
/* the module's entry (cart/bootmenu/bm_stub.c dv_stub_init) */
__attribute__((section(".text.entry"))) const struct ch_ops *ch_main(const struct bm_calls *calls)
{
	bmc = calls; cc = calls->ch_cart;
	if (calls->version < 12 || cc->size != sizeof *cc || cc->ops != sizeof ops) { puts_("[chips] of another build: not used\n"); return 0; }
	bd_rows(0, MAXROWS, BD_NONE);
	return &ops;
}
