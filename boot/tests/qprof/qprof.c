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
 * out/vecs.elf) each blit is written to <file> as it starts, "B <frame> <h> <w>" and BLTCON0 to BLTDMOD ($040-$066, read
 * through the writable alias $DFE000), and each render as "R <frame>". */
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
static uint64_t a_blit, a_render, a_frames;
static FILE *blog;
static struct qemu_plugin_register *r_sp;

static uint32_t rd32(uint64_t a, GByteArray *b)
{
	if (!qemu_plugin_read_memory_vaddr(a, b, 4)) return 0xFFFFFFFFu;
	return (uint32_t)b->data[0] << 24 | b->data[1] << 16 | b->data[2] << 8 | b->data[3];
}

static void on_blit(unsigned int vcpu, void *u)
{
	g_autoptr(GByteArray) b = g_byte_array_new();
	if (!qemu_plugin_read_register(r_sp, b)) return;
	uint32_t sp = (uint32_t)b->data[0] << 24 | b->data[1] << 16 | b->data[2] << 8 | b->data[3];
	uint32_t fr = rd32(a_frames, b), h = rd32(sp + 4, b), w = rd32(sp + 8, b);
	fprintf(blog, "B %u %u %u", fr, h, w);
	if (qemu_plugin_read_memory_vaddr(0xDFE040, b, 0x28))
		for (int i = 0; i < 0x28; i += 2) fprintf(blog, " %02x%02x", b->data[i], b->data[i + 1]);
	fputc('\n', blog);
}

static void on_render(unsigned int vcpu, void *u)
{
	g_autoptr(GByteArray) b = g_byte_array_new();
	fprintf(blog, "R %u\n", rd32(a_frames, b));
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
	put_tab(f, excs, 'E');
	put_tab(f, irqs, 'Q');
	if (blog) fflush(blog);
	fprintf(f, "S %u %u\nC", nslot, NSLOT);
	g_autoptr(GByteArray) b = g_byte_array_new();
	for (uint32_t i = 0; i < ncell; i++) fprintf(f, " %u", rd32(a_cell[i], b));
	fputc('\n', f);
	g_mutex_unlock(&lock);
	fclose(f);
	rename(tmp, path);
}

static void on_tick(unsigned int vcpu, void *u)
{
	g_autoptr(GByteArray) b = g_byte_array_new();
	uint32_t fr = rd32(a_cell[0], b);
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
	}
	if (!r_sp) fprintf(stderr, "qprof: no register sp\n");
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
		if (pc == a_tick) qemu_plugin_register_vcpu_insn_exec_cb(in, on_tick, QEMU_PLUGIN_CB_RW_REGS, NULL);
		qemu_plugin_u64 e = { sb, (s - 1) * sizeof(uint64_t) };
		qemu_plugin_register_vcpu_insn_exec_inline_per_vcpu(in, QEMU_PLUGIN_INLINE_ADD_U64, e, 1);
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
		else if (!strncmp(argv[i], "log=", 4)) blog = fopen(argv[i] + 4, "w");
	if (!a_tick || !ncell || !snap) { fprintf(stderr, "qprof: tick=, cells= and snap= needed\n"); return -1; }
	sb = qemu_plugin_scoreboard_new(NSLOT * sizeof(uint64_t));
	slots = g_hash_table_new(NULL, NULL);
	excs = g_hash_table_new(NULL, NULL);
	irqs = g_hash_table_new(NULL, NULL);
	qemu_plugin_register_vcpu_init_cb(id, vcpu_init, NULL);
	qemu_plugin_register_vcpu_tb_trans_cb(id, tb_trans, NULL);
	qemu_plugin_register_vcpu_discon_cb(id, QEMU_PLUGIN_DISCON_EXCEPTION | QEMU_PLUGIN_DISCON_INTERRUPT, vcpu_discon, NULL);
	return 0;
}
