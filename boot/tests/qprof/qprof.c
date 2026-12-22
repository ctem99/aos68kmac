/* qprof: a qemu TCG plugin that counts the instructions run at each logical address and the exceptions and interrupts
 * taken from each, for tests/qprof/gameprof.py (where a frame's time goes). Under qemu -icount the guest's time is instructions x 2^shift ns, so the counts are its time.
 *
 *   sh tests/qprof/build.sh <dir>             -> <dir>/libqprof.dylib (against the shared qemu's plugin header)
 *   qemu-system-m68k ... -plugin <dir>/libqprof.dylib,tick=...
 *
 * With tick=<addr>,cells=<addr>:<addr>:...,win=<settle>:<frames>:<count>,snap=<base>: at each run of tick (the
 * cartridge's vecs_service, from out/vecs.elf) the first cell (frames_c) is read; <settle> frames after the first one seen
 * the counts so far go to <base>.0, then every <frames> frames to <base>.1 to .<count>: "I <addr> <n>" for each address
 * run, "E <from> <to> <n>" for each exception and "Q <from> <to> <n>" for each interrupt (hexadecimal addresses), "C <values
 * of the cells>". gameprof.py takes the differences. poke=<addr>:<long>[:<addr>:<long>...]: written at the first tick.
 *
 * With blit=<addr>,render=<addr>,frames=<addr>,log=<file> (the cartridge's blit_start and vecs_render, its frames_c, from
 * out/vecs.elf) each blit is written to <file> as it starts, "B <frame> <h> <w>" and BLTCON0 to BLTADAT ($040-$074, read
 * through the writable alias $DFE000), and each render as "R <frame>"; with bend=<addr>[:<addr>...] (the instructions behind
 * the blit's work) "E <instructions>" once it is done.
 *
 * With pages=1 as well: the program's own loops over whole pages (every load and store made outside the cartridge).
 * "W <frame> <pc> <page> <kind> <source page> <instructions>" for each 4 KB page whose every word was stored again: kind C, each
 * word with the value last loaded from the same place of one other page; Z, one long all over; M, copied from one distance
 * that is no multiple of 4 KB; G, anything else. <instructions>: those run outside the cartridge for the page's stores, each
 * store with what ran since the one before it. Looked at when a page's first or last word is stored (<pc>: that store), and
 * for every page stored to when a frame ends (<pc> 0: not filled in the order of its addresses).
 *
 * With mem=<chip>:<lo>:<hi>[:<lo>:<hi>...] (the size of chip RAM; the address ranges of the renderer's code that reads the
 * planes) the data accesses of the program's own code (below the cartridge) are counted too. A plane shown is 32 bytes of
 * chip RAM that the renderer's code has read before. Each snapshot then has "M <addr> <bytes read from fast RAM> <written
 * there> <read from planes shown> <written there> <read from other chip RAM> <written there> <lowest, highest address read
 * in fast RAM> <lowest, highest plane address written>" and "B <addr> <the instruction's bytes>" for each address with a
 * count.
 *
 * With cia=<addr> (the cartridge's trace_ipl, chip.c) the reads of the CIAs' registers made outside the cartridge are counted. Each
 * snapshot then has "T <addr> <0 CIA-A, 1 CIA-B> <register> <IPL> <1: trapped> <n>"; a trapped read runs traced at IPL 7, its own IPL is
 * in trace_ipl.
 *
 * With conv=<addr>:<chip> (the cartridge's c2p_line, the size of chip RAM) each long a conversion takes is compared with the
 * same words when they were last converted, for the same planes at the same distances, wherever the line then stood on the
 * screen: what a chunky copy of the bitmaps, kept beside the screen, would hold already. "K <calls> <longs> <longs with a bit set> <longs as last converted> <those
 * with a bit set> <longs not written since then> <those with a bit set> <longs in no page written since> <those with a bit
 * set> <calls all of whose longs are as last converted> <the longs with a bit set in them> <plane longs read>". */
#include <glib.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <qemu-plugin.h>

QEMU_PLUGIN_EXPORT int qemu_plugin_version = QEMU_PLUGIN_VERSION;

#define NSLOT (1u << 21)                       /* instruction addresses counted at most (16 MB of counters) */

