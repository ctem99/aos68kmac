/* Save states under WHDLoad (docs/cartridge.md "Save states"). A module of the boot disk (cart/bootmenu/bm_calls.h
 * BMOD_SAVE), loaded into fast RAM at the first start of WHDLoad and kept: chip RAM is the program's own from the
 * takeover on. The cartridge calls it through struct sav_ops (savestate.h), from cart/sav.c; what it takes from the
 * cartridge comes through the call table, under the cartridge's names (the defines below).
 * Their memory: when WHDLoad starts (vbr.c rec_cmd_start, rec_task_start: dos RunCommand or exec AddTask of a task
 * named WHDLoad) half of the largest free fast RAM chunk is taken with AllocMem and kept until that task ends (vbr.c
 * rec_end, rec_task_end), before WHDLoad's Preload takes the largest free block left as its write cache (WHDLoad 20.1
 * Docs/History.txt 273-279: "WHDLoad will then allocate the largest free memory block remaining"; in qemu with 64 MB,
 * Turrican 2 with PRELOAD: 49,152 bytes free of 51 MB in the region above 16 MB at the takeover).
 * At the takeover (vbr.c virt_on: WHDLoad's MOVEC to VBR, or the tick that finds its vectors) the memory exec had
 * allocated goes into a baseline (its list then, its copy at the first tick after it: sv_first): every page of exec's memory regions (ExecBase MemList) that no free chunk covers
 * whole, chip RAM from address 0 (the vectors and the system's area below the chip region's mh_Lower), less the pages
 * of the cartridge's own exec memory (own_add: the renderer's tables, the M-bit collector, the kept memory). A page
 * of zeros is a bit (WHDLoad's write cache is such pages until it caches a file), any other is copied. Free memory
 * is not kept: under WHDLoad the installed program runs in the memory WHDLoad allocated for it, and DOS and SCSI are
 * idle while it runs. The rest of the kept memory is the RAM slot. The return (VBR set back: vbr.c vbr_movec)
 * ends both, but a state saved in the first takeover of a WHDLoad run outlives that run (sv_kept): WHDLoad's end frees
 * the kept memory around the slot only, the next start of WHDLoad takes the same addresses again (AllocAbs), so that the
 * program's memory lies where it did, and at that run's first takeover the slot is there to load when it is the same
 * program and build (sb->key, sb->name), WHDLoad and the Slave lie where they did (sv_place), every page of the slot is
 * allocated now too (exec's list as a whole may differ) and the new baseline fits below it (SV_SLACK). Else a
 * line says why not, as for a file (sv_why).
 * The pages written since the baseline: the 68040's M bits through the M-bit collector (chip.c mb_take, user
 * MBU_SAV), chip RAM in its region and the fast RAM pages in a region of their own (mb_xr, bytes in the baseline,
 * from the takeover to the return: no exec memory at boot); a page once written stays in the baseline's bitmap, so
 * each save holds every page written since the takeover.
 * The save key (adb.c: Command + Control + S) sets sav_req; the next VIA1 tick that interrupted the program
 * (cart.S l6_handler: not the cartridge's code or this module's, not a tick nested on istack, a format 0 frame) captures: the
 * program's registers as the tick found them, the FPU (FSAVE, its registers, FRESTORE of the same frame), the
 * custom and CIA cells, the state the port keeps beside them (vecs.c sv_vecs, paula.c sv_paula, cart/sav.c sv_chip), and the pages.
 * A tick nested in the cartridge's code waits for the next one, at most SV_WAIT ticks.
 * The clocks go on meanwhile (sv_open): what need not be of one moment, the baseline's copy (2 s) and a file, runs as a render
 * does, at IPL 3 with ticks that dispatch nothing; the pages of a save are copied at IPL 6 and the time that is over T2's round
 * (84 ms) goes to the ticks after it (sv_look, sv_give).
 * The load key (Command + Control + L, sav_req 2) at such a tick puts the slot back (sv_load): every page written since
 * the takeover from the slot, or from the baseline when it was first written after the save; the cells, straight into
 * their writable alias, and the state beside them (the same parts), so that the emulated chips go on from there; then
 * vecs.c sav_follow for what is worked out from them (the copper's moves, the picture, the port pins), the FPU, the
 * control registers and the tick's own frame and registers, with which the handler returns into the saved program. What
 * belongs to the Mac side is left as it is: the sound chip's FIFO plays out what it holds and takes the restored
 * channels' samples after it, an ADB transfer goes on at its next interrupt, the keys and buttons read as they are
 * held now, and the wall clock counts (frames_c, ticks_c) go on.
 * File slots (Command + Control + 1-4 loads, with Shift saves: sav_req + 16 * n): a save goes into the RAM slot and from
 * there into the file, a load from the file into the RAM slot and from there into the program, so also after a reboot
 * (sv_file). */
#include "../cart/vecs.h"
#include "../cart/diag.h"
#include "../memmap.h"
#include "../cart/floppy/fdf.h"
#include "../cart/bootmenu/bm_cart.h"
#include "savestate.h"
#define M16_DEFINE
#include "../move16.h"

