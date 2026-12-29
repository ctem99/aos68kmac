/* Disk cache with read-ahead for macscsi.device (docs/devices.md "Disk cache"). A module of the boot disk
 * (cart/bootmenu/bm_calls.h BMOD_DCACHE), loaded into fast RAM at each cold start, unless Memory Options has it off, and kept.
 *
 * Place: below the units. cart/scsi.c rw_unit calls dc_rw for each read and write of a drive's blocks, after partitions, Mac
 * volumes and image files are worked out, so a block has one copy whichever unit shows it (key: SCSI ID and block of the
 * drive). dc_rw runs in the device task alone, one call at a time.
 *
 * Reads: blocks kept are copied from here; the rest of the request goes to the drive in one command and is kept. A request that
 * goes on where one of the last STREAMS requests of that drive ended is one read in order: a command for it takes blocks behind
 * it along, AHEAD_MIN bytes at first and twice as many each time, up to AHEAD_MAX, for requests of up to SHORT bytes: a longer one
 * needs a command of its own anyway, and blocks ahead would only be copied. No other read takes more than was asked for, and nothing
 * is read in the background. Past the cache, straight into the caller's memory: a request of BIG bytes or more, and one longer than
 * SHORT in a read in order that has gone beyond a quarter of the cache (a long file, which would push everything else out). What is
 * kept of those blocks is the same as on the medium, since writes reach both. A command with blocks ahead that fails is
 * sent again without them.
 * Writes: to the drive at once; what is kept of those blocks is changed after the command has succeeded, and dropped after it has
 * failed. No data waits here.
 * Everything else that can change a medium: cart/scsi.c esp_cmd_dir, through which each command to the bus goes, sets stale[id]
 * for a command not known to leave the medium alone (HD_SCSICMD of a program, crash records and save states written at a tick, a
 * medium loaded or ejected) and for CHECK CONDITION (a changed medium, a reset); CMD_CLEAR sets it, too. The drive's blocks are
 * dropped at the next call, before anything is read from here.
 *
 * Memory: one block of fast RAM, taken at a read: a sixteenth of the free fast RAM, 128 KB to 8 MB, from the top of a memory region
 * (MEMF_REVERSE), never at the cost of other programs' memory (MEMF_NO_EXPUNGE). exec's low memory handler (version 39 on) gives it
 * back whole when an AllocMem would fail; it is taken again RETAKE frames later at the earliest. An exec without low memory
 * handlers: a 32nd, given back when less than that is left free, looked at once a second while reads go to a drive.
 * It is in no save state (own_add). */
#include "../cart/bootmenu/bm_calls.h"
#include "diskcache.h"
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef int s32;
typedef u32 __attribute__((may_alias)) u32a;
#define L32(a) (*(volatile u32 *)(a))
#define W16(a) (*(volatile u16 *)(a))

#define LINE_SHIFT 12                      /* a line: 4 KB, up to 8 blocks, each with a bit when it is kept */
#define LINE       (1u << LINE_SHIFT)
#define STREAMS    8
#define AHEAD_MIN  0x1000u
#define AHEAD_MAX  0x8000u
#define BIG        0x10000u
#define SHORT      0x2000u
#define CACHE_MIN  0x20000u
#define CACHE_MAX  0x800000u
#define RETAKE     1500u                   /* frames of 1/50 s */
#define NO_ID      0xFF

#define MEMF_FAST       4u                 /* exec/memory.h */
#define MEMF_CHIP       2u
#define MEMF_REVERSE    0x40000u
#define MEMF_NO_EXPUNGE 0x80000000u

struct line { u32 key; u16 hash, prev, next; u8 id, valid; };     /* key: block of the drive >> the line's blocks */
struct stream { u32 next, ahead, run; u8 id; };       /* run: bytes read in order */

