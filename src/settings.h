/* Our own options, kept in MaximumTilt.ini beside the controls. */
#ifndef SETTINGS_H
#define SETTINGS_H

enum {
    SET_LAYOUT,                        /* one of LAYOUT_; full screen */
    SET_BACKBOX,                       /* one of BACKBOX_ */
    SET_FRAME_RATE,                    /* show it */
    SET_VIBRATION, SET_STRENGTH,       /* of the gamepad with each flipper; strength 1 to 3 */
    SETTINGS
};
enum { LAYOUT_ORIGINAL = 1, LAYOUT_CENTERED };
enum { BACKBOX_FULL = 1, BACKBOX_TEXT };

void settings_load(void);
int  settings_get(int which);
void settings_set(int which, int value);
void settings_save(void);              /* writes what has changed */

/* The name last entered for a high score on any table of either game. */
void settings_last_name(char *out, int size);
void settings_remember_name(const char *name);

#endif