static struct qemu_plugin_scoreboard *sb;      /* one entry for the one vCPU: NSLOT counters */
static uint32_t slot_pc[NSLOT], nslot;
static GHashTable *slots, *excs, *irqs;        /* pc -> slot + 1; (from << 32 | to) -> count */
static GMutex lock;
static char *snap;
static uint64_t a_tick, a_cell[32];
static uint32_t ncell, npoke, poke[32], win_settle, win_len, win_n, win_at, win_i;
static int started;
static uint64_t a_blit, a_render, a_frames, a_bend[4];
static int nbend;
static struct qemu_plugin_scoreboard *tots;    /* uint64_t [2]: instructions run in all, and outside the cartridge */
static uint64_t blit_at;
static int pages;
static uint64_t total(int i) { return ((uint64_t *)qemu_plugin_scoreboard_find(tots, 0))[i]; }
static FILE *blog;
static struct qemu_plugin_register *r_sp;
struct macc { uint64_t n[6]; uint32_t rlo, rhi, wlo, whi; uint8_t code[22], len; };
static struct macc *macc;                      /* mem=: by slot */
static uint32_t m_chip, m_rng[16], nrng;
static uint8_t shown[1u << 18];                /* 32 bytes of chip RAM each, up to 8 MB */

/* the program's data access: u the slot */
static void on_mem(unsigned int vcpu, qemu_plugin_meminfo_t info, uint64_t va, void *u)
{
	struct macc *m = &macc[GPOINTER_TO_UINT(u)];
	uint32_t a = (uint32_t)va, n = 1u << qemu_plugin_mem_size_shift(info);
	int st = qemu_plugin_mem_is_store(info);
	if (a < m_chip) {
		if (!shown[a >> 5]) { m->n[4 + st] += n; return; }
		m->n[2 + st] += n;
		if (st) { if (a < m->wlo) m->wlo = a; if (a > m->whi) m->whi = a; }
	} else if (a < 0xA00000 || (a >= 0xC00000 && a < 0xD80000) || a >= 0x1000000) {
		m->n[st] += n;
		if (!st) { if (a < m->rlo) m->rlo = a; if (a > m->rhi) m->rhi = a; }
	}
}

/* the renderer reads a plane */
static void on_plane(unsigned int vcpu, qemu_plugin_meminfo_t info, uint64_t va, void *u)
{
	if (va < m_chip) shown[va >> 5] = 1;
}

/* conv=: a word (16 pixels) of plane p0 as last converted */
struct kept { uint16_t d[8]; uint32_t tag, when; };
static struct kept *kept;
static uint32_t *wr_at, *pg_at, k_chip, k_seq;   /* by chip RAM word, by page: the conversion after which it was last written */
#define NK 24
static uint64_t a_conv, kn[NK];
struct memo { uint32_t d[8], np; };
static struct memo *memo[10];
static const uint8_t mlg[10] = { 11, 12, 13, 14, 15, 16, 12, 14, 12, 14 };     /* 0-5 by address, 6-7 without the alignment, 8-9 rows of planes in turn closed up */

static void on_write(unsigned int vcpu, qemu_plugin_meminfo_t info, uint64_t va, void *u)
{
	uint32_t n = 1u << qemu_plugin_mem_size_shift(info);
	if (va >= k_chip) return;
	for (uint32_t a = (uint32_t)va >> 1, e = ((uint32_t)va + n + 1) >> 1; a < e && a < k_chip / 2; a++) wr_at[a] = k_seq;
	pg_at[va >> 12] = k_seq;
}

static uint32_t rd32(uint64_t a, GByteArray *b)
{
	if (!qemu_plugin_read_memory_vaddr(a, b, 4)) return 0xFFFFFFFFu;
	return (uint32_t)b->data[0] << 24 | b->data[1] << 16 | b->data[2] << 8 | b->data[3];
}

