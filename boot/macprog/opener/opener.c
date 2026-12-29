/* The Mac application in the Finder's place. The Mac OS starts it as its last step; it asks this program's other half (../shell.c, by gates) what to
 * open, finds it on the Mac's volumes, launches it, hands documents over, and ends the Mac OS when no program is left. It has no window and no menu.
 * Documents: Inside Macintosh: Processes, chapter 2; Interapplication Communication, chapters 4 and 5; Files, chapter 2; More Macintosh
 * Toolbox, chapter 9 (Desktop Manager); Technical Note TN1002. Offsets of the records: Apple's Files.a and Processes.a. */
#define OPENER
#include "opener.h"
#define W(p, o) (*(s16 *)((u8 *)(p) + (o)))
#define L(p, o) (*(u32 *)((u8 *)(p) + (o)))
struct fsspec { s16 vol; u32 dir; u8 name[64]; } __attribute__((packed));
struct psn { u32 hi, lo; };
struct desc { u32 type, h; } __attribute__((packed));
struct event { u16 what; u32 message, when; s16 v, h; u16 mod; } __attribute__((packed));

static struct psn self, last;
static struct request rq;
static u8 name[256];
static u32 pb[32];                        /* a parameter block, 108 bytes at most */
static struct { struct psn p; u8 name[32]; } started[16]; static u32 nstarted;
static u8 grace, again, quit;                     /* again: the end is for a restart */
static u8 *who;                           /* the name of what a result is about */

static void zero(void *p, u32 n) { u8 *b = p; while (n--) *b++ = 0; }
void *memcpy(void *d, const void *s, unsigned long n) { u8 *a = d; const u8 *b = s; while (n--) *a++ = *b++; return d; }
static void copy(void *d, const void *s, u32 n) { u8 *a = d; const u8 *b = s; while (n--) *a++ = *b++; }
static int equal(const u8 *a, const u8 *b) { u32 i; for (i = 0; i <= a[0]; i++) if (a[i] != b[i]) return 0; return 1; }
static int same(struct psn *a, struct psn *b) { return a->hi == b->hi && a->lo == b->lo; }

/* the processes: their number without this one and those that have no windows; each is given to see() */
struct info { u32 length, name; struct psn p; u32 type, sign, mode, at, size, free; struct psn by; u32 when, active, spec; };
static struct info in; static struct fsspec in_spec; static u8 in_name[32];
static int processes(int (*see)(void *a), void *a, struct psn *found)
{
	struct psn p = { 0, 0 }; int n = 0;
	while (!GetNextProcess(&p)) {
		zero(&in, sizeof in); in.length = sizeof in; in.name = (u32)in_name; in.spec = (u32)&in_spec;
		if (same(&p, &self) || GetProcessInformation(&p, &in) || (in.mode & 0x400)) continue;    /* modeOnlyBackground */
		if (!n++ && !see && found) *found = p;
		if (see && see(a)) { *found = p; return n; }
	}
	return see ? 0 : n;
}
static int is_file(void *a) { struct fsspec *f = a; return f->vol == in_spec.vol && f->dir == in_spec.dir && equal(f->name, in_spec.name); }
static int is_sign(void *a) { return in.sign == *(u32 *)a; }
static int is_psn(void *a) { return same(&in.p, a); }

/* a file's or drawer's record of the catalog: by name, or by place in the drawer (index) */
static int info(s16 vol, u32 dir, s32 index, u8 *nm)
{
	zero(pb, sizeof pb); L(pb, 18) = (u32)nm; W(pb, 22) = vol; W(pb, 28) = index; L(pb, 48) = dir;
	return PBGetCatInfo(pb);
}
/* the request's volume: by its drive, else by its name; 0: the Mac OS has no such volume */
static s16 volume(void)
{
	u32 i;
	for (i = 1; ; i++) {
		zero(pb, sizeof pb); L(pb, 18) = (u32)name; W(pb, 28) = i; name[0] = 0;
		if (PBHGetVInfo(pb)) return 0;
		if (rq.drive ? W(pb, 66) == rq.drive : gate_same(-1, name, 0)) return W(pb, 22);
	}
}
/* the request's file: name by name from the volume's root. A name that AmigaOS shows with other characters is found by comparing */
static int find(struct fsspec *f)
{
	u32 i, k; u8 *n = rq.names; s32 e;
	if (!(f->vol = volume())) return NO_VOLUME;
	for (i = 0, f->dir = 2; i < rq.count; i++, n += n[0] + 1) {
		copy(name, n, n[0] + 1); e = n[0] ? info(f->vol, f->dir, 0, name) : -43;
		for (k = 1; e == -43 && !(e = info(f->vol, f->dir, k, name)); k++) if (gate_same(i, name, 0)) break; else e = -43;
		if (e) return e;
		copy(f->name, name, name[0] < 63 ? name[0] + 1 : 64);
		if (i + 1 < rq.count) { if (!(((u8 *)pb)[30] & 16)) return -120; f->dir = L(pb, 48); }
	}
	return rq.count && !(((u8 *)pb)[30] & 16) ? 0 : NOT_A_FILE;
}

