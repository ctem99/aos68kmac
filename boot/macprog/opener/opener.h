/* The opener: the Mac's calls (glue.S), and what it and ../shell.c give each other through the gates $7180-$7186. Shared by both. */
#ifndef OPENER_H
#define OPENER_H
/* what is to be opened: gate 1 fills it. first: it begins what was named together. drive: the volume's drive number, 0: found by its name.
 * names: count Pascal strings in the Mac's characters, from the volume's root; an empty one has no such form and is found by gate 4 alone */
struct request { unsigned short first, drive, count; unsigned char names[1018]; };
/* gate 2, d0: 0 opened, an error of the Mac's below 0, or one of these; a0: the name; a1: three longs: the memory it wants, needs at least, that is free */
enum { POWERPC = 1, NO_PROGRAM, NO_CODE, NO_VOLUME, NOT_A_FILE, ENDED, LOST };
/* gate 0: the opener has come up; d0 1: it goes, asked to. 1: a0 the request's place; d0 1: there is one. 3: no program runs; d0 1: the end may come. 4: does the Mac's
 * name a0 stand for name d0 of the request (-1: its volume)? 5: another program is in front and waits for events. 6: the end, d0 1: for a restart. 7: a0 the processes that live, d0 of them, two longs
 * each: where its memory begins, how much; a1 where that of the one in front begins. 8: a0 a standard window definition, a handle, d0 0 or 1: of documents, of round ones. 9: the user has chosen the opener in the Mac's application menu */
#ifdef OPENER
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned int u32; typedef short s16; typedef int s32;
s32 gate_ready(s32 d0, const void *a0, const void *a1), gate_next(s32 d0, const void *a0, const void *a1), gate_result(s32 d0, const void *a0, const void *a1), gate_none(s32 d0, const void *a0, const void *a1),
    gate_same(s32 d0, const void *a0, const void *a1), gate_idle(s32 d0, const void *a0, const void *a1), gate_end(s32 d0, const void *a0, const void *a1),
    gate_alive(s32 d0, const void *a0, const void *a1), gate_def(s32 d0, const void *a0, const void *a1), gate_amiga(s32 d0, const void *a0, const void *a1);
u32 NewWindow(void *at, const void *bounds, const void *title, s32 visible, s32 proc, u32 behind, s32 close, u32 ref); void CloseWindow(void *w);
s32 WaitNextEvent(s32 mask, void *ev, u32 sleep, u32 rgn), FSpOpenResFile(const void *spec, s32 perm), ResError(void), Count1Resources(u32 type), NewAliasMinimal(const void *spec, u32 *alias);
void CloseResFile(s32 ref);
s32 GetCurrentProcess(void *psn), GetNextProcess(void *psn), GetFrontProcess2(void *psn, s32 minus1), GetProcessInformation(const void *psn, void *info), SetFrontProcess(const void *psn);
s32 AEInstallEventHandler(u32 cls, u32 id, void (*fn)(void), u32 ref, s32 sys), AEProcessAppleEvent(const void *ev), AECreateDesc(u32 type, const void *p, u32 n, void *desc), AEDisposeDesc(void *desc),
    AECoerceDesc(const void *desc, u32 type, void *to), AECreateList(u32 p, u32 n, s32 rec, void *list), AEPutPtr(void *list, s32 at, u32 type, const void *p, u32 n),
    AECreateAppleEvent(u32 cls, u32 id, const void *who, s32 ret, s32 trans, void *ev), AEPutParamDesc(void *ev, u32 key, const void *desc),
    AESend(const void *ev, void *reply, u32 mode, s32 prio, s32 ticks, u32 idle, u32 filter), AEGetAttributePtr(const void *ev, u32 key, u32 type, u32 *got, void *p, u32 max, u32 *n),
    AEGetParamPtr(const void *ev, u32 key, u32 type, u32 *got, void *p, u32 max, u32 *n), AEGetParamDesc(const void *ev, u32 key, u32 type, void *desc), AECountItems(const void *list, u32 *n),
    AEGetNthPtr(const void *list, s32 i, u32 type, u32 *key, u32 *got, void *p, u32 max, u32 *n);
s32 PBGetCatInfo(void *pb), PBCatSearch(void *pb), PBDTGetPath(void *pb), PBDTGetAPPL(void *pb), PBHGetVInfo(void *pb), PBMountVol(void *pb), PBFlushVol(void *pb), PBUnmountVol(void *pb), Launch(void *lp);
s32 HLock(u32 h), DisposeHandle(u32 h), GetHandleSize(u32 h);
void ae_entry(void);
#endif
#endif
