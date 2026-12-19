/* the Mac displays' monitor driver (macchipset.c) and what opens its modes (bench/montest.c, bench/hwprobe/speed.c;
 * install.py and tests/run.py read the numbers) */
#ifndef MACCHIPSET_H
#define MACCHIPSET_H
#include "../p96/macmodes.h"
/* the monitors' numbers: 3.1 has 1 to 10, its sources two more (motivator.h 11, motivatim.h 12); 'M' here, as Picasso96
 * takes 'P' ($50001000, p96/install.py). One number per size: $4D01 and up in the order of mac_modes, $4D00 a Mac
 * display of another size */
#define MC_MONITOR_NUM  0x4D00
#define MC_MODE_KEY     0x9024                   /* 35 ns, not interlaced: the key of VGAPRODUCT_KEY ($39024, modeid.h) */
#define MC_HAM_KEY      0x9824                   /* with HAM: VGAPRODUCTHAM_KEY's ($39824) */
#define MC_ID(i, key)   ((unsigned int)(MC_MONITOR_NUM + 1 + (i)) << 16 | (key))      /* i: the size in mac_modes, or -1 */
#define MC_MODE_PREFIX  "MacChipset:"            /* then the size: "MacChipset:640x480", "MacChipset:640x480 HAM" */
#define MC_MONITOR_NAME "macchipset"             /* then the size: "macchipset640x480.monitor" */
/* the size's place in mac_modes, or -1 */
static inline int mc_size(unsigned int w, unsigned int h)
{
	int i;
	for (i = MAC_MODES - 1; i >= 0 && (mac_modes[i].w != w || mac_modes[i].h != h); i--) ;
	return i;
}
#endif
