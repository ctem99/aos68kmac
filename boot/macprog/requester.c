/* AmigaOS' file requester (asl.library) in place of the Mac's open and save dialogs. From the gate before _Pack3 (saves.c), when the setting FILEREQUESTER is AMIGA and the
 * call leaves the dialog as it is: no dialog hook, no event filter, no dialog of the program's own (Inside Macintosh: Files, "Standard File Package"). Else the Mac's dialog
 * comes, with the Amiga's volumes in it (drives.c).
 *
 * | Who                         | What                                                                                                                     |
 * | the Mac task, in the gate   | waits until the requester is answered, and does meanwhile what the two others ask of the Mac's File Manager (struct want) |
 * | a process "Mac requester"   | AslRequest, the questions behind it; its filter hook asks for each file whether the program takes it                     |
 * | a process "Mac disks"       | a file system, for as long as the requester is open: the Mac's disks as the Mac OS sees them, with what is in their layers, and Documents, |
 * |                             | whose image AmigaOS does not read while a Mac OS has it. Read alone, names and lengths, no contents                       |
 *
 * So nobody but the Mac OS touches Documents or a layer while the requester shows them. A Mac disk that AmigaOS shows by itself (L:MacFileSystem) is not shown twice, unless
 * its layer holds files of a Mac program: then it is there as "NAME (Mac)" too. */
#include <exec/types.h>
#include <exec/semaphores.h>
#include <dos/dosextens.h>
#include <intuition/intuition.h>
#include "macprog.h"
#include "settings.h"
int ci_eq(const char *a, const char *b); void mac_name_to_latin(const u8 *s, int n, char *out, int max);       /* ../macfs/charset.c */
void to_mac(const char *s, u8 *m, u32 max); int mac_eq(const u8 *a, const u8 *b);
u32 drives_path(u32 vcb, u32 dir, char *to, u32 max); void drives_want(const char *latin); int drives_ours(u32 vcb);       /* drives.c */
#define Signal(t, s)    exec(-324, s, 0, 0, (u32)(t))
#define Wait(s)         exec(-318, s, 0, 0, 0)
#define FindTask()      exec(-294, 0, 0, 0, 0)
#define S_DONE  0x20000
#define TAG     0x80000000u
#define PV      16
static int len(const char *s) { int n = 0; while (s[n]) n++; return n; }
static void cpy(char *d, const char *s) { while ((*d++ = *s++)) ; }
static void cat(char *d, const char *s, u32 max) { u32 n = len(d); while (*s && n < max - 1) d[n++] = *s++; d[n] = 0; }

/* the disks shown: by the Mac's volume number */
static struct pv { s16 ref; u8 on; char name[40], real[32]; struct MsgPort port; struct DeviceList *dl; } pv[PV]; static u32 pv_n;
/* the job, from the Mac task to the requester's process and back */
static struct { u8 save, any; s16 types; u32 type[32]; u32 filter, more; char title[128], file[NAMES_MAX], app[36]; s16 at_ref; char at_path[256];
	volatile u8 done; u8 good, again, replacing, folder; s16 ref; u32 dir, kind; u16 flags; u8 mac[64]; } job;
/* what is asked of the Mac task: one at a time (sem) */
enum { W_NONE, W_ENTRY, W_FILTER, W_CHECK, W_ROOM };
static struct { volatile u32 what; u32 task, sig; s32 err; s16 ref; u32 dir; s32 index; char name[NAMES_MAX], path[512]; u32 id, parent, size, date, total, used; u8 isdir, show; } want;
static struct SignalSemaphore sem; static volatile u8 serving; static u8 made;
static u32 mac_mem;                                      /* the Mac's: a parameter block, names */
#define PB   mac_mem
#define NM   (mac_mem + 128)
#define NM2  (mac_mem + 384)
static volatile struct { u32 task; u8 up, end; } disks; static u32 asl_task;
extern u16 mp_aslhook[];

