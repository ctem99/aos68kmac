/* Gates: what this program does itself when the Mac's code comes to a word $71gn (rom.c, drivers.S). In the Mac task, user mode,
 * this program's stack, the system's address map: the Mac's RAM lies at its own addresses, its low memory and ROM go through ha() (MB, MW, ML).
 * AmigaOS is not called here but for Signal and Wait: what needs it goes to the host process (main.c host_call). */
#include "macprog.h"
u32 mac_sp, trap_a0;
u32 mac_trap(const u16 *t, u32 a0, u32 d0)
{
	u32 j[16], i;
	for (i = 0; i < 16; i++) j[i] = 0;
	j[8] = a0; j[0] = d0; j[13] = ML(0x904); j[15] = mac_sp;
	mac_jsr(j, (u32)t);
	trap_a0 = j[8];
	return j[0];
}
u32 mac_tool(const u16 *t, const char *f, const u32 *v, u32 res)
{
	u32 j[16], i, s = mac_sp & ~1u, at;
	for (i = 0; i < 16; i++) j[i] = 0;
	s -= res; at = s;
	for (i = 0; i < res; i += 2) MW(s + i) = 0;
	for (i = 0; f[i]; i++) if (f[i] == 'l') { s -= 4; MW(s) = v[i] >> 16; MW(s + 2) = v[i]; } else { s -= 2; MW(s) = f[i] == 'b' ? v[i] << 8 : v[i]; }
	j[13] = ML(0x904); j[15] = s;
	mac_jsr(j, (u32)t);
	return res == 4 ? ML(at) : res ? MW(at) : 0;
}
static void start_gate(struct gate *g)
{
	u32 *r = g->r;
	switch (g->op & 15) {
	case 0: MW(0xD00) = 5000; MW(0xD02) = 2500; MW(0xB24) = 2500; MW(0xCEA) = 5000; break;     /* TimeDBRA, TimeSCCDB, TimeSCSIDB, TimeRAMDB */
	case 1:                            /* a4: what the MMU's set-up has written of the memory */
		r[14] = ram_base + ram_size; ML(r[12] - 0x14) = r[14];
		MB(r[12] - 0x1A) = 0; MB(r[12] - 0x19) = 1;          /* no MMU for the Mac; addresses of 32 bits */
		break;
	case 2: ML(0x1EF8) = ram_size; ML(0x1EF4) = ram_size - (ram_base + ram_size - ML(0x10C)); break;
	case 3: mp_srh = 0x20; mp_go = 1; break;
	case 4: windows_idle(); saves_idle(); host_idle(); break;        /* trap.c: a program that only asks for events */
	case 5: {                          /* SysError, d0 the number (Inside Macintosh: Operating System Utilities, "System Error Handler") */
		s32 n = (s16)r[0]; u32 i;
		if (n == 42) mac_end(E_OFF, 0);                         /* "you may now switch off": ROM $EE6C */
		if (n >= 0 && n != 40 && n != 30 && n != 31) mac_end(E_ERROR, n);     /* not the welcome, not a disk asked for */
		for (i = 0; i < 16; i++) ML(0xC30 + i * 4) = r[i];      /* the instruction that stood there: MOVEM.L D0-SP,$C30 */
		break;
	}
	case 6: mac_end(E_RESTART, 0);
	case 7: mac_end(E_OFF, 0);
	default: mac_stop("a gate word without a meaning");
	}
}
static void (*const groups[16])(struct gate *g) = { [0] = clock_gate, [1] = disk_gate, [2] = video_gate, [3] = windows_gate, [7] = menus_gate, [4] = start_gate, [5] = scsi_gate, [6] = adb_gate, [8] = shell_gate, [9] = drives_gate, [10] = ext_gate };
void gate_c(struct gate *g)
{
	u32 keep = mac_sp;
	mac_sp = g->r[15];
	if (!groups[g->op >> 4 & 15]) { mlog("gate: %x at %x\n", g->op & 0xFF, g->pc); mac_stop("a gate word without a meaning"); }
	groups[g->op >> 4 & 15](g);
	mac_sp = keep;
}
