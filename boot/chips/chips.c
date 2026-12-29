/* The chips' module (docs/cartridge.md "The chips' module"): parts of the emulation of the custom chips for which the
 * cartridge has no room and which no trap or tick needs but for what only the module can do. A module of the boot disk (cart/bootmenu/bm_calls.h BMOD_CHIPS),
 * loaded into fast RAM at every cold start and kept (bm_stub.c dv_stub_init). The cartridge calls it through struct
 * ch_ops; what it takes from the cartridge comes through struct ch_cart (chips.h) and the call table, under the
 * cartridge's names (the defines below). Without it, a boot disk that has none or a machine without fast RAM, the
 * cartridge does what stands beside each call.
 * Its parts stand under the headings that chips.h has. */
#include "../cart/vecs.h"
#include "../cart/floppy/fd.h"
#include "../cart/bootmenu/bm_cart.h"
#include "../move16.h"
#include "../p96/front.h"
#include "chips.h"

const struct bm_calls *bmc;
static const struct ch_cart *cc;
#define cw            ((volatile u16 *)0x00DFE000)        /* the registers' writable alias (vecs.h CR, CW) */
#define RTGINFO       ((volatile u32 *)0x00F7F100)         /* the frame buffer (cart/vecs.c vecs_init) */
#define fb            (RTGINFO[1])
#define fbrow         (RTGINFO[2])
#define fbw           (RTGINFO[3])
#define fbh           (RTGINFO[4])
#define fbdepth       (RTGINFO[5])
#define pix24(c)      bmc->pix24(c)
#define cw            ((volatile u16 *)0x00DFE000)         /* CR(): the registers as the CPU wrote them (cart/chip.c) */
#define VF_NONE       (-0x8000)                            /* cart/vecs.c: a frame without a display line */

/* ---- colours on 8-bit video ----
 * A frame whose colours the CLUT cannot hold as they are (HAM, a palette that changes to more than 256 colours down the picture: cart/vecs.c
 * vecs_render, direct 0) gets a palette of its own: 256 colours made from those its pixels show, and hp_inv, which gives each colour of 5 bits a gun (the
 * key, x1555) its entry. pix24 goes by hp_inv while it is in use (cart/vecs.c clut_inv), and HAM lines are held in keys.
 * Every 8th pixel of a line that is drawn is counted under its key (hp_at). At the frame's end hp_end holds the colours counted against the
 * entries they got. A frame drawn whole with other colours than the one the palette was made from, and with an error that has grown, has the
 * next one drawn whole with a new palette (hp_make, from bd_runs: before the border and the CLUT); colours that only a part of the
 * frame got have it drawn whole once to count them all. Where a new palette is hardly better than the one before, the wait for the next doubles, and the
 * next eight keep the colours of the one before beside the frame's: pictures shown in turn. A picture that stands after that gets its own all the same.
 * The palette is a tree: a box of keys is cut at the mean of its longest side, and its entries are shared out by the size and the root of
 * the count of the two halves. A leaf's keys all get its entry, the mean of its colours or the one that most of its pixels have; it takes the
 * number that its colour had in the palette before, when that is free, so that the old picture stands in like colours until it is drawn over.
 * The first palette is RGB332.
 * Super-hires shown 2:1 (mx_dec): a table of two pixels gives the entry of the mean of their colours. In a frame that has its colours in the CLUT the
 * means take entries that no line shows, as the border's colours do (mx_make); one that finds none free gets the nearest entry, by a tree of
 * those there are. The table stands while the palette's changes leave each mean its entry; else the frame is drawn whole. */
#define HP_PTS 4096
#define HP_STEP 8
#define MX_MAX 64                               /* more colours than these: no entries for their means */
static u8 hp_inv[32768], hp_h[32768];           /* key -> entry; key -> pixels counted (255: or more) */
static u16 hp_l[HP_PTS];                        /* the keys counted */
static u32 hp_n, hp_clut[256];
static u8 hp_use;                               /* hp_inv is that of hp_clut (1), of mx_make's frame (2), 0: of none yet */
static u8 hp_due, hp_new, hp_bad;               /* 1: a palette is to be made from what is counted, 2: the next whole frame's is; made, not yet judged; so many
                                                 * more keep the colours of the one before: one was no better than that */
static u8 hp_wait, hp_still;                    /* the picture shown could have a better one, made as soon as it stands; it was made for a standing one */
static u32 hp_used[8];                          /* the entries it has, as bits */
static u8 hp_g, hp_h8;                          /* the colours have 4 bits a gun; HAM8 lines among them */
static u32 hp_ph, hp_m0, hp_was, hp_sig, hp_n0, hp_x;     /* error a pixel (sum of the guns, x 16) with this palette, before it; the frame it was made from; */
static u32 hp_hold, hp_cnt;                     /* its pixels counted; error since of the parts drawn. Whole frames to wait for another palette: at the next one, now */
static inline u32 hp_key(u32 c) { return (c >> 9 & 0x7C00) | (c >> 6 & 0x03E0) | (c >> 3 & 31); }
static inline u32 hp_ex(u32 k) { return hp_g ? (k >> 1) * 17 : k << 3 | k >> 2; }      /* 5 bits of a gun to 8 */
static inline void hp_at(u32 k)
{
	u8 *const h = hp_h + k;
	if (!*h) { if (hp_n >= HP_PTS) return; hp_l[hp_n++] = (u16)k; }
	if (!++*h) *h = 255;
}
static void hp_clear(void) { while (hp_n) hp_h[hp_l[--hp_n]] = 0; }
static u32 hp_dist(u32 a, u32 b)
{
	s32 r = (s32)(a >> 16) - (s32)(b >> 16), g = (s32)((a >> 8) & 255) - (s32)((b >> 8) & 255), l = (s32)(a & 255) - (s32)(b & 255);
	return (u32)((r < 0 ? -r : r) + (g < 0 ? -g : g) + (l < 0 ? -l : l));
}
static u32 hp_24(u32 k) { return hp_ex(k >> 10) << 16 | hp_ex(k >> 5 & 31) << 8 | hp_ex(k & 31); }
struct hp_box { u16 a, b, n; u8 lo[3], hi[3], mn[3], mx[3]; u32 c, s[3], w; };        /* keys hp_l[a..b), n entries for them; its place; theirs; pixels, sums, weight */
static void hp_look(struct hp_box *q)
{
	const u16 *p = hp_l + q->a, *const e = hp_l + q->b;
	u32 c = 0, s0 = 0, s1 = 0, s2 = 0, m0 = 0, m1 = 0, m2 = 0, k, w, r;    /* m: the values met, as bits */
	while (p < e) {
		k = *p++; w = hp_h[k]; c += w;
		r = k & 31; m2 |= 1u << r; s2 += r * w;
		k >>= 5; r = k & 31; m1 |= 1u << r; s1 += r * w;
		k >>= 5; m0 |= 1u << k; s0 += k * w;
	}
	q->c = c; q->s[0] = s0; q->s[1] = s1; q->s[2] = s2;
	if (!c) return;
#define HP_R(g, m) q->mn[g] = (u8)__builtin_ctz(m); q->mx[g] = (u8)(31 - __builtin_clz(m));
	HP_R(0, m0) HP_R(1, m1) HP_R(2, m2)
	r = 1u << ((33 - __builtin_clz(c)) >> 1); r = (r + c / r + 1) >> 1;             /* the root */
	q->w = r * (u32)(q->mx[0] - q->mn[0] + q->mx[1] - q->mn[1] + q->mx[2] - q->mn[2] + 3);
}
static void hp_fill(const struct hp_box *q, u32 e)
{
	const u32 n = (u32)(q->hi[2] - q->lo[2]), v = e * 0x01010101u;
	const s32 w = (s32)(n >> 2), t = (s32)(n & 3);
	u8 *r = hp_inv + ((u32)q->lo[0] << 10 | (u32)q->lo[1] << 5 | q->lo[2]), *d, *g;
	s32 nr = q->hi[0] - q->lo[0], ng, i;
	const s32 g1 = q->hi[1] - q->lo[1];
	for (; nr > 0; nr--, r += 1024)
		for (g = r, ng = g1; ng > 0; ng--, g += 32) {
			d = g;
			for (i = w; i > 0; i--, d += 4) *(u32 *)(void *)d = v;
			for (i = t; i > 0; i--) *d++ = (u8)v;
		}
}
/* hp_inv from the keys counted; mix: each has its entry there already, else at most 256 entries are made, in hp_clut */
static void hp_tree(int mix)
{
	static struct hp_box st[20], wait[256];
	struct hp_box q;
	u32 sp = 1, nw = 0, i, j, t, e, c, s[3], top, *const used = hp_used;
	int g, sh;
	if (!hp_n) return;
	st[0].a = 0; st[0].b = (u16)hp_n; st[0].n = mix ? HP_PTS : 256;
	for (g = 0; g < 3; g++) { st[0].lo[g] = 0; st[0].hi[g] = 32; }
	hp_look(st);
	if (!mix) for (i = 0; i < 8; i++) used[i] = 0;
	while (sp) {
		q = st[--sp];
		if (q.n > 1 && q.b - q.a > 1) {
			struct hp_box *const l = &st[sp], *const h = l + 1;
			u32 n1;
			g = q.mx[1] - q.mn[1] >= q.mx[0] - q.mn[0] ? 1 : 0;
			if (q.mx[2] - q.mn[2] > q.mx[g] - q.mn[g]) g = 2;
			sh = 10 - 5 * g; t = q.s[g] / q.c;
			if (t >= q.mx[g]) t = q.mx[g] - 1u;
			for (i = q.a, j = q.b; i < j; ) { const u16 k = hp_l[i]; if ((k >> sh & 31u) <= t) i++; else { hp_l[i] = hp_l[--j]; hp_l[j] = k; } }
			*l = *h = q; l->b = h->a = (u16)i; l->hi[g] = h->lo[g] = (u8)(t + 1);
			hp_look(l); hp_look(h);
			n1 = q.n * l->w / (l->w + h->w);
			if (n1 > (u32)(l->b - l->a)) n1 = (u32)(l->b - l->a);
			if (q.n - n1 > (u32)(h->b - h->a)) n1 = q.n - (u32)(h->b - h->a);
			if (n1 < 1) n1 = 1; else if (n1 >= q.n) n1 = q.n - 1u;
			l->n = (u16)n1; h->n = (u16)(q.n - n1);
			sp += 2;
			continue;
		}
		if (mix) { hp_fill(&q, hp_inv[hp_l[q.a]]); continue; }
		for (i = q.a, top = s[0] = s[1] = s[2] = 0, e = hp_l[i]; i < q.b; i++) {
			const u32 k = hp_l[i], w = hp_h[k];
			if (w > top) { top = w; e = k; }
			s[0] += hp_ex(k >> 10) * w; s[1] += hp_ex(k >> 5 & 31) * w; s[2] += hp_ex(k & 31) * w;
		}
		c = 2 * top > q.c ? hp_24(e) : (s[0] + q.c / 2) / q.c << 16 | (s[1] + q.c / 2) / q.c << 8 | (s[2] + q.c / 2) / q.c;
		e = hp_inv[hp_key(c)];
		q.c = c;
		if (used[e >> 5] >> (e & 31) & 1) { wait[nw++] = q; continue; }
		used[e >> 5] |= 1u << (e & 31); hp_clut[e] = c; hp_fill(&q, e);
	}
	for (e = 0; nw; e++) if (!(used[e >> 5] >> (e & 31) & 1)) { used[e >> 5] |= 1u << (e & 31); hp_clut[e] = wait[--nw].c; hp_fill(&wait[nw], e); }
}
static void hp_make(int direct)                 /* a frame was scanned: its palette */
{
	const u32 *const p = (*cc->rtab)->refpal;
	u32 i;
	if (direct || !*cc->clut_inv) { hp_due = 0; hp_clear(); if (hp_use == 1) hp_use = 0; return; }
	if (hp_use != 1) {                              /* the first one, or after others: RGB332 */
		for (i = 0; i < 256; i++) hp_clut[i] = (i >> 5) * 255 / 7 << 16 | (i >> 2 & 7) * 255 / 7 << 8 | (i & 3) * 85;
		for (i = 0; i < 32768; i++) hp_inv[i] = (u8)((i >> 12) << 5 | (i >> 7 & 7) << 2 | (i >> 3 & 3));
		hp_clear(); hp_use = 1; hp_due = hp_new = 0; hp_m0 = hp_sig = hp_hold = hp_cnt = hp_x = hp_n0 = hp_bad = hp_wait = hp_still = 0;
	}
	if (hp_due == 1) {
		for (hp_g = !hp_h8, i = 0; hp_g && i < 32; i++) hp_g = !((p[i] ^ p[i] >> 4) & 0x0F0F0F);
		for (i = 0; i < 64; i++) hp_at(hp_key((*cc->rtab)->pal0[0]));               /* the border */
		if (hp_bad) for (i = 0; i < 256; i++) if (hp_used[i >> 5] >> (i & 31) & 1) {
			const u32 k = hp_key(hp_clut[i]), w = hp_h[k] + (hp_n0 >> 8);
			hp_at(k); if (hp_h[k]) hp_h[k] = (u8)(w < 1 ? 1 : w < 255 ? w : 255);
		}
		hp_tree(0); hp_new = 1; hp_due = 0;
	}
	hp_clear(); hp_h8 = 0; hp_ph = 0;
}
static void hp_end(int full)                    /* the frame is drawn */
{
	u32 i, e = 0, n = 0, x = 0, sig = 0;
	const u32 lim = hp_m0 / 8 + 6;
	hp_ph = 0;
	if (!*cc->clut_inv) hp_wait = 0;
	if (!hp_n) {
		if (hp_wait && !full && !*cc->idl_left) { hp_wait = hp_bad = 0; hp_still = 1; hp_due = 2; *cc->last_sig = 0; }
		return;
	}
	for (i = 0; i < hp_n; i++) {
		const u32 k = hp_l[i], w = hp_h[k], d = hp_dist(hp_24(k), hp_clut[hp_inv[k]]);
		n += w; e += d * w; sig += (k + 1) * w * 2654435761u;
		if (d > lim) x += (d - lim) * w;
	}
	if (full) {
		e = e * 16 / n; hp_n0 = n; hp_x = 0;
		if (hp_new) {
			const int bad = e * 8 > hp_was * 7 && !hp_still;
			hp_bad = bad ? 8 : hp_bad ? hp_bad - 1 : 0;
			hp_hold = !bad ? 4 : hp_hold < 64 ? hp_hold * 2 + 4 : 64;
			hp_new = hp_still = 0; hp_m0 = e; hp_cnt = hp_hold;
			hp_wait = hp_bad && e > 48;
		} else if (sig != hp_sig || hp_due) {
			if (hp_cnt) hp_cnt--;
			if (hp_due || (e > (hp_bad ? 192u : 48u) && (!hp_cnt || e > hp_m0 + hp_m0 / 4 + 32))) {        /* what is counted stays for hp_make */
				hp_due = 1; hp_was = e; hp_sig = sig; hp_wait = 0; *cc->last_sig = 0;
				return;
			}
			hp_wait = e > 48;
		}
	} else if (!hp_new && !hp_due && (hp_x += x) > 2 * hp_n0) {
		if (hp_cnt) { hp_cnt--; hp_x = 0; hp_wait = 1; } else { hp_due = 2; *cc->last_sig = 0; }
	}
	hp_clear();
}
/* a HAM line in place, from keys (cart/vecs.c ham_tab, ham_line) to entries: skip pixels before the first shown one, w from it on, and
 * its nsp sprite pixels in the colours lp */
static void hp_ham(u8 *p, int skip, int w, int nsp, const u32 *lp, int ham8)
{
	struct rtab *const T = *cc->rtab;
	const u32 *const set = T->pal, *const keep = T->t4;
	const u8 *const inv = hp_inv, *const s = *cc->spc;
	u8 *const L = p + skip;
	u32 c = set[0], v = 0;
	int i, n = skip + 1 + (int)(hp_ph = (hp_ph + 3) & (HP_STEP - 1));
	hp_h8 |= ham8 != 0;
	for (w += skip; ; n = w < HP_STEP ? w : HP_STEP) {
		if (n > w) n = w;
		w -= n;
#define HP_1 "move.b (%0),%2; and.l (%3,%2.l*4),%1; or.l (%4,%2.l*4),%1; move.b (%5,%1.l),(%0)+; "
		if (n == HP_STEP) __asm__ volatile(HP_1 HP_1 HP_1 HP_1 HP_1 HP_1 HP_1 HP_1 : "+a"(p), "+d"(c), "+d"(v) : "a"(keep), "a"(set), "a"(inv) : "cc", "memory");
		else for (; n > 0; n--) __asm__ volatile(HP_1 : "+a"(p), "+d"(c), "+d"(v) : "a"(keep), "a"(set), "a"(inv) : "cc", "memory");
		if (w <= 0) break;
		hp_at(c);
	}
	for (i = 0; i < nsp; i++) { v = hp_key(lp[s[i]]); L[T->spx[i]] = inv[v]; if (!(i & 7)) hp_at(v); }
}
/* any other line of such a frame, n colour indexes of the palette lp, before they are drawn */
static void hp_see(const u8 *p, int n, const u32 *lp, int ehb)
{
	int i;
	for (i = (int)(hp_ph = (hp_ph + 3) & (HP_STEP - 1)); i < n; i += HP_STEP) {
		const u32 v = p[i], c = ehb && v - 32 < 32 ? lp[v - 32] : lp[v];
		hp_at(hp_key(ehb && v - 32 < 32 ? *cc->chip_aga ? c >> 1 & 0x7F7F7F : (c >> 5 & 0x070707) * 17 : c));
	}
}
static u8 mx_t[65536];                          /* two pixels -> the entry of their mean */
static u8 mx_ok;                                /* mx_t is that of the palette in the CLUT */
static u32 mx_key(u32 c) { return (c >> 10 & 0x3C00) | (c >> 7 & 0x01E0) | (c >> 4 & 15); }
static u16 *xm_at(struct xmt *x, u32 v);
static u32 bd_new(u32 v, int direct);
static void bd_first(int direct);
static int mx_set(u32 a, u32 b, u32 e)          /* 1: it was another */
{
	u8 *const p = &mx_t[a << 8 | b], *const q = &mx_t[b << 8 | a];
	const int r = *p != e || *q != e;
	*p = *q = (u8)e;
	return r;
}
static void mx_make(int direct)
{
	struct xmt *const x = *cc->xm;
	u32 *const c = direct == 1 ? (*cc->rtab)->refpal : x->clut, i, j, n = 0, e, left = 0, chg = 0;
	const u32 from = *cc->chip_ecs && !*cc->chip_aga ? 64 : 0;             /* ECS super-hires: the indexes 64-127 are shown, and none below */
	static u16 k[256];
	static u8 u[256];
	bd_first(direct);
	for (i = from; i < 256; i++) if (cc->xum[i >> 3] >> (i & 7) & 1 || (direct == 2 && *xm_at(x, c[i]) == i + 1)) { k[n] = (u16)mx_key(c[i]); u[n++] = (u8)i; }
	for (j = 0; j < n; j++) {
		chg |= (u32)mx_set(u[j], u[j], u[j]);
		for (i = 0; i < j; i++) {
			const u32 a = c[u[i]], b = c[u[j]];
			e = n > MX_MAX ? ~0u : a == b ? u[i] : bd_new((a & b) + ((a ^ b) >> 1 & 0x7F7F7F), direct);
			if (e < 256) chg |= (u32)mx_set(u[i], u[j], e); else left = 1;
		}
	}
	if (left) {                                     /* without an entry of its own: the nearest one */
		hp_clear(); hp_use = 2;
		for (i = 0; i < 256; i++) if (*xm_at(x, c[i]) == i + 1 && !hp_h[e = mx_key(c[i]) * 2]) { hp_at(e); hp_inv[e] = (u8)i; }
		hp_tree(1); hp_clear();
		for (j = 1; j < n; j++) for (i = 0; i < j; i++) {
			const u32 a = c[u[i]], b = c[u[j]];
			if (a == b) e = u[i];
			else if (n > MX_MAX || !(e = *xm_at(x, (a & b) + ((a ^ b) >> 1 & 0x7F7F7F)))) e = hp_inv[k[i] + k[j]];
			else e--;
			chg |= (u32)mx_set(u[i], u[j], e);
		}
	}
	mx_ok = 1;
	if (chg) *cc->last_sig = 0;
}
/* 2 n pixels to n: through lp (0: they are entries) */
static void mx_dec(u8 *p, int n, const u32 *lp)
{
	const u8 *s = p, *const t = mx_t;
	u32 a, i, v = 0;
	if (!mx_ok) {                                   /* a palette of our own (hp_make): all entries */
		static u16 k[256];
		for (a = 0; a < 256; a++) { k[a] = (u16)mx_key(hp_clut[a]); mx_set(a, a, a); }
		for (a = 1; a < 256; a++) for (i = 0; i < a; i++) mx_set(a, i, hp_use == 1 ? hp_inv[k[a] + k[i]] : a);
		mx_ok = 1;
	}
	if (lp) for (i = 0; i < 2 * (u32)n; i++) p[i] = (u8)lp[p[i]];
#define MX_1 "move.w (%1)+,%2; move.b (%3,%2.l),(%0)+; "
	for (; n >= 8; n -= 8) __asm__ volatile(MX_1 MX_1 MX_1 MX_1 MX_1 MX_1 MX_1 MX_1 : "+a"(p), "+a"(s), "+d"(v) : "a"(t) : "cc", "memory");
	for (; n > 0; n--) __asm__ volatile(MX_1 : "+a"(p), "+a"(s), "+d"(v) : "a"(t) : "cc", "memory");
}