/* ==== the Mac task ==== */
static const u16 t_GetCatInfo[] = { 0x7009, 0xA260, 0x4E75 }, t_OpenWD[] = { 0x7001, 0xA260, 0x4E75 }, t_HGetVol[] = { 0xA214, 0x4E75 }, t_Nothing[] = { 0xA055, 0x4E75 }, t_NewPtrSysClear[] = { 0xA71E, 0x4E75 };
static void clear(void) { u32 i; for (i = 0; i < 128; i += 4) ML(PB + i) = 0; }
static u32 vcb_of(s16 ref) { u32 v, i; for (v = ML(0x358), i = 0; v && i < 99; v = ML(v), i++) if ((s16)MW(v + 78) == ref) return v; return 0; }
static s32 cat_info(s16 ref, u32 dir, s32 index, const u8 *name)
{
	u32 i; clear(); MB(NM) = 0; if (name) for (i = 0; i <= name[0]; i++) MB(NM + i) = name[i];
	ML(PB + 18) = NM; MW(PB + 22) = ref; MW(PB + 28) = index; ML(PB + 48) = dir;
	return (s16)mac_trap(t_GetCatInfo, PB, 0);
}
static void latin(u32 p, char *to, u32 max) { u8 b[256]; u32 i; for (i = 0; i <= MB(p); i++) b[i] = MB(p + i); mac_name_to_latin(b + 1, b[0], to, max); }
/* a name as AmigaOS has it, in a directory of the Mac's: PB is filled then. A name with characters that Latin 1 has not is found by comparing all */
static s32 find(s16 ref, u32 dir, const char *name)
{
	u8 m[64]; char b[64]; s32 e, i, k; u32 v = vcb_of(ref);
	to_mac(name, m, 31); e = cat_info(ref, dir, 0, m);
	if (e != -43 || (v && drives_ours(v))) return e;
	for (i = 1; !(k = cat_info(ref, dir, i, 0)); i++) { latin(NM, b, sizeof b); if (ci_eq(b, name)) return 0; }
	return k;
}
/* "Volume:drawer/drawer" to want.ref, want.dir */
static s32 resolve(const char *p)
{
	char c[NAMES_MAX]; u8 m[32]; u32 i, v; s32 e;
	for (i = 0; *p && *p != ':' && i < sizeof c - 1; ) c[i++] = *p++;
	c[i] = 0; if (*p != ':') return -35;
	p++; want.ref = 0; want.dir = 2;
	for (i = 0; i < pv_n; i++) if (pv[i].on && ci_eq(pv[i].name, c)) want.ref = pv[i].ref;
	if (!want.ref) {
		to_mac(c, m, 27);
		for (v = ML(0x358), i = 0; v && i < 99 && !want.ref; v = ML(v), i++) { u8 n[32]; u32 k; for (k = 0; k < 28; k++) n[k] = MB(v + 44 + k); if (mac_eq(n, m)) want.ref = MW(v + 78); }
		if (!want.ref) return -35;
	}
	while (*p) {
		for (i = 0; *p && *p != '/' && i < sizeof c - 1; ) c[i++] = *p++;
		c[i] = 0; if (*p) p++;
		if (!i) continue;
		if ((e = find(want.ref, want.dir, c))) return e;
		if (!(MB(PB + 30) & 0x10)) return -120;
		want.dir = ML(PB + 48);
	}
	return 0;
}
/* does the program take the file in PB? Its types, then its own function: a Pascal function of the parameter block (and yourDataPtr for the Custom calls) that says true for a file to be left out */
static int taken(void)
{
	s16 i; u32 t = ML(PB + 32), j[16], s = mac_sp & ~1u;
	if (MW(PB + 40) & 0x4000) return 0;                      /* invisible */
	if (job.types >= 0) { for (i = 0; i < job.types && job.type[i & 31] != t; i++) ; if (i == job.types) return 0; }
	if (!job.filter) return 1;
	for (i = 0; i < 16; i++) j[i] = 0;
	s -= 2; MW(s) = 0; s -= 4; ML(s) = PB; if (job.any) { s -= 4; ML(s) = job.more; }
	j[13] = ML(0x904); j[15] = s; mac_jsr(j, job.filter);
	return !MB((mac_sp & ~1u) - 2);
}
static u32 last_drawer_ok; static char last_drawer[512];
static void serve(void)
{
	u32 v; s32 e;
	switch (want.what) {
	case W_ENTRY:                                             /* index 0: by name, -1: the directory itself, else the next one that is to be seen from there on */
		for (;; want.index++) {
			want.err = e = want.index ? cat_info(want.ref, want.dir, want.index, 0) : find(want.ref, want.dir, want.name);
			if (e || want.index <= 0 || !((MB(PB + 30) & 0x10 ? MW(PB + 40) : MW(PB + 40)) & 0x4000)) break;
		}
		if (e) break;
		latin(NM, want.name, 32); want.isdir = (MB(PB + 30) & 0x10) != 0; want.id = ML(PB + 48); want.parent = ML(PB + 100); want.size = want.isdir ? 0 : ML(PB + 54); want.date = ML(PB + 76);
		break;
	case W_FILTER:                                            /* path: the drawer; name: the file */
		want.show = 1; want.err = 0;
		if (!last_drawer_ok || !ci_eq(last_drawer, want.path)) { if ((want.err = resolve(want.path))) { last_drawer_ok = 0; break; } cpy(last_drawer, want.path); last_drawer_ok = (u16)want.ref | 0x10000; want.id = want.dir; job.dir = want.dir; }
		want.show = !find((s16)last_drawer_ok, job.dir, want.name) && taken();
		break;
	case W_CHECK:                                             /* the answer. isdir, show: a file is there that the program takes; -43: no file of the name */
		last_drawer_ok = 0;
		if ((want.err = resolve(want.path))) break;
		job.ref = want.ref; job.dir = want.dir;
		if (!want.name[0]) { want.isdir = 1; break; }
		if ((want.err = e = find(want.ref, want.dir, want.name))) { if (e == -43 && job.save) { drives_want(want.name); to_mac(want.name, job.mac, 31); } break; }
		want.isdir = (MB(PB + 30) & 0x10) != 0; job.kind = ML(PB + 32); job.flags = MW(PB + 40);
		for (v = 0; v <= MB(NM) && v < 64; v++) job.mac[v] = MB(NM + v);
		want.show = job.save || taken();
		break;
	case W_ROOM:
		want.err = 0;
		if (!(v = vcb_of(want.ref))) { want.err = -35; break; }
		want.total = MW(v + 26) * (ML(v + 28) / 512); want.used = (MW(v + 26) - MW(v + 42)) * (ML(v + 28) / 512); want.date = ML(v + 10);
		break;
	}
}
/* the disks that AmigaOS does not have, or not as they are now */
static void list_disks(void)
{
	u32 v, i, c; struct pv *p;
	for (i = 0; i < PV; i++) pv[i].on = 0;
	for (v = ML(0x358), i = pv_n = 0; v && i < 64 && pv_n < PV; v = ML(v), i++) {
		if (drives_ours(v)) continue;
		p = &pv[pv_n++]; p->ref = MW(v + 78); latin(v + 44, p->real, 32); cpy(p->name, p->real); p->on = 1; c = MW(v + 72) - DRIVE;
		if (c < VOLS && disk_state(c) & DS_USER) p->on = 2;     /* files of its own in the layer */
	}
}
static u32 where(s16 ref, u32 dir, char *to, u32 max)      /* the drawers down to a directory, "a/b"; to max characters */
{
	u32 v = vcb_of(ref), n; char part[256], one[64];
	to[0] = 0; if (!v) return 0;
	if (drives_ours(v)) return drives_path(v, dir, to, max);
	for (; dir != 2; dir = ML(PB + 100)) {
		if (cat_info(ref, dir, -1, 0)) { to[0] = 0; return 0; }
		latin(NM, one, sizeof one); n = len(one) + len(to) + 2; if (n > max || n > sizeof part) { to[0] = 0; return 0; }
		cpy(part, one); if (to[0]) { cat(part, "/", sizeof part); cat(part, to, sizeof part); } cpy(to, part);
	}
	return 1;
}
static void ptext(u32 p, char *to, u32 max) { if (p) latin(p, to, max); else to[0] = 0; }
static s32 start(u32 *a);
static u8 busy;
#define RL(o) ML(sp + (o))
#define RW(o) MW(sp + (o))
/* sp: the return address, the selector, the parameters from the last to the first. 1: answered, and the registers say so */
int requester_gate(struct gate *g)
{
	/* where they lie from sp on: reply, hook, event filter, dialog (0: none), types, their number, file filter, prompt, name; what is taken from the stack */
	static const struct { u8 reply, hook, events, dlg, list, n, filter, prompt, name, all; } at[9] = { { 0 },
		{ 6, 10, 0, 0, 0, 0, 0, 18, 14, 26 }, { 6, 10, 0, 0, 14, 18, 20, 24, 0, 32 }, { 12, 16, 6, 10, 0, 0, 0, 24, 20, 32 }, { 12, 16, 6, 10, 20, 24, 26, 30, 0, 38 },
		{ 6, 0, 0, 0, 0, 0, 0, 14, 10, 18 }, { 6, 0, 0, 0, 10, 14, 16, 0, 0, 20 }, { 32, 22, 18, 30, 0, 0, 0, 40, 36, 44 }, { 32, 22, 18, 30, 36, 40, 42, 0, 0, 46 } };
	u32 sp = g->r[15], k = RW(4), r, i, wd; s16 dlg; char app[36];
	if (!k || k > 8 || busy || !DOSBase || setting_here(SET_REQUESTER)) return 0;
	if ((at[k].hook && RL(at[k].hook)) || (at[k].events && RL(at[k].events))) return 0;
	if (at[k].dlg) { dlg = RW(at[k].dlg); if (dlg != (k == 3 ? -3999 : k == 4 ? -4000 : 0)) return 0; }
	if (k > 6 && (RL(10) || RL(14))) return 0;                /* activateProc, activeList */
	if (!mac_mem) { mac_trap(t_NewPtrSysClear, 0, 640); if (!(mac_mem = trap_a0)) return 0; }
	busy = 1; job.save = k & 1; job.any = k > 6; job.done = job.good = job.replacing = 0; job.filter = at[k].filter ? RL(at[k].filter) : 0; job.more = k > 6 ? RL(6) : 0;
	job.types = -1; last_drawer_ok = 0;
	if (at[k].n) { job.types = RW(at[k].n); if (job.types > 32) job.types = -1; for (i = 0; (s16)i < job.types; i++) job.type[i] = ML(RL(at[k].list) + i * 4); }
	ptext(0x910, app, sizeof app); cpy(job.app, app);
	if (at[k].prompt) ptext(RL(at[k].prompt), job.title, sizeof job.title); else job.title[0] = 0;
	if (!job.save || !job.title[0]) { cpy(job.title, app); cat(job.title, job.save ? ": Save" : ": Open", sizeof job.title); }
	if (at[k].name) ptext(RL(at[k].name), job.file, sizeof job.file); else job.file[0] = 0;
	list_disks();
	/* the drawer: what the Mac's own dialog would show, SFSaveDisk and CurDirStore; a volume that is gone: the default one */
	job.at_ref = -MW(0x214);
	if (!vcb_of(job.at_ref)) { clear(); mac_trap(t_HGetVol, PB, 0); job.at_ref = MW(PB + 22); ML(0x398) = ML(PB + 48); if ((s16)MW(0x384) > -4096) job.at_ref = MW(0x384); if (!vcb_of(job.at_ref) && ML(0x352)) job.at_ref = MW(ML(0x352) + 78); }
	where(job.at_ref, ML(0x398) ? ML(0x398) : 2, job.at_path, sizeof job.at_path);
	{ u32 v = vcb_of(job.at_ref); for (i = 0; i < pv_n && pv[i].ref != job.at_ref; i++) ; if (i == pv_n) i = PV; if (v) { latin(v + 44, app, 32); cpy(job.app, app); } }
	serving = 1;
	if (host_call(start, 0)) { serving = busy = 0; return 0; }          /* no process or no asl.library: the Mac's dialog */
	while (!job.done) {
		if (want.what) { serve(); want.what = W_NONE; Signal(want.task, want.sig); continue; }
		mac_trap(t_Nothing, 0, 0);                             /* the Mac's interrupts come in where its own code runs */
		host_idle();
	}
	serving = 0; busy = 0;
	if (job.good == 2) return 0;                             /* asl's requester could not be opened */
	r = RL(at[k].reply);
	if (!job.good) MB(r) = 0;
	else {
		MW(0x214) = -job.ref; ML(0x398) = job.dir;
		if (k < 5) {                                          /* SFReply: good, fType 2, vRefNum 6 (a working directory), version 8, fName 10 */
			clear(); MW(PB + 22) = job.ref; ML(PB + 28) = 0x4552494B; ML(PB + 48) = job.dir; i = mac_trap(t_OpenWD, PB, 0) & 0xFFFF; wd = MW(PB + 22);
			if (i) { mlog("requester: OpenWD %d\n", (s16)i); MB(r) = 0; }
			else { MB(r) = 1; MB(r + 1) = 0; if (!job.save) ML(r + 2) = job.kind; MW(r + 6) = wd; MW(r + 8) = 0; for (i = 0; i <= job.mac[0]; i++) MB(r + 10 + i) = job.mac[i]; }
		} else {                                              /* StandardFileReply: sfGood, sfReplacing 1, sfType 2, sfFile 6, sfScript 76, sfFlags 78, sfIsFolder 80, sfIsVolume 81 */
			MB(r) = 1; MB(r + 1) = job.replacing; if (!job.save) ML(r + 2) = job.kind; MW(r + 6) = job.ref; ML(r + 8) = job.dir; for (i = 0; i <= job.mac[0]; i++) MB(r + 12 + i) = job.mac[i];
			MW(r + 76) = 0xFFFF; MW(r + 78) = job.save ? 0 : job.flags; MB(r + 80) = MB(r + 81) = 0; ML(r + 82) = 0; MW(r + 86) = 0;
		}
	}
	mlog("requester: %s, volume %d, directory %d\n", MB(r) ? "a file" : "none", job.ref, job.dir);
	g->pc = ML(sp); g->r[15] = sp + at[k].all;
	return 1;
}

