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
 * (70 ns) and bit 3 (35 ns), whatever the playfield's resolution (vecs.c vecs_render, fs). ECS Denise has bit 4 in super-hires
 * alone (HRM C, SuperHires 70ns Sprite Positioning: "only available in SuperHires mode"; spr_ecs_shres). The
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
 * the even planes match as well), bit 0 even with odd planes. They are worked out when the program reads the register
 * (Collisions on demand, below): a read gives those of the lines the beam has passed since the read before, and clears
 * them (chips/chips.c "collisions"). Without the chips' module the cell holds the last rendered frame's and no read
 * clears it. Bit 15 reads 1.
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
 * line_spr): spr_cut, spr_cut_end; as many pieces as moves fit on a line.
 * Sprites in the border (BPLCON3 BRDSPRT): beside the window on its lines that fetch, and on every line without bitplanes; on
 * those the playfield can be made by the copper's moves of BPL1DAT, which show the sprites behind them, too (vecs.c vecs_render
 * npl, chips/chips.c sp_line).
 * SPRxDATA and SPRxDATB written with a wide FMODE (AGA): the word stands in each 16 bits of the width (WinUAE custom.cpp
 * wordto64convert, which with FMODE bit 3 has the bus's last word in the first 16 bits: not modelled).
 * The attach bit (SPRxCTL bit 7) and BPLCON4's sprite banks count by place: chips/chips.c "registers within a line" (spr_at).
 * Not modelled: a move of SPRxPT within the line. */
#include "vecs.h"
#include "../chips/chips.h"

/* last line of the vertical blank: sprite POS/CTL fetch, this frame's: VBSTOP with BEAMCON0 VARVBEN, else line 25 of a PAL
 * beam and 20 of an NTSC one (Minimig agnus_beamcounter.v VBSTOP_PAL_VAL, VBSTOP_NTSC_VAL, WinUAE custom.h VBLANK_ENDLINE_*
 * less 1). With 25 for both an NTSC program's sprite that starts on lines 21-25 was not shown */
static int vbe = 25;
static int sdb;                       /* FMODE SSCAN2 */
#define CX_N 82                       /* rows of cxw: 8 of 32 cells left of the line, MAXW / 32, 10 right of it */

struct spr {
	u32 pt;                       /* SPRxPT, advanced by the DMA */
	u16 pos, ctl;
	s16 vstart, vstop;
	u8 dma, fetch, armed, wb;     /* data lines running; POS/CTL fetch due; armed; bytes per data word */
	u8 a[8], b[8];                /* SPRxDATA, SPRxDATB (the first wb bytes) */
	u16 n, t;                     /* the sprite's number; beam position of its last move within the line (spr_cut), 0: none;
	                               * a piece: how far it shows before the sprite's next start, 35 ns units, 0: whole */
};
/* the eight sprites, then the line's pieces (spr_cut); a mask of what a line shows has a bit for each sprite,
 * and bit 8 for the pieces, spr_pn of them */
#define S ((struct spr *)(void *)spr_ent)
static int fwb;                       /* bytes per DMA data word (FMODE bits 3-2) from the copper's last FMODE on */
u8 spr_arm;                           /* chip.c: sprites armed by CPU writes (bit n = sprite n) */
u32 *spr_ent;                         /* S and behind it cxw (Collisions on demand): in exec memory, with spr_sv */
typedef char spr_ent_size[sizeof(struct spr) * SPR_NP + CX_N * 16 == SPR_ENT * 4 ? 1 : -1];
u8 *spr_cq;                           /* the lines kept (Collisions on demand), spr_cqm bytes (vecs.c rnd_alloc) */
int spr_cqm;
static int spr_np = 8, spr_pn;        /* entries in use while a line's moves are gone through; the line's pieces */
#define SPR_ALL(s, m) for (s = S; s < &S[(m) >> 8 ? 8 + spr_pn : 8]; s++) if (s >= &S[8] || (m) >> (s - S) & 1)      /* each entry of the mask m */
/* the pairs' attach bits as they change within the line (spr_cut) */
struct spr_at spr_at[SPR_AT];
int spr_atn;
u16 spr_atm;
u16 spr_clx;                          /* collisions found in the frame being rendered */
u16 *spr_clxp = &spr_clx;
u16 *spr_sv;                          /* MAXW + 64 per playfield pixel: the sprite in front (spr_pixels, spr_ecs_shres), 0 between
                                       * calls; in exec memory (vecs.c rnd_alloc: struct rtab sv), set before the first */
/* the chip RAM pages the DMA read in the frame (vecs.c "Idle frames": a frame whose pages nobody wrote since shows the
 * same sprites); spr_frame starts the list */
u16 spr_pg[SPR_PGN];
int spr_pgn;
int spr_cqn;                          /* Collisions on demand (below): bytes of spr_cq used; 0: no line waits for CLXDAT */
u8 clx_rd;                            /* the program has read CLXDAT (chip.c) since the last takeover or return (vbr.c rec_take) */
u8 spr_cqp;                           /* a line in spr_cq has planes enabled in CLXCON */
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
/* a word written to SPRxDATA or SPRxDATB (d) */
static __attribute__((noinline, optimize("Os"))) void spr_put(struct spr *s, u8 *d, u32 v)
{
	((u32 *)(void *)d)[0] = ((u32 *)(void *)d)[1] = v << 16 | v;
	s->wb = (u8)fwb;
}
/* frame start: the registers as the CPU left them (r = the custom cells) */
void spr_frame(const u16 *r, u32 arm)
{
	int n, i;
	spr_dnx = 0;
	spr_fmode(r[0x1FC >> 1]);
	i = chip_ecs ? r[0x1DC >> 1] : chip_ntsc ? 0 : 0x0020;                /* BEAMCON0, as vecs.c beam_set */
	vbe = i & 0x1000 ? r[0x1CE >> 1] & 0x7FF : i & 0x0020 ? 25 : 20;
	spr_clx = 0; late_m = 0;
	spr_pgn = 0;
	spr_cqn = spr_cqp = 0;                /* the last frame's kept lines: not read, dropped (Collisions on demand) */
	for (n = 0; n < 8; n++) {
		struct spr *s = &S[n];
		u16 da = r[(0x144 >> 1) + 4 * n], db = r[(0x146 >> 1) + 4 * n];
		s->pt = (((u32)r[(0x120 >> 1) + 2 * n] << 16) | r[(0x122 >> 1) + 2 * n]) & chip_mask;
		s->pos = r[(0x140 >> 1) + 4 * n]; s->ctl = r[(0x142 >> 1) + 4 * n];
		ctlpos(s);
		s->dma = 0; s->fetch = 0; s->armed = (u8)((arm >> n) & 1); s->n = (u16)n; lpg[n] = ~0u;
		spr_put(s, s->a, da); spr_put(s, s->b, db);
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
	spr_put(s, reg & 2 ? s->b : s->a, v);
	if (!(reg & 2)) s->armed = 1;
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
static __attribute__((noinline, optimize("Os"))) void spr_piece(struct spr *s, int t)      /* sprite s as it stands, when the beam met it before t */
{
	int h = spr_h(s);
	if (s->armed && h >= s->t && h < t && spr_np < SPR_NP) {
		struct spr *const e = &S[spr_np];
		const u32 *q = (const u32 *)(void *)s;
		u32 *d;
		spr_over(s);
		spr_np++;
		for (d = (u32 *)(void *)e; d < (u32 *)(void *)(e + 1); ) *d++ = *q++;
		e->t = 0;
		e->ctl = (u16)((s->ctl & ~0x80) | (S[s->n | 1].ctl & 0x80));      /* the pair attached or not: both pieces have it */
	}
	s->t = (u16)t;
}
__attribute__((optimize("Os"))) void spr_cut(u16 reg, u16 v, int p)
{
	struct spr *s = &S[(reg >> 3) & 7];
	int k = 0, i;
	if ((reg & 0xE) == 0xA && (s->ctl ^ v) & 0x80) { spr_piece(s - 1, p + 2); k = 1; }     /* the pair's attach bit moved: the even sprite as well */
	spr_piece(s, p + 2 - (s->armed && (reg & 4)));
	if (k) for (i = 0; i < 4; i++) k |= (S[2 * i + 1].ctl & 0x80) ? 2 << i : 0;
	spr_move(reg, v);
	if (!k) return;
	if (!spr_atn) spr_atm = (u16)(k >> 1);
	if (spr_atn < SPR_AT) spr_atn++;
	spr_at[spr_atn - 1].p = (s16)p; spr_at[spr_atn - 1].m = (u16)(k >> 1 ^ 1 << (s->n >> 1));
}
/* a move within the line of SPRxCTL that changes its pair's attach bit */
__attribute__((optimize("Os"))) int spr_attd(u16 reg, u16 v) { return (reg & 0xE) == 0xA && ((S[(reg >> 3) & 7].ctl ^ v) & 0x80); }
/* the pairs' attach bits: m */
__attribute__((optimize("Os"))) void spr_attach(int m)
{
	struct spr *s;
	for (s = &S[1]; s < &S[8 + spr_pn]; s++) if (s >= &S[8] || (s->n & 1)) s->ctl = (u16)((s->ctl & ~0x80) | (m >> (s->n >> 1) & 1) << 7);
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
	spr_pn = spr_np - 8; spr_np = 8;
	return m | (spr_pn != 0) << 8;
}

/* sprite DMA of line y for the sprites below on (DMACON, the bitplane fetch: vecs.c vecs_render). Returns the armed sprites (bit n)
 * but those with both data words 0: they show nothing and meet nothing, and a program that clears the registers by SPRxDATA
 * leaves all eight armed on every line (Ghouls 'n Ghosts, started by WHDLoad, ran at about a third of its speed) */
int spr_dma(int y, int on)
{
	int n, i, m = 0, nx = 0x7FFF;
	if (y < spr_dnx && on == spr_don) return spr_dm;
	for (n = 0; n < 8; n++) {
		struct spr *s = &S[n];
		const int o = n < on;
		if (o && y > vbe && s->dma && y != s->vstop && !sdb && fwb != 2 && (s->pt ^ lpg[n] << 12) + 2 * (u32)fwb <= 0x1000) {
			/* one that goes on, within the page of its last read */
			const volatile u32 *p = (const volatile u32 *)s->pt;
			u32 *a = (u32 *)(void *)s->a, *b = (u32 *)(void *)s->b;
			*a = *p++;
			if (fwb == 8) a[1] = *p++;
			*b = *p++;
			if (fwb == 8) b[1] = *p++;
			s->wb = (u8)fwb; s->armed = 1; s->fetch = 0;
			s->pt = (u32)p & chip_mask;
			m |= 1 << n; nx = y + 1;
			continue;
		}
		if (y >= vbe) {
			if (y == s->vstart) s->dma = 1;
			if (y == s->vstop || y == vbe) { s->dma = 0; s->fetch = 1; }
			if (o) {
				const volatile u8 *p = (const volatile u8 *)s->pt;
				int rep = sdb && s->dma && (s->pos & 0x80) && ((y ^ s->vstart) & 1);   /* doubled: the line before again */
				if ((s->dma && !rep) || s->fetch) {                       /* the pages of the bytes read (2 x fwb at most) */
					u32 e = s->pt + 2 * (u32)fwb - 1;
					if ((s->pt >> 12) != lpg[n] || (e >> 12) != lpg[n]) pg_read(&lpg[n], s->pt, e);
				}
				if (rep) ;
				else if (s->dma) {
					if (fwb == 2) { *(u16 *)(void *)s->a = *(const volatile u16 *)p; *(u16 *)(void *)s->b = *(const volatile u16 *)(p + 2); }
					else for (i = 0; i < fwb; i += 4) {
						*(u32 *)(void *)(s->a + i) = *(const volatile u32 *)(p + i);
						*(u32 *)(void *)(s->b + i) = *(const volatile u32 *)(p + fwb + i);
					}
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
		if (s->armed) {
			const u32 *q = (const u32 *)(const void *)s->a;
			if (s->wb == 2 ? (q[0] | q[2]) >> 16 : q[0] | q[1] | q[2] | q[3]) m |= 1 << n;
		}
		/* the next line where this sprite's state can change */
		if (y < vbe) nx = vbe;
		else if (o && s->dma) nx = y + 1;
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
	if (sdb) a &= 0x3FF;
	a -= x0;
	if (sdb && a + s->wb * 8 * pw <= 0) a += 0x400;
	return a;
}

/* signature of what the armed sprites (mask m) show on this line, for the renderer's redraw choice; spr_fr: their SPRxCTL ORed */
u8 spr_fr;
u32 spr_sig(int m)
{
	u32 h = 2166136261u;
	int i;
	const struct spr *s;
	spr_fr = 0;
	SPR_ALL(s, m) {
		spr_fr |= (u8)s->ctl;
		h = sig_add(h, ((u32)s->n << 28) ^ ((u32)s->pos << 8) ^ (s->ctl & 0xFF) ^ ((u32)s->wb << 24) ^ ((u32)s->t << 12));
		if (s->wb == 2) h = sig_add(h, ((u32)*(const u16 *)(const void *)s->a << 16) | *(const u16 *)(const void *)s->b);
		else for (i = 0; i < s->wb; i += 4) h = sig_add(sig_add(h, *(const u32 *)(const void *)(s->a + i)), *(const u32 *)(const void *)(s->b + i));
	}
	return h;
}

/* The sprite pixels of one line. L: the line's playfield pixels as fetched (plane n = bit n - 1),
 * XORed with bplam (AGA BPLCON4 BPLAM; 0 for dual playfield); w pixels from L[0]; [g0, g1) = the
 * display window's closed part within them (vecs.c vecs_render: a window whose stop lies at or below
 * its start), where no sprite pixel is shown, as outside [0, w) (HRM "Sprite Hardware",
 * "Horizontal Position": a sprite outside the display window is clipped; WinUAE drawing.cpp
 * do_hstop_ecs/do_hstrt_ecs sprites_hidden); x0 = sprite
 * horizontal coordinate of L[0] in 35 ns units (DIW start x 4 + pixels cut at the left); res =
 * playfield resolution (0 lores, 1 hires, 2 super-hires); pw = sprite pixel width in 35 ns units
 * (BPLCON3 SPRES); con2, con4 = BPLCON2, BPLCON4 of the line; dpf = dual playfield. Writes the visible sprite pixels to px[] (position)
 * and pc[] (colour register), returns their number (at most max). */
int spr_pixels(int m, const u8 *L, int w, int g0, int g1, int x0, int res, int pw, u16 con2, u16 con4,
               int dpf, u8 bplam, u16 *px, u8 *pc, int max)
{
	u16 *const sv = spr_sv;
	int n, k, xmin = MAXW, xmax = -1, us = 2 - res, unit = 1 << us, cnt = 0;
	int p1 = con2 & 7, p2 = (con2 >> 3) & 7, pf2pri = (con2 & 0x40) != 0;
	u32 hid;
	spr_wx = x0;
	if (!chip_aga) con4 = 0x11;
	if (p1 > 4) p1 = 4;
	if (p2 > 4) p2 = 4;
	/* from the last sprite to the first, so that the one in front is left in sv: its number + 1 and its colour register;
	 * an attached pair's two add their bits. Each from its last pixel to its first: of several in one playfield pixel
	 * the first one's colour stays; of an attached pair the first with a bit of either */
	for (n = 7; n >= 0; n--) {
		int i = m >> 8 ? 7 + spr_pn : n;
		for (; i >= 0; i = i > 8 ? i - 1 : i == n ? -1 : n) {
			const struct spr *s = &S[i];
			const int att = (i < 8 ? S[n | 1].ctl : s->ctl) & 0x80, sc = att && (n & 1) ? 2 : 0;
			const u32 base = ((u32)n + 1) << 8 | ((att || (n & 1) ? (con4 & 15u) << 4 : con4 & 0xF0u) + (u32)(att ? 0 : 2 * (n & 6)));
			int a, b, by, end;
			if ((i < 8 && !((m >> i) & 1)) || s->n != n) continue;
			a = spr_x(s, n, x0, pw);
			end = s->t ? a + s->t : 0x7FFF;                  /* cut off where the sprite was placed anew */
			by = s->wb; a += by * 8 * pw;
			while (--by >= 0) {
				u32 d0 = s->a[by], d1 = s->b[by];
				int lo, hi;
				a -= 8 * pw;
				lo = a >> us; hi = (a + 8 * pw - 1) >> us;
				if (!(d0 | d1) || hi < 0 || lo >= w) continue;
				if (lo < xmin) xmin = lo;
				if (hi > xmax) xmax = hi;
				if (pw == unit && lo >= 0 && hi < w && !(a & (unit - 1)) && (!att || sc) && a + 8 * pw <= end) {      /* a pixel each, whole */
					u16 *q = sv + lo;
					d1 <<= 1;
					for (; d0 | d1; d0 = d0 << 1 & 0xFF, d1 = d1 << 1 & 0x1FF, q++) {
						u32 v = (d0 >> 7) | (d1 >> 7 & 2);
						if (v) *q = (u16)(base + (v << sc));
					}
					continue;
				}
				for (b = 7; b >= 0; b--, d0 >>= 1, d1 >>= 1) {
					u32 v = (d0 & 1) | (d1 & 1) << 1;
					int x = a + b * pw;
					const int k = sc + (att && pw < unit && unit == 2 ? (x & 1) * 12 : 0);      /* the pair's second pixel in one of the playfield's: bits 15-12 */
					hi = x + pw; if (hi > end) hi = end;
					if (!v || hi <= 0 || hi <= x) continue;
					hi = (hi - 1) >> us;
					if (hi >= w) hi = w - 1;
					for (x = x < 0 ? 0 : x >> us; x <= hi; x++) {
						u32 o = sv[x];
						/* the pair's bits here: the other sprite's stay */
						sv[x] = (u16)(att && o && (((o >> 8 & 15) - 1) ^ (u32)n) < 2 ? (o & ~(3u << k)) | v << k : base + (v << k));
					}
				}
			}
		}
	}
	if (xmin < 0) xmin = 0;
	if (xmax >= w) xmax = w - 1;
	hid = ((u32)p2 * 2 + 1) << 8;                         /* a sprite behind the playfield, from here on */
	for (k = xmin; k <= xmax; k++) {
		u32 v = sv[k];
		u8 ap;
		if (!v) continue;
		sv[k] = 0;
		if (k < g1 && k >= g0) continue;                 /* the window's closed part */
		if (!(v & 15)) v |= v >> 12;                     /* the pair's first pixel shows nothing */
		v &= 0xFFF;
		ap = (u8)(L[k] ^ bplam);
		if (ap) {
			if (dpf) {                               /* the playfield shown here */
				int f1 = (ap & 0x55) != 0, f2 = (ap & 0xAA) != 0;
				hid = ((u32)(pf2pri ? (f2 ? p2 : p1) : (f1 ? p1 : p2)) * 2 + 1) << 8;
			}
			if (v >= hid) continue;
		}
		if (cnt < max) { px[cnt] = (u16)k; pc[cnt] = (u8)v; cnt++; }
	}
	return cnt;
}

/* CLXDAT bit 0, even with odd bitplanes, of an ECS Denise super-hires line with sprites and planes enabled in CLXCON, after
 * the sprites have cleared its pixels: the first pixel of each lores pixel counts (WinUAE drawing.cpp
 * denise_ecsshres_pixel). Every other line's: cx_work. */
__attribute__((optimize("Os"))) void spr_bplcol(const u8 *L, int w, u16 clx)
{
	u8 en = (u8)((clx >> 6) & 63), mv = (u8)(clx & 63 & en);
	int k;
	for (k = 0; k < w; k += 4) if ((L[k] & en) == mv) { *spr_clxp |= 1; return; }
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
 *   Collisions: the sprites of the first half against p0 (before it is cleared): cx_work, before this.
 * L: the line's playfield pixels (0-3), cleared here as above; w pixels (a multiple of 4) from L[0], a lores pixel
 * boundary; g0, g1, x0, con2, px, pc, max as spr_pixels (a half of a lores pixel is in the
 * window's closed part [g0, g1) by its first pixel). Returns the number of sprite pixels. */
int spr_ecs_shres(int m, u8 *L, int w, int g0, int g1, int x0, u16 con2, u16 *px, u8 *pc, int max)
{
	u16 *const sv = spr_sv;
	int n, k, hmin = MAXW, hmax = -1, nh = w >> 1, cnt = 0, p2 = (con2 >> 3) & 7;
	u8 vis = (u8)(p2 >= 2 ? 0xFF : p2 ? 0x0F : 0);
	int att0 = (S[1].ctl & 0x80) != 0, att1 = (S[3].ctl & 0x80) != 0;
	const struct spr *s;
	SPR_ALL(s, m) {
		int h, b, bits, end, hw = (n = s->n) < 4 ? 1 : 2;           /* halves of a lores pixel per sprite pixel */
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
		u8 *p = L + 4 * k, q[4], f[4], h0, h1, a0 = 0, a1 = 0;
		int j;
		if (!(s0 | s1)) continue;
		sv[2 * k] = sv[2 * k + 1] = 0;
		if (4 * k >= g0 && 4 * k < g1) s0 = 0;          /* the window's closed part */
		if (4 * k + 2 >= g0 && 4 * k + 2 < g1) s1 = 0;
		if (!(s0 | s1)) continue;
		for (j = 0; j < 4; j++) {
			u8 v = (u8)(j < 2 ? s0 : s1);
			f[j] = p[j] & 3;
			if (f[j]) v &= vis;
			if (v & 0x0F) { q[j] = v & 0x0F; if (att0) { if (j < 2) a0 = 1; else a1 = 1; } }
			else { q[j] = v >> 4; if (v && att1) { if (j < 2) a0 = 1; else a1 = 1; } }
		}
		p[0] = p[1] = 0; if (s1) p[2] = p[3] = 0;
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

/* Collisions on demand. No pixel is gone through for CLXDAT while the frame is rendered: vecs_render keeps each shown line
 * that can add to it here (spr_later), drawn or not: the sprites that take part (the even ones, the odd ones that CLXCON
 * ENSPx enables) with a pixel set, and with planes enabled in CLXCON where those planes' bits lie. The program's
 * first read of CLXDAT after the render works them out (spr_late, from chip.c's trap of a read of the custom page, and
 * savestate.c before it saves the cells) and adds them to the cell; what nobody reads before the next render costs no
 * more (spr_frame drops it). The planes are read then, as they stand. A program that has read CLXDAT once since
 * the takeover (clx_rd) may read it again after it has drawn over them: from then on lines with planes enabled are worked
 * out at the end of each render (vecs_render); lines without need no plane and go on waiting. From then on, too, each kept line
 * has its place (y, and n lines alike without sprites) and the chips' module, if it is there, takes over for spr_late:
 * cx_work puts what it finds where spr_clxp points, the word of the line.
 * Worked out (cx_work) by words of 32 cells (a cell: a playfield pixel, in ECS super-hires with sprites a lores pixel by its
 * first half): a word of each sprite group's pixels, one of where the even planes match and one of where the odd planes
 * do; two that meet are an AND. A line whose sprites can add nothing to what is found is left out.
 * From the line's pixels at once (px) instead of its planes: ECS super-hires with sprites and planes enabled, and with
 * clx_rd a line whose planes a c2p copy stands for (vecs.c c2p_at): before the first read such planes count as they are.
 * A line that finds no room left in spr_cq has the kept ones worked out first. */
/* a kept line is a struct cx (chips/chips.h) */
struct cxs { u16 pos, ctl, n, wb; };      /* n: with struct spr t << 3; then wb bytes of SPRxDATA | SPRxDATB, to whole longs */
#define CX_SDB 0x10                       /* FMODE SSCAN2 */
#define CX_EV0 0x20                       /* an even, odd plane that is not shown is to be 1: no match */
#define CX_OD0 0x40
#define cxw ((u32 *)&S[SPR_NP])           /* CX_N rows of a word per sprite group, 0 between calls */

/* the CLXDAT bits of 32 cells: g the sprite groups, ev, od where the even planes match, and the odd ones */
static __attribute__((noinline, optimize("Os"))) u16 cx_bits(const u32 *g, u32 ev, u32 od)
{
	int i, j;
	u16 c = 0, pr = 0x0200;
	for (i = 0; i < 4; i++) {
		if (g[i] & ev) c |= (u16)(0x20 << i);
		if (g[i] & od) c |= (u16)(2 << i);
		for (j = i + 1; j < 4; j++, pr <<= 1) if (g[i] & g[j]) c |= pr;
	}
	return c;
}
/* the cells [a, b) among the 32 from s on */
static __attribute__((noinline, optimize("Os"))) u32 cx_rng(int s, int a, int b)
{
	u32 m;
	a -= s; b -= s;
	if (a < 0) a = 0;
	if (a >= b || a > 31) return 0;
	m = ~0u >> a;
	if (b < 32) m &= ~(~0u >> b);
	return m;
}
/* the sprites of a record into cxw; *lo, *hi: the rows touched, from row 8 = cell 0 */
static __attribute__((noinline, optimize("Os"))) void cx_spr(const struct cx *q, const struct cxs *e, int W, int *lo, int *hi)
{
	int i, b, eshr = q->fl & CX_ES, us = eshr ? 1 : 2 - q->res, sd = sdb;
	sdb = q->fl & CX_SDB;
	for (i = q->ns; i; i--) {
		int st = q->pw, a, bits = e->wb * 8, x, y, n = e->n & 7, end = e->n >> 3;
		const u8 *d = (const u8 *)(e + 1);
		struct spr t;
		u32 *g = cxw + 32 + (n >> 1);
		t.pos = e->pos; t.ctl = e->ctl; t.wb = (u8)e->wb;
		if (eshr) { a = ((((((t.pos & 0xFF) << 1) | (t.ctl & 1)) << 2) - q->x0) >> 1) + (n < 4 && (t.ctl & 0x10) ? 1 : 0); st = n < 4 ? 1 : 2; end >>= 1; }   /* halves */
		else a = spr_x(&t, n, q->x0, st);
		end = end ? a + end : 0x7FFF;
		e = (const struct cxs *)(const void *)(d + ((e->wb + 3) & ~3));
		if (a + bits * st <= 0 || a >> us >= W) continue;
		x = a >> us >> 5; y = ((a + bits * st) >> us >> 5) + 1;
		if (x < *lo) *lo = x;
		if (y > *hi) *hi = y;
		if (!eshr && st >> us && a + bits * st <= end) {                 /* a sprite pixel is one cell, or 2 or 4: by bytes */
			int n = (st >> us) * 8, k, two = a & ((1 << us) - 1);
			for (b = a >> us; bits; bits -= 8, b += n) {
				u32 v = *d++;
				if (!v) continue;
				for (k = n; k > 8; k >>= 1) {
					v = (v | v << 8) & 0x00FF00FF; v = (v | v << 4) & 0x0F0F0F0F;
					v = (v | v << 2) & 0x33333333; v = (v | v << 1) & 0x55555555; v |= v << 1;
				}
				v <<= 32 - n;
				for (k = b; ; k++) {                 /* between two cells: one more to the right */
					u32 *c = g + 4 * (k >> 5);
					c[0] |= v >> (k & 31);
					if (k & 31) c[4] |= v << (32 - (k & 31));
					if (!two || k != b) break;
				}
			}
			continue;
		}
		for (b = 0; b < bits; b++, a += st) {
			if (!((d[b >> 3] << (b & 7)) & 0x80)) continue;
			y = a + st; if (y > end) y = end;
			if (y <= a) break;
			for (x = (a + (eshr != 0)) >> us, y = (y - 1) >> us; x <= y; x++) g[4 * (x >> 5)] |= 0x80000000u >> (x & 31);
		}
	}
	sdb = sd;
}
/* a record's collisions added to *spr_clxp */
__attribute__((noinline, optimize("Os"))) void cx_work(const struct cx *q)
{
	u16 *const clx = spr_clxp;
	const u32 *const pp = (const u32 *)(const void *)(q + 1);
	const struct cxs *const e = (const struct cxs *)(const void *)(pp + q->np), *t = e;
	int i, k, s, lo = 9999, hi = -9999, es = q->ns ? q->fl & CX_ES : 0, sh = es ? 2 : 0, W = q->w >> sh, r = es ? 3 : 0;
	int b0 = q->fl & CX_B0;
	u32 g[4], any;
	g[0] = g[1] = g[2] = g[3] = 0;
	for (i = q->ns; i; i--) { g[(t->n & 7) >> 1] = 1; t = (const struct cxs *)(const void *)((const u8 *)(t + 1) + ((t->wb + 3) & ~3)); }
	if (cx_bits(g, 1, 1) & ~*clx) cx_spr(q, e, W, &lo, &hi);
	for (i = 0, s = 0; s < W; i++, s += 32) {
		u32 *c = cxw + 32 + 4 * i, m, cm, ev, od;
		if (*clx & 1) b0 = 0;
		any = i >= lo && i <= hi ? c[0] | c[1] | c[2] | c[3] : 0;
		if (!any && !b0) { if (i > hi) break; continue; }
		m = cx_rng(s, 0, W);
		cm = cx_rng(s, (q->g0 + r) >> sh, (q->g1 + r) >> sh);       /* the window's closed part */
		ev = q->fl & CX_EV0 ? 0 : ~0u; od = q->fl & CX_OD0 ? 0 : ~0u;
		if (q->px) {
			const u8 *p = q->px + (s << sh);
			for (k = 0; k < 32; k++, p += 1 << sh) {
				u32 z = 0x80000000u >> k;
				u8 v;
				if (!(m & z)) break;
				v = (u8)(((cm & z ? 0 : *p ^ q->am) & q->en) ^ q->mv);
				if (v & 0xAA) ev &= ~z;
				if (v & 0x55) od &= ~z;
			}
		} else if (q->np) {
			const u32 *p = pp;
			u32 pm = cx_rng(s, q->a, q->b) & ~cm;
			for (k = 0; k < 8; k++) {
				u32 v = 0;
				int f, h, x;
				if (!((q->en >> k) & 1)) continue;
				f = x = s + (k & 1 ? q->o2 : q->o1); h = f + 32;
				if (f < 0) f = 0;
				if (h > q->lim) h = q->lim;
				if (f < h) {
					__asm__("bfextu (%1){%2:%3},%0" : "=d"(v) : "a"(*p), "d"(f), "d"(h - f) : "memory");
					v <<= x + 32 - h;
				}
				p++;
				v &= pm;
				if (!((q->mv >> k) & 1)) v = ~v;
				if (k & 1) ev &= v; else od &= v;
			}
		}
		if (b0 && (ev & od & m & (q->fl & CX_ES ? 0x88888888u : ~0u))) *clx |= 1;
		if (any) {
			m &= ~cm;
			for (k = 0; k < 4; k++) g[k] = c[k] & m;
			*clx |= cx_bits(g, ev, q->fl & CX_DPF ? od : ev & od);
		}
	}
	for (i = lo; i <= hi; i++) for (k = 0; k < 4; k++) cxw[32 + 4 * i + k] = 0;
}
/* a line kept for CLXDAT: the sprites m, w to pw as spr_pixels; clx: CLXCON, CLXCON2; fl: CX_ES ECS super-hires, CX_DPF dual
 * playfield, CX_B0 bit 0 looked for; px, am: the line's pixels, XORed with am: worked out now; else 0 and the planes: their
 * pointers, how many, and a to lim as struct cx. The record, if it is of planes alone, else 0 */
__attribute__((optimize("Os"))) struct cx *spr_later(int m, int w, int g0, int g1, int x0, int res, int pw, u32 clx, int fl, const u8 *px, u8 am,
                                               const u32 *pt, int planes, int a, int b, int o1, int o2, int lim, int y)
{
	struct cx *q;
	u32 *z;
	const struct spr *s;
	int k, x;
	u8 en = (u8)((clx >> 22) & 63), mv = (u8)((clx >> 16) & 63);
	if (spr_cqn > spr_cqm - CX_MAX) spr_late();
	q = (struct cx *)(void *)(spr_cq + spr_cqn);
	z = (u32 *)(void *)(q + 1);
	if (chip_aga) { en |= (u8)(clx & 0xC0); mv |= (u8)((clx & 3) << 6); }
	mv &= en;
	if (sdb) fl |= CX_SDB;
	if (!px) {
		for (k = 0; k < 8; k++) {
			if (!((en >> k) & 1)) continue;
			if (k < planes) *z++ = pt[k] & chip_mask;
			else { en &= (u8)~(1 << k); if ((mv >> k) & 1) fl |= k & 1 ? CX_EV0 : CX_OD0; }
		}
	}
	q->np = (u8)(z - (u32 *)(void *)(q + 1));
	q->ns = 0;
	x = (int)(clx >> 28);                                 /* ENSP7, 5, 3, 1 */
	SPR_ALL(s, m) {
		const u32 *sa = (const u32 *)(const void *)s->a, *sb = (const u32 *)(const void *)s->b;
		u32 v;
		if ((s->n & 1) && !((x >> (s->n >> 1)) & 1)) continue;
		if (s->wb == 2) { v = z[2] = (*sa | *sb) & 0xFFFF0000u; }
		else { v = z[2] = *sa | *sb; if (s->wb == 8) v |= z[3] = sa[1] | sb[1]; }
		if (!v) continue;
		((struct cxs *)(void *)z)->pos = s->pos; ((struct cxs *)(void *)z)->ctl = s->ctl;
		((struct cxs *)(void *)z)->n = (u16)(s->n | s->t << 3); ((struct cxs *)(void *)z)->wb = s->wb;
		z += s->wb == 8 ? 4 : 3;
		q->ns++;
	}
	if (!q->ns && !(fl & CX_B0)) return 0;
	q->fl = (u8)fl; q->en = en; q->mv = mv; q->am = am; q->px = px;
	q->x0 = (s16)x0; q->w = (s16)w; q->g0 = (s16)g0; q->g1 = (s16)g1; q->res = (u8)res; q->pw = (u8)pw;
	q->a = (s16)a; q->b = (s16)b; q->o1 = (s16)o1; q->o2 = (s16)o2; q->lim = (s16)lim; q->y = (s16)y; q->n = 1;
	q->len = (u16)((u8 *)z - (u8 *)q);
	if (px) { cx_work(q); return 0; }
	spr_cqn += q->len;
	if (q->np) spr_cqp = 1;
	return q->ns ? 0 : q;
}

/* the kept lines' collisions added to spr_clx and the CLXDAT cell (spr_cqn 0 after) */
__attribute__((optimize("Os"))) void spr_late(void)
{
	const u8 *q = spr_cq, *e = q + spr_cqn;
	if (clx_rd && co) { co->cx_pin(); return; }
	spr_cqn = spr_cqp = 0;
	for (; q < e; q += ((const struct cx *)(const void *)q)->len) cx_work((const struct cx *)(const void *)q);
	CW(0x00E) = (u16)(spr_clx | 0x8000);
}