/* Open Documents with one document, to a running program (to) or for a program about to be launched */
static int odoc(struct fsspec *doc, struct psn *to, struct desc *ev)
{
	static struct psn none; struct desc who, list; u32 h, e;
	if ((e = AECreateDesc('psn ', to ? to : &none, 8, &who))) return e;
	e = AECreateAppleEvent('aevt', 'odoc', &who, -1, 0, ev); AEDisposeDesc(&who);
	if (e) return e;
	if ((e = AECreateList(0, 0, 0, &list))) return e;
	if (!(e = NewAliasMinimal(doc, &h))) {
		HLock(h);
		e = AEPutPtr(&list, 0, 'alis', *(void **)h, GetHandleSize(h));
		DisposeHandle(h);
	}
	if (!e) e = AEPutParamDesc(ev, '----', &list);
	AEDisposeDesc(&list);
	return e;
}
static int send(struct fsspec *doc, struct psn *to)
{
	struct desc ev, reply = { 'null', 0 }; int e;
	who = doc->name;
	if ((e = odoc(doc, to, &ev))) return e;
	e = AESend(&ev, &reply, 0x21, 0, -1, 0, 0);                      /* kAENoReply, kAECanInteract; kAEDefaultTimeout */
	AEDisposeDesc(&ev);
	return e;
}
/* a program from its file, with a document or without one */
static struct { u32 want, least, free; } room;
static int start(struct fsspec *app, struct fsspec *doc)
{
	static u8 lp[44]; struct desc ev = { 0, 0 }, par = { 0, 0 }; struct psn p; s32 e, ref, code, cfrg;
	room.want = room.least = room.free = 0; who = app->name;
	if (processes(is_file, app, &p)) { e = doc ? send(doc, &p) : 0; SetFrontProcess(&p); last = p; return e; }
	if ((ref = FSpOpenResFile(app, 1)) == -1) { e = ResError(); return e == -39 || e == -43 ? NO_CODE : e; }
	code = Count1Resources('CODE'); cfrg = Count1Resources('cfrg'); CloseResFile(ref);
	if (!code) return cfrg ? POWERPC : NO_CODE;
	if (doc) {
		if ((e = odoc(doc, 0, &ev))) return e;
		if ((e = AECoerceDesc(&ev, 'appa', &par))) { AEDisposeDesc(&ev); return e; }
		HLock(par.h);
	}
	zero(lp, sizeof lp);
	W(lp, 6) = 0x4C43; L(lp, 8) = 32; L(lp, 16) = (u32)app; L(lp, 40) = doc ? *(u32 *)par.h : 0;       /* extendedBlock, its length */
	W(lp, 14) = 0x4800; e = Launch(lp);                                                           /* launchContinue, launchNoFileFlags */
	if (e == -108 || e == -601) { L(lp, 36) = 0; W(lp, 14) = 0x4C00; e = Launch(lp); }             /* what there is, down to its least: launchUseMinimum */
	if (doc) { AEDisposeDesc(&ev); AEDisposeDesc(&par); }
	room.want = L(lp, 28); room.least = L(lp, 32); room.free = L(lp, 36);
	if (e) return e;
	copy(&last, lp + 20, 8); grace = 30;
	started[nstarted & 15].p = last; copy(started[nstarted & 15].name, app->name, 32); nstarted++;
	return 0;
}

