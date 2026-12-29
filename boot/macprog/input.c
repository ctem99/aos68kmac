/* Keys, button and pointer out of the window's messages into inq; adb.c gives them to the Mac. */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <libraries/commodities.h>
#include "macprog.h"
#define END_KEY 0x45                      /* Esc, with Ctrl and an Amiga key: the end of the Mac OS */
struct inp inq[64]; volatile u8 in_h, in_t, in_move; volatile u16 in_x, in_y;
static void in_put(u32 key, u32 code) { if ((u8)(in_h - in_t) < 63) { inq[in_h & 63].key = key; inq[in_h & 63].code = code; in_h++; } }
/* The key that changes between the Mac's screen and the one before it, from either side: a commodity while the program runs. Control with Tab: every Mac
 * keyboard has both. An Amiga key with Alt is a mouse button for Intuition; Left Amiga M needs a key F11. Without commodities.library the program runs without it */
#define SWITCH_KEY "control tab"
static void *cx; static struct MsgPort *cx_port; static u32 broker;
static u32 cxo(u32 type, u32 a, u32 b) { u32 o = lc(cx, -30, type, 0, 0, 0, a, b, 0, 0); if (o) lc(cx, -84, 0, 0, 0, 0, broker, o, 0, 0); return o; }      /* CreateCxObj, AttachCxObj */
static u32 cx_filter(u32 f, u32 type, u32 a) { u32 o = lc(cx, -30, type, 0, 0, 0, a, 0, 0, 0); if (o) lc(cx, -84, 0, 0, 0, 0, f, o, 0, 0); return o; }
static const char *input_open(const struct args *a)
{
	static struct NewBroker nb = { NB_VERSION, "OpenMacProgram", "Macintosh Software Support", "Control Tab: screen", NBU_DUPLICATE, 0, 0, 0, 0 };
	u32 f;
	(void)a;
	if (!(cx = (void *)exec(-552, 37, 0, 0, (u32)"commodities.library")) || !(cx_port = (void *)exec(-666, 0, 0, 0, 0))) return 0;
	nb.nb_Port = cx_port;
	if (!(broker = lc(cx, -36, 0, 0, 0, 0, (u32)&nb, 0, 0, 0))) return 0;                  /* CxBroker */
	if ((f = cxo(CX_FILTER, (u32)SWITCH_KEY, 0)) && cx_filter(f, CX_SEND, (u32)cx_port)) cx_filter(f, CX_TRANSLATE, 0);
	if (!lc(cx, -66, 0, 0, 0, 0, broker, 0, 0, 0)) lc(cx, -42, 1, 0, 0, 0, broker, 0, 0, 0);    /* CxObjError, ActivateCxObj */
	return 0;
}
static void input_close(void)
{
	void *m;
	if (broker) lc(cx, -54, 0, 0, 0, 0, broker, 0, 0, 0);                                    /* DeleteCxObjAll */
	if (cx_port) { while ((m = (void *)exec(-372, 0, 0, (u32)cx_port, 0))) exec(-378, 0, 0, 0, (u32)m); exec(-672, 0, 0, (u32)cx_port, 0); }
	if (cx) exec(-414, 0, 0, 0, (u32)cx);
	broker = 0; cx_port = 0; cx = 0;
}
static void switch_look(void)
{
	void *m;
	while (cx_port && (m = (void *)exec(-372, 0, 0, (u32)cx_port, 0))) {
		u32 type = lc(cx, -138, 0, 0, 0, 0, (u32)m, 0, 0, 0), id = lc(cx, -150, 0, 0, 0, 0, (u32)m, 0, 0, 0);      /* CxMsgType, CxMsgID */
		exec(-378, 0, 0, 0, (u32)m);
		if (type == CXM_COMMAND && (id == CXCMD_DISABLE || id == CXCMD_ENABLE)) lc(cx, -42, id == CXCMD_ENABLE, 0, 0, 0, broker, 0, 0, 0);
		if (type != CXM_IEVENT || !mac_window) continue;
		if (L((u32)IntuitionBase + 60) == (u32)mac_window->WScreen) lc(IntuitionBase, -246, 0, 0, 0, 0, (u32)mac_window->WScreen, 0, 0, 0);     /* FirstScreen; ScreenToBack */
		else { lc(IntuitionBase, -252, 0, 0, 0, 0, (u32)mac_window->WScreen, 0, 0, 0); lc(IntuitionBase, -450, 0, 0, 0, 0, (u32)mac_window, 0, 0, 0); }      /* ScreenToFront, ActivateWindow */
	}
}
static void input_tick(u32 n)
{
	struct IntuiMessage *m;
	(void)n;
	switch_look();
	if (!mac_window) return;
	while ((m = (void *)exec(-372, 0, 0, (u32)mac_window->UserPort, 0))) {              /* GetMsg */
		u32 c = m->Code;
		if (m->Class == IDCMP_RAWKEY && c == END_KEY && m->Qualifier & 8 && m->Qualifier & 0xC0) mac_end(E_KEY, 0);
		else if (m->Class == IDCMP_RAWKEY && !(m->Qualifier & 0x200)) in_put(1, c);
		if (m->Class == IDCMP_MOUSEBUTTONS && (c & 0x7F) == 0x68) { in_put(2, c & 0x80); mlog("button %x at %d,%d\n", c, m->MouseX, m->MouseY); }
		in_x = m->MouseX < 0 ? 0 : m->MouseX; in_y = m->MouseY < 0 ? 0 : m->MouseY; in_move = 1;
		exec(-378, 0, 0, 0, (u32)m);
	}
}
const struct part input_part = { input_open, 0, input_tick, input_close };
