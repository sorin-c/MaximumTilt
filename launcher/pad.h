/* Reading Xbox-style gamepads (XInput). */
#ifndef PAD_H
#define PAD_H
#include <windows.h>

#define PAD_UP     0x0001              /* XInput's own bits */
#define PAD_DOWN   0x0002
#define PAD_LEFT   0x0004
#define PAD_RIGHT  0x0008
#define PAD_START  0x0010
#define PAD_BACK   0x0020
#define PAD_A      0x1000
#define PAD_LT     0x010000            /* ours, as in src/controls.c */
#define PAD_RT     0x020000
#define PAD_SLEFT  0x040000
#define PAD_SRIGHT 0x080000
#define PAD_SUP    0x100000
#define PAD_SDOWN  0x200000
#define PAD_STICK  0x3C0000            /* the left stick, any way */

/* Everything held on any gamepad. right gets the right stick's direction, as
 * PAD_SLEFT and so on; it may be 0. Returns the number of gamepads. */
int read_pads(DWORD *down, DWORD *right);
#endif
