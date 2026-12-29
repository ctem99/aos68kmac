/* Reserved report files on the HFS partition of the boot disk (mkimage.py writes them and their
 * table; docs/diagnostics.md "Machine reports"). Each file is contiguous and keeps its size: the writers
 * (stage 2 through the Mac ROM File Manager, the Kickstart extension and HWProbe through SCSI block
 * writes) never change its length, so its blocks stay where the table says.
 *
 * Table block: the block before the boot settings block (bootcfg.h; LBA = settings LBA - 1, in the
 * AOS31_Payload partition). Longs, big-endian: [0] RPT_MAGIC, [1] version (RPT_VERSION), [2] number of
 * files (at most RPT_MAXF), [3] flags (RPT_F_*), [4] first block of the HFS partition, [5] its block
 * count, [6] first block of the scratch area (in the AOS31_Payload partition; 0 = none), [7] its block
 * count, [8] the header's length in bytes (the first entry's offset), [9] an entry's length in bytes;
 * from byte [8] one entry per file, [9] bytes apart, each starting with a struct rpt_ent;
 * [127] ~(sum of longs [0..126]). Version 1 (images built before version 2) had no [8] and [9]: its
 * entries are 48 bytes from byte 32 (reports.py reads it; the other readers take it as no table).
 * Later versions: a version keeps every field of the earlier ones at its place and with its meaning
 * and adds only at the end of the header or of an entry, saying so in [8] and [9]; a reader takes
 * any version from 2 up, reads the fields it knows and skips the rest by [8] and [9] (RPT_TAB_OK).
 * Version 3 adds to the header: [10] first block of "Fault report.txt" (the one report file for testers, reportfile.h:
 * Mac text, padded like the others; no entry of its own, as the block holds no tenth), [11] its block count, [12][13] the
 * build's sum (mkimage.py build_sum: the compiled parts, whatever the Kickstart), [14] first block of the payload.
 * Text files: Mac text (CR line ends, type TEXT, creator ttxt); a slotted file holds "slots" equal
 * parts, each padded with spaces and ended with CR; a dump file (.bin) holds binary records
 * (docs/diagnostics.md "Machine reports" gives their layouts) after a header of longs: [0] magic
 * ('MPRF', 'CRSD' or 'DIAG'), [1] version (RPT_BIN_VERSION), [2] bytes used, [3] the header's length
 * in bytes (the first record's offset; version 1: none, 16). Records: tag (4 bytes), length (4 bytes),
 * data padded to a long; 'END ' ends; a reader skips a record whose tag it does not know by its length,
 * and a header tail it does not know by [3]. */
#ifndef REPORT_H
#define REPORT_H
#define RPT_MAGIC   0x52505454          /* 'RPTT' */
#define RPT_VERSION 3
#define RPT_HEAD    40              /* the header's length ([8]) a reader needs: version 2's */
#define RPT_HEAD3   60              /* version 3's */
#define RPT_FAULT   10
#define RPT_BUILD   12
#define RPT_PAYLOAD 14
#define RPT_ENTLEN  48              /* version 2: an entry's length ([9]) */
#define RPT_MAXF    9               /* 60 + 9 * 48 bytes: the table block (508 bytes before the sum) holds no more */
#define RPT_F_PROFILE_ALWAYS 1          /* Mac profile at every Mac startup, not only with P held */
#define RPT_F_CHECK_ONCE     2          /* Full Check: Mac part at the next Mac startup; stage 2 clears it */
enum { RK_PROFILE = 1, RK_PROFILE_BIN, RK_CRASH, RK_CRASH_BIN, RK_DIAG, RK_DIAG_BIN, RK_SNAPSHOT, RK_CHECK, RK_HWTEST };
struct rpt_ent { u32 lba, blocks, slots, kind; char name[32]; };       /* 48 bytes */
/* a table of version 2 or later whose header and entries fit the block, with the lengths this reader
 * needs (magic and sum checked by the caller); entry i of such a table */
#define RPT_TAB_OK(tab) ((tab)[1] >= 2 && (tab)[8] >= RPT_HEAD && (tab)[9] >= RPT_ENTLEN && ((tab)[8] | (tab)[9]) < 512 \
                         && (tab)[2] <= RPT_MAXF && (tab)[8] + (tab)[2] * (tab)[9] <= 508)
#define RPT_ENT(tab, i) ((struct rpt_ent *)((u8 *)(tab) + (tab)[8] + (tab)[9] * (i)))
/* the file of that kind in a report table whose magic and sum were checked: a table of version 2 or later
 * (RPT_TAB_OK; the fields this build knows, the rest skipped by the lengths [8] and [9]), else 0. The
 * cartridge's crash.c and the menu module's diagrun.c */
static inline struct rpt_ent *rpt_entry(const u32 *t, u32 kind)
{
	const u8 *p = (const u8 *)t + t[8];
	u32 i;
	if (!RPT_TAB_OK(t)) return 0;
	for (i = 0; i < t[2]; i++, p += t[9]) if (((const struct rpt_ent *)p)->kind == kind) return (struct rpt_ent *)p;
	return 0;
}
#define RPT_BIN_VERSION 2               /* .bin header: [3] the header's length from version 2 */
#define RPT_BIN_HEAD    16              /* version 2: the .bin header's length ([3]) */
#define RPT_CRASH_SLOTS 8               /* Crash report.txt / .bin: 8 slots of 8 KB each */
#define RPT_SLOT_BYTES  8192
#define RPT_CHECK_SLOTS 2               /* Full check.txt: slot 0 Mac part (stage 2, hwtest/), slot 1 AmigaOS part (HWProbe VALIDATE) */
/* the scratch area (table [6], [7]): written only by the write tests of HWProbe VALIDATE WRITE and the
 * hardware test, never by anything else */
#define RPT_SCRATCH_BLOCKS 1024
#endif
