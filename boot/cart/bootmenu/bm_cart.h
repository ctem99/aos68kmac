/* The extension's names for the cartridge sources built into the menu module (cart/diagrun.c,
 * cart/floppy/adfsearch.c; Makefile BMCOBJ): each reaches the extension through the stub's call table
 * (bm_calls.h, version 7), which bootmenu.c's bm_main keeps in bmc. Included after vecs.h. */
#ifndef BM_CART_H
#define BM_CART_H
#include "bm_calls.h"
extern const struct bm_calls *bmc;
#define frames_c      (*bmc->frames_c)
#define ticks_c       (*bmc->ticks_c)
#define adb_sr_c      (*bmc->adb_sr_c)
#define blog_pos      (*bmc->blog_pos)
#define blog_buf      (bmc->blog_buf)
#define dx_tab        (*(const struct dx_tab *)bmc->dx_tab)
#define vecs_ram_addr(a)                    bmc->vecs_ram_addr(a)
#define scsi_diag(i, c, cl, b, l, s)        bmc->scsi_diag(i, c, cl, b, l, s)
#define fd_insert_from(u, f, n, a, w, s, i) bmc->fd_insert_from(u, f, n, a, w, s, i)
#define fd_set_place(u, p)                  bmc->fd_set_place(u, p)
#ifndef RELEASE
#define puts_(s)      bmc->puts(s)
#define dec_(v)       bmc->dec(v)
#endif
/* an exec call (cart.S lvo_call): d0, d1, a0, a1 */
static inline u32 bm_ex(s32 lvo, u32 d0, u32 d1, u32 a0, u32 a1)
{
	u32 r[6];
	r[0] = d0; r[1] = d1; r[2] = a0; r[3] = a1; r[4] = r[5] = 0;
	return bmc->lvo_call(*(u32 *)4, lvo, r);
}
#endif
