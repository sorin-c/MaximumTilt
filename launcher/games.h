/* The two games, their tables, and installing them from whatever the player has. */
#ifndef GAMES_H
#define GAMES_H
#include "source.h"

enum { GAMES = 2, TABLES = 3, FIRST_TRACK = 2, LAST_TRACK = 23 };

typedef struct {
    const wchar_t *name;
    const wchar_t *folder;             /* where we install it */
    const wchar_t *exe;                /* file name without .EXE, shared by its .DAT and .BMP */
    const wchar_t *bmp;
    DWORD stamp;                       /* PE time stamp of the version MaximumTilt fixes */
} Table;
typedef struct {
    const wchar_t *name;
    const wchar_t *folder;
    const wchar_t *menu;               /* the original selector, which holds its background */
    Table table[TABLES];               /* in the order they are shown */
} Game;
extern const Game games[GAMES];

typedef struct {
    int tables[GAMES];                 /* bit per table installed */
    int music;                         /* Full Tilt! 2 CD tracks installed */
    int strange;                       /* installed tables of a version we have not seen */
    int old16;                         /* found the Windows 3.1 version */
} Found;

/* All paths come back without a final backslash. */
void games_init(void);                 /* choose the folder games are installed in */
const wchar_t *games_root(void);
void game_path(int g, wchar_t *out);
void table_path(int g, int t, wchar_t *out);
int  table_installed(int g, int t);
int  music_installed(void);
int  prepare_table(int g, int t);      /* put the current wrapper beside it; 0 if that failed */
void settings_path(int g, wchar_t *out);        /* creates the file if needed */

/* Installs every table found in a file or folder. Returns 1 if there was at least
 * one; otherwise j->error says why, in words for the player. */
int  install_from(Job *j, const wchar_t *path, Found *found);
#endif
