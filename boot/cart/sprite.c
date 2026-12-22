/* The eight hardware sprites for the renderer (vecs.c vecs_render): sprite DMA per display line,
 * manual mode, attached pairs, priority against the playfields, collisions.
 *
 * DMA (Agnus; WinUAE custom.cpp generate_sprites, sprstartstop): on the last line of the vertical
 * blank (line 25 PAL, 20 NTSC) each channel fetches SPRxPOS/SPRxCTL from SPRxPT. On the line VSTART the
 * channel starts fetching SPRxDATA/SPRxDATB, one pair per line, until the line VSTOP, where it
 * fetches the next SPRxPOS/SPRxCTL pair (sprite reuse further down; 0/0 ends the list). VSTART and
 * VSTOP have 9 bits (SPRxCTL bits 2 and 1), ECS 10 bits (bits 6 and 5). Each fetch is one data word
 * per register, 16, 32 or 64 bits wide with AGA FMODE bits 3-2. Fetches need DMACON DMAEN and
 * SPREN; the VSTART/VSTOP comparisons run without them, and a POS/CTL pair not fetched on its line is not fetched
 * later (WinUAE custom.cpp generate_sprites, dmacycle): Worms has SPREN off on line 25, moves its pointer's POS and CTL
 * by the copper and SPRxPT to the data alone, then turns SPREN on at line $2C.
 * Registers (Denise; HRM "Sprite Hardware", WinUAE drawing.cpp sprwrite): a write to SPRxCTL
 * disarms the sprite, a write to SPRxDATA arms it; an armed sprite shows SPRxDATA/SPRxDATB on every
 * line at its horizontal position. The DMA writes the same registers, so DMA and manual mode are one
 * model: manual mode is the CPU or the copper writing them (CPU writes: spr_arm, chip.c).
 * Horizontal position: SPRxPOS bits 7-0 and SPRxCTL bit 0 in lores pixels; AGA adds SPRxCTL bit 4
 * (70 ns) and bit 3 (35 ns), ECS Denise bit 4 for sprites 0-3 (WinUAE drawing.cpp sprwrite). The
 * sprite is shown one lores pixel right of the display window position of that value (HRM
 * "Horizontal Position"; the renderer's x0).
 * ECS Denise super-hires: spr_ecs_shres.
 * Colours (HRM "Sprite Hardware"; AGA: BPLCON4 bits 7-4 ESPRM, bits 3-0 OSPRM; WinUAE drawing.cpp
 * denise_sprite_colour): pair k (sprites 2k, 2k+1) uses colours 17-19 + 4k, the even sprite in
 * front of the odd one; an attached pair (SPRxCTL bit 7 of the odd sprite) forms 4-bit pixels,
 * colours 17-31. AGA: the even sprite of a pair from ESPRM x 16, the odd sprite and attached pairs
 * from OSPRM x 16. Lower pairs are in front of higher ones.
 * Priority (BPLCON2; HRM "Interactions Among Playfields and Sprites"): PF1P (bits 2-0) and PF2P
 * (bits 5-3) give the number of sprite pairs in front of playfield 1 and 2 (0-4; 5-7 act as 4
 * here). Single playfield: PF2P applies to every non-zero playfield pixel. Dual playfield: the code
 * of the playfield in front at that pixel (PF2PRI, bit 6) whose pixel is non-zero (WinUAE
 * drawing.cpp dblpf_ms/dblpf_ms1/dblpf_ms2).
 * Collisions (CLXCON $098, CLXCON2 $10E, CLXDAT $00E; HRM "Collision Detection", WinUAE drawing.cpp
 * expand_colmask, denise_collide_sprites): even sprites always take part, odd sprites when ENSPx
 * (CLXCON bits 15-12) is set; a playfield matches when every plane enabled in ENBPx has the MVBPx
 * value (no plane enabled: always). CLXDAT bits 9-14 sprite groups with each other, bits 1-4 odd
 * planes and bits 5-8 even planes with groups 0-3 (single playfield: the odd planes count only where
 * the even planes match as well), bit 0 even with odd planes. CLXDAT reads clear it on an Amiga; the
 * cell is plain memory here, so each rendered frame writes the collisions it found (bit 15 reads 1), those of the
 * lines gone through for them alone on the first read (Collisions on demand, below).
 * Scan doubling (AGA FMODE SSCAN2; graphics sets it for the programmed monitors, MSF_DOUBLE_SPRITES): SPRxPOS bit 7
 * is then the sprite's doubling bit, not H8: a sprite with it set fetches data on the lines of VSTART's V0 only and
 * shows it on the next line too, and Lisa leaves H8 (their SH10) out of the comparison for every sprite (Commodore's
 * AA specification of 06/07/91 p. 4, 5 and 28, which asks for a start and a stop of one parity; Lisa 391227; as WinUAE
 * custom.cpp generate_sprites, drawing.cpp expand_fmode denise_xposmask, Minimig agnus_spritedma.v spr_sscan2): it
 * stands at H and at H + 256. The one that reaches the window is shown (spr_x); both could only
 * in a window over 256 lores pixels, which no line of the programmed monitors has.
 * Vertical blank: a programmed one (BEAMCON0 VARVBEN, HRM hard_c; AA specification p. 12: it starts the
 * sprites) ends at VBSTOP, the line of the POS/CTL fetch then (WinUAE custom.cpp agnus_pvb_end_line); 3.1 graphics
 * sets it to the line above the monitor's first one on AGA (graphics/c/loadview.c
 * VBLANK_BUG: min_row - 1; Euro36 15, Multiscan 24), so a sprite can start on that one.
 * Changes within a line (the copper's moves of SPRxPOS, SPRxCTL, SPRxDATA and SPRxDATB after the channel's DMA slots, vecs.c
 * line_spr): spr_cut, spr_cut_end; up to 23 pieces a line.
 * Sprites in the border (BPLCON3 BRDSPRT): left and right of the window, on its lines that fetch (vecs.c bs_fetch).
 * Not modelled: BRDSPRT above and below the window and on lines without bitplanes, a move of SPRxPT or of the attach bit (SPRxCTL bit 7) within the line. */
