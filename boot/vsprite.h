/* The virtual hardware sprite of Mac.card (analysis/possibilities.md CN5; docs/p96.md "Pointer"): with the
 * Picasso96 board memory in system RAM (docs/p96.md "Picasso96 Memory") Mac.card declares a hardware sprite
 * (BIF_HARDWARESPRITE), and rtg.library 40.3945 then draws no pointer into the bitmap: it calls SetSprite,
 * SetSpritePosition, SetSpriteImage and SetSpriteColor instead (p96/card.c spr_op). Mac.card keeps the pointer
 * here, the image already in the screen's pixel format; the cartridge (cart/chip.c rtg_shadow, vs_take, vs_update) draws it
 * into the video RAM after its page copies and puts the rectangle it leaves back from the bitmap. Shared by both;
 * header only, u8, u16, u32 and s16 from the includer.
 * Mac.card writes in task context, the cartridge reads in the VIA1 tick, which can come between two of Mac.card's
 * writes but never the other way round: Mac.card makes seq odd before it changes the fields and even after, and
 * the cartridge takes the fields only while seq is even. An image goes into the buffer the fields do not name
 * (1 - buf) before buf names it. */
#ifndef VSPRITE_H
#define VSPRITE_H
#define VS_SLOT 17                       /* RTGINFO index ($00F7F144): the block's address; 0: no sprite (cart/vecs.c
                                          * sets it to 0 at each start) */
#define VS_CLUT 18                       /* RTGINFO index ($00F7F148): Mac.card's bi->CLUT (256 x red, green, blue bytes) with
                                          * the board memory in system RAM, for the status overlay on an RTG screen
                                          * (cart/vecs.c ovl_rtg); 0: none (cart/vecs.c sets it to 0 at each start) */
#define VS_W 32                          /* pixels a row at most (a mask long) */
#define VS_H 64                          /* rows at most */
#define VS_ROW (VS_W * 4)                /* bytes a row in pix */
struct vspr {
	volatile u32 seq;                    /* odd while Mac.card changes the fields below */
	volatile u32 gen;                    /* one more at each change of the fields */
	volatile s16 x, y;                   /* the image's top left pixel on the screen shown; may lie outside it */
	volatile u16 w, h;                   /* the image's size in pixels */
	volatile u16 on, buf;                /* shown; the image buffer (0, 1) */
	u32 mask[2][VS_H];                   /* a long a row: bit 31 the leftmost pixel, set where the pointer is */
	u8 pix[2][VS_H * VS_ROW];            /* the pixels of a row from its start, in the screen's format */
};
#endif