const struct bm_calls *bmc;
#define cw            ((volatile u16 *)0x00DFE000)         /* the register pages' writable aliases (cart/chip.c, the MMU on) */
#define ciaa_p        ((volatile u8 *)0x00DFD001)
#define ciab_p        ((volatile u8 *)0x00DFC000)
#define chip_set      (*bmc->chip_set)
#define chip_ntsc     (*bmc->chip_ntsc)
#define chip_mask     (*bmc->chip_mask)
#define custom_write(o, v)               bmc->custom_write(o, v)
#define spr_cqn       (*bmc->spr_cqn)
#define spr_late()    bmc->spr_late()
#define sav_req       (*bmc->sav_req)
#define sav_c2p()     bmc->sav_c2p()
#define sav_follow()  bmc->sav_follow()
#define sv_tabs       (bmc->sv_tabs)
#define own           (bmc->own)
#define own_n         (*bmc->own_n)
#define own_add(a, n) bmc->own_add(a, n)
#define own_del(a)    bmc->own_del(a)
#define istack        (bmc->istack)
#define mb_set        (*bmc->mb_set)
#define mb_xr         (*bmc->mb_xr)
#define mb_take(i, l, h, b)              bmc->mb_take(i, l, h, b)
#define lvo_call(b, l, r)                bmc->lvo_call(b, l, r)
#define in_render     (*bmc->in_render)
#define t2_last       (*bmc->t2_last)
#define scsi_raw(i, w, l, n, b, f)       bmc->scsi_raw(i, w, l, n, b, f)
#define fdf_state(n, l)                  bmc->fdf_state(n, l)
#define fdf_parts     (*bmc->fdf_parts)
#ifndef RELEASE
static void hexd(u32 v, int n)
{
	char s[9];
	int i;
	for (i = 0; i < n; i++) s[i] = "0123456789ABCDEF"[v >> 4 * (n - 1 - i) & 15];
	s[n] = 0;
	bmc->puts(s);
}
#define hex(v, n)     hexd(v, n)
#endif
extern u8 bm_mod_end[];                 /* bm_mod.ld */
const struct sav_ops *sv_main(const struct bm_calls *calls);         /* the module's first byte */
static const struct sav_ops ops;        /* after its code: sv_stamp */

#define SV_BASE 0x414F5342u             /* 'AOSB' */
#define SV_SLOT 0x414F5353u             /* 'AOSS' */
#define SV_VER  2
#define SV_WAIT 4000                    /* ticks (about 1 s) */
#define SV_SLACK 0x40000u               /* bytes from the baseline to the slot: a later run's baseline may be longer */
#define L32(a) (*(volatile u32 *)(a))
#define L16(a) (*(volatile u16 *)(a))
#define PG(a) (((a) + 0xFFFu) & ~0xFFFu)

struct sv_run { u32 lo, n; };           /* pages [lo, lo + n * 4096) */
/* the baseline block (docs/cartridge.md "Save states"), page aligned; offsets from its start */
struct sv_base {
	u32 magic, version, size;           /* size: bytes from here to the end of the last page */
	u32 runs, pages;                    /* run[runs], pages in them (in run order) */
	u32 map, data;                      /* the bitmap of the pages written since the takeover; the pages not zero */
	u32 xlo, xn, xb;                    /* the collector's region for fast RAM: first page, pages, its bytes */
	u32 zero, copied;                   /* the bitmap of the pages of zeros; the pages copied */
	u32 key, name, place;               /* hashes: the build and the chip set presented; the program's key
	                                     * (vbr.c rec_key: the Slave's name); WHDLoad's place (sv_place) */
	u32 rsv;
	struct sv_run run[];
};
/* the RAM slot */
struct sv_slot {
	u32 magic, version, size;           /* size: bytes from here to the end of the last page held */
	u32 saves, ticks, frames;           /* saves since the takeover; diag.h D_TICKS and the 50 Hz count at this one */
	u32 parts, nparts;                  /* the first part, the number of parts */
	u32 table, n, data, cap;            /* the pages' addresses, how many, their contents, pages it can hold */
	u32 key;                            /* the baseline's at the save, as name and place */
	u32 sum;                            /* in a file: the longs of size bytes add up to 0 */
	u32 name, place;
};
struct sv_part { u8 id, flags; u16 bytes; u32 at; };   /* then bytes bytes, to a multiple of 4 */

static struct sv_base *sb;
static struct sv_slot *ss;
static u32 sv_res, sv_was, sv_rlen, sv_rown, sv_rdep;   /* the kept memory: block (0: none now), the last one, bytes, the
                                                 * WHDLoad task, its starts */
static struct sv_slot *sv_kept;         /* a whole slot of an ended run (its first takeover), or 0 */
static u8 sv_tk;                        /* takeovers of this WHDLoad run */
static u32 sv_wait;
static u32 sv_e;                        /* the kept memory's end while the baseline's pages are still to copy (sv_first) */
#define SV_RUNS 1024
static u32 sv_stamp;                    /* the build: the sum of the cartridge's code and constants, the module's length (its code holds its address) */
static u32 sv_sum(u32 a, u32 n)
{
	u32 s = 0;
	for (; n; n -= 4, a += 4) s += L32(a);
	return s;
}
/* A long stretch of the tick at work. sv_open: IPL 3, and ticks nest that count the clocks, move the beam and sound and dispatch
 * nothing, as in a render; sv_shut: IPL 6 again. sv_look: at IPL 6 or 7, at least once in T2's 84 ms: the halves of its rounds
 * that no tick will see (sv_t: the clocks since the last tick at the look before); sv_give: each goes into the step of a tick, by
 * the place where the last tick left T2 */
static u16 sv_t, sv_l;                   /* sv_l: where the last tick before the takeover left T2 (sv_take) */
static u32 sv_half;
static u8 sv_n;                         /* no tick yet since the takeover */
static void sv_open(void) { in_render = 1; __asm__ volatile("move.w #0x2300,%%sr" ::: "memory", "cc"); }
static void sv_shut(void) { __asm__ volatile("move.w #0x2600,%%sr" ::: "memory", "cc"); in_render = 0; }
static void sv_look(void)
{
	u16 t = (u16)(t2_last - bmc->t2());
	if (t < sv_t) sv_half += 2;
	sv_t = t;
}
static void sv_give(void)
{
	sv_look();
	for (sv_open(); sv_half; sv_half--) {
		u16 t;
		__asm__ volatile("move.w #0x2600,%%sr" ::: "memory", "cc");
		t = t2_last = (u16)(t2_last + 0x8000);
		__asm__ volatile("move.w #0x2300,%%sr" ::: "memory", "cc");
		while (t2_last == t) ;
	}
	sv_shut();
	sv_t = 0;
}
static void sv_lose(const char *why)            /* the slot of an ended run */
{
	if (sv_kept) { puts_("[sav] the last run's state is dropped: "); puts_(why); puts_("\n"); }
	sv_kept = 0;
}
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
/* exec AllocAbs (LVO -204; d0 bytes, a1 address) or FreeMem (-210; d0 bytes, a1 address) of [lo, hi); 1 done */
static u32 sv_mem(s32 lvo, u32 lo, u32 hi)
{
	u32 r[6];
	if (lo == hi) return 1;
	r[0] = hi - lo; r[3] = lo;
	return lvo_call(L32(4), lvo, r);
}
/* cart/vbr.c, task context at WHDLoad's start: half of the largest free fast RAM chunk kept for task (at least 1 MB); with
 * a slot of an ended run the same memory as then, around it, when it is free */
