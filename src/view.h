/* Full screen: puts the table in the middle of the screen, as large as it fits or larger,
 * and the scores beside it. */
#ifndef VIEW_H
#define VIEW_H
#include <windows.h>

/* The game's picture and where things are in it. */
typedef struct {
    const DWORD *px;                   /* 0x00RRGGBB, no gaps between the rows */
    int  w, h;
    double flippers;                   /* halfway between the tips of the lower two, from the left */
    int  first;                        /* Full Tilt! 1: a score panel at the right, with these */
    RECT score, player, upper, lower;  /* lower is empty on tables with a single text box */
    int  players;
} Table;
/* A text of Full Tilt! 2, which stands on its own beside the table. */
typedef struct { int x, y, w, h; const DWORD *px; } Text;   /* 0xAARRGGBB */

/* Finds the outline of the table; the picture must be complete. */
void view_measure(const Table *t);
int  view_measured(void);
/* Works out where everything goes, for the options set now. */
int  view_layout(int w, int h);
void view_free(void);
void view_players(int n);               /* in this game */
void view_texts(const Text *t, int n);
int  view_text_count(void);
void view_changed(int x0, int y0, int x1, int y1);   /* a part of the game's picture */
int  view_waiting(void);               /* something is still to be shown */
/* Draws what has changed, or everything, in a window whose corner is at x, y. */
void view_show(HDC to, int x, int y, int everything);
void view_to_table(int *x, int *y);    /* from the window to the game's picture */

#endif