#include "vecs.h"

/* last line of the vertical blank: sprite POS/CTL fetch, this frame's: VBSTOP with BEAMCON0 VARVBEN, else line 25 of a PAL
 * beam and 20 of an NTSC one (Minimig agnus_beamcounter.v VBSTOP_PAL_VAL, VBSTOP_NTSC_VAL, WinUAE custom.h VBLANK_ENDLINE_*
 * less 1). With 25 for both an NTSC program's sprite that starts on lines 21-25 was not shown */
static int vbe = 25;
static int sdb;                       /* FMODE SSCAN2 */
#define MAXW 2048
#define CQ_N 1024                     /* cq's bytes */

struct spr {
	u32 pt;                       /* SPRxPT, advanced by the DMA */
	u16 pos, ctl;
	s16 vstart, vstop;
	u8 dma, fetch, armed, wb;     /* data lines running; POS/CTL fetch due; armed; bytes per data word */
	u8 a[8], b[8];                /* SPRxDATA, SPRxDATB (the first wb bytes) */
	u16 n, t;                     /* the sprite's number; beam position of its last move within the line (spr_cut), 0: none;
	                               * a piece: how far it shows before the sprite's next start, 35 ns units, 0: whole */
};
/* the eight sprites, then the line's pieces (spr_cut); a mask of what a line shows has a bit for each entry
 * (an int that is shifted down to 0: SPR_NP is at most 31) */
#define S ((struct spr *)(void *)spr_ent)
static int fwb;                       /* bytes per DMA data word (FMODE bits 3-2) from the copper's last FMODE on */
u8 spr_arm;                           /* chip.c: sprites armed by CPU writes (bit n = sprite n) */
u32 *spr_ent;                         /* S and behind it cq (Collisions on demand): in exec memory, with spr_sv */
typedef char spr_ent_size[sizeof(struct spr) * SPR_NP + CQ_N == SPR_ENT * 4 ? 1 : -1];
static int spr_np = 8;                /* entries in use while a line's moves are gone through */
u16 spr_clx;                          /* collisions found in the frame being rendered */
u16 *spr_sv;                          /* MAXW + 64 per playfield pixel: 2 bits per sprite (sprite n at bits 2n), 0 between
                                       * calls; in exec memory (vecs.c rnd_alloc: struct rtab sv), set before the first */
static u16 coltab[256];               /* sprite bits -> CLXDAT sprite/sprite bits 9-14 */
static u8 grptab[256];                /* sprite bits -> groups 0-3 as CLXDAT bits 1-4 */
/* the chip RAM pages the DMA read in the frame (vecs.c "Idle frames": a frame whose pages nobody wrote since shows the
 * same sprites); spr_frame starts the list */
u16 spr_pg[SPR_PGN];
int spr_pgn;
int spr_cqn;                          /* Collisions on demand (below): bytes of cq kept; 0: no line waits for CLXDAT */
static u32 lpg[8];                    /* per sprite the page of its last read (~0: none, or a read across two pages) */
static void pg_note(u32 k)
{
	int i;
	for (i = 0; i < spr_pgn && i < SPR_PGN; i++) if (spr_pg[i] == k) return;
	if (spr_pgn < SPR_PGN) spr_pg[spr_pgn] = (u16)k;
	if (spr_pgn <= SPR_PGN) spr_pgn++;
}
/* the pages of a read from s to e (its last byte) noted; *pg: the page of the read (~0: across two) */
static __attribute__((noinline, optimize("Os"))) void pg_read(u32 *pg, u32 s, u32 e)
{
	u32 a = s >> 12, b = e >> 12;
	pg_note(a);
	if (b != a) pg_note(b);
	*pg = a == b ? a : ~0u;
}

static void ctlpos(struct spr *s)
{
	s->vstart = (s16)((s->pos >> 8) | ((s->ctl & 4) << 6));
	s->vstop = (s16)((s->ctl >> 8) | ((s->ctl & 2) << 7));
	if (chip_ecs) {
		if (s->ctl & 0x40) s->vstart |= 0x200;
		if (s->ctl & 0x20) s->vstop |= 0x200;
	}
}

/* spr_dma: before line spr_dnx (with DMA as at spr_don) no sprite starts, stops or fetches, and
 * spr_dm (the armed sprites) holds; vecs_render takes spr_dm itself then (vecs.h spr_dmaq). spr_frame and spr_move
 * start it over. */
