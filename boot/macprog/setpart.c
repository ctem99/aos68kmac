/* The settings in this program: read at the start from ENV:, where the preferences program puts what is used now, again when the file there changes (dos.library's notification), and
 * asked for by the other parts. Two copies: the Mac task may read the one that was good while the host process fills the other */
#include <exec/types.h>
#include <dos/notify.h>
#include "macprog.h"
#include "settings.h"
void mac_name_to_latin(const u8 *s, int n, char *out, int max);                  /* ../macfs/charset.c */
extern const u16 mp_sign[];                                                         /* drivers.S */
static struct settings *two; static const struct settings *volatile now;
volatile u32 settings_new;
static struct NotifyRequest nr; static s32 sig = -1; static u8 asked;

static void read(void)
{
	struct settings *s = now == two ? two + 1 : two; s32 e = settings_read(s, "ENV:" SET_FILE);
	if (e == 205) e = settings_read(s, "ENVARC:" SET_FILE);
	if (e && e != 205) mlog("settings: not read: %d\n", e);
	mlog("settings: %d bytes, %d programs\n", s->len, s->n);
	now = s; settings_new++;
}
static const char *set_open(const struct args *a)
{
	(void)a;
	if (!(two = (void *)AllocMem(2 * sizeof *two, 0x10001))) return "There is not enough free memory for the settings.";
	if ((sig = (s32)exec(-330, -1, 0, 0, 0)) >= 0) {                                 /* AllocSignal; before the reading: no change between the two is missed */
		nr.nr_Name = (UBYTE *)"ENV:" SET_FILE; nr.nr_Flags = NRF_SEND_SIGNAL;
		nr.nr_stuff.nr_Signal.nr_Task = (struct Task *)exec(-294, 0, 0, 0, 0); nr.nr_stuff.nr_Signal.nr_SignalNum = sig;
		asked = dos(-888, (u32)&nr, 0, 0) != 0;                              /* StartNotify; a filesystem without it: the settings of the start stay */
	}
	read();
	return 0;
}
static void set_tick(u32 n) { (void)n; if (sig >= 0 && exec(-306, 0, 1u << sig, 0, 0) & 1u << sig) read(); }      /* SetSignal */
static void set_close(void)
{
	if (asked) dos(-894, (u32)&nr, 0, 0);                                         /* EndNotify */
	if (sig >= 0) exec(-336, sig, 0, 0, 0);
	if (two) FreeMem(two, 2 * sizeof *two);
	asked = 0; sig = -1; two = 0; now = 0;
}
const struct settings *settings_now(void) { return now; }
u32 setting(u32 which) { return now->v[which]; }
static int name_is(const char *a, const char *b) { while (*a && *a == *b) a++, b++; return *a == *b; }
u32 setting_for(u32 which, u32 creator, const u8 *name)
{
	const struct settings *s = now; char l[64]; u32 i;
	if (!s->n) return s->v[which];
	mac_name_to_latin(name + 1, name[0], l, sizeof l);
	for (i = 0; i < s->n; i++) if (s->prog[i].creator == creator && name_is(s->prog[i].name, l)) return settings_get(s, i, which);
	return s->v[which];
}
/* The program that runs: its file's name is CurApName ($910), its creator the process's signature (Inside Macintosh: Processes, "The Process Information Record"), which is asked for only where
 * the settings name a program */
u32 setting_here(u32 which)
{
	static u32 a5, seen, creator; static u8 name[32]; u32 i, had = 0;
	if (!now->n) return now->v[which];
	for (i = 0; i < 32; i++) { u8 c = MB(0x910 + i); had |= c ^ name[i]; name[i] = c; }
	if (name[0] > 31) return now->v[which];
	if (had || a5 != ML(0x904) || seen != settings_new) { creator = mac_trap(mp_sign, 0, 0) & 0xFFFF ? 0 : trap_a0; a5 = ML(0x904); seen = settings_new; }
	return setting_for(which, creator, name);
}
const struct part settings_part = { set_open, 0, set_tick, set_close };