/* a read of a CIA page (CIA-A at odd addresses of $BFE000, CIA-B at even ones of $BFD000) by the instruction at pc u */
static uint64_t a_trace;
static struct qemu_plugin_register *r_ps;
static GHashTable *cias;                       /* pc << 16 | CIA << 12 | register << 8 | trapped << 4 | IPL -> count */
static void on_cia(unsigned int vcpu, qemu_plugin_meminfo_t info, uint64_t va, void *u)
{
	uint32_t a = (uint32_t)va & 0xFFFFFF, cia = a >> 12 == 0xBFD;
	if ((!cia && a >> 12 != 0xBFE) || qemu_plugin_mem_is_store(info)) return;
	g_autoptr(GByteArray) b = g_byte_array_new();
	if (!qemu_plugin_read_register(r_ps, b) || b->len < 2) return;
	uint32_t sr = b->data[b->len - 2] << 8 | b->data[b->len - 1], tr = sr >> 15;
	if (tr) { g_byte_array_set_size(b, 0); sr = rd32(a_trace, b) >> 16; }
	gpointer k = GSIZE_TO_POINTER((guint64)GPOINTER_TO_UINT(u) << 16 | cia << 12 | (a >> 8 & 15) << 8 | tr << 4 | (sr >> 8 & 7));
	g_mutex_lock(&lock);
	g_hash_table_insert(cias, k, GSIZE_TO_POINTER(GPOINTER_TO_SIZE(g_hash_table_lookup(cias, k)) + 1));
	g_mutex_unlock(&lock);
}

static void on_blit(unsigned int vcpu, void *u)
{
	g_autoptr(GByteArray) b = g_byte_array_new();
	if (!qemu_plugin_read_register(r_sp, b)) return;
	uint32_t sp = (uint32_t)b->data[0] << 24 | b->data[1] << 16 | b->data[2] << 8 | b->data[3];
	uint32_t fr = rd32(a_frames, b), h = rd32(sp + 4, b), w = rd32(sp + 8, b);
	fprintf(blog, "B %u %u %u", fr, h, w);
	if (qemu_plugin_read_memory_vaddr(0xDFE040, b, 0x36))
		for (int i = 0; i < 0x36; i += 2) fprintf(blog, " %02x%02x", b->data[i], b->data[i + 1]);
	fputc('\n', blog);
	blit_at = total(0);
}

/* c2p_line(out, base, p0, step, planes, n8, x32) at its first instruction */
static void on_conv(unsigned int vcpu, void *u)
{
	g_autoptr(GByteArray) b = g_byte_array_new();
	static uint8_t pl[8][4096];
	uint32_t arg[7], ad[8], np = 0, tag = 2166136261u, sp;
	if (!r_sp || !qemu_plugin_read_register(r_sp, b)) return;
	sp = (uint32_t)b->data[0] << 24 | b->data[1] << 16 | b->data[2] << 8 | b->data[3];
	for (int i = 0; i < 7; i++) arg[i] = rd32(sp + 4 + 4 * i, b);
	int32_t n = ((int32_t)arg[5] + 3) >> 2;
	if (n <= 0 || n > 1024 || !arg[3]) return;
	for (uint32_t p = arg[2]; p < arg[4] && np < 8; p += arg[3], np++) {
		ad[np] = rd32(arg[1] + 4 * p, b);
		if (ad[np] + 4 * n > k_chip || !qemu_plugin_read_memory_vaddr(ad[np], b, 4 * n)) return;
		memcpy(pl[np], b->data, 4 * n);
		tag = (tag ^ (ad[np] - ad[0])) * 16777619u;
	}
	if (!np) return;
	tag = ((tag ^ np) * 16777619u) | 1;
	k_seq++; kn[0]++; kn[11] += (uint64_t)n * np;
	uint64_t set_n = 0, whole = 1;
	uint32_t dl = np > 1 ? ad[1] - ad[0] : 0, il = dl && dl <= 1024;
	kn[23] += il;
	for (int al = 0; al < 2; al++) {
		uint32_t s0 = al ? 0 : ad[0] & 2, m = n + (s0 != 0);
		static uint8_t q[8][4200];
		for (uint32_t p = 0; p < np; p++) { if (!qemu_plugin_read_memory_vaddr(ad[p] - s0, b, 4 * m)) return; memcpy(q[p], b->data, 4 * m); }
		if (!al) kn[22] += m;
		for (int t = 0; t < 10; t++) {
			if ((t == 6 || t == 7) != al) continue;
			uint32_t x = (ad[0] - s0) >> 2;
			if (t >= 8 && il) { uint32_t pi = dl * np / 4; if (pi) x = x / pi * (dl / 4) + x % pi; }
			for (uint32_t i = 0; i < m; i++) {
				struct memo *e = &memo[t][(x + i) & ((1u << mlg[t]) - 1)];
				uint32_t v[8] = { 0 };
				for (uint32_t p = 0; p < np; p++) memcpy(&v[p], q[p] + 4 * i, 4);
				if (e->np == np && !memcmp(e->d, v, 4 * np)) kn[12 + t]++;
				memcpy(e->d, v, 4 * np); e->np = np;
			}
		}
	}
	for (int32_t i = 0; i < n; i++) {
		int set = 0, same = 1, clean = 1, pclean = 1;
		for (int h = 0; h < 2; h++) {
			struct kept *k = &kept[ad[0] / 2 + 2 * i + h];
			int known = k->tag == tag;
			if (!known) same = clean = pclean = 0;
			for (uint32_t p = 0; p < np; p++) {
				uint32_t w = ad[p] / 2 + 2 * i + h;
				uint16_t v = (uint16_t)(pl[p][4 * i + 2 * h] << 8 | pl[p][4 * i + 2 * h + 1]);
				if (v) set = 1;
				if (known && k->d[p] != v) same = 0;
				if (wr_at[w] >= k->when) clean = 0;
				if (pg_at[w >> 11] >= k->when) pclean = 0;
				k->d[p] = v;
			}
			k->tag = tag; k->when = k_seq;
		}
		kn[1]++; kn[2] += set; set_n += set;
		if (same) { kn[3]++; kn[4] += set; } else whole = 0;
		if (clean) { kn[5]++; kn[6] += set; }
		if (pclean) { kn[7]++; kn[8] += set; }
	}
	if (whole) { kn[9]++; kn[10] += set_n; }
}

