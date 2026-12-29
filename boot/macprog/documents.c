/* The volume Documents: an HFS volume in a file of this program's, the only disk that the Mac OS writes for good.
 *
 * NAME            the image, a bare volume, all of its size taken from the disk when it is made; block 0 bears MARK: without it nothing is written there
 * NAME.journal    the blocks of one point on their way into it (journal.h): written whole first, then to their places
 *
 * NAME is SYS:Macintosh/Documents, or what the mount entry of DOC0: says (kept.c). An image that is not there is made in the drawer and with the size of the settings.
 *
 * AmigaOS sees it as DOC0: (DEVS:DOSDrivers/DOC0; macfs/filedev.c), a volume of L:MacFileSystem, while no Mac OS has it: Inhibit takes it from there and gives it
 * back, and the file is open for one of the two alone. */
#include "macprog.h"
#include "settings.h"
#define JD(o, a, b, c) dos(o, a, b, c)
#include "journalw.h"
static char image[DOCS_NAME], image_new[DOCS_NAME + 4];
#define JOURNAL 2048                       /* blocks: what disk.c lets wait (FRESH_MAX) with the groups' heads */
static const u32 MARK[4] = { 0x616F7336, 0x386B6D61, 0x6320446F, 0x63756D65 };      /* "aos68kmac Docume" */
static struct jr jn;
static u32 img, taken;

/* ---- the volume made: libhfs (macfs/libhfs hfs_format) on a file ---- */
int hfs_format(const char *path, int pnum, int mode, const char *vname, unsigned int nbad, const unsigned long *bad);
extern void *g_sys, *g_dos, *g_pool;
void *g_sys, *g_dos, *g_pool;
static u32 fmt_fh, fmt_at, fmt_n;
int os_open(void **p, const char *path, int mode) { (void)path; (void)mode; *p = 0; return 0; }
int os_close(void **p) { (void)p; return 0; }
int os_same(void **p, const char *path) { (void)p; (void)path; return 0; }
unsigned long os_seek(void **p, unsigned long at) { (void)p; fmt_at = at == ~0ul ? fmt_n : at; return fmt_at; }
static unsigned long os_rw(int wr, u32 b, unsigned long n) { if (fmt_at + n > fmt_n || jr_io(fmt_fh, wr, fmt_at, (void *)b, n)) return ~0ul; fmt_at += n; return n; }
unsigned long os_read(void **p, void *b, unsigned long n) { (void)p; return os_rw(0, (u32)b, n); }
unsigned long os_write(void **p, const void *b, unsigned long n) { (void)p; return os_rw(1, (u32)b, n); }
u32 sys_time(void) { u32 d[3]; dos(-192, (u32)d, 0, 0); return d[0] * 86400 + d[1] * 60 + d[2] / 50; }
struct regs { u32 d0, d1, d2, a0, a1; };
u32 lcall(void *base, s32 lvo, struct regs *r) { return lc(base, lvo, r->d0, r->d1, r->d2, 0, r->a0, r->a1, 0, 0); }

