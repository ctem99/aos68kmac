/* The write sites of a Kickstart image that cart/vecs.c patch_plain and ks_aline rewrite (analysis/gap-plan.md G4,
 * G5b), found by rules in the image itself: what tests/kssites.py takes from its tables of three images, which were
 * read by hand, comes from the code here, for any image. Plain C, static functions only: the Kickstart file module
 * (kickfile.c) and the host test (tests/kickfile_test.c, tests/kickfile_test.py) include it.
 *
 * Plain sites (one word becomes the address of the cells' alias): MOVE and CLR to $00DFFxxx, decoded at each occurrence
 * of the address; and MOVE and CLR to d16(An), An the custom base on every path to it. The roots, from which An is
 * followed until it is written:
 *  - each "lea $DFF000,An" outside exec.library (exec's cold start and alert run before the cartridge has the machine);
 *  - the return of a call to a subroutine that sets An so on every path (its LEA within its first KS_NEAR bytes).
 * A region is taken when no word anywhere in the image that reads as a branch, call or address, and no instruction in
 * front that runs on, leads into it before a site from outside (the regions of the same An count as inside), and it
 * holds no computed jump. tests/kssites.py stops there; here the region's sites become Line-A sites.
 * Line-A sites (the handler takes the address at each write and completes one elsewhere too, so they need no proof):
 * al_word's forms to $00DFFxxx with a side effect, and to d16(An) from the roots above (registers with side effects, in
 * the regions that hold a plain site: kssites.py's), and from these every register: a region not taken; the return of a call that sets An on some path only (unless
 * the instruction in front reads through An: An is another pointer there, on the paths that leave it); a
 * "movea.l d(A5),An" in a function whose local d(A5) is set to $DFF000.
 * No site lies in a module that cart/devices/romdev.c hides, nor in the last word of a page (vbr.c aline_site). */
#ifndef KSSITES_H
#define KSSITES_H
#include "ksdis.h"
#include "../cart/kshidden.h"

#define KS_NEAR   64
#define KSS_MAX   1024                /* sites of one kind */
#define KSS_ROOTS 256
#define KSS_POOL  8192                /* instructions of all regions together */
#define KSS_MEMO  512
#define KSS_WORK  1024
#define KSS_DEEP  4                   /* subroutines followed within one another */

struct ksroot { unsigned int at, start, first, n; unsigned char an, every, sites; };
struct kss {
	const unsigned char *rom;
	unsigned int site[KSS_MAX], al[KSS_MAX];   /* ascending; site: bit 0 a long write */
	int nsite, nal, full;             /* full: a list above ran out: sites left on the trap */
	struct ksroot root[KSS_ROOTS];
	int nroot, npool, nmemo;
	unsigned int pool[KSS_POOL];      /* a region's instructions; bit 0: An is written there */
	struct { unsigned int t; unsigned char an, kind, val; } memo[KSS_MEMO];
	unsigned int work[KSS_DEEP + 1][KSS_WORK];
	unsigned int seen[KSS_DEEP + 1][2][KS_LEN / 64];
	unsigned int in[7][KS_LEN / 64], cover[KS_LEN / 64], any[KS_LEN / 64];
	struct { unsigned int from, to; } hit[4096];
	int nhit, nsitein;
	unsigned int exec_end, hid[16][2];
	int nhid;
};
#define KS_BIT(m, a)  ((m)[((a) - KS_BASE) >> 6] >> (((a) - KS_BASE) >> 1 & 31) & 1u)
#define KS_SET(m, a)  ((m)[((a) - KS_BASE) >> 6] |= 1u << (((a) - KS_BASE) >> 1 & 31))
#define KS_CLR(m, a)  ((m)[((a) - KS_BASE) >> 6] &= ~(1u << (((a) - KS_BASE) >> 1 & 31)))

