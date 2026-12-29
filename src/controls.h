/* Keyboard and gamepad controls, read from MaximumTilt.ini. */
#ifndef CONTROLS_H
#define CONTROLS_H
#include <windows.h>

enum {
    /* sent to the game as its own key settings, in the order it stores them */
    ACT_LEFT_FLIPPER, ACT_RIGHT_FLIPPER, ACT_PLUNGER,
    ACT_NUDGE_LEFT, ACT_NUDGE_RIGHT, ACT_NUDGE_UP,
    ACT_KEYS,
    /* menu commands, run once per press */
    ACT_PAUSE = ACT_KEYS, ACT_NEW_GAME, ACT_FULL_SCREEN, ACT_MUSIC, ACT_SOUND, ACT_EXIT,
    ACT_MENU,
    ACT_COUNT
};

void controls_init(HINSTANCE self);
/* Which actions are held now. The keyboard counts only while front is true. */
void controls_read(int held[ACT_COUNT], int front);
/* Is this key message for a key bound in the settings file? */
int  controls_uses_key(WPARAM wp, LPARAM lp);
/* Does the settings file give this action its own keys? */
int  controls_moved(int action);
int  controls_pad_present(void);

/* For the in-game menu. Codes are virtual keys or PAD_ masks. */
enum { SET_OK, SET_UNKNOWN, SET_MENU, SET_NOT_SAVED };
/* Gives an action one key or button (0: none), saving it to the settings file. */
int  controls_set(int action, int pad, DWORD code);
int  controls_reset(void);
/* An action's keys or buttons as text; gameKey is what the game itself uses. */
void controls_text(int action, int pad, int gameKey, char *out, int size);
/* The virtual key of a key message, telling left and right Shift, Ctrl and Alt apart. */
DWORD controls_side_key(WPARAM wp, LPARAM lp);
/* Every button held now. */
DWORD controls_pad_down(void);

/* The same, with the right stick as the D-pad. */
DWORD controls_pad_menu(void);
/* Pushes the left or right side of the gamepad for a moment; strength 1 to 3. */
void controls_rumble(int right, int strength);
void controls_rumble_poll(void);
/* The settings file in use, or the one to make; path holds MAX_PATH + 32. */
void controls_file(char *path);

/* XInput's own button bits, then ours for the triggers and left stick */
#define PAD_UP      0x0001
#define PAD_DOWN    0x0002
#define PAD_LEFT    0x0004
#define PAD_RIGHT   0x0008
#define PAD_START   0x0010
#define PAD_BACK    0x0020
#define PAD_A       0x1000
#define PAD_B       0x2000
#define PAD_X       0x4000
#define PAD_LT      0x010000
#define PAD_RT      0x020000
#define PAD_SLEFT   0x040000
#define PAD_SRIGHT  0x080000
#define PAD_SUP     0x100000
#define PAD_SDOWN   0x200000

#endif