int spr_dnx, spr_dm, spr_don;

/* pointers moved by the copper after their sprite's DMA of the line (spr_move) */
static u16 late[16];
static u32 late_m;                    /* late's words in use (bit (reg - $120) / 2) */

/* FMODE's sprite width and SSCAN2, at the frame's start and at the copper's moves: they hold from their line on, as on
 * the chips (one width for the frame, FMODE's last, gave XTreme Racing's and Brian the Lion's 64 pixel sprites the 16 of
 * the panel below the view) */
void spr_fmode(u16 f)
{
	fwb = !chip_aga || !(f & 0x000C) ? 2 : (f & 0x000C) == 0x000C ? 8 : 4;
	sdb = chip_aga && (f & 0x8000);
	spr_dnx = 0;
}
/* frame start: the registers as the CPU left them (r = the custom cells) */
void spr_frame(const u16 *r)
{
	int n, i;
	spr_dnx = 0;
	if (!coltab[0x03 | 0x0C]) {
		for (i = 0; i < 256; i++) {
			int g0 = i & 3, g1 = i & 0x0C, g2 = i & 0x30, g3 = i & 0xC0;
			u16 v = 0;
			if (g0 && g1) v |= 0x0200;
			if (g0 && g2) v |= 0x0400;
			if (g0 && g3) v |= 0x0800;
			if (g1 && g2) v |= 0x1000;
			if (g1 && g3) v |= 0x2000;
			if (g2 && g3) v |= 0x4000;
			coltab[i] = v;
			grptab[i] = (u8)((g0 ? 2 : 0) | (g1 ? 4 : 0) | (g2 ? 8 : 0) | (g3 ? 16 : 0));
		}
	}
	spr_fmode(r[0x1FC >> 1]);
	i = chip_ecs ? r[0x1DC >> 1] : chip_ntsc ? 0 : 0x0020;                /* BEAMCON0, as vecs.c beam_set */
	vbe = i & 0x1000 ? r[0x1CE >> 1] & 0x7FF : i & 0x0020 ? 25 : 20;
	spr_clx = 0; late_m = 0;
	spr_pgn = 0;
	spr_cqn = 0;                          /* the last frame's kept lines: not read, dropped (Collisions on demand) */
	for (n = 0; n < 8; n++) {
		struct spr *s = &S[n];
		u16 da = r[(0x144 >> 1) + 4 * n], db = r[(0x146 >> 1) + 4 * n];
		s->pt = (((u32)r[(0x120 >> 1) + 2 * n] << 16) | r[(0x122 >> 1) + 2 * n]) & chip_mask;
		s->pos = r[(0x140 >> 1) + 4 * n]; s->ctl = r[(0x142 >> 1) + 4 * n];
		ctlpos(s);
		s->dma = 0; s->fetch = 0; s->armed = (u8)((spr_arm >> n) & 1); s->wb = 2; s->n = (u16)n; lpg[n] = ~0u;
		for (i = 0; i < 8; i++) s->a[i] = s->b[i] = 0;
		s->a[0] = (u8)(da >> 8); s->a[1] = (u8)da; s->b[0] = (u8)(db >> 8); s->b[1] = (u8)db;
	}
}

/* The comparators see VSTART and VSTOP all through line y, not in the sprite's slots alone: a control word fetched on the
 * line itself with that VSTART starts the data's fetches with the next line (the sprite shows one line less), and so does a
 * move of SPRxPOS or SPRxCTL, before it with the old value and behind it with the new one; VSTOP met ends them, and POS and
 * CTL are fetched only when it stands in the slots (WinUAE custom.cpp sprstartstop; Minimig agnus_spritedma.v dmastate_in) */
int spr_ln;                           /* the line of spr_move's and spr_cut's moves */
static __attribute__((noinline, optimize("Os"))) void spr_now(struct spr *s, int y)
{
	if (y <= vbe) return;
	if (y == s->vstart) s->dma = 1;
	if (y == s->vstop) s->dma = 0;
}

/* a copper MOVE to $120-$17E (SPRxPT, SPRxPOS, SPRxCTL, SPRxDATA, SPRxDATB); bit 0 of reg: a pointer moved after the
 * sprite's DMA of the line (vecs.c vecs_render), kept for spr_dma's end. Brian the Lion gives sprites 2 and 3 a new
 * list in the last line of their old one, behind their slots: taken in front of it, that line's data were the new
 * list's control words and its data became the control words, and Brian was not seen. */
void spr_move(u16 reg, u16 v)
{
	struct spr *s;
	spr_dnx = 0;
	if (reg & 1) { reg = (u16)((reg - 0x120) >> 1); late[reg] = v; late_m |= 1u << reg; return; }
	if (reg < 0x140) {
		s = &S[(reg - 0x120) >> 2];
		if (reg & 2) s->pt = (s->pt & 0xFFFF0000) | (v & 0xFFFE);
		else s->pt = (((u32)v << 16) | (s->pt & 0xFFFF)) & chip_mask;
		return;
	}
	s = &S[(reg - 0x140) >> 3];
	if (!(reg & 4)) {
		spr_now(s, spr_ln);
		if (reg & 2) { s->ctl = v; s->armed = 0; } else s->pos = v;
		ctlpos(s); spr_now(s, spr_ln);
		return;
	}
	switch (reg & 6) {
	case 4: s->a[0] = (u8)(v >> 8); s->a[1] = (u8)v; s->wb = 2; s->armed = 1; break;
	default: s->b[0] = (u8)(v >> 8); s->b[1] = (u8)v; s->wb = 2; break;
	}
}