/* a register that custom_write (cart/chip.c) only stores: cart/vecs.h CUS_PLAIN, the complement of its cases */
static int kss_plain1(unsigned int o)
{
	static const unsigned short side[] = { 0x024, 0x02A, 0x030, 0x032, 0x034, 0x036, 0x058, 0x05A, 0x05E, 0x096, 0x098, 0x09A, 0x09C, 0x09E, 0x0A6, 0x0B6,
		0x0C6, 0x0D6, 0x0A8, 0x0B8, 0x0C8, 0x0D8, 0x0AA, 0x0BA, 0x0CA, 0x0DA, 0x1DC };
	unsigned int i;
	if (o >= 0x200 || (o & 1) || (o >= 0x180 && o < 0x1C0) || (o >= 0x140 && o < 0x180 && ((o & 6) == 2 || (o & 6) == 4))) return 0;
	for (i = 0; i < sizeof side / sizeof side[0]; i++) if (side[i] == o) return 0;
	return 1;
}
static int kss_plain(unsigned int o, unsigned int size) { return size == 4 ? kss_plain1(o) && kss_plain1(o + 2) : kss_plain1(o & ~1u); }

/* MOVE and CLR: the operand size (1, 2, 4), 0 another instruction; *dst the destination's mode << 3 | register */
static unsigned int kss_store(unsigned int op, unsigned int *dst)
{
	unsigned int t = op >> 12;
	if (t >= 1 && t <= 3) { *dst = (op >> 6 & 7) << 3 | (op >> 9 & 7); return t == 1 ? 1 : t == 2 ? 4 : 2; }
	if ((op & 0xFF00) == 0x4200 && (op >> 6 & 3) != 3) { *dst = op & 0x3F; return 1u << (op >> 6 & 3); }
	return 0;
}
/* cart/vbr.c al_word */
static unsigned int kss_alword(unsigned int op)
{
	unsigned int w, dm = op >> 6 & 7, dr = op >> 9 & 7, sm = op >> 3 & 7, sr = op & 7;
	if (op >> 12 == 2) w = 0x100; else if (op >> 12 == 3) w = 0; else return 0;
	if (dm == 5) w |= dr; else if (dm == 7 && dr == 1) w |= 0x200; else return 0;
	if (sm <= 1) w |= (sm * 8 + sr) << 3;
	else if (sm == 5) w |= 0x400 | sr << 3;
	else if (sm == 7 && sr == 4) w |= 0x80;
	else return 0;
	return 0xA000 | w;
}

static int kss_memo(struct kss *s, unsigned int t, int an, int kind)
{
	int i;
	for (i = s->nmemo - 1; i >= 0; i--) if (s->memo[i].t == t && s->memo[i].an == an && s->memo[i].kind == kind) return i;
	if (s->nmemo == KSS_MEMO) return -1;
	i = s->nmemo++;
	s->memo[i].t = t; s->memo[i].an = (unsigned char)an; s->memo[i].kind = (unsigned char)kind; s->memo[i].val = 2;
	return i;
}

static void kss_unsee(unsigned int *m, unsigned int lo, unsigned int hi)
{
	unsigned int i;
	if (hi >= lo) for (i = (lo - KS_BASE) >> 6; i <= (hi - KS_BASE) >> 6; i++) m[i] = 0;
}

/* the subroutine at t returns with An unchanged: it never writes An, or it saves An with its first MOVEM and every RTS
 * follows a MOVEM that restores it (tests/kssites.py keeps) */
