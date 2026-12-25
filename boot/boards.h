#ifndef BOARDS_H
#define BOARDS_H
/* Displays found by stage 2 (s2video.c), read by Picasso96's Mac.card and Hardware Options: in HWX (autocfg.h) */
#define BRD_COUNT   20      /* HWX[20]: further displays, 0-4; 0 also with an older loader */
#define BRD_MAIN    21      /* HWX[21]: the chip set display: colour kind | slot << 8 | BRF_* << 16; 0: not known (older loader) */
#define BRD_FIRST   24      /* HWX[24..63]: 4 records of 10 longs */
#define BRD_MAX     4
#define BRD_LONGS   10
#define BR_FB       0       /* physical address of the first pixel */
#define BR_ROW      1       /* bytes per row */
#define BR_SIZE     2       /* width << 16 | height */
#define BR_DEPTH    3       /* 8, 16 or 32 */
#define BR_END      4       /* physical end of the video RAM; 0: not known */
#define BR_KIND     5       /* BRK_* */
#define BR_SLOTBASE 6       /* $Fs000000, base of the registers */
#define BR_SLOT     7       /* slot | sResource id << 8 | mode << 16 */
#define BR_FLAGS    8       /* BRF_* */
#define BR_HW       9       /* DrSW << 16 | DrHW of the sResource */
#define BRK_NONE    0       /* no colour chip known: 16 and 32 bits only */
#define BRK_DAFB    1       /* built-in video: CLUT and video base at $F98002xx, $F980000x */
#define BRK_MDC     2       /* slot + $200200 / $200207 */
#define BRK_TOBY    3       /* slot + $9001C / $90018, values inverted */
#define BRK_JET     4       /* slot + $E0E000 / $E0E001 */
#define BRF_SWAPPED 1       /* the Mac's main display, given away by "Chip Set Display" */
#endif
