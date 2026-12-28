/* Which picture the Mac's screen shows, the board's (Picasso96) or the chips' (docs/p96.md "Two pictures on one
 * screen"): between Mac.card, which changes it, and the chips' module, which asks for it when a program gives the
 * copper a list of its own while rtg.library's screen is in front (chips/chips.c rf_look). Shared by both; header
 * only, u32 from the includer. RTGINFO[6] is 1 while the board's picture is shown, else 0. */
#ifndef FRONT_H
#define FRONT_H
#define RF_SLOT 20                       /* RTGINFO index ($00F7F150): Mac.card's block; 0: none (cart/vecs.c sets it to 0 at each start) */
#define RF_PTE  21                       /* RTGINFO index ($00F7F154): cart/chip.c rtg_pte, the slot of a page's descriptor */
#define RF_WIN  22                       /* RTGINFO index ($00F7F158): where Mac.card sees its board memory (memmap.h MM_P96_WIN;
                                          * with 24-bit addressing the video RAM's own address); 0: nowhere */
#define RF_MAGIC 0x52465254u             /* 'RFRT' */
struct rfront {
	u32 magic;
	u32 (*front)(u32 board);             /* at interrupt level: 1 the board's picture, 0 the chips'; returns 0 when Mac.card is at work itself */
	u32 gfx;                             /* GfxBase, 0: not open */
	volatile u32 over;                   /* the chips' picture is shown though rtg.library's screen is in front */
	volatile u32 other;                  /* rtg.library has brought another screen to the front since */
	volatile u32 n;                      /* one more at each switch: two can come between two renders */
};
#endif