static int kss_keeps(struct kss *s, unsigned int t, int an, int deep)
{
	struct ksins q, f, p;
	unsigned int *w, *m, a, lo = 0xFFFFFFFF, hi = 0, last = 0;
	int n = 0, ok = 1, rets = 0, saved, i;
	if (deep > KSS_DEEP || (i = kss_memo(s, t, an, 0)) < 0) return 0;
	if (s->memo[i].val != 2) return s->memo[i].val;
	s->memo[i].val = 0;
	if (!ks_in(t, 2) || !ks_dis(s->rom, t, &f)) return 0;
	saved = f.mv == 1 && (f.regs >> (8 + an) & 1);
	w = s->work[deep]; m = s->seen[deep][0];
	w[n++] = t;
	while (n && ok) {
		a = w[--n];
		if (!ks_in(a, 2) || !ks_dis(s->rom, a, &q)) { ok = 0; break; }
		if (KS_BIT(m, a)) continue;
		KS_SET(m, a);
		if (a < lo) lo = a;
		if (a > hi) hi = a;
		if (n > KSS_WORK - 3) { ok = 0; break; }
		if (q.flow == KF_RTS) {
			rets++;
			last = a - 4;             /* movem.l (sp)+,registers */
			if (saved && !(ks_in(last, 4) && KS_BIT(m, last) && ks_dis(s->rom, last, &p) && p.mv == 2 && p.len == 4 && (p.regs >> (8 + an) & 1))) ok = 0;
			continue;
		}
		if (!saved && (q.wr >> an & 1)) { ok = 0; break; }
		if (q.flow == KF_END || (q.flow == KF_JMP && !q.to)) { ok = 0; break; }
		if (q.flow == KF_JMP || q.flow == KF_BRA) { w[n++] = q.to; continue; }
		if (q.flow == KF_BCC) { w[n++] = q.to; w[n++] = a + q.len; continue; }
		if (q.flow == KF_CALL && !saved) {
			if (!q.to) { if (an < 2) { ok = 0; break; } }
			else if (!kss_keeps(s, q.to, an, deep + 1)) { ok = 0; break; }
		}
		w[n++] = a + q.len;
	}
	kss_unsee(m, lo, hi);
	return s->memo[i].val = (unsigned char)(ok && rets > 0);
}

/* what the subroutine at t leaves in An: 2 the custom base on every path (tests/kssites.py sets), 1 on some, 0 on none */
static int kss_sets(struct kss *s, unsigned int t, int an, int deep)
{
	struct ksins q;
	unsigned int *w, *m, a, cus, lo = 0xFFFFFFFF, hi = 0;
	int n = 0, all = 1, some = 0, i, k;
	if (deep > KSS_DEEP || (i = kss_memo(s, t, an, 1)) < 0) return 0;
	if (s->memo[i].val != 2) return s->memo[i].val == 3 ? 2 : s->memo[i].val;
	s->memo[i].val = 0;
	w = s->work[deep]; 
	w[n++] = t;
	while (n) {
		a = w[--n];
		cus = a & 1; a &= ~1u;
		if (!ks_in(a, 2) || !ks_dis(s->rom, a, &q) || n > KSS_WORK - 3) { all = 0; continue; }
		m = s->seen[deep][cus];
		if (KS_BIT(m, a)) continue;
		KS_SET(m, a);
		if (a < lo) lo = a;
		if (a > hi) hi = a;
		if (ks_w(s->rom, a) == (0x41F9u | (unsigned int)an << 9) && ks_l(s->rom, a + 2) == 0x00DFF000u) { w[n++] = (a + 6) | 1; continue; }
		if (q.wr >> an & 1) cus = 0;
		if (q.flow == KF_RTS) { if (cus) some = 1; else all = 0; continue; }
		if (q.flow == KF_END || (q.flow == KF_JMP && !q.to)) { all = 0; continue; }
		if (q.flow == KF_JMP || q.flow == KF_BRA) { w[n++] = q.to | cus; continue; }
		if (q.flow == KF_BCC) { w[n++] = q.to | cus; w[n++] = (a + q.len) | cus; continue; }
		if (q.flow == KF_CALL) {
			if (!q.to) { if (an < 2) cus = 0; }
			else if (!kss_keeps(s, q.to, an, deep + 1)) { k = kss_sets(s, q.to, an, deep + 1); cus = k == 2; }
		}
		w[n++] = (a + q.len) | cus;
	}
	kss_unsee(s->seen[deep][0], lo, hi); kss_unsee(s->seen[deep][1], lo, hi);
	k = !some ? 0 : all ? 2 : 1;
	s->memo[i].val = (unsigned char)(k == 2 ? 3 : k);
	return k;
}

/* the instructions reached from start with An unchanged, into out (at most max; bit 0: An written there). *nsite: the
 * d16(An) MOVE and CLR to plain registers among them. Returns their number, -1: a computed jump, no instruction where
 * the code goes, or no room (the instructions found so far are in out, *got of them) */
