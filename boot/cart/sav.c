/* Save states under WHDLoad, the capture (analysis/possibilities.md CN7; docs/cartridge.md "Save states").
 * Their memory: when WHDLoad starts (vbr.c rec_cmd_start, rec_task_start: dos RunCommand or exec AddTask of a task
 * named WHDLoad) half of the largest free fast RAM chunk is taken with AllocMem and kept until that task ends (vbr.c
 * rec_end, rec_task_end), before WHDLoad's Preload takes the largest free block left as its write cache (WHDLoad 20.1
 * Docs/History.txt 273-279: "WHDLoad will then allocate the largest free memory block remaining"; in qemu with 64 MB,
 * Turrican 2 with PRELOAD: 49,152 bytes free of 51 MB in the region above 16 MB at the takeover).
 * At the takeover (vbr.c virt_on: WHDLoad's MOVEC to VBR with 0, or the tick that finds it) the memory exec had
 * allocated goes into a baseline: every page of exec's memory regions (ExecBase MemList) that no free chunk covers
 * whole, chip RAM from address 0 (the vectors and the system's area below the chip region's mh_Lower), less the pages
 * of the cartridge's own exec memory (own_add: the renderer's tables, the M-bit collector, the kept memory). A page
 * of zeros is a bit (WHDLoad's write cache is such pages until it caches a file), any other is copied. Free memory
 * is not kept: under WHDLoad the installed program runs in the memory WHDLoad allocated for it, and DOS and SCSI are
 * idle while it runs. The rest of the kept memory is the RAM slot. The return (VBR set back from 0: vbr.c vbr_movec)
 * ends both.
 * The pages written since the baseline: the 68040's M bits through the M-bit collector (chip.c mb_take, user
 * MBU_SAV), chip RAM in its region and the fast RAM pages in a region of their own (mb_xr, bytes in the baseline,
 * from the takeover to the return: no exec memory at boot); a page once written stays in the baseline's bitmap, so
 * each save holds every page written since the takeover.
 * The save key (adb.c: Command + Control + S) sets sav_req; the next VIA1 tick that interrupted the program
 * (cart.S l6_handler: not the cartridge's code, not a tick nested on istack, a format 0 frame) captures: the
 * program's registers as the tick found them, the FPU (FSAVE, its registers, FRESTORE of the same frame), the
 * custom and CIA cells, the state the port keeps beside them (sv_vecs, sv_paula, sv_chip below), and the pages.
 * A tick nested in the cartridge's code waits for the next one, at most SV_WAIT ticks. */
#include "vecs.h"
#include "../memmap.h"
#include "../move16.h"

#define SV_BASE 0x414F5342u             /* 'AOSB' */
#define SV_SLOT 0x414F5353u             /* 'AOSS' */
#define SV_VER  1
#define SV_WAIT 4000                    /* ticks (about 1 s) */
#define L32(a) (*(volatile u32 *)(a))
#define PG(a) (((a) + 0xFFFu) & ~0xFFFu)

struct sv_run { u32 lo, n; };           /* pages [lo, lo + n * 4096) */
/* the baseline block (docs/cartridge.md "Save states"), page aligned; offsets from its start */
struct sv_base {
	u32 magic, version, size;           /* size: bytes from here to the end of the last page */
	u32 runs, pages;                    /* run[runs], pages in them (in run order) */
	u32 map, data;                      /* the bitmap of the pages written since the takeover; the pages not zero */
	u32 xlo, xn, xb;                    /* the collector's region for fast RAM: first page, pages, its bytes */
	u32 zero, copied;                   /* the bitmap of the pages of zeros; the pages copied */
	u32 rsv[4];
	struct sv_run run[];
};
/* the RAM slot */
struct sv_slot {
	u32 magic, version, size;           /* size: bytes from here to the end of the last page held */
	u32 saves, ticks, frames;           /* saves since the takeover; diag.h D_TICKS and the 50 Hz count at this one */
	u32 parts, nparts;                  /* the first part, the number of parts */
	u32 table, n, data, cap;            /* the pages' addresses, how many, their contents, pages it can hold */
	u32 rsv[4];
};
struct sv_part { u8 id, flags; u16 bytes; u32 at; };   /* then bytes bytes, to a multiple of 4 */

