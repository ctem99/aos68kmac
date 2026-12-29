/* Call table between the filesystem handler (handler.c, the server) and its back ends in load files of their
 * own, L:MacFileSystem.hfsplus (be_hfsp.c, hfsplus/) or L:MacFileSystem.hfspluswrite in its place, and
 * L:MacFileSystem.iso (be_iso.c): what a back end takes from the core (libc.c, charset.c, vfs.c's reads and
 * writes of the medium, the clock, the console) goes through it, so they are linked separately (bemod.c is the back end's side). The server passes its address to the load file's
 * entry with the back end's kind (BE_HFSP, BE_ISO); the entry returns the back end's struct fsops.
 *
 * version: the layout of this table and of the structures both sides share (macfs.h struct vol, node, ent,
 * fsops, bdev); it counts up with any change of them. A load file takes only the version it was built
 * for (the core and its load files come from one build: cdfs/install.py puts them in L:) and reads no
 * entry past size. */
#ifndef BECALLS_H
#define BECALLS_H
#include <stdarg.h>
#include <stddef.h>
#define BEC_MAGIC   0x4D464354              /* 'MFCT' */
#define BEC_VERSION 5                       /* 2: vol_write, sys_time; 3: bdev.sync, fsops.order, struct fsrec; 4: vol.why; 5: ent.fflags, vol.icons, fsops.catalog */
#define BEMOD_MAGIC 0x4D464245              /* 'MFBE': a back end load file, at offset 8 of its code (bemod.c) */

/* The calls, in table order: F(result, name in the load file, function of the core, parameters). The load file
 * calls each by its name (bemod.c: a JMP that its entry points at the core's function) */
#define BEC_CALLS(F) \
	F(void *, malloc,   malloc,   (size_t n))                        /* libc.c: memory of the server's pool */ \
	F(void *, calloc,   calloc,   (size_t n, size_t size)) \
	F(void *, realloc,  realloc,  (void *p, size_t n)) \
	F(void,   free,     free,     (void *p)) \
	F(void *, bec_copy, memcpy,   (void *d, const void *s, size_t n)) /* 64 bytes and more: CopyMem */ \
	F(void *, memmove,  memmove,  (void *d, const void *s, size_t n)) \
	F(char *, strcpy,   strcpy,   (char *d, const char *s)) \
	F(int,    vsnprintf, vsnprintf, (char *buf, size_t n, const char *fmt, va_list ap)) \
	F(int,    vol_read, vol_read, (struct vol *v, u64 off, u32 len, void *buf))   /* vfs.c: the medium through the read cache */ \
	F(int,    uni_name_to_latin, uni_name_to_latin, (const u16 *s, int n, char *out, int max))   /* charset.c */ \
	F(int,    latin_to_uni_decomposed, latin_to_uni_decomposed, (const char *s, u16 *out, int max)) \
	F(int,    ci_eq,    ci_eq,    (const char *a, const char *b)) \
	F(void,   sys_log,  sys_log,  (const char *s))                   /* handler.c: a console line (none in a release build) */ \
	F(int,    vol_write, vol_write, (struct vol *v, u64 off, u32 len, const void *buf))   /* vfs.c: to the medium at once */ \
	F(u32,    sys_time, sys_time, (void))                            /* handler.c: seconds since 1978-01-01, local time */

struct be_calls {
	u32 magic;
	u16 version, size;
#define BEC_FIELD(r, name, core, params) r (*name) params;
	BEC_CALLS(BEC_FIELD)
#undef BEC_FIELD
};
#define BEC_NCALLS ((sizeof(struct be_calls) - 8) / sizeof(void (*)(void)))
#endif
