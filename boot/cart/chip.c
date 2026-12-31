/* aos68kmac: custom-chip access trap (docs/cartridge.md "Principles", shadow page) and virtual blitter.
 *
 * The custom registers live in RAM cells at $DFF000 (exec and graphics read and write them there).
 * With the 68040 MMU on, the page $DFF000-$DFFFFF is invalid: a read raises an access error that
 * brings the beam position up to date (beam_live) and lets the instruction read the cells once, and
 * every write raises an access error (vector 2, format $7 frame). For a write the handler completes
 * the pending write-backs (M68040 UM 8.4.6: "the exception handler must complete the pending
 * write-backs"; WB1D memory-aligned, WB2D/WB3D register-aligned, Table 8-5) through custom_write(),
 * which gives the registers their hardware meaning:
 *   INTENA/INTREQ/DMACON/ADKCON set/clear (bit 15) -> INTENAR/INTREQR/DMACONR/ADKCONR cells,
 *   BLTSIZE -> run the blit now; BLTSIZV/BLTSIZH (ECS big blits: 15-bit height, 11-bit width, the
 *   BLTSIZH write starts the blit) the same when an ECS or AGA Agnus is presented (chip_ecs), and
 *   BLTCON0L ($05B, the minterm byte graphics' text blits write per plane),
 *   COLORxx -> the 256-entry 24-bit palette (AGA bank/LOCT rule), which the renderer reads,
 *   SPRxCTL/SPRxDATA -> sprite x disarmed/armed (spr_arm, sprite.c).
 * The cartridge writes cells through a writable alias of the same physical page at $DFE000.
 * MOVEM to the page (SSW.CM) is let through once with the page writable and traced (vector 9),
 * then the changed cells are replayed through custom_write().
 *
 * 040 tables (M68040 UM section 3): the layout of ../memmap.h (chip RAM, fast RAM, the block at
 * $F00000, the register cells, empty pages on the zero page). The loader's boot tables run exec's
 * cold start; mmu_enable builds the full tables at $F57000-$F7EFFF (512 bytes per 32 MB touched,
 * 256 bytes per 256 KB touched: about 140 MB of RAM fit), with the write protection below, RAM in
 * copyback or write-through mode (CPU Caches, cache_mode), and switches to them; mmu_on also
 * switches the caches on as that setting says (CACR DE, IE). Mac I/O
 * ($40000000-$7FFFFFFF) and video ($80000000-$FFFFFFFF) go through DTT0/DTT1, noncachable
 * serialized. Pages with nothing behind them read the zero page and are write protected: a write
 * there is dropped (do_wb), or on qemu let through once onto the scratch page, traced.
 *
 * Blitter: the immediate-blit model of UAE: WinUAE blitter.cpp blitter_dofast/_desc (copy, shift,
 * masks, one-word-delayed D write, fill tables from build_blitfilltable) and the UAE 0.8 line
 * algorithm (single dot, octants, SIGN from BLTAPT, texture from BLTBDAT/BSH). Register offsets:
 * hardware/custom.i. */
#include "vecs.h"
#include "../chips/chips.h"
#include "../memmap.h"
#include "../move16.h"
#include "../vsprite.h"
#include "diag.h"
#include "../cd32/akiko.h"
#include "../chunky/chunky.h"
#include "../chips/chips.h"
#define MREC ((const struct mm_rec *)MM_REC_ADDR)

volatile u16 *cw = (volatile u16 *)0x00DFF000;
/* CIA pages: invalid like the custom page once the MMU is on; every write by Amiga code goes
 * through cia_write() (vecs.c) with the 8520's write semantics, every read through cia_rd_regs(). The cartridge reaches
 * the cells through writable aliases ($DFD000 = CIA-A page $BFE000, $DFC000 = CIA-B page $BFD000). In .data:
 * a ColdReboot (cart_state) starts again from the real addresses, with the MMU off. */
volatile u8 *ciaa_p = (volatile u8 *)0x00BFE001, *ciab_p = (volatile u8 *)0x00BFD000;
static volatile u32 *pte_ciaa, *pte_ciab, *pte_vbr;
static u32 cia_pte_v[2];                          /* the CIA pages' descriptors for a traced read: resident, write protected */
extern u8 cia_none_page[];                        /* link.ld: RAM behind $BFF000 (mmu_enable) */
/* The CD32's Akiko (cd32/akiko.c, docs/cartridge.md "Chip set CD32"): the module's operations, 0 while it is not loaded; ak_acc,
 * its access fault entry (cart.S acc_fault), only while the chip set is AGA or CD32, when its page is invalid, and a program
 * uses it; with another chip set the page is one with nothing behind it like its neighbours */
struct ak_ops *ak;
/* the Chunky module (chunky/chunky.c, docs/cartridge.md "Chip set Chunky"): sg its operations, 0 while it is not loaded, sg_p
 * the same only while the chip set is presented */
struct sg_ops *sg, *sg_p;
int (*ak_acc)(u32 *, u32);
volatile u32 *pte_ak;
extern u32 *const ak_hook[6];                     /* cart.S acc_fault */
u32 ciafaults_c;
u16 intena = 0x4004, intreq, adkcon;              /* INTEN + SOFTINT: what exec enabled before us */
u16 dmacon = 0x0200;                              /* DMAEN: exec sets it before us (KS 40.063 and 40.068 A1200 $F80722, A4000 $F80702 move.w #$8200,$96(a0)) */
u32 blits_c, wfaults_c, cmfaults_c, bigblits_c;    /* bigblits_c: blits started by BLTSIZH (ECS/AGA) */

/* Chip set presented to the OS: chip_set CS_OCS 0, CS_ECS 1, CS_AGA 2, CS_CD32 3 (AGA with Akiko, ak above), CS_CHUNKY 4 (AGA
 * with the chunky plane, sg above). The build gives the default
 * (make: AGA, -DCHIPSET_AGA; make ocs: OCS); the Early Startup Control's Hardware Options (HWINFO[17], bootcfg.h)
 * replaces it at run time through chip_select() in vecs_init, before graphics.library starts.
 * chip_aga: the AGA register semantics below and in the renderer (Lisa palette banks/LOCT, FMODE,
 * BPU3, BPLCON4, sprite SH0/SH1), so OCS and ECS treat writes to $10C/$1FC and BPU3 as those chip
 * sets do: not at all. chip_ecs: what ECS Agnus/Denise added and AGA kept (BLTCON0L, BLTSIZV/BLTSIZH
 * big blits, DIWHIGH, SHRES), set for ECS and AGA. */
#ifdef CHIPSET_AGA
int chip_set = 2, chip_aga = 1, chip_ecs = 1;
#else
int chip_set = 0, chip_aga = 0, chip_ecs = 0;
#endif
/* Agnus PAL (0) or NTSC (1) and the clocks it gives (vecs.c agnus_live): the colour clock in Hz, Paula's 16.16 step
 * times the period (vecs.h PAULA_K_PAL, PAULA_K_NTSC) */
u8 chip_ntsc;
u32 cclk_hz = 3546895, paula_k = PAULA_K_PAL;
COLD void chip_select(int set)
{
	chip_set = set;
	chip_aga = set >= 2;
	chip_ecs = set >= 1;
}

/* Palette: 256 x 24-bit RGB. COLORxx ($180 + 2n) under AGA writes entry BANK * 32 + n (BPLCON3 bits
 * 15-13); with LOCT (bit 9) clear the 12-bit value gives the high nibbles and is copied to the low
 * nibbles, with LOCT set it gives the low nibbles only; nothing is written while BPLCON2 RDRAM (bit 8)
 * is set (WinUAE custom.cpp COLOR_WRITE; AGA guide BPLCON3). OCS: 32 entries, 4 bits per gun.
 * Returns 1 when the entry changed. */
u32 aga_pal[256], pal_gen;
int aga_setcol(u32 *pal, u32 n, u16 v, u16 con3, u16 con2)
{
	u32 hi = ((u32)(v & 0xF00) << 12) | ((u32)(v & 0x0F0) << 8) | ((u32)(v & 0x00F) << 4), c;
	if (!chip_aga) c = hi | (hi >> 4);
	else {
		if (con2 & 0x0100) return 0;
		n += ((con3 >> 13) & 7) * 32;
		c = (con3 & 0x0200) ? (pal[n] & 0xF0F0F0) | (hi >> 4) : hi | (hi >> 4);
	}
	if (pal[n] == c) return 0;
	pal[n] = c;
	return 1;
}

static struct mm_tab mt;              /* the full tables (memmap.h) */
static u32 cells_phys, zero_phys;
u32 scratch_phys;                    /* custom chip cells, zero page, scratch page */
u32 mmu_mapped[MM_MAXX];              /* bytes the full tables map of each extent of the layout */
static volatile u32 *pte_custom;     /* page descriptor of $DFF000 */
extern void mmu_on(u32 srp, u32 urp, u32 tt0, u32 tt1);
extern int mm_full(struct mm_tab *t, const struct mm_rec *r, u32 *mapped, u32 ram);     /* vecs.c: the full tables */
extern void acc_fault(void), trace_hook(void), exc_hook(void), exc_hook2(void);
extern u32 acc_orig;

static u16 setclr(u16 old, u16 v) { return (v & 0x8000) ? (u16)(old | (v & 0x7fff)) : (u16)(old & ~v); }

/* ---------------- dirty ranges for the renderer (chip addresses written by the blitter) ---- */
#define MAXDR 32
volatile u32 dr_lo[MAXDR], dr_hi[MAXDR];
volatile int dr_n;
static void dirty_add(u32 lo, u32 hi)
{
	u16 s = sr_raise();
	if (lo > hi) { u32 t = lo; lo = hi; hi = t; }
	if (dr_n < MAXDR) { dr_lo[dr_n] = lo; dr_hi[dr_n] = hi; dr_n++; }
	else {
		if (lo < dr_lo[MAXDR - 1]) dr_lo[MAXDR - 1] = lo;
		if (hi > dr_hi[MAXDR - 1]) dr_hi[MAXDR - 1] = hi;
	}
	sr_restore(s);
}

/* ---------------- blitter ---------------- */
#define CHIP(a) ((a) & chip_mask)
#define RD16(a) (*(volatile u16 *)CHIP(a))
#define WR16(a, v) (*(volatile u16 *)CHIP(a) = (u16)(v))

static u8 filltab[256][4][2];

static u16 minterm(u16 a, u16 b, u16 c, u8 mt)
{
	u16 r = 0;
	if (mt & 0x80) r |= a & b & c;
	if (mt & 0x40) r |= a & b & ~c;
	if (mt & 0x20) r |= a & ~b & c;
	if (mt & 0x10) r |= a & ~b & ~c;
	if (mt & 0x08) r |= ~a & b & c;
	if (mt & 0x04) r |= ~a & b & ~c;
	if (mt & 0x02) r |= ~a & ~b & c;
	if (mt & 0x01) r |= ~a & ~b & ~c;
	return r;
}

static void build_filltab(void)
{
	u32 d, m, i;
	for (d = 0; d < 256; d++)
		for (i = 0; i < 4; i++) {
			int fc = (int)(i & 1);
			u32 data = d;
			for (m = 1; m != 0x100; m <<= 1) {
				u32 t = data;
				if (fc) { if (i & 2) data |= m; else data ^= m; }
				if (t & m) fc = !fc;
			}
			filltab[d][i][0] = (u8)data;
			filltab[d][i][1] = (u8)fc;
		}
}

/* serial.device (cart/devices/serial.c): the SCC receive FIFOs into the ring buffers; a blit's rows are moved at
 * IPL 7 here, and they are drained in its gaps, every 32 lines at least (3 characters last 0.5 ms at 57600 baud) */
extern void macser_rx(void) __attribute__((weak));
static void blit_gap(void);                            /* between two rows, each blt.mk + 1 (blit_start) */
#define GAP(rows) do { if (!((rows) & blt.mk)) blit_gap(); } while (0)

/* What a blit leaves besides D's memory: the pointer cells, BZERO and the dirty range (blit_copy sets them). */
struct bres { u32 apt, bpt, cpt, dpt, dlo, dhi; int zero, dirty; };

static __attribute__((noinline)) void blit_gen(u16 con0, u16 con1, int h, int w, struct bres *o)
{
	u32 apt = CRL(0x050), bpt = CRL(0x04C), cpt = CRL(0x048), dpt = CRL(0x054), dstp = 0;
	s16 amod = (s16)CR(0x064), bmod = (s16)CR(0x062), cmod = (s16)CR(0x060), dmod = (s16)CR(0x066);
	u16 afwm = CR(0x044), alwm = CR(0x046), adat = CR(0x074), bdat = CR(0x072), cdat = CR(0x070);
	int ash = con0 >> 12, bsh = con1 >> 12, desc = con1 & 2, fill = con1 & 0x18, ife = (con1 & 0x18) == 0x08 ? 2 : 0;    /* both: exclusive */
	int usea = con0 & 0x800, useb = con0 & 0x400, usec = con0 & 0x200, used = con0 & 0x100;
	int inc = desc ? -2 : 2, x, y, dodst = 0, zero = 1;
	u8 mt = (u8)con0;
	u16 aold = 0, bold = 0, ddat = 0;
	u16 bhold = desc ? (u16)(bdat << bsh) : (u16)(bdat >> bsh);
	o->dlo = CHIP(dpt);
	for (y = 0; y < h; y++) {
		int fc = (con1 >> 2) & 1;
		for (x = 0; x < w; x++) {
			u16 a, ah, d;
			if (usea) { a = RD16(apt); apt += inc; } else a = adat;
			if (x == 0) a &= afwm;
			if (x == w - 1) a &= alwm;
			ah = desc ? (u16)((((u32)a << 16) | aold) >> (16 - ash)) : (u16)((((u32)aold << 16) | a) >> ash);
			aold = a;
			if (useb) {
				u16 b = RD16(bpt); bpt += inc;
				bhold = desc ? (u16)((((u32)b << 16) | bold) >> (16 - bsh)) : (u16)((((u32)bold << 16) | b) >> bsh);
				bold = b;
			}
			if (usec) { cdat = RD16(cpt); cpt += inc; }
			if (dodst) WR16(dstp, ddat);
			d = minterm(ah, bhold, cdat, mt);
			if (fill) {
				int fc1 = filltab[d & 255][ife + fc][1];
				u16 lo = filltab[d & 255][ife + fc][0], hi = filltab[d >> 8][ife + fc1][0];
				fc = filltab[d >> 8][ife + fc1][1];
				d = (u16)(lo | (hi << 8));
			}
			if (d) zero = 0;
			ddat = d;
			if (used) { dodst = 1; dstp = dpt; dpt += inc; }
		}
		if (usea) apt += desc ? -amod : amod;
		if (useb) bpt += desc ? -bmod : bmod;
		if (usec) cpt += desc ? -cmod : cmod;
		if (used) dpt += desc ? -dmod : dmod;
		GAP(y + 1);
	}
	if (dodst) WR16(dstp, ddat);
	o->dirty = used != 0; o->dhi = CHIP(dstp) + 2;
	o->apt = apt; o->bpt = bpt; o->cpt = cpt; o->dpt = dpt; o->zero = zero;
}

/* Fast path for plain copies: D = A (minterm $F0, A on, no A shift, both A masks
 * $FFFF) or D = B (minterm $CC, B on, no B shift), D on, no line mode, no fill, ascending or descending, where
 * fast_plan's conditions hold (below). The other minterm's channels do not reach D: a channel that is on but unused only
 * moves its pointer (its reads change nothing). The rows in order, each by MOVE16 lines (boot/move16.h m16_copy: rows of
 * 48 bytes or more, source and D the same distance from a 16-byte line) or longs, upward, or downward when D's row
 * begins inside the source's. BZERO: the source rows are looked at until the first word that is not 0. The pointer
 * cells, BZERO, the dirty range and the gaps (GAP) as the general loop (blit_gen).
 * D-only blits (A, B and C off, D on: clears and fills; no line mode, no fill mode) take fill_plan and fill_run. */
struct fplan { u32 s, d, n, dl, dh; s32 sts, std; int h, down, fill, xl, xr; s32 x1, xw; u16 e[5], con0, con1; int w; };

/* extent of a channel's words relative to its first word: rows of w words st bytes apart */
static void ch_ext(s32 st, int h, int w, int desc, s32 *lo, s32 *hi)
{
	s32 r = (s32)(h - 1) * st, rw = 2 * (w - 1);
	*lo = (r < 0 ? r : 0) - (desc ? rw : 0);
	*hi = (r > 0 ? r : 0) + (desc ? 0 : rw);
}

/* Fast path for D-only blits: A, B and C off, D on, no line mode, no fill mode, the D
 * modulo not negative (rows apart: the order of the writes changes nothing), every D address in chip RAM with CHIP()
 * the identity and D not in page 0 (as fast_plan). The general loop's words are then fixed values: A is BLTADAT with
 * the first word's and last word's masks, shifted with the word before it (the last word of the row before for a
 * row's first word, 0 for the blit's first), B and C are held. So a row is: word 0 (row 0: e0, the others: er), word 1
 * (e1, three words or more), words 2 to w-2 (em), word w-1 (el, two words or more); the run of words equal to em
 * (xl words before it, xr after) goes by boot/move16.h m16_fill (rows of 48 bytes or more) or longs, blt.mk + 1 rows a call,
 * the others as words. BZERO from the values; the pointer cells, the dirty range and the gaps as the
 * general loop (A, B and C do not move). */
static __attribute__((noinline, optimize("Os"))) int fill_plan(u16 con0, u16 con1, int h, int w, struct fplan *p, struct bres *o)
{
	int desc = con1 & 2, bsh = con1 >> 12, sh = desc ? 16 - (con0 >> 12) : con0 >> 12, inc = desc ? -2 : 2, i;
	u16 adat = CR(0x074), bdat = CR(0x072), afwm = CR(0x044), alwm = CR(0x046), a0, al, a[5], ao[5];
	u16 b = desc ? (u16)(bdat << bsh) : (u16)(bdat >> bsh);
	u32 dp = CRL(0x054);
	s32 dmod = (s16)CR(0x066), std, dl, dh, d;
	if ((con1 & 0x19) || !(con0 & 0x100) || dmod < 0 || (dp & 1)) return 0;
	std = desc ? -(2 * w + dmod) : 2 * w + dmod;
	ch_ext(std, h, w, desc, &dl, &dh);
	d = (s32)(dp & chip_mask);
	if (d + dl < 0x1000 || (u32)(d + dh) + 2 > chip_mask + 2) return 0;
	a0 = adat & afwm; al = adat & alwm;
	if (w == 1) al = a0 &= alwm;
	/* e0, er, e1, el, em: each word's A and the A before it */
	a[0] = a0; ao[0] = 0; a[1] = a0; ao[1] = al; a[2] = adat; ao[2] = a0;
	a[3] = al; ao[3] = w == 2 ? a0 : adat; a[4] = w == 1 ? a0 : adat; ao[4] = w == 1 ? 0 : adat;
	for (i = 0; i < 5; i++) {
		u32 x = desc ? ((u32)a[i] << 16) | ao[i] : ((u32)ao[i] << 16) | a[i];
		p->e[i] = minterm((u16)(x >> sh), b, CR(0x070), (u8)con0);
	}
	p->xl = (w >= 3 && p->e[2] != p->e[4]) ? 2 : (p->e[0] != p->e[4] || (h > 1 && p->e[1] != p->e[4]));
	p->xr = w >= 2 && p->e[3] != p->e[4];
	p->fill = 1; p->h = h; p->std = std; p->d = (u32)d; p->x1 = inc; p->xw = (w - 1) * inc;
	p->n = 2 * (u32)(w - p->xl - p->xr);
	p->s = (u32)(d + (desc ? -2 * (w - 1 - p->xr) : 2 * p->xl));
	p->dl = (u32)(d + dl); p->dh = (u32)(d + dh) + 2;
	o->apt = CRL(0x050); o->bpt = CRL(0x04C); o->cpt = CRL(0x048); o->dpt = dp + (u32)(h * std);
	o->dirty = 1; o->dlo = CHIP(dp); o->dhi = CHIP(dp + (u32)((h - 1) * std + p->xw)) + 2;
	o->zero = !(p->e[0] | (h > 1 ? p->e[1] : 0) | (w >= 2 ? p->e[3] : 0) | (w >= 3 ? p->e[2] : 0) | (w >= 4 ? p->e[4] : 0));
	return 1;
}

/* Every other blit in longs (fast_plan, long_run): shifts, masks, any minterm, descending area fills. The stages are
 * the blitter's own, as Minimig-AGA_MiSTer 375e344 has them in Verilog, on 32 bits in place of 16:
 * - A and B shifted against the word before (rtl/agnus_blitter_barrelshifter.v), here by a rotate: r = the long rotated by
 *   the shift, the shifted long = r where m is 1, the r before it where m is 0, upward (right shift) and
 *   descending (left shift) alike. The first and last words of A are masked before the shift; the r before a
 *   row's first is the last of the row before (BLTAOLD, masked; 0 at the blit's start);
 * - the minterm (agnus_blitter_minterm.v) as the sum modulo 2 of its products: D = g0 ^ (A & g1), g = k0 ^ (B & k1) ^
 *   (C & (k2 ^ (B & k3))), each k a long of all zeros or ones; the cookie cut $CA from A, B, C has its own loop;
 * - the fill (agnus_blitter_fill.v) is a carry chain, carry[j] = carry[j-1] ^ in[j]: the exclusive or of all bits
 *   from bit 0 up to j, five shifts and exclusive ors for a long; inclusive: the result or the input.
 * The longs of a row go in the blit's direction. With an odd width the last one has a word that is not the blit's: it
 * is put back in D after the row (the blit runs at IPL 7), and the r carried on is turned by a word.
 * Taken, as the plain copies, only where the result is the general loop's, which writes D one word late (the read of
 * word k comes after the writes of words 0 to k-2):
 * - pointers even, every range in chip RAM with CHIP() the identity, a word to spare on both sides, D
 *   not in page 0 (write protected while VBR is 0: vbr.c vbr_guard_low);
 * - each channel read apart from D, or with D's modulo, not negative, and D behind it or the same in the blit's
 *   direction: the addresses run one way, and a word is read before the write that lands on it;
 * - no fill upward: the chain runs down the words there;
 * - 12 words or more, but for copies: below that the general loop is done before this one has begun. */
