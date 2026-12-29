/* Partition units of macscsi.device (cart/scsi.c part_unit; docs/devices.md "Partition units"): a unit that shows
 * some blocks of a drive as a disk of its own, its block 0 the first of them. The FastFileSystem's byte offsets have
 * 32 bits (Kickstart 3.1, fs/disk.asm), so a partition that reaches past the drive's first 4 GB is mounted on such a
 * unit, from cylinder 0 on. Unit numbers: n x 100 + the drive's SCSI ID, n from 1 on. */
#ifndef PARTUNIT_H
#define PARTUNIT_H

#define PU_FIRST   100          /* the lowest number of a partition unit */
#define PU_DRIVE(unit) ((unit) % 100)
#define PU_PAST(start, count) ((start) + (count) > 0x800000)   /* 512-byte blocks: ends past 4 GB */

/* commands of macscsi.device alone (struct IOStdReq), in 512-byte blocks */
#define PU_MAKE    0x8001       /* to a drive's unit (0-6): the unit of the io_Length blocks from block io_Offset on; its number in io_Actual */
#define PU_PLACE   0x8002       /* to a partition unit: its first block on the drive in io_Actual, its blocks in io_Length */

#endif
