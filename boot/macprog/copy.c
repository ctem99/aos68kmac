/* OpenMacProgram COPY: a Mac file with both its forks, its type and creator as one MacBinary II file (macbin.h), which an Amiga volume can hold: a plain
 * copy has the data fork alone. What the filesystem handler shows is used, nothing else (docs/cd-hfs.md "Attributes and dates"):
 * the resource fork is "name.rsrc", type and creator are the comment "TTTT/CCCC".
 * s32 mac_copy(sys, dos, from, to): 0 or an AmigaDOS error; a file begun is deleted again. */
#include "macbin.h"
int latin_to_mac(const char *s, char *out, int max);      /* macfs/charset.c */
s32 mac_copy(void *sys, void *dos, const char *from, const char *to);

#define D(o, d1, d2, d3) lc(dos, o, 0, (u32)(d1), (u32)(d2), (u32)(d3), 0, 0, 0, 0)
#define MAC_TO_AMIGA 2335305600u     /* seconds from 1904-01-01 to 1978-01-01 */
#define BUF 32768
struct work { u8 fib[260]; u8 head[MB_HEAD]; char name[520]; u8 buf[BUF]; };

static void put32(u8 *p, u32 v) { p[0] = (u8)(v >> 24); p[1] = (u8)(v >> 16); p[2] = (u8)(v >> 8); p[3] = (u8)v; }

/* One fork behind the header, filled up to 128 bytes; its length into the header at at */
static s32 fork_copy(void *dos, struct work *w, const char *from, u32 out, u32 at)
{
	u32 in = D(-30, from, 1005, 0), i;
	s32 n, err = 0, sum = 0;
	if (!in) return (s32)D(-132, 0, 0, 0);
	while (!err && (n = (s32)D(-42, in, w->buf, BUF)) > 0) {
		sum += n;
		for (i = (u32)n; i & 127; i++) w->buf[i] = 0;     /* the last piece alone can be short */
		if (D(-48, out, w->buf, i) != i) err = (s32)D(-132, 0, 0, 0);
	}
	if (!err && n < 0) err = (s32)D(-132, 0, 0, 0);
	D(-36, in, 0, 0);
	put32(w->head + at, (u32)sum);
	return err;
}

s32 mac_copy(void *sys, void *dos, const char *from, const char *to)
{
	struct work *w = (struct work *)lc(sys, -684, sizeof *w, 0x10001, 0, 0, 0, 0, 0, 0);      /* AllocVec, cleared */
	u32 l, out = 0, n, date;
	s32 err = 0;
	const char *c;
	if (!w) return 103;
	if (!(l = D(-84, from, -2, 0)) || !D(-102, l, w->fib, 0)) err = (s32)D(-132, 0, 0, 0);
	if (l) D(-90, l, 0, 0);
	c = (const char *)w->fib + 144;                       /* fib_Comment, fib_DirEntryType, fib_FileName, fib_Date */
	for (n = 0; c[n]; n++) ;
	if (!err && (*(s32 *)(w->fib + 4) >= 0 || n != 9 || c[4] != '/')) err = 212;      /* no Mac file: ERROR_OBJECT_WRONG_TYPE */
	if (!err) {
		char m[64];
		u8 *h = w->head;
		date = (*(u32 *)(w->fib + 132) * 1440 + *(u32 *)(w->fib + 136)) * 60 + *(u32 *)(w->fib + 140) / 50 + MAC_TO_AMIGA;
		if (latin_to_mac((char *)w->fib + 8, m, 63)) err = 210;
		for (n = 0; !err && m[n]; n++) h[2 + n] = (u8)m[n];
		h[1] = (u8)n;
		if (!err && latin_to_mac(c, m, 63)) err = 212;
		if (!err) for (n = 0; n < 4; n++) { h[65 + n] = (u8)m[n]; h[69 + n] = (u8)m[5 + n]; }
		if (mb_long(h + 65) == 0x4150504C) h[73] = 0x20;      /* hasBundle: the Finder flags are not shown by AmigaDOS, a program needs this one */
		put32(h + 91, date); put32(h + 95, date);
		h[122] = h[123] = 129;
	}
	if (!err) {
		for (n = 0; from[n] && n < 512; n++) w->name[n] = from[n];
		for (l = 0; l < 6; l++) w->name[n + l] = ".rsrc"[l];
		if (!(out = D(-30, to, 1006, 0)) || D(-48, out, w->head, MB_HEAD) != MB_HEAD) err = (s32)D(-132, 0, 0, 0);
		if (!err) err = fork_copy(dos, w, from, out, 83);
		if (!err && (err = fork_copy(dos, w, w->name, out, 87)) == 205) err = 0;      /* no resource fork */
		if (!err) {
			n = mb_crc(w->head, 124);
			w->head[124] = (u8)(n >> 8); w->head[125] = (u8)n;
			if ((s32)D(-66, out, 0, -1) < 0 || D(-48, out, w->head, MB_HEAD) != MB_HEAD) err = (s32)D(-132, 0, 0, 0);      /* Seek to the start */
		}
		if (out) D(-36, out, 0, 0);
		if (out && err) D(-72, to, 0, 0);
	}
	lc(sys, -690, 0, 0, 0, 0, 0, (u32)w, 0, 0);
	return err;
}
