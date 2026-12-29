/* extlist.c: the files that a Mac OS loads at its start, and which of them are on. For OpenMacProgram (extensions.c) and the preferences program */
#ifndef EXTLIST_H
#define EXTLIST_H
struct settings;
#define EXTS 160                         /* the most that ext_list needs room for */
struct ext {
	u8 name[32];                     /* a Pascal string, Mac characters */
	u32 type, creator, size;         /* size: both forks, in bytes */
	u8 place;                        /* 0 the folder Extensions, 1 Control Panels, 2 the System Folder: the order in which they are loaded */
	u8 on, standard;                 /* as it is now; as it is without a word of the user's */
	u8 why;                          /* EXT_... */
};
enum { EXT_STANDARD, EXT_USER, EXT_STOPPED };                    /* off or on by its standard; by the user; off since it has stopped a start of the Mac OS */
/* the files in the order in which the Mac OS takes them; blocks reads n blocks of 512 bytes from the start of the HFS volume, 0: read. Their number, -1: the volume cannot be read. One caller at a time */
s32 ext_list(int (*blocks)(void *u, u32 block, u32 n, void *to), void *u, const struct settings *s, struct ext *list, u32 max);
/* the same out of the volume itself: with what OpenMacProgram's blocks are, the Mac volume and what the Mac OS has changed on it (disk.c). It leaves its list in EXT_SAVED, which is good as long as
 * the volume below is the same (base: jr_sum of its master directory block); ext_list takes that one, so that an extension installed by a Mac installer is in it */
s32 ext_look(int (*blocks)(void *u, u32 block, u32 n, void *to), void *u, const struct settings *s, struct ext *list, u32 max);
void ext_save(const struct ext *list, s32 n, u32 base);
#define EXT_SAVED "SYS:Macintosh/Changes-List"                   /* by its name one of those that OpenMacProgram DISCARDCHANGES deletes (disk.c) */
int ext_set(struct settings *s, struct ext *e, int on);          /* 1 on, 0 off, -1 its standard. 0: no room */
void ext_text(const struct ext *e, char *kind, char *state);      /* in words, 32 and 64 bytes */
int ext_loads(u32 type, u32 flags);                              /* a file of this type and with these Finder flags is opened by the Mac OS's start */

/* SYS:Macintosh/Extensions, one block, written in its place: how far a start has come, and the files that have stopped one */
#define EXT_FILE  "SYS:Macintosh/Extensions"
#define EXT_KEPT  14
struct ext_mark { u32 magic, state; u8 now[32]; u32 n; u8 stopped[EXT_KEPT][32]; u8 rest[20]; };      /* 512 bytes. state: 0 no start on its way, 1 the file now is being loaded, 2 all are loaded, the Mac OS is not up yet */
#define EXT_MAGIC 0x4D455831
int ext_marks(struct ext_mark *m);                               /* 0: read; else m is empty */
#endif