volatile u8 sav_req;                    /* adb.c: the save key; cart.S l6_handler: a capture at this tick */
u32 sav_c;                              /* saves taken since the start */
static struct sv_base *sb;
static struct sv_slot *ss;
static u32 sv_res, sv_rlen, sv_rown, sv_rdep;   /* the kept memory: block, bytes, the WHDLoad task, its starts */
static u32 sv_wait;
#define OWN_N 10
#define SV_RUNS 1024
static u32 own[2 * OWN_N];              /* exec memory of the cartridge's own: start, end */
static u8 own_n;
COLD void own_add(u32 lo, u32 size) { if (lo && own_n < OWN_N) { own[2 * own_n] = lo; own[2 * own_n++ + 1] = lo + size; } }

extern u32 lvo_call(u32 base, s32 lvo, u32 *regs);  /* cart.S: regs d0, d1, a0, a1, a2, a3 */
extern volatile u32 frames_c, ticks_c;
extern struct mb_reg mb_xr;
/* the parts of the custom chips' state kept outside the cells (chip.c, as globals) */
static const struct sv_ent sv_chip[] = {
	{ 0x20, 0, 2, &intena }, { 0x21, SVF_LIVE, 2, &intreq }, { 0x22, 0, 2, &dmacon }, { 0x23, 0, 2, &adkcon },
	{ 0x24, 0, sizeof aga_pal, aga_pal }, { 0x25, 0, sizeof chip_set, &chip_set }, { 0 }
};
static const struct sv_ent *const sv_tabs[3] = { sv_chip, sv_vecs, sv_paula };

/* the runs of the pages exec has allocated, less the cartridge's own: into r (at most max; 0: counted only);
 * *np: their pages; *xl, *xh: the span of the regions outside chip RAM */
static u32 sv_nr, sv_np, sv_max;
static struct sv_run *sv_r;
static void sv_put(u32 lo, u32 hi)
{
	u32 n = (hi - lo) >> 12;
	if (!n) return;
	sv_np += n;
	if (sv_nr && sv_r && sv_nr <= sv_max && sv_r[sv_nr - 1].lo + (sv_r[sv_nr - 1].n << 12) == lo) { sv_r[sv_nr - 1].n += n; return; }
	if (sv_r && sv_nr < sv_max) { sv_r[sv_nr].lo = lo; sv_r[sv_nr].n = n; }
	sv_nr++;
}
static void sv_add(u32 lo, u32 hi)              /* [lo, hi) less the whole pages of the own ranges */
{
	while (lo < hi) {
		u32 s = hi, e = hi, i;
		for (i = 0; i < own_n; i++) {
			u32 ol = PG(own[2 * i]), oh = own[2 * i + 1] & ~0xFFFu;
			if (oh > ol && oh > lo && ol < s) { s = ol < lo ? lo : ol; e = oh; }
		}
		sv_put(lo, s);
		lo = e;
	}
}
static void sv_walk(struct sv_run *r, u32 max, u32 cs, u32 *xl, u32 *xh)
{
	u32 eb = L32(4), mh;
	sv_r = r; sv_max = max; sv_nr = sv_np = 0;
	*xl = 0xFFFFFFFFu; *xh = 0;
	for (mh = L32(eb + 322); mh && L32(mh); mh = L32(mh)) {      /* MemList (exec/execbase.i), its MemHeaders */
		u32 lo = L32(mh + 20) & ~0xFFFu, hi = PG(L32(mh + 24)), c, a;    /* mh_Lower, mh_Upper (exec/memory.i) */
		if (lo < cs) lo = 0;
		else { if (lo < *xl) *xl = lo; if (hi > *xh) *xh = hi; }
		for (a = lo, c = L32(mh + 16); ; c = L32(c)) {               /* mh_First, the free chunks: mc_Next, mc_Bytes */
			u32 fs = c ? PG(c) : hi, fe = c ? (c + L32(c + 4)) & ~0xFFFu : hi;
			if (fs > hi) fs = hi;
			if (fe > fs || !c) { if (fs > a) sv_add(a, fs); if (fe > a) a = fe; }
			if (!c) break;
		}
	}
}
/* vbr.c, task context at WHDLoad's start: half of the largest free fast RAM chunk kept for task (at least 1 MB) */
COLD void sav_hold(u32 task)
{
	u32 eb = L32(4), mh, c, big = 0, r[6];
	if (sv_res) { if (task == sv_rown) sv_rdep++; return; }
	for (mh = L32(eb + 322); mh && L32(mh); mh = L32(mh))
		if (*(volatile u16 *)(mh + 14) & 4)                          /* mh_Attributes MEMF_FAST */
			for (c = L32(mh + 16); c; c = L32(c)) if (L32(c + 4) > big) big = L32(c + 4);
	big = (big >> 1) & ~0xFFFu;
	if (big < 0x00100000u) return;
	r[0] = big; r[1] = 4;                                            /* AllocMem (LVO -198), MEMF_FAST */
	if (!(sv_res = lvo_call(eb, -198, r))) return;
	sv_rlen = big; sv_rown = task; sv_rdep = 1;
	own_add(sv_res, big);
	puts_("[sav] kept for save states: "); dec_(big); puts_(" bytes at $"); hex(sv_res, 8); puts_("\n");
}
/* vbr.c, task context: task ends; the kept memory goes back when it was kept for it (FreeMem, LVO -210) */
COLD void sav_drop(u32 task)
{
	u32 r[6], i;
	if (!sv_res || task != sv_rown || sb || --sv_rdep) return;
	r[0] = sv_rlen; r[3] = sv_res;
	lvo_call(L32(4), -210, r);
	for (i = 0; i < own_n; i++) if (own[2 * i] == sv_res) { own[2 * i] = own[2 * (own_n - 1)]; own[2 * i + 1] = own[2 * (own_n - 1) + 1]; own_n--; }
	sv_res = 0;
}
static void sv_copy(u32 d, u32 s)               /* a page */
{
	u32 i;
	if (m16_copy(d, s, 0x1000)) return;
	for (i = 0; i < 0x1000; i += 4) { u32 v = L32(s + i); __asm__ volatile("" : "+d"(v)); L32(d + i) = v; }
}
static u32 sv_parts(void)                       /* bytes of the parts of the chips' state */
{
	u32 n = 8 + 100 + 8 + 212 + 8 + 512 + 2 * (8 + 16), t;
	const struct sv_ent *e;
	for (t = 0; t < 3; t++) for (e = sv_tabs[t]; e->id; e++) n += 8 + ((e->bytes + 3u) & ~3u);
	return n;
}