static const struct bm_calls *bmc;
static const struct dc_cart *ct;
static struct line *ln;                    /* 1 to n; 0 the head of the list, last used first */
static u16 *hash;
static u8  *mem, *data, *stage;            /* data: line i at data + i * LINE */
static u32 size, n, mask, stage_len, tried, looked, kept[8];
static u8  shifts[8];
static struct stream st[STREAMS];          /* the last one used first */
static volatile u8 busy;                   /* dc_rw at work: the low memory handler leaves the memory */
static u8  handler, asked;
#define cnt ct->cnt
#define FRAMES (*bmc->frames_c)

static u32 ex(int lvo, u32 d0, u32 d1, u32 a0, u32 a1)
{
	u32 r[6];
	r[0] = d0; r[1] = d1; r[2] = a0; r[3] = a1; r[4] = r[5] = 0;
	return bmc->lvo_call(L32(4), lvo, r);
}
#define AllocMem(s, f) ex(-198, s, f, 0, 0)
#define FreeMem(p, s)  ex(-210, s, 0, 0, p)
#define AvailMem(f)    ex(-216, 0, f, 0, 0)

/* ---------------- lines ---------------- */
static inline u32 place(u32 id, u32 key) { return (key ^ key >> 9 ^ id << 7) & mask; }
static u32 find(u32 id, u32 key)
{
	u32 i = hash[place(id, key)];
	while (i && (ln[i].key != key || ln[i].id != id)) i = ln[i].hash;
	return i;
}
static inline void link(u32 i, u32 after)
{
	u32 b = ln[after].next;
	ln[i].prev = (u16)after; ln[i].next = (u16)b;
	ln[after].next = (u16)i; ln[b].prev = (u16)i;
}
static inline void unlink(u32 i) { ln[ln[i].prev].next = ln[i].next; ln[ln[i].next].prev = ln[i].prev; }
static inline void first(u32 i) { if (ln[0].next != i) { unlink(i); link(i, 0); } }
static void forget(u32 i)                  /* line i holds nothing: the next one to be taken */
{
	u16 *p;
	if (ln[i].id == NO_ID) return;
	for (p = &hash[place(ln[i].id, ln[i].key)]; *p != i; p = &ln[*p].hash) ;
	*p = ln[i].hash;
	kept[ln[i].id]--;
	ln[i].id = NO_ID; ln[i].valid = 0;
	unlink(i); link(i, ln[0].prev);
}
static u32 make(u32 id, u32 key)
{
	u32 i = ln[0].prev, h;
	forget(i);
	h = place(id, key);
	ln[i].key = key; ln[i].id = (u8)id; ln[i].hash = hash[h];
	hash[h] = (u16)i;
	kept[id]++;
	first(i);
	return i;
}
static void drop_all(u32 id)
{
	u32 i;
	for (i = 0; i < STREAMS; i++) if (st[i].id == id) st[i].id = NO_ID;
	if (!mem || !kept[id]) return;
	cnt[DC_DROPS]++;
	for (i = 1; i <= n; i++) if (ln[i].id == id) forget(i);
}

static void copy(u8 *d, const u8 *s, u32 bytes)      /* whole 512-byte blocks */
{
	u32a *a = (u32a *)d;
	const u32a *b = (const u32a *)s;
	for (bytes >>= 5; bytes; bytes--) {
		a[0] = b[0]; a[1] = b[1]; a[2] = b[2]; a[3] = b[3];
		a[4] = b[4]; a[5] = b[5]; a[6] = b[6]; a[7] = b[7];
		a += 8; b += 8;
	}
}

/* the blocks [l, l + c) in the lines. GET: into p, up to the first one not kept; PUT: kept from p; SET: from p where the line is there;
 * DROP: no longer kept. The blocks done */