static void on_render(unsigned int vcpu, void *u)
{
	g_autoptr(GByteArray) b = g_byte_array_new();
	fprintf(blog, "R %u\n", rd32(a_frames, b));
}

static void on_bend(unsigned int vcpu, void *u) { fprintf(blog, "E %" PRIu64 "\n", total(0) - blit_at); }

/* the program's stores by page: for each word its value, the distance to where that value was loaded from (NODELTA: from
 * nowhere) and the count of the program's instructions when it was stored (0: not since the page was last reported) */
#define PG_WORDS 2048
#define PG_AGE 1250000                         /* two frames of instructions (20 ms / 32 ns each): older stores are another pass */
#define NODELTA 0x80000000u
struct page { uint32_t delta[PG_WORDS], frame; uint16_t val[PG_WORDS]; uint64_t at[PG_WORDS]; uint32_t cost[PG_WORDS]; };
static struct page *pgs[1u << 20];
static GArray *touched;                        /* pages stored to in this frame */
static uint32_t cur_fr = 1;
static struct { uint32_t a; uint8_t n, b[16]; } ld[64];        /* the last loads */
static uint32_t ld_i;
static uint64_t st_at;                         /* the program's instructions at its last store */

static void page_look(uint32_t pg, uint32_t pc)
{
	struct page *p = pgs[pg];
	uint64_t now = total(1), cost = 0;
	int c = p->delta[0] != NODELTA, z = 1;
	for (int i = 0; i < PG_WORDS; i++) {
		if (!p->at[i] || now - p->at[i] > PG_AGE) return;
		cost += p->cost[i];
		c &= p->delta[i] == p->delta[0];
		z &= p->val[i] == p->val[i & 1];
	}
	fprintf(blog, "W %u %x %x %c %x %" PRIu64 "\n", cur_fr, pc, pg, z ? 'Z' : !c ? 'G' : p->delta[0] & 0xFFF ? 'M' : 'C',
		c ? pg - (p->delta[0] >> 12) : 0, cost);
	memset(p->at, 0, sizeof p->at);
}