static void sav_end_(void)
{
	mb_xr.n = 0;
	__asm__ volatile("" ::: "memory");
	sb = 0; ss = 0;
	sav_req = 0;
}
/* vbr.c vbr_movec: the return (VBR set back from 0) */
void sav_end(void) { if (sb) sav_end_(); }
/* a page into d, 1 when it is not all zero (d then holds it) */
static int sv_page(u32 d, u32 s)
{
	u32 i, o = 0;
	for (i = 0; i < 0x1000; i += 4) { u32 v = L32(s + i); __asm__ volatile("" : "+d"(v)); o |= v; L32(d + i) = v; }
	return o != 0;
}
/* vbr.c virt_on: the takeover */
void sav_base(void)
{
	u32 cs = chip_mask + 2, xl, xh, nr, np, mb, b, e, s, ms, d, i, k, n, *zm;
	struct sv_run *r;
	if (sb || !sv_res) return;
	b = PG(sv_res); e = (sv_res + sv_rlen) & ~0xFFFu;
	r = ((struct sv_base *)b)->run;
	sv_walk(r, SV_RUNS, cs, &xl, &xh);
	nr = sv_nr; np = sv_np;
	if (mb_set && mb_set->r[1].n && xh > mb_set->r[1].lo && xl < mb_set->r[1].lo) xh = mb_set->r[1].lo;
	if (xh < xl) xh = xl;
	mb = PG(sizeof(struct sv_base) + nr * 8 + ((np + 31) >> 5) * 8 + ((xh - xl) >> 12));
	ms = sizeof(struct sv_slot) + sv_parts();
	if (nr > SV_RUNS || b + mb + ms + 0x2000 > e) { puts_("[sav] no room for save states: the run list\n"); return; }
	sb = (struct sv_base *)b;
	sb->magic = SV_BASE; sb->version = SV_VER; sb->runs = nr; sb->pages = np;
	sb->map = sizeof(struct sv_base) + nr * 8;
	sb->zero = sb->map + ((np + 31) >> 5) * 4;
	sb->xb = sb->zero + ((np + 31) >> 5) * 4;
	sb->data = mb;
	sb->xlo = xl; sb->xn = (xh - xl) >> 12;
	for (i = sb->map; i < mb; i += 4) L32(b + i) = 0;
	mb_xr.lo = xl; mb_xr.b = (u8 *)(b + sb->xb);
	__asm__ volatile("" ::: "memory");             /* the region whole before a take in an interrupt sees it */
	mb_xr.n = sb->xn;
	/* M bits taken (the collector notes them for the other users), then the copy */
	for (i = 0; i < nr; i++) (void)mb_take(MBU_SAV, r[i].lo, r[i].lo + (r[i].n << 12), 0);
	if (cs < 0x00200000u) (void)mb_take(MBU_SAV, cs, 0x00200000u, 0);        /* chip RAM's mirrors */
	zm = (u32 *)(b + sb->zero);
	for (i = n = d = 0; i < nr; i++)
		for (k = 0; k < r[i].n; k++, n++) {
			if (b + mb + (d << 12) + 0x1000 > e) { sav_end_(); puts_("[sav] no room for save states: "); dec_(np); puts_(" pages\n"); return; }
			if (sv_page(b + mb + (d << 12), r[i].lo + (k << 12))) d++;
			else zm[n >> 5] |= 1u << (n & 31);
		}
	sb->copied = d; sb->size = mb + (d << 12);
	/* the slot: the rest */
	s = b + sb->size;
	ss = (struct sv_slot *)s;
	k = (e - s - ms - 0x1000) / 0x1004;
	ss->magic = SV_SLOT; ss->version = SV_VER; ss->saves = 0; ss->cap = k; ss->n = 0; ss->size = 0;
	ss->data = PG(ms + k * 4);
	puts_("[sav] baseline: "); dec_(np); puts_(" pages in "); dec_(nr); puts_(" runs, "); dec_(d); puts_(" copied, at $");
	hex(b, 8); puts_(", slot $"); hex(s, 8); puts_(" for "); dec_(k); puts_(" pages\n");
}