static __attribute__((noinline, optimize("Os"))) int long_chan(u32 ptr, s32 mod, int w, const struct fplan *p)
{
	int desc = p->down;
	s32 lo, hi, s = (s32)(ptr & chip_mask);
	if (ptr & 1) return 0;
	ch_ext(desc ? -(2 * w + mod) : 2 * w + mod, p->h, w, desc, &lo, &hi);
	if (s + lo < 2 || (u32)(s + hi) + 4 > chip_mask + 2) return 0;
	if ((u32)(s + hi) + 2 <= p->dl || (u32)(s + lo) >= p->dh) return 1;          /* apart */
	return mod == p->xw && mod >= 0 && (desc ? (u32)s <= p->d : (u32)s >= p->d);
}

static const u8 bl_ptr[4] = { 0x50, 0x4C, 0x48, 0x54 }, bl_mod[4] = { 0x64, 0x62, 0x60, 0x66 };   /* A, B, C, D */
static __attribute__((noinline, optimize("Os"))) int fast_plan(u16 con0, u16 con1, int h, int w, struct fplan *p, struct bres *o)
{
	const u8 *ptr = bl_ptr, *mod = bl_mod;
	int desc = con1 & 2, i;
	u32 dp = CRL(0x054);
	if (!(con0 & 0xE00) && fill_plan(con0, con1, h, w, p, o)) return 1;             /* D only */
	if ((con1 & 1) || ((con1 & 0x18) && !desc) || (w * h < 12 && (u8)con0 != 0xF0 && (u8)con0 != 0xCC)) return 0;
	p->fill = 2; p->con0 = con0; p->con1 = con1; p->h = h; p->w = w; p->down = desc;
	p->d = dp & chip_mask; p->xw = (s16)CR(0x066); p->dl = p->dh = 0;
	o->dirty = 0; o->dlo = CHIP(dp); o->dhi = 2;
	for (i = 3; i >= 0; i--) {
		s32 m = (s16)CR(mod[i]), st = 2 * w + m;
		u32 a = CRL(ptr[i]);
		if (con0 & (0x800 >> i)) {
			if (!long_chan(a, m, w, p)) return 0;
			if (i == 3) {
				s32 lo, hi;
				ch_ext(desc ? -st : st, h, w, desc, &lo, &hi);
				p->dl = p->d + (u32)lo; p->dh = p->d + (u32)hi + 2;
				if (p->dl < 0x1002) return 0;
				o->dirty = 1; o->dhi = CHIP(dp + (u32)((desc ? 1 - h : h - 1) * st + (w - 1) * (desc ? -2 : 2))) + 2;
			}
			a += (u32)((desc ? -h : h) * st);
		}
		(&o->apt)[i] = a;
	}
	if (!(con1 & 0x18) && (con0 & 0x100)) {
		i = (con0 & 0xF8FF) == 0x08F0 && CRL(0x044) == 0xFFFFFFFFu ? 0 : (con0 & 0x4FF) == 0x4CC && !(con1 >> 12) ? 1 : -1;
		if (i >= 0) {                                                            /* a copy of A or of B */
			s32 sm = (s16)CR(mod[i]), b = desc ? 2 * (w - 1) : 0;
			p->fill = 0; p->n = 2 * (u32)w;
			p->s = (CRL(ptr[i]) & chip_mask) - (u32)b; p->d -= (u32)b;
			p->sts = desc ? -(2 * w + sm) : 2 * w + sm; p->std = desc ? -(2 * w + p->xw) : 2 * w + p->xw;
			p->down = p->d > p->s && p->d < p->s + p->n;
			return 1;
		}
	}
	return w * h >= 12;
}

#define ROR32(v, n) __asm__("ror.l %1,%0" : "+d"(v) : "d"(n) : "cc")
static __attribute__((noinline, optimize("Os", "no-auto-inc-dec"))) void long_run(const struct fplan *p, struct bres *o)
{
	u16 con0 = p->con0, con1 = p->con1;
	int desc = con1 & 2, w = p->w, y = p->h, od = w & 1, n = (w + 1) >> 1, i, ss = desc ? -4 : 4;
	u32 ash = con0 >> 12, bsh = con1 >> 12, am = desc ? ~0u << ash : ~0u >> ash, bm = desc ? ~0u << bsh : ~0u >> bsh;
	u32 as = CHIP(CRL(0x050)), bs = CHIP(CRL(0x04C)), cs = CHIP(CRL(0x048)), ds = CHIP(CRL(0x054));
	s32 sa = (s16)CR(0x064), sb = (s16)CR(0x062), sc = (s16)CR(0x060), sd = (s16)CR(0x066);
	u32 mf, ml, vm = 0xFFFFFFFFu, pra = 0, prb = 0, z = 0, g = 0, gd = 0;
	s32 rw = 2 * (w + od);                                        /* the bytes the longs of a row move on */
	mf = CR(0x044); ml = CR(0x046);
	if (desc) {
		mf |= 0xFFFF0000u; ml = ml << 16 | 0xFFFF;
		if (od) { ml >>= 16; vm = 0xFFFF; }
		as -= 2; bs -= 2; cs -= 2; ds -= 2; sa = -sa; sb = -sb; sc = -sc; sd = -sd; rw = -rw; ash = 32 - ash; bsh = 32 - bsh;
	} else {
		mf = mf << 16 | 0xFFFF; ml |= 0xFFFF0000u;
		if (od) { ml <<= 16; vm = 0xFFFF0000u; }
	}
	if (od) { i = desc ? 2 : -2; sa += i; sb += i; sc += i; sd += i; gd = (u32)(desc ? rw + 4 : rw - 2); }
	if ((con0 & 0xFFF) == 0xFCA && !(con1 & 0x18) && ash == bsh)
		do {
			u32 mk = mf, r = 0, e = ds + gd;
			if (od) g = *(volatile u16 *)e;
			i = n;
			do {
				u32 a, b = *(volatile u32 *)bs, c, t;
				if (!--i) mk &= ml;
				a = *(volatile u32 *)as & mk; mk = ~0u;
				z |= r;
				ROR32(a, ash); ROR32(b, ash);
				t = ((a ^ pra) & am) ^ pra; pra = a;
				r = ((b ^ prb) & am) ^ prb; prb = b;
				c = *(volatile u32 *)cs;
				r = ((r ^ c) & t) ^ c;
				*(volatile u32 *)ds = r;
				as += (u32)ss; bs += (u32)ss; cs += (u32)ss; ds += (u32)ss;
			} while (i);
			z |= r & vm;
			if (od) { *(volatile u16 *)e = (u16)g; pra = pra << 16 | pra >> 16; prb = prb << 16 | prb >> 16; }
			as += (u32)sa; bs += (u32)sb; cs += (u32)sc; ds += (u32)sd;
			--y; GAP(y);
		} while (y);
	else {
		u32 k[8], m = con0 & 0xFF, a = CR(0x074) * 0x10001u, b, c = CR(0x070) * 0x10001u, bc;
		m ^= (m & 0x55) << 1; m ^= (m & 0x33) << 2; m ^= (m & 0x0F) << 4;     /* minterm -> products */
		for (i = 0; i < 8; i++, m >>= 1) k[i] = -(m & 1);                         /* 1, C, B, BC, A, AC, AB, ABC */
		bc = (desc ? (u16)(CR(0x072) << (con1 >> 12)) : (u32)(CR(0x072) >> (con1 >> 12))) * 0x10001u;
		do {
			u32 mk = mf, r = 0, e = ds + gd, fc = (con1 & 4) ? ~0u : 0;
			if (od && (con0 & 0x100)) g = *(volatile u16 *)e;
			i = n;
			do {
				u32 x, t;
				if (!--i) mk &= ml;
				if (con0 & 0x800) { a = *(volatile u32 *)as; as += (u32)ss; }
				x = a & mk; mk = ~0u;
				z |= r;
				ROR32(x, ash);
				t = ((x ^ pra) & am) ^ pra; pra = x;
				b = bc;
				if (con0 & 0x400) { x = *(volatile u32 *)bs; bs += (u32)ss; ROR32(x, bsh); b = ((x ^ prb) & bm) ^ prb; prb = x; }
				if (con0 & 0x200) { c = *(volatile u32 *)cs; cs += (u32)ss; }
				r = k[0] ^ (b & k[2]) ^ (c & (k[1] ^ (b & k[3]))) ^ (t & (k[4] ^ (b & k[6]) ^ (c & (k[5] ^ (b & k[7])))));
				if (con1 & 0x18) {
					x = r;
					x ^= x << 1; x ^= x << 2; x ^= x << 4; x ^= x << 8; x ^= x << 16;
					x ^= fc; fc = (u32)((s32)x >> 31);
					r = (con1 & 0x10) ? x : x | r;
				}
				if (con0 & 0x100) { *(volatile u32 *)ds = r; ds += (u32)ss; }
			} while (i);
			z |= r & vm;
			if (od) { if (con0 & 0x100) *(volatile u16 *)e = (u16)g; pra = pra << 16 | pra >> 16; prb = prb << 16 | prb >> 16; }
			if (con0 & 0x800) as += (u32)sa;
			if (con0 & 0x400) bs += (u32)sb;
			if (con0 & 0x200) cs += (u32)sc;
			if (con0 & 0x100) ds += (u32)sd;
			--y; GAP(y);
		} while (y);
	}
	o->zero = !z;
}

/* a row of n bytes (even) from s to d, upward (d below s or the two apart) or downward (d above s) */
static void row_up(u32 d, u32 s, u32 n)
{
	u32 k;
	if (m16_copy(d, s, n)) return;
	if (d & 2) { *(volatile u16 *)d = *(const volatile u16 *)s; d += 2; s += 2; n -= 2; }
	k = n >> 2;
	if (k) __asm__ volatile("subq.w #1,%2\n1:\tmove.l (%0)+,(%1)+\n\tdbra %2,1b" : "+a"(s), "+a"(d), "+d"(k) :: "memory", "cc");
	if (n & 2) *(volatile u16 *)d = *(const volatile u16 *)s;
}
static void row_down(u32 d, u32 s, u32 n)
{
	u32 k;
	d += n; s += n;
	if (d & 2) { d -= 2; s -= 2; *(volatile u16 *)d = *(const volatile u16 *)s; n -= 2; }
	k = n >> 2;
	if (k) __asm__ volatile("subq.w #1,%2\n1:\tmove.l -(%0),-(%1)\n\tdbra %2,1b" : "+a"(s), "+a"(d), "+d"(k) :: "memory", "cc");
	if (n & 2) *(volatile u16 *)(d - 2) = *(const volatile u16 *)(s - 2);
}
/* 1 when a word of the n bytes (even) at s is not 0 */
static int row_nz(u32 s, u32 n)
{
	u32 k = n >> 2;
	const volatile u32 *q = (const volatile u32 *)s;
	for (; k; k--, q++) if (*q) return 1;
	return (n & 2) && *(const volatile u16 *)q;
}

/* h rows of n bytes (even) from a on, st bytes apart, set to v (a long of two equal words) */
static void fill_rows(u32 a, u32 v, u32 n, int h, s32 st)
{
	if (!n || m16_fill(a, v, n, (u32)h, (u32)st)) return;
	for (; h; h--, a += (u32)st) {
		u32 q = a, m = n, k;
		if (q & 2) { *(volatile u16 *)q = (u16)v; q += 2; m -= 2; }
		k = m >> 2;
		if (k) __asm__ volatile("subq.w #1,%1\n1:\tmove.l %2,(%0)+\n\tdbra %1,1b" : "+a"(q), "+d"(k) : "d"(v) : "memory", "cc");
		if (m & 2) *(volatile u16 *)q = (u16)v;
	}
}

static void fill_run(const struct fplan *p)
{
	u32 r = p->s, d = p->d, v = p->e[4] * 0x10001u;
	int y, j, k;
	for (y = 0; y < p->h; y += k) {
		k = p->h - y <= blt.mk ? p->h - y : blt.mk + 1;
		fill_rows(r, v, p->n, k, p->std);
		r += (u32)(k * p->std);
		if (p->xl | p->xr)
			for (j = 0; j < k; j++, d += (u32)p->std) {
				if (p->xl) *(volatile u16 *)d = p->e[y + j ? 1 : 0];
				if (p->xl == 2) *(volatile u16 *)(d + (u32)p->x1) = p->e[2];
				if (p->xr) *(volatile u16 *)(d + (u32)p->xw) = p->e[3];
			}
		else d += (u32)(k * p->std);
		if (k > blt.mk) blit_gap();
	}
}

static void fast_run(const struct fplan *p, struct bres *o)
{
	u32 s = p->s, d = p->d, n = p->n;
	int y, zero = 1;
	if (p->fill == 2) { long_run(p, o); return; }
	if (p->fill) { fill_run(p); return; }
	for (y = 0; y < p->h; y++, s += (u32)p->sts, d += (u32)p->std) {
		if (zero && row_nz(s, n)) zero = 0;
		if (d != s) { if (p->down) row_down(d, s, n); else row_up(d, s, n); }
		GAP(y + 1);
	}
	o->zero = zero;
}

#ifdef BLITCHECK
/* Cross-check build (make BLITCHECK=1 O=out/blitcheck; test blitcheck): every blit a fast path takes runs the general
 * loop first; the range of D (with 64 bytes on each side, in chip RAM) is saved before, the general loop's result
 * kept and the range put back, then the fast path runs, and its memory, pointer cells, BZERO and dirty range are
 * compared with the general loop's. A difference is logged ("[blitcheck] mismatch", the first 32), the counts at
 * the 1st, 2nd, 4th ... and every 256th blit checked (with how many of them were D-only). bc_buf: 1 MB of exec memory
 * (vecs.c rnd_alloc); a blit whose two copies do not fit there runs the fast path unchecked (counted as "too large"). */
u32 bc_buf, bc_size;
static u32 bc_checked, bc_bad, bc_big, bc_fills;
/* no-auto-inc-dec: m68k-elf-gcc 16.2 -O2 made "move.l (a2)+,(0,a2,d0.l)" of these loops (net/chkautoinc.py) */
#define BC_FN __attribute__((noinline, noclone, optimize("no-auto-inc-dec")))
static BC_FN void bc_copy(u32 d, u32 s, u32 n)
{
	for (; n >= 4; n -= 4, d += 4, s += 4) *(volatile u32 *)d = *(const volatile u32 *)s;
	if (n) *(volatile u16 *)d = *(const volatile u16 *)s;
}
static void bc_field(const char *name, u32 g, u32 f)
{
	puts_(" "); puts_(name); puts_(" $"); hex(g, 8); puts_("/$"); hex(f, 8);
}
static BC_FN void blit_check(u16 con0, u16 con1, int h, int w, const struct fplan *p, struct bres *o)
{
	struct bres g;
	u32 lo = p->dl > 64 ? p->dl - 64 : 0, hi = p->dh + 64 <= chip_mask + 2 ? p->dh + 64 : chip_mask + 2, n = hi - lo, i, bad = ~0u;
	int diff;
	if (!bc_buf || 2 * n > bc_size) { bc_big++; fast_run(p, o); return; }
	bc_copy(bc_buf, lo, n);
	blit_gen(con0, con1, h, w, &g);
	bc_copy(bc_buf + n, lo, n);
	bc_copy(lo, bc_buf, n);
	fast_run(p, o);
	for (i = 0; i < n; i += 2) if (*(volatile u16 *)(lo + i) != *(volatile u16 *)(bc_buf + n + i)) { bad = lo + i; break; }
	diff = bad != ~0u || g.apt != o->apt || g.bpt != o->bpt || g.cpt != o->cpt || g.dpt != o->dpt || g.zero != o->zero ||
	       g.dirty != o->dirty || g.dlo != o->dlo || g.dhi != o->dhi;
	bc_checked++;
	bc_fills += (u32)p->fill;
	if (diff && ++bc_bad <= 32) {
		puts_("[blitcheck] mismatch con0 $"); hex(con0, 4); puts_(" con1 $"); hex(con1, 4); puts_(" h "); dec_((u32)h);
		puts_(" w "); dec_((u32)w); puts_(" (general/fast):");
		if (bad != ~0u) { puts_(" D at $"); hex(bad, 8); puts_(" $"); hex(*(volatile u16 *)(bc_buf + n + bad - lo), 4); puts_("/$"); hex(*(volatile u16 *)bad, 4); }
		if (g.apt != o->apt) bc_field("APT", g.apt, o->apt);
		if (g.bpt != o->bpt) bc_field("BPT", g.bpt, o->bpt);
		if (g.cpt != o->cpt) bc_field("CPT", g.cpt, o->cpt);
		if (g.dpt != o->dpt) bc_field("DPT", g.dpt, o->dpt);
		if (g.zero != o->zero) bc_field("BZERO", (u32)g.zero, (u32)o->zero);
		if (g.dlo != o->dlo || g.dhi != o->dhi || g.dirty != o->dirty) { bc_field("dirty from", g.dlo, o->dlo); bc_field("to", g.dhi, o->dhi); }
		puts_("\n");
	}
	if (!(bc_checked & (bc_checked - 1)) || !(bc_checked & 255)) {
		puts_("[blitcheck] "); dec_(bc_checked); puts_(" fast blits checked, "); dec_(bc_bad); puts_(" mismatches, ");
		dec_(bc_big); puts_(" too large, "); dec_(bc_fills); puts_(" D-only checked\n");
	}
}
#endif

/* The rows between two gaps of a long blit (blit_start), a power of 2 up to 32: words by its loop, about 60 to 200 us (qemu -icount) */
static __attribute__((noinline, optimize("Os"))) void blit_rows(int fill, int w)
{
	static const u16 most[4] = { 1024, 1024, 128, 32 };    /* copy, D only, long_run, blit_gen */
	int n = 32;
	while (n > 1 && n * w > most[fill]) n >>= 1;
	blt.mk = (u8)(n - 1);
}
static void blit_copy(u16 con0, u16 con1, int h, int w)
{
	struct bres o;
	struct fplan p;
	int f = fast_plan(con0, con1, h, w, &p, &o);
	if (blt.on == 3) blit_rows(f ? p.fill : 3, w);
	if (!f) blit_gen(con0, con1, h, w, &o);
#ifdef BLITCHECK
	else blit_check(con0, con1, h, w, &p, &o);
#else
	else fast_run(&p, &o);
#endif
	if (o.dirty) dirty_add(o.dlo, o.dhi);
	if (blt.on != 3) { CWL(0x050, o.apt); CWL(0x04C, o.bpt); CWL(0x048, o.cpt); CWL(0x054, o.dpt); }
	dmacon = o.zero ? (u16)(dmacon | 0x2000) : (u16)(dmacon & ~0x2000);
}

static void blit_line(u16 con0, u16 con1, int len)
{
	u32 cpt = CRL(0x048);
	s32 apt = (s32)CRL(0x050);
	s16 amod = (s16)CR(0x064), bmod = (s16)CR(0x062), cmod = (s16)CR(0x060);
	u16 adat = CR(0x074), bdat = CR(0x072), afwm = CR(0x044), cdat = CR(0x070);
	int ash = con0 >> 12, bsh = con1 >> 12, sign = con1 & 0x40 ? -1 : 0, sing = con1 & 2, onedot = 0, i;
	int usec = con0 & 0x200;
	u32 lo = cpt, hi = cpt, dpt = CRL(0x054), to = dpt;     /* the first dot goes to BLTDPT, the others where C is */
	u16 any = 0;
	u16 lq[2][4];                 /* the minterm for a B bit of 0 and of 1: D = A ? q[2] ^ (C & q[3]) : q[0] ^ (C & q[1]) */
	for (i = 0; i < 8; i++) {
		u16 *q = &lq[i >> 1 & 1][(i >> 2) * 2], v = (con0 >> i & 1) ? 0xffff : 0;
		if (i & 1) q[1] = q[0] ^ v; else q[0] = v;
	}
	for (i = 0; i < len; i++) {
		u16 a = (u16)((adat & afwm) >> ash), d;
		const u16 *q = lq[(bdat >> bsh) & 1];
		if (usec) cdat = RD16(cpt);
		d = q[0] ^ (cdat & q[1]);
		d ^= a & (d ^ q[2] ^ (cdat & q[3]));
		/* D goes where C was read ("C must be enabled or nothing is drawn"); one dot a line: nothing is written for the
		 * others of the line (WinUAE blitter.cpp 1232 "bus write access is skipped"; Minimig agnus_blitter.v BLT_L4) */
		any |= d;
		if (usec && !(sing && onedot)) WR16(to, d);
		onedot = 1;
		if (cpt < lo) lo = cpt;
		if (cpt > hi) hi = cpt;
		/* step (UAE 0.8 blitter_line): SUD 0x10, SUL 0x08, AUL 0x04 */
#define INCX() do { if (++ash == 16) { ash = 0; cpt += 2; } } while (0)
#define DECX() do { if (ash-- == 0) { ash = 15; cpt -= 2; } } while (0)
#define INCY() do { cpt += cmod; onedot = 0; } while (0)
#define DECY() do { cpt -= cmod; onedot = 0; } while (0)
		if (sign >= 0) {
			apt += amod;
			if (con1 & 0x10) { if (con1 & 0x08) DECY(); else INCY(); }
			else { if (con1 & 0x08) DECX(); else INCX(); }
		} else {
			apt += bmod;
		}
		if (con1 & 0x10) { if (con1 & 0x04) DECX(); else INCX(); }
		else { if (con1 & 0x04) DECY(); else INCY(); }
		sign = (s16)apt;
		bsh = (bsh - 1) & 15;
		to = cpt;
	}
	if (usec) { dirty_add(CHIP(lo), CHIP(hi) + 2); if (dpt != lo) dirty_add(CHIP(dpt), CHIP(dpt) + 2); }
	dmacon = any ? (u16)(dmacon & ~0x2000) : (u16)(dmacon | 0x2000);
	CWL(0x048, cpt); CWL(0x054, cpt); CWL(0x050, (u32)apt);
	CW(0x040) = (u16)((con0 & 0x0fff) | (ash << 12));
	CW(0x042) = (u16)((con1 & 0x0fbf) | (sign < 0 ? 0x40 : 0) | ((u32)bsh << 12));
}

