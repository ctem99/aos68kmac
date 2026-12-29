/* Keys, button and pointer out of the window's messages into inq; adb.c gives them to the Mac. */
#include <exec/types.h>
#include <intuition/intuition.h>
#include "macprog.h"
#define END_KEY 0x45                      /* Esc, with Ctrl and an Amiga key: the end of the Mac OS */
#define BACK_KEY 0x37                     /* M, with Ctrl and an Amiga key: the screen behind the others; Left Amiga M needs a key F11, which not every Mac keyboard has */
struct inp inq[64]; volatile u8 in_h, in_t, in_move; volatile u16 in_x, in_y;
static void in_put(u32 key, u32 code) { if ((u8)(in_h - in_t) < 63) { inq[in_h & 63].key = key; inq[in_h & 63].code = code; in_h++; } }
static void input_tick(u32 n)
{
	struct IntuiMessage *m;
	(void)n;
	if (!mac_window) return;
	while ((m = (void *)exec(-372, 0, 0, (u32)mac_window->UserPort, 0))) {              /* GetMsg */
		u32 c = m->Code;
		if (m->Class == IDCMP_RAWKEY && c == END_KEY && m->Qualifier & 8 && m->Qualifier & 0xC0) mac_end(E_KEY, 0);
		else if (m->Class == IDCMP_RAWKEY && (c & 0x7F) == BACK_KEY && m->Qualifier & 8 && m->Qualifier & 0xC0) { if (c == BACK_KEY && !(m->Qualifier & 0x200)) lc(IntuitionBase, -246, 0, 0, 0, 0, (u32)mac_window->WScreen, 0, 0, 0); }      /* ScreenToBack */
		else if (m->Class == IDCMP_RAWKEY && !(m->Qualifier & 0x200)) in_put(1, c);
		if (m->Class == IDCMP_MOUSEBUTTONS && (c & 0x7F) == 0x68) { in_put(2, c & 0x80); mlog("button %x at %d,%d\n", c, m->MouseX, m->MouseY); }
		in_x = m->MouseX < 0 ? 0 : m->MouseX; in_y = m->MouseY < 0 ? 0 : m->MouseY; in_move = 1;
		exec(-378, 0, 0, 0, (u32)m);
	}
}
const struct part input_part = { 0, 0, input_tick, 0 };