static void sv_hold(u32 task)
{
	u32 eb = L32(4), mh, c, big = 0, r[6];
	if (sv_res) { if (task == sv_rown) sv_rdep++; return; }
	sv_tk = 0;
	if (!sv_stamp) sv_stamp = sv_sum(MM_BLOCK, (u32)bmc->cart_data - MM_BLOCK) + ((u32)bm_mod_end - (u32)sv_main);
	if (sv_kept) {
		u32 k = (u32)sv_kept, e = k + sv_kept->size, hi = sv_was + sv_rlen;
		own_del(k);
		if (sv_mem(-204, sv_was, k)) {
			if (sv_mem(-204, e, hi)) { sv_res = sv_was; big = sv_rlen; goto got; }
			sv_mem(-210, sv_was, k);
		}
		sv_mem(-210, k, e);
		sv_lose("the memory around it is taken");
	}
	for (mh = L32(eb + 322); mh && L32(mh); mh = L32(mh))
		if (*(volatile u16 *)(mh + 14) & 4)                          /* mh_Attributes MEMF_FAST */
			for (c = L32(mh + 16); c; c = L32(c)) if (L32(c + 4) > big) big = L32(c + 4);
	big = (big >> 1) & ~0xFFFu;
	if (big < 0x00100000u) return;
	r[0] = big; r[1] = 4;                                            /* AllocMem (LVO -198), MEMF_FAST */
	if (!(sv_res = lvo_call(eb, -198, r))) return;
	sv_was = sv_res; sv_rlen = big;
got:
	sv_rown = task; sv_rdep = 1;
	own_add(sv_res, big);
	/* the largest chunk left, WHDLoad's write cache, cleared (AvailMem, LVO -216, MEMF_FAST + LARGEST; AllocMem with
	 * MEMF_CLEAR; FreeMem): after the Mac ROM, or a program before, free memory is no zeros, and the baseline would have to
	 * copy the cache whole */
	r[1] = 0x20004;
	r[0] = c = lvo_call(eb, -216, r); r[1] = 0x10004;
	if ((mh = lvo_call(eb, -198, r))) sv_mem(-210, mh, mh + c);
	puts_("[sav] kept for save states: "); dec_(big); puts_(" bytes at $"); hex(sv_res, 8); puts_("\n");
}
/* vbr.c, task context: task ends; the kept memory goes back when it was kept for it, but a whole slot (sv_kept) */
static void sv_drop(u32 task)
{
	u32 k, hi = sv_res + sv_rlen;
	if (!sv_res || task != sv_rown || sb || --sv_rdep) return;
	own_del(sv_res);
	if ((k = (u32)sv_kept)) {
		sv_mem(-210, sv_res, k);
		sv_mem(-210, k + sv_kept->size, hi);
		own_add(k, sv_kept->size);
		puts_("[sav] the state stays for the next start: "); dec_(sv_kept->size); puts_(" bytes at $"); hex(k, 8); puts_("\n");
	} else sv_mem(-210, sv_res, hi);
	sv_res = 0;
}
#define SV_ZERO 1u                      /* no page's address: zeros (0 is page 0) */
static void sv_copy(u32 d, u32 s)               /* a page, or SV_ZERO */
{
	u32 i;
	if (s != SV_ZERO && m16_copy(d, s, 0x1000)) return;
	for (i = 0; i < 0x1000; i += 4) { u32 v = s != SV_ZERO ? L32(s + i) : 0; __asm__ volatile("" : "+d"(v)); L32(d + i) = v; }
}
/* the load: page s (or SV_ZERO) to a, but not over the cartridge's own memory, which shares its first and last page with
 * exec's other blocks (8-byte aligned): the M-bit collector's bytes and the renderer's tables go on as they are */
static void sv_put_back(u32 a, u32 s)
{
	u32 x, i;
	for (i = 0; i < own_n && (own[2 * i] >= a + 0x1000 || own[2 * i + 1] <= a); i++) ;
	if (i == own_n) { sv_copy(a, s); return; }
	for (x = 0; x < 0x1000; x += 4) {
		for (i = 0; i < own_n && a + x - own[2 * i] >= own[2 * i + 1] - own[2 * i]; i++) ;
		if (i == own_n) L32(a + x) = s != SV_ZERO ? L32(s + x) : 0;
	}
}
static u32 sv_parts(void)                       /* bytes of the parts of the chips' state */
{
	u32 n = 8 + 100 + 8 + 212 + 8 + 512 + 2 * (8 + 16), t;
	const struct sv_ent *e;
	for (t = 0; t < 6; t++) for (e = sv_tabs[t]; e->id; e++) n += 8 + ((e->bytes + 3u) & ~3u);
	return n;
}

/* the baseline's pages in order with the slot's page of the same address. op 0, the load: the slot's page put back, else
 * the baseline's when it was written since; the pages put back. A slot kept for the next run, where the system's own
 * values lie elsewhere (pointers in WHDLoad's data, in pages the program writes too): op 1, the run ends: a bit per long
 * (128 bytes a page, behind the slot's pages) when the slot's differs from the baseline's, so the program wrote it;
 * op 2, the next run has its baseline: the longs without a bit from there */