static void on_pgmem(unsigned int vcpu, qemu_plugin_meminfo_t info, uint64_t va, void *u)
{
	uint32_t a = (uint32_t)va, n = 1u << qemu_plugin_mem_size_shift(info);
	uint8_t b[16];
	if ((a >= 0xA00000 && a < 0xC00000) || (a >= 0xD80000 && a < 0x1000000) || n > 16) return;
	qemu_plugin_mem_value v = qemu_plugin_mem_get_value(info);
	for (uint32_t i = 0; i < n; i++)
		b[n - 1 - i] = n == 16 ? (uint8_t)((i < 8 ? v.data.u128.low : v.data.u128.high) >> (i & 7) * 8)
			: (uint8_t)((n == 8 ? v.data.u64 : n == 4 ? v.data.u32 : n == 2 ? v.data.u16 : v.data.u8) >> i * 8);
	if (!qemu_plugin_mem_is_store(info)) {
		ld[ld_i & 63].a = a; ld[ld_i & 63].n = (uint8_t)n; memcpy(ld[ld_i++ & 63].b, b, n);
		return;
	}
	/* where the value came from: the latest load from the same place of a page, else the latest at all */
	uint32_t dl = NODELTA;
	for (uint32_t k = 1; k <= 64; k++) {
		uint32_t l = (ld_i - k) & 63;
		if (ld[l].n < n) continue;
		for (uint32_t o = 0; o + n <= ld[l].n; o += n) {
			uint32_t d = a - (ld[l].a + o);
			if (memcmp(ld[l].b + o, b, n) || !d) continue;
			if (!(d & 0xFFF)) { dl = d; k = 64; break; }
			if (dl == NODELTA) dl = d;
		}
	}
	uint32_t pc = GPOINTER_TO_UINT(u);
	uint64_t now = total(1);
	uint32_t cost = (uint32_t)MIN(now - st_at, PG_AGE);
	st_at = now;
	for (uint32_t i = 0; i < n; ) {
		uint32_t x = a + i, w = x >> 1 & (PG_WORDS - 1), pg = x >> 12 & 0xFFFFF;
		struct page *p = pgs[pg];
		if (!p) { p = pgs[pg] = g_new0(struct page, 1); p->frame = 0; }
		if (p->frame != cur_fr) { p->frame = cur_fr; g_array_append_val(touched, pg); }
		if ((x & 1) || i + 1 == n) {           /* a byte: the word is taken as stored */
			p->val[w] = x & 1 ? (uint16_t)((p->val[w] & 0xFF00) | b[i]) : (uint16_t)(b[i] << 8 | (p->val[w] & 0xFF));
			i++;
		} else { p->val[w] = (uint16_t)(b[i] << 8 | b[i + 1]); i += 2; }
		p->delta[w] = dl; p->at[w] = now; p->cost[w] = cost; cost = 0;
	}
	if (!(a & 0xFFF)) page_look(a >> 12 & 0xFFFFF, pc);           /* going down, and going up */
	if (!((a + n) & 0xFFF)) page_look((a + n - 1) >> 12 & 0xFFFFF, pc);
}

static void pages_frame(uint32_t fr)
{
	if (fr == cur_fr) return;
	for (guint i = 0; i < touched->len; i++) page_look(g_array_index(touched, uint32_t, i), 0);
	g_array_set_size(touched, 0);
	cur_fr = fr;
}

static void put_tab(FILE *f, GHashTable *t, char c)
{
	GHashTableIter it;
	gpointer k, v;
	g_hash_table_iter_init(&it, t);
	while (g_hash_table_iter_next(&it, &k, &v)) {
		guint64 x = GPOINTER_TO_SIZE(k);
		fprintf(f, "%c %x %x %" PRIu64 "\n", c, (unsigned)(x >> 32), (unsigned)x, (uint64_t)GPOINTER_TO_SIZE(v));
	}
}

