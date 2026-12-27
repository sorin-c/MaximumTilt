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

#endif