#define MAP(i) (((u32 *)((u8 *)sb + sb->map))[(i) >> 5] >> ((i) & 31) & 1)
static u32 sv_each(int op)
{
	const u32 *c = (const u32 *)((u8 *)ss + ss->table), *z = (const u32 *)((u8 *)sb + sb->zero);
	u32 i, j, k, n, d, t, x;
	for (k = j = n = d = t = 0; k < sb->runs; k++)
		for (i = 0; i < sb->run[k].n; i++, j++) {
			u32 a = sb->run[k].lo + (i << 12), s = SV_ZERO, q = 0, *m;
			if (!(z[j >> 5] >> (j & 31) & 1)) s = (u32)sb + sb->data + (d++ << 12);
			if (n < ss->n && c[n] == a) q = (u32)ss + ss->data + (n++ << 12);
			if (!op) {
				if (q || MAP(j)) { sv_put_back(a, q ? q : s); t++; }
				continue;
			}
			if (!q) continue;
			m = (u32 *)((u32)ss + ss->data + (ss->n << 12) + (n - 1) * 128);
			for (x = 0; x < 1024; x++) {
				u32 v = s == SV_ZERO ? 0 : L32(s + 4 * x), b = 1u << (x & 31);
				if (op == 1) m[x >> 5] = (x & 31 ? m[x >> 5] : 0) | (L32(q + 4 * x) != v ? b : 0);
				else if (!(m[x >> 5] & b)) L32(q + 4 * x) = v;
			}
		}
	return t;
}
static void sv_end_(void)
{
	sv_kept = ss && ss->size && sv_tk == 1 ? ss : 0;
	if (sv_kept) { (void)sv_each(1); ss->size += ss->n * 128; }
	mb_xr.n = 0;
	__asm__ volatile("" ::: "memory");
	sb = 0; ss = 0;
	sav_req = 0; sv_e = 0;
}
/* vbr.c vbr_movec: the return (VBR set back) */
static void sv_end(void) { if (sb) sv_end_(); }
/* a page into d, 1 when it is not all zero (d then holds it) */
static int sv_page(u32 d, u32 s)
{
	u32 i, o = 0;
	for (i = 0; i < 0x1000; i += 4) { u32 v = L32(s + i); __asm__ volatile("" : "+d"(v)); o |= v; L32(d + i) = v; }
	return o != 0;
}
/* Where WHDLoad and the Slave lie: the pages the program writes and its registers hold addresses in them, and both move
 * within the same pages when a few bytes more or less are allocated before WHDLoad starts. The first part of the key,
 * looked for in the memory exec had allocated (r[nr]).
 * WHDLoad: its MOVEC to VBR as vbr.c vbr_search left it (control register $FFF), the nearest one at or below a, an
 * address in the code that set VBR; when there is none (a tick found the takeover in other code), below WHDLoad's handler of
 * vector 4 in its table. The nearest: free memory around it can hold the patched code of runs before.
 * The Slave: the first pointer to a header in WHDLoad's data, behind its own vector table (Chuck Rock 2: the MOVEC at $96B290,
 * the table at $9F6000, the pointer at $9F6410), else behind that MOVEC ("WHDLOADS" at 4, ws_ExpMem, the memory
 * WHDLoad allocated for it, at $20: WHDLoad 20.1 Docs/autodoc.txt "Slave structure"). */
#define SV_NEAR 0x18000u                /* bytes, as far as vbr_search looks */
static u32 sv_whd[2];                   /* the MOVEC, the header; 0: not found */
static const struct sv_run *sv_in(const struct sv_run *r, u32 nr, u32 a, u32 n)   /* the run that holds [a, a + n) */
{
	for (; nr; nr--, r++) if (a - r->lo < r->n << 12) return a - r->lo + n <= r->n << 12 ? r : 0;
	return 0;
}
static u32 sv_place(const struct sv_run *r, u32 nr, u32 a)
{
	const struct sv_run *q = 0;
	u32 top = 0, p = 0, e, v, i;
	for (i = 0; i < 2 && !p; i++, a = L32((u32)*bmc->vbr_amiga + 0x10))
		if ((q = sv_in(r, nr, a &= ~1u, 4)))
			for (e = a - q->lo < SV_NEAR ? q->lo : a - SV_NEAR; a >= e && a; a -= 2)
				if (L16(a) == 0x4E7B && (L16(a + 2) & 0xFFF) == 0xFFF) { p = a; break; }
	sv_whd[0] = p; sv_whd[1] = 0;
	if (!p) return 0;
	for (i = 0; i < nr; i++) if (r[i].lo + (r[i].n << 12) > top) top = r[i].lo + (r[i].n << 12);
	for (i = 0; i < 2; i++) {
		if (i) { a = p + 4; e = SV_NEAR; }
		else if ((a = (u32)*bmc->vbr_amiga) && (q = sv_in(r, nr, a, 0x1000))) e = 0x1000;
		else continue;
		if (i) q = sv_in(r, nr, p, 4);
		e = q->lo + (q->n << 12) - a < e ? q->lo + (q->n << 12) : a + e;
		for (; a + 4 <= e; a += 2) {                 /* most longs are no address: the first test */
			v = L32(a);
			if (v >= top || (v & 1) || !sv_in(r, nr, v, 0x24) || L32(v + 4) != 0x5748444Cu || L32(v + 8) != 0x4F414453u) continue;
			sv_whd[1] = v;
			return ((p * 16777619u ^ v) * 16777619u ^ L32(v + 0x20)) * 16777619u;
		}
	}
	return p * 16777619u;
}
static u32 sv_at(u32 a)                         /* the baseline page of address a, or ~0 */
{
	u32 i, n = 0;
	for (i = 0; i < sb->runs; n += sb->run[i++].n)
		if (a - sb->run[i].lo < sb->run[i].n << 12) return n + ((a - sb->run[i].lo) >> 12);
	return ~0u;
}
/* why a state is not this run's, or 0. h: its head; c: its table, once that is read. One of another build (its stubs'
 * addresses are in patched programs), of another program or of WHDLoad at another place is none, nor one with a page that is not
 * allocated now, in the baseline's order (sv_each). Where the cartridge's own exec memory lies is no matter: no part holds an
 * address in it */