static void snapshot(const char *path)
{
	char tmp[1100];
	snprintf(tmp, sizeof tmp, "%s.part", path);
	FILE *f = fopen(tmp, "w");
	if (!f) return;
	uint64_t *c = qemu_plugin_scoreboard_find(sb, 0);
	g_mutex_lock(&lock);
	for (uint32_t i = 0; i < nslot; i++)
		if (c[i]) fprintf(f, "I %x %" PRIu64 "\n", slot_pc[i], c[i]);
	for (uint32_t i = 0; macc && i < nslot; i++) {
		struct macc *m = &macc[i];
		if (!c[i] || !m->len) continue;
		if (m->n[0] | m->n[1] | m->n[2] | m->n[3] | m->n[4] | m->n[5]) {
			fprintf(f, "M %x", slot_pc[i]);
			for (int k = 0; k < 6; k++) fprintf(f, " %" PRIu64, m->n[k]);
			fprintf(f, " %x %x %x %x\n", m->rlo, m->rhi, m->wlo, m->whi);
		}
		fprintf(f, "B %x ", slot_pc[i]);
		for (int k = 0; k < m->len; k++) fprintf(f, "%02x", m->code[k]);
		fputc('\n', f);
	}
	put_tab(f, excs, 'E');
	put_tab(f, irqs, 'Q');
	if (a_trace) {
		GHashTableIter it;
		gpointer k, v;
		g_hash_table_iter_init(&it, cias);
		while (g_hash_table_iter_next(&it, &k, &v)) {
			guint64 x = GPOINTER_TO_SIZE(k);
			fprintf(f, "T %x %u %x %u %u %" PRIu64 "\n", (unsigned)(x >> 16), (unsigned)(x >> 12 & 1), (unsigned)(x >> 8 & 15), (unsigned)(x & 7),
			        (unsigned)(x >> 4 & 1), (uint64_t)GPOINTER_TO_SIZE(v));
		}
	}
	if (blog) fflush(blog);
	fprintf(f, "S %u %u\nC", nslot, NSLOT);
	g_autoptr(GByteArray) b = g_byte_array_new();
	for (uint32_t i = 0; i < ncell; i++) fprintf(f, " %u", rd32(a_cell[i], b));
	fputc('\n', f);
	if (kept) {
		fputc('K', f);
		for (int i = 0; i < NK; i++) fprintf(f, " %" PRIu64, kn[i]);
		fputc('\n', f);
	}
	g_mutex_unlock(&lock);
	fclose(f);
	rename(tmp, path);
}

static void on_tick(unsigned int vcpu, void *u)
{
	g_autoptr(GByteArray) b = g_byte_array_new();
	uint32_t fr = rd32(a_cell[0], b);
	if (pages) pages_frame(fr);
	if (!started) {
		started = 1; win_at = fr + win_settle;
		for (uint32_t i = 0; i + 1 < npoke; i += 2) {
			uint8_t v[4] = { poke[i + 1] >> 24, poke[i + 1] >> 16, poke[i + 1] >> 8, poke[i + 1] };
			g_byte_array_set_size(b, 0); g_byte_array_append(b, v, 4);
			if (!qemu_plugin_write_memory_vaddr(poke[i], b)) fprintf(stderr, "qprof: not written: %x\n", poke[i]);
		}
	}
	if (win_i > win_n || (int32_t)(fr - win_at) < 0) return;
	g_autofree char *p = g_strdup_printf("%s.%u", snap, win_i++);
	win_at += win_len;
	snapshot(p);
}

static void vcpu_init(unsigned int vcpu, void *u)
{
	g_autoptr(GArray) regs = qemu_plugin_get_registers();
	for (guint i = 0; i < regs->len; i++) {
		qemu_plugin_reg_descriptor *r = &g_array_index(regs, qemu_plugin_reg_descriptor, i);
		if (!strcmp(r->name, "sp") || !strcmp(r->name, "a7")) r_sp = r->handle;
		if (!strcmp(r->name, "ps") || !strcmp(r->name, "sr")) r_ps = r->handle;
	}
	if (!r_sp) fprintf(stderr, "qprof: no register sp\n");
	if (a_trace && !r_ps) fprintf(stderr, "qprof: no register ps\n");
}

static void vcpu_discon(unsigned int vcpu, enum qemu_plugin_discon_type type, uint64_t from, uint64_t to, void *u)
{
	GHashTable *t = type == QEMU_PLUGIN_DISCON_EXCEPTION ? excs : type == QEMU_PLUGIN_DISCON_INTERRUPT ? irqs : NULL;
	if (!t) return;
	gpointer k = GSIZE_TO_POINTER((guint64)(uint32_t)from << 32 | (uint32_t)to);
	g_mutex_lock(&lock);
	g_hash_table_insert(t, k, GSIZE_TO_POINTER(GPOINTER_TO_SIZE(g_hash_table_lookup(t, k)) + 1));
	g_mutex_unlock(&lock);
}

