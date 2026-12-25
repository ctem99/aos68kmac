/* ADB game pads: what stage 2's search (s2pad.c) hands over in HWINFO[22]: bits 8-11 the pad's ADB address,
 * bits 12-15 its type; both 0: none. The other bits of the word are not the pad's (bootcfg.h). */
#ifndef PAD_H
#define PAD_H
#define PAD_HW_MASK       0xFF00u
#define PAD_HW(addr, type) ((u32)(addr) << 8 | (u32)(type) << 12)
#define PAD_HW_ADDR(w)    ((w) >> 8 & 15)
#define PAD_HW_TYPE(w)    ((w) >> 12 & 15)

#define PAD_GAMEPAD       1                /* Gravis GamePad */
#define PAD_MOUSESTICK    2                /* Gravis MouseStick II */
#define PAD_BLACKHAWK     3                /* Gravis Blackhawk */
#define PAD_FIREBIRD      4                /* Gravis Firebird */
#define PAD_MACALLY       5                /* MacAlly JoyStick */
#define PAD_SIDEWINDER    6                /* Microsoft SideWinder 3D Pro */
#define PAD_PIPPIN        7                /* Pippin controller */
#endif