static const char *sv_why(const struct sv_slot *h, const u32 *c)
{
	u32 i, p, q = 0;
	if (h->version != SV_VER || h->key != sb->key) return "of another build or chip set";
	if (h->name != sb->name) return "of another program";
	if (h->place != sb->place) return "WHDLoad or the Slave lies at another place";
	if (c) for (i = 0; i < h->n; i++, q = p + 1) if ((p = sv_at(c[i])) == ~0u || p < q) return "a page of it is not allocated now";
	return 0;
}
/* vbr.c virt_on: the takeover; anchor: an address in the code that set VBR */
static void sv_start(u32 anchor)
{
	u32 cs = chip_mask + 2, xl, xh, nr, np, mb, b, e, ms, i, key, nm[RC_KEY / 4];
	struct sv_run *r;
	const char *why;
	if (sb || !sv_res) return;
	sv_t = 0; sv_half = 0;
	sv_l = t2_last; sv_n = 1;
	sv_look();
	if (sv_tk < 2 && ++sv_tk > 1) sv_lose("it is of a run's first takeover");   /* a later one: the program's memory is not a fresh run's */
	b = PG(sv_res); e = (sv_res + sv_rlen) & ~0xFFFu;
	r = ((struct sv_base *)b)->run;
	sv_walk(r, SV_RUNS, cs, &xl, &xh);
	nr = sv_nr; np = sv_np;
	if (mb_set && mb_set->r[1].n && xh > mb_set->r[1].lo && xl < mb_set->r[1].lo) xh = mb_set->r[1].lo;
	if (xh < xl) xh = xl;
	mb = PG(sizeof(struct sv_base) + nr * 8 + ((np + 31) >> 5) * 8 + ((xh - xl) >> 12));
	ms = sizeof(struct sv_slot) + sv_parts();
	if (nr > SV_RUNS || b + mb + SV_SLACK + ms + 0x2000 > e) { puts_("[sav] no room for save states: the run list\n"); return; }
	if (sv_kept && b + mb > (u32)sv_kept) sv_lose("no room below it");
	sv_look();
	sb = (struct sv_base *)b;
	sb->key = ((u32)chip_set << 1 | chip_ntsc) + sv_stamp;
	sb->place = sv_place(r, nr, anchor);
	sv_look();
	for (i = 0; i < RC_KEY / 4; i++) nm[i] = 0;
	i = L32(L32(4) + 276);                           /* ThisTask (exec/execbase.i), its pr_Arguments (dos/dosextens.i) */
	(void)bmc->rec_key((char *)nm, anchor, i, L32(i + 204));
	for (key = i = 0; i < RC_KEY / 4; i++) key = (key ^ (nm[i] | 0x20202020)) * 16777619u;
	sb->name = key;
	sb->magic = SV_BASE; sb->version = SV_VER; sb->runs = nr; sb->pages = np;
	sb->map = sizeof(struct sv_base) + nr * 8;
	sb->zero = sb->map + ((np + 31) >> 5) * 4;
	sb->xb = sb->zero + ((np + 31) >> 5) * 4;
	sb->data = mb;
	sb->xlo = xl; sb->xn = (xh - xl) >> 12;
	if (sv_kept && (why = sv_why(sv_kept, (u32 *)((u8 *)sv_kept + sv_kept->table)))) sv_lose(why);
	for (i = sb->map; i < mb; i += 4) L32(b + i) = 0;
	mb_xr.lo = xl; mb_xr.b = (u8 *)(b + sb->xb);
	__asm__ volatile("" ::: "memory");             /* the region whole before a take in an interrupt sees it */
	mb_xr.n = sb->xn;
	sv_e = e;
	if (!sav_req) sav_req = 3;                       /* the copy: at the next tick (sv_take) */
	sv_look();
}
/* the slot emptied: its place for the parts, the table and as many pages as the kept memory holds behind ss */
static void sv_empty(void)
{
	u32 ms = sizeof(struct sv_slot) + sv_parts(), k = (((sv_res + sv_rlen) & ~0xFFFu) - (u32)ss - ms - 0x1000) / (0x1004 + 128);
	ss->magic = SV_SLOT; ss->version = SV_VER; ss->size = 0; ss->cap = k; ss->key = sb->key; ss->name = sb->name; ss->place = sb->place; ss->data = PG(ms + k * 4);
}
/* the baseline's pages and the slot, at the first tick after the takeover, whatever code it finds, but in a render: WHDLoad loads
 * VBR first, then swaps the system's low chip memory with the program's and starts it, all of it with the ticks held off (the run
 * list above is read before that, while exec's lists lie where ExecBase says). So the system's memory, in WHDLoad's buffer,
 * belongs to the baseline and not to the pages the program wrote: a state loaded into a later run leaves that run's own there.
 * What the program writes before the copy is in the baseline and in no state: hence no tick later than the first. Its M bits are
 * taken before the copy, so what a tick in it writes (the copper's blits, a drive) goes into every state. */
