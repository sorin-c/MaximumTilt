/* The in-game menu: a window over the table, worked by keyboard, mouse or gamepad. */
#ifndef MENU_H
#define MENU_H
#include <windows.h>
#include "controls.h"

/* The games' own menu commands that ours uses. */
enum { CMD_NEW_GAME = 101, CMD_EXIT = 105, CMD_SOUNDS = 201,
       CMD_MUSIC = 202, CMD_PAUSE = 402, CMD_FULL_SCREEN = 403, CMD_PLAYERS_1 = 408 };

/* What the menu needs from the game (in maximumtilt.c). */
const char *game_name(void);
HWND game_window(void);
int  game_is_paused(void);
void game_command(int id);
int  game_checked(int id);             /* is this command ticked in the game's menu? */
int  game_key(int action);             /* the key set in the game itself */

/* The table's best scores, best first; an unused place has a negative score. */
enum { HIGH_SCORES = 5 };
typedef struct { char name[32]; int score; } HighScore;    /* as the game keeps them */
const HighScore *game_high_scores(void);
void game_clear_scores(void);

int  menu_is_open(void);
void menu_open(void);
void menu_close(int resume);
/* Called all the time while open, with the actions held now. */
void menu_poll(const int held[ACT_COUNT], int front);
/* Offered every key message for the game; returns 1 if it was for the menu. */
int  menu_takes_key(const MSG *m);

#endif
