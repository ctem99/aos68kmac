/* find.c, the search and the list alone, for the preferences program (built there with -DPREFS: without the window and the part). One caller, one process */
#ifndef FIND_H
#define FIND_H
#include "settings.h"
struct List;
int systems_open(void);                                      /* 0: no memory */
void systems_scan(const struct settings *s);                 /* every medium and the image files that s names; the list is anew, take it out of a gadget before */
int systems_image(const char *file);                         /* an image file more; its line, -1: no room. The same for the list */
struct List *systems_list(void);                             /* a node's name: a line of systems_columns's columns, for a font of one width */
extern const char *const systems_columns;
u32 systems_n(void);
int systems_ready(void);                                     /* the ROM is one that programs start with */
s32 systems_chosen(const struct settings *s);                /* the line that s has chosen, -1: none or not there */
int systems_startable(s32 n);
const char *systems_place(s32 n);                            /* where it lies, in words */
const char *systems_rom(void);                               /* the ROM found, in words */
int systems_choose(struct settings *s, s32 n);               /* the lines SYSTEM, PLACE and IMAGE; -1: the image files alone. 0: no room */
s32 systems_volume(u32 id);                                  /* the line of the volume with this volume_id (kept.c), -1: not there */
const char *systems_name(s32 n);                             /* its name, Latin 1 */
int systems_blocks(void *n, u32 block, u32 count, void *to); /* blocks of 512 bytes from the start of the volume of line n; 0: read */
void systems_close(void);
#endif
