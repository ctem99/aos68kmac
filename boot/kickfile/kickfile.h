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
struct kf_state {
	unsigned int  magic;
	char          loaded[DRV_KICK];     /* the file whose Kickstart runs; "" = the built-in one */
	char          failed[DRV_KICK];     /* the file not started */
	unsigned char fail, shown;          /* 1: failed and why hold a refusal; 1: its message has been on the screen */
	char          why[KF_WHY];
	unsigned short ver, rev;            /* the built-in Kickstart's version, while a file runs */
};
#define KFSTATE ((struct kf_state *)KF_ADDR)

struct kf_file {                            /* one file of the drawer */
	char           name[DRV_KICK];
	unsigned int   size;
	unsigned short ver, rev;            /* read from the file; $FFFF: none there */
};
enum { KF_LIST,                             /* the drawer's files into list (max entries), by name; the number, -1 and why */
       KF_CHECK,                            /* 0 and why: name would not start */
       KF_START,                            /* the Kickstart name ("" the built-in one) put in place and started: does not
                                             * return. Refused: noted in the state, the built-in one put back if a file runs */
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
#endif
