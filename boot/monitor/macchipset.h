/* the Mac display's monitor driver (macchipset.c) and what opens its mode (bench/montest.c, install.py reads the ID) */
#ifndef MACCHIPSET_H
#define MACCHIPSET_H
/* the monitor's number: 3.1 has 1 to 10, its sources two more (motivator.h 11, motivatim.h 12); 'M' here, as Picasso96
 * takes 'P' ($50001000, p96/install.py) */
#define MC_MONITOR_NUM  0x4D00
#define MC_MODE_ID      0x4D009024               /* 35 ns, not interlaced: the key of VGAPRODUCT_KEY ($39024, modeid.h) */
#define MC_MONITOR_NAME "macchipset.monitor"
#define MC_MODE_PREFIX  "MacChipset:"            /* then the size: "MacChipset:640x480" */
#endif
