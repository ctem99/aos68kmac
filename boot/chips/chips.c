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
/* the frame drawn: nothing to look at when neither the display's setup nor a run changed */
static void sp_end(void);
static void bd_fill(const int *m, int full) { sp_end(); if (full || bd_lo < bd_hi) bd_draw(m, full); }

/* ---- the display window ---- */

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
	int n = 0, a = y & ~31, b = a + 32;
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

/* ---- collisions ---- */

static const struct ch_ops ops = {
	/* the border */
	.row = bd_row, .bd_runs = bd_runs, .bd_rows = bd_rows, .bd_fill = bd_fill,

	/* the display window */

	/* colours within a line */

	/* CPU writes at their line */

	/* sprites */
	.sp_line = sp_line, .sp_fill = sp_fill,

	/* collisions */

};
/* the module's entry (cart/bootmenu/bm_stub.c dv_stub_init) */
__attribute__((section(".text.entry"))) const struct ch_ops *ch_main(const struct bm_calls *calls)
{
	bmc = calls; cc = calls->ch_cart;
	if (calls->version < 12 || cc->size != sizeof *cc || cc->ops != sizeof ops) { puts_("[chips] of another build: not used\n"); return 0; }
	bd_rows(0, MAXROWS, BD_NONE);
	return &ops;
}
