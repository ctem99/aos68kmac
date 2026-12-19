/* the Mac displays' sizes and video timings: Mac.card's mode (card.c mac_timing), the chip set's monitor driver
 * (../monitor/macchipset.c: its sizes and frame rates) and what opens its modes (../bench/montest.c,
 * ../bench/hwprobe/speed.c, ../monitor/install.py and ../tests/run.py read the table).
 * Apple's video timings (Apple Display Video Timing; Linux drivers/video/fbdev/macmodes.c):
 * pixel clock, horizontal active/front porch/sync/back porch, vertical the same. 640x480 is the
 * 13" RGB / 12" mode the Quadra 800's DAFB runs: 30.24 MHz, 864 x 525, 35.0 kHz, 66.67 Hz.
 * The order is part of the driver's display IDs (macchipset.h MC_ID): a new size goes to the end. */
#ifndef MACMODES_H
#define MACMODES_H
static const struct { unsigned short w, h, hfp, hs, hbp, vfp, vs, vbp; unsigned int pclk; } mac_modes[] = {
	{  512, 384, 16,  32,  80, 1, 3, 19,  15667200 },   /* 12" monochrome/RGB, 60.15 Hz */
	{  640, 480, 64,  64,  96, 3, 3, 39,  30240000 },   /* 13"/14" RGB, 66.67 Hz */
	{  640, 870, 32,  80,  80, 3, 3, 42,  57283200 },   /* 15" portrait, 75.08 Hz */
	{  800, 600, 40, 128,  88, 1, 4, 23,  40000000 },   /* SVGA (VESA), 60.32 Hz */
	{  832, 624, 32,  64, 224, 1, 3, 39,  57283200 },   /* 16" RGB, 74.55 Hz */
	{ 1024, 768, 32,  96, 176, 3, 3, 30,  80000000 },   /* 19" RGB, 74.93 Hz */
	{ 1152, 870, 32, 128, 144, 3, 3, 39, 100000000 },   /* 21" RGB, 75.06 Hz */
};
#define MAC_MODES ((int)(sizeof mac_modes / sizeof mac_modes[0]))
#endif