static int kss_region(struct kss *s, unsigned int start, int an, unsigned int *out, int max, int *nsite, int *got)
{
	struct ksins q;
	unsigned int *w = s->work[0], *m = s->seen[0][0], a, lo = 0xFFFFFFFF, hi = 0, dst, sz;
	int n = 0, k = 0, bad = 0;
	*nsite = 0;
	w[n++] = start;
	while (n) {
		a = w[--n];
		if (!ks_in(a, 2) || !ks_dis(s->rom, a, &q)) { bad = 1; continue; }
		if (KS_BIT(m, a)) continue;
		if (k == max || n > KSS_WORK - 3) { bad = 1; break; }
		KS_SET(m, a);
		if (a < lo) lo = a;
		if (a > hi) hi = a;
		if (q.wr >> an & 1) { out[k++] = a | 1; continue; }
		out[k++] = a;
		if ((sz = kss_store(ks_w(s->rom, a), &dst)) && dst == (0x28u | (unsigned int)an) && kss_plain(ks_w(s->rom, a + q.len - 2), sz)) ++*nsite;
		if (q.flow == KF_RTS || q.flow == KF_END) continue;
		if (q.flow == KF_JMP) { if (q.to) w[n++] = q.to; else bad = 1; continue; }
		if (q.flow == KF_BRA) { w[n++] = q.to; continue; }
		if (q.flow == KF_BCC) { w[n++] = q.to; w[n++] = a + q.len; continue; }
		if (q.flow == KF_CALL) {
			if (!q.to) { if (an < 2) { out[k - 1] |= 1; continue; } }
			else if (!kss_keeps(s, q.to, an, 1) && kss_sets(s, q.to, an, 1) != 2) { out[k - 1] |= 1; continue; }
		}
		w[n++] = a + q.len;
	}
	kss_unsee(m, lo, hi);
	if (got) *got = k;
	return bad ? -1 : k;
}

static void kss_add(unsigned int *l, int *n, unsigned int v, struct kss *s)      /* into an ascending list, once */
{
	int i, k;
	for (i = *n; i > 0 && (l[i - 1] & ~1u) > (v & ~1u); i--) ;
	if (i > 0 && (l[i - 1] & ~1u) == (v & ~1u)) return;
	if (*n == KSS_MAX) { s->full = 1; return; }
	for (k = *n; k > i; k--) l[k] = l[k - 1];
	l[i] = v; ++*n;
}
static int kss_live(const struct kss *s, unsigned int a)
{
	int i;
	for (i = 0; i < s->nhid; i++) if (a >= s->hid[i][0] && a < s->hid[i][1]) return 0;
	return 1;
}
static void kss_addroot(struct kss *s, unsigned int at, unsigned int start, int an, int every)
{
	struct ksroot *r = &s->root[s->nroot];
	if (at >= KS_BASE && at < s->exec_end) return;
	if (s->nroot == KSS_ROOTS) { s->full = 1; return; }
	r->at = at; r->start = start; r->first = r->n = 0; r->an = (unsigned char)an; r->every = (unsigned char)every; r->sites = 0;
	s->nroot++;
}

/* the RomTags: exec.library's end, the modules romdev.c hides (exec/resident.h: rt_MatchTag +2, rt_EndSkip +6, rt_Name +14) */
static void kss_tags(struct kss *s)
{
	unsigned int a, nm, i;
	int k;
	s->exec_end = KS_BASE; s->nhid = 0;
	for (a = KS_BASE; a < KS_BASE + KS_LEN - 26; a += 2) {
		if (ks_w(s->rom, a) != 0x4AFC || ks_l(s->rom, a + 2) != a) continue;
		nm = ks_l(s->rom, a + 14);
		if (nm < KS_BASE || nm - KS_BASE > KS_LEN - 32) continue;
		for (k = 0; k <= KS_NHIDDEN; k++) {
			const char *w = k < KS_NHIDDEN ? ks_hidden[k] : "exec.library";
			for (i = 0; w[i] && (unsigned char)w[i] == s->rom[nm - KS_BASE + i]; i++) ;
			if (w[i] || s->rom[nm - KS_BASE + i]) continue;
			if (k == KS_NHIDDEN) s->exec_end = ks_l(s->rom, a + 6);
			else if (s->nhid < 16) { s->hid[s->nhid][0] = a; s->hid[s->nhid++][1] = ks_l(s->rom, a + 6); }
			break;
		}
	}
}