/* ---- the border ----
 * COLOR00 "shows in any area on the display where there is no other object present and is also displayed outside the
 * defined display window, in the border area" (HRM 3, Forming a Basic Playfield, The Background Color), and BRDRBLNK
 * (BPLCON3 bit 5, with BPLCON0's ENBPLCN3) makes that area black (HRM C). Both hold from the place where the copper writes
 * them, and a line without bitplanes is border from end to end (vAmigaTS Denise/Registers/BPLCON3 brdrblnk1 and 2, with an
 * A1200's photographs). bd_runs makes the border's colours of a scanned frame a list of runs: a first line, the pixel at the left
 * edge of the Mac screen and the one at the line's end, and between them the line's pieces (bd_pc): where on the screen
 * the border changes, and to which pixel. The place of a move is that of the picture's colours (below), on the scale of the
 * frame's first line with a picture. bd_row and bd_h know what each row of the Mac screen shows there, and bd_fill writes only the rows
 * where a run says otherwise: nothing when neither the colours nor the picture's rows changed. Pieces behind the picture count as none, and a line whose
 * rows had a picture from edge to edge in the last frame gets none (BD_HID): should one show all the same, the next frame is scanned again.
 * A beam of the program's own has no pieces: its lines lie in the middle, not at a place.
 * On 8 bits with a palette of our own a colour the picture does not have takes an entry of the CLUT that no line shows,
 * the last ones first, in the order of the lines: colours that change from frame to frame keep their entries, so that the
 * CLUT alone is written. Without a free entry the nearest one is shown. */
