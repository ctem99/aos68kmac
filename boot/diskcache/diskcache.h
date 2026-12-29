/* The disk cache's module (diskcache.c) and macscsi.device (cart/scsi.c): what each takes from the other. */
#ifndef DISKCACHE_H
#define DISKCACHE_H
/* counters and switch, scsi.c dcache[] (cart/diag.h D_DCACHE) */
enum {
	DC_ON,        /* 1 on, 0 off: off, the memory goes back at the next read or write; written through the diagnostic table */
	DC_BYTES,     /* memory held */
	DC_READS,     /* reads asked for */
	DC_HITS,      /* of them served without a command */
	DC_CMDS,      /* reads sent to a drive */
	DC_AHEAD,     /* blocks read ahead, in 512 bytes */
	DC_GIVEN,     /* times the memory was given back */
	DC_DROPS,     /* times a drive's blocks were dropped as a whole */
	DC_N
};
struct dc_cart {
	/* scsi.c rw_bus: n blocks of a drive from block l on by READ or WRITE commands; 0 or an io_Error; bytes moved added to *act */
	int  (*bus)(void *u, int write, unsigned int l, unsigned int n, unsigned char *buf, unsigned int *act);
	volatile unsigned char *stale;     /* per SCSI ID: set, the blocks kept of that drive are no longer the medium's */
	volatile unsigned int  *cnt;       /* dcache[] */
};
/* what the module's entry returns: reads and writes of a drive's blocks. id its SCSI ID, shift log2 of its block's bytes,
 * total its blocks (0: not known); the rest and the result as for bus */
typedef int (*dc_rw_t)(void *u, unsigned int id, int write, unsigned int l, unsigned int n, unsigned char *buf, unsigned int *act,
                       unsigned int shift, unsigned int total);
#endif