enum { GET, PUT, SET, DROP };
static u32 lines(int what, u32 id, u32 sh, u32 l, u32 c, u8 *p)
{
	u32 k = LINE_SHIFT - sh, m = (1u << k) - 1, done = 0;
	while (done < c) {
		u32 off = l & m, x = m + 1 - off, i = find(id, l >> k), bits;
		if (x > c - done) x = c - done;
		bits = ((1u << x) - 1) << off;
		if (what == GET) {
			u32 y;
			if (!i) break;
			for (y = 0; y < x && ln[i].valid >> (off + y) & 1; y++) ;
			if (!y) break;
			copy(p, data + (i << LINE_SHIFT) + (off << sh), y << sh);
			first(i);
			done += y;
			if (y < x) break;
			l += x; p += x << sh;
			continue;
		}
		if (what == DROP) { if (i) ln[i].valid &= (u8)~bits; }
		else if (i || what == PUT) {
			if (!i) i = make(id, l >> k);
			else if (what == PUT) first(i);
			copy(data + (i << LINE_SHIFT) + (off << sh), p, x << sh);
			ln[i].valid |= (u8)bits;
		}
		done += x; l += x; p += x << sh;
	}
	return done;
}

/* ---------------- memory ---------------- */
static void give(void)
{
	u8 *p = mem;
	if (!p) return;
	mem = 0;
	tried = FRAMES; asked = 1;
	cnt[DC_BYTES] = 0; cnt[DC_GIVEN]++;
	bmc->own_del((u32)p);
	FreeMem((u32)p, size);
}
static void take(void)
{
	u32 i, h, most;
	u8 *p = 0;
	if (asked && FRAMES - tried < RETAKE) return;
	tried = FRAMES; asked = 1;
	size = AvailMem(MEMF_FAST) >> (handler ? 4 : 5) & ~0xFFFFu;
	if (size > CACHE_MAX) size = CACHE_MAX;
	for (most = AvailMem(MEMF_FAST | 0x20000) >> 1; size >= CACHE_MIN; size = size >> 1 & ~0xFFFFu)      /* MEMF_LARGEST */
		if (size <= most && (p = (u8 *)AllocMem(size, MEMF_FAST | MEMF_REVERSE | (handler ? MEMF_NO_EXPUNGE : 0)))) break;
	if (!p) return;
	stage_len = size >= 8 * BIG ? BIG : size >> 3;
	for (h = 64; h * LINE < size; h <<= 1) ;
	/* stage, hash, lines' records (0 to n), data */
	n = (size - stage_len - h * 2 - sizeof *ln - 16) / (LINE + sizeof *ln);
	stage = p; hash = (u16 *)(p + stage_len); ln = (struct line *)(hash + h);
	data = p + size - (n + 1) * LINE;
	mask = h - 1;
	for (i = 0; i < h; i++) hash[i] = 0;
	for (i = 0; i <= n; i++) {
		ln[i].id = NO_ID; ln[i].valid = 0;
		ln[i].prev = (u16)(i ? i - 1 : n); ln[i].next = (u16)(i < n ? i + 1 : 0);
	}
	for (i = 0; i < 8; i++) kept[i] = 0;
	bmc->own_add((u32)p, size);
	cnt[DC_BYTES] = size;
	mem = p;
}

/* exec's low memory handler (exec.library AddMemHandler): a0 struct MemHandlerData, under Forbid in the task whose AllocMem found
 * nothing. Returns 1, MEM_TRY_AGAIN, or 0, MEM_DID_NOTHING. While dc_rw works its memory stays: only a task above the device task's
 * priority (10) can ask then */
u32 dc_low(const u32 *mh)
{
	if (!mem || busy || mh[1] & MEMF_CHIP) return 0;
	give();
	return 1;
}
extern u8 dc_low_entry[];
__asm__(".text\n\t.even\ndc_low_entry:\n\tmove.l %a0,-(%sp)\n\tbsr.w dc_low\n\taddq.l #4,%sp\n\trts");
static struct { u32 succ, pred; u8 type, pri; const char *name; const void *data; const u8 *code; } __attribute__((packed)) low;   /* struct Interrupt */

/* ---------------- reads and writes ---------------- */
/* the read in order that [l, l + c) goes on with, at the front of st; a new one there otherwise (its ahead ~0) */
static struct stream *order(u32 id, u32 l, u32 c)
{
	struct stream s = { 0, ~0u, 0, 0 };
	u32 i, j;
	for (i = 0; i < STREAMS - 1; i++) if (st[i].id == id && st[i].next == l) break;
	if (st[i].id == id && st[i].next == l) { s = st[i]; if (s.ahead == ~0u) s.ahead = 0; }
	for (j = i; j; j--) st[j] = st[j - 1];
	s.id = (u8)id; s.next = l + c;
	st[0] = s;
	return st;
}

