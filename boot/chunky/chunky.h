/* Between the cartridge and the Chunky module (chunky/chunky.c, docs/cartridge.md "Chip set Chunky"): what the module's entry
 * returns. The cartridge calls wr and render only while the chip set Chunky is presented (cart/vecs.c chip_live). */
#ifndef CHUNKY_H
#define CHUNKY_H
struct sv_ent;
struct sg_ops {
	void (*wr)(unsigned int off, unsigned int v);   /* a word written to $DFF200-$DFFFFF (off from $DFF000) */
	/* a frame, on the h Mac rows from the top: 0: no chunky plane is shown; else bit 0, bit 1: every row was
	 * written, those below h as well, and from bit 8 on the border's pixel */
	unsigned int (*render)(unsigned int h);
	void (*on)(int on);                             /* the chip set Chunky comes or goes (supervisor mode) */
	const struct sv_ent *sv;                        /* its part of a save state (cart/sav.c) */
};
#endif