/* the roots: s->any marks the KS_NEAR bytes up to each LEA and to each call found by them, for the calls */
static void kss_roots(struct kss *s)
{
	struct ksins q;
	unsigned int a, op, i, t, e, d;
	int k, r, round, from, to;
	for (a = KS_BASE; a < KS_BASE + KS_LEN - 8; a += 2) {
		op = ks_w(s->rom, a);
		if ((op & 0xF1FF) == 0x41F9 && op != 0x4FF9 && ks_l(s->rom, a + 2) == 0x00DFF000u) kss_addroot(s, a, a + 6, (int)(op >> 9 & 7), 0);
		if (op == 0x2B7C && ks_l(s->rom, a + 2) == 0x00DFF000u) {        /* move.l #$DFF000,d(a5) */
			d = ks_w(s->rom, a + 6);
			for (t = a; t > KS_BASE && a - t < 0x1000 && ks_w(s->rom, t) != 0x4E55; t -= 2) ;
			if (ks_w(s->rom, t) != 0x4E55) continue;                     /* link a5,#n */
			for (e = a; e < KS_BASE + KS_LEN - 4 && e - a < 0x2000 && ks_l(s->rom, e) != 0x4E5D4E75; e += 2) ;
			for (; t < e; t += q.len) {
				if (!ks_dis(s->rom, t, &q)) { q.len = 2; continue; }
				if ((ks_w(s->rom, t) & 0xF1FF) == 0x206D && ks_w(s->rom, t + 2) == d && t > a) kss_addroot(s, t, t + 4, (int)(ks_w(s->rom, t) >> 9 & 7), 1);
			}
		}
	}
	for (round = 0, from = 0; round < 2; round++, from = to) {               /* calls to a LEA, calls to those */
		to = s->nroot;
		for (i = 0; i < KS_LEN / 64; i++) s->any[i] = 0;
		for (r = from; r < to; r++)
			for (t = s->root[r].at - KS_NEAR < KS_BASE ? KS_BASE : s->root[r].at - KS_NEAR; t <= s->root[r].at; t += 2) KS_SET(s->any, t);
		for (a = KS_BASE; a < KS_BASE + KS_LEN - 8; a += 2) {
			op = ks_w(s->rom, a);
			if ((op & 0xFF00) != 0x6100 && op != 0x4EB9 && op != 0x4EBA) continue;
			if (!ks_dis(s->rom, a, &q) || !ks_in(q.to, 2) || !KS_BIT(s->any, q.to)) continue;
			for (r = from; r < to && s->root[r].at - q.to > KS_NEAR; r++) ;
			if (r == to) continue;
			k = kss_sets(s, q.to, s->root[r].an, 0);
			if (k == 1 && a >= KS_BASE + 4 && (ks_w(s->rom, a - 4) & 0x3F) == (0x28u | s->root[r].an)) continue;
			if (k) kss_addroot(s, a, a + q.len, s->root[r].an, k != 2);
		}
	}
}

/* target -> the words that, read as a branch, a DBcc, a JSR/JMP abs.l or a PC-relative JSR/JMP/LEA/PEA, lead there
 * (tests/kssites.py branch_words), for the targets marked in s->any. A word that is the low half of the address of a
 * JSR or JMP abs.l into the image is that address and no branch (kssites.py OPERANDS) */
static void kss_branches(struct kss *s)
{
	unsigned int a, w, t, h;
	s->nhit = 0;
	for (a = KS_BASE; a < KS_BASE + KS_LEN - 6; a += 2) {
		w = ks_w(s->rom, a);
		if ((w & 0xF000) == 0x6000) {
			if (!(w & 0xFF)) t = a + 2 + ks_s16(ks_w(s->rom, a + 2));
			else if ((w & 0xFF) != 0xFF) t = a + 2 + (((w & 0xFF) ^ 0x80) - 0x80);
			else continue;
		} else if ((w & 0xF0F8) == 0x50C8 || w == 0x4EBA || w == 0x4EFA || w == 0x487A || (w & 0xF1FF) == 0x41FA)
			t = a + 2 + ks_s16(ks_w(s->rom, a + 2));
		else if (w == 0x4EB9 || w == 0x4EF9) t = ks_l(s->rom, a + 2);
		else continue;
		if (!ks_in(t, 2) || !KS_BIT(s->any, t)) continue;
		if (a >= KS_BASE + 4 && ((h = ks_w(s->rom, a - 4)) == 0x4EB9 || h == 0x4EF9) && ks_in(ks_l(s->rom, a - 2), 2)) continue;
		if (s->nhit == 4096) { s->full = 1; return; }
		s->hit[s->nhit].from = a; s->hit[s->nhit++].to = t;
	}
}