/* a field of the stack frame at the address frame */
#define F16(o) (*(volatile u16 *)(frame + (o)))
#define F32(o) (*(volatile u32 *)(frame + (o)))
/* The finish of a blit. The data are moved at once, in the write of BLTSIZE; BBUSY falls and BLIT comes when the chip would
 * be through: an event of its own (vecs.c EV_BLIT), apart from the request in INTREQ, which a program can clear while the blit
 * runs. blt (vecs.h) .end: that time on the VIA clock, for who asks (DMACONR, INTREQR, the copper's wait); .irq: the same for
 * the tick, later where the write itself took longer than the chip, so that the program has run on a little (at most 50 us, or
 * the blit's time) when the interrupt comes.
 * .hold: a tick found the program at .pc, the instruction after its write, still (the write held the tick off): what the
 * tick starts, a redraw or a handler, would run before it, which on the chips is as rare as one instruction is short.
 * Banshee sets the count its level 3 handler goes by in that instruction: the handler found 0, ended the queue, and the game waited
 * for ever. No BLIT then until the program is seen elsewhere (vecs.c blit_tick). */
struct blt blt;
u32 trap_fr;                                           /* the frame of the write trap at work (cart.S: a Line-A site's) */
/* A long blit lets the tick and the program's interrupts in between two rows. Its loop runs as a coroutine on a stack of its own, the
 * lowest part of istack (cart.S co_new, co_sw), with all it needs in registers and there, so that whoever comes in may
 * use the trap's cells, istack and the blitter's registers, whose pointers show the end already. At each gap (blit_gap) it gives way to the
 * one who asked for the rows: the write's trap at its end (vecs.c blit_gaps). There the tick is let in, at IPL 7 as for
 * its own work, and a handler that is due and above the program's IPL is entered as at any trap's end, on the program's stack, nothing of
 * the trap left on istack: it may switch tasks or never return. The program's PC in its frame is that of a Line-A word in the
 * cartridge then (blt_al, a slot of park for each program that waits so), which goes on with the rows when the handler returns.
 * Whoever comes to the blitter meanwhile (BLTSIZE, DMACONR: blit_rest) has the rows left moved first, as BBUSY would have it wait; for a
 * handler that never does, nor returns, the ticks move them from the blit's end on (vecs.c blit_tick).
 * blt.on 3: rows are left; 4: none, the finish is to be noted.
 * BLTEN or DMAEN cleared stops the blitter, "Blitter DMA enable" ([HRM] A, DMACON), and BBUSY stays: blt.on 2, .end since when, .hw what is
 * to be moved, 0 when only .n clocks of its time are left (blit_dma, at every write of DMACON, the copper's too). */
static u32 blt_sp;                                     /* co_sw's cell */
extern u16 blt_al[];
#define PARK_N 8
static struct park { u32 pc, fr; } park[PARK_N];
static __attribute__((noinline, optimize("Os"))) void blit_gap(void)
{
	if (blt.on == 3) co_sw(&blt_sp);
	else if (macser_rx) macser_rx();
}
void ir_show(void) { CW(0x01E) = intreq; }
/* BLTSIZE or BLTSIZH (reg) written with v, BLTSIZV sv: lines << 16 | words, 0 for another register */
__attribute__((noinline, optimize("Os"))) u32 blit_size(u32 reg, u32 v, u32 sv)
{
	u32 m = 63, h = v >> 6;
	if (reg == 0x05E && chip_ecs) { m = 0x7FF; h = sv & 0x7FFF; if (!h) h = 0x8000; }
	else if (reg != 0x058) return 0;
	else if (!h) h = 1024;
	v &= m;
	return h << 16 | (v ? v : m + 1);
}
/* Colour clocks of a blit on a free bus ([HRM] hard_6 "Blitter Speed", table 6-2): A free, B one more, C with D one more, on 2 a
 * word; a line 4 a pixel */
__attribute__((noinline, optimize("Os"))) u32 blit_cc(u32 con0, u32 con1, u32 hw)
{
	u32 h = hw >> 16, n = 2;
	if (con1 & 1) return h * 4;
	if (con0 & 0x0400) n++;
	if (!(~con0 & 0x0300)) n++;
	return h * (u16)hw * n;
}
__attribute__((noinline, optimize("Os"))) void blit_done(void)
{
	struct blt *b = BLT;
	b->on = b->hold = 0; b->try = 8;
	intreq |= 0x0040; irq_soft |= 0x0040; CW(0x01E) |= 0x0040;
}
/* 0 when the blitter is through, whose finish is noted then */
__attribute__((noinline, optimize("Os"))) int blit_look(void)
{
	struct blt *b = BLT;
	if (b->on != 1 || (s32)(clk_now() - b->end) < 0) return b->on;
	if (!b->hold) blit_done();
	return 0;
}
static __attribute__((noinline)) void blit_go(u16 con0, u16 con1, u32 hw)
{
	blits_c++;
	if (con1 & 1) blit_line(con0, con1, (int)(hw >> 16));
	else blit_copy(con0, con1, (int)(hw >> 16), (int)(hw & 0xFFFF));
}
void blit_co(void) { blit_go(CR(0x040), CR(0x042), blt.hw); blt.on = 4; }      /* cart.S co_new, on the rows' own stack */
/* the data are moved */
static __attribute__((noinline, optimize("Os"))) void blit_fin(void)
{
	struct blt *b = BLT;
	b->irq = clk_now() + (b->n < 39 ? b->n : 39);
	if ((s32)(b->irq - b->end) < 0) b->irq = b->end;
	b->on = 1;
	if (beam_rd && (u32)(b->ipl - 3) < 5) beam_lag += clk_now() - (b->end - b->n);     /* a handler's, over a program that waits for a line (vecs.c) */
	if (intena & 0x0040) ev_blit();
}
/* the rows to the next gap; IPL 6 or 7 */
__attribute__((noinline, optimize("Os"))) void blit_step(void)
{
	co_sw(&blt_sp);
	if (macser_rx) macser_rx();
	if (blt.on == 4) blit_fin();
}
void blit_rest(void) { while (blt.on == 3) blit_step(); }
/* The program that waits for its rows gives way to a handler: its PC, in the frame that cart.S trap_irq makes of the trap's, into a slot (a
 * free one, else the oldest: its program has left it), that slot's Line-A word in its place */
__attribute__((noinline, optimize("Os"))) void blit_park(void)
{
	static u8 next;
	struct park *p;
	u32 frame = blt.fr, i, k = PARK_N;
	do { i = next; next = (i + 1) % PARK_N; p = park + i; } while (p->pc && --k);
	p->pc = F32(2); F32(2) = (u32)(blt_al + i);
	k = *(volatile u8 *)(frame + 6) >> 4;          /* format 0 (Line-A), 2 (trace) or 7 (access fault) */
	p->fr = frame + (k == 7 ? 52 : 2 * k);
}
/* cart.S aline_hook: slot n's Line-A word */
__attribute__((optimize("Os"))) void blit_back(u32 frame, u32 n)
{
	F32(2) = park[n].pc; park[n].pc = 0;
	blt.fr = frame; blt.go = 2;
}
/* A save state holds no blit that runs, and no PC of a slot (savestate.c sv_take): the rows moved, the programs' own PCs back in their frames */
COLD void blit_all(void)
{
	u32 i;
	blit_rest();
	if (blt.on == 1) { blit_done(); blt.end = clk_now(); }
	for (i = 0; i < PARK_N; i++) {
		volatile u32 *q = (volatile u32 *)(park[i].fr + 2);
		if (park[i].pc && *q == (u32)(blt_al + i)) { *q = park[i].pc; park[i].pc = 0; }
	}
}
#ifndef BLITCHECK
/* More than 32 rows and 512 words, or 2048 words: long, and started here. Not from IPL 6 on, where nothing could come in; nor a line, 2 ms at
 * most; nor behind a frame whose RTE has more to do (cart.S trap_irq), or whose instruction the program traces (trace_give). */
static __attribute__((noinline, optimize("Os"))) int blit_long(u32 con0, u32 con1, u32 hw)
{
	struct blt *b = BLT;
	u32 frame = b->fr, w = 2 * (u16)hw;
	int i, h = (int)(hw >> 16);
	if ((h <= 32 && h * (int)w <= 4096) || con1 & 1 || b->ipl > 5 || F16(0) & 0xC000) return 0;
	if (*(volatile u8 *)(frame + 6) >> 4 == 7 && *(volatile u8 *)(frame + 0x0C) & 0xF0) return 0;
	b->on = 3;
	co_new(&blt_sp, blit_co, (u32)istack + CO_BLIT);       /* to the first gap: the registers' values are taken, the pointers go to the end */
	if (con1 & 2) h = -h;
	for (i = 0, con0 <<= 20; i < 4; i++, con0 <<= 1) if ((s32)con0 < 0) CRL(bl_ptr[i]) += (u32)(h * ((int)w + (s16)CR(bl_mod[i])));
	b->go = 1; irq_new = -1;                       /* to blit_gaps at the trap's end */
	return 1;
}
#endif
/* hw 0: one that was stopped goes on */
static __attribute__((noinline, optimize("Os"))) void blit_start(u32 hw)
{
	struct blt *b = BLT;
	u32 con0 = CR(0x040), con1 = CR(0x042), frame = trap_fr;
	if (b->on & 1) {                               /* the program did not wait: the one before is over */
		blit_rest();
		if (b->on == 1) blit_done();
	}
	b->hold = 0; b->hw = hw; b->on = 2; b->mk = 31; b->ipl = 8; b->pc = 0;
	b->end = ci_clk(1);
	if ((dmacon & 0x0240) != 0x0240) return;       /* no DMA, no blit yet: it waits for BLTEN and DMAEN, BBUSY set (blit_dma) */
	/* the modulos have no bit 0 (Minimig rtl/agnus_blitter_adrgen.v bltmod [15:1]; WinUAE custom.cpp 3860-3891: & 0xFFFE) */
	__asm__("andl %2,%0\n\tandl %2,%1" : "+m"(CRL(0x060)), "+m"(CRL(0x064)) : "d"(0xFFFEFFFEu) : "cc");
	if (hw) b->n = (u32)((unsigned long long)blit_cc(con0, con1, hw) * (chip_ntsc ? 14342u : 14474u) >> 16);
	b->end += b->n;
	if (!ci_in) {                                                          /* the CPU's */
		b->pc = F32(2); b->ipl = F16(0) >> 8 & 7; b->fr = frame;
#ifndef BLITCHECK
		if ((u32)(u16)(hw >> 16) * (u16)hw > 512 && blit_long(con0, con1, hw)) return;
#endif
	}
	if (hw) blit_go((u16)con0, (u16)con1, hw);
	blit_fin();
}
/* DMACON is written */
static __attribute__((noinline, optimize("Os"))) void blit_dma(void)
{
	struct blt *b = BLT;
	u32 n;
	if ((dmacon & 0x0240) == 0x0240) { if (b->on == 2) blit_start(b->hw); return; }
	if (!(b->on & 1)) return;
	blit_rest();
	n = b->end - ci_clk(0);
	if ((s32)n > 0) { b->end -= n; b->n = n; b->hw = 0; b->on = 2; }
}


/* Paula's audio channels: paula.c (custom_write hands over DMACON, ADKCON, AUDxLC/LEN/PER/VOL/DAT, INTREQ acks).
 * Paula's disk DMA: cart/floppy/drive.c (DSKLEN; weak: optional). */
extern void fd_dsklen(u16 v) __attribute__((weak));
/* Paula's serial port: cart/devices/serial.c (SERPER, SERDAT, INTREQ RBF acks, ADKCON UARTBRK; weak) */
extern void paula_ser(u32 off, u16 v) __attribute__((weak));
extern void paula_ser_ack(void) __attribute__((weak));
extern void paula_ser_brk(int on) __attribute__((weak));


/* ---------------- register semantics ---------------- */
/* A bit per word register ($000-$1FE, bit (off >> 1) & 31 of word off >> 6): set for the plain ones, whose cell is the
 * whole write (vecs.h CUS_PLAIN). Clear: the cases of custom_write's switch below (DSKLEN $024, SERDAT $030, SERPER $032,
 * POTGO $034, BLTSIZE $058, BLTCON0L $05A, BLTSIZH $05E, COPJMP1 $088 and COPJMP2 $08A (cpu_write), DMACON $096, INTENA $09A, INTREQ $09C, ADKCON $09E, AUDxLC/LEN/PER/VOL/DAT,
 * BEAMCON0 $1DC, VPOSW $02A, JOYTEST $036, CLXCON $098) and of
 * its default (SPRxCTL and SPRxDATA $142-$17C: arm, disarm; colours $180-$1BE: palette), and the other registers whose
 * line on the screen counts (cpu_write): DIWSTRT to DDFSTOP $08E-$094, BPLxPT and BPLCON0 to BPL2MOD $0E0-$10C, SPRxPT to
 * SPRxDATB $120-$17E, DIWHIGH $1E4, FMODE $1FC (DIWSTRT, DIWSTOP and DIWHIGH have a case too). The write sites vecs.c
 * patch_plain rewrites to the alias are checked against it, so a register that gets a meaning here, taken out of the
 * table, leaves them too. */
const u32 cus_plain[8] = { 0xF0DBFFFFu, 0xFFFF4FFFu, 0xC0C0004Fu, 0x0000C0C0u,
                           0x0000FF80u, 0x00000000u, 0x00000000u, 0xBFFBBFFFu };
/* INTENA or INTREQ written with SET: an interrupt this lets through is taken behind the instruction after the write, as on an
 * Amiga (vecs.c vecs_enable; cart.S trap_irq, aline_hook). Alien Breed II asks for its COPER handler with INTREQ $8010, whose blits
 * copy what the CPU has drawn, and turns COPER off in INTENA two instructions later: left to the next tick, the
 * interrupt never came and most of the level's first screen was missing. */
u16 irq_soft;                                        /* INTREQ bits that a write set and INTREQR showed clear before (a
                                                      * blit's end too: blit_done), until they are dispatched or cleared: taken at a
                                                      * handler's end (cart.S .Lexit). Not a bit set again while it shows: a handler that
                                                      * never clears its own is not entered again at its end, or nothing else would run */
signed char irq_new;                                 /* negative: such a write came */
void con3_cpu(void);                                 /* vecs.c: BPLCON3 is written */
void custom_write(u32 off, u16 v)
{
	u16 s;
	if (CUS_PLAIN(off)) { store: CW(off) = v; return; }
	if (off == 0x1E4) { v = DIWH(v); goto store; }
	if (off == 0x08E || off == 0x090) { CW(0x1E4) = CR(0x1E4) & ~DIWH_ON; goto store; }     /* DIWHIGH counts no more (vecs.h) */
	if (off - 0x0A0 < 0x40) { s = sr_raise(); paula_reg(off, v); sr_restore(s); return; }   /* AUDxLC, LEN, PER, VOL, DAT */
	switch (off) {
	case 0x096:
		s = sr_raise();
		cop_stop(v);
		{ u16 old = dmacon; dmacon = (u16)((setclr(dmacon, v) & 0x07ff) | (dmacon & 0x2000)); paula_dmacon(old, dmacon); }
		if (cop_idle) cop_go(0);
		CW(0x096) = v; sr_restore(s);
		blit_dma();
		break;
	case 0x09A:
		s = sr_raise(); intena = (u16)(setclr(intena, v) & 0x7fff); CW(0x01C) = intena; CW(0x09A) = v;
	irq_set:
		irq_new |= (signed char)(v >> 8 & 0x80);              /* -128: by such writes alone (vecs.c vecs_enable) */
		sr_restore(s);
		break;
	case 0x09C:
		s = sr_raise();
		/* a finish some time ago that nobody asked for is cleared too; one just before may be that of a blit too short to be seen */
		if (blt.on == 1 && (s32)(clk_now() - blt.irq) > 64) blit_done();
		if (v & 0x8000) irq_soft |= (u16)(v & ~CR(0x01E));
		else if (v & 0x0780) paula_sync(v >> 7);             /* an interrupt due before it is cleared too */
		intreq = (u16)(setclr(intreq, v) & 0x7fff); irq_soft &= intreq; ir_show(); CW(0x09C) = v;
		if (!(v & 0x8000) && (v & 0x0780)) paula_ack(v);
		if (!(v & 0x8000) && (v & 0x0800) && paula_ser_ack) paula_ser_ack();
		goto irq_set;
	case 0x09E:
		s = sr_raise();
		{ u16 old = adkcon; paula_adk((u16)(setclr(old, v) & 0x7fff));
		  if (((old ^ adkcon) & 0x0800) && paula_ser_brk) paula_ser_brk(adkcon & 0x0800); }   /* UARTBRK */
		CW(0x010) = adkcon; CW(0x09E) = v; sr_restore(s);
		break;
	case 0x030: case 0x032:                                  /* SERDAT, SERPER: Paula's serial port on the SCC */
		CW(off) = v;
		if (paula_ser) { s = sr_raise(); paula_ser(off, v); sr_restore(s); }
		break;
	case 0x034:                                              /* POTGO: pin 5 of port 2 puts the CD32 pad in serial mode (adb.c) */
		CW(0x034) = v;
		s = sr_raise(); pad_potgo(v); sr_restore(s);
		break;
	case 0x024:                                              /* DSKLEN: two writes with DMAEN start the disk DMA */
		CW(0x024) = v;
		if (fd_dsklen) { s = sr_raise(); fd_dsklen(v); sr_restore(s); }
		break;
	case 0x088: goto store;                                  /* here for the table the compiler makes of the cases: without it INTREQ takes 12 % longer */
	case 0x058:
		CW(0x058) = v;
		blit_start(blit_size(off, v, 0));
		break;
	case 0x05A:                                              /* BLTCON0L (ECS; byte at $05B): BLTCON0's minterm byte */
		CW(0x05A) = v;
		if (chip_ecs) CW(0x040) = (u16)((CR(0x040) & 0xFF00) | (v & 0x00FF));
		break;
	case 0x02A:                                              /* VPOSW: LOF (AA p. 29, "frame flop") */
		CW(0x02A) = v;
		s = sr_raise(); beam_vposw(v); sr_restore(s);
		break;
	case 0x036:                                              /* JOYTEST: bits 7-2 of all four counters (AA p. 26) */
		CW(0x036) = v;
		s = sr_raise(); joy_test(v); sr_restore(s);
		break;
	case 0x098:                                              /* CLXCON: "Writing to this register resets the bits in CLXCON2" (AA p. 18, p. 4) */
		CW(0x098) = v;
		if (chip_aga) CW(0x10E) = 0;
		break;
	case 0x1DC:                                              /* BEAMCON0 (ECS Agnus): the beam's lines and line time */
		CW(0x1DC) = v;
		s = sr_raise(); beam_set(); sr_restore(s);
		break;
	case 0x05E:                                              /* BLTSIZH: start with BLTSIZV's height (ECS Agnus) */
		CW(0x05E) = v;
		if (chip_ecs) { bigblits_c++; blit_start(blit_size(off, v, CR(0x05C))); }
		break;
	default:
		if (off >= 0x180 && off < 0x1C0 && aga_setcol(aga_pal, (off - 0x180) >> 1, v, CR(0x106), CR(0x104))) pal_gen++;
		/* SPRxCTL disarms sprite x, SPRxDATA arms it (HRM "Sprite Hardware"; sprite.c) */
		if (off >= 0x140 && off < 0x180 && (off & 6) == 2) spr_arm &= (u8)~(1 << ((off - 0x140) >> 3));
		if (off >= 0x140 && off < 0x180 && (off & 6) == 4) spr_arm |= (u8)(1 << ((off - 0x140) >> 3));
		if (off < 0x200) { CW(off) = v; if (off == 0x106) con3_cpu(); }
		else if (sg_p) sg_p->wr(off, v);
	}
}
_Static_assert(__builtin_offsetof(struct ch_ops, cw_write) == 0, "cart.S cpu_write calls the first entry");

/* ---------------- access fault (vector 2) ---------------- */

static u32 wb1_align(u32 a, u32 d, u32 size)     /* M68040 UM Table 8-5: WB1D is memory aligned */
{
	u32 al = a & 3;
	if (size == 1) return (d >> (24 - 8 * al)) & 0xff;
	if (size == 2) return al == 0 ? d >> 16 : al == 1 ? (d >> 8) & 0xffff : al == 2 ? d & 0xffff : ((d & 0xff) << 8) | (d >> 24);
	return al == 0 ? d : al == 1 ? (d << 8) | (d >> 24) : al == 2 ? (d << 16) | (d >> 16) : (d << 24) | (d >> 8);
}