/* the program of a creator on a volume: the desktop database, else the catalog */
static int creator_on(s16 vol, u32 sign, struct fsspec *app)
{
	static u8 lo[108], hi[108], cat[4096]; static struct fsspec hit; int e;
	zero(pb, sizeof pb); W(pb, 22) = vol;
	if (!PBDTGetPath(pb)) {
		L(pb, 18) = (u32)name; W(pb, 26) = 0; L(pb, 52) = sign;
		if (!PBDTGetAPPL(pb)) {
			app->vol = vol; app->dir = L(pb, 100); copy(app->name, name, 64);
			if (!info(vol, app->dir, 0, name) && L(pb, 32) == 'APPL' && L(pb, 36) == sign) return 1;
		}
	}
	zero(lo, sizeof lo); zero(hi, sizeof hi);
	L(lo, 32) = 'APPL'; L(lo, 36) = sign; L(hi, 32) = L(hi, 36) = ~0u;
	zero(pb, sizeof pb); W(pb, 22) = vol; L(pb, 24) = (u32)&hit; L(pb, 28) = 1; L(pb, 36) = 8;       /* fsSBFlFndrInfo */
	L(pb, 40) = (u32)lo; L(pb, 44) = (u32)hi; L(pb, 68) = (u32)cat; L(pb, 72) = sizeof cat;
	e = PBCatSearch(pb);
	if ((e && e != -39) || !L(pb, 32)) return 0;
	*app = hit;
	return 1;
}
static int program_of(struct fsspec *doc, struct fsspec *app)
{
	u32 sign, type, i, t;
	copy(name, doc->name, 64);
	if (info(doc->vol, doc->dir, 0, name)) return 0;
	type = L(pb, 32); sign = L(pb, 36);
	for (t = sign == 0x3F3F3F3F || !sign; t < 2; t++) {               /* ????: a file of no program */
		if (t) {                           /* a text or a picture without its program: the Mac OS's own reader, as the Finder offers it */
			if (type != 'TEXT' && type != 'ttro' && type != 'PICT' && type != 'MooV') return 0;
			sign = 'ttxt';
		}
		if (creator_on(doc->vol, sign, app)) return 1;
		for (i = 1; ; i++) {
			zero(pb, sizeof pb); L(pb, 18) = (u32)name; W(pb, 28) = i;
			if (PBHGetVInfo(pb)) break;
			if (W(pb, 22) != doc->vol && creator_on(W(pb, 22), sign, app)) return 1;
		}
	}
	return 0;
}
/* a document by itself: to its program, which runs already or is launched */
static int document(struct fsspec *doc)
{
	static struct fsspec app; struct psn p; u32 sign;
	who = doc->name;
	copy(name, doc->name, 64);
	if (info(doc->vol, doc->dir, 0, name)) return -43;
	sign = L(pb, 36);
	if (processes(is_sign, &sign, &p)) { SetFrontProcess(&p); last = p; grace = 30; return send(doc, &p); }
	if (!program_of(doc, &app)) return NO_PROGRAM;
	return start(&app, doc);
}
static void result(int e) { gate_result(e, who, &room); }
static int is_program(struct fsspec *f)
{
	copy(name, f->name, 64);
	return !info(f->vol, f->dir, 0, name) && (L(pb, 32) == 'APPL' || L(pb, 32) == 'appe');
}
/* what was double-clicked or named together: a program takes the documents behind it */
static void requests(void)
{
	static struct fsspec app, f; int e, have = 0, taken = 0;
	while (gate_next(0, &rq, 0)) {
		if (rq.first && have) { if (!taken) result(start(&app, 0)); have = 0; }
		if ((e = find(&f))) { who = 0; result(e); continue; }
		if (is_program(&f)) {
			if (have && !taken) result(start(&app, 0));
			app = f; have = 1; taken = 0;
		} else if (have) { result(start(&app, &f)); taken = 1; }
		else result(document(&f));
	}
	if (have && !taken) result(start(&app, 0));
}

/* the Apple events that come to the Finder's place. aevt odoc and FNDR sope: open these; FNDR shut and rest: every program is asked to quit;
 * aevt quit: this one alone goes, as the Finder does for an installer that wants to be alone; the Mac OS starts it again when no program is left;
 * aevt obit: a program has ended, with its error */