static void sv_first(void)
{
	u32 b = (u32)sb, e = sv_e, cs = chip_mask + 2, nr = sb->runs, np = sb->pages, mb = sb->data, ms, d, i, k, n, s, *zm;
	struct sv_run *r = sb->run;
	ms = sizeof(struct sv_slot) + sv_parts();
	/* M bits taken (the collector notes them for the other users), then the copy */
	for (i = 0; i < nr; i++) (void)mb_take(MBU_SAV, r[i].lo, r[i].lo + (r[i].n << 12), 0);
	if (cs < 0x00200000u) (void)mb_take(MBU_SAV, cs, 0x00200000u, 0);        /* chip RAM's mirrors */
	zm = (u32 *)(b + sb->zero);
	sv_give();                                       /* what the takeover took at IPL 7 */
	sv_open();
	for (i = n = d = 0; i < nr; i++)
		for (k = 0; k < r[i].n; k++, n++) {
			s = b + mb + (d << 12) + 0x1000;
			if (sv_kept && s > (u32)sv_kept) sv_lose("no room below it");
			if (s > e - SV_SLACK - ms - 0x2000) { sv_shut(); sv_tk = 2; sv_end_(); puts_("[sav] no room for save states: "); dec_(np); puts_(" pages\n"); return; }
			if (sv_page(b + mb + (d << 12), r[i].lo + (k << 12))) d++;
			else zm[n >> 5] |= 1u << (n & 31);
		}
	sb->copied = d; sb->size = mb + (d << 12);
	/* the slot: the rest */
	s = sv_kept ? (u32)sv_kept : b + sb->size + SV_SLACK;
	ss = (struct sv_slot *)s;
	if (!sv_kept) {
		sv_empty(); ss->saves = 0;
	} else { (void)sv_each(2); ss->size -= ss->n * 128; }
	sv_shut();
	sv_e = 0;
	puts_("[sav] baseline: "); dec_(np); puts_(" pages in "); dec_(nr); puts_(" runs, "); dec_(d); puts_(" copied, at $");
	hex(b, 8); puts_(", slot $"); hex(s, 8); puts_(" for "); dec_(ss->cap); puts_(sv_kept ? " pages, with the last run's state\n" : " pages\n");
	puts_("[sav] its key: WHDLoad at $"); hex(sv_whd[0], 8); puts_(", the Slave at $"); hex(sv_whd[1], 8); puts_("\n");
}

/* FSAVE, the registers when the frame is not null, FRESTORE of the same frame (M68040 UM 9.3: FSAVE then FMOVEM, a
 * context switch's order): the FPU as it was. f: FPCR, FPSR, FPIAR, FP0-FP7 (12 bytes each), the frame (up to 100
 * bytes, the 68040's busy frame). chkops.py accepts FPU instructions here only (Makefile --allow sav_fpu:FPU). */
static __attribute__((noinline, noclone)) void sav_fpu(u32 *f)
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
/* the load: the FPU from f as sav_fpu left it; a null frame first (FRESTORE of it resets the FPU), so that nothing of
 * the program's going on is left when the registers come in. chkops.py: --allow sav_fpl:FPU */