/* the bytes [a, a + n) written to a CIA page (b: 0 = CIA-A $BFE000, 1 = CIA-B $BFD000) are in the
 * cells now: each register among them to cia_write. A register is chosen by A11-A8 alone, on CIA-A's odd and CIA-B's
 * even addresses (HRM appendix F, "CIAA Address Map"): its cell is the one at the documented address, $BFEr01, $BFDr00 */
static void cia_wrote(int b, u32 a, u32 n)
{
	u32 x;
	for (x = a; x < a + n; x++)
		if ((x ^ b) & 1) {
			volatile u8 *c = b ? ciab_p : ciaa_p;
			u8 v = c[(x & 0xFFF) - !b];
			c[x & 0xF00] = v;
			cia_write(b, (x >> 8) & 15, v);
		}
}
static int cia_page(u32 a) { a &= 0xFFFFF000; return a == 0x00BFE000 ? 1 : a == 0x00BFD000 ? 2 : 0; }
static int vbr_page(u32 a) { return pte_vbr && (a & 0xFFFFF000) == (u32)vbr_tab; }
/* page 0 (vector table at address 0): write protected, guarded slots kept (vbr.c vbr_guard_low), until a program's first
 * write there, a vector's too, which has the program's code searched (vbr.c vbr_search). From then on page 0 is the program's
 * own memory, as on an Amiga (low_free): its vectors, often its supervisor stack (Laser Squad: SP $690; boot blocks: $400),
 * where an exception frame that faults while it is stacked halts the CPU (UM 7.6.3). Code that loads SP with an address in
 * page 0 has it open before that (vbr_search), and so has a takeover (vbr.c virt_on). It is protected again when the next
 * program starts (vbr.c low_start), and at the first tick after a takeover, when the system's page 0 is back (low_back).
 * The ROM's own writes below $400 (exec clears $0 at boot) leave it protected. */
static u8 low_free;
u8 low_back;                         /* write protected again at the next tick (vbr.c virt_off) */
static volatile u32 *pte_low;
static int low_page(u32 a) { return pte_low && a < 0x1000; }
/* a page below 16 MB whose writes are dropped: with nothing behind it (on the zero page), or protected (prot_set) */
static __attribute__((noinline)) int void_page(u32 a)
{
	volatile u32 *d;
	if (!zero_phys || a >= MM_LOW16) return 0;
	d = mm_slot(&mt, a, 0);
	return d && (*d & 3) && ((*d & ~0xFFFu) == zero_phys || *d & MM_UR);
}
u32 voidfaults_c;

/* Custom page descriptors. The page is invalid, so reads trap as well as writes, and a read refreshes VPOSR/VHPOSR from
 * the VIA clock (beam_live). A program that polls the beam position with interrupts masked gets no VIA tick that would
 * move it (WHDLoad waits for a display line at IPL 7 on VBR 0 before it switches the display back). With reads as plain
 * RAM reads on the cartridge's table, as they once were, the tick moved the beam 4 lines at a
 * time (200 VIA clocks, 50 a line; 312 lines a frame), so a wait for one exact line saw the same quarter of the lines
 * frame after frame: 234 of 312 lines skipped per frame (HWProbe SPEED "Line wait on the extension's table"). The cost
 * of the reads trapped there, measured in qemu: 200 a second on the idle Workbench, up to about 1500 while screens open
 * and close, at 8.4 us each (SPEED "VHPOSR read on the extension's table"); now 1 line skipped per frame. For a read
 * the page is resident and write protected until the instruction's trace (trace_c). M68040 UM 3.2.4: PDT 00 is
 * invalid. */
#define PTE_CUS_WP  (cells_phys | MM_WP | MM_WT)  /* resident (PDT 01), write protected, write-through */
#define PTE_CUS_RW  (cells_phys | MM_WT)
#define PTE_CUS_INV MM_NEVER                      /* PDT 00, a page nothing maps (memmap.h MM_NEVER: erratum 12) */
static int rd_tr, cus_tr;
static u8 bz_tr;                    /* tracing a read before which BLIT's interrupt was due (blit_rd) */
static u8 low_tr;                   /* tracing a write to page 0; 2: low_judge looks at what it left */
static u8 low_bad, low_use;         /* a write there was dropped since the program's start; the others counted since */
u16 trace_ipl;
int tracing;
/* The CIA pages are invalid too, for every program: a read counts the timers and TODs up to now (HRM appendix F: a read of a
 * timer gives "the present contents of the timer counter"), one of ICR clears the flags it reads ("When you read the DATA
 * register, its contents are cleared"; vecs.c cia_icr_read), one of TODHI latches the TOD. The Kickstart's own readers go
 * through the alias pages, without a trap (vecs.c patch_cia_reads). */
/* Warm ATC: a descriptor the trap paths change is flushed from the ATCs by its own page,
 * not with PFLUSHA, so that the entries of every other page stay (the tick's, the interrupted program's): each table
 * search a PFLUSHA makes necessary costs about 25 clocks (UM 10.5, PTESTR/W with four-clock memory). PFLUSH (An)
 * invalidates "the entry in each address translation cache" (instruction and data) for An and the function code in
 * DFC: 1 or 2 the user entries, 5 or 6 the supervisor ones, 0, 3, 4 and 7 undefined (M68000 PRM 6-35, PFLUSH for the
 * MC68040). ATC entries are tagged with FC2 (UM figure 3-9), so a page is flushed twice, DFC 1 and DFC 5, and the DFC
 * of the interrupted code is put back. PFLUSHA instead: with 24-bit user tables (mmu_a24: every page below 16 MB has a
 * user alias in every 16 MB, mmu_user_tables: bit 1 of flush_all, set by mmu_enable), above ATC_FEW pages at once,
 * and while bit 0 of the diagnostic cell "flush all" (diag.h D_FLUSH_ALL) is set, so that one start can measure both
 * (HWProbe SPEED). Cost: per page two MOVEC to DFC
 * (7 clocks each) and two PFLUSH (11 each), once a MOVEC from DFC (11) and back (7), against PFLUSHA (11) and the
 * table searches after it (UM 10.5): ATC_FEW pages (306 clocks) cost what 12 table searches after a PFLUSHA cost
 * (computed). qemu flushes the page in every MMU index for PFLUSH (An) and its whole TLB for PFLUSHA (target/m68k
 * helper.c HELPER(pflush): tlb_flush_page, tlb_flush). */
u32 flush_all;                       /* diag.h D_FLUSH_ALL: bit 0 the cell's own (HWProbe SPEED), bit 1 mmu_a24 */
#define ATC_FEW 8
static inline __attribute__((always_inline)) void atc_flush(u32 a)
{
	u32 dfc, fu = 1, fs = 5;
	if (flush_all) { __asm__ volatile("nop\n\tpflusha" ::: "memory"); return; }
	__asm__ volatile("nop\n\tmovec %%dfc,%0\n\tmovec %2,%%dfc\n\tpflush (%1)\n\tmovec %3,%%dfc\n\tpflush (%1)\n\tmovec %0,%%dfc"
	                 : "=&d"(dfc) : "a"(a), "d"(fu), "d"(fs) : "memory");
}
/* pages pg[0..n), n > 0 */
static void atc_flush_n(const u32 *pg, u32 n)
{
	u32 dfc, fu = 1, fs = 5, a;
	if (flush_all || n > ATC_FEW) { __asm__ volatile("nop\n\tpflusha" ::: "memory"); return; }
	__asm__ volatile("nop\n\tmovec %%dfc,%0" : "=d"(dfc) :: "memory");
	while (n--) {
		a = *pg++;
		__asm__ volatile("movec %1,%%dfc\n\tpflush (%0)\n\tmovec %2,%%dfc\n\tpflush (%0)" :: "a"(a), "d"(fu), "d"(fs) : "memory");
	}
	__asm__ volatile("movec %0,%%dfc" :: "d"(dfc) : "memory");
}
/* descriptor d of page a set to v, the page flushed. Unchanged (U and M aside: the CPU's own bits): no flush, since
 * every change is flushed and the ATC holds no entry that differs from the descriptor */
static inline __attribute__((always_inline)) void pte_put(volatile u32 *d, u32 v, u32 a)
{
	if (!((*d ^ v) & ~0x18u)) return;
	*d = v;
	atc_flush(a);
}
/* CIA page b (0 CIA-A) invalid again, after the one instruction it was let through for */
static void cia_restore(int b) { pte_put(b ? pte_ciab : pte_ciaa, MM_NEVER, b ? 0x00BFD000 : 0x00BFE000); }
/* page 0 write protected again, the cartridge's handlers in the guarded cells (supervisor) */
COLD void low_close(void)
{
	if (low_tr) return;
	low_back = low_bad = low_use = 0;
	if (!low_free) return;
	low_free = 0;
	vbr_low_enter();
	pte_put(pte_low, *pte_low | 4u, 0);
}
/* page 0 writable: the program's memory */
void low_open(void)
{
	if (!pte_low) return;
	low_free = 1;
	pte_put(pte_low, *pte_low & ~4u, 0);
}
/* bytes [a, a + n) of vbr_tab written (in the cells now, through the alias): each long touched goes
 * to the Amiga table (vbr.c vbr_wrote), here slot s, which held o and gets it back. [lo, hi): the words of the table that
 * the access wrote for certain. A slot among them that still holds o had its own value written: a program puts back what
 * it read. That counts once a value of a program's own came into the slot this way (vbr_prog); a slot that a program
 * only saved and wrote back with the whole table keeps the handler that the Amiga table has now. */
static u32 vbr_prog[8];
static __attribute__((noinline, optimize("Os"))) void vbr_took(u32 s, u32 o, u32 lo, u32 hi)
{
	u32 v, b = 1u << (s & 31), *by = &vbr_prog[s >> 5];
	if (s > 255) return;
	v = vbr_w[s];
	if (v != o) *by |= b;
	else if (2 * s + 1 >= lo && 2 * s < hi && (*by & b)) *by &= ~b;
	else return;
	vbr_w[s] = o;
	vbr_wrote((int)s, v);
}

/* bytes of an access of SIZE s (SSW, write-back status): 0 long, 1 byte, 2 word, 3 line (MOVE16) */
static u32 acc_n(u32 s) { return s == 0 ? 4 : s == 1 ? 1 : s == 2 ? 2 : 16; }

/* one write-back inside one page */
static void do_wb1(u32 a, u32 d, u32 size, int slot1, int custom_only, int skip_custom)
{
	int custom = (a & 0xFFFFF000) == 0x00DFF000, cia = cia_page(a);
	if (void_page(a)) return;                    /* nothing behind it, or protected: the write is dropped */
	if (slot1) d = wb1_align(a, d, size);
	if (low_page(a) && !low_free) {
		u32 al = 0x00DFA000 + a;
		if (skip_custom) return;
		vbr_low_fix(0);
		if (size == 0) *(volatile u32 *)al = d;
		else if (size == 2) *(volatile u16 *)al = (u16)d;
		else *(volatile u8 *)al = (u8)d;
		vbr_low_fix(1);
		return;
	}
	if (vbr_page(a)) {
		u32 al = 0x00DFB000 + (a & 0xFFF), w = (a & 0xFFF) >> 1, e = w + (size == 0 ? 2 : 1), s = w >> 1, o = vbr_w[s], o1 = vbr_w[s + 1];
		if (skip_custom) return;
		if (size == 0) *(volatile u32 *)al = d;
		else if (size == 2) *(volatile u16 *)al = (u16)d;
		else *(volatile u8 *)al = (u8)d;
		vbr_took(s, o, w, e);
		if (e > 2 * s + 2) vbr_took(s + 1, o1, w, e);
		return;
	}
	if (cia) {
		u32 al = (cia == 1 ? 0x00DFD000 : 0x00DFC000) + (a & 0xFFF), n = size == 0 ? 4 : size == 1 ? 1 : 2;
		if (skip_custom) return;
		if ((a & 0xF00) >= 0x400) cia_poll(a);    /* what ran until this write, before it stops, starts or sets it */
		if (size == 0) *(volatile u32 *)al = d;
		else if (size == 2) *(volatile u16 *)al = (u16)d;
		else *(volatile u8 *)al = (u8)d;
		cia_wrote(cia - 1, a, n);
		return;
	}
	if (custom) {
		u32 off = a & 0xfff;
		if (skip_custom) return;
		if (size == 0) { cpu_write(off & ~1u, (u16)(d >> 16)); cpu_write((off & ~1u) + 2, (u16)d); }
		else if (size == 2) cpu_write(off & ~1u, (u16)d);
		else { u16 w = CR(off & ~1u); w = (off & 1) ? (u16)((w & 0xff00) | (d & 0xff)) : (u16)((w & 0x00ff) | ((d & 0xff) << 8)); cpu_write(off & ~1u, w); }
	} else {
		if (custom_only) return;
		if (size == 0) *(volatile u32 *)a = d;
		else if (size == 2) *(volatile u16 *)a = (u16)d;
		else *(volatile u8 *)a = (u8)d;
	}
}
/* A write-back. One that crosses a page boundary (a misaligned write: UM 8.4.6.2 MA, 8.4.6.4: the slot holds the
 * whole operand at its first byte) goes out in the pieces the bus would write, a byte at an odd address, then words,
 * a last byte, so that each page's own rule takes its part: a plain write into the trapped page would fault again
 * inside this handler. A line (SIZE 3, MOVE16) is never written here: complete_wbs leaves it to the
 * restarted instruction (UM Table 8-6 note d). */
static void do_wb(u32 a, u32 d, u32 size, int slot1, int custom_only, int skip_custom)
{
	u32 e;
	if (size == 3) return;
	e = a + acc_n(size);
	if (((a ^ (e - 1)) & 0xFFFFF000u) == 0) { do_wb1(a, d, size, slot1, custom_only, skip_custom); return; }
	if (slot1) d = wb1_align(a, d, size);
	while (a < e) {
		u32 k = e - a, w = !(a & 1) && k >= 2;
		do_wb1(a, (d >> (8 * (k - (w ? 2 : 1)))) & (w ? 0xFFFFu : 0xFFu), w ? 2 : 1, 0, custom_only, skip_custom);
		a += w ? 2 : 1;
	}
}

/* the frame's write-back slots WB1 (bus controller, oldest), WB2, WB3: status, address, data offsets */
static const u8 so[3] = { 0x12, 0x10, 0x0E }, ao[3] = { 0x28, 0x20, 0x18 }, dofs[3] = { 0x2C, 0x24, 0x1C };
static int wb_line;                 /* complete_wbs found a MOVE16 line pending (TT 01): not written */
static int complete_wbs(u32 frame, int skip_custom)
{
	int s, n = 0;
	wb_line = 0;
	for (s = 0; s < 3; s++) {                    /* WB1 (bus controller, oldest), WB2, WB3 */
		u16 st = F16(so[s]);
		if (!(st & 0x80)) continue;
		/* a MOVE16 write (TT 01, only ever in WB2): "do no write-backs and allow the instruction to restart"
		 * (UM 8.4.6.7 case 5, Table 8-6 "Write Page Fault"; it reads its RAM source again). Written and counted,
		 * RTE would restart it into the same protected page for ever. */
		if ((st & 0x18) == 0x08) { wb_line = 1; continue; }
		do_wb(F32(ao[s]), F32(dofs[s]), (st >> 5) & 3, s == 0, 0, skip_custom);
		F16(so[s]) = (u16)(st & ~0x80);
		n++;
	}
	return n;
}
/* The pending write-backs of a write fault into a trapped page (UM 8.4.6.7: the handler completes them, WB1 first).
 * 1: they held the faulted write, which is done now, and RTE goes on after the instruction. 0: the instruction is
 * restarted, so the caller lets the page through once (traced): a MOVEM (CM: restarted from its saved effective
 * address; the slots into trapped pages skipped, the restarted MOVEM writes them), a MOVE16 line (wb_line), a locked
 * read-modify-write (LK: TAS, CAS, CAS2; its read cycle faulted, so its write is in no slot and the slots written
 * were earlier writes), or no slot at all (qemu's 68040 restarts every faulted write). */
static int wbs_done(u32 frame, u16 ssw)
{
	if (ssw & 0x1000) { complete_wbs(frame, 1); return 0; }
	return complete_wbs(frame, 0) && !wb_line && !(ssw & 0x0200);
}

static u16 snap[256];
static u8 replay[256];
static u32 tr_lo, tr_hi;            /* cells [tr_lo, tr_hi) of the traced custom-page write */
static u32 ex_lo, ex_hi;            /* cells [ex_lo, ex_hi) among them: the faulted access's, written for certain */
u32 trfaults_c, rdfaults_c, lowfaults_c;
/* Cells whose write matters even when it leaves the same value: they get a value no program writes
 * (*sent) before the traced instruction; a different value afterwards is a write to replay. The
 * set/clear registers use 0; the colour registers are in the list because the same 12-bit value
 * means something else with another BPLCON3 bank/LOCT, and because the copper's colour moves change
 * the palette behind the cell's back. */
static u16 sent5a;
static int strobe(u32 off, u16 *sent)
{
	switch (off) {
	case 0x05A: *sent = sent5a; return 1;   /* BLTCON0L: BLTCON0's own low byte, so "unchanged" has no effect either way */
	case 0x058: *sent = 0x5A5A; return 1;
	case 0x05E: *sent = 0xF5A5; return 1;
	case 0x024: *sent = 0x1A5A; return 1;   /* DSKLEN: the same value twice starts the DMA (DMA off, length $1A5A: unused) */
	case 0x096: case 0x09A: case 0x09C: case 0x09E: *sent = 0; return 1;
	case 0x0AA: case 0x0BA: case 0x0CA: case 0x0DA: *sent = 0xF5A5; return 1;     /* AUDxDAT: every write plays */
	case 0x030: *sent = 0xF5A5; return 1;   /* SERDAT: every write sends a character (two equal ones in a row) */
	case 0x02A: case 0x036: case 0x098: case 0x08E: case 0x090: case 0x1E4:
		*sent = 0xF5A5; return 1;     /* VPOSW, JOYTEST, CLXCON, DIWSTRT, DIWSTOP, DIWHIGH: the same value again sets LOF, the counters, CLXCON2, DIWH_ON again */
	}
	if (off >= 0x140 && off < 0x180 && ((off & 6) == 2 || (off & 6) == 4)) { *sent = 0xF5A5; return 1; }   /* SPRxCTL/SPRxDATA: (dis)arm */
	if ((off >= 0x180 && off < 0x1C0) || (off & ~2u) == 0x088) { *sent = 0xF5A5; return 1; }     /* colours; COPJMP1, COPJMP2: any write */
	return 0;
}

static int cia_tr;                  /* tracing a write to a CIA page: 1 CIA-A, 2 CIA-B */
static int cia_rd, cia_icr, cia_lo; /* tracing a read of a CIA page (bit 0 CIA-A, bit 1 CIA-B), of an ICR, of its TODLO */
u32 ciardfaults_c;
static int vbr_tr;                  /* tracing a write to the private vector table */
static u32 vbr_cpu;                 /* the CPU's VBR before it */
#define VBR_SNAP ((volatile u32 *)(MM_SCRATCH_PAGE + 0x400))   /* the table before it; below lie the cells of a traced read of Akiko */
volatile u32 *void_tr;              /* tracing a write to a page with nothing behind it (or Akiko's): its descriptor, */
u32 void_old;                       /* its value between traces */
static u32 cia_tr_a, cia_tr_n;
#ifndef RELEASE
/* Trapped writes by register and by site (diag.h struct dx_traps), to measure what the traps cost.
 * Every write counts for its register; one write in DX_SITE_SMP (a count, odd so
 * that a loop over two or four sites does not show only one of them) is looked up as a site, in four slots
 * from a hash of its PC: a hit counts it, a new site takes a free slot, else the one with the fewest samples
 * among the four loses one and the new site takes it at 0 (Misra-Gries within the four slots: a hot site keeps
 * its slot against the cold ones; lost = the samples no site holds). The sampling keeps the trap's added cost
 * at an increment and a count for most writes (a lookup, a few dozen instructions, measured 2.4 to 3.4 us per
 * write in qemu's speed set when done for every write). The stacked PC is the writing instruction's when qemu
 * restarts it; after completed write-backs (real 68040) it is the PC of the instruction executing when the
 * fault was detected, a later one (M68040 UM 8.2.1, 8.4.6). */
struct dx_traps trap_tab HIBSS;
static u32 trap_smp;
/* the site at pc in the table st of mask + 1 slots (lost: its count of samples no site holds); reg: the site's first
 * register (custom: its offset; CIA: diag.h struct dx_ciatraps' index) */
static void __attribute__((noinline)) trap_site(struct dx_site *st, u32 mask, u32 *lost, u32 pc, u32 reg, u16 ssw, int wb)
{
	u32 h = ((pc >> 1) ^ (pc >> 7)) & mask, i;
	struct dx_site *s, *m = &st[h];
	for (i = 0; i < 4; i++) {
		s = &st[(h + i) & mask];
		if (s->pc == pc) { s->n++; return; }
		if (s->n < m->n) m = s;
	}
	if (m->n && --m->n) { *lost += 2; return; }
	if (m->pc) ++*lost;
	m->pc = pc; m->n = 1; m->reg = (u16)reg;
	m->form = (u8)(((ssw >> 5) & 3) | ((ssw & 0x1000) ? 4 : 0) | (wb ? 8 : 0));
}
static inline void trap_note(u32 frame, u32 fa, u16 ssw, int wb)
{
	u32 o = (fa & 0xFFF) >> 1;
	trap_tab.reg[o]++;
	if (++trap_smp < DX_SITE_SMP) return;
	trap_smp = 0;
	trap_site(trap_tab.site, DX_SITES - 1, &trap_tab.lost, F32(2), o << 1, ssw, wb);
}
#define TRAP_NOTE(wb) trap_note(frame, lo, ssw, wb)
/* Trapped CIA writes likewise (diag.h struct dx_ciatraps: which sites take them in
 * HWProbe SPEED's Workbench part), while the table's cell "on" is set: per register (cia 1 CIA-A, 2 CIA-B; the faulted
 * address's register), one write in DX_SITE_SMP looked up as a site. Recorded on every write it cost the speed set's
 * "CIA-A DDRB write" 8 % (12955 to 14006 ns in qemu), so the cell keeps it to the measurement */