/* a way from outside into region r before one of its sites */
static int kss_entered(struct kss *s, struct ksroot *r)
{
	struct ksins q;
	unsigned int x, p;
	unsigned int *out = s->pool + s->npool;
	unsigned int i;
	int k, n, max = KSS_POOL - s->npool;
	for (i = 0; i < r->n; i++) {
		x = s->pool[r->first + i] & ~1u;
		if (x == r->start) continue;
		for (k = 0; k < s->nhit; k++) {
			p = s->hit[k].from;
			if (s->hit[k].to != x || KS_BIT(s->in[r->an], p) || KS_BIT(s->cover, p)) continue;
			kss_region(s, x, r->an, out, max, &n, 0);
			if (n) return 1;
		}
		for (p = x - 10; p < x; p += 2) {              /* an instruction that ends at x and goes on into it */
			if (!ks_in(p, 2) || !ks_dis(s->rom, p, &q) || p + q.len != x || KS_BIT(s->in[r->an], p) || KS_BIT(s->cover, p) || p == r->at) continue;
			if (q.flow == KF_RTS || q.flow == KF_END || q.flow == KF_BRA || q.flow == KF_JMP) continue;
			kss_region(s, x, r->an, out, max, &n, 0);
			if (n) return 1;
		}
	}
	return 0;
}

