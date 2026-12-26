/* Program records: the settings a record of ENVARC:Records can carry (docs/bootmenu.md "Program records"). Each is a
 * cell of the Kickstart extension (cart/diag.h enum dx_id) with its name and values in the words of Hardware Options
 * (cart/bootmenu/bootmenu.c MSG_HW_*; MOVE16, which has no menu entry, in the words of Picasso96 Enabled/Disabled;
 * the joystick layer's in those of Joystick Options, MSG_JOY_*, with "Joystick" before the gadget's name);
 * a value's number is the cell's value (Display Updates: the render divisor, vecs.c render_div; Paula: autocfg.h
 * PAULA_*; Chip Set: chip.c chip_set; Agnus: chip.c chip_ntsc; MOVE16: move16.h M16_OFF, not 0 = off; Joystick Layer: adb.c joy_on;
 * Joystick Layout: adb.c joy_layout). Read by C:LoadRecords (amiga/loadrecords.c) and shown by HWProbe RECORDS
 * (bench/hwprobe/records.c); the extension applies a record at the takeover (cart/vbr.c rec_take) and, without the
 * Chip Set and Agnus, at a program's start under the OS (vbr.c rs_ids), taking the cells and values its rec_ok lists: a
 * setting added here goes there too. Needs cart/diag.h first. */
#ifndef RECORDS_H
#define RECORDS_H
#define RC_WORDS 5
struct rc_word { unsigned int val; const char *word; };
struct rc_name { unsigned short id, n; const char *name; struct rc_word w[RC_WORDS]; };
static const struct rc_name rc_names[] = {
	{ D_RENDER_DIV, 2, "Display Updates", { { 1, "Every Frame" }, { 2, "Every Second Frame" } } },
	{ D_PAULA_LEVEL, 4, "Paula", { { 0, "Disabled" }, { 1, "Minimum" }, { 2, "Standard" }, { 3, "Maximum" } } },
	{ D_CHIPSET, 5, "Chip Set", { { 0, "OCS" }, { 1, "ECS" }, { 2, "AGA" }, { 3, "CD32" }, { 4, "Chunky" } } },
	{ D_NTSC, 2, "Agnus", { { 0, "PAL" }, { 1, "NTSC" } } },
	{ D_MOVE16, 2, "MOVE16", { { 0, "Enabled" }, { 1, "Disabled" } } },
	{ D_JOY_ON, 2, "Joystick Layer", { { 0, "Disabled" }, { 1, "Enabled" } } },
	{ D_JOY_LAYOUT, 3, "Joystick Layout", { { 0, "1 Button" }, { 1, "2 Buttons" }, { 2, "CD32" } } },
};
#define RC_NAMES (sizeof rc_names / sizeof rc_names[0])
#endif