struct dx_ciatraps cia_tab HIBSS;
static u32 cia_smp;
static inline void cia_note(u32 frame, int cia, u32 fa, u16 ssw, int wb)
{
	u32 o = (u32)(cia - 1) * 16 + ((fa >> 8) & 15);
	cia_tab.reg[o]++;
	if (++cia_smp < DX_SITE_SMP) return;
	cia_smp = 0;
	trap_site(cia_tab.site, DX_CIA_SITES - 1, &cia_tab.lost, F32(2), o, ssw, wb);
}
#define CIA_NOTE(wb) do { if (cia_tab.on) cia_note(frame, cia, fa, ssw, wb); } while (0)
#else
#define TRAP_NOTE(wb) ((void)0)
#define CIA_NOTE(wb) ((void)0)
#endif
/* T1 and IPL 7 for the restarted instruction, once per instruction: a second trapped access of the
 * same instruction (a custom-page read, then its write into page 0, a CIA page or the
 * vector table) finds the frame at IPL 7 already. The IPL trace_c restores is the one of the first
 * trap; taken from the second frame it is 7, and the program runs on with no interrupt and no VIA1
 * tick (Zool 2 waits for a vertical blank in its main loop). The program's own T1 and T0 are kept beside it, T0 cleared
 * meanwhile: both set is undefined (UM table 8-2), and qemu traces nothing then. */
static void trace_one(u32 frame)
{
	u16 sr;
	if (tracing) return;
	sr = F16(0);
	trace_ipl = sr & 0xC700;
	F16(0) = (sr & 0x3FFF) | 0x8700;
	tracing = 1;
}
void trace_late(u32 frame) { trace_one(frame); }      /* for vecs.c late_set */
/* A bus error (TEA: SSW ATC = 0) inside a range of cart.S fix_tab: resumed at the range's resume address. The frame's
 * PC is set to it and the SSW's continuation bits (CP, CU, CT, CM) cleared, so RTE pops the 60-byte frame and goes
 * on there (UM 8.4.6.7) instead of restarting the faulted instruction. The pending write-backs are completed first
 * (UM 8.4.6: the handler must), except
 * those into the page of the fault address: the device's own writes, which the resume code counts from the device
 * (scsi.c esp_blind: the transfer counter). A write-back to RAM done twice (erratum 11: a write-back repeated after
 * a table walk during stacking) writes the same value again. Returns 0 outside the table (the old vector).
 * fix_tea_c: the bus errors resumed (diag.h D_FIX_TEA). */
extern const u32 fix_tab[];
u32 fix_tea_c;
static int fix_fault(u32 frame)
{
	const u32 *f;
	u32 pc = F32(2), pg = F32(0x14) & 0xFFFFF000u, s;
	for (f = fix_tab; f[0]; f += 3) {
		if (pc < f[0] || pc >= f[1]) continue;
		for (s = 0; s < 3; s++) {
			u16 st = F16(so[s]);
			u32 a = F32(ao[s]);
			if ((st & 0x80) && (a & 0xFFFFF000u) != pg) do_wb(a, F32(dofs[s]), (st >> 5) & 3, s == 0, 0, 0);
		}
		fix_tea_c++;
		F32(2) = f[2];
		F16(0x0C) &= 0x0FFF;
		return 1;
	}
	return 0;
}
/* An ATC fault on a write: bytes [*lo, *hi) of the page that faulted (pg), the first *ehi - *lo of them written by
 * the access for certain. SIZE is the original access's; a line (MOVE16) is the 16 bytes of FA's line. MA: the
 * part on the next page faulted (FA: the first byte). qemu sets no MA (its fault address is the faulted part's own)
 * and reports a MOVE16 as its first 8-byte half, SIZE long at the line's start (target/m68k m68k_copy_line): a long
 * fault on a 16-byte boundary takes the line. An access whose rest lies on the next page faults there on its own. */
static inline __attribute__((always_inline)) void acc_range(u32 fa, u16 ssw, u32 pg, u32 *lo, u32 *hi, u32 *ehi)
{
	u32 x = acc_n((ssw >> 5) & 3), l = x == 16 ? fa & ~15u : fa, e = l + x, h = x == 4 && !(fa & 15) ? l + 16 : e;
	if (ssw & 0x0800) l = pg;
	else if ((l ^ (h - 1)) & 0xFFFFF000u) h = e = (l | 0xFFFu) + 1;
	*lo = l; *hi = h; *ehi = e;
}

/* A read of the bytes [a, e) in CIA page cia (1 CIA-A, 2 CIA-B) by code at ipl, before the instruction is let through: the
 * timers and TODs counted up to now for a register from TALO on (vecs.c cia_poll), the flags of ICR taken, the TOD latched
 * for TODHI, for TODLO its latch freed in trace_c. A register read at another address than its own (cia_wrote) has its
 * byte put there. */
static __attribute__((noinline, optimize("Os"))) void cia_rd_regs(int cia, u32 a, u32 e, int ipl)
{
	volatile u8 *c = cia == 1 ? ciaa_p - 1 : ciab_p;
	if ((a & 0xF00) >= 0x400) {
		if (ipl >= 6) cus_late();                /* the frame's end first; then the one step of a poll */
		cia_poll(a);
	}
	for (; a < e; a++) {
		u32 r = a & 0xF00;
		if ((a ^ cia) & 1) continue;
		if (r == 0xD00) { cia_icr_read(cia - 1, ipl); cia_icr = 1; }
		if (r == 0xA00) tod_hi(cia - 1);
		if (r == 0x800) cia_lo |= cia;
		c[a & 0xFFF] = c[r | (cia & 1)];
	}
}
/* A MOVEM to memory at pc that faulted on its first access without CM in the SSW (qemu): the traced cells are those of
 * its registers, from the faulted one on, below it with -(An) (Xenon 2 loads COLOR00-15 with one MOVEM.L). */
static __attribute__((noinline)) void movem_range(const u16 *pc)
{
	u16 op = pc[0], m = pc[1];
	u32 n = 0;
	for (; m; m &= (u16)(m - 1)) n++;
	if (op & 0x40) n += n;
	if ((op & 0x38) != 0x20) tr_hi = ex_lo + n;
	else tr_lo = ex_hi > n ? ex_hi - n : 0;
}
/* Writes that have gone astray. Kickstart, the cartridge's code and their view (memmap.h MMX_VIEW) are write protected from the end of
 * vecs_init on (prot_set): nothing writes there rightly until a ColdReboot, which runs on the boot tables. Page 0 has two kinds of
 * longs. $0-$2F and $60-$BF, NIL, ExecBase and the vectors, are looked at after each write (low_judge) while the system runs: the
 * master bit of INTENA set, the writer below IPL 7, no takeover. A vector is written rightly as a word or long that leaves an
 * even address in RAM or ROM there, and 0 at address 0 is what the system has there itself; any other change is taken back. The rest of the
 * page is nobody's: a 68040's chip memory list begins at $1000 (exec/coldstart.asm, LOWEST_USABLE_040), so a write there is a program's that
 * uses the page as its own memory, unless one was taken back before: then the page stays closed for LOW_USE of them, as a
 * loop that clears memory from address 0 on comes there too. With interrupts off, at IPL 7 and in a takeover the page is the
 * program's (games, WHDLoad, exec's Alert, which clears INTENA's master bit first). Each place is recorded once (crash.c crash_prot). */
#define LOW_USE  64
#define LOW_KEPT(i) ((i) < 12 || (i) - 24 < 24)            /* by longs */
#define LOW_WAS  ((volatile u32 *)(MM_SCRATCH_PAGE + 0x800))
#define LOW_NOW  ((volatile u32 *)0x00DFA000)
static u32 lj_pc, lj_sr, lj_a, lj_n, urp_own;
/* n longs, each through a register (net/chkautoinc.py) */
static COLD __attribute__((noinline)) void longs(volatile u32 *d, const volatile u32 *s, u32 n)
{
	while (n--) { u32 v = *s++; __asm__ volatile("" : "+d"(v)); *d++ = v; }
}
/* the cells hold the program's view (vbr_low_fix(0)) */
static COLD __attribute__((noinline)) void low_judge(void)
{
	u32 i, v, set = 0, bad = 0, prog = (u32)vecs_prog_ram(lj_pc);
	for (i = 0; i < 48; i++) {
		if (!LOW_KEPT(i) || (v = LOW_NOW[i]) == LOW_WAS[i]) continue;
		set = 1;
		if (i ? i == 1 || lj_n == 1 || v & 1 || v < 0x400 || (!vecs_exec_ram(v) && v - MM_ROMX >= MM_LOW16 - MM_ROMX) : v) bad = 1;
	}
	if (bad) {
		longs(LOW_NOW, LOW_WAS, 12); longs(LOW_NOW + 24, LOW_WAS + 24, 24);
		low_bad = 1;
	} else if (!set) set = !LOW_KEPT(lj_a >> 2) && (!low_bad || ++low_use >= LOW_USE);
	vbr_low_fix(1);
	if (bad) crash_prot(lj_pc, lj_sr, lj_a, lj_n);
	else if (set && (prog || lj_a >= 0x400)) {
		low_open();
		puts_("[vecs] page 0 written by a program: its own memory now\n");
		(void)vbr_search(lj_pc);                      /* its MOVEC near this code rerouted (vbr.c) */
	}
}
/* a write fault in a protected page: 1 dropped. 0: user mode runs on tables of a program's own (macprog/map.c), whose fault it is */
static COLD __attribute__((noinline)) int prot_seen(u32 frame)
{
	u32 u;
	__asm__ volatile("movec %%urp, %0" : "=d"(u));
	if (!(F16(0) & 0x2000) && u != urp_own) return 0;
	crash_prot(F32(2), tracing ? F16(0) & 0x2000 : F16(0), F32(0x14), acc_n((F16(0x0C) >> 5) & 3));
	return 1;
}
volatile u32 *void_tr2;            /* the second page of a MOVEM beside void_tr's */
u32 void_old2;
static u32 nt_none;
u32 prot_pte;                       /* cart.S prot_go: the scratch page's descriptor for them, 0: nothing to do */
/* a write to a page with nothing behind it, or a protected one: dropped (do_wb), or the instruction let through
 * once onto the scratch page, traced (qemu, MOVEM); trace_c puts the page back. The scratch page is zeroed, or holds what the
 * protected page holds, which the instruction may read, or run from (so the push). A page of the cartridge's own code may hold the
 * handlers that end this: cart.S prot_go, in its data, puts the scratch page there as the last thing before RTE (trap_irq, by irq_new),
 * and vectors 2 and 9 lead to prot_v2 and prot_v9 meanwhile, which put the page back first */
static __attribute__((noinline)) int void_fault(u32 frame, u32 pg)
{
	volatile u32 *d = mm_slot(&mt, pg, 0), *s = (volatile u32 *)MM_SCRATCH_PAGE;
	u32 i, prot = *d & MM_UR;
	if (prot && !prot_seen(frame)) return 0;
	voidfaults_c++;
	if (wbs_done(frame, F16(0x0C))) return 1;
	if (void_tr && void_tr != &nt_none) {
		if (d != void_tr) { void_tr2 = d; void_old2 = *d; }
	} else {
		if (prot) {
			longs(s, (volatile u32 *)pg, 1024);
			__asm__ volatile("nop\n\tcpusha %%dc\n\tnop" ::: "memory");
		} else for (i = 0; i < 1024; i++) s[i] = 0;
		void_tr = d; void_old = *d;
	}
	if (void_old & MM_UR || prot) { prot_pte = scratch_phys | MM_CB; irq_new = -1; }
	else {
		*d = scratch_phys | MM_CB;
		/* PFLUSHA: the descriptor may be in the page table that every empty 256 KB span shares (memmap.h mm_void),
		 * so other logical pages use it too */
		__asm__ volatile("nop\n\tpflusha" ::: "memory");
	}
	trace_one(frame);
	return 1;
}
/* The write protection of Kickstart (an extension ROM too) and of the whole pages of the cartridge's code and constants; the page that
 * its data begin in stays writable. The caches are pushed before: "a page should be flushed from the cache before any
 * of the page attributes are changed" (UM 4.5: a dirty line "implies that the page is not write protected") */
COLD u32 prot_set(u32 unused)
{
	extern u8 cart_data[];
	const struct mm_rec *r = MREC;
	u32 i, k, a, n = 0;
	volatile u32 *d;
	__asm__ volatile("nop\n\tcpusha %%bc\n\tnop" ::: "memory");
	for (k = 0; k < r->n; k++) {
		const struct mm_ext *x = &r->x[k];
		if (x->kind != MMX_BLOCK && x->kind != MMX_VIEW && x->kind != MMX_ROMX) continue;
		for (i = 0; i < x->len; i += 0x1000) {
			a = x->log + i;
			if (x->kind == MMX_BLOCK && a < MM_KS && a + 0x1000 > (u32)cart_data) continue;
			if ((d = mm_slot(&mt, a, 0)) && *d & 1 && (*d & ~0xFFFu) != zero_phys) { *d |= MM_PROT; n++; }
		}
	}
	__asm__ volatile("nop\n\tpflusha" ::: "memory");
	logf_("[mmu] \017 pages write protected: Kickstart, the code and their view\n", n);
	return unused;
}
/* a long of the cartridge's code, by the cartridge itself (supervisor) */
COLD void prot_w(volatile u32 *p, u32 v)
{
	volatile u32 *d = mm_slot(&mt, (u32)p, 0);
	u32 o = *d;
	pte_put(d, o & ~4u, (u32)p);
	*p = v;
	__asm__ volatile("nop\n\tcpusha %%bc\n\tnop" ::: "memory");
	pte_put(d, o, (u32)p);
}

/* a write fault in page 0; apart from acc_take, whose registers every trapped read and write shares */
static __attribute__((noinline)) int low_fault(u32 frame)
{
	u16 ssw = F16(0x0C);
	u32 sys = !vbr_virt0 && intena & 0x4000 && ((tracing ? trace_ipl : F16(0)) & 0x0700) != 0x0700;
	/* a write into page 0: completed write-backs (real 68040, do_wb), or the instruction let
	 * through once, traced (qemu, MOVEM); vbr_low_fix keeps the guarded slots */
	lowfaults_c++;
	if (!sys && !(ssw & 0x0800) && ((F32(0x14) & 0xFFF) >= 0x400 || vecs_prog_ram(F32(2)))) {
		/* a program's first write: the page is its memory from here on (low_free), the write done */
		low_open();
		puts_("[vecs] page 0 written by a program: its own memory now\n");
		(void)vbr_search(F32(2));                     /* its MOVEC near this code rerouted (vbr.c) */
		if (!(ssw & 0x1000)) complete_wbs(frame, 0);
		return 1;
	}
	if (sys) {                                    /* low_judge looks at it when it is done */
		lj_pc = F32(2); lj_sr = F16(0); lj_a = ssw & 0x0800 ? 0 : F32(0x14) & 0xFFF; lj_n = acc_n((ssw >> 5) & 3);
		vbr_low_fix(0);
		longs(LOW_WAS, LOW_NOW, 48);
	}
	if (wbs_done(frame, ssw)) {
		if (sys) { vbr_low_fix(0); low_judge(); }
		return 1;
	}
	/* the instruction writes page 0 itself: a guarded cell (the trace vector among them) may hold the program's value
	 * until trace_c */
	vbr_low_fix(0);
	low_tr = sys ? 2 : 1;
	pte_put(pte_low, *pte_low & ~4u, 0);
	trace_one(frame);
	return 1;
}
/* The words of the private vector table that the instruction which faulted on it writes for certain when it is restarted:
 * tr_lo-tr_hi (vbr_took; no write into the custom page is traced with this one) */
static __attribute__((noinline, optimize("Os"))) void vbr_range(u32 frame)
{
	const u16 *pc = (const u16 *)F32(2);
	tr_lo = ex_lo = (F32(0x14) & 0xFFF) >> 1;
	tr_hi = ex_hi = ex_lo + (F16(0x0C) & 0x60 ? 1 : 2);
	if (*pc >> 7 == 0x4880 >> 7) movem_range(pc);
	else if (*pc >> 6 == 0xF600 >> 6) tr_hi = (tr_lo &= ~7u) + 8;   /* MOVE16 */
}
/* A read of DMACONR or INTREQR by code at level l: BBUSY and BLIT as they are now. BLIT enabled and above the reader's level: a
 * 68000 takes the interrupt before it comes to the read, so BBUSY is shown once more, BLIT not, and it is taken after this
 * read. SuperStardust's intro sets up its next blit after a wait for BBUSY; BLIT came amid it, its handler started a blit too, and the
 * program's BLTSIZH then filled over the copper list and the vectors. */
static __attribute__((noinline, optimize("Os"))) void blit_rd(int l, int ir)
{
	u16 b;
	/* rows left (vecs.c blit_gaps): BBUSY waits for them; BLIT is not there before: some are moved at each look past the
	 * blit's time, or where no tick comes to */
	if (!ir) blit_rest();
	else if (blt.on == 3 && (l > 5 || (s32)(clk_now() - blt.end) >= 0)) blit_step();
	if (l < 3) blt.hold = 0;                   /* the program itself: it has run on */
	b = blit_look() ? 0x4000 : 0;
	if (l < 3 && intena & 0x4000 && intreq & intena & 0x0040) { b = 0x4000; CW(0x01E) &= (u16)~0x0040; bz_tr = 1; }
	CW(0x002) = (u16)(dmacon | b);
}
/* The access fault contract (M68040 UM 8.4.6, Table 8-6): what acc_fault_c takes. Everything else goes to
 * the old vector (cart.S acc_orig: the program's or Kickstart's handler, else the crash record), and so does a fault
 * that the fault-loop guard (acc_fault_c, below) finds coming back without its instruction completing.
 * - An ATC fault on a write, or on the read of a locked read-modify-write (LK), into the custom page, a CIA page,
 *   page 0, the private vector table or a page with nothing behind it: the pending write-backs completed (a
 *   misaligned one split by page, do_wb), or the instruction restarted with the page let through once and traced
 *   (trace_c): MOVEM (CM), MOVE16 (a line in WB2, TT 01), TAS/CAS (LK), qemu's restarted writes (wbs_done).
 * - An ATC fault on a read of the custom page or of a CIA page: the page readable for the restarted instruction, traced.
 * - A bus error (ATC 0) inside a range of cart.S fix_tab: resumed there (fix_fault).
 * - Akiko's page: not claimed here; the first access to it goes on to acc_orig, where its module stands (cd32/akiko.c
 *   ak_first), and the later ones do not come here (cart.S acc_fault, ak_acc).
 * The page that faulted is FA's, or with MA the next one. */
