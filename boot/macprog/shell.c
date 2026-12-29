/* What the program in the Finder's place opens (opener/), and the end with the last Mac program. Now: nothing stands in the Finder's place. */
#include "macprog.h"
static const char *shell_open(const struct args *a)
{
	char **f;
	for (f = a->files; f && *f; f++) mlog("to open: %s\n", *f);
	return 0;
}
void shell_gate(struct gate *g) { mlog("shell: gate %x\n", g->op); mac_stop("a gate word without a meaning"); }
const struct part shell_part = { shell_open, 0, 0, 0 };
