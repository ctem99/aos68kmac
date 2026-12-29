/* Save states under WHDLoad: what the cartridge keeps of them (docs/cartridge.md "Save states"). The rest is a module of
 * the boot disk (savestate/savestate.c), loaded into fast RAM at the first start of WHDLoad (sav_hold) and kept until the
 * next cold start; here are its calls, under the names the callers use, and what is there without it: the key's
 * request, the exec memory of the cartridge's own that no state holds, the tables of the chips' state. Without the
 * module (none on the boot disk, no room in fast RAM) programs run as ever and a save says so. */
#include "vecs.h"
#include "../savestate/savestate.h"
#include "../cd32/akiko.h"
#include "floppy/fd.h"

volatile u8 sav_req;                    /* adb.c: 1 the save key, 2 the load key, + 16 * n with file slot n; 3 the baseline's copy (savestate.c sv_first); cart.S l6_handler: at this tick */
/* Exec memory of the port's own: start, end. Every module loaded from the boot disk (bm_stub.c load), the renderer's tables
 * (vecs.c exec_alloc), what a module takes for itself. In no save state, and no program's: the searches in a
 * program's code leave it out (vecs.c vecs_prog_ram) */
#define OWN_N 32
u32 own[2 * OWN_N];
u8 own_n;
COLD void own_add(u32 lo, u32 size)
{
	if (!lo) return;
	if (own_n == OWN_N) { logf_("[own] no room in the list: $\010, \017 bytes\n", lo, size); return; }
	own[2 * own_n + 1] = lo + size;
	own[2 * own_n] = lo;
	__asm__ volatile("" ::: "memory");          /* the count last: a tick may read the list */
	own_n++;
}
COLD void own_del(u32 lo)
{
	u32 i;
	for (i = 0; i < own_n; i++) if (own[2 * i] == lo) { own[2 * i] = own[2 * own_n - 2]; own[2 * i + 1] = own[2 * own_n - 1]; __asm__ volatile("" ::: "memory"); own_n--; }
}

_Static_assert(__builtin_offsetof(struct blt, n) - __builtin_offsetof(struct blt, hw) == 8, "part 0x2C: a blit that waits for its DMA");
/* the parts of the custom chips' state kept outside the cells (chip.c, as globals) */
static const struct sv_ent sv_chip[] = {
	{ 0x20, 0, 2, &intena }, { 0x21, SVF_LIVE, 2, &intreq }, { 0x22, 0, 2, &dmacon }, { 0x23, 0, 2, &adkcon },
	{ 0x24, 0, sizeof aga_pal, aga_pal }, { 0x25, 0, sizeof chip_set, &chip_set }, { 0x26, 0, 1, &spr_arm },
	/* the floppy drives: the disk hardware, each drive's motor, head and /CHNG; the disks in them stay those of now */
	{ 0x27, SVF_LIVE, __builtin_offsetof(struct fdhw, dirty_m), &fd_hw },
	{ 0x28, 0, 4, &fd[0].motor }, { 0x29, 0, 4, &fd[1].motor }, { 0x2A, 0, 4, &fd[2].motor }, { 0x2B, 0, 4, &fd[3].motor },
	{ 0x2C, 0, 12, &blt.hw }, { 0 }
};
/* the fourth and fifth: Akiko's and Chunky's (bm_stub.c cs_load), empty without their modules */
static const struct sv_ent sv_none = { 0 };
const struct sv_ent *sv_tabs[6] = { sv_chip, sv_vecs, sv_paula, &sv_none, &sv_none, sv_m68k };

static const struct sav_ops *so;        /* the module, or 0 */
const struct sav_ops *sav_load(void);   /* bm_stub.c: the module loaded, or 0 */
/* vbr.c, task context: WHDLoad starts, its task */
COLD void sav_hold(u32 task) { if (so || (so = sav_load())) so->hold(task); }
/* vbr.c, task context: a task ends */
COLD void sav_drop(u32 task) { if (so) so->drop(task); }
/* vbr.c virt_on: the takeover; virt_off: the return */
COLD void sav_base(u32 anchor) { if (so) so->base(anchor); }
COLD void sav_end(void) { if (so) so->end(); }
/* cart.S l6_handler, after the tick's work when sav_req is set */
COLD void sav_take(u32 *r)
{
	if (ak) ak->on((chip_set & ~1) == 2);           /* a state loaded may hold Akiko at work (cd32/akiko.c ak_tick) */
	rnd_drop();                                     /* no state holds a render under way (vecs.c): the next one draws the frame whole */
	if (so) { so->take(r); return; }
	sav_req = 0;
	puts_("[sav] nothing saved: the save module is not loaded (WHDLoad's start loads it from the boot disk)\n");
}