static inline __attribute__((always_inline)) int acc_take(u32 frame)
{
	u16 fv = F16(6), ssw = F16(0x0C);
	u32 fa = F32(0x14), i, lo, hi, ehi, pg;
	int cia, rd;
	if ((fv >> 12) != 7) return 0;
	/* LK: the read cycle of a locked read-modify-write (TAS, CAS, CAS2), which the 68040 checks as a write: RW and
	 * LK both set (UM 8.4.6.7). It takes the write paths; as a read it would find the page readable and
	 * fault again for ever. MA: a misaligned access that faulted on its second page, FA its first byte (UM
	 * 8.4.6.2, 8.4.6.4): the page that faulted is the next one. */
	rd = (ssw & 0x0300) == 0x0100;
	pg = (fa & 0xFFFFF000u) + ((ssw & 0x0800) ? 0x1000u : 0);
	if ((ssw & 0x0400) && rd) {
		/* The custom page and the CIA pages fault on every read */
		if (pg == 0x00DFF000) {
			/* a read of the custom page: the beam position as it is now, the page readable for the
			 * restarted instruction (traced; trace_c makes it invalid again) */
			rdfaults_c++;
			if (__builtin_expect(((fa - 0x018) & 0xFFF) < 8, 0)) vb_poll(frame);   /* INTREQR, DSKBYTR (vecs.c) */
			if ((F16(0) & 0x0700) >= 0x0600) cus_late();   /* no tick at IPL 6-7: CIA timers, INTREQ, the frame's end (vecs.c) */
			if (((fa - 4) & 0xFFF) < 4 && (F16(0) & 0x0700) < 0x0300) beam_see(F32(2));   /* VPOSR, VHPOSR (vecs.c beam_lag) */
			else beam_live();
			/* DMACONR, INTREQR; the range asked as for vb_poll, so once: otherwise every read costs 4 to 8 instructions more */
			if (!(fa & 0xFFC) || (((fa - 0x018) & 0xFFF) < 8 && (fa & 4))) blit_rd(F16(0) >> 8 & 7, fa & 0xFFC);
			if ((fa & 0xFFC) == 0x088) cop_go(fa & 0xFFE);     /* COPJMP1, COPJMP2: a read strobes them too (HRM hard_2 "Starting the Copper After Reset") */
			if ((fa & 0xFFF) < 0x010 && (fa & 0xFFF) + acc_n((ssw >> 5) & 3) > 0x00E) {   /* CLXDAT: the lines the beam has passed (chips/chips.c), */
				if (co) co->cx_read();
				else {                                     /* or all kept for it (sprite.c) */
					clx_rd = 1;
					if (spr_cqn) spr_late();
				}
			}
			pte_put(pte_custom, PTE_CUS_WP, 0x00DFF000);
			rd_tr = 1;
			trace_one(frame);
			return 1;
		}
		cia = cia_page(pg);
		if (!cia || !pte_ciaa) return 0;
		/* a read of a CIA page: readable for the restarted instruction (traced) */
		ciardfaults_c++;
		acc_range(fa, ssw, pg, &lo, &hi, &ehi);
		cia_rd |= cia;
		/* a byte of PRA to DDRB at its own address is in the cell already */
		if (ehi - lo > 1 || ((lo & 0xFFF) - (cia & 1)) & 0xCFF) cia_rd_regs(cia, lo, ehi, (F16(0) >> 8) & 7);
		pte_put(cia == 1 ? pte_ciaa : pte_ciab, cia_pte_v[cia - 1], pg);
		trace_one(frame);
		return 1;
	}
	if (!(ssw & 0x0400)) return fix_fault(frame);      /* a bus error: fix_tab */
	cia = cia_page(pg);
	if (low_page(pg)) return low_fault(frame);
	if (vbr_page(pg)) {
		/* a write into the private vector table: as for a CIA page, completed write-backs (real
		 * 68040) or the instruction let through once, traced (qemu, MOVEM); trace_c compares the
		 * whole table, so a MOVEM is caught too */
		vbr_fault_c++;
		if (wbs_done(frame, ssw)) return 1;
		for (i = 0; i < 256; i++) VBR_SNAP[i] = vbr_w[i];
		/* the instruction may write slot 9 itself, and its trace comes before trace_c has put the slot right: it comes
		 * through the copy */
		__asm__ volatile("movec %%vbr, %0\n\tmovec %1, %%vbr" : "=&r"(vbr_cpu) : "r"(VBR_SNAP));
		vbr_range(frame);
		vbr_tr = 1;
		pte_put(pte_vbr, *pte_vbr & ~4u, pg);
		trace_one(frame);
		return 1;
	}
	if (cia && pte_ciaa) {
		/* a CIA register write: complete the queued write-backs (real 68040), or let the restarted
		 * instruction write the page once, traced at IPL 7 (qemu), and give the register its
		 * meaning in trace_c (the bytes [lo, hi)) */
		ciafaults_c++;
		if (wbs_done(frame, ssw)) { CIA_NOTE(1); return 1; }
		CIA_NOTE(0);
		acc_range(fa, ssw, pg, &lo, &hi, &ehi);
		/* the read cycle of a TAS or CAS as the read path takes it; else what ran until this write, as do_wb1 has it */
		if (ssw & 0x0200) { cia_rd |= cia; cia_rd_regs(cia, lo, ehi, (F16(0) >> 8) & 7); }
		else if ((lo & 0xF00) >= 0x400) cia_poll(lo);
		cia_tr = cia; cia_tr_a = lo; cia_tr_n = hi - lo;
		pte_put(cia == 1 ? pte_ciaa : pte_ciab, cia_pte_v[cia - 1] & ~4u, pg);
		trace_one(frame);
		return 1;
	}
	if (void_page(pg)) return void_fault(frame, pg);
	if (pg != 0x00DFF000) return 0;
	wfaults_c++;
	acc_range(fa, ssw, pg, &lo, &hi, &ehi);
	if (wbs_done(frame, ssw)) { TRAP_NOTE(1); return 1; }
	/* No write-back completed the write: RTE restarts the instruction (qemu's 68040 restarts it instead of
	 * queueing the write; a MOVE16 line; TAS/CAS); MOVEM restarts from its effective address (CM) */
	if (ssw & 0x1000) cmfaults_c++;
	else trfaults_c++;
	TRAP_NOTE(0);
	if (ssw & 0x0200) {
		/* TAS/CAS: its read cycle sees the beam position as it is now (the read path's rule) */
		if ((F16(0) & 0x0700) >= 0x0600) cus_late();
		beam_live();
	}
	/* Let the restarted instruction write the cells directly, traced, with interrupts masked;
	 * trace_c() then replays them through custom_write(): the cells of the faulted access ([lo, ehi),
	 * ex_lo-ex_hi) always, since a restarted 68040 instruction writes its whole operand (CAS too: the value
	 * read is written back when the compare fails, UM 7.4.5), and they keep their values meanwhile for an
	 * instruction that reads them first (TAS, CAS; on qemu, which restarts them, ADD, OR, BSET...); the other
	 * cells the instruction may write (a MOVEM: the whole page; the rest of qemu's MOVE16 line) when they
	 * changed or, for the strobe cells, were written at all. The whole page is about 30000 instructions per
	 * write on qemu, whose 68040 restarts the instruction (HWProbe SPEED) and sets no CM for a MOVEM (movem_range). */
	sent5a = CR(0x040) & 0x00FF;
	ex_lo = (lo & 0xFFF) >> 1; ex_hi = (((ehi - 1) & 0xFFF) >> 1) + 1;
	if (ssw & 0x1000) { tr_lo = 0; tr_hi = 256; }
	else { tr_lo = ex_lo; tr_hi = (((hi - 1) & 0xFFF) >> 1) + 1; if (*(const u16 *)F32(2) >> 7 == 0x4880 >> 7) movem_range((const u16 *)F32(2)); if (tr_hi > 256) tr_hi = 256; }
	for (i = tr_lo; i < tr_hi; i++) { u16 sent; snap[i] = CR(i * 2); if ((i < ex_lo || i >= ex_hi) && strobe(i * 2, &sent)) CW(i * 2) = sent; }
	pte_put(pte_custom, PTE_CUS_RW, 0x00DFF000);   /* table page noncachable serialized: in RAM now */
	cus_tr = 1;
	trace_one(frame);                            /* T1 + IPL 7 for the one instruction */
	return 1;
}

/* The fault-loop guard. A case the contract above gets wrong shows as the
 * same access fault (PC, fault address, SSW) coming back for ever: a hang that the test suite saw only as a timeout.
 * - A fault while the instruction it restarted is still traced (tracing, and T1 in the stacked SR: a restarted
 *   instruction's trace exception comes after it completes) is that instruction's next fault; the same one LOOP_N
 *   times in a row is given up (fault_loop). One instruction that traps on two pages faults twice, each time with
 *   another address or SSW. trace_c, the instruction done, clears the count.
 * - A fault taken with no trace armed (write-backs completed: RTE goes on after the writing instruction; a bus error
 *   resumed by fix_tab) cannot be told from a loop that writes one register: the same one LOOP_PROBE times in a row
 *   has the instruction at the stacked PC traced once. Its trace exception shows that it ran (a loop); the same
 *   fault under the trace counts as above.
 * Given up: the trace state dropped without replaying the instruction's writes (it made none), the count in
 * faultloops_c (diag.h D_FAULT_LOOPS), the fault passed on to the old vector, and the crash record (crash.c
 * crash_exc, also for a program's own handler) names it with PC, address and SSW. Cost on the path of a fault that
 * arms a trace (every trapped write on qemu): a test of tracing before and after, and the count cleared in trace_c. */
#define LOOP_N     16
#define LOOP_PROBE 256
static u32 lp_pc, lp_fa, lp_n;      /* the fault under the trace, its count */
static u32 lq_pc, lq_fa, lq_n;      /* the fault taken with no trace armed, its count */
static u16 lp_ssw, lq_ssw;
static int tr_drop;                 /* trace_c from fault_loop: the traced instruction did not complete */
u32 faultloops_c;
extern u32 crash_loop_pc, crash_loop_n;   /* crash.c */
#ifndef RELEASE
u32 loop_test;                      /* development builds: a fault at this address is taken doing nothing, so that it
                                     * comes back (bench/crashtest; diag.h D_LOOP_TEST); cleared when given up */
#endif
void trace_c(u32 frame), trace_off(u32 frame);
/* 1: the fault is the one before, the LOOP_N-th time in a row under the trace */
static int __attribute__((noinline)) loop_seen(u32 frame)
{
	u32 pc = F32(2), fa = F32(0x14);
	u16 ssw = F16(0x0C);
	if ((F16(6) >> 12) != 7) return 0;
	if (pc == lp_pc && fa == lp_fa && ssw == lp_ssw) return ++lp_n >= LOOP_N;
	lp_pc = pc; lp_fa = fa; lp_ssw = ssw; lp_n = 1;
	return 0;
}
static void __attribute__((noinline)) loop_probe(u32 frame, int r)
{
	u32 pc = F32(2), fa = F32(0x14);
	u16 ssw = F16(0x0C);
	if (!r) { trace_off(frame); return; }                /* not the cartridge's: on to the old vector */
	if (ln_due) ln_fit(F16(0), 0);                       /* a beam with more lines set by a program (vecs.c) */
	if (pc == lq_pc && fa == lq_fa && ssw == lq_ssw) {
		if (++lq_n >= LOOP_PROBE) { lq_n = 0; trace_one(frame); }
		return;
	}
	lq_pc = pc; lq_fa = fa; lq_ssw = ssw; lq_n = 1;
}
/* An exception other than its trace has ended the instruction that was let through (frame: that exception's, T1 set): it goes to the program's
 * handler with the program's own SR, and the page is closed again. "When the processor is in the trace mode and attempts to execute an illegal
 * or unimplemented instruction, that instruction does not cause a trace exception" (M68040 UM 8.2.6); the others: a division by 0 or
 * a CHK with an operand on such a page, a fault of the program's own on another page. Left open, the page trapped no more, and a wait for
 * the beam in the handler (WHDLoad's, at IPL 7) had no end. */
__attribute__((noinline, optimize("Os"))) void trace_off(u32 frame)
{
	if (!tracing || !(F16(0) & 0x8000)) return;
	tr_drop = 1; trace_c(frame); tr_drop = 0;
}
static int __attribute__((noinline, optimize("Os"))) fault_loop(u32 frame)
{
	faultloops_c++;
#ifndef RELEASE
	loop_test = 0;
#endif
	trace_off(frame);
	lp_pc = lq_pc = 0; lq_n = 0;
	crash_loop_pc = F32(2); crash_loop_n = LOOP_N;
	logf_("[mmu] fault loop given up: pc $\010 addr $\010 ssw $\004\n", F32(2), F32(0x14), F16(0x0C));
	return 0;
}
/* the instruction behind an INTENA or INTREQ write (vecs.c vecs_enable) has a fault of the program's own: at its own IPL, the tick dispatches.
 * Apart from acc_fault_c: with the call in it the compiler splits trace_c, 5 instructions more on every trapped read */
static COLD __attribute__((noinline)) void late_fault(u32 frame) { trace_c(frame); }
/* An address above 16 MB with nothing behind it, touched by a program (vecs.c nothing_there says when): the access ends without an exception,
 * a read gives 0, a write is dropped, as below 16 MB (void_page). An A1200 "terminates all cycles normally, except for issuing _BEER on
 * some PCMCIA access cycles" (Commodore, A1200 Functional Specification 1.6, Appendix B), and Gayle generates DTACK for
 * every range it has no other rule for (Gayle Specification 14.0). An A3000 or A4000 ends such a cycle after a time, by DSACK after RESET
 * and in exec's coldstart.asm, by BERR once its expansion.library has run (Fat Gary Specification 6-54 "Bus Timeout"; expansion/config.asm):
 * there these programs end in an exception.
 * The CPU restarts the instruction of a faulted read, so it has to find something there: the scratch page, cleared, through a
 * descriptor lent for this one instruction, traced (trace_c gives it back). The addresses from $40000000 up go through DTT0 and
 * DTT1, which are off meanwhile. An instruction can touch NT_N such pages.
 * A write's own access is in WB1 after a bus error, in WB2 after a table fault (UM 8.4.6.7, cases 3 and 5): dropped, the others completed;
 * qemu, which has none, restarts the instruction, and it writes the scratch page. */
#define NT_N 4
static u32 nt_a[NT_N], nt_pc, nt_n, nt_t0, nt_t1, nt_ptr, nt_pt, nt_none;
static struct { volatile u32 *d; u32 v; } nt_d[NT_N];
static u8 nt_on, nt_tt, nt_in;       /* descriptors lent; the TT registers off; acc_fault_c called by nt_again */
u32 nothing_c;
static COLD __attribute__((noinline)) void nt_ttr(int on)
{
	__asm__ volatile("movec %0, %%dtt0\n\tmovec %1, %%dtt1\n\tnop\n\tpflusha" :: "d"(on ? nt_t0 : nt_t0 & ~0x8000u), "d"(on ? nt_t1 : nt_t1 & ~0x8000u) : "memory");
}
/* the descriptor on the way to page a that leads nowhere, to the scratch page; 0: there is a page */
static COLD int nt_map(u32 a, int k)
{
	volatile u32 *d = (volatile u32 *)mt.w + (a >> 25);
	u32 v = nt_ptr | 2;
	if (*d & 2) {
		d = MM_TW(&mt, *d & ~0x1FFu) + ((a >> 18) & 127); v = nt_pt | 2;
		if (*d & 2) { d = MM_TW(&mt, *d & ~0xFFu) + ((a >> 12) & 63); v = scratch_phys | MM_CB; }
	}
	nt_d[k].d = 0;
	if (*d & 3) return (*d & ~0xFFFu) == scratch_phys;       /* lent already, for another address of the instruction */
	nt_d[k].d = d; nt_d[k].v = *d;
	*d = v;
	return 1;
}
static COLD __attribute__((noinline)) void nt_end(void)
{
	int k;
	for (k = NT_N - 1; k >= 0; k--) if (nt_d[k].d) { *nt_d[k].d = nt_d[k].v; nt_d[k].d = 0; }
	if (nt_tt) { nt_tt = 0; nt_ttr(1); }
	else __asm__ volatile("nop\n\tpflusha" ::: "memory");
	nt_on = 0;
	if (!tr_drop) nt_n = 0;                      /* the instruction is done */
}
COLD int nothing_take(u32 frame)
{
	u16 ssw = F16(0x0C);
	u32 fa = F32(0x14), pg = (fa & ~0xFFFu) + (ssw & 0x0800 ? 0x1000 : 0), i, n = 0, tt = 0;
	/* data accesses of a program or the system, TT 0, TM 1 or 5 (UM 8.4.6.2); the cartridge's own code, $F00000 on, keeps its faults */
	if ((F16(6) >> 12) != 7 || (ssw & 0x1B) != 1 || pg < MM_LOW16 || F32(2) - MM_BLOCK < MM_KS - MM_BLOCK) return 0;
	if (!(ssw & 0x0400) && pg < 0x40000000u) return 0;            /* a bus error where the tables have a page: RAM */
	if (!nt_pt) {
		if (!(nt_ptr = mm_alloc(&mt, 512)) || !(i = mm_alloc(&mt, 256))) return 0;
		nt_pt = i;
		for (i = 0; i < 128; i++) MM_TW(&mt, nt_ptr)[i] = nt_pt | 2;
		for (i = 0; i < 64; i++) MM_TW(&mt, nt_pt)[i] = scratch_phys | MM_CB;
	}
	if (!(ssw & 0x0100)) {
		int s;
		for (s = 0; s < 3; s++) if (F16(so[s]) & 0x80 && (F32(ao[s]) ^ fa) < 0x10000) { F16(so[s]) &= (u16)~0x80; n++; }
		complete_wbs(frame, ssw >> 12 & 1);
		if (n && !(ssw & 0x1200)) { nothing_c++; return 1; }
	}
	if (F32(2) != nt_pc) { nt_pc = F32(2); nt_n = 0; }
	if (nt_n == NT_N) { nt_n = 0; return 0; }
	nt_a[nt_n++] = pg;
	for (i = 0; i < 1024; i++) ((volatile u32 *)MM_SCRATCH_PAGE)[i] = 0;
	nt_on = 1;
	for (i = 0; i < nt_n; i++) {
		if (!nt_map(nt_a[i], (int)i) && nt_a[i] < 0x40000000u) { nt_end(); nt_n = 0; return 0; }
		tt |= nt_a[i] >> 30;
	}
	__asm__ volatile("movec %%dtt0, %0\n\tmovec %%dtt1, %1" : "=d"(nt_t0), "=d"(nt_t1));
	if (tt) { nt_tt = 1; nt_ttr(0); }
	else __asm__ volatile("nop\n\tpflusha" ::: "memory");
	if (!void_tr) void_tr = &nt_none;            /* so trace_c comes to nt_end */
	nothing_c++;
	trace_one(frame);
	return 1;
}
int acc_fault_c(u32 frame);
extern u8 stop_n; extern int stop_trace(u32 frame);     /* vecs.c "A program in STOP" */
/* a fault of the instruction behind a STOP, whose frame vecs.c stop_wake gave T1: without it, and with it again where the instruction is restarted untraced */
static __attribute__((noinline, optimize("Os"))) int stop_fault(u32 frame)
{
	const u32 pc = F32(2);
	const int own = stop_trace(frame);
	const u8 n = stop_n;
	int r;
	stop_n = 0; r = acc_fault_c(frame); stop_n = n;
	if (own && r && !tracing && F32(2) == pc) { F16(0) |= 0x8000; if (n < 255) stop_n++; }
	return r;
}
/* a fault of the instruction that such a page is lent to: the handlers need the Mac's registers behind DTT0 */
static COLD __attribute__((noinline)) int nt_again(u32 frame)
{
	int r;
	if (nt_tt) nt_ttr(1);
	nt_in = 1; r = acc_fault_c(frame); nt_in = 0;
	if (nt_on && nt_tt) nt_ttr(0);
	return r;
}
int acc_fault_c(u32 frame)
{
	int r;
	trap_fr = frame;
	if (F16(0) & 0x8000) {
		if (tracing) {
			if (nt_on && !nt_in) return nt_again(frame);
			if (loop_seen(frame)) return fault_loop(frame);
		} else if (stop_n) return stop_fault(frame);
	}
#ifndef RELEASE
	if (loop_test && F32(0x14) == loop_test && (F16(6) >> 12) == 7) r = 1;
	else
#endif
	r = acc_take(frame);
	if (!r || !tracing) loop_probe(frame, r);
	if (!r && irq_late & LATE_T1) late_fault(frame);    /* left by trace_off: a frame without the trace bit */
	return r;
}

/* The private vector table write protected again, what the traced instruction wrote taken (nothing for certain when it did not
 * complete) */
static __attribute__((noinline, optimize("Os"))) void vbr_shut(void)
{
	u32 i;
	__asm__ volatile("movec %0, %%vbr" :: "r"(vbr_cpu));
	pte_put(pte_vbr, *pte_vbr | 4u, (u32)vbr_tab & ~0xFFFu);
	for (i = 0; i < 256; i++) vbr_took(i, VBR_SNAP[i], tr_lo, tr_drop ? 0 : tr_hi);
}
/* A program's own trace of the instruction that the port has just completed (cart.S trace_hook, a Line-A site; vecs.c
 * exc_report). M68040 UM 8.2.6: "The execution of a traced instruction is not complete until trace exception processing is
 * complete", also behind an access fault, and an emulated instruction has it emulated. The frame becomes the trace's, format 2
 * (at: the address of an instruction carried out, whose frame has format 0; 0: a trace's frame), and a second one below it
 * enters the program's vector 9 as the CPU does: supervisor, no trace, the program's IPL; an interrupt that is due comes before the
 * handler's first instruction, behind the trace. Returns that frame; 0: T0 alone, and the instruction changes no flow; 1: no
 * room for the handler. trace_ipl: the program's T1, T0 and IPL; T1 for a trace that is not the port's. */
