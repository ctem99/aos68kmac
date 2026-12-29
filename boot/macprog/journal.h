/* A file that takes blocks in groups and is whole after a stop at any place: the layer over a Mac volume, and what is on its way into the
 * Documents image (disk.c, documents.c; macfs/filedev.c finishes the latter where a stop has left it). Included with JD(offset, d1, d2, d3)
 * defined, a call of dos.library.
 *
 * | Block       | Contents                                                                                                                        |
 * | 0           | header: JR_HEAD, generation, sum of the volume's block 2 below the groups, the volume's sum, user, whole, era; long 127 the sum of the rest |
 * | from 1      | groups, one behind the other: a head, then up to 120 blocks                                                                     |
 * | a head      | JR_GROUP, count, 1 = a point, sum of the blocks, sum of the head before (the first: jr_seed), the block numbers; long 127 its own sum |
 *
 * A group counts when its sums are right and it is followed, or is itself, a point: a state in which the Mac OS had written everything of the volume. So a
 * group half written, or one of an earlier generation behind the end, is never taken. whole: the program that wrote it has come to its end, the blocks'
 * sums need not be looked at.
 * The file never grows. The Fast File System writes a file's last block of block numbers, with the link to the next one, before that next one: a stop
 * just then leaves a file, and with it a volume, that the next start cannot validate. That holds for each new file of any program; so a file is made at once with room to
 * spare, seldom, and a larger one beside it (journalw.h jr_new; era tells the later one), and what is written into it changes nothing of the filesystem's. */
#define JR_HEAD   0x4D504A31
#define JR_GROUP  0x4D504731
#define JR_MAX    120
#define JR_BUF    ((JR_MAX + 1) * 512)
struct jr { char name[60]; u32 fh, gen, base, id, user, whole, era, at, size, chain, last2; };

static u32 jr_sum(const u32 *p, u32 n) { u32 c = 0x4D61634F; while (n--) c = (c << 1 | c >> 31) + *p++; return c; }
static int jr_io(u32 fh, int write, u32 block, void *b, u32 n)
{
	return JD(-66, fh, block * 512, -1) == ~0u || JD(write ? -48 : -42, fh, (u32)b, n * 512) != n * 512;
}
/* everything written to a file is on the disk: ACTION_FLUSH to its filesystem (dos/dosextens.h: fh_Type at 8) */
static void jr_flush(u32 fh) { u32 port = *(u32 *)((fh << 2) + 8); if (port) JD(-240, port, 27, 0); }
/* open for this program alone (ChangeMode, CHANGE_FH, EXCLUSIVE_LOCK; 209: a filesystem that does not know the packet) */
static u32 jr_file(const char *name)
{
	u32 fh = JD(-30, (u32)name, 1005, 0);
	if (fh && !JD(-450, 1, fh, -1) && JD(-132, 0, 0, 0) != 209) { JD(-36, fh, 0, 0); fh = 0; }
	return fh;
}
static u32 jr_seed(struct jr *j) { u32 s[3]; s[0] = j->gen; s[1] = j->base; s[2] = j->id; return jr_sum(s, 3); }
static void jr_first(struct jr *j) { j->at = 1; j->chain = jr_seed(j); }
static int jr_header(struct jr *j)
{
	u32 h[128], i;
	for (i = 0; i < 128; i++) h[i] = 0;
	h[0] = JR_HEAD; h[1] = j->gen; h[2] = j->base; h[3] = j->id; h[4] = j->user; h[5] = j->whole; h[6] = j->era; h[127] = jr_sum(h, 127);
	if (jr_io(j->fh, 1, 0, h, 1)) return 1;
	jr_flush(j->fh);
	return 0;
}
/* 0: the file is there and one of these */
static int jr_open(struct jr *j)
{
	u32 h[128];
	if (!(j->fh = jr_file(j->name))) return 1;
	JD(-66, j->fh, 0, 1);
	j->size = JD(-66, j->fh, 0, -1) >> 9;
	if (jr_io(j->fh, 0, 0, h, 1) || h[0] != JR_HEAD || h[127] != jr_sum(h, 127)) { JD(-36, j->fh, 0, 0); j->fh = 0; return 2; }
	j->gen = h[1]; j->base = h[2]; j->id = h[3]; j->user = h[4]; j->whole = h[5]; j->era = h[6];
	jr_first(j);
	return 0;
}
/* the group at j->at into b (JR_BUF bytes), j->at behind it. 0: there is none */
static int jr_next(struct jr *j, u32 *b)
{
	u32 n;
	if (j->at >= j->size || jr_io(j->fh, 0, j->at, b, 1) || b[0] != JR_GROUP || b[4] != j->chain || (n = b[1]) > JR_MAX || j->at + 1 + n > j->size ||
	    b[127] != jr_sum(b, 127)) return 0;
	if (!j->whole && n && (jr_io(j->fh, 0, j->at + 1, b + 128, n) || jr_sum(b + 128, n * 128) != b[3])) return 0;
	j->at += 1 + n; j->chain = b[127];
	return 1;
}
/* j->at behind the last point; last2: the sum of block 2 as the groups up to there leave it, 0 without one */
static void jr_scan(struct jr *j, u32 *b)
{
	u32 at, chain, l2 = 0, i;
	jr_first(j); at = 1; chain = j->chain; j->last2 = 0;
	while (jr_next(j, b)) {
		if (!j->whole) for (i = 0; i < b[1]; i++) if (b[5 + i] == 2) l2 = jr_sum(b + 128 + i * 128, 128);
		if (b[2] & 1) { at = j->at; chain = j->chain; j->last2 = l2; }
	}
	j->at = at; j->chain = chain;
}
/* no group counts any more; base: the volume's block 2 from now on */
static int jr_reset(struct jr *j, u32 base) { j->gen++; j->base = base; j->whole = 0; jr_first(j); return jr_header(j); }
/* the groups up to j->at into the image: runs of blocks at their places, then the file is empty. The image's block 2 must be as it was before the groups or as
 * they leave it: else somebody has written there since, and they do not fit. 0 done, 1 an error (all stays), 2 they did not fit */
static __attribute__((unused)) int jr_apply(struct jr *j, u32 img, u32 *b, int check)
{
	u32 end = j->at, i, n, m[128], s;
	if (end == 1) return 0;
	if (jr_io(img, 0, 2, m, 1)) return 1;
	if (check && (s = jr_sum(m, 128)) != j->base && s != j->last2) return jr_reset(j, s) ? 1 : 2;
	jr_first(j);
	while (j->at < end) {
		if (!jr_next(j, b) || (j->whole && b[1] && jr_io(j->fh, 0, j->at - b[1], b + 128, b[1]))) { j->at = end; return 1; }
		for (i = 0; i < b[1]; i += n) {
			for (n = 1; i + n < b[1] && b[5 + i + n] == b[5 + i] + n; n++) ;
			if (jr_io(img, 1, b[5 + i], b + 128 + i * 128, n)) { u32 c = j->chain; while (j->at < end && jr_next(j, b)) c = j->chain; j->at = end; j->chain = c; return 1; }
		}
	}
	jr_flush(img);
	return jr_io(img, 0, 2, m, 1) || jr_reset(j, jr_sum(m, 128));
}
