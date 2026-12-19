/* Filesystem handler for the shared folder of a BlueSCSI: declarations shared by the card side (card.c: the
 * Toolbox commands, the objects and the files' contents) and the AmigaDOS packet side (handler.c) */
#ifndef TBFS_H
#define TBFS_H
#include "../macfs/macfs.h"        /* number types, E_ codes, ci_eq, sys_log */

#define T_PATH   64                /* MAX_FILE_PATH of the firmware: a path has at most 63 characters */
#define T_NAME   32                /* characters of a name in a listing (MAX_MAC_PATH) */
#define T_LIST   100               /* objects in a listing (MAX_FILE_LISTING_FILES) */
#define T_CHUNK  0x8000u           /* bytes per transfer and per piece of a file kept in memory */

struct tent {                      /* an object as a listing shows it */
	char name[T_NAME + 4];         /* unique in its drawer, not regarding case */
	u32 size;
	u8 index, isdir;
	u8 raw;                        /* the card's name is not known exactly: no path and no write by it */
	u8 huge;                       /* 2 GB or more: size is not its size */
};

enum { F_CARD, F_STREAM, F_HELD, F_FAILED };

struct tnode {                     /* an object while a lock, an open file or a child refers to it */
	struct tnode *next, *parent;   /* parent 0: the shared folder itself; counted in its refs */
	s32 refs, shared, excl;        /* shared, excl: locks and open files */
	s32 opens;                     /* open files */
	char name[T_NAME + 4];
	u8 isdir, raw, huge, changed;  /* changed: written since it was opened */
	/* a drawer's listing, 0 = none */
	struct tent *ents;
	int nents, more;               /* more: the drawer holds objects the listing does not show */
	u32 listed;                    /* when it was taken, in ticks */
	/* a file's content: F_CARD on the card, read through rbuf; F_STREAM being written from start to end, size
	 * bytes sent so far; F_HELD whole in memory, dirty: not on the card like that; F_FAILED: a write failed (err) */
	u8 state, dirty;
	u8 told, pad;                  /* told: the program that writes the file was given err */
	int err;
	u32 size;
	u8 *rbuf;
	u32 rchunk, rlen;              /* the piece of the file in rbuf; rlen 0: none */
	u8 **held;                     /* pieces of T_CHUNK bytes */
	u32 nheld;
};

/* card.c. Functions that return int: 0 or an AmigaDOS error code */
int  card_find(void *port);                    /* 1: a BlueSCSI with the Toolbox on was found and is in use */
void card_leave(void);
const char *card_folder(void);                 /* the shared folder's path on the card */
int  card_id(void);
struct tnode *node_make(struct tnode *parent, const struct tent *e);
struct tnode *node_hold(struct tnode *n);
void node_drop(struct tnode *n);
int  dir_list(struct tnode *dir, int fresh);   /* dir->ents, dir->nents */
int  dir_usable(struct tnode *dir);            /* 0, or the error of a drawer that cannot be listed */
int  dir_find(struct tnode *dir, const char *name, struct tent *e);
int  dir_make(struct tnode *dir, const char *name, struct tnode **out);
int  file_new(struct tnode *dir, const char *name, struct tnode **out);
s32  file_read(struct tnode *n, u32 pos, u8 *buf, u32 len, int *err);
s32  file_write(struct tnode *n, u32 pos, const u8 *buf, u32 len, int *err);
int  file_setsize(struct tnode *n, u32 size);
int  file_flush(struct tnode *n);              /* a held file written to the card */
int  file_end(struct tnode *n);                /* the last handle closes: what is not on the card yet goes there */
void file_forget(struct tnode *n);             /* the content in memory given up */

/* handler.c */
u32 ticks(void);
#endif