static void tb_trans(struct qemu_plugin_tb *tb, void *u)
{
	size_t n = qemu_plugin_tb_n_insns(tb);
	g_mutex_lock(&lock);
	for (size_t i = 0; i < n; i++) {
		struct qemu_plugin_insn *in = qemu_plugin_tb_get_insn(tb, i);
		uint32_t pc = (uint32_t)qemu_plugin_insn_vaddr(in);
		guint s = GPOINTER_TO_UINT(g_hash_table_lookup(slots, GUINT_TO_POINTER(pc)));
		if (!s) {
			if (nslot == NSLOT) continue;      /* full: this address goes uncounted */
			slot_pc[nslot] = pc;
			s = ++nslot;
			g_hash_table_insert(slots, GUINT_TO_POINTER(pc), GUINT_TO_POINTER(s));
		}
		if (blog && r_sp && (pc == a_blit || pc == a_render))
			qemu_plugin_register_vcpu_insn_exec_cb(in, pc == a_blit ? on_blit : on_render, QEMU_PLUGIN_CB_R_REGS, NULL);
		for (int k = 0; blog && k < nbend; k++) if (pc == a_bend[k]) qemu_plugin_register_vcpu_insn_exec_cb(in, on_bend, QEMU_PLUGIN_CB_NO_REGS, NULL);
		if (pc == a_tick) qemu_plugin_register_vcpu_insn_exec_cb(in, on_tick, QEMU_PLUGIN_CB_RW_REGS, NULL);
		if (kept) {
			if (pc == a_conv) qemu_plugin_register_vcpu_insn_exec_cb(in, on_conv, QEMU_PLUGIN_CB_R_REGS, NULL);
			qemu_plugin_register_vcpu_mem_cb(in, on_write, QEMU_PLUGIN_CB_NO_REGS, QEMU_PLUGIN_MEM_W, NULL);
		}
		if (macc && pc < 0xF00000) {               /* the program's code */
			struct macc *m = &macc[s - 1];
			if (!m->len) { m->len = (uint8_t)qemu_plugin_insn_data(in, m->code, sizeof m->code); m->rlo = m->wlo = ~0u; }
			qemu_plugin_register_vcpu_mem_cb(in, on_mem, QEMU_PLUGIN_CB_NO_REGS, QEMU_PLUGIN_MEM_RW, GUINT_TO_POINTER(s - 1));
		} else if (macc) {
			for (uint32_t k = 0; k + 1 < nrng; k += 2)
				if (pc >= m_rng[k] && pc < m_rng[k + 1]) {
					qemu_plugin_register_vcpu_mem_cb(in, on_plane, QEMU_PLUGIN_CB_NO_REGS, QEMU_PLUGIN_MEM_R, NULL);
					break;
				}
		}
		if (a_trace && r_ps && (pc < 0xF00000 || pc >= 0xF4DC00))
			qemu_plugin_register_vcpu_mem_cb(in, on_cia, QEMU_PLUGIN_CB_R_REGS, QEMU_PLUGIN_MEM_R, GUINT_TO_POINTER(pc));
		qemu_plugin_u64 e = { sb, (s - 1) * sizeof(uint64_t) };
		qemu_plugin_register_vcpu_insn_exec_inline_per_vcpu(in, QEMU_PLUGIN_INLINE_ADD_U64, e, 1);
		if (!blog) continue;
		int prog = pc < 0xF00000 || pc >= 0xF4DC00;     /* outside the cartridge, as gameprof.py place() has it */
		qemu_plugin_u64 t0 = { tots, 0 }, t1 = { tots, sizeof(uint64_t) };
		qemu_plugin_register_vcpu_insn_exec_inline_per_vcpu(in, QEMU_PLUGIN_INLINE_ADD_U64, t0, 1);
		if (prog) qemu_plugin_register_vcpu_insn_exec_inline_per_vcpu(in, QEMU_PLUGIN_INLINE_ADD_U64, t1, 1);
		if (prog && pages) qemu_plugin_register_vcpu_mem_cb(in, on_pgmem, QEMU_PLUGIN_CB_NO_REGS, QEMU_PLUGIN_MEM_RW, GUINT_TO_POINTER(pc));
	}
	g_mutex_unlock(&lock);
}

