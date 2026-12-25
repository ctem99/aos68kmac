/* Between the cartridge and the save states' module (savestate/savestate.c, docs/cartridge.md "Save states"): what the
 * module's entry returns. The cartridge calls it from cart/sav.c, where each function's caller stands. */
#ifndef SAVESTATE_H
#define SAVESTATE_H
struct sav_ops {
	void (*hold)(unsigned int task);                /* WHDLoad starts, its task: the memory for the states taken */
	void (*drop)(unsigned int task);                /* a task ends: given back when it was taken for it */
	void (*base)(unsigned int anchor);              /* the takeover; an address in the code that set VBR 0 */
	void (*end)(void);                              /* the return */
	void (*take)(unsigned int *r);                  /* a tick with sav_req set (cart/cart.S .Lsav has r) */
};
#endif
