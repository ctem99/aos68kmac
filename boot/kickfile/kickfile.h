/* The Kickstart file module (kickfile.c; bm_calls.h BMOD_KICK): what its callers, the Early Startup Control
 * (cart/bootmenu/bootmenu.c) and the drives module (drives/drives.c), pass to it, and the state it keeps in the handoff
 * page. The choice itself is part of the drives record (drives.h). Plain C types. */
#ifndef KICKFILE_H
#define KICKFILE_H
#include "../drives.h"

/* The state (KF_ADDR, a free part of the handoff page: zeroed at a Mac startup, kept across ColdReboot): the Kickstart
 * in RAM, and the last choice that did not start with the reason. A record without the magic is an empty one: the
 * built-in Kickstart, nothing refused. */
#define KF_ADDR  0x00F7F788
#define KF_MAGIC 0x4B46494C                 /* 'KFIL' */
#define KF_WHY   46
#define KF_NAME  31                         /* a file name of 30 characters and its 0 */
struct kf_state {
	unsigned int  magic;
	char          loaded[KF_NAME];      /* the file whose Kickstart runs; "" = the built-in one */
	unsigned char ver;                  /* the built-in Kickstart's version, while a file runs */
	char          failed[KF_NAME];      /* the file not started */
	unsigned char tries;                /* starts of the loaded Kickstart one shortly after the other (drives/drives.c) */
	unsigned char fail, shown;          /* 1: failed and why hold a refusal; 1: its message has been on the screen */
	char          why[KF_WHY];
	unsigned short rev, time;           /* of ver; tries: the Mac's clock at the last one, seconds, low word */
};
typedef char kf_state_fits[KF_ADDR + sizeof(struct kf_state) <= 0x00F7F800 ? 1 : -1];
#define KFSTATE ((struct kf_state *)KF_ADDR)
#define KF_QUICK 30                         /* seconds between two starts that count as one shortly after the other */
#define KF_TRIES 4                          /* so many: the loaded Kickstart does not come up */

struct kf_file {                            /* one file of the drawer */
	char           name[DRV_KICK];
	unsigned int   size;
	unsigned short ver, rev;            /* read from the file; $FFFF: none there */
};
enum { KF_LIST,                             /* the drawer's files into list (max entries), by name; the number, -1 and why */
       KF_CHECK,                            /* 0 and why: name would not start */
       KF_START,                            /* the Kickstart name ("" the built-in one) put in place and started: does not
                                             * return. Refused: noted in the state, the built-in one put back if a file runs */
       KF_BACK,                             /* the Kickstart that runs, of the file name, does not come up: noted as refused, the
                                             * built-in one started */
       KF_SHOW };                           /* the message of the refusal in the state on the screen */
struct kf_req {
	int             op;
	const char     *name;
	struct kf_file *list;
	int             max;
	char            why[KF_WHY];
};
/* the module's entry: int kf_main(const struct bm_calls *, struct kf_req *) */
static __attribute__((unused)) int kf_same(const char *a, const char *b)      /* AmigaDOS names: ASCII case folded */
{
	for (;; a++, b++) {
		unsigned char x = (unsigned char)*a, y = (unsigned char)*b;
		if (x >= 'a' && x <= 'z') x -= 32;
		if (y >= 'a' && y <= 'z') y -= 32;
		if (x != y) return 0;
		if (!x) return 1;
	}
}
/* the file chosen in the drives record, "" = the built-in Kickstart */
static __attribute__((unused)) const char *kf_choice(const struct drv_rec *r) { return r->flags & DRVF_KICK ? r->kick : ""; }
/* DRVF_TRY in the saved record on the boot disk set (the module, before it starts the file name that is saved there) or cleared
 * (the drives module, once a start came that far); b: a block's memory. A Mac startup that finds it set does not try the file
 * again (drives/drives.c Kickstart): a Kickstart that stops or restarts before the disks are there is started once only */
#define kf_mark(t, b, name, set) do { \
	struct drv_rec *_r = (struct drv_rec *)(b); \
	unsigned int _at = (t)->hwinfo[23] - DRV_BLOCK; \
	if (!(t)->disk_io(0, _at, 1, _r) && drv_valid(_r) && (!(_r->flags & DRVF_TRY)) == (set) && kf_same(kf_choice(_r), name)) { \
		_r->flags ^= DRVF_TRY; \
		_r->sum = drv_sum(_r); \
		(t)->disk_io(1, _at, 1, _r); \
	} \
} while (0)
#endif