QEMU_PLUGIN_EXPORT int qemu_plugin_install(qemu_plugin_id_t id, const qemu_info_t *info, int argc, char **argv)
{
	for (int i = 0; i < argc; i++)
		if (!strncmp(argv[i], "tick=", 5)) a_tick = strtoull(argv[i] + 5, NULL, 16);
		else if (!strncmp(argv[i], "snap=", 5)) snap = g_strdup(argv[i] + 5);
		else if (!strncmp(argv[i], "win=", 4)) sscanf(argv[i] + 4, "%u:%u:%u", &win_settle, &win_len, &win_n);
		else if (!strncmp(argv[i], "cells=", 6)) for (char *p = argv[i] + 5; *p && ncell < 32; ) a_cell[ncell++] = strtoull(p + 1, &p, 16);
		else if (!strncmp(argv[i], "poke=", 5)) for (char *p = argv[i] + 4; *p && npoke < 32; ) poke[npoke++] = (uint32_t)strtoul(p + 1, &p, 16);
		else if (!strncmp(argv[i], "blit=", 5)) a_blit = strtoull(argv[i] + 5, NULL, 16);
		else if (!strncmp(argv[i], "render=", 7)) a_render = strtoull(argv[i] + 7, NULL, 16);
		else if (!strncmp(argv[i], "frames=", 7)) a_frames = strtoull(argv[i] + 7, NULL, 16);
		else if (!strncmp(argv[i], "bend=", 5)) for (char *p = argv[i] + 4; *p && nbend < 4; ) a_bend[nbend++] = strtoull(p + 1, &p, 16);
		else if (!strncmp(argv[i], "cia=", 4)) a_trace = strtoull(argv[i] + 4, NULL, 16);
		else if (!strncmp(argv[i], "pages=", 6)) pages = argv[i][6] == '1';
		else if (!strncmp(argv[i], "log=", 4)) blog = fopen(argv[i] + 4, "w");
		else if (!strncmp(argv[i], "conv=", 5)) {
			char *p = argv[i] + 5;
			a_conv = strtoull(p, &p, 16);
			k_chip = *p ? (uint32_t)strtoul(p + 1, &p, 16) : 0;
			kept = k_chip ? calloc(k_chip / 2 + 2048, sizeof *kept) : NULL;
			for (int m = 0; m < 10; m++) memo[m] = calloc(1u << mlg[m], sizeof **memo);
			wr_at = calloc(k_chip / 2 + 1, 4); pg_at = calloc((k_chip >> 12) + 1, 4);
			if (!kept || !wr_at || !pg_at) { fprintf(stderr, "qprof: conv=\n"); return -1; }
		}
		else if (!strncmp(argv[i], "mem=", 4)) {
			char *p = argv[i] + 4;
			m_chip = (uint32_t)strtoul(p, &p, 16);
			while (*p && nrng < 16) m_rng[nrng++] = (uint32_t)strtoul(p + 1, &p, 16);
			macc = calloc(NSLOT, sizeof *macc);
			if (!macc || m_chip > 0x800000) { fprintf(stderr, "qprof: mem=\n"); return -1; }
		}
	if (!a_tick || !ncell || !snap) { fprintf(stderr, "qprof: tick=, cells= and snap= needed\n"); return -1; }
	sb = qemu_plugin_scoreboard_new(NSLOT * sizeof(uint64_t));
	tots = qemu_plugin_scoreboard_new(2 * sizeof(uint64_t));
	touched = g_array_new(FALSE, FALSE, sizeof(uint32_t));
	slots = g_hash_table_new(NULL, NULL);
	excs = g_hash_table_new(NULL, NULL);
	irqs = g_hash_table_new(NULL, NULL);
	cias = g_hash_table_new(NULL, NULL);
	qemu_plugin_register_vcpu_init_cb(id, vcpu_init, NULL);
	qemu_plugin_register_vcpu_tb_trans_cb(id, tb_trans, NULL);
	qemu_plugin_register_vcpu_discon_cb(id, QEMU_PLUGIN_DISCON_EXCEPTION | QEMU_PLUGIN_DISCON_INTERRUPT, vcpu_discon, NULL);
	return 0;
}
