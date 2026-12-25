/* Between the cartridge and the Akiko module (cd32/akiko.c, docs/cartridge.md "Chip set CD32"): what the module's entry
 * returns. The cartridge calls it only while the chip set AGA or CD32 is presented (cart/vecs.c chip_live). */
#ifndef AKIKO_H
#define AKIKO_H
#define AK_PAGE 0x00B80000u
#define AK_NVNAME ((const unsigned char *)"\012CD32 NVRAM")     /* mkimage.py: the NVRAM's file in the Mac boot disk's root folder (length, name) */
struct sv_ent;
struct ak_ops {
	/* an access fault on Akiko's page, before anything else looks at it (cart.S acc_fault): r d2-d7/a2-a6, d0, d1,
	 * a0, a1 as the program has them (written back); 1: done, 0: on to acc_fault_c */
	int  (*acc)(unsigned int *r, unsigned int frame);
	void (*traced)(int drop);                       /* an instruction let through is done (chip.c void_tr); drop: it was given up */
	void (*on)(int on);                             /* the chip set AGA or CD32 comes or goes (supervisor mode) */
	int  (*tick)(void);                             /* every VIA1 tick; 1: Akiko's interrupt (INT2) is up */
	const struct sv_ent *sv;                        /* its part of a save state (cart/sav.c) */
};
#endif