__attribute__((noinline, optimize("Os"))) u32 trace_give(u32 frame, u32 at)
{
	/* what T0 traces of what can come to a trapped page (UM 8.2.6): JSR, JMP; RTE, RTD, RTS, RTR; BSR; MOVE to SR; MOVES,
	 * CAS.L; CAS.B; CAS.W */
	static const u16 fl[] = { 0xFF80, 0x4E80, 0xFFF8, 0x4E70, 0xFF00, 0x6100, 0xFFC0, 0x46C0, 0xFF00, 0x0E00, 0xFFC0, 0x0AC0, 0xFFC0, 0x0CC0 };
	u32 i;
	if (at) {
		frame -= 4;
		F32(0) = F32(4); F16(4) = F16(8);
		F16(6) = 0x2024; F32(8) = at;
	} else if (!(trace_ipl & 0x8000)) {
		for (i = 0; (*(const u16 *)F32(8) & fl[i]) != fl[i + 1]; ) if ((i += 2) == sizeof fl / 2) return 0;
	}
	if (frame < 60) return 1;                      /* cart.S EXC_ROOM */
	i = F16(0);
	frame -= 8;
	F16(0) = (u16)((i & 0x17FF) | 0x2000);
	F32(2) = m68k_handler(9);
	F16(6) = 0x0024;
	return frame;
}
void trace_c(u32 frame)
{
	u32 i;
	trap_fr = frame;
	if (!tracing) { trace_ipl = stop_n && stop_trace(frame) ? 0 : 0x8000; return; }
	/* "If an instruction forces an exception as part of its normal execution, the forced exception processing occurs before the trace
	 * exception is processed" (UM 8.2.6; qemu gives no trace then): on to that one's handler here, which ends the trace (trace_off) */
	if (!(F16(0) & 0x8000) && (F32(2) == (u32)exc_hook || F32(2) == (u32)exc_hook2)) { trace_ipl = 0; return; }
	tracing = 0;
	lp_n = 0;                                   /* the instruction completed (fault-loop guard) */
	F16(0) = (u16)((F16(0) & 0x38ff) | trace_ipl);
	if (irq_late) { irq_late &= (u16)~LATE_T1; irq_new = -1; }   /* the one behind an INTENA or INTREQ write (vecs.c vecs_enable) */
	/* every kind the instruction trapped for (one instruction can take several: a custom-page read
	 * on VBR 0 and a write into page 0 or a CIA page) */
	if (low_tr) {
		pte_put(pte_low, *pte_low | 4u, 0);
		if (low_tr > 1) low_judge();
		else vbr_low_fix(1);
		low_tr = 0;
	}
	if (vbr_tr) {
		vbr_tr = 0;
		vbr_shut();
	}
	if (void_tr) {
		*void_tr = void_old;
		if (void_tr2) { *void_tr2 = void_old2; void_tr2 = 0; }
		if (vbr_w[9] != (u32)trace_hook) { vbr_w[2] = (u32)acc_fault; vbr_w[9] = (u32)trace_hook; }      /* another exception ended it: cart.S prot_v9 did not run */
		if (nt_on) nt_end();
		if (ak_acc) ak->traced(tr_drop);
		void_tr = 0;
		__asm__ volatile("nop\n\tpflusha" ::: "memory");                /* the shared page table: as above */
	}
	/* the write before the read's end: cia_wrote takes the byte the program wrote out of the cell, which the read's end
	 * fills again (Chuck Rock II acknowledges its keys by bclr #3,$BFED01) */
	if (cia_tr) {
		int b = cia_tr - 1;
		cia_tr = 0;
		cia_restore(b);
		if (!tr_drop) cia_wrote(b, cia_tr_a, cia_tr_n);
	}
	if (cia_rd) {
		int b;
		if (cia_icr) icr_out(6);           /* ICR shows what its read left */
		for (b = 0; b < 2; b++) {
			if ((cia_lo >> b) & 1) tod_free(b);
			if ((cia_rd >> b) & 1) cia_restore(b);
		}
		cia_rd = cia_icr = cia_lo = 0;
	}
	if (cus_tr || rd_tr) pte_put(pte_custom, PTE_CUS_INV, 0x00DFF000);
	rd_tr = 0;
	if (bz_tr) { bz_tr = 0; ir_show(); irq_new = -1; }
	if (!cus_tr) return;                         /* a read, or none */
	cus_tr = 0;
	/* two passes: every strobe cell gets its value back before any replay, since a replayed
	 * write may read other cells (an INTREQ ack reads AUDxDAT, paula.c kick) */
	for (i = tr_lo; i < tr_hi; i++) {
		u16 v = CR(i * 2), off = (u16)(i * 2), sent;
		if (i >= ex_lo && i < ex_hi) { CW(off) = snap[i]; replay[i] = !tr_drop || v != snap[i]; }   /* as complete_wbs: the old value until custom_write */
		else if (strobe(off, &sent)) {
			CW(off) = snap[i];
			replay[i] = v != sent;
		} else replay[i] = v != snap[i];
		snap[i] = v;
	}
	for (i = tr_lo; i < tr_hi; i++) if (replay[i]) cpu_write(i * 2, snap[i]);
	/* above the chips' cells only the chip set Chunky has registers */
	if (sg_p && !tr_drop) for (i = ex_lo < 256 ? 256 : ex_lo; i < ex_hi; i++) sg_p->wr((u32)i * 2, CR(i * 2));
	if (ln_due) ln_fit(F16(0), 0);              /* as loop_probe */
}

/* ---------------- MMU ---------------- */
COLD void chip_init(void)
{
	build_filltab();
}

/* CPU Caches (CPU Options, m68k.c cpu_settings): 0 Copyback (RAM pages copyback, both caches on),
 * 1 Write-Through (RAM pages write-through: memory holds every write at once, so code a program
 * writes and then runs is fetched as written once the instruction cache misses), 2 Data Only
 * (write-through, instruction cache off: self-modifying code runs as on a 68000), 3 Instruction
 * Only (data cache off, as on a 68020), 4 Disabled (both off, as on a 68000). The RAM pages of the
 * full tables get the mode (memmap.h mm_build, argument ram); cart.S mmu_on sets CACR from
 * mmu_cacr_and/or; exec's CacheControl cannot switch on what the setting leaves off (m68k.c
 * cc_allow). The caches are also pushed at the end of every disk DMA (floppy/drive.c). */
int cache_mode;
u32 mmu_cacr_and = 0xFFFFFFFF, mmu_cacr_or = 0x80008000;

/* 24-bit addressing (HWX[7] bit 8, memmap.h MM_A24; turned on with a 68000/68010/68EC020 CPU choice):
 * programs of that time keep flags in the top byte of addresses, which a 68000 ignores. The user
 * tables (URP) map every 16 MB of the address space onto the low 16 MB: one pointer table whose 128
 * entries are the full tables' entries for 0-16 MB, twice, under every root entry. Supervisor mode
 * keeps the full tables (SRP) and the TT registers turn supervisor only (S field 01, M68040 UM
 * 3.3.1), so user-mode accesses above 16 MB go through the user tables too. The Mac I/O and video
 * pages that task-level drivers use (macscsi.device, serial.device, audio.device: $50F00000-$50F3FFFF;
 * Mac.card: the video RAM $F9000000-$F91FFFFF and the DAFB registers $F9800000-$F983FFFF) are mapped
 * at their own addresses in the user tables, noncachable serialized: a top byte of $50 or $F9 does
 * not mirror. RAM above 16 MB is not given to exec then (vecs.c add_fast_ram). Returns the user root
 * table, 0 when the room ran out. */
int mmu_a24;
static volatile u32 *vid_pt;             /* the video RAM's page tables of user mode, one behind the other */

/* cart.S aline_hook (vector 10): a Line-A site's write that is not to a plain register of
 * the custom page, completed as the write trap completes a write-back (do_wb, at IPL 7): custom_write for a register
 * with side effects, the cells' rules for a CIA page, page 0 and the vector table, dropped on a page with nothing
 * behind it, a plain write elsewhere. size as the SSW has it (2 word, 0 long); sr the stacked SR: from user mode with
 * 24-bit addressing the address is its low 24 bits (every 16 MB maps the low 16 MB there). */
void aline_wb(u32 a, u32 d, u32 size, u32 sr)
{
	if (mmu_a24 && !(sr & 0x2000)) a &= 0x00FFFFFFu;
	do_wb(a, d, size, 0, 0, 0);
}
static u32 mmu_user_tables(void)
{
	volatile u32 *root = (volatile u32 *)mt.w, *ur, *p24, *pio, *pvid, *src;
	u32 urp, x24, xio, xvid, i, k;
	static const u32 io[3][2] = { { 0x50F00000u, 0x50F40000u }, { 0xF9000000u, 0xF9200000u }, { 0xF9800000u, 0xF9840000u } };
	if (!(root[0] & 2) || !(urp = mm_alloc(&mt, 512)) || !(x24 = mm_alloc(&mt, 512)) || !(xio = mm_alloc(&mt, 512)) || !(xvid = mm_alloc(&mt, 512)))
		return 0;
	src = MM_TW(&mt, root[0] & ~0x1FFu);
	ur = MM_TW(&mt, urp); p24 = MM_TW(&mt, x24); pio = MM_TW(&mt, xio); pvid = MM_TW(&mt, xvid);
	for (i = 0; i < 128; i++) {                    /* through a register: net/chkautoinc.py */
		u32 v = src[i & 63];
		__asm__ volatile("" : "+d"(v));
		p24[i] = v; pio[i] = v; pvid[i] = v;
		ur[i] = x24 | 2;
	}
	ur[0x50000000u >> 25] = xio | 2;
	ur[0xF9000000u >> 25] = xvid | 2;
	for (k = 0; k < 3; k++) {
		volatile u32 *ptr = k ? pvid : pio;
		u32 a;
		for (a = io[k][0]; a < io[k][1]; a += 0x40000) {
			u32 pt = mm_alloc(&mt, 256);
			volatile u32 *d;
			if (!pt) return 0;
			d = MM_TW(&mt, pt);
			if (a == 0xF9000000u) vid_pt = d;
			for (i = 0; i < 64; i++) d[i] = (a + i * 0x1000) | MM_NCS;
			ptr[(a >> 18) & 127] = pt | 2;
		}
	}
	return urp;
}

/* page descriptor slot of logical a in the full tables (tables taken as needed); 0: no room */
static volatile u32 *mmu_pte(u32 a) { return mm_slot(&mt, a, 1); }
/* the same for Mac.card (p96/front.h RF_PTE), in supervisor mode; with 24-bit addressing a page of the video RAM: that of user mode */
volatile u32 *rtg_pte(u32 a) { return mmu_a24 && a - 0xF9000000u < 0x200000u ? vid_pt + ((a - 0xF9000000u) >> 12) : mmu_pte(a); }

/* A program that has the machine and translates with tables of its own (mmu_v: TC with E set, the root in URP) runs on the
 * cartridge's, but a page of chip RAM that its tables make noncachable is so here too: it may write code there and run it with
 * the caches on and push nothing, as WHDLoad's programs do in their BaseMem (its docs, cache.html: "marked as NonCachable and
 * the Data and Instruction Cache are enabled in the CACR"). At its end the setting's mode comes back. A change of the program's
 * tables while it runs is seen by the tick in its descriptor of page $1000 (cm_d, cm_v). The caches are pushed behind the change:
 * until then an access to such a page pushes the line it hits (UM 4.3.2). Tables: UM 3.2.2, 3.2.3; P (4 or 8 KB) 3.1.3 */
volatile u32 *cm_d;
u32 cm_v;
static COLD u32 prog_l(u32 a) { return vecs_prog_ram(a) ? *(volatile u32 *)a : 0; }
COLD void mmu_modes(void)
{
	u32 a, d, q, on = vbr_virt0 && mmu_v[3] & 0x8000 && mmu_v[12] != mmu_v[1], p = mmu_v[3] >> 14 & 1, ram = cache_mode == 0 || cache_mode == 3 ? MM_CB : MM_WT;
	if (!cm_d && !on) return;
	cm_d = 0;
	for (a = 0; a < MREC->chip; a += 0x1000) {
		volatile u32 *s = mmu_pte(a);
		d = on ? prog_l(mmu_v[12] & ~0x1FFu) : 0;
		if (d & 2) d = prog_l((d & ~0x1FFu) + (a >> 18) * 4);
		if (d & 2) {
			q = (d & ~(0xFFu >> p)) + (a >> (12 + p) & (63 >> p)) * 4;
			d = prog_l(q);
			if (a == 0x1000) { cm_d = (volatile u32 *)q; cm_v = d; }
		} else d = 0;
		d = (*s ^ ((d & 0x41) == 0x41 ? 0x60 : ram)) & 0x60;
		__asm__ volatile("eor.l %1, %0" : "+m"(*s) : "d"(d));       /* one instruction: the tick clears M bits */
	}
	__asm__ volatile("nop\n\tpflusha\n\tcpusha %%bc\n\tnop" ::: "memory");
}

/* M bit self-check: the 68040 sets M (bit 4) in a page descriptor at the first
 * write through the page (M68040 UM 3.2.2.3), also when the page's ATC entry was made by a read before it (UM 3.3). qemu 11.1.2
 * did not: a read entered a clean writable page into its TLB with write permission, so the write after it found the
 * entry and set no M (target/m68k/helper.c get_physical_address; qemu issue 3486; qemupatches/qemu-m68k-tlb-modified.patch).
 * Every start checks it on the page at $BFF000 (cia_none_page, plain RAM nothing has used yet), at IPL 7: U and M
 * cleared, the page flushed, a read, the descriptor, a write of the value read, the descriptor (the tables are
 * noncachable, memmap.h MM_NCS: the descriptor read is the table walk's write). Logged; mbit_self (diag.h
 * D_MBIT_SELF) holds the result for the renderer (G3b) and HWProbe: 1 right (M clear after the read, set after the
 * write), 2 M still clear after the write, 3 M set by the read, 0 not run. bench/traptest checks the same in user
 * mode through chip_mod_pages. mmu_enable runs in the exec task (user mode): the check through crash_super. */
u32 mbit_self;
static volatile u32 *mbit_d;
static COLD void mbit_run(void)
{
	volatile u32 *d = mbit_d, *p = (volatile u32 *)0x00BFF000;
	u32 v, mr, mw;
	*d &= ~0x18u;
	atc_flush(0x00BFF000);
	v = *p;
	mr = *d & 0x10;
	*p = v;
	__asm__ volatile("nop" ::: "memory");
	mw = *d & 0x10;
	mbit_self = mr ? 3 : mw ? 1 : 2;
}
static COLD void mbit_check(void)
{
	if (!(mbit_d = mmu_pte(0x00BFF000))) return;
	crash_super(mbit_run);
	puts_("[mmu] M bit after a read: "); puts_(mbit_self == 3 ? "set" : "clear");
	puts_(", after a write: "); puts_(mbit_self == 2 ? "clear" : "set");
	puts_(mbit_self == 1 ? " (right)\n" : " (wrong: modified pages are not seen)\n");
}

/* Build the full tables of the layout (memmap.h, MM_REC_ADDR) with the custom page write protected
 * (writable alias $DFE000), page 0 and the cartridge's vector table likewise, the CIA pages invalid, and
 * switch to them. Returns 0, or 1 when the table room ran out (RAM above 16 MB cut short:
 * mmu_mapped). */
#define RTG_TABS (512 + 17 * 256)        /* the tables of 4 MB from any page on */
SMALL int mmu_enable(void)
{
	const struct mm_rec *r = MREC;
	u32 i;
	int res;
	u32 pg_ram = cache_mode == 0 || cache_mode == 3 ? MM_CB : MM_WT;
	static const u32 cand[5] = { 0xFFFFFFFF, 0xFFFFFFFF, ~0x00008000u, ~0x80000000u, ~0x80008000u };
	static const u32 cor[5] = { 0x80008000, 0x80008000, 0x80000000, 0x00008000, 0 };
	if (cache_mode >= 0 && cache_mode <= 4) { mmu_cacr_and = cand[cache_mode]; mmu_cacr_or = cor[cache_mode]; }
	intena = 0x4004; intreq = 0; dmacon = 0x0200; adkcon = 0;
	for (i = 0; i < 32; i++) aga_setcol(aga_pal, i, CR(0x180 + i * 2), 0, 0);    /* colours written before the trap */
	CW(0x01C) = intena; CW(0x01E) = 0; CW(0x002) = dmacon; CW(0x010) = 0;
	cells_phys = MM_BPHYS(r, MM_CUSTOM_CELLS);
	scratch_phys = MM_BPHYS(r, MM_SCRATCH_PAGE);
	for (i = 0; i < 1024; i++) ((volatile u32 *)MM_ZERO_PAGE)[i] = 0;   /* writable under the boot tables */
	for (i = 0; i < MM_MAXX; i++) mmu_mapped[i] = 0;
	/* Data cache modes (memmap.h mm_build). Nothing but the CPU reads or writes Amiga RAM
	 * (macscsi.device is PIO, the sound chip is fed through its FIFO, the Mac framebuffer is behind
	 * DTT1; the one DMA master, the Ethernet chip, works in pages that net/macether.c makes
	 * noncachable), and the 040 caches are physically tagged (M68040 UM 4.1), so copyback is coherent
	 * for RAM, aliases included. Exceptions, write-through or noncachable for the reason given:
	 * - the translation tables ($F53000-$F7EFFF): the table walker reads memory, not the cache, and
	 *   the access-fault/trace path toggles the WP bit of the custom page's descriptor;
	 * - the custom chip cells ($DFF000, write protected, alias $DFE000): the write-fault path
	 *   snapshots and compares the cells around a traced MOVEM; write-through keeps every cell in RAM
	 *   too, at no cost worth having (a few register writes per frame);
	 * - the CIA cells ($BFD000/$BFE000, invalid, aliases $DFC000/$DFD000), like the custom page;
	 * - the handoff page $F7F000 (HWINFO, RTGINFO, the layout record): state kept across ColdReboot
	 *   and read by the next exec cold start with the data cache off (exceptions.asm 507-536:
	 *   TypeOfCPU clears CACR and runs CINVA, no push), so it must be in RAM whatever reset path is
	 *   taken. */
	mm_tab_init(&mt, MM_FULL_TAB, MM_BPHYS(r, MM_FULL_TAB), MM_TAB_END - MM_FULL_TAB);
	mt.size -= RTG_TABS;                             /* kept from the RAM for the window of Mac.card's board memory (p96/front.h) */
	res = mm_full(&mt, r, mmu_mapped, pg_ram);
	mt.size += RTG_TABS;
	zero_phys = MM_BPHYS(r, MM_ZERO_PAGE);
	pte_custom = mmu_pte(0x00DFF000);
	*pte_custom = PTE_CUS_INV;                       /* custom page: reads and writes trap */
	pte_ciaa = mmu_pte(0x00BFE000); cia_pte_v[0] = *pte_ciaa | MM_WP; *pte_ciaa = MM_NEVER;   /* CIA pages: likewise */
	pte_ciab = mmu_pte(0x00BFD000); cia_pte_v[1] = *pte_ciab | MM_WP; *pte_ciab = MM_NEVER;
	/* $BFF000-$BFFFFF: neither CIA decodes it (Amiga Hardware Reference Manual, appendix F: CIA-A is
	 * selected while A12 is low, CIA-B while A13 is low), so nothing is trapped there; it is plain RAM
	 * instead of the read-only zero page, since a program's supervisor stack can reach it (Turrican 3
	 * under WHDLoad 18.2: SSP $BFF008), and an exception frame stacked into a write-protected page
	 * halts the CPU (M68040 User's Manual, access error exception: a fault while
	 * its frame is stacked is a double bus fault) */
	for (i = 0; i < 1024; i++) ((volatile u32 *)cia_none_page)[i] = 0;
	*mmu_pte(0x00BFF000) = mm_phys(r, (u32)cia_none_page) | pg_ram;
	pte_low = mmu_pte(0); *pte_low |= MM_WP;          /* page 0: write protected (vbr.c vbr_guard_low; low_free) */
	pte_ak = mmu_pte(AK_PAGE);                       /* its own page table: cd32/akiko.c ak_on changes it alone */
	*ak_hook[0] = (u32)ak_hook[2];                   /* a program of the start before may have used Akiko (mmu_on pushes the caches) */
	logf_("[mmu] full tables: \017 of \017 bytes at $\010 (physical $\010)\n", mt.next, mt.size, MM_FULL_TAB, mt.p);
	for (i = 0; i < r->n; i++)
		if (mmu_mapped[i] < r->x[i].len) {
			puts_("[mmu] table room used up: RAM from $"); hex(r->x[i].log + mmu_mapped[i], 8); puts_(" on stays unmapped and unused\n");
			break;
		}
	acc_orig = vbr_w[2];                             /* the private vector table (vbr.c) */
	vbr_set(2, (u32)acc_fault);
	vbr_set(9, (u32)trace_hook);
	/* vbr_tab's page: write protected, so that a program writing vectors at the VBR it read goes
	 * into the Amiga table (vbr_wrote); the cartridge writes through the alias at $DFB000 */
	pte_vbr = mmu_pte((u32)vbr_tab);
	*pte_vbr |= MM_WP;
	*mmu_pte(0x00DFB000) = mm_phys(r, (u32)vbr_tab & ~0xFFFu) | MM_CB;
	{
		u32 urp = 0;
		if (mmu_a24 && !(urp = mmu_user_tables())) puts_("[mmu] no room for the 24-bit user tables\n");
		if (urp) puts_("[mmu] 24-bit addressing in user mode: every 16 MB maps the low 16 MB\n");
		mmu_on(mt.p, urp ? urp : mt.p, urp ? MM_TT0_SUPER : MM_TT0, urp ? MM_TT1_SUPER : MM_TT1);
		urp_own = urp ? urp : mt.p;
		if (!urp) mmu_a24 = 0;
		flush_all = (flush_all & 1) | (urp ? 2 : 0);    /* the aliases' ATC entries: PFLUSHA (atc_flush) */
	}
	mbit_check();
	cw = (volatile u16 *)0x00DFE000;
	vbr_w = (volatile u32 *)0x00DFB000;
	ciaa_p = (volatile u8 *)0x00DFD001; ciab_p = (volatile u8 *)0x00DFC000;
	return res != MME_OK;
}

/* The M-bit collector: one owner for the M bits of the page descriptors. The 68040 sets
 * M (bit 4) in a page descriptor at the first write through the page (M68040 UM 3.2.2.3); a user that read and cleared
 * M itself took the bit from every other user of the page. Each user (vecs.h MBU_*, up to 8) has a bitmap over the
 * collector's regions (chip RAM with its mirrors below 2 MB; the Picasso96 board memory in system RAM), kept
 * transposed: a byte per page, bit id for user id, in exec memory (vecs.c mb_alloc; mb_set 0 before it or when it
 * failed), so that noting a page for every user is one store and taking it one BCLR; a further region outside mb_set,
 * mb_xr, holds the fast RAM pages during a takeover under WHDLoad (sav.c sav_base, its bytes in the save states'
 * memory: none taken at boot). mb_take(id, ...) reads each
 * page's descriptor: an M that is set is cleared (BCLR, so an interrupting take cannot see the same M), the page
 * flushed (atc_flush_n: PFLUSH (An) per page, PFLUSHA above ATC_FEW pages, with 24-bit user tables and while "flush
 * all" is set), so that the next write through it sets M again (an ATC entry keeps its own M; M68040 UM 3.3), and
 * the page's byte set for every user but id; else the page counts as written for id when its own bit was set (cleared
 * by BCLR: an interrupt's take may set bits meanwhile). A page outside the regions: its M alone, as before the
 * collector. Supervisor mode (MOVEC, PFLUSH). Users: the renderer (vecs.c pg_look), the diagnostic table's
 * collector (chip_mod_pages: bench/traptest, HWProbe SPEED), rtg_shadow, the copper list reuse (vecs.c cl_look), the
 * idle frames' sprite pages, the save states (sav.c); ids 6-7 free for later users. */