#define BD_RUNS 640
#define BD_NEAR 32                              /* searches for the nearest entry a frame (some 0.2 ms each); then the run before it */
#define BD_HID 0xFFFF                           /* bd_run's pc: moves without pieces, behind the picture */
#define BD_PIECES EV_BIG                        /* a move makes one at most */
static struct bd_run { u32 line, px[2]; u16 pc, np; } bd_run[BD_RUNS];     /* np pieces from bd_pc[pc] on; pc 0: none */
static u32 bd_pc[BD_PIECES];                    /* bits 31-24 the colour clock (bd_col), 23-0 the pixel from there on */
static u32 bd_n;                                /* 0: no frame scanned yet */
static u32 bd_row[MAXROWS][2];
static u32 bd_ph;                               /* how many of these are not 0 */
static u32 bd_h[MAXROWS];                       /* the row has pieces: their signature with their picture's columns (bd_see); else 0 */
static u32 bd_lo, bd_hi = MAXROWS;              /* the rows to be looked at: all others have what the runs say */
#define DW_MID ((0x81 + 160) * 4)               /* the Mac screen's middle column, in 35 ns (the display window, below) */
static u8 bd_side;                              /* a run with two pixels, or with pieces */
static u16 bd_sc, dw_sc;                        /* the scale of the pieces and that of the frame's first line: Mac pixels a pixel << 8 | the pixel's log2 in 35 ns */
static s32 dw_shift;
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
static void bd_first(int direct)                /* before the first entry is taken: the colours of the lines shown */
{
	typedef u32 __attribute__((may_alias)) u32a;
	struct xmt *const x = *cc->xm;
	const u32 *const c = (*cc->rtab)->refpal;
	u32 n;
	if (bd_free <= 255) return;
	bd_free = 255;
	if (!x || direct != 1) return;                  /* the frame CLUT has them (cart/vecs.c xm_build) */
	for (n = 0; n < 256; n++) ((u32a *)x->ht)[n] = 0;
	for (n = 0; n < 256; n++) {
		if (!cc->xum[n >> 3]) { n |= 7; continue; }
		if (cc->xum[n >> 3] >> (n & 7) & 1) { x->clut[n] = c[n]; *xm_at(x, c[n]) = (u16)(n + 1); }
	}
}
static u32 bd_new(u32 v, int direct)            /* the entry of the colour v, one that no line shows when it has none; ~0: none is free */
{
	struct xmt *const x = *cc->xm;
	u32 n;
	u16 *h;
	if (!x) return ~0u;
	h = xm_at(x, v);
	if (*h) return *h - 1u;
	for (; bd_free > 0; bd_free--) {
		n = (u32)bd_free;
		if (cc->xum[n >> 3] >> (n & 7) & 1) continue;
		if (*cc->chip_ecs && !*cc->chip_aga && n >= 64 && n < 128) continue;    /* ECS super-hires' (cart/vecs.c ecs_shres_pal) */
		if (*xm_at(x, x->clut[n]) == n + 1) continue;           /* the frame CLUT gave it a colour (xm_new) */
		bd_free--;
		x->clut[n] = v; *h = (u16)(n + 1);
		if (direct == 1) (*cc->rtab)->refpal[n] = v;
		return n;
	}
	return ~0u;
}
/* the pixel of the border colour v; direct: as vecs_render's; last: the pixel of the colour before */
static u32 bd_px(u32 v, int direct, u32 last)
{
	const u32 *c = (*cc->rtab)->refpal;
	u32 n, b, d, m;
	if (!direct) return pix24(v);
	if (direct == 1 && c[0] == v) return 0;
	bd_first(direct);
	n = bd_new(v, direct);
	if (n < 256) return n;
	if (direct == 2) c = (*cc->xm)->clut;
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
static struct { u32 n, rgb[2], px[2], pc, np, lpc, lnp; int direct; u8 chg, side, hid, lhid; } bw;      /* pc: the line's first piece, np: how many; lpc, lnp: the last run's */
static u32 bd_px4(u32 v) { return fbdepth == 8 ? (v & 0xFF) * 0x01010101u : fbdepth == 16 ? (v & 0xFFFF) * 0x10001u : v; }     /* a pixel as a long of whole pixels */
static u32 bd_long(u32 v)                       /* that of the colour v, as bd_rows gets it */
{
	if (v == bw.rgb[1]) return bw.px[1];
	if (v == bw.rgb[0]) return bw.px[0];
	return bd_px4(bd_px(v, bw.direct, bw.px[1]));
}
static void bd_line(u32 y, u32 l, u32 r)        /* from line y on: the colours l and r, and the line's pieces */
{
	struct bd_run *q;
	u32 pl, pr, i, n = bw.np;
	const u32 odd = n | bw.lnp | (u32)(bw.hid ^ bw.lhid);         /* pieces here or in the run before */
	if (l == bw.rgb[0] && r == bw.rgb[1]) {
		if (!odd) return;
		for (i = 0; n == bw.lnp && i < n && bd_pc[bw.pc + i] == bd_pc[bw.lpc + i]; i++) ;
		if (n == bw.lnp && i == n && bw.hid == bw.lhid) { bw.np = 0; return; }
	}
	if (bw.n >= BD_RUNS) { bw.np = 0; return; }
	pl = bd_long(l); pr = r == l ? pl : bd_long(r);
	bw.rgb[0] = l; bw.rgb[1] = r;
	if (bw.n && pl == bw.px[0] && pr == bw.px[1] && !odd) return;
	bw.px[0] = pl; bw.px[1] = pr;
	i = n ? bw.pc : bw.hid ? BD_HID : 0;
	if (odd | i) { bw.np = 0; bw.side = 1; bw.lhid = bw.hid; bw.lpc = bw.pc; bw.lnp = n; bw.pc += n; }
	else bw.side |= pl != pr;
	q = &bd_run[bw.n];
	if (++bw.n > bd_n || q->line != y || q->px[0] != pl || q->px[1] != pr || q->np != n || q->pc != i) {
		q->line = y; q->px[0] = pl; q->px[1] = pr; q->np = (u16)n; q->pc = (u16)i; bw.chg = 1;
	}
}
/* the Mac column where a move at colour clock c shows; AGA shows a colour half a lores pixel later (WinUAE drawing.cpp expand_drga_early) */
static u32 bd_e0;                               /* a move with a place before this one is left of the screen */
static int bd_x[256];                           /* made anew with another scale or shift, by a scan (dw_end and bd_scale ask for one) */
static void bd_cols(void)
{
	static u32 key;
	const u32 k = (((u32)bd_sc << 16 | (u32)*cc->chip_aga) ^ fbw << 1) + ((u32)dw_shift << 20) + 1;
	int c;
	if (k == key) return;
	key = k;
	for (c = 0; c < 256; c++) bd_x[c] = (int)(fbw / 2) + (((8 * c + (*cc->chip_aga ? 2 : 0) - DW_MID) * (bd_sc >> 8)) >> (bd_sc & 255)) + dw_shift;
	for (bd_e0 = 1; bd_e0 < 29 && bd_x[2 * bd_e0 - 2] <= 0; bd_e0++) ;
}
#define bd_col(c) (bd_x[c])
/* where the move e on line y shows: its colour clock, -1: left of the Mac screen or at the line's start, -2: right of the screen */
static int bd_hid(u32 y)                        /* line y had a picture from edge to edge */
{
	const struct rtab *const T = *cc->rtab;
	const int *const m = bd_map;
	int s = ((int)y - m[0]) * (m[4] == 2 ? 2 : 1);
	if (m[0] == VF_NONE || m[1] <= 0 || s < 0) return 0;
	s = m[3] >= 0 ? m[3] + s : m[4] == 2 ? s * (int)fbh / (2 * m[2]) : s * (int)fbh / m[1];
	return s < (int)*cc->rlim && s < MAXROWS && !T->row_x0[s] && T->row_x1[s] >= fbw;
}
static u16 bd_r[256];                           /* the registers that the copper's cycles go by (cart/vecs.c line_cop), before the move bd_e; */
static const u16 *bd_r0;                        /* those of the frame's top, until bd_r is asked for */
static const struct cev *bd_e;
static u32 bd_dm;
static const struct cop_ln *bd_l;               /* the line's cycles, 0: not asked for yet; bd_2: copper cycle s is colour clock 2 s all along */
static int bd_2;
static void ev_from(const struct cev *ev, const u16 *r, u32 dm) { bd_r0 = r; bd_e = ev; bd_dm = dm; bd_l = 0; }
/* the colour clock of the move e on line y; the moves are asked for in their order, with bd_l 0 on another line */
static __attribute__((noinline)) int ev_clk(const struct cev *e, u32 y)
{
	const u32 at = EV_PL(*e);
	int c;
	if (bd_r0) { for (c = 0; c < 256; c++) bd_r[c] = bd_r0[c]; bd_r0 = 0; }
	for (; bd_e < e; bd_e++) {
		const u32 reg = EV_REG(*bd_e), v = bd_e->val;
		if (reg - 0x180 < 0x40) continue;
		bd_l = 0;
		if (reg == 0x096) bd_dm = v & 0x8000 ? bd_dm | v : bd_dm & ~v;
		else {
			if (reg == 0x08E || reg == 0x090) bd_r[0x1E4 >> 1] = 0;
			bd_r[reg >> 1] = (u16)(reg == 0x1E4 ? v | 0x8000 : v);
		}
	}
	if (!bd_l) { bd_l = cc->line_cop(bd_r, (u16)(bd_dm & 0x7FFF), y); bd_2 = cc->cop_at(bd_l, 127) == 254; }     /* a cycle taken puts off all behind it */
	return bd_2 ? 2 * (int)at - 2 : cc->cop_at(bd_l, (int)at - 1);
}
static int bd_at(const struct cev *e, u32 y)
{
	int c, x;
	const int bd_w = (int)fbw;
	if (*cc->beam_var) return EV_PL(*e) <= 28 ? -1 : -2;
	c = ev_clk(e, y);
	if (c > 255) return -2;
	x = bd_col(c);
	return x <= 0 ? -1 : x >= bd_w ? -2 : c;
}
static int cw_on;                               /* the list has writes of the CPU in it (cw_merge) */
static u32 cw_b0, cw_b1;                        /* the last redraw's first and last line, counted through the frames */
static u16 cw_t2; static u8 cw_go;              /* VIA timer 2 at the last write of a burst; it went on as the redraw began */
#define CW_BEAM (CRL(0x004) >> 8 & 0x7FF)       /* a tick old at most */
#define CW_LINES (*cc->ci_frame * *cc->rnd_nl + CW_BEAM)
/* a redraw hid the line of a write just now: its end is near, or it is under way still */
#define CW_HID() (*cc->rnd_on ? CW_LINES - cw_b0 > CW_NEAR : cw_b1 - cw_b0 > CW_NEAR && CW_LINES - cw_b1 < CW_NEAR + 4)
#define SP_BORD(c0, c3) (((c3) & 0x22) == 2 && ((c0) & 1) && *cc->chip_aga)
static int bd_runs(const struct cev *ev, u32 nev, const u16 *r, int direct, u32 dm)
{
	const struct cev *e = ev, *const end = ev + nev;
	u32 c = (*cc->rtab)->pal0[0], y = 0, line, reg = 0, l, m, q, k;
	int at = 0;                                     /* the line: 0 not looked at yet, 1 shows pieces, 2 hid */
	u16 c0 = r[0x100 >> 1], c2 = r[0x104 >> 1], c3 = r[0x106 >> 1], sh = c0;
#define BD_NOW (!*cc->chip_ecs ? c : (c0 & 1) && (c3 & 0x20) ? 0 : (c0 & 0x40) && !*cc->chip_aga ? cc->ecs_shres24(c, 1) : c)
	hp_make(direct);
	bd_free = 256; bd_near = 0; mx_ok = 0;
	if (!bd_sc) bd_sc = fbw >= 640 ? 2 << 8 | 2 : 1 << 8 | 2;
	bd_cols();
	ev_from(ev, r, dm);
	bw.pc = 1; bw.n = bw.np = bw.lpc = bw.lnp = 0; bw.chg = bw.side = bw.hid = bw.lhid = 0; bw.rgb[0] = bw.rgb[1] = ~0u; bw.px[0] = bw.px[1] = 0; bw.direct = direct;
	l = m = q = BD_NOW;                             /* the line's colours: at the screen's left edge, at its right edge, at its end */
	cc->sp_r->on = SP_BORD(c0, c3) != 0; cc->sp_r->dat = 0;
	for (;; e++) {
		for (; e < end; e++) { reg = EV_REG(*e); if (reg == 0x180 || ((reg & 0x1F8) == 0x100 && reg != 0x102) || reg == 0x110) break; }
		line = e < end ? e->line - EV_LATE(*e) : ~0u;
		if (line > y) {                         /* line y is whole; those up to the next with a move keep its last colour */
			bd_line(y, l, m);
			bw.hid = 0;
			if (line > y + 1) bd_line(y + 1, q, q);
			if (e >= end) break;
			y = line; l = m = q; at = 0; bd_l = 0;
		}
		if (reg == 0x180) { if (!*cc->chip_aga || !(c3 >> 13)) cc->aga_setcol(&c, 0, e->val, c3, c2); }
		else if (reg == 0x100) { c0 = e->val; sh |= c0; }
		else if (reg == 0x104) c2 = e->val;
		else if (reg == 0x106) c3 = e->val;
		else if (EV_AT(*e)) cc->sp_r->on = cc->sp_r->dat = 9;
		if (SP_BORD(c0, c3)) cc->sp_r->on |= 1;
		k = BD_NOW;
		if (k == q) continue;
		q = k;
		k = EV_LATE(*e) ? 64 : EV_PL(*e);
		if (k < bd_e0) { l = m = q; bw.np = 0; continue; }      /* the CPU's as well: whatever stands before it */
		if (!at) at = !*cc->beam_var && bd_hid(y) ? 2 : 1;
		if (at == 2) { bw.hid = 1; m = q; continue; }
		k = (u32)bd_at(e, y);
		if (k == ~0u) { l = m = q; bw.np = 0; }
		else if (k == ~1u) { if (*cc->beam_var) m = q; }
		else if (bw.pc + bw.np < BD_PIECES) {
			m = q;
			k = k << 24 | (bd_long(q) & 0xFFFFFF);
			if (bd_pc[bw.pc + bw.np] != k) { bd_pc[bw.pc + bw.np] = k; bw.chg = 1; }
			bw.np++;
		}
	}
	if (direct && *cc->xm && (sh & 0x40) && *cc->chip_ecs && fbw < 1280) mx_make(direct);
	if (bw.n != bd_n) { bd_n = bw.n; bw.chg = 1; }
	bd_side = bw.side;
	if (bw.chg) bd_look(0, MAXROWS);
	return bd_lo < bd_hi || cw_on;                  /* a frame with writes of the CPU is no idle one */
}

static void bd_rows(u32 y0, u32 y1, u32 v)
{
	if (y1 > MAXROWS) y1 = MAXROWS;
	if (y0 >= y1) return;
	bd_look(y0, y1);
	for (; y0 < y1; y0++) { bd_row[y0][0] = bd_row[y0][1] = v; if (bd_h[y0]) { bd_h[y0] = 0; bd_ph--; } }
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
/* The run's pieces beside a picture in the columns [x0, x1): their signature, 0 when either side has one colour; p: the pixels at the
 * screen's left edge and at x1 */
static u32 bd_see(const struct bd_run *q, u32 x0, u32 x1, u32 *p)
{
	const u32 *v = &bd_pc[q->pc], *const ve = v + q->np;
	u32 h = (2166136261u ^ (x0 << 16 | x1)) * 16777619u;
	int a = 0;
	p[0] = p[1] = q->px[0];
	for (; v < ve; v++) {
		const u32 x = (u32)bd_col(*v >> 24);
		if (x <= x1) p[1] = bd_px4(*v & 0xFFFFFF);
		if (x < x0 || x > x1) a = 1;
		h = (h ^ (x < x0 || x > x1 ? *v : p[1])) * 16777619u;
	}
	return a ? h | 1 : 0;
}
/* the run's border on row y beside [x0, x1); bd_b: the run whose whole line is in rgbl */
static const struct bd_run *bd_b;
static __attribute__((noinline)) void bd_put(const struct bd_run *q, u32 y, u32 x0, u32 x1)
{
	const u32 n = fbdepth >= 24 ? 4 : fbdepth >> 3, w = fbw, row = fb + y * fbrow;
	const u32 *v = &bd_pc[q->pc], *const ve = v + q->np;
	u8 *const o = (u8 *)*cc->rgbl;
	u32 x = 0, e, c = q->px[0];
	const int mem = n && (w + 4) * n <= MAXW * 4;
	if (!mem || bd_b != q) for (;; v++) {
		e = v < ve ? (u32)bd_col(*v >> 24) : w;
		if (!mem) {
			if (x < x0) cc->fill_span(row, x, e < x0 ? e : x0, c);
			if (e > x1) cc->fill_span(row, x > x1 ? x : x1, e, c);
			x = e;
		} else for (; x * n < e * n; x += 4 / n) *(u32 *)(void *)(o + x * n) = c;      /* up to 3 bytes too far: the next piece's */
		x = e;
		if (v >= ve) break;
		c = bd_px4(*v & 0xFFFFFF);
	}
	if (!mem) return;
	bd_b = q;
	if (x0) bmc->row_move(row, (u32)o, x0 * n);
	if (x1 < w) bmc->row_move(row + x1 * n, (u32)o + x1 * n, (w - x1) * n);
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
	bd_b = 0;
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
		const int odd = q->pc | bd_ph;
		i = (u32)a; k = (u32)b;
		if (p0 == p1 && !q->pc) {               /* else all: a row that has a picture now needs its right side */
			if (i < bd_lo) i = bd_lo;
			if (k > bd_hi) k = bd_hi;
		}
		for (; i < k; i++) {
			u32 *c = bd_row[i], x0, x1;
			if (odd) {                          /* pieces in this run, or somewhere on the screen */
				u32 p[2] = { q->px[0], q->px[1] }, s = 0;
				x0 = T->row_x0[i]; x1 = T->row_x1[i];
				if (q->pc == BD_HID && (x0 || x1 < w)) *cc->last_sig = 0;
				if (x0 >= x1) x0 = x1 = w;
				if (q->np && (x0 || x1 < w)) s = bd_see(q, x0, x1, p);
				p0 = p[0]; p1 = p[1];
				if (s) {
					if (s != bd_h[i]) { bd_ph += !bd_h[i]; bd_h[i] = s; bd_put(q, i, x0, x1); }
					c[0] = p0; c[1] = p1;
					continue;
				}
				if (bd_h[i]) { bd_h[i] = 0; bd_ph--; c[0] = c[1] = BD_NONE; }
			}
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
/* the frame drawn: nothing to look at when neither the display's setup nor a run changed; full: bit 0 the rows without a line of this frame have lost their picture; bit 1
 * lines were left as they are or moved, not drawn (cart/vecs.c flip, sc), so that the colours counted are not the frame's */
static void sp_end(void);
static void bd_scale(void);
static void bd_fill(const int *m, int full) { hp_end(full == 1); sp_end(); full &= 1; if (full || bd_lo < bd_hi) bd_draw(m, full); cw_b1 = CW_LINES; if (cw_go) cw_t2 = bmc->t2(); bd_scale(); dw_end(); }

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
#define DW_HALF (184 * 4)
#define DW_KEEP 8
static struct dw_ext { s32 lo, hi; } dw_now = { 9999, -9999 }, dw_new = { 9999, -9999 }, dw_old = { 9999, -9999 };
static s32 dw_n, dw_wait;         /* dw_wait: idl_left is counting */

/* a line's place: at the window's first shown pixel in 35 ns, wd pixels, each xs Mac pixels and 1 << s 35 ns wide.
 * {the first Mac column, the pixels cropped at the left, the pixels shown (0 or less: none)}. over: how many of them at the right
 * lie behind the fetch: they show where the screen has room and do not move the picture */
static const int *dw_line(int at, int wd, int xs, int s, int over)
{
	static int out[3];
	int w = (int)fbw, ox, cx = 0, a, b, k;
	if (!dw_sc) dw_sc = (u16)(xs << 8 | s);
	if (*cc->beam_var) ox = (w - wd * xs) / 2;
	else {
		a = ((at - DW_MID) >> s) * xs; b = a + (wd - over) * xs; k = (DW_HALF >> s) * xs;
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
/* the border's pieces on the scale of the frame's first line: with another one the next frame is scanned and drawn whole */
static void bd_scale(void)
{
	if (dw_sc && dw_sc != bd_sc) { bd_sc = dw_sc; *cc->last_sig = 0; }
	dw_sc = 0;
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
	*cc->idl_left = dw_wait ? 2 * DW_KEEP : hp_wait ? 8 : 0;
	dw_now = none;
	if (s != dw_shift) { dw_shift = s; *cc->last_sig = 0; }
	if (++dw_n >= DW_KEEP) { dw_n = 0; dw_old = dw_new; dw_new = none; }
}

/* The window's horizontal part is a flip-flop of Denise: set where her counter, which runs from 2 to 455 lores pixels on a line, equals the
 * start, cleared where it equals the stop, the start first when both do, and touched by nothing else, a line's end neither (Minimig
 * rtl/denise.v 106-113, 307-318; WinUAE drawing.cpp do_hstrt_aga, do_hstop_aga). A stop at or below the start, or past 455, leaves
 * it open into the next line, up to the stop there; a start that a line does not meet (0, 1, past 455) does not open it. OCS Denise's
 * counter is not set back on the first lines of a frame, whose strobe is STREQU (Minimig rtl/agnus.v 512; WinUAE drawing.cpp
 * handle_strobes): it goes on through ten lines of 454 pixels and meets every value of nine bits, so that the window is as the one met
 * last leaves it: $2801 to $30FF is open (vAmigaTS Agnus/DIW/OLDDIW diw10, photograph of an A500). DIWSTRT, DIWSTOP
 * and DIWHIGH count from the colour clock behind their move's on the line (vAmigaTS Denise/DIW/DIWH minmax3, photographs of an A500 and an A1200:
 * starts of 8 and 9 are met on the line that takes them back at colour clock 4, one of 10 is not). dw_scan follows it
 * through the frame's lines and notes each other window; two times when the frame ends otherwise than it began, as the frame after
 * a first one does. A line with more than one closed part is drawn by rg_draw (registers within a line); g0, g1: the widest. */
#define DW_RUNS 640
#define DW_FREE 10                              /* the first line behind them, */
#define DW_LAST ((2 + 10 * 454) & 511)          /* and the counter's value before it */
static struct dw_run dw_t[DW_RUNS + 1];
static int dw_n1, dw_on;                        /* the runs noted; the flip-flop; the line under way: */
static struct dw_run dw_l;
#define DW_G 12                                 /* closed parts of a line that has more than one, */
static short dw_g[512][2];                      /* of all lines */
static int dw_gn;
static void dw_part(int from, int to, int s, int e)     /* its pixels [from, to), the start at s and the stop at e */
{
	int k;
	for (k = 0; k < 2; k++) {
		const int p = (s <= e) != k ? s : e;            /* both in their order; at one place the start counts */
		if (p < from || p >= to) continue;
		if (p == s) {
			if (dw_on) continue;
			dw_on = 1;
			if (dw_l.hs < 0) dw_l.hs = (short)p;
			else {
				if (dw_l.n < DW_G && dw_gn + dw_l.n < 512) { short *const g = dw_g[dw_gn + dw_l.n++]; g[0] = dw_l.he; g[1] = (short)p; }
				if (p - dw_l.he > dw_l.g1 - dw_l.g0) { dw_l.g0 = dw_l.he; dw_l.g1 = (short)p; }
			}
		} else if (dw_on) { dw_on = 0; dw_l.he = (short)p; }
	}
}
static void dw_begin(void) { dw_l.hs = dw_on ? 2 : -1; dw_l.he = dw_l.g0 = dw_l.g1 = dw_l.n = 0; dw_l.g = (short)dw_gn; }
static void dw_note(int y)
{
	struct dw_run *const q = dw_t + dw_n1;
	if (dw_on) dw_l.he = 456;
	if (dw_l.hs < 0) dw_l.hs = dw_l.he = 0;
	if (dw_l.n < 2) dw_l.n = 0;
	if (dw_n1 && !dw_l.n && !q[-1].n && q[-1].hs == dw_l.hs && q[-1].he == dw_l.he && q[-1].g0 == dw_l.g0 && q[-1].g1 == dw_l.g1) return;
	if (dw_n1 == DW_RUNS) return;
	dw_gn += dw_l.n;
	dw_l.line = (short)y; *q = dw_l; dw_n1++;
}
static void dw_scan(const struct cev *ev, u32 a, u32 b, const u16 *r, u32 dm)
{
	const struct cev *const end = ev + b;
	const int nl = (int)*cc->rnd_nl;
	int k, was;
	for (k = 0; k < 2; k++) {
		const struct cev *q = ev + a;
		u32 ds = r[0x08E >> 1], de = r[0x090 >> 1], dh = r[0x1E4 >> 1];
		int y = 0, s, e, at, x;
		was = dw_on; dw_n1 = dw_gn = 0;
		ev_from(ev, r, dm);
#define DW_SE() (s = (int)((ds & 0xFF) | (dh & 0x8000 ? dh << 3 & 0x100 : 0)), e = (int)((de & 0xFF) | (dh & 0x8000 ? dh >> 5 & 0x100 : 0x100)))
		DW_SE();
		for (;;) {
			u32 reg = 0;
			int to = nl;
			for (; q < end; q++) {
				reg = EV_REG(*q);
				if (reg == 0x08E || reg == 0x090 || reg == 0x1E4) { to = q->line - EV_LATE(*q); break; }
			}
			if (to > nl) to = nl;
			if (y <= DW_FREE && to > DW_FREE && !*cc->chip_ecs) to = DW_FREE;
			if (to < y) to = y;
			/* the lines before that of the next move: from the second one on they are alike */
			for (x = 0; y < to && x < 2; x++, y++) { dw_begin(); dw_part(2, 456, s, e); dw_note(y); }
			if (to >= nl) break;
			y = to; at = 2; bd_l = 0;
			if (y == DW_FREE && !*cc->chip_ecs) dw_on = ((s - DW_LAST - 1) & 511) >= ((e - DW_LAST - 1) & 511);
			dw_begin();
			for (; q < end && q->line - EV_LATE(*q) <= (u32)y; q++) {
				reg = EV_REG(*q);
				if (reg != 0x08E && reg != 0x090 && reg != 0x1E4) continue;
				x = !EV_PL(*q) ? 0 : *cc->beam_var ? (EV_PL(*q) <= 28 ? 0 : 456) : 2 * ev_clk(q, (u32)y) + 2;
				if (x > 456) x = 456;
				if (x > at) { dw_part(at, x, s, e); at = x; }
				if (reg == 0x1E4) dh = *cc->chip_ecs ? q->val | 0x8000u : 0;
				else { dh = 0; if (reg == 0x08E) ds = q->val; else de = q->val; }
				DW_SE();
			}
			dw_part(at, 456, s, e); dw_note(y++);
		}
#undef DW_SE
		dw_t[dw_n1].line = 0x7FFF;
		if (dw_on == was) break;
	}
}

/* ---- colours within a line ----
 * A colour register written by the copper counts from its place on the line on (HRM 2: "The MOVE and SKIP instructions require two
 * memory cycles", of the odd ones alone: 4 colour clocks, 8 lores pixels). cart/vecs.c vecs_render has a palette for each line, as it is at
 * its end, and notes in lc_c what each move within the line changed. lc_set keeps the moves that lie within the pixels drawn, with
 * their places, and adds the late ones, which count for the next line and show in the last pixels of this one. lc_draw sets the line's table
 * (the frame CLUT's map, the palette's pixels, the HAM table) to the colours of the line's start and gives the pixels their colours from one
 * move to the next, one entry of it changed at each: a line costs one pass whatever the number of its moves, and leaves the table as
 * it was. A move shows from lores pixel 2 c of Denise's counter on, c its colour clock (cop_at), on AGA half a pixel later (WinUAE
 * drawing.cpp expand_drga_early; the photograph of vAmigaTS Denise/Registers/COLOR rulevern on an A1200): vecs_render draws a lores line with
 * twice the pixels for it. */
static struct lcol lc_c[LCOL_N + LCOL_N];
static int lc_n, lc_l, lc_w, lc_k;              /* moves, those of the line itself before the late ones; the line's pixels, lc_set's kind */
static u32 lc_24[256];                          /* fewer than 8 bits a pixel: the palette in 24 bits (cart/vecs.c out_rgb) */
static const struct cev *cw_ev;
static u32 cw_en;
#define LC_MAP (bw.direct == 2 && *bmc->clut_own)                /* the line goes through the frame CLUT's map */
#define LC_REG(e) (EV_REG(e) - 0x180 < 0x40)
static u32 lc_ix(u32 reg, u32 c3) { return ((reg - 0x180) >> 1) + (*cc->chip_aga ? c3 >> 13 << 5 : 0); }
static u32 lc_px(u32 c) { return fbdepth < 8 ? c : pix24(c); }
/* colour n of the line's palette is c from here on */
static void lc_tab(u32 n, u32 c)
{
	struct rtab *const T = *cc->rtab;
	u32 *const t = fbdepth < 8 ? lc_24 : T->pal, i;
	const int k = lc_k & 3;
	if (k > 1) {                                    /* cart/vecs.c ham_tab */
		c = fbdepth < 16 && *cc->clut_inv ? hp_key(c) : fbdepth >= 16 || (lc_k & LC_HB) ? pix24(c) : c;
		if (k == 3) { if (n < 64) T->pal[n << 2] = c; }
		else if (n < 16) for (i = n; i < 256; i += 64) T->pal[i] = c;
		return;
	}
	if (k == 1 && n - 32 < 32) return;              /* half of colour n - 32, whatever stands there */
	for (;;) {
		if (LC_MAP) { struct xmt *const x = *cc->xm; const u16 e = *xm_at(x, c); x->map[n] = e ? (u8)(e - 1) : x->m0[n]; }
		else t[n] = lc_px(c);
		if (k != 1 || n >= 32) break;
		n += 32; c = *cc->chip_aga ? c >> 1 & 0x7F7F7F : (c >> 5 & 0x070707) * 17;     /* half24 */
	}
	if ((lc_k & LC_ES) && n < 32) {                 /* ecs_shres_pal */
		i = n < 16 ? 64 + n : 80 + n;
		t[i] = lc_px(cc->ecs_shres24(c, 0)); t[i + 16] = lc_px(cc->ecs_shres24(c, 1));
	}
}
static struct rg_out rg_o;                      /* registers within a line (below) */
static int rg_at(u32 e, u32 at);
static int lc_set(int n, u32 y, u32 e, u32 dm, int w, int hs, int res, int kind)
{
	struct rtab *const T = *cc->rtab;
	const u16 *const r = T->r;
	const struct cop_ln *const l = cc->line_cop(r, (u16)dm, y);
	const struct cev *q = cw_ev + e, *const qe = cw_ev + cw_en;
	const int add = ((*cc->chip_aga << res) >> 1) - hs, two = cc->cop_at(l, 127) == 254;      /* no cycle taken: cycle s is colour clock 2 s */
	u16 c2 = r[0x104 >> 1], c3 = r[0x106 >> 1];
	int i, m = 0, k;
#define LC_AT(e, at) (((rg_o.cut ? 2 * rg_at(e, at) : two ? 4 * (int)(at) - 4 : 2 * cc->cop_at(l, (int)(at) - 1)) << res) + add)
	for (i = 0; i < n; i++) {
		k = LC_AT(lc_c[i].e, lc_c[i].at);
		if (k <= 0) continue;                       /* before the first pixel */
		if (m != i) lc_c[m] = lc_c[i];
		lc_c[m++].at = (u32)(k < w ? k : w);
	}
	lc_l = m;
	for (; q < qe && EV_LATE(*q) && q->line == (u16)(y + 1); q++) {
		if (EV_REG(*q) == 0x104) c2 = q->val;
		if (EV_REG(*q) == 0x106) c3 = q->val;
		if (!LC_REG(*q)) continue;
		k = LC_AT((u32)(q - cw_ev), EV_PL(*q));
		if (k >= w || m >= 2 * LCOL_N) break;
		n = (int)lc_ix(EV_REG(*q), c3);
		lc_c[m].rgb = T->fpal[n]; lc_c[m].n = (u32)n; lc_c[m].at = (u32)(k > 0 ? k : 0);
		if (cc->aga_setcol(T->fpal, (EV_REG(*q) - 0x180) >> 1, q->val, c3, c2)) { lc_c[m].nw = T->fpal[n]; m++; }
	}
	for (i = m; i-- > lc_l; ) T->fpal[lc_c[i].n] = lc_c[i].rgb;             /* the late ones are the next line's */
	lc_n = m; lc_w = w; lc_k = kind;
	return m;
}
/* n pixels through the frame CLUT's map, in place (cart/vecs.c map8) */
static inline void lc_map(u8 *p, int n, const u8 *t)
{
	u32 v = 0;
#define LC_1 "move.b (%0),%1; move.b (%2,%1.l),(%0)+; "
	for (; n >= 4; n -= 4) __asm__ volatile(LC_1 LC_1 LC_1 LC_1 : "+a"(p), "+d"(v) : "a"(t) : "cc", "memory");
	for (; n > 0; n--) __asm__ volatile(LC_1 : "+a"(p), "+d"(v) : "a"(t) : "cc", "memory");
}
static int lc_draw(u8 *raw, int skip, int nsp)
{
	struct rtab *const T = *cc->rtab;
	const u32 *const f = T->fpal;
	u32 *const o = *cc->rgbl + skip;
	u8 *const L = raw + skip;
	const int ham = lc_k & 2, dec = (lc_k & (LC_ES | LC_DEC)) == (LC_ES | LC_DEC);         /* the pixels are half as many already */
	const int by = fbdepth == 8 && (!ham || (lc_k & LC_HB)), w = lc_w >> dec, map = LC_MAP;
	const u32 *const t = ham || fbdepth >= 8 ? T->pal : lc_24, *const keep = T->t4;
	struct xmt *const x = *cc->xm;
	const struct lcol *q, *const qe = lc_c + lc_n;
	const u8 *const inv = *cc->clut_inv;
	u32 had[8] = { 0, 0, 0, 0, 0, 0, 0, 0 }, v, h = 0;
	int i, a = ham ? -skip : 0, b;
	if (t == lc_24) {
		for (i = 0; i < 256; i++) lc_24[i] = f[i];
		for (i = lc_k & 3 || lc_k & LC_ES ? 32 : 0; i--; ) lc_tab((u32)i, f[i]);
	}
	for (q = lc_c; q < qe; q++) if (!(had[q->n >> 5] >> (q->n & 31) & 1)) { had[q->n >> 5] |= 1u << (q->n & 31); lc_tab(q->n, q->rgb); }
	if (ham) h = t[0];
	for (q = lc_c; ; q++) {
		b = q < qe ? (int)q->at >> dec : w;
		if (a < b) {
			const u8 *s = L + a, *const e = L + b;
			if (by) {
				u8 *d = L + a;
				if (map) lc_map(d, b - a, x->map);
				else if (ham && inv) { for (; s < e; ) { v = *s++; h = (h & keep[v]) | t[v]; *d++ = inv[h]; } hp_at(h); }
				else if (ham) for (; s < e; ) { v = *s++; h = (h & keep[v]) | t[v]; *d++ = (u8)h; }
				else for (; s < e; ) { v = *s++; *d++ = (u8)t[v]; }
			} else {
				u32 *d = o + a;
				if (ham) for (; s < e; ) { v = *s++; h = (h & keep[v]) | t[v]; *d++ = h; }
				else for (; s < e; ) { v = *s++; *d++ = t[v]; }
			}
			a = b;
		}
		if (q >= qe) break;
		if (inv && !ham) hp_at(hp_key(q->nw));
		if (map && !(lc_k & 1)) { const u16 g = *xm_at(x, q->nw); x->map[q->n] = g ? (u8)(g - 1) : x->m0[q->n]; }
		else lc_tab(q->n, q->nw);
	}
	/* HAM holds its colour under a sprite: its pixels last, each with the colour at its place */
	if (ham) for (i = 0; i < nsp; i++) {
		const u32 at = T->spx[i], n = (*cc->spc)[i];
		v = f[n];
		for (q = qe; q-- > lc_c; ) if (q->n == n) { if (q->at <= at) { v = q->nw; break; } v = q->rgb; }
		if (fbdepth >= 16 || by) v = pix24(v);
		if (by) L[at] = (u8)v; else o[at] = v;
	}
	for (i = lc_n; i-- > lc_l; ) lc_tab(lc_c[i].n, lc_c[i].rgb);            /* the late ones are the next line's */
	return !by;
}
static u32 lc_top(const struct cev *ev, u32 k, const u16 *r, u32 hs, u16 *c)
{
	struct rtab *const T = *cc->rtab;
	u32 *const p = T->refpal, i, j, to, hit = 0;
	u16 c2, c3;
	for (j = k; j && ev[j - 1].line == ev[k - 1].line; j--) if (LC_REG(ev[j - 1]) && 4 * EV_AT(ev[j - 1]) > hs + 4) hit = 1;
	if (!hit) return 0;
	for (to = k; ; to = j) {                        /* twice: to its end, is one of them another colour; to its start */
		for (i = 0; i < 256; i++) p[i] = T->pal0[i];
		for (c2 = r[0x104 >> 1], c3 = r[0x106 >> 1], i = 0; i < to; i++) {
			const u32 reg = EV_REG(ev[i]);
			if (reg == 0x104) c2 = ev[i].val;
			else if (reg == 0x106) c3 = ev[i].val;
			else if (LC_REG(ev[i]) && cc->aga_setcol(p, (reg - 0x180) >> 1, ev[i].val, c3, c2) && i >= j && 4 * EV_AT(ev[i]) > hs + 4) hit = 2;
		}
		if (to == j) break;
		if (hit < 2) return 0;
	}
	c[0] = c2; c[1] = c3;
	return j + 1;
}

/* ---- registers within a line ----
 * "A register acts from its write on" (AA pp. 16-22): a line within which the copper moves BPLCON0 to 4, FMODE, a modulo, DDFSTRT, DDFSTOP,
 * CLXCON, BPLxDAT or a sprite pair's attach bit to another value is made here as the chips make it, beside vecs_render's way, which has one
 * value of each for a line. vecs_render notes such moves with the value before (rg_note).
 * rg_line goes through the line's fetch: Agnus reads a plane's word in its slot when BPLCON0, four colour clocks behind its move, has the plane on;
 * a pointer moves on by what is read, and by the modulo of the time of its last word (cart/vecs.c cop_lines has the slots' order; vAmigaTS
 * Agnus/Copper/oldJump jumpbpu1 to 3, photographs: the words of each plane on the switched line). A read of plane 1, or a move to BPL1DAT, hands
 * the words of all planes on, those not read as they were left. What the line is laid out from is put into the registers for it (r): the fetch's start and stop as the beam
 * met them, the finest pixels and the most planes; rg_end puts them back.
 * rg_draw: Denise loads the words at the next place of the line that BPLCON1's scroll value names then, for the odd and the even planes each, and
 * shifts them out with the pixels of BPLCON0's resolution; the planes are those it has on at the load, the resolution counts for a word under
 * way as well (vAmigaTS Agnus/Registers/DMACON bpumod1 to 4, resmod1 to 4, photographs). One loaded before cuts the last one off, none leaves colour 0 behind it. The
 * line is then cut at each move and each edge of the window's closed parts, and every piece gets its sprites, its collisions and its colours from
 * the registers as they stand there. Colours moved on the same line are lc_set's.
 * A move at colour clock c counts for the pixels from lores pixel 2 c + 2 of Denise's counter on, for the loads and the shifting one behind that,
 * for BPLAM from 2 c + 1 1/2, for the sprites' banks from 2 c - 1/2, for the attach bit from 2 c + 1 (WinUAE drawing.cpp expand_drga,
 * expand_drga_early, lts_unaligned_aga). Places here are in 35 ns from the counter's 0.
 * Not made here, drawn with the last value of each: a line in ECS super-hires, with scan doubling, on a beam of the program's own. */
#define RG_V 20
#define RG_AG 4                                 /* colour clocks from a move to its fetch */
enum { V_C0, V_C1, V_C2, V_C3, V_C4, V_FM, V_DS, V_DE, V_M1, V_M2, V_CX, V_CX2, V_DAT, V_AM = RG_V, V_ATT, V_WIN };
static const u16 rg_reg[12] = { 0x100, 0x102, 0x104, 0x106, 0x10C, 0x1FC, 0x092, 0x094, 0x108, 0x10A, 0x098, 0x10E };
static struct rg_note rg_note[RG_N];
/* the registers that the copper's cycles go by, from behind the move e on (the first: from the line's start), its line and DMACON */
static struct rg_cy { u32 e; u16 v[4]; } rg_y[RG_N + 1];
static int rg_yn;
static u32 rg_ln; static u16 rg_dm;
static struct rg_mv { s16 c; u8 i; u16 v; } rg_m[RG_N + RG_N];   /* the line's moves by their colour clock */
static u16 rg_v0[RG_V], rg_sv[5];               /* the values at the line's start; r's own (rg_end) */
static u16 rg_rr[256];                          /* the registers the copper's cycles go by */
static int rg_n, rg_res;
#define RG_R 80                                 /* runs: blocks fetched alike, */
static struct rg_run { s16 a, n, step; u8 np, bw; u16 at; u32 base[8]; } rg_r[RG_R];        /* the first one's place, their distance; at: their pixels in rg_c */
static int rg_rn;
static u32 rg_w[RG_N + RG_N + 8][2];            /* words that were moved, not read */
static u32 rg_c32[(MAXW + 512) / 4];            /* the fetched pixels, as they stand in memory */
#define rg_c ((u8 *)rg_c32)
static s16 rg_cl[DW_G + 2][2]; static int rg_cn;        /* the window's closed parts */
static int rg_ix(u32 reg)
{
	int i;
	if (reg - 0x110 < 0x10) return V_DAT + (int)((reg - 0x110) >> 1);
	for (i = 0; i < 12; i++) if (rg_reg[i] == reg) return i;
	return -1;
}
static int rg_np(u16 c0, u16 fm, int *res, int *bw)      /* cart/vecs.c nplanes */
{
	static const u8 bws[4] = { 0, 1, 1, 2 };
	const int aga = *cc->chip_aga;
	int n = c0 >> 12 & 7, s = *cc->chip_ecs && (c0 & 0x40) ? 2 : c0 >> 15, b = aga ? bws[fm & 3] : 0;
	*res = s; *bw = b;
	if (!aga) { if (n == 7) n = 6; }
	else if (c0 & 0x10) n = n ? 0 : 8;
	return s > b && n > (8 >> (s - b)) ? 0 : n;
}
#define RG_DMA(c0, n) ((n) == 6 && ((c0) & 0x1000) ? 4 : (n))      /* cart/vecs.c PL_DMA */
static u32 rg_word(int k, u16 v) { rg_w[k][0] = rg_w[k][1] = (u32)v << 16 | v; return (u32)rg_w[k]; }
/* n blocks alike from place a on, plane p's words at base[p] */
static void rg_run(int a, int n, int step, int np, int bw, const u32 *base)
{
	struct rg_run *q = &rg_r[rg_rn];
	int i, at = rg_rn ? q[-1].at + (q[-1].n << (4 + q[-1].bw)) : 0;
	if (rg_rn == RG_R || at + (n << (4 + bw)) > MAXW) return;
	q->a = (s16)a; q->n = (s16)n; q->step = (s16)step; q->np = (u8)np; q->bw = (u8)bw; q->at = (u16)at;
	for (i = 0; i < np; i++) q->base[i] = base[i];
	rg_rn++;
}
/* the fetch from colour clock s on: the runs, and the pointers behind the line */
static void rg_fetch(int s, const u16 *r, const u32 *pt)
{
	static const u8 seq[3][8] = { { 1, 0 }, { 3, 1, 2, 0 }, { 7, 3, 5, 1, 6, 2, 4, 0 } };       /* the planes by the slots of 2, 4 and 8 */
	const u32 mask = *cc->chip_mask;
	const struct rg_mv *q = rg_m, *const qe = rg_m + rg_n;
	u16 v[RG_V];
	u32 dp[8], b[8], *const pn = rg_o.pt;
	int lf[8], i, p, k, t, te = 0, np = 0, nf = 0, res, bw = 0, blk = 8, ns = 8, d[2], nw = 8, new = 1, tn;
	const u8 *sq = seq[2];
	for (i = 0; i < RG_V; i++) v[i] = rg_v0[i];
	for (p = 0; p < 8; p++) { dp[p] = rg_word(p, v[V_DAT + p]); pn[p] = pt[p]; lf[p] = -1; }
	rg_rn = 0;
	for (t = s; ; ) {
		for (tn = 1 << 14; q < qe; q++) {               /* the moves that count by now; tn: the next one that changes the fetch */
			const int dat = q->i >= V_DAT;
			k = dat ? q->c + 1 : q->c + RG_AG;
			if (q->i != V_C0 && q->i != V_FM && !dat) continue;
			if (k > t) { tn = k; break; }
			v[q->i] = q->v;
			if (!dat) { new = 1; continue; }
			dp[q->i - V_DAT] = rg_word(nw++, q->v);
			if (q->i == V_DAT) rg_run(8 * q->c + 12, 1, 0, *cc->chip_aga ? 8 : 6, bw, dp);
		}
		if (new && (!te || t < te)) {
			np = rg_np(v[V_C0], v[V_FM], &res, &bw); nf = RG_DMA(v[V_C0], np);
			blk = (16 << bw) >> (res + 1); ns = blk < 8 ? blk : 8; sq = seq[ns >> 2];
			te = s + (cc->ddf_n(d, r[0x092 >> 1], r[0x094 >> 1], v[V_C0], res, bw) >> bw) * blk;
			new = 0;
		}
		if (t >= te) { if (tn > 0xFF) break; t = tn; continue; }
		k = (t - s) & (blk - 1);
		if (!k && (i = ((tn < te ? tn - ns : te) - t) / blk) > 0) {    /* whole blocks alike; the last before a change by its slots */
			if (np) {
				if (np > nf) i = 1;                     /* planes shown and not read: the same word for each block */
				for (p = 0; p < nf; p++) {
					b[p] = pn[p] & mask;
					pn[p] = b[p] + (u32)(i * (2 << bw));
					dp[p] = pn[p] - (2u << bw);
				}
				for (k = 0; k < ns; k++) if (sq[k] < nf) lf[sq[k]] = t + (i - 1) * blk + k;
				for (; p < np; p++) b[p] = dp[p];
				rg_run(8 * (t + ns) + 4, i, blk * 8, np, bw, b);
			}
			t += i * blk;
			continue;
		}
		if (k < ns && (p = sq[k]) < nf) {
			dp[p] = pn[p] & mask; pn[p] = dp[p] + (2u << bw); lf[p] = t;
			if (!p) rg_run(8 * t + 12, 1, 0, *cc->chip_aga ? 8 : 6, bw, dp);
		}
		t++;
	}
	/* the modulo with each plane's word of the last block */
	for (p = 0; p < 8; p++) if (lf[p] >= te - blk) {
		u16 m = rg_v0[V_M1 + (p & 1)];
		for (q = rg_m; q < qe; q++) if (q->i == V_M1 + (p & 1) && q->c < lf[p]) m = q->v;
		pn[p] += (u32)(s32)(s16)(m & ~1);
	}
}
static int rg_at(u32 e, u32 at)
{
	const struct rg_cy *q = &rg_y[rg_yn - 1];
	while (q > rg_y && q->e >= e) q--;
	rg_rr[0x100 >> 1] = q->v[0]; rg_rr[0x1FC >> 1] = q->v[1]; rg_rr[0x092 >> 1] = q->v[2]; rg_rr[0x094 >> 1] = q->v[3];
	return cc->cop_at(cc->line_cop(rg_rr, rg_dm, rg_ln), (int)at - 1);
}
/* The place of DDFSTRT (i V_DS), or of DDFSTOP behind s: where the beam meets the value it has then, else 0 */
static int rg_meet(int i, int s)
{
	int k, t = 0, v = rg_v0[i], to;
	const int m = *cc->chip_ecs ? 0xFE : 0xFC;
	for (k = 0; k <= rg_n; k++) {
		if (k < rg_n && rg_m[k].i != i) continue;
		to = k < rg_n ? rg_m[k].c + RG_AG + 1 : 0x7FFF;
		if ((v & m) >= t && (v & m) < to && (v & m) > s) return v & m;
		if (k < rg_n) { t = to; v = rg_m[k].v; }
	}
	return 0;
}
/* line y with n moves noted (rg_note), e: the first move behind it, r: the registers at its end, dm: DMACON; hs, he: its window, dq: the one of dw_scan.
 * force: a sprite pair's attach bit is moved. 1: to be drawn by rg_draw, r laid out for it, rg_o set. */
static void rg_end(u16 *r);
static int rg_line(int n, u32 y, u32 e, u16 *r, u32 dm, const u32 *pt, int hs, int he, const struct dw_run *dq, int force)
{
	const struct cev *q, *const qe = cw_ev + cw_en;
	int i, k, m = 0, c, was = 0, s, d, np, res, bw, x, hit = force;
	u16 v[RG_V];
	rg_o.cut = 0; *cc->spr_atn = 0;
	if (*cc->beam_var || (dm & 0x300) != 0x300 || (r[0x1FC >> 1] & 0xC000)) return 0;
	for (i = 0; i < RG_V; i++) rg_v0[i] = r[(i < V_DAT ? rg_reg[i] : 0x110 + 2 * (i - V_DAT)) >> 1];
	for (k = n; k--; ) rg_v0[rg_ix(EV_REG(cw_ev[rg_note[k].e]))] = rg_note[k].old;
	for (i = 0; i < RG_V; i++) v[i] = rg_v0[i];
	rg_yn = 1; rg_ln = y; rg_dm = (u16)dm;
	rg_y[0].v[0] = v[V_C0]; rg_y[0].v[1] = v[V_FM]; rg_y[0].v[2] = v[V_DS]; rg_y[0].v[3] = v[V_DE];
	rg_rr[0x08E >> 1] = r[0x08E >> 1]; rg_rr[0x090 >> 1] = r[0x090 >> 1]; rg_rr[0x1E4 >> 1] = r[0x1E4 >> 1];
	for (k = 0, q = cw_ev + e; ; k++) {              /* the noted ones, then those that count for the next line and are made on this one */
		const struct cev *w;
		if (k < n) w = cw_ev + rg_note[k].e;
		else { if (q >= qe || !EV_LATE(*q) || q->line != (u16)(y + 1)) break; w = q++; }
		i = rg_ix(EV_REG(*w));
		if (i < 0 || (v[i] == w->val && i < V_DAT) || m == RG_N + RG_N) continue;
		c = rg_at((u32)(w - cw_ev), EV_PL(*w));
		if (c < was) c = was;
		was = c;
		rg_m[m].c = (s16)c; rg_m[m].i = (u8)i; rg_m[m++].v = v[i] = w->val;
		if ((i == V_C0 || (i >= V_FM && i <= V_DE)) && rg_yn <= RG_N) {
			struct rg_cy *const t = &rg_y[rg_yn++];
			t->e = (u32)(w - cw_ev); t->v[0] = v[V_C0]; t->v[1] = v[V_FM]; t->v[2] = v[V_DS]; t->v[3] = v[V_DE];
		}
	}
	rg_n = m;
	/* the fetch: where it starts and ends */
	s = rg_v0[V_DS]; d = rg_v0[V_DE];
	for (k = 0; k < m; k++) if (rg_m[k].i == V_DS || rg_m[k].i == V_DE) break;
	if (k < m) {
		if (!(s = rg_meet(V_DS, 0))) s = 0xE0;
		if (!(d = rg_meet(V_DE, s))) d = 0xD8;
	}
	/* the most planes and the finest pixels while it runs */
	for (i = 0; i < RG_V; i++) v[i] = rg_v0[i];
	np = 0; rg_res = 0; bw = 0;
	for (k = 0; ; k++) {
		int a, b;
		if (k == m || rg_m[k].i == V_C0 || rg_m[k].i == V_FM) {
			a = rg_np(v[V_C0], v[V_FM], &res, &b);
			if (a) { if (a > np) np = a; if (res > rg_res) rg_res = res; if (b > bw) bw = b; }
		}
		if (k == m) break;
		if (rg_m[k].i == V_C0 && rg_m[k].c + RG_AG <= s) np = rg_res = bw = 0;      /* before the fetch: only what stands as it begins */
		v[rg_m[k].i] = rg_m[k].v;
	}
	if (!np || (rg_res == 2 && !*cc->chip_aga)) return 0;
	for (k = 0; k < 4; k++) { static const u16 g[4] = { 0x100, 0x092, 0x094, 0x102 }; rg_sv[k] = r[g[k] >> 1]; }
	rg_sv[4] = r[0x1FC >> 1];
	r[0x092 >> 1] = (u16)s; r[0x094 >> 1] = (u16)d; r[0x102 >> 1] = rg_v0[V_C1];
	r[0x100 >> 1] = (u16)((r[0x100 >> 1] & ~0xFC50) | (rg_res == 2 ? 0x40 : rg_res << 15) | (np & 7) << 12 | (np & 8) << 1);
	r[0x1FC >> 1] = (u16)((r[0x1FC >> 1] & ~3) | (bw == 2 ? 3 : bw));
	{ int g[2]; if (cc->ddf_n(g, (u16)s, (u16)d, r[0x100 >> 1], rg_res, bw) <= 0) { rg_o.cut = 1; goto back; } s = g[0]; }
	if (!*cc->chip_ecs && s < 0x18) { rg_o.cut = 1; goto back; }
	/* the window: its parts before the first word left out, the closed ones between the others kept */
	rg_cn = 0;
	k = 16 << bw >> rg_res; x = 2 * s + (k >= 16 ? 16 : k) + 1;
	if (dq) {
		hs = dq->hs; he = dq->he;
		if (dq->n) for (i = 0; i < dq->n; i++) { rg_cl[i][0] = dw_g[dq->g + i][0]; rg_cl[i][1] = dw_g[dq->g + i][1]; }
		else if ((i = dq->g1 > dq->g0)) { rg_cl[0][0] = dq->g0; rg_cl[0][1] = dq->g1; }
		for (k = 0; k < i; k++) {
			if (rg_cl[k][0] <= x) { hs = rg_cl[k][1]; continue; }
			rg_cl[rg_cn][0] = rg_cl[k][0]; rg_cl[rg_cn++][1] = rg_cl[k][1];
		}
		if (dq->n) hit = 1;
	}
	/* does a move show? */
	if (hs > x) x = hs;
	for (k = 0; k < m && !hit; k++) {
		const int j = rg_m[k].i;
		c = rg_m[k].c;
		if (j == V_M1 || j == V_M2) hit = c >= d && c < d + 8;      /* beside the last words */
		else if (j == V_DS || j == V_DE) hit = (rg_v0[V_DS] != rg_sv[1] || rg_v0[V_DE] != rg_sv[2]);
		else if (((j == V_C0 || j == V_FM) && c + RG_AG > s && c < d + 8) || j >= V_DAT) hit = 1;
		else hit = 2 * c + 2 > x && 2 * c + 2 < he;
	}
	if (!hit) { rg_o.cut = 1; goto back; }
	rg_fetch(s, r, pt);
	for (rg_o.fine = k = 0; k < m; k++) if (rg_m[k].i == V_C4) rg_o.fine = 1;
	rg_o.hs = hs; rg_o.he = he; rg_o.planes = np; rg_o.cut = 1;
	return 1;
back:
	rg_end(r);
	return 0;
}
static void rg_end(u16 *r)
{
	static const u16 g[5] = { 0x100, 0x092, 0x094, 0x102, 0x1FC };
	int k;
	if (rg_o.cut) for (k = 0; k < 5; k++) r[g[k] >> 1] = rg_sv[k];
	rg_o.cut = 0;
}
/* what the loads and the shifters go by from place t on */
static struct rg_seg { s16 t, m; s16 d[2]; u8 ps, np; } rg_s[RG_N + RG_N + 2];
static int rg_sn;
static void rg_segs(void)
{
	u16 v[3] = { rg_v0[V_C0], rg_v0[V_C1], rg_v0[V_FM] };
	int k, res, bw, t = -0x4000;
	rg_sn = 0;
	for (k = 0; ; k++) {
		struct rg_seg *const g = &rg_s[rg_sn];
		const u32 c1 = v[1];
		g->np = (u8)rg_np(v[0], v[2], &res, &bw);
		g->t = (s16)t; g->m = (s16)(((64 << bw) >> res) - 1); g->ps = (u8)(4 >> res);
		g->d[0] = (s16)(c1 << 2 & 0x3C); g->d[1] = (s16)(c1 >> 2 & 0x3C);
		if (*cc->chip_aga) { g->d[0] = (s16)(g->d[0] | (c1 >> 8 & 3) | (c1 >> 4 & 0xC0)); g->d[1] = (s16)(g->d[1] | (c1 >> 12 & 3) | (c1 >> 8 & 0xC0)); }
		g->d[0] = (s16)(g->d[0] & g->m & -g->ps); g->d[1] = (s16)(g->d[1] & g->m & -g->ps);
		if (!rg_sn || g->t > g[-1].t) rg_sn++; else { g->t = g[-1].t; g[-1] = *g; }
		for (; k < rg_n && rg_m[k].i != V_C0 && rg_m[k].i != V_C1 && rg_m[k].i != V_FM; k++) ;
		if (k >= rg_n) break;
		v[rg_m[k].i == V_FM ? 2 : rg_m[k].i] = rg_m[k].v;
		t = 8 * rg_m[k].c + 12;
	}
	rg_s[rg_sn].t = 0x7FFF;
}
/* loops over n pixels, four in a round */
#define RG_4(one, n, ...) do { int n_ = (n); for (; n_ >= 4; n_ -= 4) __asm__ volatile(one one one one : __VA_ARGS__); for (; n_ > 0; n_--) __asm__ volatile(one : __VA_ARGS__); } while (0)
/* the longs t[s[]] to d; the bytes to s itself */
static void rg_l(u32 *d, const u8 *s, int n, const u32 *t)
{
	u32 v = 0;
	RG_4("move.b (%1)+,%2; move.l (%3,%2.l*4),(%0)+; ", n, "+a"(d), "+a"(s), "+d"(v) : "a"(t) : "cc", "memory");
}
static void rg_b(u8 *s, int n, const u32 *t)
{
	u32 v = 0;
	RG_4("move.b (%0),%1; move.b (3,%2,%1.l*4),(%0)+; ", n, "+a"(s), "+d"(v) : "a"(t) : "cc", "memory");
}
/* n pixels from s to d, each 1 << f of the line's, the planes m of them; or: beside those that stand there */
static void rg_put(u8 *d, const u8 *s, int n, int f, u32 m, int or)
{
	if (n <= 0) return;
	if (m == ~0u) {
		if (f == 1) RG_4("move.b (%1),(%0)+; move.b (%1)+,(%0)+; ", n, "+a"(d), "+a"(s) : : "cc", "memory");
		else if (f) for (; n; n--) { const u32 c = *s++ * 0x01010101u; *(u32 *)(void *)d = c; d += 4; }
		else {
			for (; n >= 4; n -= 4) { u32 c = *(const u32 *)(const void *)s; s += 4; __asm__("" : "+d"(c)); *(u32 *)(void *)d = c; d += 4; }
			for (; n; n--) *d++ = *s++;
		}
		return;
	}
	for (; n; n--) {
		const u8 c = *s++ & (u8)m;
		int k;
		for (k = 1 << f; k; k--, d++) *d = or ? *d | c : c;
	}
}
static void rg_zero(u8 *d, int n) { for (; n >= 4; n -= 4) { *(u32 *)(void *)d = 0; d += 4; } for (; n > 0; n--) *d++ = 0; }
/* the shifters' pixels: line L, w pixels of resolution rg_res, the first at place x0 */
static void rg_shift(u8 *L, int w, int x0)
{
	const int sh = 2 - rg_res;
	int g, gn, r, i, j, k;
	for (k = 0; k < rg_rn; k++) cc->c2p_line(rg_c32 + (rg_r[k].at >> 2), rg_r[k].base, rg_r[k].np, rg_r[k].n * (2 << rg_r[k].bw), 0);
	for (k = 0, gn = 1; k < rg_sn; k++) if (rg_s[k].d[0] != rg_s[k].d[1]) gn = 2;
	for (g = 0; g < gn; g++) {
		const u32 m = gn == 1 ? ~0u : g ? 0xAA : 0x55;
		u32 pm = m;                                     /* the load before: the planes it took, */
		int z0 = 0;                                     /* the line is made up to here, */
		int px = 0, pn = 0;                             /* its place, */
		const u8 *ps = 0;                               /* its pixels */
		for (r = 0, i = 0, j = 0; ; ) {
			int a, x, n, nx = 0x7FFF, t = 0, u, c;
			if (r < rg_rn) {
				const struct rg_run *const q = &rg_r[r];
				a = q->a + i * q->step;
				while (rg_s[j + 1].t <= a) j++;
				for (t = j; ; t++) {
					const int lo = a > rg_s[t].t ? a : rg_s[t].t;
					x = lo + ((4 + rg_s[t].d[g] - lo) & rg_s[t].m);
					if (x < rg_s[t + 1].t) break;
				}
				/* the next words are there before: these never show */
				c = i + 1 < q->n ? a + q->step : r + 1 < rg_rn ? q[1].a : 0x7FFF;
				if (c <= x) { if (++i >= q->n) { r++; i = 0; } continue; }
				/* so many blocks that load one behind the other */
				n = 1;
				if (q->step == rg_s[t].m + 1 && i + 1 < q->n) {
					n = (rg_s[t + 1].t - 1 - x) / q->step + 1;
					if (n > q->n - i) n = q->n - i;
				}
				nx = x;
			} else n = 0;
			if (ps) {                                   /* the one before, up to this one */
				for (u = 0; pn > 0 && px < nx; ) {
					int f, e, z, y;
					while (rg_s[u + 1].t <= px) u++;
					z = rg_s[u].ps; e = rg_s[u + 1].t < nx ? rg_s[u + 1].t : nx;
					k = e >= px + pn * z ? pn : (e - px + z - 1) / z;
					f = 0; while ((z >> f) > (1 << sh)) f++;
					y = (px - x0) >> sh; c = k;
					px += k * z; pn -= k;
					if (y < 0) { const int o = (-y + (1 << f) - 1) >> f; c -= o; y += o << f; ps += o; k -= o; if (c <= 0) { ps += k; continue; } }
					if (y + (c << f) > w) c = (w - y) >> f;
					if (!g && c > 0) { rg_zero(L + z0, y - z0); z0 = y + (c << f); }      /* no load: colour 0 */
					rg_put(L + y, ps, c, f, pm, g);
					ps += k;
				}
			}
			if (!n) break;
			pm = rg_r[r].np > rg_s[t].np ? m & ((1u << rg_s[t].np) - 1) : m;
			px = nx; pn = n << (4 + rg_r[r].bw); ps = rg_c + rg_r[r].at + (i << (4 + rg_r[r].bw));
			i += n;
			if (i >= rg_r[r].n) { r++; i = 0; }
		}
		if (!g) rg_zero(L + z0, w - z0);
	}
}
/* the line's colours. Each table with the palette it is made from */
static u32 rg_src[256], rg_px[256], rg_eh[32], rg_pg[2];     /* rg_pg: rg_in's pg as they were made, of the first 32 colours and the others */
static u32 rg_hv[256], rg_hm[256], rg_hs[64];    /* HAM's tables (cart/vecs.c ham_tab) and the colours in them; */
static u8 rg_hk;                                /* 2: of six planes, 3: eight, 0: none yet */
static u8 rg_dp[4][256];                        /* the last two playfields' colours (dpf_map), by their registers */
static u32 rg_dk[4], rg_dn;
static const u8 *rg_dual(u16 c2, u16 c3, u16 c4)
{
	const u32 k = 1u << 31 | (u32)(c2 & 0x7F) | (c4 & 0xFF00u) | (u32)(c3 & 0x1C00) << 8;
	const u8 *t;
	int i;
	for (i = 0; i < 4; i++) if (rg_dk[i] == k) return rg_dp[i];
	i = (int)(rg_dn++ & 3); rg_dk[i] = k; t = cc->dpf_map(c2, c3, c4);
	{ int j; for (j = 0; j < 256; j++) rg_dp[i][j] = t[j]; }
	return rg_dp[i];
}
static u8 rg_ok[2], rg_24;                         /* they stand for this frame; pixels in 24 bits (cart/vecs.c ham_nat) */
static u32 rg_pix(u32 c) { return rg_24 ? c : pix24(c); }
#define RG_HALF(c) (*cc->chip_aga ? (c) >> 1 & 0x7F7F7F : ((c) >> 5 & 0x070707) * 17)      /* half24 */
static void rg_col(u32 n, u32 c)
{
	struct xmt *const x = *cc->xm;
	const u32 h = RG_HALF(c);
	rg_src[n] = c;
	if (LC_MAP) {
		u16 e = *xm_at(x, c);
		rg_px[n] = e ? e - 1u : x->m0[n];
		if (n < 32) { e = *xm_at(x, h); rg_eh[n] = e ? e - 1u : x->m0[n + 32]; }
	} else {
		rg_px[n] = rg_pix(c);
		if (n < 32) rg_eh[n] = rg_pix(h);
	}
}
/* colour n of HAM's table (lc_tab) */
static void rg_ham1(u32 n, u32 c)
{
	const u32 v = fbdepth < 16 && *cc->clut_inv ? hp_key(c) : rg_pix(c);
	u32 i;
	rg_hs[n] = c;
	if (rg_hk == 3) rg_hv[n << 2] = v; else for (i = n; i < 256; i += 64) rg_hv[i] = v;
}
static void rg_hamt(int kind)
{
	struct rtab *const T = *cc->rtab;
	const u32 n = kind == 3 ? 64 : 16;
	u32 i;
	if (rg_hk != kind) {
		cc->ham_tab(rg_src, kind == 3, 1); rg_hk = (u8)kind; rg_o.pal = 1;
		for (i = 0; i < 256; i++) { rg_hv[i] = T->pal[i]; rg_hm[i] = T->t4[i]; }
		for (i = 0; i < n; i++) rg_hs[i] = rg_src[i];
	} else for (i = 0; i < n; i++) if (rg_hs[i] != rg_src[i]) rg_ham1(i, rg_src[i]);
}
struct rg_pc { s16 b; u8 k, l; u16 s; };         /* a piece: its end, its kind as pal_ehb, its last playfield pixel, the sprites' pixels up to its end */
#define RG_E (4 * RG_N + 2 * DW_G + SPR_AT + 4)
static struct rg_pc rg_p[RG_E + 1];
/* the line: g->w pixels from raw + skip on. 1: longs in rgbl; 0: bytes in place, ready for the screen */
static int rg_draw(const struct rg_in *g)
{
	struct rtab *const T = *cc->rtab;
	u8 *const L = g->raw + g->skip, *const pc = *cc->spc;
	const int w = g->w, sh = 2 - g->res, aga = *cc->chip_aga;
	static struct rg_e { s16 x; u8 i; u16 v; } es[RG_E];
	struct rg_e *en = es, *e;
	u16 v[V_WIN + 1];
	int i, k, a, b, np = 0, nsp = 0, res, fw, ham = 0, high = 0;             /* high: colours from 32 on */
	rg_res = g->res; rg_o.pal = 0;
	rg_segs();
	rg_shift(L, w, g->x0);
	/* the cuts, by their pixels */
#define RG_CUT(place, ix, val) do { struct rg_e *z = en++; const s16 x_ = (s16)(((place) - g->x0 + (1 << sh) - 1) >> sh); \
		for (; z > es && z[-1].x > x_; z--) *z = z[-1]; \
		z->x = x_; z->i = (u8)(ix); z->v = (u16)(val); } while (0)
	for (i = 0; i < RG_V; i++) v[i] = rg_v0[i];
	v[V_AM] = v[V_C4]; v[V_ATT] = *cc->spr_atm; v[V_WIN] = 0;
	/* the first word opens the display (vecs_render, cut) */
	RG_CUT(!rg_rn ? 0x3000 : rg_r[0].a > 4 * g->hs ? rg_r[0].a : 4 * g->hs, V_WIN, 1);
	for (k = 0; k < rg_n; k++) {
		const int x = 8 * rg_m[k].c;
		i = rg_m[k].i;
		if (i == V_C4) { RG_CUT(x - 2, V_C4, rg_m[k].v); RG_CUT(x + 6, V_AM, rg_m[k].v); }
		else if (i == V_C0 || i == V_C2 || i == V_C3 || ((i == V_CX || i == V_CX2) && g->clx)) RG_CUT(x + 8, i, rg_m[k].v);
	}
	for (k = 0; k < *cc->spr_atn; k++) RG_CUT(4 * cc->spr_at[k].p + 4, V_ATT, cc->spr_at[k].m);
	for (k = 0; k < rg_cn; k++) { RG_CUT(rg_cl[k][0] * 4, V_WIN, 0); RG_CUT(rg_cl[k][1] * 4, V_WIN, 1); }
	if (g->bs) { RG_CUT(g->x0 + (g->e0 << sh), V_WIN, 1); RG_CUT(g->x0 + (g->e1 << sh), V_WIN, 0); }
	/* piece by piece: the sprites and collisions, then the colours' numbers */
	struct rg_pc *p = rg_p;
	for (a = 0, e = es; ; e++) {
		b = e < en ? e->x : w;
		if (b > w) b = w;
		if (b > a) {
			const u16 c0 = v[V_C0], c2 = v[V_C2], c3 = v[V_C3];
			const u8 am = aga && (c0 & 0x0C00) != 0x0400 ? (u8)(v[V_AM] >> 8) : 0;
			int s0 = nsp, dpf, kind, pw, sres, open = v[V_WIN];
			np = rg_np(c0, v[V_FM], &res, &fw);
			dpf = (c0 & 0x0C00) == 0x0400;
			kind = (c0 & 0x0C00) == 0x0800 && (np == 5 || np == 6 || np == 8) ? 2 + (np == 8) : np == 6 && !(c0 & 0x0C00) && !(c2 & 0x0200);
			sres = aga ? c3 >> 6 & 3 : 0;
			pw = sres == 3 ? 1 : sres == 2 || (!sres && res == 2) ? 2 : 4;
			if (!open) rg_zero(L + a, b - a);
			if (g->sm && (open || g->bs)) {
				if (*cc->spr_atn) cc->spr_attach(v[V_ATT]);
				k = cc->spr_pixels(g->sm, L + a, b - a, 0, 0, g->x0 - 4 + (a << sh), g->res, pw, c2, v[V_C4], dpf, 0, T->spx + nsp, pc + nsp, MAXSP - nsp);
				for (; k; k--, nsp++) T->spx[nsp] = (u16)(T->spx[nsp] + a);
			}
			if (g->clx && open) cc->spr_later(g->sm, b - a, 0, 0, g->x0 - 4 + (a << sh), g->res, pw, (u32)v[V_CX] << 16 | v[V_CX2], (dpf ? CX_DPF : 0) | (g->b0 ? CX_B0 : 0), L + a, 0, 0, 0, 0, 0, 0, 0, 0, 0);
			if (g->out) {
				if (!open) kind = 0;                /* colour 0 */
				else if (dpf) {
					lc_map(L + a, b - a, rg_dual(c2, c3, v[V_AM]));
					high = 1;
				} else if (!aga && kind < 2 && np >= 5 && (c2 >> 3 & 7) >= 5) { for (k = a; k < b; k++) if (L[k] & 0x10) L[k] = 0x10; }
				else if (am) { for (k = a; k < b; k++) L[k] ^= am; high = 1; }
				if (np > 5) high = 1;
				p->l = L[b - 1];
				if (kind < 2) {
					for (k = s0; k < nsp; k++) L[T->spx[k]] = pc[k];
					if (*cc->clut_inv) hp_see(L + a, b - a, g->lp, kind);
				}
				ham |= kind & 2;
				p->b = (s16)b; p->k = (u8)kind; p->s = (u16)nsp; p++;
			}
			a = b;
		}
		if (e >= en) break;
		v[e->i] = e->v;
	}
	if (*cc->spr_atn) cc->spr_attach(cc->spr_at[*cc->spr_atn - 1].m);
	if (!g->out) return 0;
	if (bw.direct == 1) return 0;                 /* the palette is in the CLUT */
	/* the colours */
	{
		const int by = fbdepth == 8 && (!ham || g->hb), n = aga ? 256 : 32;
		const u8 *const inv = *cc->clut_inv;
		const struct lcol *q = lc_c, *const qe = lc_c + g->nlc;
		u32 had[8] = { 0, 0, 0, 0, 0, 0, 0, 0 }, h = 0, c;
		u32 *const o = *cc->rgbl + g->skip;
		int hk = 0;
		if (rg_24 != (fbdepth < 8 || (fbdepth == 8 && !by))) { rg_24 = !rg_24; rg_ok[0] = rg_ok[1] = rg_hk = 0; }
		for (k = 0; k < (n > 32 && (high | nsp) ? 2 : 1); k++) {
			if (rg_ok[k] && rg_pg[k] == g->pg) continue;
			for (i = 32 * k; i < (k ? n : 32); i++) if (g->lp[i] != rg_src[i] || !rg_ok[k]) rg_col((u32)i, g->lp[i]);
			rg_ok[k] = 1; rg_pg[k] = g->pg;
		}
		for (; q < qe; q++) if (!(had[q->n >> 5] >> (q->n & 31) & 1)) { had[q->n >> 5] |= 1u << (q->n & 31); rg_col(q->n, q->rgb); }
		for (a = 0, q = lc_c, e = 0, i = 0; i < (int)(p - rg_p); ) {
			const struct rg_pc *const z = rg_p + i;
			const int kind = z->k;
			b = z->b;
			if (q < qe && (int)q->at < b) b = (int)q->at;
			if (kind > 1 && hk != kind) { rg_hamt(kind); hk = kind; if (!i) h = rg_hv[0]; }
			if (a < b) {
				const u8 *s = L + a, *const se = L + b;
				if (kind > 1) {
					const u32 *const t = rg_hv, *const keep = rg_hm;
					u8 *d = L + a; u32 *l = o + a;
					if (by && inv) { const u32 ph = hp_ph = (hp_ph + 3) & (HP_STEP - 1); for (; s < se; ) { c = *s++; h = (h & keep[c]) | t[c]; *d++ = inv[h]; if (!(((u32)s + ph) & (HP_STEP - 1))) hp_at(h); } }
					else if (by) for (; s < se; ) { c = *s++; h = (h & keep[c]) | t[c]; *d++ = (u8)h; }
					else { c = 0; RG_4("move.b (%1)+,%2; and.l (%4,%2.l*4),%3; or.l (%5,%2.l*4),%3; move.l %3,(%0)+; ", b - a, "+a"(l), "+a"(s), "+d"(c), "+d"(h) : "a"(keep), "a"(t) : "cc", "memory"); }
				} else {
					if (kind) {                         /* half colours: 32 to 63 */
						u32 keep[32];
						for (k = 0; k < 32; k++) { keep[k] = rg_px[32 + k]; rg_px[32 + k] = rg_eh[k]; }
						if (by) rg_b(L + a, b - a, rg_px); else rg_l(o + a, s, b - a, rg_px);
						for (k = 0; k < 32; k++) rg_px[32 + k] = keep[k];
					} else if (by) rg_b(L + a, b - a, rg_px);
					else rg_l(o + a, s, b - a, rg_px);
				}
				a = b;
			}
			if (q < qe && (int)q->at <= a && a < z->b) {
				rg_col(q->n, q->nw);
				if (inv) hp_at(hp_key(q->nw));
				if (hk > 1 && q->n < (hk == 3 ? 64u : 16u)) rg_ham1(q->n, q->nw);
				q++; continue;
			}
			if (a >= z->b) {
				if (kind < 2 && ham) {                      /* HAM goes on from the colour shown last */
					c = rg_src[kind && z->l - 32u < 32 ? z->l - 32 : z->l];
					if (kind && z->l - 32u < 32) c = RG_HALF(c);
					h = by && inv ? hp_key(c) : rg_pix(c);
				} else if (kind > 1) for (k = i ? z[-1].s : 0; k < z->s; k++) {        /* the sprites on HAM, which holds its colour under them */
					const u32 x = T->spx[k];
					c = rg_src[pc[k]];
					{ const struct lcol *u; for (u = q; u-- > lc_c && u->at > x; ) if (u->n == pc[k]) c = u->rgb; }
					c = rg_pix(c);
					if (by) L[x] = (u8)c; else o[x] = c;
				}
				i++;
			}
		}
		/* the palette of the line's end: what is moved behind the pixels counts, the late ones are the next line's */
		for (q = lc_c; q < qe; q++) if (rg_src[q->n] != g->lp[q->n]) rg_col(q->n, g->lp[q->n]);
		return !by;
	}
}

/* ---- CPU writes at their line ----
 * "On those occasions when the Copper's instructions do not suffice, you can interrupt the 680x0 and use its instruction
 * set instead" (HRM 2, The Copper and the 680x0), and a sprite can be moved by SPRxPOS "at any time" (HRM 4, Manual Mode): what
 * the CPU writes while the beam is in the picture shows from that line on. The picture is drawn in one go, mostly when its
 * first line comes, before the frame's own writes. So cw_write notes each write with its line (cw_r), and cw_judge keeps for
 * each register the last frame's writes (cw_s) and how often they came at about the same lines (cw_sure). cw_merge puts those of
 * the registers that came so twice or more among the copper's moves, with the frame's own values as far as they are made,
 * where that makes a difference: a value other than the one the register has there already.
 * All others (a fade, a new bitplane once a frame, a program that does not follow the beam) hold for the whole frame, as
 * every write in the blank does.
 * The line of a write is the beam's (beam_live), with these corrections: a handler that is entered late, after a tick or a
 * drawn frame, writes by the time since then, for COPER from the line of the copper's move on, for VERTB from line 0 (cw_irq);
 * writes that follow at once, a tick or a drawn frame between them or not, are a burst and on the line of its first (cw_start),
 * for a trapped one takes many times an Amiga's: 256 colours would come over 200 lines. A register's second write in a burst
 * begins another, but for BPLCON3 and a colour's low bits: these make one with the first. A colour is noted with all its bits,
 * by its number in the palette, and cw_merge sets bank and LOCT for it, so that no register needs another one's writes beside
 * its own. A write off by a line or so from frame to frame (CW_FAR for a program that sees the beam move only with the ticks)
 * stays where it was. A COPER handler's write on the line of the move that raised the interrupt (CW_AFT) comes behind the copper's moves
 * of that line, so where the copper moves the same register there past the line's start it shows from the next line on.
 * A write that follows a start of the copper by the CPU at once has the start's line (cw_line), before the moves of the list started.
 * A write whose line a long redraw hides is no evidence (cw_bad): a handler that finds VERTB and COPER both, and a program that goes on just after the redraw. A register without its writes is forgotten after CW_MISS / 4 frames,
 * CW_MISS when they were redrawn at length.
 * cw_merge sets the frame's top: what the registers held before the frame's own writes, or what the copper left in them when
 * its last move came after the last frame's writes. cw_back puts the cells and the palette back as they are now. */
#define CW_N 640                                /* writes in the picture noted in a frame, 256 colours twice and more; the rest hold as in the blank */
#define CW_GAP 70                               /* VIA clocks from one write of a burst to the next at most: 89 us, a write and a tick */
#define CW_LCK 50                               /* VIA clocks a line: 783360 / 15625 and 15734 */
#define CW_EV 3072                              /* the copper's moves; with more the CPU's writes hold for the whole frame */
#define CW_NEAR 8
#define CW_FAR 3
#define CW_MISS 16
#define CW_LONG 100                             /* lines: a redraw that hides the program's own time */
#define CW_NONE 0xFFFF
#define CW_AFT 0x80                             /* in tol */
#define CW_C 256                                /* keys: the cell's number, for a colour 256 + its number in the palette */
#define CW_SPR 0xA0                             /* SPR0POS' key */
struct cwe { u16 line, val, key, k; u8 tol, w; u32 old, nw; };  /* k: the frame's writes to the key before; w: how many make this one; old, nw: cw_now before, after */
struct cwl { u32 n; struct cwe e[CW_N]; };
static struct cwr { u32 fr; struct cwl l; u16 cnt[512]; } cw_r[2], *cw_f = &cw_r[0];      /* the writes of the last two frames with any */
static struct cwl cw_u[2], *cw_s = &cw_u[0];    /* the writes kept, by their lines */
static u8 cw_sure[512], cw_miss[512], cw_st[512];
static u32 cw_t[512], cw_tb[512], cw_bad[512];  /* the last write + 1: frame << 11 | line; the one before the frame's first in the picture; the last without a line */
static u32 cw_l0;                               /* the line a level 3 handler belongs to, CW_NOLN: not known; */
static u16 cw_t0;                               /* VIA T2 as it was entered */
static u8 cw_own;                               /* cw_l0 holds: a COPER or VERTB handler */
static u32 cw_tt;                               /* the burst: its place in cw_t's form, */
static u8 cw_bl, cw_bc, cw_bb, cw_tol;          /* its level (1; 2: level 3; 0: none), in the picture, without a line, e.tol, */
static u32 cw_bi;                               /* its first place in cw_f's list */
static u16 cw_ix[512];                          /* a key's last place there */
#define CW_AGE(f, t) (((f) << 11) + 2048 - (t))  /* of a cw_t, cw_tb or cw_bad, at the end of frame f (the count goes round) */
static u16 cw_sl, cw_st2;                       /* the line of the copper's start that the CPU made last, 0: the frame's top; VIA T2 then */
static u32 cw_lf, cw_jf;                        /* the last frame merged, the last judged */
static u32 cw_top[512], cw_rt[512];             /* the frame's top; the last one known */
static u32 cw_ps[256], cw_pe[256];              /* the palette as it came; as the copper leaves it */
static u16 cw_cl[512], cw_cv[256];              /* the copper's last move: line (CW_NONE: none), value */
static u8 cw_arm, cw_rarm;
static struct { u32 n; struct cev e[CW_EV + 5 * CW_N + 1]; } cw_l;     /* a colour: twice with BPLCON3, and that back at its line's end; one for BF_L's n */
static const struct cev *cw_ev;                 /* the frame's moves as they are drawn: the copper's, or cw_l; */
static u32 cw_en;                               /* how many */
static struct cslot *cw_slot;                   /* the copper's list: its signatures are not the merged one's */
static const struct cev *bf_ev;                 /* bf_hold: the copper's moves that it has held, 0: none */
static u32 cw_now(u32 k)                        /* key k's value: a colour, or a cell, with a sprite's arming in bit 16 */
{
	if (k >= CW_C) return cc->aga_pal[k - CW_C];
	return CR(k * 2) | (k - CW_SPR < 32 ? (u32)(*cc->spr_arm >> ((k - CW_SPR) >> 2) & 1) << 16 : 0);
}
static u32 cw_dist(u32 a, u32 b) { return a > b ? a - b : b - a; }
static void cw_irq(int b)
{
	if (b < 4 || b > 6) return;
	cw_bl = 0; cw_own = b != 6; cw_t0 = bmc->t2();
	if (b == 6) return;
	cw_l0 = b == 4 ? *cc->cop_ln : CR(0x01E) & CR(0x01C) & 0x0010 ? CW_NOLN : 0;
	if (cw_l0 == CW_NOLN && b == 4) cw_own = 0;
	*cc->cop_ln = CW_NOLN;
}
/* the first write of a burst: its line, by the beam in the picture's lines or a few before them */
static __attribute__((noinline)) void cw_start(int l3)
{
	struct cwr *c = cw_f;
	u32 f = *cc->ci_frame, ln = CW_BEAM, t;
	int lo = *cc->s_firstp, hi = *cc->s_lastp, bad = (l3 &= cw_own) && cw_l0 == CW_NOLN;
	if (lo < 0 || lo > 0x2C) lo = 0x2C;
	if (hi < 0x2C + 256) hi = 0x2C + 256;
	cw_bc = cw_go = 0;
	if (!bad && (int)ln + 5 >= lo && (int)ln <= hi) {
		cc->beam_live();
		f = *cc->ci_frame; ln = CW_BEAM;
		if (l3) {
			t = cw_l0 + (u16)(cw_t0 - bmc->t2()) / CW_LCK;
			ln = t <= ln + CW_NEAR ? t : 0;         /* the frame before's */
		}
		if (cw_sl && (u16)(cw_st2 - bmc->t2()) < CW_GAP) ln = cw_sl;
		if ((int)ln >= lo && (int)ln <= hi) {
			const int aft = l3 && cw_l0 && ln == cw_l0;
			if (c->fr != f) {
				cw_f = c = &cw_r[c == cw_r];
				while (c->l.n) c->cnt[c->l.e[--c->l.n].key] = 0;
				c->fr = f;
			}
			bad = !l3 && CW_HID();
			cw_bc = !bad; cw_bi = c->l.n;
			cw_tol = cw_bl == 2 || (*cc->vbr_virt0 && !(*(const u16 *)*cc->trap_fr & 0x0700)) ? 1 : CW_FAR;
			if (aft) cw_tol |= CW_AFT;
		}
	}
	cw_tt = (f << 11 | ln) + 1; cw_bb = (u8)bad;
}
/* for a strobe of the copper (cart/vecs.c cop_go), by the same corrections: a VERTB handler that comes late, after a long redraw, starts
 * the frame's list all the same, not one from the middle of the picture on, which would be drawn anew at length in its turn. A line hidden by a
 * redraw is the one expected. Above line 20 there is no picture and no sprite is fetched (HRM 4): the frame's top, so that the list is
 * the same whatever line of the blank a handler comes to. One that comes twice at about the same line, some frames between
 * them at most, is expected there again; it is forgotten after 4 frames without, for a long redraw can keep the program from its line so long.
 * A frame can have CJ_N of them. One off by a line from frame to frame stays where it was; two in a row at another line move it.
 * A COPER handler's on the line of the move that raised it comes behind that move: CJ_LAT copper cycles, a 68000's 44 clocks to its handler */
#define CJ_TOP 20
#define CJ_LAT 12
#define CJ_MID 29                                /* the place else: behind what the CPU wrote on the line before (EV_AT, cw_merge) */
static int cw_line(struct cop_s *s)
{
	struct cop_j *j = cc->cop_j, *b = 0, *o = j;
	u32 ln = CW_BEAM, t = 0, f = *cc->ci_frame, at = CJ_MID;
	int known = 1, i;
	if (!s) { cw_st2 = bmc->t2(); return 0; }
	cw_sl = 0;
	if ((*(const u16 *)*cc->trap_fr & 0x0700) == 0x0300 && (cw_own || cw_l0 == CW_NOLN)) {
		if (cw_l0 == CW_NOLN) known = 0;
		else t = cw_l0 + (u16)(cw_t0 - bmc->t2()) / CW_LCK;
		ln = t <= ln + CW_NEAR ? t : 0;
	} else if (CW_HID()) known = 0;
	if (!known && !(ln = s->line)) return -1;
	if (ln < CJ_TOP) return 0;
	if (known && t && t == ln && ln == cw_l0 && (at = s->at + CJ_LAT) < CJ_MID) at = CJ_MID;
	if (at > 110) at = 110;
	for (i = 0; i < CJ_N; i++, j++) {
		if (j->s.line && f - j->fr > 4) { j->s.line = 0; j->n = 0; }
		if (!j->s.line) { if (o->s.line) o = j; continue; }
		if (o->s.line && j->fr - o->fr > 0x80000000u) o = j;      /* the oldest */
		if (j->fr != f && cw_dist(ln, j->s.line) <= CW_NEAR && (!b || cw_dist(ln, j->s.line) < cw_dist(ln, b->s.line))) b = j;
	}
	if (!b) { b = o; b->n = 0; b->s.line = b->was = (u16)ln; b->s.at = (u16)at; }
	else {
		b->n = 4;
		if (cw_dist(ln, b->s.line) > 1 && cw_dist(ln, b->was) <= 1) { b->s.line = (u16)ln; b->s.at = (u16)at; }
		b->was = (u16)ln;
	}
	b->fr = f; b->s.lc = s->lc;
	cw_bl = 0; cw_sl = b->s.line;
	*s = b->s;
	return 1;
}
static void cw_write(u32 off, u16 v)
{
	u32 k = off >> 1;
	u16 t;
	int l3;
	struct cwr *c;
	struct cwe *e;
	if (off - 0x180 < 0x40) k = CW_C - 0xC0 + k + (*cc->chip_aga ? (u32)(CR(0x106) >> 13) << 5 : 0);
	else if (off - 0x120 >= 0x60 && off - 0x0E0 >= 0x2E && off >= 0x096 && off != 0x1E4 && off != 0x1FC) goto put;     /* cart.S leaves out all below $08E */
	if (*cc->beam_var) goto put;
	l3 = (*(const u16 *)*cc->trap_fr & 0x0700) == 0x0300;
	t = bmc->t2();
	if (cw_bl != l3 + 1 || (u16)(cw_t2 - t) >= CW_GAP || (cw_t[k] == cw_tt && k != 0x106 >> 1 && (k < CW_C || !(CR(0x106) & 0x0200)))) { cw_bl = (u8)(l3 + 1); cw_start(l3); }
	cw_t2 = t;
	c = cw_f;
	if (cw_bc) {
		e = &c->l.e[cw_ix[k]];
		if (cw_ix[k] < cw_bi || cw_ix[k] >= c->l.n || e->key != k) {
			if (c->l.n >= CW_N) goto hold;
			e = &c->l.e[cw_ix[k] = (u16)c->l.n++];
			e->line = (u16)((cw_tt - 1) & 2047); e->key = (u16)k; e->tol = cw_tol; e->w = 0;
			if (!(e->k = c->cnt[k]++)) cw_tb[k] = cw_t[k];
			cw_t[k] = cw_tt;
			e->old = cw_now(k);
		}
		if (e->w < 255) e->w++;
		e->val = v; bmc->custom_write(off, v); e->nw = cw_now(k);
		return;
	}
hold:
	cw_t[k] = cw_tt;
	if (cw_bb) cw_bad[k] = cw_tt;
put:
	bmc->custom_write(off, v);
}
/* the same write of a list, a key's k-th; *j: the place of the last one found */
static const struct cwe *cw_find(const struct cwl *l, const struct cwe *a, u32 *j)
{
	u32 m;
	for (m = l->n; m; m--) {
		if (++*j >= l->n) *j = 0;
		if (l->e[*j].key == a->key && l->e[*j].k == a->k) return &l->e[*j];
	}
	return 0;
}
static void cw_add(struct cwl *l, const struct cwe *a, u32 ln)
{
	u32 n = l->n;
	if (n >= CW_N) return;
	for (; n && l->e[n - 1].line > ln; n--) l->e[n] = l->e[n - 1];
	l->e[n] = *a; l->e[n].line = (u16)ln;
	l->n++;
}
/* The writes kept, by those of the last frame (r; 0: it had none) */
#define CW_LIKE 1                               /* cw_st: written as before; */
#define CW_DIFF 2                               /* otherwise; */
#define CW_SKIP 3                               /* not known, or forgotten */
#define CW_TAKE 4                               /* the frame's writes are the ones kept from now on */
static void cw_judge(const struct cwr *r, u32 f, u32 w)
{
	struct cwl *l = &cw_u[cw_s == cw_u];
	const struct cwe *a, *b;
	u32 i, j, k, n = r ? r->l.n : 0;
	for (i = 0; i < n; i++) { k = r->l.e[i].key; cw_st[k] = 0; cw_top[k] = 0; }
	for (i = 0; i < cw_s->n; i++) { k = cw_s->e[i].key; cw_st[k] = 0; cw_top[k] = cw_s->e[i].k + 1u; }     /* their number (cw_top is free here) */
	for (i = 0, j = ~0u; i < n; i++) {
		a = &r->l.e[i]; k = a->key;
		if (!a->k) cw_st[k] = cw_bad[k] && CW_AGE(r->fr, cw_bad[k]) < 2048 ? CW_SKIP :
			cw_sure[k] && r->cnt[k] <= 2 * cw_top[k] && cw_top[k] <= 2u * r->cnt[k] ? CW_LIKE : CW_DIFF;
		if (cw_st[k] == CW_LIKE && a->k < cw_top[k] && (b = cw_find(cw_s, a, &j)) && cw_dist(a->line, b->line) > CW_NEAR) cw_st[k] = CW_DIFF;
	}
	for (i = 0; i < n; i++) {
		a = &r->l.e[i]; k = a->key;
		if (a->k) continue;
		if (cw_st[k] == CW_LIKE) { if (cw_sure[k] < 4) cw_sure[k]++; cw_st[k] = CW_TAKE; cw_miss[k] = 0; }
		else if (cw_st[k] == CW_DIFF && (!cw_sure[k] || !--cw_sure[k])) { cw_sure[k] = 1; cw_st[k] = CW_TAKE; cw_miss[k] = 0; }
	}
	for (i = 0; i < cw_s->n; i++) {
		a = &cw_s->e[i]; k = a->key;
		if (a->k || cw_st[k] || (cw_bad[k] && CW_AGE(f, cw_bad[k]) < (f - cw_lf + 1) << 11)) continue;
		if ((cw_miss[k] += (u8)w) >= CW_MISS) { cw_sure[k] = 0; cw_st[k] = CW_SKIP; }
	}
	l->n = 0;
	for (i = 0, j = ~0u; i < n; i++) {
		a = &r->l.e[i];
		if (cw_st[a->key] != CW_TAKE) continue;
		b = a->k < cw_top[a->key] ? cw_find(cw_s, a, &j) : 0;
		cw_add(l, a, b && b->line < a->line && a->line - b->line <= (a->tol & ~CW_AFT) ? b->line : a->line);
	}
	for (i = 0; i < cw_s->n; i++) if (cw_st[cw_s->e[i].key] != CW_TAKE && cw_sure[cw_s->e[i].key]) cw_add(l, &cw_s->e[i], cw_s->e[i].line);
	cw_s = l;
}
static void cw_put(u32 *n, u32 ln, u32 reg, u32 v)
{
	struct cev *e = &cw_l.e[(*n)++];
	e->line = (u16)ln; e->reg = (u16)reg; e->val = (u16)v;
}
/* what the copper leaves in the registers, and the line of its last move to each */
static __attribute__((noinline)) void cw_copper(const struct cev *ev, u32 nev, const u16 *r)
{
	const struct cwe *a;
	u32 i, j, k, c2 = r[0x104 >> 1], c3 = r[0x106 >> 1];
	for (i = 0; i < 512; i++) cw_cl[i] = CW_NONE;
	for (k = 0; k < 256; k++) cw_pe[k] = cw_ps[k] = cc->aga_pal[k];
	for (a = cw_s->e, i = cw_s->n; i--; a++) if (!a->k && a->key >= CW_C && cw_st[a->key]) cw_pe[a->key - CW_C] = cw_top[a->key];
	for (; nev--; ev++) {
		k = EV_REG(*ev); j = ev->val;
		if (k - 0x180 < 0x40) {
			k = (k - 0x180) >> 1;
			cc->aga_setcol(cw_pe, k, (u16)j, (u16)c3, (u16)c2);
			k += CW_C + (*cc->chip_aga ? c3 >> 13 << 5 : 0);
		} else {
			if (k == 0x104) c2 = j; else if (k == 0x106) c3 = j; else if (k == 0x1E4) j = *cc->chip_ecs ? j | DIWH_ON : 0;      /* DIWH (vecs.h) */
			else if (k == 0x08E || k == 0x090) cw_cv[0xF2] &= (u16)~DIWH_ON;
			else if (k == 0x098 && *cc->chip_aga) { cw_cv[0x87] = 0; cw_cl[0x87] = ev->line; }
			k >>= 1;
			cw_cv[k] = (u16)j;
		}
		cw_cl[k] = ev->line;
	}
}
/* 1: e comes behind a move of the copper to its register on its line; ev[j]: the copper's first there past the line's start */
static int cw_aft(const struct cwe *e, const struct cev *ev, u32 j, u32 nev)
{
	const u32 reg = e->key < CW_C ? e->key * 2u : 0x180 + (e->key & 31) * 2;
	if (e->tol & CW_AFT) for (; j < nev && ev[j].line == e->line; j++) if (EV_REG(ev[j]) == reg) return 1;
	return 0;
}
/* most frames of most programs have nothing to put among the copper's moves: that is found by the writes kept alone, and
 * cw_copper called only when the copper moves one of their registers (cw_ht) or a list is made */
static const struct evl *cw_merge(const struct cev *ev, u32 nev, u16 *r)
{
	static u32 cw_ht[64];                           /* a byte for each cell: a register kept, a colour of any bank */
	u8 *const ht = (u8 *)cw_ht;
	struct cwr *c = cw_f, *p = &cw_r[c == cw_r];
	const struct cwe *a, *b;
	const u32 f = *cc->ci_frame, w = cw_b1 - cw_b0 > CW_LONG ? 1 : 4;
	u32 i, j, k, m, n, t, v, arm, c2, c3, w3, lo, any = 0, cop, aft = 0, g = 0;
	cw_ev = ev; cw_en = nev;
	cw_b0 = cw_b1 = CW_LINES;
	cw_go = cw_bl && (u16)(cw_t2 - bmc->t2()) < CW_GAP;
	if (c->fr != f) { p = c; c = 0; }               /* no write in the picture yet */
	if (p->fr == cw_jf) p = 0;
	if (f != cw_lf && (p || cw_s->n)) { cw_judge(p, f, w); if (p) cw_jf = p->fr; }
	cw_lf = f;
	if (!cw_s->n || nev > CW_EV || *cc->beam_var) return 0;
	for (i = 0; i < 64; i++) cw_ht[i] = 0;
	for (i = 0; i < 32; i++) cw_st[CW_SPR + i] = 0;                 /* the others are asked by the keys kept */
	for (a = cw_s->e, i = cw_s->n; i--; a++) {
		k = a->key;
		if (!(cw_st[k] = cw_sure[k] > 1 ? CW_LIKE : 0)) continue;
		any = 1; cw_top[k] = cw_now(k);
		ht[k < CW_C ? k : 0xC0 + (k & 31)] = 1;
	}
	if (!any) return 0;
	/* the top: before the frame's own writes, */
	arm = *cc->spr_arm;
	if (c) for (i = c->l.n, a = c->l.e + i; i--; ) {
		k = (--a)->key;
		cw_top[k] = a->old;
		if (k - CW_SPR < 32) { j = (k - CW_SPR) >> 2; arm = (arm & ~(1u << j)) | (a->old >> 16 & 1) << j; }
	}
	/* or what the copper left, */
	for (i = 0; i < nev && !ht[EV_REG(ev[i]) >> 1]; i++) ;
	cop = i < nev;
	if (cop) cw_copper(ev, nev, r);
	/* or the last one known, when the last write before the frame has no line */
	for (a = cw_s->e, i = cw_s->n; i--; a++) {
		k = a->key;
		if (a->k || !cw_st[k]) continue;
		t = c && c->cnt[k] ? cw_tb[k] : cw_t[k];
		if (cop && cw_cl[k] != CW_NONE && CW_AGE(f, t) > 2048u + 2047 - cw_cl[k]) { cw_top[k] = k < CW_C ? cw_cv[k] : cw_pe[k - CW_C]; t = 0; }
		j = k - CW_SPR < 32 ? 1u << ((k - CW_SPR) >> 2) : 0;
		if (t && t == cw_bad[k]) { cw_top[k] = cw_rt[k]; arm = (arm & ~j) | (cw_rarm & j); }
		else { cw_rt[k] = cw_top[k]; cw_rarm = (u8)((cw_rarm & ~j) | (arm & j)); }
	}
	/* the registers where it makes a difference: another value than the top's or, behind the copper's last move to it, than
	 * that one's; a sprite's four go together */
	any = 0;
	for (a = cw_s->e, i = cw_s->n; i--; a++) {
		k = a->key;
		if (cw_st[k] == CW_LIKE) {
			t = cop && cw_cl[k] != CW_NONE;
			if (k - CW_SPR < 32) t |= (u16)(a->nw ^ cw_top[k]) || (a->nw >> 16 ^ arm >> ((k - CW_SPR) >> 2)) & 1;
			else t = (t && a->line < cw_cl[k]) || a->nw != (!t ? cw_top[k] : k < CW_C ? cw_cv[k] : cw_pe[k - CW_C]);
			if (t) cw_st[k] = CW_TAKE;
		}
		any |= cw_st[k] == CW_TAKE;
	}
	if (!any) return 0;
	if (!cop) cw_copper(ev, nev, r);                /* for cw_back */
	for (k = CW_SPR; k < CW_SPR + 32; k += 4) {
		for (i = j = 0; i < 4; i++) j |= cw_st[k + i] == CW_TAKE;
		if (j) for (i = 0; i < 4; i++) if (cw_st[k + i]) cw_st[k + i] = CW_TAKE;
	}
	cw_arm = *cc->spr_arm;
	for (a = cw_s->e, i = cw_s->n; i--; a++) {
		k = a->key;
		if (cw_st[k] != CW_TAKE) continue;
		if (k >= CW_C) { cc->aga_pal[k - CW_C] = cw_top[k]; continue; }
		r[k] = (u16)cw_top[k];
		if (k - CW_SPR < 32) { j = 1u << ((k - CW_SPR) >> 2); *cc->spr_arm = (u8)((*cc->spr_arm & ~j) | (arm & j)); }
	}
	++*cc->pal_gen;
	if ((cw_slot = *cc->cl_s) != 0) { if (cw_slot->ev != (bf_ev ? bf_ev : ev)) cw_slot++; cw_slot->sok = 0; }
	/* among the copper's moves, behind those that count for the whole of the same line; the values this frame's, if made */
	c3 = c2 = r[0x106 >> 1];                        /* BPLCON3 as it is there; as the list has it */
	for (i = j = n = 0, t = ~0u; i < cw_s->n; i = aft ? i : m) {      /* aft: the line once more, for those behind its moves */
		const u32 on = cw_s->e[i].line, ln = on + aft, late = aft;
		for (; j < nev && (ev[j].line < ln || (ev[j].line == ln && !late && EV_AT(ev[j]) <= 28)); j++) {
			if (EV_REG(ev[j]) == 0x106) c2 = c3 = ev[j].val;
			cw_l.e[n++] = ev[j];
		}
		if (!late) for (g = j, m = i; m < cw_s->n && cw_s->e[m].line == on; m++) aft |= cw_st[cw_s->e[m].key] == CW_TAKE && cw_aft(&cw_s->e[m], ev, g, nev);
		else aft = 0;
		for (lo = 0; lo < 3; lo++) for (m = i; m < cw_s->n && cw_s->e[m].line == on; m++) {     /* registers, colours, their low bits */
			a = &cw_s->e[m]; k = a->key;
			if (cw_st[k] != CW_TAKE || (k < CW_C) != !lo || ((aft | late) && (u32)cw_aft(a, ev, g, nev) != late)) continue;
			if (c && c->cnt[k] > a->k && (b = cw_find(&c->l, a, &t)) && b->w >= a->w) a = b;
			if (!lo) {
				if (k == 0x106 >> 1) c2 = c3 = a->val;
				cw_put(&n, ln, k * 2, a->val);
				continue;
			}
			v = lo == 1 ? a->nw >> 4 : a->nw;
			if (lo == 2 && !((a->nw >> 4 ^ a->nw) & 0x0F0F0F)) continue;
			if (*cc->chip_aga) {
				w3 = (c3 & 0x1DFF) | (k - CW_C) >> 5 << 13 | (lo - 1) << 9;
				if (w3 != c2) cw_put(&n, ln, 0x106, c2 = w3);
			}
			cw_put(&n, ln, 0x180 + (k & 31) * 2, (v >> 8 & 0xF00) | (v >> 4 & 0xF0) | (v & 15));
		}
		if (c2 != c3) cw_put(&n, ln, 0x106, c2 = c3);
	}
	while (j < nev) cw_l.e[n++] = ev[j++];
	cw_l.n = cw_en = n; cw_on = 1; cw_ev = cw_l.e;
	return (const struct evl *)(const void *)&cw_l;
}
/* the copper's last move to key k stands: no write of the CPU came after it in this frame */
static int cw_cop(u32 k) { return cw_cl[k] != CW_NONE && CW_AGE(*cc->ci_frame, cw_t[k]) > 2047u - cw_cl[k]; }
static void cw_back(void)
{
	const int ci_off = *cc->ci_off;
	static const u8 kept[] = { 0x8E, 0x90, 0x92, 0x94, 0x02, 0x04, 0x08, 0x0A, 0x0C, 0x18, 0x1A, 0xE4, 0xFC, 0x98, 0x0E, 0x00 };    /* as at vecs_render's end */
	u32 i, k;
	for (k = 0; k < 256; k++) cc->aga_pal[k] = cw_cop(CW_C + k) ? cw_pe[k] : cw_ps[k];
	*cc->spr_arm = cw_arm;
	++*cc->pal_gen;
	if (cw_slot) cw_slot->sok = 0;
	cw_on = 0;
	if (!ci_off) for (i = 0; i < sizeof kept; i++) {
		k = kept[i] >= 0x80 && kept[i] < 0xA0 ? kept[i] : 0x100u + kept[i];
		if (!cw_cop(k >> 1)) continue;
		CW(k) = k == 0x100 ? (u16)((cw_cv[k >> 1] & ~2) | (CR(0x100) & 2)) : cw_cv[k >> 1];
		if (k < 0x92) CW(0x1E4) &= (u16)~DIWH_ON;
	}
	if (!ci_off && cw_cop(0x106 >> 1)) CW(0x106) = CON3_KEPT(CR(0x106), cw_cv[0x106 >> 1]);
}

/* ---- moves behind a WAIT for the blitter ----
 * BFD 0: "The Copper will WAIT until the beam counter comparison is true and the blitter has finished" (HRM 2, Using the Copper with the
 * Blitter). A blit of the list's own is in the moves' places (cart/vecs.c cop_be); one of the CPU's, or one that goes on from a frame before, is not known to the
 * list: such a WAIT stands among the moves (BFD_R), and when its place lies in the blit's time, those that follow are made from
 * the blit's end on, one each two cycles, until one's own place is later.
 * The frame is drawn before most of its blits begin. So the last blit's time in its own frame is expected again in this one, once two
 * came at about the same lines, and one off by a line or so stays where it was, as with the CPU's writes. Certain
 * at once are a blit that waits for its DMA, behind which nothing is made, and one that has gone on for more than a frame. */
/* the held list: in cw_l's upper part, where cw_merge reads it, the CPU's writes put before a move taking 5 * CW_N places at most */
#define BF_L ((struct evl *)(void *)((u8 *)&cw_l.e[5 * CW_N + 1] - __builtin_offsetof(struct evl, e)))
#define BF_AT(l, s) ((s32)(l) * 256 + (s32)(s))  /* a line, a copper's cycle on it (EV_AT) */
#define BF_FAR 0x7FFFFF
#define BF_KEEP 8                               /* frames a blit is expected without another one like it: a redraw can keep the program from its line */
static s32 bf_at(u32 t)                         /* where the beam is at VIA clock t, counted from this frame's top */
{
	const u32 lq = *cc->beam_lq;
	u32 c, a;
	s32 d, v, q;
	do { c = *cc->clk_c; __asm__ volatile("" ::: "memory"); v = *cc->vpos_c; a = *cc->t2_acc; __asm__ volatile("" ::: "memory"); } while (c != *cc->clk_c);
	d = (s32)(t - c);
	if (d > 32000 || d < -32000) return d < 0 ? -BF_FAR : BF_FAR;
	d = (s32)((u32)d << 16) + (s32)a;
	q = d / (s32)lq; d -= q * (s32)lq;
	if (d < 0) { d += (s32)lq; q--; }
	return BF_AT(v + q, (u32)d * *cc->beam_hcc / lq >> 1);
}
static const struct evl *bf_hold(const struct cev *ev, u32 nev)
{
	static s32 k0, k1;                              /* the blit expected: its lines, */
	static u32 ke, kf;                              /* the end and the frame of the last one seen, */
	static u8 sure;                                 /* two came so */
	const struct blt *const b = cc->blt;
	struct cslot *const s = *cc->cl_s;
	struct evl *const l = BF_L;
	const int on = b->on, own = on != 2 && b->ipl == 8;     /* own: the copper's */
	const s32 fl = BF_AT(*cc->rnd_nl, 0), nr = BF_AT(CW_NEAR, 0), fr = BF_AT(CW_FAR, 0);
	const u32 f = *cc->ci_frame;
	u32 i;
	s32 b0, b1, up = BF_FAR, at, to = 0;
	if (bf_ev && s) s[0].sok = s[1].sok = 0;        /* signatures of a held list */
	bf_ev = 0;
	if (nev > CW_EV || (s && !s[s->ev != ev].bw)) return 0;
	b0 = bf_at(on == 2 ? b->end : b->end - b->n); b1 = on == 2 ? BF_FAR : bf_at(b->end);
	if (on != 2 && !(on && b0 < -fl)) {
		if (b0 >= 0 && own) return 0;
		if (b0 < 0) { b0 += fl; b1 += fl; }     /* begun in the frame before */
		if (f - kf > BF_KEEP) sure = 0;
		if (b->end != ke && b0 >= 0 && b1 < 2 * fl) {
			sure = f - kf <= BF_KEEP && cw_dist((u32)b0, (u32)k0) <= (u32)nr && cw_dist((u32)b1, (u32)k1) <= (u32)nr;
			if (!sure || cw_dist((u32)b0, (u32)k0) > (u32)fr) k0 = b0;
			if (!sure || cw_dist((u32)b1, (u32)k1) > (u32)fr) k1 = b1;
			ke = b->end; kf = f;
		}
		if (!sure || (own && !on)) return 0;
		b0 = own ? BF_FAR : k0; b1 = k1; up = fl;       /* up: its end in this frame, when it goes on from the one before */
	}
	for (i = 0; i < nev; i++) {
		at = BF_AT(ev[i].line, EV_AT(ev[i]));
		l->e[i] = ev[i];
		if (EV_REG(ev[i]) == BFD_R && ev[i].val == BFD_V) {
			if (at >= b0 && at < b1) { to = b1 + 2; bf_ev = ev; }
			else if (at + up < b1) { to = b1 - up + 2; bf_ev = ev; }
		}
		if (at < to) {
			if ((to & 255) >= *cc->beam_hcc >> 1) to = (to | 255) + 1;
			at = to; to += 2;
			l->e[i].line = (u16)(at >> 8); l->e[i].reg = (u16)(EV_REG(ev[i]) | (u32)(at & 127) << 9);
		}
		if (at >= fl) break;
	}
	l->n = i;
	if (!bf_ev) return 0;
	if (s) s[0].sok = s[1].sok = 0;
	return l;
}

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
	const struct cev *e = cw_ev + en;
	struct sp_lines *g = cc->sp_r;
	int n = 0, a = y < 32 ? 0x15 : y & ~31, b = (y | 31) + 1;     /* $15: behind the vertical blank */
	if (!(sm | sp_had[y & 511] | g->dat) || *cc->beam_var) return 0;
	sp_l.e = 0; sp_l.r = r; sp_l.y = y; sp_l.dm = dm;
	if ((sm || sp_had[y & 511]) && SP_BORD(c0, r[0x106 >> 1])) n = 1;
	if (vw && g->dat && !((c0 & 0x40) && *cc->chip_ecs && !*cc->chip_aga))
		for (; e > cw_ev && e[-1].line == (u16)y; e--) {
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
	const struct cev *const ev = cw_ev, *const e = sp_l.e, *f, *q;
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
 * A handler can read amid a render (cart/vecs.c "A render beside the program"): the lines not drawn yet have the hits of the frame drawn
 * before (cx_old), for which, for CX_KEEP frames after such a read, all kept lines are worked out as the next render begins. The first such read
 * goes to the line the render has come to, and a later one on from there.
 * A program's first read has no read before it: it gives the whole frame as it was drawn, and the next frame goes through
 * the renderer even if nothing changed, for its lines' words. */
#define CX_KEEP 50
#define cw ((volatile u16 *)0x00DFE000)                    /* the custom page's writable alias (cart/chip.c) */
static u16 cx_hit[MAXROWS];                                /* per line: the bits found */
static u16 cx_old[MAXROWS];                                /* and those of the frame drawn before, for a read amid a render: */
static int cx_lim = MAXROWS;                               /* the lines from here on are not drawn yet */
static u32 cx_half;                                        /* the last such read's frame */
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
	for (y = a; y < b; y++) cx_acc |= y < cx_lim ? cx_hit[y] : cx_old[y];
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
static void cx_lines(int old);
static u16 *cx_new(void)
{
	const u32 f = *cc->ci_frame;
	u16 *h = 0;
	int i;
	rg_ok[0] = rg_ok[1] = rg_hk = 0;
	if (*cc->clx_rd) {
		if (f != cx_f && f - cx_rd < CX_KEEP) cx_to(f, 0);
		if (f - cx_half < CX_KEEP) { cx_lines(1); for (i = 0; i < MAXROWS; i++) cx_old[i] = cx_hit[i]; }
		h = cx_clear();
	}
	cx_at = 0;
	*cc->spr_clxp = cc->spr_clx;
	return h;
}
static void cx_lines(int old)                             /* old: all of them */
{
	u8 *q = *cc->spr_cq, *const e = q + *bmc->spr_cqn;
	const int all = old || e - q > *cc->spr_cqm - CX_MAX;     /* no room for the next line: none stays */
	u16 *const at = *cc->spr_clxp;
	int b0 = 0;
	cx_at = 0;
	if (q == e) { if (!old) { cx_clear(); cx_acc = 0; } return; }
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
static void cx_pin(void) { cx_lines(0); }
static void cx_read(void)
{
	const u32 f = *cc->ci_frame;
	int n;
	if (!*cc->clx_rd) {
		*cc->clx_rd = 1; *cc->last_sig = 0;
		cx_clear(); cx_acc = *cc->spr_clx; cx_f = f - 2;
	}
	if (*cc->spr_cqp) cx_pin();
	n = (int)(*(volatile u32 *)&CW(0x004) >> 8 & 0x7FF);
	if (*cc->rnd_on) {                                 /* a frame half drawn */
		cx_lim = *cc->rnd_y;
		if (f - cx_half < CX_KEEP) cx_to(f, n);
		else if (f != cx_f || n > cx_lim) cx_to(cx_f, cx_lim);
		else cx_to(f, n);
		cx_lim = MAXROWS; cx_half = f;
	} else cx_to(f, n);
	cx_rd = f;
	CW(0x00E) = cx_acc | 0x8000;                       /* bit 15: "not used" */
	cx_acc = 0;
}
/* ---- the floppy disk's tracks ----
 * An extended disk image (docs/floppy.md "Extended images"; the layout as WinUAE's disk.cpp reads and writes it, b6d970ca):
 *  "UAE-1ADF", word 0, word number of tracks, then for each track word 0, word kind (0 AmigaDOS, 1 raw MFM), long the
 *    room it has in the file, long its bits; then the tracks one behind the other, each in its room;
 *  "UAE--ADF" (read only): for each of 160 tracks word sync (0 AmigaDOS), word length; then the tracks, a raw one without
 *    its first word, which is the sync.
 * The file lies in the drive's buffer as it is (floppy/fd.h FD_BUF_OF), so it goes back into its blocks like an 880 KB image.
 * The track under the head stands behind it as MFM, from the index on, with its own length in bits; its first 64 bits
 * follow its end once more, so that a read at any bit goes straight on. What cart/floppy/drive.c does by the word for
 * standard tracks is done here by the bit: DSKSYNC is met at any of them, and with WORDSYNC the words begin anew behind it, also
 * amid a transfer. One revolution takes 200 ms, whatever the track's length.
 * A track written stays AmigaDOS when it is 11 good sectors with empty labels, else it is kept raw; one that its room does not
 * hold is refused as in an 880 KB image. */
#define RT_NOM  (6334 * 16)                     /* bits in a revolution at the clock's 2 us (WinUAE FLOPPY_WRITE_LEN_PAL): a track formatted here */
#define RT_GAP  (6334 - FD_TRACK_WORDS)         /* words before those of an 880 KB image's track (mfm.c) */
#define RT_DOS  (FD_TRACK_SIZE * 8)             /* the bits field of an AmigaDOS track */
#define RT_MAX  20000                           /* bytes; more is a high density disk's */
#define NoSecHdr 21                             /* devices/trackdisk.h */
#define RT_WPROT 28                             /* TDERR_WriteProt */
#define DH      (cc->fd_hw)
#define RT_INTREQ (*bmc->intreq)

struct rt { int kind; u32 off, room, bits; u16 sync; u8 *hdr; };        /* kind -1: no such track or one of another kind */

static u32 rt_be(const u8 *p) { return *(const u32 *)(const void *)p; }
static int rt_old(const u8 *b) { return b[4] == '-'; }                  /* UAE--ADF */
static u16 *rt_work(const struct fdrive *f) { return (u16 *)(void *)(f->adf + FD_BUF_OF(f->ext) - 4 - FD_EXT_WORK); }

/* bits of the MFM w from bit p on */
static inline u32 rt_32(const u16 *w, u32 p) { u32 v; __asm__("bfextu %1@{%2:#0},%0" : "=d"(v) : "a"(w), "d"(p) : "memory"); return v; }
static inline u32 rt_16(const u16 *w, u32 p) { u32 v; __asm__("bfextu %1@{%2:#16},%0" : "=d"(v) : "a"(w), "d"(p) : "memory"); return v; }
static inline void rt_ins(u16 *w, u32 p, u32 n, u32 v) { __asm__ volatile("bfins %3,%0@{%1:%2}" : : "a"(w), "d"(p), "d"(n), "d"(v) : "memory"); }
static void rt_tail(u16 *w, u32 bits) { rt_ins(w, bits, 32, rt_32(w, 0)); rt_ins(w, bits + 32, 32, rt_32(w, 32)); }

static void rt_find(const u8 *b, int t, struct rt *r)
{
	int i, n = rt_old(b) ? 160 : *(const u16 *)(const void *)(b + 10);
	r->kind = -1;
	if (t >= n) return;
	if (rt_old(b)) {
		const u16 *h = (const u16 *)(const void *)(b + 8);
		for (r->off = 8 + 160 * 4, i = 0; i < t; i++) r->off += h[2 * i + 1];
		r->hdr = 0; r->sync = h[2 * t]; r->room = h[2 * t + 1];
		r->kind = r->sync != 0; r->bits = r->room * 8 + 16;
	} else {
		u8 *h = (u8 *)(u32)b + 12;
		for (r->off = 12 + 12 * (u32)n, i = 0; i < t; i++) r->off += rt_be(h + 12 * i + 4);
		h += 12 * t;
		r->hdr = h; r->room = rt_be(h + 4); r->bits = rt_be(h + 8);
		if (h[3] < 2) r->kind = h[3];
		if (r->bits > r->room * 8) r->bits = r->room * 8;
	}
	if (!r->kind && r->room < FD_TRACK_SIZE) r->kind = -1;
}
/* b, len bytes: 0 no extended image, else fdrive.ext << 8, + 1 when it is read only */
static u32 rt_check(const u8 *b, u32 len)
{
	u32 n, i, l, at;
	if (len < 8 + 160 * 4 || len > FD_EXT_MAX || rt_be(b) != 0x5541452D || rt_be(b + 4) << 8 != 0x41444600) return 0;     /* "UAE-", "?ADF" */
	if (b[4] != '1' && b[4] != '-') return 0;
	n = rt_old(b) ? 160 : *(const u16 *)(const void *)(b + 10);
	at = rt_old(b) ? 8 + 4 * n : 12 + 12 * n;
	for (i = 0; i < n && at <= len; i++) {
		l = rt_old(b) ? *(const u16 *)(const void *)(b + 10 + 4 * i) : rt_be(b + 16 + 12 * i);
		if (l > RT_MAX - 2 || (l & 1)) return 0;
		at += l;
	}
	return at > len ? 0 : FD_EXT_OF(len) << 8 | (u32)rt_old(b);
}

/* the first DSKSYNC that ends 1 to n bits behind bit p: how far behind it, 0 none. Whatever its place, one whole byte of
 * the track holds eight of its bits: a table says for each byte's value which eight those can be */
static u32 rt_sync(const u16 *w, u32 bits, u32 p, u32 n, u16 sync)
{
	static u8 tab[256];
	static u32 of = 0x10000;
	const u8 *b = (const u8 *)w;
	u32 s, e, i, k, done = 0;
	if (of != sync) {
		for (i = 0; i < 256; i++) tab[i] = 0;
		for (i = 0; i < 8; i++) tab[(u8)(sync >> i)] |= (u8)(1u << i);
		of = sync;
	}
	s = p >= 15 ? p - 15 : p + bits - 15;           /* where the first one begins */
	while (done < n) {
		const u8 *q, *z;
		e = s + (n - done);
		if (e > bits) e = bits;                 /* those that begin in [s, e) */
		for (q = b + (s >> 3) + 1, z = b + ((e + 7) >> 3) + 1; q < z; q++) {
			u8 m = tab[*q];
			if (!m) continue;
			for (i = 0; m; i++, m >>= 1) {
				if (!(m & 1)) continue;
				k = (u32)(q - b - 1) * 8 + i;
				if (k >= s && k < e && rt_16(w, k) == sync) return done + k - s + 1;
			}
		}
		done += e - s;
		s = 0;
	}
	return 0;
}

/* the sectors of track t: pos[s] the bit behind the sync of sector s, or ~0; their number. strict: 0 unless it is 11
 * with nothing else between them and empty labels */
static int rt_secs(const u16 *w, u32 bits, int t, u32 *pos, int strict)
{
	u32 p = 0, k, i, x, info, sum, gone = 0;
	int n = 0;
#define RT_L(o) ({ u32 _p = p + (o) * 32; if (_p >= bits) _p -= bits; rt_32(w, _p); })
	for (i = 0; i < FD_SECS; i++) pos[i] = ~0u;
	while (gone < bits && (k = rt_sync(w, bits, p, bits - gone, 0x4489))) {
		gone += k;
		if ((p += k) >= bits) p -= bits;
		while (rt_16(w, p) == 0x4489 && gone < bits) { gone += 16; if ((p += 16) >= bits) p -= bits; }
		info = (RT_L(0) & 0x55555555) << 1 | (RT_L(1) & 0x55555555);
		i = info >> 8 & 0xFF;
		k = info >> 24 == 0xFF && (info >> 16 & 0xFF) == (u32)t && i < FD_SECS;
		if (k) {
			for (sum = 0, x = 0; x < 10; x++) sum ^= RT_L(x);
			k = (sum & 0x55555555) == ((RT_L(10) & 0x55555555) << 1 | (RT_L(11) & 0x55555555));
			for (x = 2; strict && x < 10; x++) if (RT_L(x) & 0x55555555) k = 0;
		}
		if (k) {
			for (sum = 0, x = 14; x < 270; x++) sum ^= RT_L(x);
			k = (sum & 0x55555555) == ((RT_L(12) & 0x55555555) << 1 | (RT_L(13) & 0x55555555));
		}
		if (!k) { if (strict) return 0; continue; }
		if (pos[i] == ~0u) n++;
		pos[i] = p;
		if (n == FD_SECS) return n;
		gone += 270 * 32;
		if ((p += 270 * 32) >= bits) p -= bits;
	}
	return strict ? 0 : n;
}
static void rt_sec(const u16 *w, u32 bits, u32 p, u8 *to)        /* the 512 bytes of a sector found by rt_secs */
{
	u32 i, v;
	for (i = 14; i < 142; i++, to += 4) {
		v = (RT_L(i) & 0x55555555) << 1 | (RT_L(i + 128) & 0x55555555);
		to[0] = (u8)(v >> 24); to[1] = (u8)(v >> 16); to[2] = (u8)(v >> 8); to[3] = (u8)v;
	}
}

static void rt_mark(struct fdrive *f) { if (!f->modified) { f->modified = 1; cc->fd_handoff_write((int)(f - cc->fd)); } }
static void rt_head(const struct rt *r, int kind, u32 bits)              /* as WinUAE's diskfile_update */
{
	*(u32 *)(void *)r->hdr = (u32)kind;
	*(u32 *)(void *)(r->hdr + 8) = bits;
}
static void rt_zero(u8 *p, u32 n) { while (n--) *p++ = 0; }
static void rt_copy(u8 *d, const u8 *s, u32 n)
{
	for (; n >= 4; n -= 4, d += 4, s += 4) *(u32 *)(void *)d = rt_be(s);
	while (n--) *d++ = *s++;
}
/* the track held, written by the program, into the image; 0 or an io_Error */
static int rt_commit(struct fdrive *f)
{
	u16 *w = rt_work(f);
	u32 pos[FD_SECS], i, n, bits = f->bits;
	int t = f->mfm_track;
	struct rt r;
	u8 *d;
	f->mfm_dirty = 0;
	DH->dirty_m &= (u8)~(1u << (f - cc->fd));
	if (t < 0 || !f->inserted || f->wprot) return 0;
	rt_find(f->adf, t, &r);
	d = f->adf + r.off;
	if (r.kind >= 0 && r.hdr) {
		if (r.room >= FD_TRACK_SIZE && rt_secs(w, bits, t, pos, 1)) {
			rt_mark(f);
			for (i = 0; i < FD_SECS; i++) rt_sec(w, bits, pos[i], d + 512 * i);
			rt_zero(d + FD_TRACK_SIZE, r.room - FD_TRACK_SIZE);
			rt_head(&r, 0, RT_DOS);
			return 0;
		}
		if ((n = (bits + 7) / 8) <= r.room) {
			rt_mark(f);
			rt_copy(d, (const u8 *)w, n);
			if (bits & 7) d[n - 1] &= (u8)(0xFF00 >> (bits & 7));
			rt_zero(d + n, r.room - n);
			rt_head(&r, 1, bits);
			return 0;
		}
	}
	puts_("[fd] track "); dec_((u32)t); puts_(" refused: the image has no room for it\n");
	f->mfm_track = -1;
	return TDERR_NotSpecified;
}

/* the MFM of the track under the head; from one length to another the disk keeps its angle */
static u16 *rt_load(struct fdrive *f)
{
	u16 *w = rt_work(f);
	const u16 *s;
	u32 i, n, was = f->bits;
	int t = f->cyl * 2 + f->side;
	struct rt r;
	if (f->mfm_track == t) return w;
	if (f->mfm_dirty) rt_commit(f);
	rt_find(f->adf, t, &r);
	s = (const u16 *)(const void *)(f->adf + r.off);
	if (r.kind == 1 && r.bits >= 64) {
		f->bits = r.bits;
		n = (r.bits + 15) >> 4; i = 0;
		if (!r.hdr) w[i++] = r.sync;
		for (; i < n; i++) w[i] = *s++;
	} else {
		f->bits = RT_NOM;
		for (i = 0; i < (r.kind ? 6334 : RT_GAP); i++) w[i] = 0xAAAA;
		if (!r.kind) {
			cc->mfm_encode_track(w + RT_GAP, (const u8 *)s, t);
			if (w[6333] & 1) w[0] = 0x2AAA;
		}
	}
	rt_tail(w, f->bits);
	f->words = r.kind != 1;
	f->mfm_track = (s16)t;
	if (was && was != f->bits) DH->rot_fx = (DH->rot_fx >> 14) * (f->bits >> 2) / (was >> 2) << 14;
	if (DH->rot_fx >= f->bits << 12) DH->rot_fx = 0;
	return w;
}

/* the place under the head; in a track made from sectors at a whole word, as in an 880 KB image: a read without WORDSYNC finds the
 * sync in its words */
static u32 rt_pos(const struct fdrive *f) { return DH->rot_fx >> 12 & (f->words ? ~15u : ~0u); }
static u32 rt_adv(struct fdrive *f, u32 p, u32 n) { if ((p += n) >= f->bits) { p -= f->bits; DH->idx = 0x10; } return p; }
/* a write of n words from bit p on begins: at a word; one of a whole revolution makes the track as long as the drive's clock does */
static u32 rt_begin(struct fdrive *f, u16 *w, u32 p, u32 n)
{
	u32 i;
	if (n * 16 >= RT_NOM && f->bits != RT_NOM) {
		for (i = f->bits >> 4; i < RT_NOM / 16; i++) w[i] = 0xAAAA;
		f->bits = RT_NOM;
		if (p >= RT_NOM) p = 0;
	}
	return p & ~15u;
}
static u32 rt_put(struct fdrive *f, u16 *w, u32 p, u32 v)               /* a word at bit p; the place behind it */
{
	rt_ins(w, p, 16, v);
	if (p + 16 > f->bits) rt_ins(w, 0, p + 16 - f->bits, v);
	return rt_adv(f, p, 16);
}

/* a tick's part of a transfer (cart/floppy/drive.c dma_run) */
static void rt_dma(struct fdrive *f)
{
	u16 *w = rt_load(f), sync = CR(0x07E);
	u32 p = rt_pos(f), ptr = DH->ptr, left = DH->left, mask = *bmc->chip_mask, ws = *cc->adkcon & 0x0400, k, m, v;
	int n = 2048;
	if (DH->waitsync) {
		if (p >= 16 && rt_16(w, p - 16) == sync && rt_16(w, p) == sync) p -= 16;   /* between two of them: dma_run */
		if (!(k = rt_sync(w, f->bits, p, f->bits, sync))) { DH->lost = 1; return; }
		p = rt_adv(f, p, k);
		DH->waitsync = 0;
		RT_INTREQ |= 0x1000;
	}
	if (DH->write) {
		if (!f->mfm_dirty) p = rt_begin(f, w, p, left);          /* its first words */
		for (; n && left; n--, left--, ptr = (ptr + 2) & mask) {
			if (f->wprot) p = rt_adv(f, p, 16);
			else p = rt_put(f, w, p, *(volatile u16 *)ptr);
		}
		if (!f->wprot) { rt_tail(w, f->bits); f->mfm_dirty = 1; DH->dirty_m |= (u8)(1u << (f - cc->fd)); }
	} else while (n > 0 && left) {
		m = left < (u32)n ? left : (u32)n;
		if ((k = rt_sync(w, f->bits, p, m * 16, sync))) {
			RT_INTREQ |= 0x1000;
			m = ws ? k >> 4 : (k + 15) >> 4;
		}
		n -= (int)m; left -= m;
		while (m) {
			v = (f->bits - p) >> 5;                                  /* longs up to the track's end */
			if (v > m >> 1) v = m >> 1;
			if (ptr + 4 * v > mask) v = 0;
			for (m -= 2 * v; v; v--, p += 32, ptr += 4) *(volatile u32 *)ptr = rt_32(w, p);
			if (p == f->bits) p = rt_adv(f, p, 0);
			if (!m) break;
			*(volatile u16 *)ptr = (u16)rt_16(w, p);
			ptr = (ptr + 2) & mask;
			p = rt_adv(f, p, 16);
			m--;
		}
		if (ws && (k & 15)) { p = rt_adv(f, p, k & 15); n--; }           /* the words begin anew behind the sync */
	}
	DH->rot_fx = p << 12;
	DH->polled = 4;
	DH->left = left;
	*(volatile u32 *)&CW(0x020) = DH->ptr = ptr;
	if (left) return;
	if (f->mfm_dirty) rt_commit(f);
	DH->on = 0;
	RT_INTREQ |= 0x0002;
	__asm__ volatile("cpusha %%bc" ::: "memory");
}

/* the disk turns on by d clocks of the VIA (cart/floppy/drive.c spin) */
static void rt_spin(struct fdrive *f, u32 d, int nest)
{
	u16 *w = 0;
	u32 p, n, k;
	if (!DH->settle && !*cc->dev_lock) w = rt_load(f);
	d *= ((f->bits ? f->bits : RT_NOM) * 6853) >> 18;               /* bits / 16 words, 16.16, in 156672 clocks: 200 ms */
	if (nest || DH->hold) {
		DH->rest += d;
		if (!nest) DH->hold = 0;
		return;
	}
	p = DH->rot_fx >> 12;
	DH->rot_fx += d + DH->rest;
	DH->rest = 0;
	n = (DH->rot_fx >> 12) - p;
	if (DH->settle) DH->settle--;
	else if (w && (DH->lost || !(RT_INTREQ & 0x1000)) && !(DH->on && DH->write) &&
	         (k = rt_sync(w, f->bits, p, n < f->bits ? n : f->bits, CR(0x07E)))) {
		n = (p + k) << 12;
		DH->rest = DH->rot_fx - n;
		DH->rot_fx = n;
		DH->hold = 1;
		RT_INTREQ |= 0x1000;
		if (DH->lost) DH->lost = DH->waitsync = 0;
	}
	n = (f->bits ? f->bits : RT_NOM) << 12;
	if (DH->rot_fx >= n) { DH->rot_fx %= n; DH->idx = 0x10; }
}

/* the next byte for DSKBYTR, with WORDEQUAL (cart/floppy/drive.c fd_bytr) */
static u16 rt_byte(struct fdrive *f)
{
	const u16 *w = rt_load(f);
	u32 p = DH->rot_fx >> 12 & (f->words ? ~7u : ~0u), k;
	u16 v = (u16)(rt_16(w, p) >> 8);
	if (DH->on) return v;
	if ((k = rt_sync(w, f->bits, p, 8, CR(0x07E)))) { v |= 0x1000; RT_INTREQ |= 0x1000; }
	DH->rot_fx = rt_adv(f, p, k && (*cc->adkcon & 0x0400) ? k : 8) << 12;
	DH->rest = 0;
	DH->polled = 4;
	return v;
}

/* TD_RAWREAD, TD_RAWWRITE: the head is on the track (cart/floppy/drive.c fd_raw), interrupts off; 0 or an io_Error */
static int rt_raw(struct fdrive *f, u16 *b, u32 words, int flags, int write)
{
	u16 *w = rt_load(f);
	u32 p = rt_pos(f);
	int e = 0;
	if (flags & 0x10) p = 0;
	else if ((flags & 0x20) && !write) p = rt_adv(f, p, rt_sync(w, f->bits, p, f->bits, 0x4489));
	if (write) {
		if (f->wprot) return RT_WPROT;
		for (p = rt_begin(f, w, p, words); words; words--) p = rt_put(f, w, p, *b++);
		rt_tail(w, f->bits);
		e = rt_commit(f);
	} else for (; words; words--) { *b++ = (u16)rt_16(w, p); p = rt_adv(f, p, 16); }
	DH->rot_fx = p << 12;
	return e;
}

/* The part of a request that lies on one track, with interrupts off and on a stack of its own (rt_rw): n bytes from off on */
static struct { struct fdrive *f; u8 *data; u32 off, n; int write; } rq;
static u32 rt_stack[384], rt_sp;
int rt_part(void)
{
	struct fdrive *const f = rq.f;
	u32 pos[FD_SECS], n = rq.n, i;
	int t = (int)(rq.off / FD_TRACK_SIZE), have = 0;
	u8 *data = rq.data, *d, *to;
	struct rt r;
	u16 *w = 0;
	if (f->mfm_dirty) rt_commit(f);
	rt_find(f->adf, t, &r);
	d = f->adf + r.off;
	to = d + rq.off % FD_TRACK_SIZE;
	if (r.kind) {
		f->cyl = (u8)(t >> 1); f->side = (u8)(t & 1);
		w = rt_load(f);
		have = rt_secs(w, f->bits, t, pos, 0);
	}
	if (!rq.write) {
		if (!r.kind) { rt_copy(data, to, n); return 0; }
		for (i = rq.off % FD_TRACK_SIZE / 512; n; n -= 512, i++, data += 512) {
			if (pos[i] == ~0u) return NoSecHdr;
			rt_sec(w, f->bits, pos[i], data);
		}
		return 0;
	}
	if (r.kind && n < FD_TRACK_SIZE && have < FD_SECS) return NoSecHdr;
	if (r.kind < 0 || r.room < FD_TRACK_SIZE) return TDERR_NotSpecified;
	rt_mark(f);
	if (r.kind) {
		if (n < FD_TRACK_SIZE) for (i = 0; i < FD_SECS; i++) rt_sec(w, f->bits, pos[i], d + 512 * i);
		rt_zero(d + FD_TRACK_SIZE, r.room - FD_TRACK_SIZE);
		rt_head(&r, 0, RT_DOS);
	}
	rt_copy(to, data, n);
	if (f->mfm_track == t) f->mfm_track = -1;
	return 0;
}
/* sectors off to off + len of the disk (cart/floppy/trackdisk.c rw), task context; 0 or an io_Error. A track that is not
 * AmigaDOS in the file is searched for them, and becomes AmigaDOS when all 11 are there or written. The ROM's filesystem calls
 * from a coroutine whose whole stack is 512 bytes: the work has its own */
static int rt_rw(struct fdrive *f, u32 off, u8 *data, u32 len, int write)
{
	register int e __asm__("d0") = 0;
	u32 n;
	int err = 0;
	if (write && rt_old(f->adf)) return RT_WPROT;
	for (; len && !err; len -= n, data += n, off += n) {
		n = FD_TRACK_SIZE - off % FD_TRACK_SIZE;
		if (n > len) n = len;
		cc->dev_enter();
		rq.f = f; rq.data = data; rq.off = off; rq.n = n; rq.write = write;
		__asm__ volatile("move.l %%sp, %1\n	lea %2, %%sp\n	jsr rt_part\n	move.l %1, %%sp"
		                 : "=r"(e), "=m"(rt_sp) : "m"(rt_stack[384]) : "d1", "a0", "a1", "cc", "memory");
		err = e;
		cc->dev_leave();
	}
	return err;
}
#undef RT_L
#undef cw

/* ---- the board's picture or the chips' (p96/front.h, docs/p96.md "Two pictures on one screen") ----
 * An Amiga's chips always give their picture out; where a graphics board has the same monitor, a switch chooses, and
 * rtg.library sets it by the screen it brings to the front. A program that writes COP1LC itself tells the library nothing.
 * graphics' own list is the one that GfxBase copinit names (graphics/gfxbase.h, +38), whatever view is shown: the views' lists
 * lie behind COP2LC. So another list in COP1LC while the board's picture is shown is a program's own display, and the chips'
 * picture is shown once the list has stood for two renders with the copper's DMA on and shows something: a list without a colour
 * and without bitplanes is one that a program gives the copper to keep the display off the chip memory.
 * The board's picture comes back with graphics' list, or when rtg.library brings another screen to the front; then COP1LC has
 * to name another list first. */
#define RF_LEN 1024                             /* instructions of the list looked at */
static u32 rf_cop;                              /* the list behind a screen brought to the front, 0: none */
static u8 rf_n;
static u32 rf_sw;                               /* the switches seen */
static __attribute__((noinline, optimize("Os"))) int rf_shows(u32 p)
{
	const u32 m = *bmc->chip_mask & ~3u;
	u32 n, x, reg;
	for (n = 0; n < RF_LEN; n++, p += 4) {
		x = *(volatile u32 *)(p & m);
		if (x >= 0xFFFF0000u) break;                    /* the end */
		if (x & 0x10000) continue;                      /* WAIT, SKIP */
		reg = x >> 16 & 0x1FE;
		if (reg >= 0x180 && reg < 0x1C0) return 1;
		if (reg == 0x100 && x & 0x7010) return 1;
		if (reg == 0x088 || reg == 0x08A) return 1;     /* goes on elsewhere */
	}
	return 0;
}
static __attribute__((noinline, optimize("Os"))) void rf_rule(struct rfront *q, u32 dm)
{
	const u32 l = *cc->cop_st;
	int own;
	if (!q->gfx || !(q->over || RTGINFO[6])) return;
	own = l && l != *(volatile u32 *)(q->gfx + 38);
	if (q->over) {
		if (own && !q->other) return;
		if (q->front(1)) { rf_cop = own ? l : 0; rf_n = 0; }
		return;
	}
	if (!own) rf_cop = 0;
	if (!own || l == rf_cop || (dm & 0x0280) != 0x0280 || !rf_shows(l)) { rf_n = 0; return; }
	if (rf_n) q->front(0); else rf_n = 1;
}
static __attribute__((optimize("Os"))) int rf_look(u32 dm)
{
	struct rfront *const q = (struct rfront *)RTGINFO[RF_SLOT];
	int d;
	if (!q || q->magic != RF_MAGIC) return 0;
	rf_rule(q, dm);
	d = q->n != rf_sw;
	rf_sw = q->n;
	return d;
}

static const struct ch_ops ops = {
	/* colours on 8-bit video */
	.hp_inv = hp_inv, .hp_clut = hp_clut, .hp_ham = hp_ham, .hp_see = hp_see, .mx_dec = mx_dec,

	/* the border */
	.row = bd_row, .bd_runs = bd_runs, .bd_rows = bd_rows, .bd_fill = bd_fill,

	/* the display window */
	.dw_line = dw_line, .dw_scan = dw_scan, .dw_run = dw_t,

	/* the board's picture or the chips' */
	.rf_look = rf_look,

	/* colours within a line */
	.lcol = lc_c, .lc_set = lc_set, .lc_draw = lc_draw, .lc_top = lc_top,

	/* registers within a line */
	.rg_note = rg_note, .rg_out = &rg_o, .rg_line = rg_line, .rg_draw = rg_draw, .rg_at = rg_at, .rg_end = rg_end,

	/* CPU writes at their line */
	.cw_write = cw_write, .cw_irq = cw_irq, .cw_merge = cw_merge, .cw_line = cw_line, .cw_back = cw_back, .bf_hold = bf_hold,

	/* sprites */
	.sp_line = sp_line, .sp_fill = sp_fill,

	/* collisions */
	.cx_new = cx_new, .cx_pin = cx_pin, .cx_read = cx_read,

	/* the floppy disk's tracks */
	.rt_check = rt_check, .rt_dma = rt_dma, .rt_spin = rt_spin, .rt_byte = rt_byte, .rt_commit = rt_commit, .rt_raw = rt_raw, .rt_rw = rt_rw,
};
/* the module's entry (cart/bootmenu/bm_stub.c dv_stub_init) */
__attribute__((section(".text.entry"))) const struct ch_ops *ch_main(const struct bm_calls *calls)
{
	bmc = calls; cc = calls->ch_cart;
	if (calls->version < 12 || cc->size != sizeof *cc || cc->ops != sizeof ops) { puts_("[chips] of another build: not used\n"); return 0; }
	bd_rows(0, MAXROWS, BD_NONE);
	dw_t[1].line = 0x7FFF;
	return &ops;
}