/* A move within the line, the beam at the lores pixel p of Denise's horizontal counter (the pixel at which a colour
 * written then shows): the sprite is a comparator that loads its shift register where the counter meets its position,
 * and what is loaded goes on being shown whatever is written after (HRM "Sprite Hardware", reuse on a line). The
 * registers as they stood therefore hold for a position up to p + 1, for data up to p (WinUAE drawing.cpp sprwrite,
 * sprwrite_data_arm; measured there, bench/sprtest_winuae.py): when it was met since the sprite's last move (t), they
 * become a piece, an entry of its own behind S[8]. */
static int spr_x(const struct spr *s, int n, int x0, int pw);
static int spr_wx;                    /* x0 of the last line drawn: which of a doubled sprite's two places is in the window (spr_x) */
static __attribute__((noinline)) int spr_h(const struct spr *s) { return (spr_x(s, s->n, spr_wx, 4) + spr_wx) >> 2; }
/* sprite s starts: what its last piece had still to show is not (the shift register loaded anew) */
static __attribute__((noinline, optimize("Os"))) void spr_over(const struct spr *s)
{
	struct spr *q;
	for (q = &S[spr_np - 1]; q > &S[7]; q--)
		if (q->n == s->n) { q->t = (u16)(spr_x(s, s->n, spr_wx, 4) - spr_x(q, s->n, spr_wx, 4)); return; }
}
__attribute__((optimize("Os"))) void spr_cut(u16 reg, u16 v, int p)
{
	struct spr *s = &S[(reg >> 3) & 7];
	int t = p + 2 - (s->armed && (reg & 4)), h = spr_h(s);
	if (s->armed && h >= s->t && h < t && spr_np < SPR_NP) {
		const u32 *q = (const u32 *)(void *)s;
		u32 *d;
		spr_over(s);
		for (d = (u32 *)(void *)&S[spr_np++]; d < (u32 *)(void *)&S[spr_np]; ) *d++ = *q++;
		S[spr_np - 1].t = 0;
	}
	s->t = (u16)t;
	spr_move(reg, v);
}
/* the line's moves done: the entries it shows, the armed sprites without those whose position the beam had passed when
 * they last changed, and the pieces */
__attribute__((optimize("Os"))) int spr_cut_end(void)
{
	struct spr *s;
	int m = 0;
	for (s = &S[7]; s >= S; s--) {
		m <<= 1;
		if (s->armed && spr_h(s) >= s->t) { m |= 1; if (s->t) spr_over(s); }
		s->t = 0;
	}
	while (spr_np > 8) m |= 1 << --spr_np;
	return m;
}

/* sprite DMA of line y; on = DMACON DMAEN and SPREN. Returns the armed sprites (bit n). */
int spr_dma(int y, int on)
{
	int n, i, m = 0, nx = 0x7FFF;
	if (y < spr_dnx && on == spr_don) return spr_dm;
	for (n = 0; n < 8; n++) {
		struct spr *s = &S[n];
		if (y >= vbe) {
			if (y == s->vstart) s->dma = 1;
			if (y == s->vstop || y == vbe) { s->dma = 0; s->fetch = 1; }
			if (on) {
				const volatile u8 *p = (const volatile u8 *)s->pt;
				int rep = sdb && s->dma && (s->pos & 0x80) && ((y ^ s->vstart) & 1);   /* doubled: the line before again */
				if ((s->dma && !rep) || s->fetch) {                       /* the pages of the bytes read (2 x fwb at most) */
					u32 e = s->pt + 2 * (u32)fwb - 1;
					if ((s->pt >> 12) != lpg[n] || (e >> 12) != lpg[n]) pg_read(&lpg[n], s->pt, e);
				}
				if (rep) ;
				else if (s->dma) {
					for (i = 0; i < fwb; i++) { s->a[i] = p[i]; s->b[i] = p[fwb + i]; }
					s->wb = (u8)fwb; s->armed = 1;
					s->pt = (s->pt + 2 * (u32)fwb) & chip_mask;
				} else if (s->fetch) {
					s->pos = *(const volatile u16 *)p; s->ctl = *(const volatile u16 *)(p + fwb);
					ctlpos(s); s->armed = 0; spr_now(s, y);
					s->pt = (s->pt + 2 * (u32)fwb) & chip_mask;
				}
			}
			s->fetch = 0;
		}
		if (s->armed) m |= 1 << n;
		/* the next line where this sprite's state can change */
		if (y < vbe) nx = vbe;
		else if (on && s->dma) nx = y + 1;
		else {
			if (s->vstart > y && s->vstart < nx) nx = s->vstart;
			if (s->vstop > y && s->vstop < nx) nx = s->vstop;
		}
	}
	spr_dnx = nx; spr_dm = m; spr_don = on;
	for (n = 0; late_m; n++, late_m >>= 1) if (late_m & 1) spr_move((u16)(0x120 + 2 * n), late[n]);
	return m;
}