/* FSAVE, the registers when the frame is not null, FRESTORE of the same frame (M68040 UM 9.3: FSAVE then FMOVEM, a
 * context switch's order): the FPU as it was. f: FPCR, FPSR, FPIAR, FP0-FP7 (12 bytes each), the frame (up to 100
 * bytes, the 68040's busy frame). chkops.py accepts FPU instructions here only (Makefile --allow sav_fpu:FPU). */
__attribute__((noinline, noclone)) void sav_fpu(u32 *f)
{
	__asm__ volatile(
	"	fsave	108(%0)\n"
	"	tst.b	108(%0)\n"
	"	beq.s	1f\n"
	"	fmovem.l	%%fpcr/%%fpsr/%%fpiar, (%0)\n"
	"	fmovem.x	%%fp0-%%fp7, 12(%0)\n"
	"1:	frestore	108(%0)\n"
	:: "a"(f) : "memory", "cc");
}
static u32 sv_at(u32 a)                         /* the baseline page of address a, or ~0 */
{
	u32 i, n = 0;
	for (i = 0; i < sb->runs; n += sb->run[i++].n)
		if (a - sb->run[i].lo < sb->run[i].n << 12) return n + ((a - sb->run[i].lo) >> 12);
	return ~0u;
}
static u8 *sv_part(u8 *p, u32 id, u32 flags, u32 n, u32 at)
{
	struct sv_part *h = (struct sv_part *)p;
	h->id = (u8)id; h->flags = (u8)flags; h->bytes = (u16)n; h->at = at;
	return p + 8;
}
/* cart.S l6_handler, after the tick's work when sav_req is set: r d0-d7/a0-a6 at that point (d2-d7/a2-a6 the
 * program's), then the program's d0, d1, a0, a1 and the interrupted sp, the frame there (SR 0, PC 2, format/vector 6) */