struct mb_set *mb_set;
struct mb_reg mb_xr;
/* the byte of page a (0: outside the regions); *pe: the end of a's run, within a's 256 KB: where its region ends, or
 * outside them where the next one starts (e 0: the end of the address space) */
static u8 *mb_byte(u32 a, u32 *pe)
{
	struct mb_set *s = mb_set;
	u32 k, e = (a | 0x3FFFFu) + 1, lo, re;
	if (s) for (k = 0; k <= MB_REGIONS; k++) {
		const struct mb_reg *g = k < MB_REGIONS ? &s->r[k] : &mb_xr;
		if (!g->n) continue;
		lo = g->lo; re = lo + (g->n << 12);
		if (a - lo < re - lo) {
			*pe = re - 1 < e - 1 ? re : e;
			return g->b + ((a - lo) >> 12);
		}
		if (lo > a && lo - 1 < e - 1) e = lo;
	}
	*pe = e;
	return 0;
}
/* The walk over i pages from descriptor d and byte p (p moves on by ps: 1, or 0 for a zero byte outside the regions),
 * page address a, in asm, 10 instructions a page not written: a page whose M it clears (one read of the descriptor
 * first: resident, PDT 01 (memmap.h), and M) gets every other user's bit (ST, then BCLR of its own) and goes into fl
 * (nf); a page whose own bit it clears counts too (n); with bm (not 0) it stops at each written page (i not 0). The
 * operands it changes are early clobbers: written before bm is read, none may share a register with an input */
#define MB_WALK(d, p, i, a, nf, n, id, ps, fl, bm) do { u32 _t; __asm__ volatile( \
	"1:	moveq	#0x11,%5\n" \
	"	and.l	(%0),%5\n" \
	"	cmp.l	#0x11,%5\n" \
	"	beq.s	2f\n" \
	"3:	bclr	%7,(%1)\n" \
	"	bne.s	4f\n" \
	"5:	add.l	#0x1000,%3\n" \
	"	addq.l	#4,%0\n" \
	"	add.l	%8,%1\n" \
	"	subq.l	#1,%2\n" \
	"	bne.s	1b\n" \
	"	bra.s	7f\n" \
	"2:	bclr	#4,3(%0)\n"                               /* M cleared; already clear: an interrupt's take had it */ \
	"	beq.s	3b\n" \
	"	st	(%1)\n" \
	"	bclr	%7,(%1)\n" \
	"	moveq	#%c10,%5\n" \
	"	cmp.l	%4,%5\n" \
	"	bls.s	6f\n" \
	"	move.l	%3,(%9,%4.l*4)\n" \
	"6:	addq.l	#1,%4\n" \
	"4:	addq.l	#1,%6\n" \
	"	tst.l	%11\n" \
	"	beq.s	5b\n" \
	"7:\n" \
	: "+&a"(d), "+&a"(p), "+&d"(i), "+&d"(a), "+&d"(nf), "=&d"(_t), "+&d"(n) \
	: "di"(id), "a"(ps), "a"(fl), "i"(ATC_FEW), "rm"(bm) \
	: "memory", "cc"); } while (0)
/* the chip RAM's page tables for mb_fast, taken once: the full tables map chip RAM at mmu_enable and keep those page
 * tables until the next start (mm_slot makes a new one only for a span on the shared empty one), as pte_low and the
 * other descriptor pointers of mmu_enable are kept */
COLD void mb_tables(struct mb_set *s)
{
	u32 k;
	for (k = 0; k < s->cend >> 18; k++) s->pt[k] = mm_slot(&mt, k << 18, 0);
}
/* the usual take: [lo, hi) within one 256 KB of chip RAM (a page table, region 0), no bitmap; else -1 */
static inline __attribute__((always_inline)) u32 mb_fast(u32 id, u32 lo, u32 hi)
{
	struct mb_set *s = mb_set;
	u32 a, i, n = 0, nf = 0, fl[ATC_FEW], z = 0;
	volatile u32 *d;
	u8 *p;
	if (!s || hi > s->cend || hi <= lo || ((lo ^ (hi - 1)) >> 18)) return ~0u;
	a = lo & ~0xFFFu;
	if (!(d = s->pt[a >> 18])) return 0;
	d += (a >> 12) & 63;
	p = s->r[0].b + (a >> 12);
	i = ((hi - 1) >> 12) - (lo >> 12) + 1;
	MB_WALK(d, p, i, a, nf, n, id, (u8 *)1, fl, z);
	if (nf) atc_flush_n(fl, nf);
	return n;
}
/* the pages of [lo, hi) written since user id took them last: bit i of bm[i / 32] (page i from the page of lo; every
 * word of bm the range reaches is written, bm 0: none); returns their number. Pages with no descriptor are skipped
 * (their own bits stay). By runs of pages within 256 KB (a page table) and one region (chip RAM looked up here, the
 * others by mb_byte); MB_WALK; mb_fast first, mb_slow (compiled for size: the walk is asm) for the rest */
static __attribute__((noinline, optimize("Os"))) u32 mb_slow(u32 id, u32 lo, u32 hi, u32 *bm)
{
	struct mb_set *s = mb_set;
	u32 a, e, i, n = 0, nf = 0, fl[ATC_FEW];
	volatile u32 *d;
	u8 *p, *ps, pz;
	if (hi <= lo) return 0;
	if (bm) for (i = 0, e = ((((hi - 1) >> 12) - (lo >> 12)) >> 5) + 1; i < e; i++) bm[i] = 0;
	for (a = lo & ~0xFFFu; ; a = e) {
		e = (a | 0x3FFFFu) + 1;                                  /* the run: [a, e) */
		ps = (u8 *)1;
		if (s && a < s->cend) { p = s->r[0].b + (a >> 12); if (e > s->cend) e = s->cend; }
		else if (!(p = mb_byte(a, &e))) { pz = 0; p = &pz; ps = 0; }
		i = (hi - 1 < e - 1 ? hi - 1 : e - 1) - a;                /* e 0: the last 256 KB of the address space */
		i = (i >> 12) + 1;
		if ((d = mm_slot(&mt, a, 0))) for (;;) {
			MB_WALK(d, p, i, a, nf, n, id, ps, fl, bm);
			if (!i) break;                                     /* stopped at a written page for bm */
			{ u32 j = (a - (lo & ~0xFFFu)) >> 12; bm[j >> 5] |= 1u << (j & 31); }
			a += 0x1000; d++; p += (u32)ps;
			if (!--i) break;
		}
		if (hi - 1 <= e - 1 || !e) break;                  /* hi within this run or at its end: done (hi at the end
		                                                    * of a run went on with a page count from hi - 1 - e, wrapped:
		                                                    * BCLR through the descriptors and memory past the run) */
	}
	if (nf) atc_flush_n(fl, nf);
	return n;
}
u32 mb_take(u32 id, u32 lo, u32 hi, u32 *bm)
{
	u32 n;
	if (!bm && (n = mb_fast(id, lo, hi)) != ~0u) return n;
	return mb_slow(id, lo, hi, bm);
}

/* Picasso96 board memory in system RAM (memmap.h MM_P96_WIN; RTGINFO[11..14], vecs.c, p96/card.c):
 * the video RAM shows the bitmap in front, by copy: RTGINFO[13] its first byte shown, RTGINFO[14] its row pitch times the display's rows. Each VIA1
 * tick of an RTG display copies the pages of that bitmap the CPU wrote since the last one: their M
 * bits through the collector (user MBU_RTG, above; cleared and the ATC flushed before the copy, so a
 * write during the copy marks its page again). full: every page (a new bitmap in front, or the RTG
 * display switched in). At most RS_MAX pages a tick: the next tick goes on at the page after the last one looked at,
 * round the bitmap (cur), so that a program writing the whole of it at every tick has every part of it shown in turn
 * (from its start each time, Payback's 640x480 screens kept their lower half for seconds). No more pages are taken
 * than there is room for: the others keep their M bits. A page goes by MOVE16 lines when the bitmap
 * and the frame buffer
 * lie a multiple of 16 bytes apart (../move16.h m16_copy), else long by long; with another pitch than the display's by the rows it
 * reaches (rtg_rows), of which one across two pages is copied with each. */
#define RS_MAX 64
#define RTGINFO ((volatile u32 *)0x00F7F100)   /* vecs.c */
u32 rtg_copied_c;

/* The virtual hardware sprite of Mac.card (../vsprite.h; docs/p96.md "Pointer"): the pointer is never in the bitmap,
 * so each copy into the video RAM puts it in. vs_now: the fields taken at this tick (kept while Mac.card is between
 * two writes: seq odd); R: its rectangle on the screen, rows vr[0]..vr[1] and bytes vr[2]..vr[3] of a row (long
 * aligned), vr[1] 0: none; D (vd): the rectangle the video RAM shows the pointer in. vs_range copies bitmap bytes
 * into the video RAM with the pointer put into R's bytes on the way (vs_comp, through a buffer on the stack), so
 * that each byte of the video RAM is written once, with its final value: a frame never shows a pointer half drawn
 * or gone. */
static struct vs_st { s16 x, y; u16 w, h, on, buf; u32 gen; } vs_now;
static u32 vs_src, vs_d, vs_row, vs_bs, vr[4], vd[4], vd_gen;     /* vs_row: the bitmap's pitch; vs_d: from a byte of it to the video RAM's */
/* rows y0..y1 and long-aligned bytes b0..b1 of a row of s on the screen (w x h pixels), in r; 0: none */
#define VS_COLD __attribute__((noinline, optimize("Os")))
static VS_COLD int vs_rect(const struct vs_st *s, u32 *r, s32 w, s32 h)
{
	s32 x0 = s->x < 0 ? 0 : s->x, x1 = s->x + s->w > w ? w : s->x + s->w, y0 = s->y < 0 ? 0 : s->y, y1 = s->y + s->h > h ? h : s->y + s->h;
	r[1] = 0;
	if (!s->on || x0 >= x1 || y0 >= y1) return 0;
	r[0] = (u32)y0; r[1] = (u32)y1; r[2] = ((u32)x0 << vs_bs) & ~3u; r[3] = (((u32)x1 << vs_bs) + 3) & ~3u;
	return 1;
}
/* bitmap bytes [s, e) (longs) into the video RAM */
static __attribute__((noinline)) void vs_plain(u32 s, u32 e)
{
	volatile u32 *f = (volatile u32 *)(s + vs_d);
	const volatile u32 *q = (const volatile u32 *)s;
	u32 w = (e - s) >> 2;
	if (m16_copy((u32)f, s, e - s)) return;
	while (w--) { u32 v = *q++; __asm__ volatile("" : "+d"(v)); *f++ = v; }
}
/* bitmap bytes [a, b) of screen row y, within R's bytes of the row, with the pointer's pixels put in */
static VS_COLD void vs_comp(u32 a, u32 b, u32 y)
{
	const struct vspr *v = (const struct vspr *)RTGINFO[VS_SLOT];
	u32 t[VS_W + 2], n = (b - a) >> 2, i, r0 = vs_src + y * vs_row, ry = y - (u32)vs_now.y, m, k;
	s32 c0 = (s32)((a - r0) >> vs_bs), c1 = (s32)((b - r0) >> vs_bs), x = vs_now.x, lo = c0 > x ? c0 : x, hi = c1 < x + vs_now.w ? c1 : x + vs_now.w;
	u8 *d;
	const u8 *p;
	{ const volatile u32 *q = (const volatile u32 *)a; u32 *o = t; for (i = n; i; i--) { u32 w = *q++; __asm__ volatile("" : "+d"(w)); *o++ = w; } }
	if (hi > (s32)RTGINFO[3]) hi = (s32)RTGINFO[3];          /* R's last long may reach past the screen's width */
	if (lo < hi) {
		m = v->mask[vs_now.buf][ry] & (~0u >> (lo - x));
		if (hi - x < 32) m &= ~(~0u >> (hi - x));
		d = (u8 *)t + ((x - c0) << vs_bs); p = v->pix[vs_now.buf] + ry * VS_ROW;
		while (m) {
			k = (u32)__builtin_clz(m) << vs_bs; d += k; p += k; m <<= __builtin_clz(m);
			if (!vs_bs) *d = *p;
			else if (vs_bs == 1) *(u16 *)d = *(const u16 *)p;
			else *(u32 *)d = *(const u32 *)p;
			d += 1u << vs_bs; p += 1u << vs_bs; m <<= 1;
		}
	}
	{ volatile u32 *f = (volatile u32 *)(a + vs_d); const u32 *o = t; for (i = n; i; i--) { u32 w = *o++; __asm__ volatile("" : "+d"(w)); *f++ = w; } }
}
/* bitmap bytes [s, e) (longs) into the video RAM, R's bytes with the pointer */
static VS_COLD void vs_range(u32 s, u32 e)
{
	u32 y, a, b;
	if (vr[1]) for (y = vr[0]; y < vr[1] && s < e; y++) {
		a = vs_src + y * vs_row + vr[2]; b = a - vr[2] + vr[3];
		if (b <= s) continue;
		if (a >= e) break;
		if (a > s) { vs_plain(s, a); s = a; }
		a = b < e ? b : e;
		vs_comp(s, a, y);
		s = a;
	}
	if (s < e) vs_plain(s, e);
}
/* rows r[0]..r[1], bytes r[2]..r[3] of each, through vs_range */
static VS_COLD void vs_rows(const u32 *r)
{
	u32 y, a;
	for (y = r[0]; y < r[1]; y++) { a = vs_src + y * vs_row; vs_d = RTGINFO[1] + y * RTGINFO[2] - a; vs_range(a + r[2], a + r[3]); }
}

/* at each tick: the fields taken (unless Mac.card is between two writes), R worked out; the bitmap bytes R covers, rlo..rhi
 * (none: 0, 0) */
static VS_COLD void vs_take(const struct vspr *v, u32 src, u32 *rlo, u32 *rhi)
{
	if (!(v->seq & 1)) { vs_now.x = v->x; vs_now.y = v->y; vs_now.w = v->w; vs_now.h = v->h; vs_now.on = v->on; vs_now.buf = v->buf; vs_now.gen = v->gen; }
	if (vs_rect(&vs_now, vr, (s32)RTGINFO[3], (s32)RTGINFO[4])) { *rlo = src + vr[0] * vs_row + vr[2]; *rhi = src + (vr[1] - 1) * vs_row + vr[3]; }
}
/* the pointer changed: R drawn, the rest of D put back from the bitmap; R first when they do not meet (a frame shows
 * two pointers for a moment rather than none) */
static VS_COLD void vs_update(void)
{
	u32 i;
	if (vd[1] && vr[1] && vd[0] < vr[1] && vr[0] < vd[1] && vd[2] < vr[3] && vr[2] < vd[3]) {
		u32 u[4];
		u[0] = vd[0] < vr[0] ? vd[0] : vr[0]; u[1] = vd[1] > vr[1] ? vd[1] : vr[1];
		u[2] = vd[2] < vr[2] ? vd[2] : vr[2]; u[3] = vd[3] > vr[3] ? vd[3] : vr[3];
		vs_rows(u);
	} else {
		if (vr[1]) vs_rows(vr);
		if (vd[1]) vs_rows(vd);
	}
	for (i = 0; i < 4; i++) vd[i] = vr[i];
	vd_gen = vs_now.gen;
}

/* rows y0..y1 of the bitmap in front into the video RAM, the pointer in its rectangle (rtg_shadow; after it in the same
 * tick when the status overlay goes, vecs.c ovl_rtg) */
SMALL void rtg_rows(u32 y0, u32 y1)
{
	u32 r[4];
	if (!vs_src) return;
	r[0] = y0; r[1] = y1; r[2] = 0; r[3] = RTGINFO[3] << vs_bs;
	vs_rows(r);
}

/* returns the end of the bitmap bytes it wrote into the video RAM (pages and the pointer's rows), 0: none (the status
 * overlay, vecs.c ovl_rtg, draws itself again when they reach its rows) */
SMALL u32 rtg_shadow(int full)
{
	static u32 shown, cur, all;                            /* all: pages still to copy, written or not */
	u32 src = RTGINFO[13], n = RTGINFO[14], fbp = RTGINFO[1], lo = src & ~0xFFFu, hi = src + n, pg[RS_MAX], k = 0, i;
	u32 bm[RS_MAX / 32], left, e, j, rlo = 0, rhi = 0, top = 0, d = RTGINFO[5], row;
	const struct vspr *v = (const struct vspr *)RTGINFO[VS_SLOT];
	if (!RTGINFO[11] || !src || !n || !fbp) return 0;
	row = n / RTGINFO[4];
	vs_bs = (u32)(d > 8) + (d > 16);
	hi -= row - (RTGINFO[3] << vs_bs);                     /* the end of the last row's bytes shown */
	left = (hi - lo + 0xFFF) >> 12;                        /* the bitmap's pages */
	if (src != shown || row != vs_row || full) { shown = src; cur = lo; all = left; vd[1] = 0; vd_gen = ~0u; }   /* the video RAM holds no pointer then */
	if (cur >= hi) cur = lo;
	vs_src = src; vs_d = fbp - src; vs_row = row;
	if (v) vs_take(v, src, &rlo, &rhi);
	while (left && k < RS_MAX) {
		e = (hi - cur + 0xFFF) >> 12;                      /* pages to the bitmap's end */
		if (e > left) e = left;
		if (e > RS_MAX - k) e = RS_MAX - k;
		left -= e;
		(void)mb_take(MBU_RTG, cur, cur + (e << 12), bm);
		for (j = 0; j < e; j++, cur += 0x1000) {
			if (all) all--; else if (!(bm[j >> 5] >> (j & 31) & 1)) continue;
			pg[k++] = cur;
		}
		if (cur >= hi) cur = lo;
	}
	for (i = 0; i < k; i++) {
		u32 s = pg[i] < src ? src : pg[i], e = pg[i] + 0x1000 > hi ? hi : pg[i] + 0x1000;
		if (e > top) top = e;
		if (row != RTGINFO[2] || src & 3) {                /* another pitch than the display's, or longs across the pages' ends: the rows the page reaches */
			rtg_rows((s - src) / row, (e - 1 - src) / row + 1);
			continue;
		}
		if (e > rlo && s < rhi) { vs_range(s, e); continue; }   /* a page under the pointer: with it */
		vs_plain(s, e);                                    /* by MOVE16 lines when the two meet (../move16.h) */
	}
	rtg_copied_c += k;
	if (v && vs_now.gen != vd_gen) {
		u32 y = vd[1] > vr[1] ? vd[1] : vr[1];             /* the rows the old and the new rectangle reach */
		vs_update();
		if (src + y * vs_row > top) top = src + y * vs_row;
	}
	return top;
}

/* Modified pages for the diagnostic table (D_FN_MOD_PAGES: bench/traptest, HWProbe SPEED):
 * the pages of [lo, hi) written since its last call, by the collector (mb_take, user MBU_DX), so that it takes no
 * page from the renderer or rtg_shadow. */
u32 chip_mod_pages(u32 lo, u32 hi, u32 *bm)
{
	return mb_take(MBU_DX, lo, hi, bm);
}

/* diagnostic table part (diag.h) */
static const struct dx_ent dx_chip[] = {
	DX_V(D_INTENA, intena, DG_CHIP), DX_V(D_INTREQ, intreq, DG_CHIP), DX_V(D_DMACON, dmacon, DG_CHIP), DX_V(D_ADKCON, adkcon, DG_CHIP),
	DX_V(D_CHIPSET, chip_set, DG_CHIP), DX_V(D_NTSC, chip_ntsc, DG_CHIP), DX_V(D_BLITS, blits_c, DG_CHIP), DX_V(D_BIGBLITS, bigblits_c, DG_CHIP),
	DX_V(D_WFAULTS, wfaults_c, DG_CHIP), DX_V(D_CMFAULTS, cmfaults_c, DG_CHIP), DX_V(D_TRFAULTS, trfaults_c, DG_CHIP),
	DX_V(D_LOWFAULTS, lowfaults_c, DG_CHIP), DX_V(D_FIX_TEA, fix_tea_c, DG_CHIP), DX_V(D_FAULT_LOOPS, faultloops_c, DG_CHIP),
	DX_V(D_DIRTY_N, dr_n, DG_CHIP), DX_V(D_PAL_GEN, pal_gen, DG_CHIP), DX_V(D_PTE_CUSTOM, pte_custom, DG_CHIP),
	DX_V(D_MMU_PTR_NEXT, mt.p, DG_CHIP), DX_V(D_MMU_PT_NEXT, mt.next, DG_CHIP), DX_V(D_FLUSH_ALL, flush_all, DG_CHIP),
	DX_V(D_MBIT_SELF, mbit_self, DG_CHIP), DX_P(D_FN_MOD_PAGES, chip_mod_pages, DG_FUNC), DX_V(D_CIAFAULTS, ciafaults_c, DG_CHIP),
#ifndef RELEASE
	DX_S(D_TRAPS, trap_tab, DG_CHIP), DX_V(D_LOOP_TEST, loop_test, DG_CHIP), DX_S(D_CIA_TRAPS, cia_tab, DG_CHIP),
#endif
};
const struct dx_part dx_part_chip = { dx_chip, DX_N(dx_chip) };