static u32 free_at(const char *drawer)
{
	static u32 id[9]; u32 l, n = 0;                          /* struct InfoData: 3 blocks, 4 used, 5 bytes a block */
	if (!(l = dos(-84, (u32)drawer, -2, 0))) return 0;
	if (dos(-114, l, (u32)id, 0) && id[4] < id[3]) n = (id[3] - id[4]) * (id[5] / 512);
	dos(-90, l, 0, 0);
	return n;
}
u32 docs_free(void)
{
	u32 l = dos(-120, (u32)KEPT, 0, 0);
	if (l) dos(-90, l, 0, 0);
	return free_at(KEPT);
}
static void join(char *d, const char *a, const char *b) { while (*a) *d++ = *a++; while ((*d++ = *b++)) ; }
/* where a new image goes: the settings' drawer when it is there and its name is not too long, else that of the mount entry */
static u32 place(void)
{
	const char *d = settings_line(settings_now(), LINE_DOCUMENTS, 0); u32 n = 0, room;
	if (d) while (d[n]) n++;
	if (n && n + 11 <= DOCS_NAME && (room = free_at(d))) { join(image, d, d[n - 1] == ':' || d[n - 1] == '/' ? "Documents" : "/Documents"); return room; }
	docs_free();
	for (n = 0; image[n]; n++) ;
	while (n && image[n - 1] != '/' && image[n - 1] != ':') n--;
	{ char v[DOCS_NAME]; u32 i; for (i = 0; i < n; i++) v[i] = image[i]; if (n > 1 && v[n - 1] == '/') n--; v[n] = 0; return free_at(v); }
}
/* as large as the settings say where that leaves 1 MB for the journal and 1 MB more, else a quarter of what is free, 1 to 16 MB; the image under another name until it is whole */
static int make(void)
{
	u32 room, n, b[128], i; int bad = 1;
	room = place(); n = room / 4 & ~1023u;
	if (n > 32768) n = 32768;
	if ((i = setting(SET_DOCSIZE)) && (2048u << (i - 1)) + 4096 <= room) n = 2048u << (i - 1);
	join(image_new, image, ".new");
	if (n < 2048) { mlog("documents: no room on the disk\n"); return 1; }
	dos(-72, (u32)image_new, 0, 0);
	if (!(fmt_fh = dos(-30, (u32)image_new, 1006, 0))) return 1;
	if (dos(-456, fmt_fh, n * 512, -1) != ~0u && (dos(-36, fmt_fh, 0, 0), fmt_fh = dos(-30, (u32)image_new, 1005, 0))) {
		for (i = 0; i < 128; i++) b[i] = 0;
		for (i = 0; i < 4; i++) b[4 + i] = MARK[i];
		fmt_n = n; g_sys = SysBase; g_dos = DOSBase; g_pool = (void *)lc(SysBase, -696, 1, 65536, 65536, 0, 0, 0, 0, 0);
		if (g_pool) { bad = hfs_format("", 0, 0, "Documents", 0, 0) != 0; lc(SysBase, -702, 0, 0, 0, 0, (u32)g_pool, 0, 0, 0); g_pool = 0; }
		if (!bad) bad = jr_io(fmt_fh, 1, 0, b, 1);
	}
	if (fmt_fh) { jr_flush(fmt_fh); dos(-36, fmt_fh, 0, 0); }
	join(jn.name, image, ".journal");
	if (!bad) { dos(-72, (u32)jn.name, 0, 0); bad = !dos(-78, (u32)image_new, (u32)image, 0); }
	if (bad) dos(-72, (u32)image_new, 0, 0);
	mlog("documents: %s made, %d blocks: %s\n", image, n, bad ? "failed" : "good");
	if (!bad && (i = docs_moved(image))) mlog("documents: mount entry of DOC0: not written: %d\n", i);
	return bad;
}
/* DOC0:, when AmigaOS has it: out of its hands, back into them; a drive not mounted yet is mounted the second time */
static void amiga(int out)
{
	u32 l = dos(-654, 5, 0, 0), have; struct { u8 b[1]; } *me = (void *)exec(-294, 0, 0, 0, 0); u32 win = L((u32)me + 184);
	have = dos(-684, l, (u32)"DOC0", 4); dos(-660, 5, 0, 0);
	L((u32)me + 184) = ~0u;                                  /* pr_WindowPtr: no requester */
	if (have) dos(-726, (u32)"DOC0:", out ? -1 : 0, 0);
	else if (!out) dos(-606, (u32)"C:Mount >NIL: DOC0:", 0, 0);
	L((u32)me + 184) = win;
}
static int look(const char *name) { u32 l = dos(-84, (u32)name, -2, 0); if (l) dos(-90, l, 0, 0); return l != 0; }
u32 docs_open(u32 *blocks)
{
	u32 b[128], i, *buf; int r;
	docs_where(image);
	*blocks = 0;
	amiga(1); taken = 1;
	if (!look(image) && make()) return 0;
	join(jn.name, image, ".journal");
	if (!(img = jr_file(image))) { mlog("documents: the image is in use\n"); return 0; }
	dos(-66, img, 0, 1); i = dos(-66, img, 0, -1) >> 9;
	if (jr_io(img, 0, 0, b, 1) || b[4] != MARK[0] || b[5] != MARK[1] || b[6] != MARK[2] || b[7] != MARK[3]) { mlog("documents: the image is not this program's, left as it is\n"); goto no; }
	r = jr_open(&jn);
	if (!r) {
		if (!(buf = (u32 *)AllocMem(JR_BUF, 1))) goto no;
		jr_scan(&jn, buf); r = jr_apply(&jn, img, buf, 1); if (r) mlog("documents: journal: %d\n", r);
		if (r == 2) r = 0;
		FreeMem(buf, JR_BUF);
		if (r) goto no;
	}
	if (jr_io(img, 0, 2, b, 1) || b[0] >> 16 != 0x4244) goto no;
	jn.base = jr_sum(b, 128);
	if (!jn.fh) { jn.gen = sys_time(); jn.id = 0; if (jr_make(&jn, JOURNAL)) goto no; }
	else if (jr_reset(&jn, jn.base)) goto no;
	*blocks = i;
	return img;
no:	docs_close();
	return 0;
}
int docs_put(u32 *b, u32 n, u32 point) { return jr_put(&jn, b, n, point); }
int docs_apply(u32 *b) { jr_flush(jn.fh); return jr_apply(&jn, img, b, 0); }
void docs_flush(void) { if (img) jr_flush(img); }
void docs_close(void)
{
	if (jn.fh) { if (jn.at == 1) jr_close(&jn); else { dos(-36, jn.fh, 0, 0); jn.fh = 0; } }
	if (img) { jr_flush(img); dos(-36, img, 0, 0); img = 0; }
	if (taken) { taken = 0; if (look(image)) amiga(0); }
}