static __attribute__((noinline, noclone)) void sav_fpl(const u32 *f)
{
	__asm__ volatile(
	"	clr.l	-(%%sp)\n"
	"	frestore	(%%sp)+\n"
	"	tst.b	108(%0)\n"
	"	beq.s	1f\n"
	"	fmovem.x	12(%0), %%fp0-%%fp7\n"
	"	fmovem.l	(%0), %%fpcr/%%fpsr/%%fpiar\n"
	"1:	frestore	108(%0)\n"
	:: "a"(f) : "memory", "cc");
}
/* the pages written since the takeover: into the baseline's bitmap, 1024 pages a take */
static void sv_marks(void)
{
	u32 *map = (u32 *)((u8 *)sb + sb->map), cs = chip_mask + 2, i, j, k, q, bm[32];
	for (k = j = 0; k < sb->runs; j += sb->run[k++].n)
		for (i = 0; i < sb->run[k].n; i += 1024) {
			u32 a = sb->run[k].lo + (i << 12), m = sb->run[k].n - i < 1024 ? sb->run[k].n - i : 1024;
			(void)mb_take(MBU_SAV, a, a + (m << 12), bm);
			for (q = 0; q < m; q++) if (bm[q >> 5] >> (q & 31) & 1) map[(j + i + q) >> 5] |= 1u << ((j + i + q) & 31);
		}
	/* page 0: the cartridge writes the guarded vectors through its alias $DFA000 (vbr.c vbr_low_w), whose descriptor
	 * takes the M bit, so it goes into every save */
	if ((j = sv_at(0)) != ~0u) map[j >> 5] |= 1u << (j & 31);
	for (i = cs; i < 0x00200000u; i += 1024 << 12) {  /* chip RAM's mirrors below 2 MB: their chip RAM page */
		u32 e2 = 0x00200000u - i < 1024 << 12 ? 0x00200000u : i + (1024 << 12);
		(void)mb_take(MBU_SAV, i, e2, bm);
		for (q = 0; q < (e2 - i) >> 12; q++)
			if (bm[q >> 5] >> (q & 31) & 1 && (j = sv_at((i + (q << 12)) % cs)) != ~0u) map[j >> 5] |= 1u << (j & 31);
	}
}
/* a part's header; its bytes */
static u32 *sv_part(u8 *p, u32 id, u32 flags, u32 n, u32 at)
{
	struct sv_part *h = (struct sv_part *)p;
	h->id = (u8)id; h->flags = (u8)flags; h->bytes = (u16)n; h->at = at;
	return (u32 *)(p + 8);
}
/* the parts' places in the slot (SV_VER 2): CPU, FPU, the custom cells, the CIAs, then the tables' parts */
#define PT_CPU 8u
#define PT_FPU (PT_CPU + 100 + 8)
#define PT_CUS (PT_FPU + 212 + 8)
#define PT_CIA (PT_CUS + 512 + 8)
#define PT_TAB (PT_CIA + 16 + 8 + 16)
/* the tables' parts, p the first one's header: into the slot or (load) back to where they live; their number */
static u32 sv_tables(u8 *p, int load)
{
	u32 k, i, n = 0;
	const struct sv_ent *e;
	for (k = 0; k < 6; k++)
		for (e = sv_tabs[k]; e->id; e++, n++) {
			u8 *q = e->flags & SVF_PTR ? *(u8 **)e->at : (u8 *)e->at;
			if (!load) sv_part(p, e->id, e->flags & SVF_LIVE, e->bytes, (u32)q);
			for (p += 8, i = 0; i < e->bytes; i++) if (load) q[i] = p[i]; else p[i] = q[i];
			for (; i & 3; i++) if (!load) p[i] = 0;
			p += i;
		}
	return n;
}
static void sv_save(u32 *r)
{
	u32 sp = r[19], sr = *(volatile u16 *)sp, i, k, j, n, *c;
	u8 *p = (u8 *)ss + sizeof(struct sv_slot);
	sv_empty();                                      /* no whole state until this one is */
	ss->parts = p - (u8 *)ss;
	c = sv_part(p, 0x01, 0, 100, 0);                 /* CPU */
	c[0] = r[15]; c[1] = r[16];
	for (i = 2; i < 8; i++) c[i] = r[i];
	c[8] = r[17]; c[9] = r[18];
	for (i = 10; i < 15; i++) c[i] = r[i];
	__asm__ volatile("move.l %%usp, %0" : "=a"(c[18]));
	c[19] = sp + 8;
	__asm__ volatile("movec %%msp, %0" : "=d"(c[20]));
	c[15] = sr & 0x2000 ? c[19] : c[18];
	c[16] = sr << 16 | *(volatile u16 *)(sp + 6); c[17] = L32(sp + 2);
	c[21] = (u32)*bmc->vbr_amiga;                    /* VBR as the program sees it (vbr.c) */
	__asm__ volatile("movec %%cacr, %0" : "=d"(c[22]));
	__asm__ volatile("movec %%sfc, %0" : "=d"(c[23]));
	__asm__ volatile("movec %%dfc, %0" : "=d"(c[24]));
	c = sv_part(p + PT_FPU - 8, 0x02, 0, 212, 0);    /* FPU */
	for (i = 0; i < 53; i++) c[i] = 0;
	sav_fpu(c);
	if (spr_cqn) spr_late();                         /* CLXDAT whole (sprite.c "Collisions on demand") */
	c = sv_part(p + PT_CUS - 8, 0x10, SVF_LIVE, 512, (u32)cw);
	for (i = 0; i < 128; i++) c[i] = CRL(i * 4);
	sv_part(p + PT_CIA - 8, 0x11, SVF_LIVE, 16, (u32)ciaa_p);
	sv_part(p + PT_CIA + 16, 0x12, SVF_LIVE, 16, (u32)ciab_p);
	for (i = 0; i < 16; i++) { p[PT_CIA + i] = ciaa_p[i << 8]; p[PT_CIA + 24 + i] = ciab_p[i << 8]; }
	ss->nparts = 5 + sv_tables(p + PT_TAB, 0);
	ss->table = sizeof(struct sv_slot) + sv_parts();
	c = (u32 *)((u8 *)ss + ss->table);
	for (k = j = n = 0; k < sb->runs; k++)
		for (i = 0; i < sb->run[k].n; i++, j++) {
			u32 a = sb->run[k].lo + (i << 12);
			if (!MAP(j)) continue;
			if (n == ss->cap) { puts_("[sav] nothing saved: more pages written than the slot holds\n"); return; }
			c[n] = a;
			sv_copy((u32)ss + ss->data + (n << 12), a);
			n++;
			sv_look();
		}
	ss->n = n; ss->size = ss->data + (n << 12);
	ss->saves++; ss->ticks = ticks_c; ss->frames = frames_c;
	puts_("[sav] saved "); dec_(ss->saves); puts_(": "); dec_(n); puts_(" pages, "); dec_(ss->size); puts_(" bytes, PC $");
	hex(L32(sp + 2), 8); puts_("\n");
}
static void sv_load(u32 *r)
{
	u32 i, t, sp;
	u8 *p = (u8 *)ss + ss->parts;
	const u32 *c;
	const u16 *w;
	if (!ss->size) { puts_("[sav] nothing loaded: no state saved\n"); return; }
	t = sv_each(0);
	spr_cqn = 0; spr_late();                         /* lines kept for a CLXDAT that is not read any more, and what they had */
	for (w = (const u16 *)(p + PT_CUS), i = 0; i < 512; i += 2, w++)
		if ((i == 0x032 || i == 0x034) && *w != CR(i)) custom_write(i, *w);      /* SERPER, POTGO: the SCC's rate, the pad */
		else CW(i) = *w;
	for (i = 0; i < 16; i++) { ciaa_p[i << 8] = p[PT_CIA + i]; ciab_p[i << 8] = p[PT_CIA + 24 + i]; }
	sv_tables(p + PT_TAB, 1);
	__asm__ volatile("nop\n\tcpusha %%bc\n\tnop" ::: "memory");   /* code among the pages (the program's) and the parts (sv_m68k) */
	sav_follow();
	sav_fpl((const u32 *)(p + PT_FPU));
	c = (const u32 *)(p + PT_CPU);
	r[15] = c[0]; r[16] = c[1];
	for (i = 2; i < 8; i++) r[i] = c[i];
	r[17] = c[8]; r[18] = c[9];
	for (i = 10; i < 15; i++) r[i] = c[i];
	__asm__ volatile("move.l %0, %%usp" :: "a"(c[18]));
	__asm__ volatile("movec %0, %%msp" :: "d"(c[20]));
	__asm__ volatile("movec %0, %%cacr" :: "d"(c[22]));
	__asm__ volatile("movec %0, %%sfc" :: "d"(c[23]));
	__asm__ volatile("movec %0, %%dfc" :: "d"(c[24]));
	r[19] = sp = c[19] - 8;                          /* the tick's frame on the program's stack */
	*(volatile u16 *)sp = (u16)(c[16] >> 16); L32(sp + 2) = c[17]; *(volatile u16 *)(sp + 6) = (u16)c[16];
	r[0] = ~0u;                                      /* no interrupt of the program left behind: the next tick dispatches */
	sv_look();
	frames_c += sv_half * 0x8000 / 15692;      /* the wall clock alone: the load is no time of the program's */
	sv_half = 0; sv_t = 0;
	puts_("[sav] loaded "); dec_(ss->saves); puts_(": "); dec_(t); puts_(" pages, PC $"); hex(c[17], 8); puts_("\n");
}
/* The slot's file n, "State <n>" in the root folder of the Mac's boot disk (mkimage.py; docs/cartridge.md "Save
 * states"), by block without DOS: the RAM slot's bytes with the bits of sv_each behind its pages, as a run's end leaves
 * them. write: the slot into it, its first block without a size until the others are there; else the file into the slot.
 * 0 done, else why not. The file is found anew each time and only blocks inside its one extent are touched. */
