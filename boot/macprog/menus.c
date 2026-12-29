/* The Mac's menus as Intuition menu strips on the Mac programs' windows. */
#include <exec/types.h>
#include <intuition/intuition.h>
#include "macprog.h"
int menus_message(struct IntuiMessage *q) { (void)q; return 0; }
void menus_active(struct Window *a, u32 zone) { (void)a; (void)zone; }
void menus_window(struct Window *a, int on) { (void)a; (void)on; }
void menus_close(void) { }
void menus_gate(struct gate *g) { (void)g; mac_stop("a gate word without a meaning"); }