int apple_event(void *ev, void *reply)
{
	u32 cls = 0, id = 0, t, n, i, h; struct desc list; struct psn p; static struct fsspec f;
	(void)reply;
	AEGetAttributePtr(ev, 'evcl', 'type', &t, &cls, 4, &n); AEGetAttributePtr(ev, 'evid', 'type', &t, &id, 4, &n);
	if (cls == 'aevt' && id == 'obit') {
		s32 e = 0; p.hi = p.lo = 0;
		AEGetParamPtr(ev, 'errn', 'long', &t, &e, 4, &n); AEGetParamPtr(ev, 'psn ', 'psn ', &t, &p, 8, &n);
		for (i = 0; i < 16; i++) if (e && i < nstarted && same(&p, &started[i].p)) { room.want = e; gate_result(ENDED, started[i].name, &room); }
		return 0;
	}
	if ((cls == 'aevt' && id == 'odoc') || (cls == 'FNDR' && id == 'sope')) {
		if (AEGetParamDesc(ev, id == 'sope' ? 'fsel' : '----', 'list', &list)) return -1708;
		if (!AECountItems(&list, &h)) for (i = 1; i <= h; i++) if (!AEGetNthPtr(&list, i, 'fss ', &t, &n, &f, sizeof f, &n)) result(is_program(&f) ? start(&f, 0) : document(&f));
		AEDisposeDesc(&list);
		return 0;
	}
	if (cls == 'aevt' && id == 'quit') { quit = 1; return 0; }
	if (cls == 'FNDR' && (id == 'shut' || id == 'rest')) {
		p.hi = p.lo = 0; again = id == 'rest';
		while (!GetNextProcess(&p)) if (!same(&p, &self)) {
			struct desc who, q, r = { 'null', 0 };
			if (AECreateDesc('psn ', &p, 8, &who)) break;
			if (!AECreateAppleEvent('aevt', 'quit', &who, -1, 0, &q)) { AESend(&q, &r, 0x21, 0, -1, 0, 0); AEDisposeDesc(&q); }
			AEDisposeDesc(&who);
		}
		return 0;
	}
	return cls == 'aevt' && id == 'oapp' ? 0 : -1708;
}
/* no program is left: the volumes are written out and let go of, then the end */
static void leave(void)
{
	u32 i; s16 v[16]; s32 n = 0;
	for (i = 1; n < 16; i++) { zero(pb, sizeof pb); L(pb, 18) = (u32)name; W(pb, 28) = i; if (PBHGetVInfo(pb)) break; v[n++] = W(pb, 22); }
	while (n--) {
		zero(pb, sizeof pb); W(pb, 22) = v[n]; PBFlushVol(pb);
		if (n) { zero(pb, sizeof pb); W(pb, 22) = v[n]; PBUnmountVol(pb); }
	}
	gate_end(again, 0, 0);
}
/* the drives of the queue ($30A its first element; dQDrive at 6) whose volumes the start has not mounted */
static void mount(void)
{
	u32 q;
	for (q = *(volatile u32 *)0x30A; q; q = L(q, 0)) { zero(pb, sizeof pb); W(pb, 22) = W(q, 6); PBMountVol(pb); }
}
/* the processes that live, for the Amiga's windows */
static u32 run[32][2]; static u32 nrun;
static int one(void *a) { (void)a; if (nrun < 32) { run[nrun][0] = in.at; run[nrun++][1] = in.size; } return 0; }
static void alive(void)
{
	struct psn f; u32 at = 0;
	nrun = 0; processes(one, 0, &f);
	if (!GetFrontProcess2(&f, -1)) { zero(&in, sizeof in); in.length = sizeof in; if (!GetProcessInformation(&f, &in)) at = in.at; }
	gate_alive(nrun, run, (void *)at);
}
/* a window that is never seen has the standard window definition: documentProc 0, rDocProc 16 */
static void definition(int which)
{
	static u8 w[156]; static const s16 r[4] = { 40, 40, 80, 80 }; static const u8 t[2];
	if (!NewWindow(w, r, t, 0, which * 16, ~0u, 0, 0)) return;
	gate_def(which, (void *)L(w, 126), 0); CloseWindow(w);
}
void opener(void)
{
	static struct event ev; struct psn f, any; int n;
	GetCurrentProcess(&self);
	AEInstallEventHandler('****', '****', ae_entry, 0, 0);
	mount();
	definition(0); definition(1);
	gate_ready(0, 0, 0);
	for (;;) {
		WaitNextEvent(-1, &ev, 15, 0);
		if (ev.what == 23) AEProcessAppleEvent(&ev);                /* kHighLevelEvent */
		if (ev.what == 15 && ev.message >> 24 == 1 && ev.message & 1 && processes(is_psn, &last, &f)) gate_amiga(0, 0, 0);      /* resumed while the last program lives */
		requests();
		alive();
		n = processes(0, 0, &any);
		if (grace) grace--;
		if (!n && !grace && gate_none(0, 0, 0)) leave();
		if (n && quit) { gate_ready(1, 0, 0); return; }
		if (!n || GetFrontProcess2(&f, -1)) continue;
		if (!same(&f, &self)) { last = f; gate_idle(0, 0, 0); }
		else if (!grace) SetFrontProcess(processes(is_psn, &last, &f) ? &last : &any);       /* the Finder's place has nothing to show: never in front */
	}
}