static int rw(void *u, u32 id, int write, u32 l, u32 c, u8 *buf, u32 *act, u32 sh, u32 total)
{
	struct stream *s;
	u32 got, ahead = 0, a = 0;
	int r, brief;
	if (ct->stale[id] || shifts[id] != sh) {        /* cleared first: a tick may set it again */
		ct->stale[id] = 0; shifts[id] = (u8)sh;
		drop_all(id);
	}
	if (write) {
		r = ct->bus(u, 1, l, c, buf, act);
		if (mem) lines(r ? DROP : SET, id, sh, l, c, buf);
		return r;
	}
	cnt[DC_READS]++;
	s = order(id, l, c);
	if (s->run <= CACHE_MAX) s->run += c << sh;
	if (c >= BIG >> sh) goto straight;
	if (!mem) take();
	else if (!handler && FRAMES - looked >= 50) { looked = FRAMES; if (AvailMem(MEMF_FAST) < size) give(); }
	if (!mem || (c > SHORT >> sh && s->run > size >> 2)) goto straight;
	brief = c <= SHORT >> sh;
	got = lines(GET, id, sh, l, c, buf);
	l += got; c -= got; buf += got << sh; *act += got << sh;
	if (!c) { cnt[DC_HITS]++; return 0; }
	if (brief && s->ahead != ~0u) {
		s->ahead = !s->ahead ? AHEAD_MIN : s->ahead < AHEAD_MAX ? s->ahead << 1 : AHEAD_MAX;
		ahead = s->ahead >> sh;
		if (c + ahead > stage_len >> sh) ahead = c < stage_len >> sh ? (stage_len >> sh) - c : 0;
		if (!total || l + c >= total) ahead = 0;
		else if (ahead > total - l - c) ahead = total - l - c;
		if (ahead < c) ahead = 0;
	}
	if (ahead) {
		cnt[DC_CMDS]++;
		if (!ct->bus(u, 0, l, c + ahead, stage, &a)) {
			cnt[DC_AHEAD] += ahead << (sh - 9);
			copy(buf, stage, c << sh);
			*act += c << sh;
			lines(PUT, id, sh, l, c + ahead, stage);
			return 0;
		}
	}
	cnt[DC_CMDS]++;
	if (!(r = ct->bus(u, 0, l, c, buf, act))) lines(PUT, id, sh, l, c, buf);
	return r;
straight:
	cnt[DC_CMDS]++;
	return ct->bus(u, 0, l, c, buf, act);
}
static int dc_rw(void *u, u32 id, int write, u32 l, u32 c, u8 *buf, u32 *act, u32 sh, u32 total)
{
	int r;
	busy = 1;
	if (cnt[DC_ON]) r = rw(u, id & 7, write, l, c, buf, act, sh, total);
	else {                                           /* switched off: nothing is kept that a write would have to reach */
		if (mem) { give(); asked = 0; }          /* on again: memory taken at the next read */
		r = ct->bus(u, write, l, c, buf, act);
	}
	busy = 0;
	return r;
}

dc_rw_t __attribute__((section(".text.entry"))) bm_main(const struct bm_calls *b)
{
	u32 i;
	if (b->magic != BMC_MAGIC || b->version < 15) return 0;
	bmc = b; ct = b->dc_cart;
	for (i = 0; i < STREAMS; i++) st[i].id = NO_ID;
	if (W16(L32(4) + 20) >= 39) {                    /* lib_Version: AddMemHandler, MEMF_NO_EXPUNGE */
		low.type = 2; low.pri = 50;                  /* NT_INTERRUPT; before RAMLIB (priority 0), which would take libraries away */
		low.name = "macscsi.device cache"; low.code = dc_low_entry;
		ex(-774, 0, 0, 0, (u32)&low);
		handler = 1;
	}
	cnt[DC_ON] = 1;
	return dc_rw;
}
