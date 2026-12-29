/* The one report file for testers (reportfile.c; docs/diagnostics.md "Fault report"). */
#ifndef REPORTFILE_H
#define REPORTFILE_H
#define RF_BYTES 131072                 /* the file: at most (reportfile.txt "size") */
#define RF_WORK  (8192 + 4 * 512)       /* struct rf work */
struct rf {
	int  (*read)(unsigned int lba, unsigned int n, void *buf);     /* n blocks of the startup disk: 0 done */
	unsigned int cfg;                       /* block of the boot settings (HWINFO[23]) */
	char *text;                             /* RF_BYTES bytes: the file, LF line ends */
	void *work;                             /* RF_WORK bytes, long-aligned */
	/* results */
	unsigned int n;                         /* bytes of the file */
	unsigned int lba, blocks;               /* "Fault report.txt" on the HFS partition; 0 on a disk made without it */
};
int rf_make(struct rf *r);                  /* 0 made, -1 no report table */
#endif