static u32 sig_add(u32 h, u32 v) { return (h ^ v) * 16777619u; }

/* sprite n's first pixel from x0 in 35 ns units (pw: a sprite pixel's width), but in ECS super-hires; with SSCAN2 without
 * H8, at H + 256 when it ends left of x0 */
static __attribute__((noinline, optimize("Os"))) int spr_x(const struct spr *s, int n, int x0, int pw)
{
	int a = (((s->pos & 0xFF) << 1) | (s->ctl & 1)) << 2;
	if (chip_aga) a |= (s->ctl >> 3) & 3;
	else if (chip_ecs && n <= 3 && (s->ctl & 0x10)) a |= 2;
	if (sdb) a &= 0x3FF;
	a -= x0;
	if (sdb && a + s->wb * 8 * pw <= 0) a += 0x400;
	return a;
}

/* signature of what the armed sprites (mask m) show on this line, for the renderer's redraw choice */
u32 spr_sig(int m)
{
	u32 h = 2166136261u;
	int i;
	const struct spr *s;
	for (s = S; m; s++, m >>= 1) {
		if (!(m & 1)) continue;
		h = sig_add(h, ((u32)s->n << 28) ^ ((u32)s->pos << 8) ^ (s->ctl & 0xFF) ^ ((u32)s->wb << 24) ^ ((u32)s->t << 12));
		for (i = 0; i < s->wb; i += 2) h = sig_add(h, ((u32)s->a[i] << 24) | ((u32)s->a[i + 1] << 16) | ((u32)s->b[i] << 8) | s->b[i + 1]);
	}
	return h;
}

/* The sprite pixels of one line. L: the line's playfield pixels as fetched (plane n = bit n - 1),
 * XORed with bplam (AGA BPLCON4 BPLAM; 0 for dual playfield), or 0: no plane enabled for
 * collisions and not drawn (every playfield pixel counts as 0); w pixels from L[0]; [g0, g1) = the
 * display window's closed part within them (vecs.c vecs_render: a window whose stop lies at or below
 * its start), where no sprite pixel is shown or collides, as outside [0, w) (HRM "Sprite Hardware",
 * "Horizontal Position": a sprite outside the display window is clipped; WinUAE drawing.cpp
 * do_hstop_ecs/do_hstrt_ecs sprites_hidden, collisions of shown sprite pixels only); x0 = sprite
 * horizontal coordinate of L[0] in 35 ns units (DIW start x 4 + pixels cut at the left); res =
 * playfield resolution (0 lores, 1 hires, 2 super-hires); pw = sprite pixel width in 35 ns units
 * (BPLCON3 SPRES); con2..clx2 = BPLCON2, BPLCON3, BPLCON4, CLXCON, CLXCON2 of the line; dpf = dual
 * playfield; col = collisions to be computed. Writes the visible sprite pixels to px[] (position)
 * and pc[] (colour register), returns their number (at most max). */
int spr_pixels(int m, const u8 *L, int w, int g0, int g1, int x0, int res, int pw, u16 con2, u16 con4, u16 clx, u16 clx2,
               int dpf, u8 bplam, int col, u16 *px, u8 *pc, int max)
{
	u16 *const sv = spr_sv;
	int n, k, xmin = MAXW, xmax = -1, unit = 4 >> res, cnt = 0;
	int p1 = con2 & 7, p2 = (con2 >> 3) & 7, pf2pri = (con2 & 0x40) != 0;
	u8 colmask = (u8)(0x55 | ((clx & 0x8000) ? 0x80 : 0) | ((clx & 0x4000) ? 0x20 : 0) | ((clx & 0x2000) ? 0x08 : 0) | ((clx & 0x1000) ? 0x02 : 0));
	u8 en = (u8)((clx >> 6) & 63), mv = (u8)(clx & 63), att[4];
	u16 eb = 16, ob = 16;
	if (chip_aga) { en |= (u8)(clx2 & 0xC0); mv |= (u8)((clx2 & 3) << 6); eb = (u16)((con4 >> 4) & 15) << 4; ob = (u16)(con4 & 15) << 4; }
	mv &= en;
	spr_wx = x0;
	if (p1 > 4) p1 = 4;
	if (p2 > 4) p2 = 4;
	for (k = 0; k < 4; k++) att[k] = (S[2 * k + 1].ctl & 0x80) != 0;
	for (const struct spr *s = S; m; s++, m >>= 1) {
		int a, b, bits, lo, hi, end;
		if (!(m & 1)) continue;
		n = s->n;
		a = spr_x(s, n, x0, pw);
		bits = s->wb * 8;
		end = s->t ? a + s->t : 0x7FFF;
		for (b = 0; b < bits; b++, a += pw) {
			u32 v = ((s->a[b >> 3] >> (7 - (b & 7))) & 1) | (((s->b[b >> 3] >> (7 - (b & 7))) & 1) << 1);
			hi = a + pw; if (hi > end) hi = end;
			if (!v || hi <= 0 || hi <= a) continue;
			lo = a < 0 ? 0 : a / unit;
			hi = (hi - 1) / unit;
			if (hi >= w) hi = w - 1;
			if (lo > hi) continue;
			if (lo < xmin) xmin = lo;
			if (hi > xmax) xmax = hi;
			for (; lo <= hi; lo++) if (!(sv[lo] & (3 << (2 * n)))) sv[lo] |= (u16)(v << (2 * n));      /* finer than the playfield's: the first one's colour */
		}
	}
	for (k = xmin; k <= xmax; k++) {
		u16 v = sv[k];
		u8 c, ap, code;
		int pr, pv, cl;
		if (!v) continue;
		sv[k] = 0;
		if (k >= g0 && k < g1) continue;                 /* the window's closed part */
		ap = L ? (u8)(L[k] ^ bplam) : 0;
		if (col) {
			c = 0;
			for (n = 0; n < 8; n++) if ((v >> (2 * n)) & 3) c |= (u8)(1 << n);
			c &= colmask;
			spr_clx |= coltab[c];
			if (c) {
				int ev = (ap & en & 0xAA) == (mv & 0xAA), od = (ap & en & 0x55) == (mv & 0x55);
				if (dpf) { if (ev) spr_clx |= (u16)(grptab[c] << 4); if (od) spr_clx |= grptab[c]; }
				else if (ev) { spr_clx |= (u16)(grptab[c] << 4); if (od) spr_clx |= grptab[c]; }
			}
		}
		/* the front-most pair with a pixel, and the priority code of the playfield shown here */
		for (pr = 0; pr < 4 && !((v >> (4 * pr)) & 15); pr++) ;
		if (!dpf) code = ap ? (u8)p2 : 4;
		else {
			int f1 = (ap & 0x55) != 0, f2 = (ap & 0xAA) != 0;
			code = pf2pri ? (u8)(f2 ? p2 : f1 ? p1 : 4) : (u8)(f1 ? p1 : f2 ? p2 : 4);
		}
		if (pr >= code) continue;
		pv = (v >> (4 * pr)) & 15;
		if (att[pr]) cl = pv + ob;
		else if (pv & 3) cl = (pv & 3) + eb + 4 * pr;
		else cl = (pv >> 2) + ob + 4 * pr;
		if (cnt < max) { px[cnt] = (u16)k; pc[cnt] = (u8)cl; cnt++; }
	}
	return cnt;
}

