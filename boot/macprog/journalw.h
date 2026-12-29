/* journal.h's other half: making such a file and writing into it. Only this program does that (disk.c, documents.c). */
#include "journal.h"
/* `more` blocks beyond the file's end, better as many again as there are, at most 1 MB */
static int jr_grow(struct jr *j, u32 more)
{
	u32 step = j->size < 2048 ? j->size : 2048, t;
	if (step < more) step = more;
	for (t = 0; t < 2; t++, step = more) if (JD(-456, j->fh, (j->size + step) * 512, -1) != ~0u) break;
	JD(-36, j->fh, 0, 0);
	if (!(j->fh = jr_file(j->name))) return 1;
	JD(-66, j->fh, 0, 1);
	t = JD(-66, j->fh, 0, -1) >> 9;
	if (t < j->size + more) return 1;
	j->size = t;
	return 0;
}
static int jr_make(struct jr *j, u32 blocks)
{
	u32 fh = JD(-30, (u32)j->name, 1006, 0);
	if (!fh) return 1;
	if (JD(-456, fh, blocks * 512, -1) == ~0u) { JD(-36, fh, 0, 0); JD(-72, (u32)j->name, 0, 0); return 1; }
	JD(-36, fh, 0, 0);
	if (!(j->fh = jr_file(j->name))) return 1;
	j->size = blocks; j->whole = 0;
	jr_first(j);
	return jr_header(j);
}
/* a group: b[5] on the block numbers, b + 128 the blocks */
static int jr_put(struct jr *j, u32 *b, u32 n, u32 point)
{
	if (!j->fh || (j->at + 1 + n > j->size && jr_grow(j, j->at + 1 + n - j->size))) return 1;
	if (j->whole) { j->whole = 0; if (jr_header(j)) return 1; }
	b[0] = JR_GROUP; b[1] = n; b[2] = point; b[3] = jr_sum(b + 128, n * 128); b[4] = j->chain; b[125] = b[126] = 0; b[127] = jr_sum(b, 127);
	if (jr_io(j->fh, 1, j->at, b, n + 1)) return 1;
	j->chain = b[127]; j->at += n + 1;
	return 0;
}
/* the end: everything up to j->at is a point's */
static void jr_close(struct jr *j)
{
	if (!j->fh) return;
	jr_flush(j->fh);
	if (!j->whole) { j->whole = 1; jr_header(j); }
	JD(-36, j->fh, 0, 0); j->fh = 0;
}