/* ==== the two processes ==== */
static u32 my_sig[2];                                    /* a signal of each */
static s32 ask(u32 what, u32 me)                         /* want is filled, sem held */
{
	if (!serving) return want.err = -53;
	want.task = FindTask(); want.sig = my_sig[me]; exec(-306, 0, my_sig[me], 0, 0);           /* SetSignal */
	want.what = what; Signal(mac_task, S_DONE);
	while (want.what) { if (!serving) { want.what = 0; return want.err = -53; } Wait(my_sig[me]); }
	return want.err;
}
#define HOLD  exec(-564, 0, 0, (u32)&sem, 0)
#define LET   exec(-570, 0, 0, (u32)&sem, 0)

/* ---- the file system ---- */
struct hlock { struct FileLock fl; u32 dir, id; u8 isdir; char name[32]; };     /* of a directory: id; of a file: its directory and name */
static volatile u32 locks_n;
static u32 new_lock(struct pv *p, u32 dir, u32 id, int isdir, const char *name)
{
	struct hlock *l = (void *)exec(-684, sizeof *l, 0x10001, 0, 0);
	if (!l) return 0;
	l->fl.fl_Access = -2; l->fl.fl_Task = &p->port; l->fl.fl_Volume = (u32)p->dl >> 2; l->fl.fl_Key = id; l->dir = dir; l->id = id; l->isdir = isdir; cpy(l->name, name); locks_n++;
	return (u32)l >> 2;
}
static void bstr(u8 *to, const char *s) { u32 n = len(s), i; if (n > 106) n = 106; to[0] = n; for (i = 0; i < n; i++) to[1 + i] = s[i]; to[1 + n] = 0; }
static void fill(struct FileInfoBlock *f, struct pv *p, int root)
{
	f->fib_DirEntryType = f->fib_EntryType = root ? 1 : want.isdir ? 2 : -3; bstr((u8 *)f->fib_FileName, root ? p->name : want.name);
	f->fib_Protection = 0; f->fib_Size = want.size; f->fib_NumBlocks = (want.size + 511) >> 9; f->fib_Comment[0] = 0;
	{ u32 t = want.date, s; t = t > 27029u * 86400 ? t - 27029u * 86400 : 0; s = t % 86400; f->fib_Date.ds_Days = t / 86400; f->fib_Date.ds_Minute = s / 60; f->fib_Date.ds_Tick = s % 60 * 50; }
}
static s32 locate(struct pv *p, struct hlock *from, const u8 *b, u32 *out)      /* dos error or 0 */
{
	u32 dir = from ? from->id : 2, i = 1, n = b[0], k, parent = 0; int isdir = from ? from->isdir : 1; char c[64], nm[32];
	nm[0] = 0; if (from) { parent = from->dir; cpy(nm, from->name); }
	for (k = 1; k <= n; k++) if (b[k] == ':') { i = k + 1; dir = 2; isdir = 1; nm[0] = 0; }
	while (i <= n) {
		if (!isdir) return 212;
		if (b[i] == '/') { i++; if (dir == 2) return 205; want.ref = p->ref; want.dir = dir; want.index = -1; if (ask(W_ENTRY, 1)) return 205; dir = want.parent; nm[0] = 0; continue; }
		for (k = 0; i <= n && b[i] != '/' && k < 63; ) c[k++] = b[i++];
		c[k] = 0; if (i <= n) i++;
		want.ref = p->ref; want.dir = dir; want.index = 0; cpy(want.name, c);
		if (ask(W_ENTRY, 1)) return want.err == -53 ? 218 : i <= n ? 204 : 205;
		parent = dir; dir = want.id; isdir = want.isdir; cpy(nm, want.name);
	}
	return (*out = new_lock(p, isdir ? dir == 2 ? 1 : parent : parent, dir, isdir, nm)) ? 0 : 103;
}
static s32 entry_of(struct pv *p, struct hlock *l, s32 index)
{
	want.ref = p->ref; want.index = index;
	if (l && !l->isdir) { want.dir = l->dir; want.index = 0; cpy(want.name, l->name); } else want.dir = l ? l->id : 2;
	return ask(W_ENTRY, 1);
}
static void packet(struct pv *p, struct DosPacket *d)
{
	struct hlock *l; s32 r1 = -1, r2 = 0; u32 x = 0; struct FileInfoBlock *f; struct InfoData *id;
#define LOCK(a) ((struct hlock *)((u32)(a) << 2))
	HOLD;
	switch (d->dp_Type) {
	case 8: r2 = locate(p, LOCK(d->dp_Arg1), (const u8 *)(d->dp_Arg2 << 2), &x); if (!r2 && d->dp_Arg3 == -1) { exec(-690, 0, 0, 0, x << 2); locks_n--; r2 = 214; } r1 = r2 ? 0 : x; break;
	case 15: if ((l = LOCK(d->dp_Arg1))) { exec(-690, 0, 0, 0, (u32)l); locks_n--; } break;
	case 19: l = LOCK(d->dp_Arg1); r1 = l ? new_lock(p, l->dir, l->id, l->isdir, l->name) : new_lock(p, 1, 2, 1, ""); if (!r1) r2 = 103; break;
	case 29:                                                /* the drawer a lock lies in; none above the root */
		l = LOCK(d->dp_Arg1); if (!l || (l->isdir && l->id == 2)) { r1 = 0; break; }
		if (!l->isdir) x = l->dir; else { if (entry_of(p, l, -1)) { r1 = 0; r2 = 205; break; } x = want.parent; }
		if (x == 2) want.name[0] = 0; else { want.ref = p->ref; want.dir = x; want.index = -1; if (ask(W_ENTRY, 1)) { r1 = 0; r2 = 205; break; } }
		r1 = new_lock(p, x == 2 ? 1 : want.parent, x, 1, want.name); if (!r1) r2 = 103; break;
	case 40: { struct hlock *a = LOCK(d->dp_Arg1), *b = LOCK(d->dp_Arg2); u32 ia = a ? a->id : 2, ib = b ? b->id : 2; r1 = ia == ib && (!a || !b || (a->fl.fl_Volume == b->fl.fl_Volume && (a->isdir || (a->dir == b->dir && ci_eq(a->name, b->name))))) ? -1 : 0; break; }
	case 23: l = LOCK(d->dp_Arg1); f = (void *)(d->dp_Arg2 << 2); if (entry_of(p, l, -1)) { r1 = 0; r2 = want.err == -53 ? 218 : 205; break; } fill(f, p, !l || (l->isdir && l->id == 2)); f->fib_DiskKey = 0; break;
	case 24: l = LOCK(d->dp_Arg1); f = (void *)(d->dp_Arg2 << 2); if (l && !l->isdir) { r1 = 0; r2 = 212; break; }
		if (entry_of(p, l, f->fib_DiskKey + 1)) { r1 = 0; r2 = want.err == -43 ? 232 : want.err == -53 ? 218 : 205; break; } fill(f, p, 0); f->fib_DiskKey = want.index; break;
	case 25: case 26:
		id = (void *)((d->dp_Type == 25 ? d->dp_Arg1 : d->dp_Arg2) << 2); want.ref = p->ref; if (ask(W_ROOM, 1)) { r1 = 0; r2 = 218; break; }
		id->id_NumSoftErrors = 0; id->id_UnitNumber = 0; id->id_DiskState = 82; id->id_NumBlocks = want.total; id->id_NumBlocksUsed = want.used; id->id_BytesPerBlock = 512; id->id_DiskType = 0x444F5300; id->id_VolumeNode = (u32)p->dl >> 2; id->id_InUse = 0; break;
	case 7: r1 = (u32)p->dl >> 2; break;
	case 27: case 1027: break;
	case 1005: r1 = 0; r2 = 205; break;                      /* no file is opened here: an icon that is asked for is not there */
	case 11: case 16: case 9: case 17: case 21: case 22: case 28: case 34: case 1004: case 1006: r1 = 0; r2 = 214; break;
	default: r1 = 0; r2 = 209;
	}
	LET;
	{ struct MsgPort *to = d->dp_Port; d->dp_Res1 = r1; d->dp_Res2 = r2; d->dp_Port = &p->port; exec(-366, 0, 0, (u32)to, (u32)d->dp_Link); }
}
int requester_disk(u32 port) { return port >= (u32)pv && port < (u32)(pv + PV); }
static u32 signal_bit(void) { return 1u << lc(SysBase, -330, -1, 0, 0, 0, 0, 0, 0, 0); }
static void disks_main(void)
{
	u32 i, s; struct Message *m;
	my_sig[1] = signal_bit(); s = signal_bit();
	for (i = 0; i < PV; i++) {
		pv[i].port.mp_Node.ln_Type = NT_MSGPORT; pv[i].port.mp_Flags = PA_SIGNAL; pv[i].port.mp_SigTask = (void *)FindTask(); for (pv[i].port.mp_SigBit = 0; 1u << pv[i].port.mp_SigBit != s; pv[i].port.mp_SigBit++) ;
		pv[i].port.mp_MsgList.lh_Head = (void *)&pv[i].port.mp_MsgList.lh_Tail; pv[i].port.mp_MsgList.lh_Tail = 0; pv[i].port.mp_MsgList.lh_TailPred = (void *)&pv[i].port.mp_MsgList.lh_Head;
	}
	disks.task = FindTask(); disks.up = 1;
	while (!disks.end) {
		Wait(s);
		for (i = 0; i < PV; i++) while ((m = (void *)exec(-372, 0, 0, (u32)&pv[i].port, 0))) packet(&pv[i], (void *)m->mn_Node.ln_Name);
	}
	exec(-132, 0, 0, 0, 0); disks.up = 0;                   /* Forbid until it is gone */
}
/* the volumes into the list of AmigaOS and out of it: the requester's process */
static void disks_shown(int on)
{
	u32 i, l; struct pv *p; struct DeviceList *d;
	for (i = 0; i < pv_n; i++) {
		p = &pv[i];
		if (on) {
			if (!p->on) continue;
			l = dos(-654, 9, 0, 0); l = dos(-684, l, (u32)p->name, 8); dos(-660, 9, 0, 0);      /* FindDosEntry: a volume of this name */
			if (l && p->on != 2) { p->on = 0; continue; }
			if (l) { p->name[24] = 0; cat(p->name, " (Mac)", sizeof p->name); }
			if (!(d = (void *)dos(-696, (u32)p->name, 2, 0))) { p->on = 0; continue; }       /* MakeDosEntry, DLT_VOLUME */
			d->dl_Task = &p->port; d->dl_DiskType = 0x444F5300; dos(-192, (u32)&d->dl_VolumeDate, 0, 0); p->dl = d;
			if (!dos(-678, (u32)d, 0, 0)) { dos(-702, (u32)d, 0, 0); p->dl = 0; p->on = 0; }
		} else if (p->dl) { dos(-654, 10, 0, 0); dos(-672, (u32)p->dl, 0, 0); dos(-660, 10, 0, 0); dos(-702, (u32)p->dl, 0, 0); p->dl = 0; }
	}
}
/* ---- the requester ---- */
static s32 say(const char *text, const char *buttons, const char *a)
{
	static struct EasyStruct e = { sizeof e, 0, "Macintosh Software Support", 0, 0 }; u32 v[1] = { (u32)a };
	e.es_TextFormat = (void *)text; e.es_GadgetFormat = (void *)buttons;
	return lc(IntuitionBase, -588, 0, 0, 0, 0, (u32)mac_window, (u32)&e, 0, (u32)v);
}
/* asl's filter hook: a drawer always; a file when the program takes it. fib at 20 of the AnchorPath, fr_Drawer at 8 */
u32 requester_filter(u32 ap, u32 fr)
{
	const char *name = (const char *)(ap + 28); u32 show, lock;
	if ((s32)L(ap + 24) > 0) return 1;
	if (name[0] == '.' && name[1] == '_') return 0;
	if (job.types < 0 && !job.filter) return 1;
	HOLD;
	want.path[0] = 0;
	{ static char asked[512], real[512]; const char *d = *(const char **)(fr + 8); if (!d) d = "";
	  if (!asked[0] || !ci_eq(asked, d)) { real[0] = 0; if ((LET, lock = dos(-84, (u32)d, -2, 0))) { dos(-402, lock, (u32)real, sizeof real); dos(-90, lock, 0, 0); } HOLD; cpy(asked, d); }
	  cpy(want.path, real); }
	cpy(want.name, name);
	show = ask(W_FILTER, 0) ? 1 : want.show;
	LET;
	return show;
}
static struct { u32 e, sub, data; } hook __attribute__((aligned(4)));
static s16 box[4] = { 0, 0, 0, 0 };
static void asl_main(void)
{
	static char full[600], part[NAMES_MAX], drawer[512], head[600]; static u32 h[5]; u32 Asl, fr, l, i, ok = 0; const char *tail;
	my_sig[0] = signal_bit(); (void)hook;
	Asl = exec(-552, 37, 0, 0, (u32)"asl.library");
	if (!Asl) { job.good = 2; goto out; }
	disks_shown(1);
	/* the drawer to begin with: the volume as AmigaOS has it */
	for (i = 0, tail = job.app; i < pv_n; i++) if (pv[i].ref == job.at_ref && pv[i].dl) tail = pv[i].name;
	cpy(drawer, tail); cat(drawer, ":", sizeof drawer); cat(drawer, job.at_path, sizeof drawer);
	if ((l = dos(-84, (u32)drawer, -2, 0))) dos(-90, l, 0, 0); else { cpy(drawer, tail); cat(drawer, ":", sizeof drawer); }
	cpy(part, job.file); h[2] = (u32)mp_aslhook;
	{
		u32 t[] = { TAG + 0x80000 + 1, (u32)job.title, TAG + 0x80000 + 8, (u32)part, TAG + 0x80000 + 9, (u32)drawer, TAG + 0x80000 + 44, job.save, TAG + 0x80000 + 61 - 1, 1, TAG + 0x80000 + 49, (u32)h, TAG + 0x80000 + 42, 1,
			mac_window ? TAG + 0x80000 + 2 : 1, (u32)mac_window, mac_window ? TAG + 0x80000 + 43 : 1, 1, box[2] ? TAG + 0x80000 + 3 : 1, box[0], box[2] ? TAG + 0x80000 + 4 : 1, box[1], box[2] ? TAG + 0x80000 + 5 : 1, box[2], box[2] ? TAG + 0x80000 + 6 : 1, box[3], 0, 0 };
		fr = lc((void *)Asl, -48, 0, 0, 0, 0, (u32)t, 0, 0, 0);     /* AllocAslRequest: ASL_FileRequest */
		if (!fr) { job.good = 2; goto end; }
		for (;;) {
			u32 again[] = { TAG + 0x80000 + 8, (u32)part, TAG + 0x80000 + 9, (u32)drawer, 0, 0 };
			if (!lc((void *)Asl, -60, 0, 0, 0, 0, fr, (u32)again, 0, 0)) break;
			for (i = 0; i < 4; i++) box[i] = W(fr + 22 + i * 2);
			cpy(drawer, *(const char **)(fr + 8)); cpy(part, *(const char **)(fr + 4)); cpy(full, drawer);
			if (!dos(-882, (u32)full, (u32)part, sizeof full)) continue;      /* AddPart */
			if ((l = dos(-84, (u32)full, -2, 0))) {                       /* a drawer named: on in it */
				static u32 fib[66] __attribute__((aligned(4)));
				i = dos(-102, l, (u32)fib, 0) && (s32)fib[1] > 0; if (i) dos(-402, l, (u32)drawer, sizeof drawer); dos(-90, l, 0, 0);
				if (i) { part[0] = 0; continue; }
			}
			tail = (const char *)dos(-870, (u32)full, 0, 0); cpy(part, tail);            /* FilePart */
			cpy(head, full); head[tail - full] = 0;
			if (!part[0]) continue;
			if (!(l = dos(-84, (u32)head, -2, 0))) { say("The drawer \"%s\" was not found.", "OK", head); continue; }
			i = dos(-402, l, (u32)full, sizeof full); dos(-90, l, 0, 0); if (!i) continue;
			HOLD; cpy(want.path, full); cpy(want.name, part); i = ask(W_CHECK, 0); ok = want.show; l = want.isdir; LET;
			if ((s32)i == -53) break;
			if (i && !((s32)i == -43 && job.save)) { say((s32)i == -43 ? "\"%s\" was not found." : (s32)i == -35 ? "The Macintosh programs do not have the disk of \"%s\"." : "\"%s\" cannot be reached by the Macintosh programs.", "OK", part); continue; }
			if (!i && l) { cpy(drawer, full); dos(-882, (u32)drawer, (u32)part, sizeof drawer); part[0] = 0; continue; }
			if (!i && !job.save && !ok) { say("\"%s\" is not a file that this program opens.", "OK", part); continue; }
			if (!i && job.save) { if (!say("\"%s\" exists already.\nIs it to be replaced?", "Replace|Cancel", part)) continue; job.replacing = 1; }
			job.good = 1; break;
		}
		lc((void *)Asl, -54, 0, 0, 0, 0, fr, 0, 0, 0);
	}
end:	disks_shown(0); exec(-414, 0, 0, 0, Asl);
out:	exec(-132, 0, 0, 0, 0);                              /* Forbid until it is gone */
	asl_task = 0; job.done = 1; Signal(mac_task, S_DONE);
}
static u32 process(void (*f)(void), const char *name, u32 stack, s32 pri)
{
	u32 t[] = { TAG + 1003, (u32)f, TAG + 1012, (u32)name, TAG + 1011, stack, TAG + 1013, pri, TAG + 1015, ~0u, TAG + 1004, 0, TAG + 1005, 0, TAG + 1006, 0, TAG + 1007, 0, TAG + 1017, 0, 0, 0 };
	return dos(-498, (u32)t, 0, 0);                          /* CreateNewProc: entry, name, stack, priority, no requesters, no files */
}
static s32 start(u32 *a)                                 /* host process */
{
	u32 i; (void)a;
	if (!made) { exec(-558, 0, 0, (u32)&sem, 0); made = 1; }
	if (!disks.up) { disks.end = 0; if (!process(disks_main, "Mac disks", 8192, 1)) return 1; for (i = 0; i < 100 && !disks.up; i++) dos(-198, 1, 0, 0); if (!disks.up) return 1; }
	shell_front();
	asl_task = 1;
	if (!process(asl_main, "Mac requester", 16384, 0)) { asl_task = 0; return 1; }
	return 0;
}
static void requester_close(void)
{
	u32 n = 0;
	serving = 0; if (made && want.what) Signal(want.task, want.sig);
	while (asl_task) { if (!n++) mlog("requester: open at the end, waits for its answer\n"); dos(-198, 10, 0, 0); if (made && want.what) { want.what = 0; Signal(want.task, want.sig); } }
	for (n = 0; disks.up && locks_n && n < 50; n++) dos(-198, 5, 0, 0);
	if (locks_n) mlog("requester: %d locks left on the Mac's disks\n", locks_n);
	if (disks.up) { disks.end = 1; for (n = 0; n < PV; n++) if (pv[n].port.mp_SigTask) { Signal(disks.task, 1u << pv[n].port.mp_SigBit); break; } while (disks.up) dos(-198, 1, 0, 0); }
}
const struct part requester_part = { 0, 0, 0, requester_close };
