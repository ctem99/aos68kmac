/* Which Mac OS: the ROM and the volumes. Now: the machine's own ROM where this port has it, the units named in the command. */
#include "macprog.h"
u32 rom_from = ROM_AT;
static const char *find_open(const struct args *a)
{
	u32 v;
	for (v = 0; v < VOLS; v++) vols[v].unit = NO_UNIT, vols[v].file = 0;
	vols[0].unit = a->unit; if (a->unit2) vols[1].unit = a->unit2;
	return 0;
}
const struct part find_part = { find_open, 0, 0, 0 };