/* everything above, for the image rom (KS_LEN bytes at KS_BASE) */
static void kss_find(struct kss *s, const unsigned char *rom)
{
	struct ksins q;
	unsigned int x, a, b, off, i, k, dst, sz, w;
	int r, n, again;
	s->rom = rom;
	s->nsite = s->nal = s->full = s->nroot = s->npool = s->nmemo = 0;
	kss_tags(s);
	kss_roots(s);
	for (r = 0; r < s->nroot; r++) {
		struct ksroot *t = &s->root[r];
		int got;
		t->first = (unsigned int)s->npool;
		if (kss_region(s, t->start, t->an, s->pool + s->npool, KSS_POOL - s->npool, &n, &got) < 0) t->every = 1;
		t->n = (unsigned int)got; t->sites = n != 0;
		s->npool += got;
	}
	for (i = 0; i < KS_LEN / 64; i++) s->any[i] = 0;
	for (r = 0; r < s->nroot; r++) for (i = 0; i < s->root[r].n; i++) if (!s->root[r].every) KS_SET(s->any, s->pool[s->root[r].first + i] & ~1u);
	kss_branches(s);
	do {                                                               /* a region not taken is outside for the others */
		again = 0;
		for (i = 0; i < KS_LEN / 64; i++) { for (k = 0; k < 7; k++) s->in[k][i] = 0; s->cover[i] = 0; }
		for (r = 0; r < s->nroot; r++) {
			struct ksroot *t = &s->root[r];
			if (t->every) continue;
			for (i = 0; i <= t->n; i++) {
				x = i < t->n ? s->pool[t->first + i] : t->at | 1;
				if (!(x & 1)) KS_SET(s->in[t->an], x);
				x &= ~1u;
				if (ks_dis(rom, x, &q)) for (k = 2; k < q.len; k += 2) KS_SET(s->cover, x + k);
			}
		}
		for (r = 0; r < s->nroot; r++) if (!s->root[r].every && kss_entered(s, &s->root[r])) s->root[r].every = 1, again = 1;
	} while (again);
	/* the plain sites */
	for (r = 0; r < s->nroot; r++) {
		struct ksroot *t = &s->root[r];
		for (i = 0; !t->every && i < t->n; i++) {
			x = s->pool[t->first + i];
			if ((x & 1) || !(sz = kss_store(ks_w(rom, x), &dst)) || dst != (0x28u | t->an) || !ks_dis(rom, x, &q)) continue;
			a = x + q.len - 2;
			if (kss_plain(ks_w(rom, a), sz) && kss_live(s, a)) kss_add(s->site, &s->nsite, a | (sz == 4), s);
		}
	}
	for (x = KS_BASE; x < KS_BASE + KS_LEN - 4; x += 2) {
		if (ks_w(rom, x) != 0x00DF || (ks_w(rom, x + 2) & 0xF000) != 0xF000) continue;
		off = ks_w(rom, x + 2) & 0xFFF;
		for (b = 2; b <= 8; b += 2) {
			a = x - b;
			if (!ks_in(a, 2) || !ks_dis(rom, a, &q) || q.len != b + 4) continue;
			w = ks_w(rom, a);
			if ((sz = kss_store(w, &dst)) && dst == 0x39 && kss_plain(off, sz) && kss_live(s, x + 2)) kss_add(s->site, &s->nsite, (x + 2) | (sz == 4), s);
			if (b == 8 || !(kss_alword(w) & 0x200) || kss_plain(off, kss_alword(w) & 0x100 ? 4 : 2)) continue;
			if (w == 0x33FC && off == 0x09A && (ks_w(rom, a + 2) == 0x4000 || ks_w(rom, a + 2) == 0xC000)) continue;   /* DISABLE, ENABLE */
			if ((a & 0xFFE) != 0xFFE && kss_live(s, a)) kss_add(s->al, &s->nal, a, s);
		}
	}
	/* the Line-A sites from the roots */
	for (r = 0; r < s->nroot; r++) {
		struct ksroot *t = &s->root[r];
		for (i = 0; (t->every || t->sites) && i < t->n; i++) {
			x = s->pool[t->first + i] & ~1u;
			w = kss_alword(ks_w(rom, x));
			if (!w || (w & 0x200) || (w & 7) != t->an || !ks_dis(rom, x, &q)) continue;
			a = x + q.len - 2;
			off = ks_w(rom, a);
			if (off >= 0x200 || (off & 1) || (x & 0xFFE) == 0xFFE || !kss_live(s, x)) continue;
			for (n = 0; n < s->nsite && (s->site[n] & ~1u) != a; n++) ;
			if (n < s->nsite) continue;
			if (t->every || !kss_plain(off, w & 0x100 ? 4 : 2)) kss_add(s->al, &s->nal, x, s);
		}
	}
}

/* the sites in the encoding of cart/vecs.c struct ks_data's tab (tests/kssites.py generate): the plain ones, the offset
 * of the Line-A ones at an even place, those; as many as fit in room bytes, *ns and *na of them, *h the hash of the
 * Line-A sites' words. Returns the bytes */
static int kss_encode(const struct kss *s, unsigned char *o, int room, int *ns, int *na, int *aoff, unsigned int *h)
{
	unsigned int prev = KS_BASE, k, lg;
	int n = 0, i;
	for (i = 0; i < s->nsite && n + 4 <= room; i++) {
		lg = s->site[i] & 1; k = ((s->site[i] & ~1u) - prev) >> 1; prev = s->site[i] & ~1u;
		if (k < 128 && k >= 2) o[n++] = (unsigned char)(k * 2 + lg);
		else if (k < 0x10000) { o[n++] = (unsigned char)lg; o[n++] = (unsigned char)(k >> 8); o[n++] = (unsigned char)k; }
		else { o[n++] = (unsigned char)(2 + lg); o[n++] = (unsigned char)(k >> 16); o[n++] = (unsigned char)(k >> 8); o[n++] = (unsigned char)k; }
	}
	*ns = i; *aoff = n; *h = 0; prev = KS_BASE;
	for (i = 0; i < s->nal && n + 4 <= room; i++) {
		k = (s->al[i] - prev) >> 1; prev = s->al[i];
		if (k < 256) o[n++] = (unsigned char)k;
		else { o[n++] = 0; o[n++] = (unsigned char)(k >> 16); o[n++] = (unsigned char)(k >> 8); o[n++] = (unsigned char)k; }
		*h = *h * 31 + ks_w(s->rom, s->al[i]);
	}
	*na = i;
	return n;
}
#endif