void sav_take(u32 *r)
{
	u32 sp = r[19], pc = L32(sp + 2), fv = *(volatile u16 *)(sp + 6), sr = *(volatile u16 *)sp, i, k, j, n, *c, cs, bm[32];
	u32 *map;
	u8 *p;
	const struct sv_ent *e;
	if (!ss) { sav_req = 0; puts_("[sav] nothing saved: no WHDLoad takeover going on\n"); return; }
	if (pc - MM_BLOCK < MM_KS - MM_BLOCK || sp - (u32)istack <= IST_SIZE || (fv >> 12)) {
		if (++sv_wait < SV_WAIT) return;
		sav_req = 0; sv_wait = 0; puts_("[sav] nothing saved: no tick found the program running\n");
		return;
	}
	sav_req = 0; sv_wait = 0;
	p = (u8 *)ss + sizeof(struct sv_slot);
	ss->parts = p - (u8 *)ss;
	c = (u32 *)sv_part(p, 0x01, 0, 100, 0);           /* CPU */
	c[0] = r[15]; c[1] = r[16];
	for (i = 2; i < 8; i++) c[i] = r[i];
	c[8] = r[17]; c[9] = r[18];
	for (i = 10; i < 15; i++) c[i] = r[i];
	__asm__ volatile("move.l %%usp, %0" : "=a"(c[18]));
	c[19] = sp + 8;
	__asm__ volatile("movec %%msp, %0" : "=d"(c[20]));
	c[15] = sr & 0x2000 ? c[19] : c[18];
	c[16] = sr << 16 | fv; c[17] = pc;
	c[21] = 0;                                       /* VBR as the program sees it (vbr.c: virtual 0) */
	__asm__ volatile("movec %%cacr, %0" : "=d"(c[22]));
	__asm__ volatile("movec %%sfc, %0" : "=d"(c[23]));
	__asm__ volatile("movec %%dfc, %0" : "=d"(c[24]));
	c = (u32 *)sv_part((u8 *)(c + 25), 0x02, 0, 212, 0);   /* FPU */
	for (i = 0; i < 53; i++) c[i] = 0;
	sav_fpu(c);
	if (spr_cqn) spr_late();                         /* CLXDAT whole (sprite.c "Collisions on demand") */
	p = sv_part((u8 *)(c + 53), 0x10, SVF_LIVE, 512, (u32)cw);
	for (i = 0; i < 512; i += 4) L32(p + i) = CRL(i);
	p = sv_part(p + 512, 0x11, SVF_LIVE, 16, (u32)ciaa_p);
	for (i = 0; i < 16; i++) p[i] = ciaa_p[i << 8];
	p = sv_part(p + 16, 0x12, SVF_LIVE, 16, (u32)ciab_p);
	for (i = 0; i < 16; i++) p[i] = ciab_p[i << 8];
	p += 16;
	n = 5;
	for (k = 0; k < 3; k++)
		for (e = sv_tabs[k]; e->id; e++, n++) {
			const u8 *q = (const u8 *)e->at;
			p = sv_part(p, e->id, e->flags, e->bytes, (u32)q);
			for (i = 0; i < e->bytes; i++) p[i] = q[i];
			for (; i & 3; i++) p[i] = 0;
			p += i;
		}
	ss->nparts = n;
	/* the pages written since the takeover: into the baseline's bitmap, 1024 pages a take */
	map = (u32 *)((u8 *)sb + sb->map);
	cs = chip_mask + 2;
	for (k = j = 0; k < sb->runs; j += sb->run[k++].n)
		for (i = 0; i < sb->run[k].n; i += 1024) {
			u32 a = sb->run[k].lo + (i << 12), m = sb->run[k].n - i < 1024 ? sb->run[k].n - i : 1024, q;
			(void)mb_take(MBU_SAV, a, a + (m << 12), bm);
			for (q = 0; q < m; q++) if (bm[q >> 5] >> (q & 31) & 1) map[(j + i + q) >> 5] |= 1u << ((j + i + q) & 31);
		}
	/* page 0: the cartridge writes the guarded vectors through its alias $DFA000 (vbr.c vbr_low_w), whose descriptor
	 * takes the M bit, so it goes into every save */
	if ((j = sv_at(0)) != ~0u) map[j >> 5] |= 1u << (j & 31);
	for (i = cs; i < 0x00200000u; i += 1024 << 12) {  /* chip RAM's mirrors below 2 MB: their chip RAM page */
		u32 e2 = 0x00200000u - i < 1024 << 12 ? 0x00200000u : i + (1024 << 12), q;
		(void)mb_take(MBU_SAV, i, e2, bm);
		for (q = 0; q < (e2 - i) >> 12; q++)
			if (bm[q >> 5] >> (q & 31) & 1 && (j = sv_at((i + (q << 12)) % cs)) != ~0u) map[j >> 5] |= 1u << (j & 31);
	}
	ss->table = p - (u8 *)ss;
	c = (u32 *)p;
	ss->data = PG(ss->table + ss->cap * 4);
	for (k = j = n = 0; k < sb->runs; k++)
		for (i = 0; i < sb->run[k].n; i++, j++) {
			u32 a = sb->run[k].lo + (i << 12);
			if (!(map[j >> 5] >> (j & 31) & 1) || n == ss->cap) continue;
			c[n] = a;
			sv_copy((u32)ss + ss->data + (n << 12), a);
			n++;
		}
	ss->n = n; ss->size = ss->data + (n << 12);
	ss->saves++; ss->ticks = ticks_c; ss->frames = frames_c;
	sav_c++;
	puts_("[sav] saved "); dec_(ss->saves); puts_(": "); dec_(n); puts_(" pages, "); dec_(ss->size); puts_(" bytes, PC $");
	hex(pc, 8); puts_("\n");
}
