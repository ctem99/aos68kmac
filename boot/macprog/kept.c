/* What lies in the drawer KEPT, for OpenMacProgram and for the preferences program: the layers by the volumes they belong to, and where the image of the volume Documents is */
#include "macprog.h"
#define JD(o, a, b, c) dos(o, a, b, c)
#include "journal.h"
/* a volume by its creation date, size and name (Inside Macintosh: Files, "Master Directory Blocks": drCrDate 2, drNmAlBlks 18, drVN 36) */
u32 volume_id(const u8 *m)
{
	u32 id[9], i;
	id[0] = W(m + 2) << 16 | W(m + 4); id[1] = W(m + 18);
	for (i = 0; i < 28; i += 4) id[2 + i / 4] = i > (u32)m[36] ? 0 : L(m + 36 + i);
	return jr_sum(id, 9);
}
/* the layers' files; one that a running Mac OS has open is busy, and nothing more is known of it */
u32 layers_list(struct layer *l, u32 max)
{
	static u32 fib[65] __attribute__((aligned(4))); u32 lock = dos(-84, (u32)KEPT, -2, 0), n = 0, i, *b = (u32 *)AllocMem(JR_BUF, 1); const char *f = (char *)fib + 8; struct jr j;
	if (lock && b && dos(-102, lock, (u32)fib, 0)) while (n < max && dos(-108, lock, (u32)fib, 0)) {              /* Examine, ExNext */
		for (i = 0; i < 8 && f[i] == "Changes-"[i]; i++) ;
		if (i == 8) while (i < 16 && ((u8)(f[i] - '0') < 10 || (u8)(f[i] - 'A') < 6)) i++;
		if (i < 16 || f[16] != '.') continue;
		for (i = 0; i < sizeof l->name - 1 && f[i]; i++) l->name[i] = f[i];
		l->name[i] = 0; l->old = i > 4 && l->name[i - 4] == '.';
		for (l->id = 0, i = 8; i < 16; i++) l->id = l->id << 4 | ((f[i] > '9' ? f[i] - 'A' + 10 : f[i] - '0') & 15);
		{ const char *p = KEPT "/"; u32 k = 0; for (i = 0; p[i]; i++) j.name[i] = p[i]; while ((j.name[i++] = l->name[k++])) ; }
		l->busy = jr_open(&j); l->kb = l->user = 0;
		if (!l->busy) { jr_scan(&j, b); l->user = j.user; l->kb = (j.at + 1) / 2; dos(-36, j.fh, 0, 0); }
		l++; n++;
	}
	if (b) FreeMem(b, JR_BUF);
	if (lock) dos(-90, lock, 0, 0);
	return n;
}
s32 layer_drop(const struct layer *l)                    /* 0 or dos.library's error */
{
	char n[60]; u32 i, k;
	const char *p = KEPT "/";
	for (i = 0; p[i]; i++) n[i] = p[i];
	k = 0;
	while ((n[i++] = l->name[k++])) ;
	return dos(-72, (u32)n, 0, 0) ? 0 : dos(-132, 0, 0, 0);
}
/* ---- Documents: the mount entry of DOC0: names the image (its line Device), for this program as for AmigaOS (macfs/filedev.c) */
#define ENTRY "DEVS:DOSDrivers/DOC0"
#define MAX   2048
static char b[MAX + 1];                                   /* the entry */
/* the quoted text of the line Device: where it begins in b, *n its length; 0: there is none */
static u32 device_in(u32 *n)
{
	static const char word[] = "DEVICE"; u32 i, k;
	for (i = 0; b[i]; i++) {
		if (i && b[i - 1] != '\n') continue;
		while (b[i] == ' ' || b[i] == '\t') i++;
		for (k = 0; word[k] && (b[i + k] & 0xDF) == word[k]; k++) ;
		if (word[k]) continue;
		for (i += k; b[i] == ' ' || b[i] == '\t' || b[i] == '='; i++) ;
		if (b[i++] != '"') return 0;
		for (k = i; b[k] && b[k] != '"' && b[k] != '\n'; k++) ;
		*n = k - i;
		return b[k] == '"' ? i : 0;
	}
	return 0;
}
static s32 entry_read(void) { u32 fh = dos(-30, (u32)ENTRY, 1005, 0); s32 n; if (!fh) return -1; n = dos(-42, fh, (u32)b, MAX); dos(-36, fh, 0, 0); if (n < 0 || n == MAX) return -1; b[n] = 0; return n; }
void docs_where(char *to)                                /* DOCS_NAME bytes */
{
	u32 at, n = 0, i; const char *p = KEPT "/Documents";
	if (entry_read() > 0 && (at = device_in(&n)) && n && n < DOCS_NAME) p = b + at; else for (n = 0; p[n]; n++) ;
	for (i = 0; i < n; i++) to[i] = p[i];
	to[i] = 0;
}
/* the entry names path from now on; AmigaOS has the drive there from the next start, where it is mounted already. 0: written, or there is no entry */
s32 docs_moved(const char *path)
{
	u32 at, n = 0, k, fh; s32 len = entry_read(), e = 0;
	if (len <= 0 || !(at = device_in(&n))) return 0;
	for (k = 0; path[k]; k++) ;
	if (!(fh = dos(-30, (u32)ENTRY, 1006, 0))) return dos(-132, 0, 0, 0);
	if (dos(-48, fh, (u32)b, at) != at || dos(-48, fh, (u32)path, k) != k || dos(-48, fh, (u32)b + at + n, len - at - n) != len - at - n) e = dos(-132, 0, 0, 0);
	if (!dos(-36, fh, 0, 0) && !e) e = dos(-132, 0, 0, 0);
	return e;
}
