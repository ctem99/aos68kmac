/* C:OpenMacProgram where Macintosh Software Support is not on the volume: the icons of Mac programs and documents name that program (macfs/icons.c), so what an
 * icon, or a name typed behind the command, cannot open is said here. It comes with L:MacFileSystem (../cdfs/install.py); the extra puts the program itself in
 * its place, and OpenMacProgram REMOVE (remove.c) puts this one back. */
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned int u32; typedef int s32;
u32 lc(void *base, s32 lvo, u32 d0, u32 d1, u32 d2, u32 d3, u32 a0, u32 a1, u32 a2, u32 a3);
__asm__("\t.section .text.entry,\"ax\"\n"
	"\t.globl\t_start\n"
	"_start:\tmovem.l\t%d2-%d7/%a2-%a6, -(%sp)\n"
	"\tjsr\tmissing_main\n"
	"\tmovem.l\t(%sp)+, %d2-%d7/%a2-%a6\n"
	"\trts\n"
	"\t.text\n"
	"\t.globl\tlc\n"
	"lc:\tmovem.l\t%d2-%d7/%a2-%a6, -(%sp)\n"
	"\tmovem.l\t48(%sp), %d6/%d7\n"
	"\tmovem.l\t56(%sp), %d0-%d3/%a0-%a3\n"
	"\tmove.l\t%d6, %a6\n"
	"\tjsr\t0(%a6, %d7.l)\n"
	"\tmovem.l\t(%sp)+, %d2-%d7/%a2-%a6\n"
	"\trts\n");
#define L(a) (*(volatile u32 *)(a))
/* the program's own name, the text of the requester and of the Shell */
static const char title[] = "Macintosh Software Support", ok[] = "OK", none[] = "Macintosh Software Support is not installed.",
	not[] = "Not opened: %s\n(Macintosh Software Support is not installed)";

s32 missing_main(void)
{
	void *sys = *(void **)4, *dos, *intuition;
	u32 me = lc(sys, -294, 0, 0, 0, 0, 0, 0, 0, 0), wb = 0, name = 0, es[5], v[1];      /* FindTask */
	if (!L(me + 172)) {                                       /* pr_CLI: started by Workbench, whose message comes first (WaitPort, GetMsg on pr_MsgPort) */
		lc(sys, -384, 0, 0, 0, 0, me + 92, 0, 0, 0);
		wb = lc(sys, -372, 0, 0, 0, 0, me + 92, 0, 0, 0);
	}
	dos = (void *)lc(sys, -552, 36, 0, 0, 0, 0, (u32)"dos.library", 0, 0);
	intuition = (void *)lc(sys, -552, 36, 0, 0, 0, 0, (u32)"intuition.library", 0, 0);
	if (wb && intuition) {
		if (L(wb + 28) > 1) name = L(L(wb + 36) + 8 + 4);       /* sm_NumArgs, sm_ArgList: the second wa_Name */
		v[0] = name;
		es[0] = sizeof es; es[1] = 0; es[2] = (u32)title; es[3] = (u32)(name ? not : none); es[4] = (u32)ok;
		lc(intuition, -588, 0, 0, 0, 0, 0, (u32)es, 0, (u32)v);            /* EasyRequestArgs */
	} else if (!wb && dos) { lc(dos, -948, 0, (u32)none, 0, 0, 0, 0, 0, 0); lc(dos, -948, 0, (u32)"\n", 0, 0, 0, 0, 0, 0); }      /* PutStr */
	if (intuition) lc(sys, -414, 0, 0, 0, 0, 0, (u32)intuition, 0, 0);
	if (dos) lc(sys, -414, 0, 0, 0, 0, 0, (u32)dos, 0, 0);
	if (wb) { lc(sys, -132, 0, 0, 0, 0, 0, 0, 0, 0); lc(sys, -378, 0, 0, 0, 0, 0, wb, 0, 0); }      /* Forbid, ReplyMsg: the program's memory goes with it */
	return 20;
}
