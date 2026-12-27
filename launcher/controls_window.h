/* The window for choosing keys and gamepad buttons. */
#ifndef CONTROLS_WINDOW_H
#define CONTROLS_WINDOW_H
#include <windows.h>

/* Shows the controls in one settings file. On Save, writes them to every file in
 * the list. Returns when the window is closed. */
void controls_window(HWND owner, wchar_t files[][MAX_PATH], int count);
#endif