/* CLXDAT bit 0, even with odd bitplanes: every plane enabled in ENBPx at its MVBPx value at one
 * pixel (no plane enabled: every pixel). step: 1, or 4 for ECS Denise super-hires, where the first
 * pixel of each lores pixel counts (WinUAE drawing.cpp denise_ecsshres_pixel). */
void spr_bplcol(const u8 *L, int w, u8 bplam, u16 clx, u16 clx2, int step)
{
	u8 en = (u8)((clx >> 6) & 63), mv = (u8)(clx & 63);
	int k;
	if (spr_clx & 1) return;
	if (chip_aga) { en |= (u8)(clx2 & 0xC0); mv |= (u8)((clx2 & 3) << 6); }
	mv &= en;
	for (k = 0; k < w; k += step) if (((L[k] ^ bplam) & en) == mv) { spr_clx |= 1; return; }
}

/* The sprites of one line of an ECS Denise super-hires display (WinUAE drawing.cpp, mainline of
 * 2026-11-29: denise_render_sprites_ecs_shres, do_shres_pix, denise_sprite_colour_ecsshres,
 * denise_ecsshres_pixel, denise_ecsshres_pixel_sprite; HRM Appendix C "SuperHires Mode and Denise
 * Color Registers", "SuperHires 70ns Sprite Positioning"). Denise works on a lores pixel at a time:
 * its 4 playfield pixels p0-p3 and one sprite value for each half (p0-p1, p2-p3).
 *   Sprites 0-3 have 70 ns pixels and positions (SPRxCTL bit 4). Sprites 4-7 keep lores pixels and
 *   positions and show nothing; in everything else below they take part.
 *   A sprite pixel in the first half, of any sprite and whatever its priority, clears p0 and p1; one
 *   in the second half clears p0-p3.
 *   Shown is the pair in front, 0-1 or 2-3, per playfield pixel: where that pixel (before it is
 *   cleared) is not 0, only pairs below PF2P (BPLCON2 bits 5-3).
 *   Colour: a 2-bit value of each half, the even sprite's, or the odd sprite's where that is 0 (an
 *   attached pair: both ORed, in the first half only), the half's first pixel deciding, or its second
 *   where the first shows no sprite. Register 16 + (second << 2) + first; the first half's pixels show
 *   its upper 2 bits of each gun, the second half's the lower 2 bits (colour indexes 96 + n and
 *   112 + n, vecs.c ecs_shres_pal).
 *   Collisions: the sprites of the first half against p0 (before it is cleared).
 * L: the line's playfield pixels (0-3), cleared here as above, or 0 (not drawn, no plane enabled for
 * collisions: every playfield pixel counts as 0); w pixels (a multiple of 4) from L[0], a lores pixel
 * boundary; g0, g1, x0, con2, clx, col, px, pc, max as spr_pixels (a half of a lores pixel is in the
 * window's closed part [g0, g1) by its first pixel). Returns the number of sprite pixels. */
