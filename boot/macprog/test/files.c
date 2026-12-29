/* A Mac program that puts the File Manager to the test on the volume it was started from (made for the Amiga's volumes, drives.c): each line of its file "Results" there is a call,
 * what came back and what was to come. Parameter blocks and results: Inside Macintosh: Files, "File Manager Reference". Built like time.c. */
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned int u32; typedef short s16; typedef int s32;
__asm__ ("	.text\n	.globl start\nstart:	link	%a6, #-8\n	pea	-4(%a5)\n	.word	0xA86E, 0xA8FE, 0xA912, 0xA930, 0xA9CC, 0xA850\n"
	"	jsr	run(%pc)\n	unlk	%a6\n	.word	0xA9F4\n");
#define OS(word, a, d) ({ register void *a0 __asm__("a0") = (a); register s32 d0 __asm__("d0") = (d); \
	__asm__ volatile (".word " #word : "+a" (a0), "+d" (d0) : : "d1", "d2", "a1", "memory", "cc"); (s16)d0; })
#define W(o) (*(u16 *)(p + (o)))
#define L(o) (*(u32 *)(p + (o)))
struct g { u8 pb[128]; u8 nm[64]; char out[12000]; u32 n, bad; s16 vol; u32 dir; u8 buf[16384], buf2[16384]; };
static void put(struct g *g, const char *s) { while (*s && g->n < 11900) g->out[g->n++] = *s++; }
static void num(struct g *g, s32 x) { char t[12]; int i = 11; u32 u = x < 0 ? -x : x; t[i] = 0; do t[--i] = '0' + u % 10; while (u /= 10); if (x < 0) t[--i] = '-'; put(g, t + i); }
static void line(struct g *g, const char *what, s32 got, s32 want) { put(g, what); put(g, ": "); num(g, got); if (got != want) { put(g, " WANTED "); num(g, want); g->bad++; } put(g, "\r"); }
static u8 *clear(struct g *g, const char *name, u32 dir)
{
	u8 *p = g->pb; u32 i; for (i = 0; i < 128; i++) p[i] = 0;
	for (i = 0; name && name[i]; i++) g->nm[1 + i] = name[i];
	g->nm[0] = i; if (name) L(18) = (u32)g->nm;
	W(22) = g->vol; L(48) = dir; return p;
}
#define NEW(n, d) p = clear(g, n, d)
static s16 create(struct g *g, const char *n, u32 d, u32 type) { u8 *p; s16 e; NEW(n, d); if ((e = OS(0xA208, p, 0))) return e; NEW(n, d); if ((e = OS(0xA20C, p, 0))) return e; L(32) = type; L(36) = 0x54736557; L(48) = d; return OS(0xA20D, p, 0); }
static s16 open(struct g *g, const char *n, u32 d, int rs, int perm, s16 *ref) { u8 *p; s16 e; NEW(n, d); p[27] = perm; e = rs ? OS(0xA20A, p, 0) : OS(0xA200, p, 0); *ref = W(24); return e; }
static s16 rw(struct g *g, int wr, s16 ref, void *b, u32 n, int mode, s32 off, u32 *act) { u8 *p; s16 e; NEW(0, 0); W(24) = ref; L(32) = (u32)b; L(36) = n; W(44) = mode; L(46) = off; e = wr ? OS(0xA003, p, 0) : OS(0xA002, p, 0); *act = L(40); return e; }
static s16 shut(struct g *g, s16 ref) { u8 *p; NEW(0, 0); W(24) = ref; return OS(0xA001, p, 0); }
static s32 eof(struct g *g, s16 ref) { u8 *p; NEW(0, 0); W(24) = ref; OS(0xA011, p, 0); return L(28); }
static s16 seteof(struct g *g, s16 ref, u32 n) { u8 *p; NEW(0, 0); W(24) = ref; L(28) = n; return OS(0xA012, p, 0); }
static s16 info(struct g *g, const char *n, u32 d) { u8 *p; NEW(n, d); return OS(0xA260, p, 9); }
static s16 del(struct g *g, const char *n, u32 d) { u8 *p; NEW(n, d); return OS(0xA209, p, 0); }
static u32 same(const u8 *a, const u8 *b, u32 n) { u32 i; for (i = 0; i < n; i++) if (a[i] != b[i]) return i + 1; return 0; }
/* a dialog hook that changes nothing: item back; a file filter: true (left out) for a name with an "a" */
__asm__ ("	.text\nhook_:	move.l	(%sp)+, %a0\n	addq.l	#4, %sp\n	move.w	(%sp)+, (%sp)\n	jmp	(%a0)\n"
	"filter_:	move.l	4(%sp), %a0\n	move.l	18(%a0), %a0\n	moveq	#0, %d0\n	move.b	(%a0)+, %d0\n	clr.b	8(%sp)\n1:	subq.l	#1, %d0\n	bmi.s	2f\n	cmp.b	#97, (%a0)+\n	bne.s	1b\n	move.b	#1, 8(%sp)\n2:	move.l	(%sp)+, %a0\n	addq.l	#4, %sp\n	jmp	(%a0)\n");
extern u8 hook_[], filter_[];
void run(void)
{
	struct g *g = ({ register u32 d __asm__("d0") = sizeof(struct g); register void *q __asm__("a0"); __asm__ volatile (".word 0xA31E" : "=a" (q), "+d" (d) : : "a1", "d1", "d2", "memory"); q; });
	u8 *p; u32 i, k, act, d, d2; s16 r, r2, e;
	g->n = g->bad = 0; g->vol = 0; NEW(0, 0); L(18) = (u32)g->nm; W(22) = 0; OS(0xA214, p, 0);
	d = L(48); g->vol = *(u16 *)(*(u8 **)0x352 + 78);
	line(g, "FSID", *(u16 *)(*(u8 **)0x352 + 76), 0x616D);
	for (i = 1; i < 12; i++) { NEW(0, 0); L(18) = (u32)g->nm; W(22) = 0; W(28) = i; if (OS(0xA207, p, 0)) break; put(g, "volume "); g->nm[1 + g->nm[0]] = 0; put(g, (char *)g->nm + 1); put(g, " "); num(g, (s16)W(22)); put(g, " free "); num(g, W(62) * (L(48) >> 9) / 2); put(g, " KB of "); num(g, W(46) * (L(48) >> 9) / 2); put(g, "\r"); }
#ifdef SPEED    /* Ticks: 4 MB written and read in pieces of 16 KB, 1 MB read in pieces of 512, 5,000 reads of 4 bytes, the entries of the drawer C two times */
#define NOW (*(volatile u32 *)0x16A)
	create(g, "Speed", 2, 0x44415441); open(g, "Speed", 2, 0, 3, &r);
	e = 0; k = NOW; for (i = 0; i < 256 && !e; i++) e = rw(g, 1, r, g->buf, 16384, 0, 0, &act); line(g, "4 MB written by 16 KB, Ticks", NOW - k, 0); line(g, " last result", e, 0); line(g, " GetEOF", eof(g, r), 4194304); line(g, " pieces", i, 256);
	k = NOW; for (i = 0; i < 256; i++) rw(g, 0, r, g->buf, 16384, 1, i * 16384, &act); line(g, "4 MB read by 16 KB, Ticks", NOW - k, 0);
	k = NOW; for (i = 0; i < 2048; i++) rw(g, 0, r, g->buf, 512, 1, i * 512, &act); line(g, "1 MB read by 512, Ticks", NOW - k, 0);
	k = NOW; for (i = 0; i < 5000; i++) rw(g, 0, r, g->buf, 4, 1, i * 4, &act); line(g, "5,000 reads of 4 bytes, Ticks", NOW - k, 0);
	shut(g, r); del(g, "Speed", 2);
	info(g, "C", 2); d = *(u32 *)(g->pb + 48);
	for (r2 = 0; r2 < 2; r2++) { k = NOW; for (i = 1; ; i++) { NEW(0, d); L(18) = (u32)g->nm; W(28) = i; if (OS(0xA260, p, 9)) break; } line(g, "entries of C", i - 1, 0); line(g, " Ticks", NOW - k, 0); }
	goto out;
#endif
#ifdef DIALOG   /* the open and save dialogs, one after the other: 1 SFGetFile with a hook of the program's own, 2 StandardGetFile for TEXT with a filter that leaves out names with a, 3 StandardPutFile, 4 SFPutFile, 5 SFGetFile for all */
	for (k = 0; k < 74; k++) g->buf[k] = 0;
	{	const char *w = DIALOG == 3 ? "Proposed" : "Old name"; for (i = 0; w[i]; i++) g->nm[1 + i] = w[i]; g->nm[0] = i; }
	g->buf2[0] = 11; for (i = 0; i < 11; i++) g->buf2[1 + i] = "Save it as:"[i];
	*(u32 *)(g->buf2 + 32) = 0x54455854;
#define PW(x) __asm__ volatile ("move.w %0,-(%%sp)" : : "g" ((s16)(x)) : "memory")
#define PL(x) __asm__ volatile ("move.l %0,-(%%sp)" : : "g" (x) : "memory")
#define PACK3(n) __asm__ volatile ("move.w %0,-(%%sp)\n	.word 0xA9EA" : : "i" (n) : "d0", "d1", "d2", "a0", "a1", "memory")
	__asm__ volatile ("move.l %%sp,%0" : "=d" (d2));
	{	u8 *rp = g->buf, *nm = g->nm, *pr = g->buf2, *ty = g->buf2 + 32;
		if (DIALOG == 1) { PL(0x00500050); PL(pr); PL(0); PW(-1); PL(ty); PL(hook_); PL(rp); PACK3(2); }
		if (DIALOG == 2) { PL(filter_); PW(1); PL(ty); PL(rp); PACK3(6); }
		if (DIALOG == 3) { PL(pr); PL(nm); PL(rp); PACK3(5); }
		if (DIALOG == 4) { PL(0x00500050); PL(pr); PL(nm); PL(0); PL(rp); PACK3(1); }
		if (DIALOG == 5) { PL(0x00500050); PL(pr); PL(0); PW(-1); PL(ty); PL(0); PL(rp); PACK3(2); }
	}
	__asm__ volatile ("move.l %%sp,%0" : "=d" (i)); line(g, "stack", d2 - i, 0);
	line(g, "good", g->buf[0], 1);
	{	int old = DIALOG != 2 && DIALOG != 3; u8 *nm = g->buf + (old ? 10 : 12); nm[1 + nm[0]] = 0; put(g, "name "); put(g, (char *)nm + 1); put(g, "\r"); line(g, "replacing", g->buf[1], 0);
		line(g, "volume", *(s16 *)(g->buf + 6), 0); if (!old) line(g, "directory", *(s32 *)(g->buf + 8), 0); *(u32 *)(g->buf2 + 40) = *(u32 *)(g->buf + 2); g->buf2[44] = 0; put(g, "type "); put(g, (char *)g->buf2 + 40); put(g, "\r");
		for (i = 0; i <= nm[0]; i++) g->nm[i] = nm[i];
		if (DIALOG == 4) { p = g->pb; for (i = 0; i < 128; i++) p[i] = 0; L(18) = (u32)g->nm; W(22) = *(s16 *)(g->buf + 6); line(g, "Create", OS(0xA008, p, 0), 0); }
		p = g->pb; for (i = 0; i < 128; i++) p[i] = 0; L(18) = (u32)g->nm; W(22) = *(s16 *)(g->buf + 6); if (!old) L(48) = *(u32 *)(g->buf + 8); e = old ? OS(0xA000, p, 0) : OS(0xA200, p, 0); line(g, "Open of what came back", e, 0); if (!e) OS(0xA001, p, 0); }
	goto out;
#endif
#ifdef END      /* files left open at an end: 1 a bus error, 2 PowerOff, 3 nothing more is done until somebody ends the Mac OS, 4 ExitToShell */
	{	static const char nm[] = "Left open 0"; char m[12]; for (i = 0; i < 12; i++) m[i] = nm[i]; m[10] += END;
		create(g, m, 2, 0x54736554); open(g, m, 2, 0, 3, &r); open(g, m, 2, 1, 3, &r2);
		for (i = 0; i < 16384; i++) g->buf[i] = i * 7 + (i >> 8);
		rw(g, 1, r, g->buf, 10000, 0, 0, &act); rw(g, 1, r2, g->buf, 5000, 0, 0, &act); }
	i = *(volatile u32 *)0x16A; while (*(volatile u32 *)0x16A - i < 60) __asm__ volatile (".word 0xA9B4" : : : "d0", "d1", "d2", "a0", "a1", "memory");
	if (END == 1) *(volatile u32 *)0xF0F0F0F0 = 1;
	if (END == 2) OS(0xA05B, 0, 0);
	if (END == 4) return;
	for (;;) __asm__ volatile (".word 0xA9B4" : : : "d0", "d1", "d2", "a0", "a1", "memory");
#endif
	NEW("Mac Test", 2); line(g, "DirCreate", OS(0xA260, p, 6), 0); d = L(48);
	line(g, "GetCatInfo dir", info(g, "Mac Test", 2), 0); p = g->pb; line(g, " is a dir", p[30] & 0x10, 0x10); line(g, " same id", L(48) == d, 1); line(g, " parent", L(100), 2);
	NEW("Mac Test", 2); line(g, "DirCreate again", OS(0xA260, p, 6), -48);
	/* data */
	line(g, "Create", create(g, "Data One", d, 0x44415441), 0); line(g, "Create again", create(g, "data one", d, 0x44415441), -48);
	line(g, "Open", open(g, "Data One", d, 0, 3, &r), 0);
	for (i = 0; i < 16384; i++) g->buf[i] = i * 7 + (i >> 8);
	for (k = 0; k < 8; k++) { e = rw(g, 1, r, g->buf, 16384, 0, 0, &act); if (e || act != 16384) line(g, "Write", e, 0); }
	line(g, "GetEOF", eof(g, r), 131072);
	line(g, "Open again to write", open(g, "Data One", d, 0, 3, &r2), -49); line(g, " its path", r2, r);
	line(g, "Open to read", open(g, "Data One", d, 0, 1, &r2), 0);
	for (i = 0; i < 16384; i++) g->buf2[i] = 0;
	line(g, "Read", rw(g, 0, r2, g->buf2, 16384, 1, 5 * 16384, &act), 0); line(g, " differs at", same(g->buf, g->buf2, 16384), 0);
	line(g, "Read small", rw(g, 0, r2, g->buf2, 10, 1, 16384 + 100, &act), 0); line(g, " differs at", same(g->buf + 100, g->buf2, 10), 0);
	line(g, "Read over the end", rw(g, 0, r2, g->buf2, 100, 2, -40, &act), -39); line(g, " count", act, 40);
	line(g, "Read before the start", rw(g, 0, r2, g->buf2, 100, 1, -4, &act), -40);
	line(g, "Write to the reader", rw(g, 1, r2, g->buf2, 100, 0, 0, &act), -61);
	line(g, "SetEOF shorter", seteof(g, r, 1000), 0); line(g, " seen by the other", eof(g, r2), 1000); line(g, "SetEOF longer", seteof(g, r, 70000), 0);
	NEW(0, 0); W(24) = r; W(44) = 1; L(46) = 80000; line(g, "SetFPos behind the end", OS(0xA044, p, 0), -39); NEW(0, 0); W(24) = r; OS(0xA018, p, 0); line(g, " GetFPos", L(46), 70000);
	line(g, "Delete an open file", del(g, "Data One", d), -47);
	NEW(0, 0); W(24) = r; line(g, "FlushFile", OS(0xA045, p, 0), 0); line(g, "Write after it", rw(g, 1, r, g->buf, 500, 2, 0, &act), 0);
	line(g, "Close", shut(g, r), 0); line(g, "Close", shut(g, r2), 0);
	line(g, "GetCatInfo", info(g, "Data One", d), 0); p = g->pb; line(g, " length", L(54), 70500); line(g, " type", L(32), 0x44415441); line(g, " creator", L(36), 0x54736557); line(g, " second fork", L(64), 0); line(g, " parent", L(100) == d, 1);
	/* text: CR and the characters */
	line(g, "Create text", create(g, "Text.txt", d, 0x54455854), 0); line(g, "Open", open(g, "Text.txt", d, 0, 3, &r), 0);
	{ const char *s = "First line\rZweite Zeile: \x8A \x9A \x9F \xA7\r\xA5 bullet \xD2quoted\xD3\r"; for (i = 0; s[i]; i++) g->buf2[i] = s[i]; line(g, "Write text", rw(g, 1, r, g->buf2, i, 0, 0, &act), 0); k = i; }
	line(g, "Read text", rw(g, 0, r, g->buf2 + 100, k, 1, 0, &act), 0); line(g, " differs at", same(g->buf2, g->buf2 + 100, k), 0);
	line(g, "Read a line", rw(g, 0, r, g->buf2 + 100, 80, 0x0D81, 0, &act), 0); line(g, " count", act, 11); line(g, "Close", shut(g, r), 0);
	/* a second fork */
	line(g, "Create", create(g, "Forks", d, 0x54736554), 0); line(g, "OpenRF", open(g, "Forks", d, 1, 3, &r), 0); line(g, " GetEOF", eof(g, r), 0);
	line(g, "Write", rw(g, 1, r, g->buf, 5000, 0, 0, &act), 0); line(g, "Write", rw(g, 1, r, g->buf, 3000, 0, 0, &act), 0); line(g, "Close", shut(g, r), 0);
	line(g, "OpenRF", open(g, "Forks", d, 1, 1, &r), 0); line(g, " GetEOF", eof(g, r), 8000); line(g, "Read", rw(g, 0, r, g->buf2, 3000, 1, 5000, &act), 0); line(g, " differs at", same(g->buf, g->buf2, 3000), 0); line(g, "Close", shut(g, r), 0);
	line(g, "GetCatInfo", info(g, "Forks", d), 0); p = g->pb; line(g, " second fork", L(64), 8000); line(g, " type", L(32), 0x54736554);
	/* names */
	line(g, "Create a/b", create(g, "a/b", d, 0x54736554), 0); line(g, "Create of 31 characters", create(g, "A name of thirty-one characters", d, 0x54455854), 0); line(g, "Create with a bullet", create(g, "\xA5 \xD2x\xD3", d, 0x54736554), 0);
	line(g, "GetCatInfo a/b", info(g, "a/b", d), 0); line(g, "GetCatInfo of 31", info(g, "A name of thirty-one characters", d), 0); line(g, " same with another case", info(g, "a NAME of thirty-one characters", d), 0);
	NEW("Forks", d); { const char *s = "\x4Forks 2"; g->buf2[0] = 7; for (i = 0; i < 7; i++) g->buf2[1 + i] = "Forks 2"[i]; (void)s; } L(28) = (u32)g->buf2; line(g, "Rename", OS(0xA20B, p, 0), 0);
	line(g, "GetCatInfo old", info(g, "Forks", d), -43); line(g, "GetCatInfo new", info(g, "Forks 2", d), 0); p = g->pb; line(g, " second fork", L(64), 8000);
	NEW("Forks 2", d); L(28) = (u32)g->buf2; for (i = 0; i < 7; i++) g->buf2[1 + i] = "FORKS 2"[i]; line(g, "Rename, case alone", OS(0xA20B, p, 0), 0);
	NEW("Forks 2", d); L(28) = (u32)g->buf2; g->buf2[0] = 8; for (i = 0; i < 8; i++) g->buf2[1 + i] = "Data One"[i]; line(g, "Rename to one there", OS(0xA20B, p, 0), -48);
	NEW("Inner", d); line(g, "DirCreate", OS(0xA260, p, 6), 0); d2 = L(48);
	NEW("Forks 2", d); L(36) = d2; line(g, "CatMove", OS(0xA260, p, 5), 0); line(g, "GetCatInfo there", info(g, "Forks 2", d2), 0); p = g->pb; line(g, " second fork", L(64), 8000); line(g, " by path", info(g, ":Mac Test:Inner:Forks 2", 2), 0); line(g, " by ::", info(g, "::Data One", d2), 0);
	line(g, "Delete a full folder", del(g, "Inner", d), -47); line(g, "Not there", info(g, "Nothing", d), -43); line(g, "No folder", info(g, ":Nowhere:x", d), -120);
	NEW("Data One", d); line(g, "SetFLock", OS(0xA241, p, 0), 0); line(g, "Delete a locked file", del(g, "Data One", d), -45); info(g, "Data One", d); line(g, " locked", g->pb[30] & 1, 1); line(g, "Open it to write", open(g, "Data One", d, 0, 3, &r), -54);
	line(g, "Open it, what may be", open(g, "Data One", d, 0, 0, &r), 0); line(g, "Write", rw(g, 1, r, g->buf, 5, 0, 0, &act), -61); shut(g, r); NEW("Data One", d); line(g, "RstFLock", OS(0xA242, p, 0), 0);
	/* by number */
	put(g, "In the folder:\r"); for (i = 1; i < 60; i++) { NEW(0, d); L(18) = (u32)g->nm; W(28) = i; e = OS(0xA260, p, 9); if (e) break; g->nm[1 + g->nm[0]] = 0; put(g, "  "); put(g, (char *)g->nm + 1); put(g, p[30] & 0x10 ? " folder\r" : " file\r"); } line(g, "GetCatInfo ends", e, -43); line(g, " count", i - 1, 6);
	NEW(0, d); W(28) = -1; L(18) = (u32)g->nm; line(g, "GetCatInfo of the folder", OS(0xA260, p, 9), 0); line(g, " count", W(52), 6); line(g, " name", g->nm[0], 8);
	put(g, "In the root:\r"); for (i = 1; i < 90; i++) { NEW(0, 2); L(18) = (u32)g->nm; W(28) = i; if (OS(0xA260, p, 9)) break; g->nm[1 + g->nm[0]] = 0; if (!(p[30] & 0x10)) { put(g, "  "); put(g, (char *)g->nm + 1); put(g, " "); g->buf2[4] = 0; *(u32 *)g->buf2 = L(32); put(g, (char *)g->buf2); put(g, "\r"); } }
	/* working directory, FSSpec, volume's answers */
	NEW(0, d); L(28) = 0x4552494B; line(g, "OpenWD", OS(0xA260, p, 1), 0); r = W(22); { s16 v = g->vol; g->vol = r; NEW("Data One", 0); line(g, "GetFileInfo by it", OS(0xA00C, p, 0), 0); NEW(0, 0); W(22) = r; line(g, "GetWDInfo", OS(0xA260, p, 7), 0); line(g, " folder", L(48) == d, 1); line(g, " volume", (s16)W(32), v); NEW(0, 0); line(g, "CloseWD", OS(0xA260, p, 2), 0); g->vol = v; }
	NEW("Data One", d); L(28) = (u32)g->buf2; line(g, "MakeFSSpec", OS(0xA260, p, 0x1B), 0); line(g, " folder", *(u32 *)(g->buf2 + 2) == d, 1); NEW("New One", d); L(28) = (u32)g->buf2; line(g, "MakeFSSpec, not there", OS(0xA260, p, 0x1B), -43);
	NEW(0, 0); L(32) = (u32)g->buf2; L(36) = 20; line(g, "GetVolParms", OS(0xA260, p, 0x30), 0); line(g, " count", L(40), 20);
	for (i = 0; i < 4; i++) { line(g, "Delete", i == 0 ? del(g, "Forks 2", d2) : i == 1 ? del(g, "Inner", d) : i == 2 ? del(g, "a/b", d) : del(g, "\xA5 \xD2x\xD3", d), 0); }
	NEW(0, 0); line(g, "FlushVol", OS(0xA013, p, 0), 0);
#if defined DIALOG || defined SPEED
out:
#endif
	put(g, "wrong: "); num(g, g->bad); put(g, "\r");
	del(g, "Results", 2); create(g, "Results", 2, 0x54455854);
	if (!open(g, "Results", 2, 0, 3, &r)) { rw(g, 1, r, g->out, g->n, 0, 0, &act); shut(g, r); }
	i = *(volatile u32 *)0x16A; while (*(volatile u32 *)0x16A - i < 90) __asm__ volatile (".word 0xA9B4" : : : "d0", "d1", "d2", "a0", "a1", "memory");
}