static u32 sv_loc[2];                            /* its first block on the disk, its blocks (adffile.c fdf_state) */
static int sv_io(int write, u32 b, u32 n, u32 at)        /* blocks [b, b + n) of it from or to at; in sv_open */
{
	u32 k;
	int bad;
	for (; n; b += k, n -= k, at += k * 512) {
		k = n < 128 ? n : 128;
		sv_shut();                               /* a transfer in one piece, the ticks between two */
		bad = b + k > sv_loc[1] || scsi_raw(fdf_parts.hfs_id, write | 2, sv_loc[0] + b, k, (u8 *)at, 0);
		sv_open();
		if (bad) return -1;
	}
	return 0;
}
static const char *sv_file(u32 n, int write)
{
	static u8 nm[] = "\7State 0";
	const struct sv_slot *f;
	struct sv_slot h;
	u32 z, k, t, end = (sv_res + sv_rlen) & ~0xFFFu;
	const char *why;
	if (sv_tk != 1) return "not the run's first takeover";      /* the pages written before it are in no slot */
	nm[7] = (u8)('0' + n);
	sv_shut();
	if ((f = (const struct sv_slot *)fdf_state(nm, sv_loc))) for (k = 0; k < sizeof h; k += 4) L32((u32)&h + k) = L32((u32)f + k);
	sv_open();
	if (!f || h.magic != SV_SLOT) return "no such file in one piece, or the disk is in use";
	z = write ? ss->size + ss->n * 128 : h.size;
	if (!z) return "it is empty";
	if (!write && (why = sv_why(&h, 0))) return why;
	k = (z + 511) >> 9;
	if (k > sv_loc[1] || k * 512 > end - (u32)ss) return "too large";
	if (write) {
		(void)sv_each(1);
		ss->size = z; ss->sum = 0; ss->sum = -sv_sum((u32)ss, z);
		ss->size = 0; t = sv_io(1, 0, 1, (u32)ss);
		ss->size = z;
		if (t || sv_io(1, 1, k - 1, (u32)ss + 512) || sv_io(1, 0, 1, (u32)ss)) f = 0;
	} else {
		/* its pages' addresses first, to the end of the kept memory, so that a refused one leaves the slot as it was */
		if (h.table + h.n * 4 > z) return "read error";
		t = h.table >> 9; n = ((h.table + h.n * 4 + 511) >> 9) - t;
		end -= n * 512;
		if (end < (u32)ss + ss->size + ss->n * 128) ss->size = 0;
		if (sv_io(0, t, n, end)) return "read error";
		if ((why = sv_why(&h, (u32 *)(end + (h.table & 511))))) return why;
		if (sv_io(0, 0, k, (u32)ss) || sv_sum((u32)ss, z)) { ss->size = 0; return "read error"; }
		(void)sv_each(2);
	}
	ss->size -= ss->n * 128;
	return f ? 0 : "write error";
}
/* cart.S l6_handler, after the tick's work when sav_req is set: r d0-d7/a0-a6 at that point (d2-d7/a2-a6 the
 * program's, d0 the INTREQ bit to dispatch, or -1), then the program's d0, d1, a0, a1 and the interrupted sp, the frame
 * there (SR 0, PC 2, format/vector 6) */
static void sv_take(u32 *r)
{
	u32 sp = r[19], q, f;
	const char *why = 0;
	if (sv_n && t2_last != sv_l) {                   /* the first tick since: over a round, when it saw less than sv_start had */
		if ((u16)(sv_l - t2_last) < sv_t) sv_half += 2;
		sv_t = 0; sv_n = 0;
	}
	if (in_render) return;                           /* a tick in a render or in a stretch of this module's: the one it is in */
	if (!ss && !sv_e) { sav_req = 0; puts_("[sav] nothing saved: no WHDLoad takeover going on\n"); return; }
	if (sv_e) {
		if (sav_req == 3) sav_req = 0;
		sav_c2p();                                   /* a c2p site out of the program's code: the baseline has the original */
		sv_first();
		if (!sav_req) return;
	}
	if (L32(sp + 2) - MM_BLOCK < MM_KS - MM_BLOCK || L32(sp + 2) - (u32)sv_main < (u32)bm_mod_end - (u32)sv_main || sp - (u32)istack <= IST_SIZE || (*(volatile u16 *)(sp + 6) >> 12)) {
		if (++sv_wait < SV_WAIT) return;
		sav_req = 0; sv_wait = 0; puts_("[sav] nothing saved: no tick found the program running\n");
		return;
	}
	q = sav_req; f = q >> 4; q &= 1;
	sav_req = 0; sv_wait = 0;
	sv_t = 0; sv_half = 0;
	sv_look();
	bmc->blit_all();                                 /* no state holds a blit that runs: it is finished; one that waits for its DMA is part 0x2C */
	sav_c2p();                                       /* the state too */
	sv_marks();
	if (q) { sv_save(r); sv_give(); }
	if (f && (!q || ss->size)) {
		sv_open();
		why = sv_file(f, (int)q);
		sv_shut();
		sv_t = 0;
		puts_("[sav] file "); dec_(f); puts_(why ? q ? " not saved: " : " not loaded: " : q ? " saved" : " read"); puts_(why ? why : ""); puts_("\n");
	}
	if (!q && !why) sv_load(r);
}

static const struct sav_ops ops = { sv_hold, sv_drop, sv_start, sv_end, sv_take };
/* the module's entry (cart/bootmenu/bm_stub.c sav_load) */
__attribute__((section(".text.entry"))) const struct sav_ops *sv_main(const struct bm_calls *calls)
{
	bmc = calls;
	return &ops;
}