int spr_ecs_shres(int m, u8 *L, int w, int g0, int g1, int x0, u16 con2, u16 clx, int col, u16 *px, u8 *pc, int max)
{
	u16 *const sv = spr_sv;
	int n, k, hmin = MAXW, hmax = -1, nh = w >> 1, cnt = 0, p2 = (con2 >> 3) & 7;
	u8 colmask = (u8)(0x55 | ((clx & 0x8000) ? 0x80 : 0) | ((clx & 0x4000) ? 0x20 : 0) | ((clx & 0x2000) ? 0x08 : 0) | ((clx & 0x1000) ? 0x02 : 0));
	u8 en = (u8)((clx >> 6) & 63), mv = (u8)(clx & 63 & (clx >> 6)), vis = (u8)(p2 >= 2 ? 0xFF : p2 ? 0x0F : 0);
	int att0 = (S[1].ctl & 0x80) != 0, att1 = (S[3].ctl & 0x80) != 0;
	for (const struct spr *s = S; m; s++, m >>= 1) {
		int h, b, bits, end, hw = (n = s->n) < 4 ? 1 : 2;           /* halves of a lores pixel per sprite pixel */
		if (!(m & 1)) continue;
		h = ((((s->pos & 0xFF) << 1) | (s->ctl & 1)) << 2) - x0;
		h = (h >> 1) + (n < 4 && (s->ctl & 0x10) ? 1 : 0);
		bits = s->wb * 8;
		end = s->t ? h + (s->t >> 1) : 0x7FFF;
		for (b = 0; b < bits; b++, h += hw) {
			u32 v = ((s->a[b >> 3] >> (7 - (b & 7))) & 1) | (((s->b[b >> 3] >> (7 - (b & 7))) & 1) << 1);
			int lo = h < 0 ? 0 : h, hi = h + hw - 1;
			if (!v) continue;
			if (hi >= end) hi = end - 1;
			if (hi >= nh) hi = nh - 1;
			if (lo > hi) continue;
			if (lo < hmin) hmin = lo;
			if (hi > hmax) hmax = hi;
			for (; lo <= hi; lo++) sv[lo] |= (u16)(v << (2 * n));
		}
	}
	for (k = hmin >> 1; k <= hmax >> 1; k++) {
		u16 s0 = sv[2 * k], s1 = sv[2 * k + 1];
		u8 *p = L ? L + 4 * k : 0, q[4], f[4], h0, h1, a0 = 0, a1 = 0;
		int j;
		if (!(s0 | s1)) continue;
		sv[2 * k] = sv[2 * k + 1] = 0;
		if (4 * k >= g0 && 4 * k < g1) s0 = 0;          /* the window's closed part */
		if (4 * k + 2 >= g0 && 4 * k + 2 < g1) s1 = 0;
		if (!(s0 | s1)) continue;
		for (j = 0; j < 4; j++) {
			u8 v = (u8)(j < 2 ? s0 : s1);
			f[j] = p ? p[j] & 3 : 0;
			if (f[j]) v &= vis;
			if (v & 0x0F) { q[j] = v & 0x0F; if (att0) { if (j < 2) a0 = 1; else a1 = 1; } }
			else { q[j] = v >> 4; if (v && att1) { if (j < 2) a0 = 1; else a1 = 1; } }
		}
		if (col && s0) {
			u8 c = 0;
			for (n = 0; n < 8; n++) if ((s0 >> (2 * n)) & 3) c |= (u8)(1 << n);
			c &= colmask;
			spr_clx |= coltab[c];
			if (c && (f[0] & en & 0xAA) == (mv & 0xAA)) {
				spr_clx |= (u16)(grptab[c] << 4);
				if ((f[0] & en & 0x55) == (mv & 0x55)) spr_clx |= grptab[c];
			}
		}
		if (p) { p[0] = p[1] = 0; if (s1) p[2] = p[3] = 0; }
		h0 = q[0] ? q[0] : q[1]; h1 = q[2] ? q[2] : q[3];
		if (h0 | h1) {
			u8 e1 = h0 & 3, o1 = h0 >> 2, e2 = h1 & 3, o2 = h1 >> 2, i1 = e1 ? e1 : o1, c;
			if (a0 | a1) i1 |= o1;
			c = (u8)(((e2 ? e2 : o2) << 2) + i1);
			for (j = 0; j < 4; j++) if (q[j] && cnt < max) { px[cnt] = (u16)(4 * k + j); pc[cnt] = (u8)((j < 2 ? 96 : 112) + c); cnt++; }
		}
	}
	return cnt;
}

/* Collisions on demand (the line loop's fixed costs). A line that vecs_render goes
 * through for its sprites' collisions alone (not drawn, its playfield not looked at for CLXDAT bit 0, and no plane
 * enabled in CLXCON, so that every playfield pixel matches and none is needed) is kept here instead (spr_later): per
 * sprite that takes part (the even ones, the odd ones that CLXCON ENSPx enables) with a pixel set, its position
 * against the line's first pixel and the bits where it has a pixel. The program's first read of CLXDAT after the
 * render works them out (spr_late, from chip.c's trap of a read of the custom page, and sav.c before it saves the
 * cells) and adds them to the cell; a frame whose CLXDAT nobody reads before the next render costs no more
 * (spr_frame drops them). A line's bits, as spr_pixels and spr_ecs_shres give them with every playfield pixel
 * matching: those of each sprite group with a pixel outside the window's closed part (CLXDAT 1-4 and 5-8) and those
 * of the groups that meet at such a pixel (9-14); a line with one group present needs only its first such pixel.
 * A line that finds no room left in cq is gone through at once, as before. */
