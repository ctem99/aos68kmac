/* The SCSI Manager. The Mac OS gets its disks from the disk driver (disk.c); on the bus itself no device answers. */
#include "macprog.h"
/* SCSIDispatch (Inside Macintosh: Devices, "SCSI Manager Reference"): on the stack the return address, the selector, the arguments, the
 * place of the result (a word) */
void scsi_gate(struct gate *g)
{
	static const u8 args[] = { 0, 0, 2, 6, 12, 4, 4, 0, 4, 4, 0, 2, 4, 2, 0 };
	u32 sp = g->r[15], sel = MW(sp + 4), n = sel < 15 ? args[sel] : 0;
	g->pc = ML(sp);
	g->r[15] = sp + 6 + n;
	MW(g->r[15]) = sel == 0 || sel == 1 || sel == 10 || sel == 14 ? 0 : 2;       /* scCommErr: no device answers */
}