/* the kept lines: a 10-byte header (sprites, cell shift, rounding, window shift, last cell, closed part [g0, g1)), then
 * per sprite n, its step, position, data bytes, 0 and the data bytes' pixel bits (SPRxDATA | SPRxDATB) */
#define cq ((u8 *)&S[SPR_NP])

/* the line of vecs_render's spr_pixels (spr_ecs_shres when eshr) kept for CLXDAT, as they would take it with col 1,
 * no playfield (L 0) and CLXCON clx; 0: no room, the line to be gone through now */
__attribute__((optimize("Os"))) int spr_later(int m, int w, int g0, int g1, int x0, int res, int pw, u16 clx, int eshr)
{
	u8 *q = cq + spr_cqn, *h = q;
	int n, i, ns = 0;
	if (m >> 8) return 0;                                 /* pieces (spr_cut) */
	m &= 0x55 | ((clx >> 8) & 0x80) | ((clx >> 9) & 0x20) | ((clx >> 10) & 0x08) | ((clx >> 11) & 0x02);
	if (!m) return 1;                                     /* no sprite of CLXDAT on the line */
	if (spr_cqn > CQ_N - 10 - 8 * 14) return 0;
	q += 10;
	for (n = 0; n < 8; n++) {
		const struct spr *s = &S[n];
		u8 any = 0;
		int a;
		if (!((m >> n) & 1)) continue;
		for (i = 0; i < s->wb; i++) any |= q[6 + i] = (u8)(s->a[i] | s->b[i]);
		if (!any) continue;
		if (eshr) { a = ((((((s->pos & 0xFF) << 1) | (s->ctl & 1)) << 2) - x0) >> 1) + (n < 4 && (s->ctl & 0x10) ? 1 : 0); q[1] = (u8)(n < 4 ? 1 : 2); }   /* halves */
		else { a = spr_x(s, n, x0, pw); q[1] = (u8)pw; }
		q[0] = (u8)n; *(s16 *)(q + 2) = (s16)a; q[4] = s->wb; q[5] = 0;
		q += 6 + s->wb; ns++;
	}
	if (!ns) return 1;
	/* cells: playfield pixels (35 ns units >> 2 - res); ECS super-hires: lores pixels, by their first half */
	h[0] = (u8)ns; h[1] = (u8)(eshr ? 1 : 2 - res); h[2] = (u8)(eshr != 0); h[3] = (u8)(eshr ? 2 : 0);
	*(s16 *)(h + 4) = (s16)(eshr ? ((w >> 1) - 1) >> 1 : w - 1);
	*(s16 *)(h + 6) = (s16)g0; *(s16 *)(h + 8) = (s16)g1;
	spr_cqn = (int)(q - cq);
	return 1;
}

/* the kept lines' collisions added to spr_clx and the CLXDAT cell (spr_cqn 0 after) */
__attribute__((optimize("Os"))) void spr_late(void)
{
	u16 *const sv = spr_sv;
	const u8 *q = cq, *e = cq + spr_cqn;
	u16 c = 0;
	u8 g = 0;                                             /* groups with a pixel, as grptab */
	spr_cqn = 0;
	while (q < e) {
		int ns = q[0], us = q[1], rnd = q[2], wsh = q[3], lim = *(const s16 *)(q + 4), g0 = *(const s16 *)(q + 6);
		int g1 = *(const s16 *)(q + 8), i, b, lo, hi, kmin = MAXW, kmax = -1, one;
		const u8 *p = q + 10;
		u8 gs = 0;
		for (i = 0; i < ns; i++) { gs |= (u8)(2 << (p[0] >> 1)); p += 6 + p[4]; }
		one = !(gs & (gs - 1));                           /* one group: no sprite meets another */
		q += 10;
		for (i = 0; i < ns; i++) {
			int n = q[0], st = q[1], a = *(const s16 *)(q + 2), bits = q[4] * 8;
			const u8 *d = q + 6;
			q += 6 + q[4];
			if (one && (g & gs)) continue;                /* found already */
			for (b = 0; b < bits; b++, a += st) {
				if (!((d[b >> 3] << (b & 7)) & 0x80) || a + st <= 0) continue;
				lo = ((a < 0 ? 0 : a) + rnd) >> us; hi = (a + st - 1) >> us;
				if (hi > lim) hi = lim;
				if (one) {
					while (lo <= hi && (lo << wsh) >= g0 && (lo << wsh) < g1) lo++;     /* the window's closed part */
					if (lo <= hi) { g |= gs; break; }
					continue;
				}
				if (lo > hi) continue;
				if (lo < kmin) kmin = lo;
				if (hi > kmax) kmax = hi;
				for (; lo <= hi; lo++) sv[lo] |= (u16)(1 << n);
			}
		}
		for (lo = kmin; lo <= kmax; lo++) {
			u16 v = sv[lo];
			if (!v) continue;
			sv[lo] = 0;
			if ((lo << wsh) >= g0 && (lo << wsh) < g1) continue;
			c |= coltab[v]; g |= grptab[v];
		}
	}
	spr_clx |= (u16)(c | g | g << 4);
	CW(0x00E) = (u16)(spr_clx | 0x8000);
}
