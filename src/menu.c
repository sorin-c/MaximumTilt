/* The in-game menu.
 *
 * Two borderless windows owned by the game's: one that darkens the table and the
 * panel on it. So it works the same in a window and in full screen, and never
 * touches how the game draws. They do not take the focus: the game would pause
 * and stop listening. Keys reach the menu through the game's message loop, and
 * the gamepad through poll_controls.
 *
 * Sizes are in points; density is the number of pixels in one. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <string.h>
#include "menu.h"
#include "paint.h"
#include "settings.h"

enum { PAGE_MAIN, PAGE_TABLES, PAGE_NEW, PAGE_CONTROLS, PAGE_SCORES, PAGE_CLEAR, PAGE_NAME };
enum { ID_RESUME = 1, ID_NEW, ID_PLAYERS, ID_TABLES = ID_PLAYERS + 4, ID_SCORES, ID_CONTROLS, ID_EXIT,
       ID_FULL, ID_SOUNDS, ID_MUSIC, ID_VIBRATION, ID_STRENGTH, ID_ZOOM = ID_STRENGTH + 3,
       ID_BACKBOX, ID_RATE = ID_BACKBOX + 3, ID_BACK, ID_YES, ID_RESET, ID_SAVE,
       ID_TABLE, ID_CELL = ID_TABLE + TABLES };          /* a cell for each action and device */
enum { BUTTON, STRONG, LIT, SWITCH, SLIDER, ALL_TABLES, TABLE, CELL };
static const char *const actionText[ACT_COUNT] = {
    "Left flipper", "Right flipper", "Plunger", "Nudge left", "Nudge right", "Nudge up",
    "Pause", "New game", "Full screen", "Music", "Sounds", "Exit", "This menu" };

#define DARK        0xff0d0f17u
#define NIGHT       0xff0a0d14u
#define MUTED       0xffa3a8b8u
#define CAPTURE_MS  8000               /* give up waiting for a key or button */
#define FADE_MS     900                /* the menu fades while the zoom is changed */

typedef struct { int id, kind, column, on, off; const char *text; double x, y, w, h; } Item;

static HWND   win, dim;
static Canvas canvas;
static Item   item[48];
static int    items;
static double density, panelW, panelH;
static int    dirty;                    /* draw it again */
static int    open_, page, selected;
static int    modal;                    /* shown in place of the game's own window */
static int    selectedMain;             /* where the player left the first page */
static int    newPlayers;               /* for the next new game */
static int    pausedIt;                 /* we paused the game, so we resume it */
static int    capture;                  /* waiting for a new key or button */
static int    captureReady;             /* gamepad was let go since we asked */
static DWORD  captureStart, captureMask, openedAt;
static int    menuKeyWait;              /* ignore the menu key until it is let go */
static BYTE   swallow[256];             /* keys whose release is ours too */
static POINT  mouse;                    /* where it last was, on the screen */
static int    dragging;                 /* the slider */
static int    fading;
static DWORD  fadeStart;
static char   note[96];
static int    lit = -1;                 /* the new score */
static struct { char *text; int size, fresh, place, saved; const char *score, *player; } name;

int menu_is_open(void) { return open_; }
static void redraw(void) { dirty = 1; }
static int is_cell(int id) { return id >= ID_CELL; }
static int cell_action(int id) { return (id - ID_CELL) / 2; }
static int cell_pad(int id) { return (id - ID_CELL) & 1; }

static DWORD table_color(int t)
{
    static const DWORD c[TABLES] = { 0xff5cadff, 0xffff8038, 0xff33ccb8, 0xff80e04d, 0xffff5c66, 0xffbd85ff };
    return c[t];
}
static DWORD accent(void) { return table_color(game_table()); }

/* ---------- what is on each page ---------- */
static Item *add(int id, int kind, int column, const char *text, double x, double y, double w, double h)
{
    Item *i = &item[items++];
    memset(i, 0, sizeof *i);
    i->id = id; i->kind = kind; i->column = column; i->text = text;
    i->x = x; i->y = y; i->w = w; i->h = h;
    return i;
}
static Item *find(int id)
{
    int i;
    for (i = 0; i < items; i++) if (item[i].id == id) return &item[i];
    return 0;
}
static int tables_installed(void)
{
    int i, n = 0;
    for (i = 0; i < TABLES; i++) n += table_installed(i);
    return n;
}
static int have_scores(void) { return game_high_scores()[0].score >= 0; }

#define PAD  16.0
#define GAP  8.0
#define ROW  40.0
#define TALL 44.0
#define HEAD 47.0                       /* the two lines of the title */
#define HINT 24.0
static void add_choice(int id, int column, double x, double y, double w, int n, const char *const *text, int value, int off)
{
    int i;
    double one = (w - 6 * (n - 1)) / n;
    for (i = 0; i < n; i++)
        add(id + i, value == i + 1 ? LIT : BUTTON, column, text[i], x + i * (one + 6), y, one, ROW)->off = off;
}
static void lay_main(void)
{
    static const char *const digits[] = { "1", "2", "3", "4" }, *const strengths[] = { "Light", "Medium", "Strong" },
                      *const backboxes[] = { "Full", "Small", "Text" };
    double x = PAD, w = 316, half = (w - GAP) / 2, y = PAD + HEAD + GAP, left;
    int over = game_is_over(), full = game_is_full(), pad = controls_pad_present();
    if (!over) {
        add(ID_RESUME, STRONG, 0, "Resume", x, y, half, TALL);
        add(ID_NEW, BUTTON, 0, "New game", x + half + GAP, y, half, TALL);
    } else add(ID_NEW, STRONG, 0, "New game", x, y, w, TALL);
    y += TALL + GAP;
    add_choice(ID_PLAYERS, 0, x + 88, y, w - 88, 4, digits, newPlayers, 0); y += ROW + GAP;
    if (tables_installed() > 1) { add(ID_TABLES, ALL_TABLES, 0, "TABLES", x, y, w, 64); y += 64 + GAP; }
    add(ID_SCORES, BUTTON, 0, "High scores", x, y, w, TALL); y += TALL + GAP;
    add(ID_CONTROLS, BUTTON, 0, "Controls", x, y, w, TALL); y += TALL + GAP;
    add(ID_EXIT, BUTTON, 0, "Exit", x, y, w, TALL); y += TALL;
    left = y;

    x += w + PAD; y = PAD;
    add(ID_FULL, SWITCH, 1, "Full screen", x, y, w, ROW)->on = full; y += ROW + GAP;
    add(ID_SOUNDS, SWITCH, 1, "Sounds", x, y, w, ROW)->on = game_checked(CMD_SOUNDS); y += ROW + GAP;
    add(ID_MUSIC, SWITCH, 1, "Music", x, y, w, ROW)->on = game_checked(CMD_MUSIC); y += ROW + GAP;
    { Item *i = add(ID_VIBRATION, SWITCH, 1, pad ? "Vibration" : "Vibration (gamepad)", x, y, w, ROW);
      i->on = pad && settings_get(SET_VIBRATION); i->off = !pad; y += ROW + GAP; }
    if (pad && settings_get(SET_VIBRATION)) {
        add_choice(ID_STRENGTH, 1, x, y, w, 3, strengths, settings_get(SET_STRENGTH), 0); y += ROW + GAP;
    }
    add(ID_ZOOM, SLIDER, 1, "Zoom", x + 88, y, w - 88, ROW)->off = !full; y += ROW + GAP;
    if (game_is_first()) {
        add_choice(ID_BACKBOX, 1, x + 88, y, w - 88, 3, backboxes, settings_get(SET_BACKBOX), !full); y += ROW + GAP;
    }
    add(ID_RATE, SWITCH, 1, "Show frame rate", x, y, w, ROW)->on = settings_get(SET_FRAME_RATE); y += ROW;
    panelW = 3 * PAD + 2 * w; panelH = (left > y ? left : y) + HINT + PAD / 2;
}
static void lay_tables(void)
{
    int i, n = 0;
    double y = PAD + HEAD + GAP, w = 316;
    for (i = 0; i < TABLES; i++) {
        if (!table_installed(i)) continue;
        add(ID_TABLE + i, TABLE, n & 1, table_name(i), PAD + (n & 1) * (w + GAP), y + n / 2 * (48 + GAP), w, 48);
        n++;
    }
    y += (n + 1) / 2 * (48 + GAP);
    panelW = 2 * PAD + 2 * w + GAP;
    add(ID_BACK, BUTTON, 0, "Close", PAD, y, panelW - 2 * PAD, TALL);
    panelH = y + TALL + HINT + PAD / 2;
}
static void lay_question(const char *yes)
{
    double half, y = PAD + HEAD + 15 + 2 * GAP;
    panelW = 380; half = (panelW - 2 * PAD - GAP) / 2;
    add(ID_YES, BUTTON, 0, yes, PAD, y, half, TALL);
    add(ID_BACK, STRONG, 0, "Cancel", PAD + half + GAP, y, half, TALL);
    panelH = y + TALL + PAD;
}
#define CELL_X 180.0
#define CELL_H 25.0
static void lay_controls(void)
{
    int i;
    double y = PAD + HEAD + 20, w = 214;
    for (i = 0; i < ACT_COUNT; i++, y += CELL_H + 2) {
        add(ID_CELL + i * 2, CELL, 0, 0, CELL_X, y, w, CELL_H);
        add(ID_CELL + i * 2 + 1, CELL, 1, 0, CELL_X + w + 6, y, w, CELL_H);
    }
    y += 6;
    panelW = CELL_X + 2 * w + 6 + PAD;
    add(ID_RESET, BUTTON, 0, "Reset all controls", PAD, y, 220, 36);
    add(ID_BACK, STRONG, 1, "Back", PAD + 220 + GAP, y, panelW - 2 * PAD - 220 - GAP, 36);
    panelH = y + 36 + HINT + PAD / 2;
}
#define SCORE_H 48.0
static void lay_scores(void)
{
    double y = PAD + HEAD + GAP + HIGH_SCORES * (SCORE_H + 6) + 6, side = have_scores() ? 116 : 0;
    panelW = 480;
    if (side) add(ID_YES, BUTTON, 0, "Clear", PAD, y, 110, TALL);
    add(ID_BACK, STRONG, 0, "Done", PAD + side, y, panelW - 2 * PAD - side, TALL);
    panelH = y + TALL + PAD;
}
static void lay_name(void)
{
    double y = PAD + HEAD + GAP;
    panelW = 560;
    add(ID_SAVE, STRONG, 0, "Save", panelW - PAD - 90, y, 90, TALL);
    panelH = y + TALL + HINT + PAD / 2;
}
static void lay(void)
{
    items = 0;
    switch (page) {
    case PAGE_MAIN:     lay_main(); break;
    case PAGE_TABLES:   lay_tables(); break;
    case PAGE_NEW:      lay_question("New game"); break;
    case PAGE_CLEAR:    lay_question("Clear"); break;
    case PAGE_CONTROLS: lay_controls(); break;
    case PAGE_SCORES:   lay_scores(); break;
    case PAGE_NAME:     lay_name(); break;
    }
    if (!find(selected))               /* it has gone, such as when a game has ended */
        selected = page == PAGE_MAIN ? item[0].id : page == PAGE_TABLES ? ID_TABLE + game_table() :
                   page == PAGE_CONTROLS ? ID_CELL + controls_pad_present() : page == PAGE_NAME ? ID_SAVE : ID_BACK;
}

/* ---------- drawing ---------- */
#define D(v) ((v) * density)
static void middle_text(int f, DWORD col, double x, double y, double w, double h, const char *s)
{
    paint_text(&canvas, f, col, D(x) + (D(w) - text_width(f, s)) / 2, D(y) + (D(h) - font_height(f)) / 2, s);
}
static void left_text(int f, DWORD col, double x, double y, double w, double h, const char *s)
{
    paint_text_in(&canvas, f, col, D(x), D(y) + (D(h) - font_height(f)) / 2, D(w), s);
}
static void right_text(int f, DWORD col, double x1, double y, double h, const char *s)
{
    paint_text(&canvas, f, col, D(x1) - text_width(f, s), D(y) + (D(h) - font_height(f)) / 2, s);
}
static void box(double x, double y, double w, double h, double r, DWORD c)
{
    paint_box(&canvas, D(x), D(y), D(x + w), D(y + h), D(r), c);
}
static void ring(double x, double y, double w, double h, double r, double t, DWORD c)
{
    paint_ring(&canvas, D(x), D(y), D(x + w), D(y + h), D(r), D(t), c);
}
static void blend(double x, double y, double w, double h, double r, DWORD a, DWORD b, int down)
{
    DWORD c[2];
    c[0] = a; c[1] = b;
    paint_blend(&canvas, D(x), D(y), D(x + w), D(y + h), D(r), c, 2, down);
}
static void title(const char *small, const char *large)
{
    char s[80];
    lstrcpynA(s, small, sizeof s);
    CharUpperA(s);
    left_text(FONT_SMALL, accent(), PAD, PAD, panelW - 2 * PAD, 15, s);
    left_text(FONT_LARGE, WHITE, PAD, PAD + 15, panelW - 2 * PAD, 32, large);
}
static void draw_switch(const Item *i, DWORD ink)
{
    double r = 11, right = i->x + i->w - 12, left = right - r * 3.6, y = i->y + i->h / 2;
    left_text(FONT_MEDIUM, ink, i->x + 12, i->y, left - i->x - 16, i->h, i->text);
    box(left, y - r, right - left, 2 * r, r, i->on ? accent() : paint_alpha(WHITE, i->off ? 0.08 : 0.18));
    r -= 2.5;
    box(i->on ? right - 2.5 - 2 * r : left + 2.5, y - r, 2 * r, 2 * r, r,
        i->on ? WHITE : paint_alpha(paint_mix(WHITE, DARK, 0.25), i->off ? 0.4 : 1));
}
static double slider_x(const Item *i) { return i->x + 11 + (i->w - 22) * settings_get(SET_ZOOM) / 100; }
static void draw_item(const Item *i)
{
    DWORD a = accent(), ink = i->off ? paint_alpha(MUTED, 0.55) : WHITE;
    char s[160];
    double x = i->x, y = i->y, w = i->w, h = i->h;
    int here = i->id == selected, t, n;
    switch (i->kind) {
    case STRONG: case LIT:
        box(x, y, w, h, 10, i->off ? paint_alpha(a, 0.35) : a);
        middle_text(i->kind == LIT ? FONT_MEDIUM : FONT_BODY, i->off ? ink : DARK, x, y, w, h, i->text);
        break;
    case BUTTON:
        box(x, y, w, h, 10, paint_alpha(WHITE, i->off ? 0.05 : here ? 0.16 : 0.10));
        middle_text(h == ROW ? FONT_MEDIUM : FONT_BODY, ink, x, y, w, h, i->text);
        break;
    case SWITCH:
        box(x, y, w, h, 10, paint_alpha(WHITE, i->off ? 0.05 : here ? 0.16 : 0.10));
        draw_switch(i, ink);
        break;
    case SLIDER:
        box(x, y, w, h, 10, paint_alpha(WHITE, i->off ? 0.05 : 0.10));
        box(slider_x(i) - 11, y + 2, 22, h - 4, 8, i->off ? paint_alpha(a, 0.25) : a);
        wsprintfA(s, "%d%%", settings_get(SET_ZOOM));
        middle_text(FONT_MEDIUM, ink, x, y, w, h, s);
        break;
    case ALL_TABLES: {
        DWORD c[TABLES];
        POINT tip;
        int k, reach = (int)(D(8));
        for (t = n = 0; t < TABLES; t++)
            if (table_installed(t)) c[n++] = paint_mix(NIGHT, table_color(t), here ? 0.75 : 0.62);
        paint_blend(&canvas, D(x), D(y), D(x + w), D(y + h), D(10), c, n, 0);
        ring(x, y, w, h, 10, 1.5, paint_alpha(WHITE, 0.45));
        left_text(FONT_LARGE, WHITE, x + 16, y + 6, w, 32, i->text);
        wsprintfA(s, "Choose from %d", n);
        left_text(FONT_SMALL, paint_alpha(WHITE, 0.9), x + 16, y + 39, w, 15, s);
        tip.x = (int)D(x + w - 20); tip.y = (int)D(y + h / 2);
        for (k = -reach * 2; k <= reach * 2; k++) {      /* an arrow to the right */
            double off = (k < 0 ? -k : k) / 2.0;
            paint_box(&canvas, tip.x - off - D(1.5), tip.y + k / 2.0 - D(1.5), tip.x - off + D(1.5),
                      tip.y + k / 2.0 + D(1.5), D(1.5), WHITE);
        }
        break;
    }
    case TABLE:
        t = i->id - ID_TABLE; n = t == game_table(); a = table_color(t);
        box(x, y, w, h, 10, paint_alpha(WHITE, here ? 0.16 : 0.10));
        blend(x, y, w, h, 10, paint_alpha(a, n ? 0.55 : 0.30), paint_alpha(a, n ? 0.20 : 0.04), 0);
        if (n) ring(x, y, w, h, 10, 1.5, a);
        box(x + 12, y + h / 2 - 6, 12, 12, 6, a);
        left_text(FONT_BODY, WHITE, x + 36, y, w - 48, h, i->text);
        if (n) right_text(FONT_SMALL, paint_alpha(WHITE, 0.8), x + w - 12, y, h, "PLAYING");
        break;
    case CELL: {
        int action = cell_action(i->id), pad = cell_pad(i->id);
        box(x, y, w, h, 6, paint_alpha(WHITE, here ? 0.18 : 0.08));
        if (here && capture) lstrcpyA(s, pad ? "Press a button..." : "Press a key...");
        else controls_text(action, pad, pad || action >= ACT_KEYS ? 0 : game_key(action), s, sizeof s);
        left_text(FONT_SMALL, here && capture ? a : WHITE, x + 10, y, w - 20, h, s);
    } }
    if (here && page != PAGE_NAME) ring(x + 1, y + 1, w - 2, h - 2, i->kind == CELL ? 5 : 9, 2.5, WHITE);
}

/* 1234567 -> 1,234,567 */
static void score_text(int n, char *out)
{
    char digits[16];
    int i, len = wsprintfA(digits, "%d", n);
    for (i = 0; i < len; i++) {
        *out++ = digits[i];
        if (i < len - 1 && (len - 1 - i) % 3 == 0) *out++ = ',';
    }
    *out = 0;
}
/* Digits all get the same width, so that the scores line up below each other. */
static double draw_score(int f, DWORD col, double x1, double y, double h, const char *s)  /* where it starts */
{
    int n = lstrlenA(s), cell = text_width(f, "0");
    double x = D(x1), top = D(y) + (D(h) - font_height(f)) / 2;
    while (n--) {
        char c[2] = { s[n], 0 };
        int own = text_width(f, c), room = c[0] >= '0' && c[0] <= '9' ? cell : own;
        x -= room;
        paint_text(&canvas, f, col, x + (room - own) / 2, top, c);
    }
    return x / density;
}
static const DWORD medal[] = { 0xffffcc47, 0xffccd9eb, 0xffe0945c };
static void draw_medal(double x, double y, double r, int place, int taken)     /* the first is 0 */
{
    static const DWORD dark = 0xff1a140f;
    char s[4];
    wsprintfA(s, "%d", place + 1);
    if (place > 2 || !taken) {
        ring(x - r, y - r, 2 * r, 2 * r, r, 1.5, paint_alpha(WHITE, taken ? 0.35 : 0.15));
        middle_text(FONT_SMALL, paint_alpha(WHITE, taken ? 0.85 : 0.35), x - r, y - r, 2 * r, 2 * r, s);
        return;
    }
    blend(x - r, y - r, 2 * r, 2 * r, r, paint_mix(medal[place], WHITE, 0.45), paint_mix(medal[place], dark, 0.25), 1);
    ring(x - r * 0.8, y - r * 0.8, r * 1.6, r * 1.6, r, 1, paint_alpha(dark, 0.3));
    middle_text(FONT_SMALL, dark, x - r, y - r, 2 * r, 2 * r, s);
}
static void draw_scores(void)
{
    const HighScore *list = game_high_scores();
    double y = PAD + HEAD + GAP, w = panelW - 2 * PAD;
    int i;
    for (i = 0; i < HIGH_SCORES; i++, y += SCORE_H + 6) {
        int taken = list[i].score >= 0;
        double from;
        char s[24], who[sizeof list[i].name + 1];
        if (i == lit) {
            double pulse = 0.5 + 0.5 * sin(GetTickCount() / 250.0);
            blend(PAD, y, w, SCORE_H, 10, paint_alpha(accent(), 0.42), paint_alpha(accent(), 0.16), 0);
            ring(PAD, y, w, SCORE_H, 10, 1.5, paint_alpha(accent(), 0.55 + 0.45 * pulse));
        } else if (taken && !i)
            blend(PAD, y, w, SCORE_H, 10, paint_alpha(medal[0], 0.24), paint_alpha(medal[0], 0.06), 0);
        else box(PAD, y, w, SCORE_H, 10, paint_alpha(WHITE, taken ? 0.07 : 0.03));
        draw_medal(PAD + 24, y + SCORE_H / 2, 14, i, taken);
        if (!taken) continue;
        score_text(list[i].score, s);
        from = draw_score(FONT_BODY, i ? WHITE : paint_mix(medal[0], WHITE, 0.25), PAD + w - 12, y, SCORE_H, s);
        lstrcpynA(who, list[i].name, sizeof who);
        left_text(FONT_BODY, who[0] ? WHITE : MUTED, PAD + 48, y, from - 10 - PAD - 48, SCORE_H,
                  who[0] ? who : "No name");
    }
    if (!have_scores())
        middle_text(FONT_SMALL, MUTED, PAD, PAD + HEAD + GAP, w, HIGH_SCORES * (SCORE_H + 6) - 6,
                    "Your best games will be listed here.");
}
static void draw_name(void)
{
    double x = PAD, y = PAD + HEAD + GAP, w = panelW - 2 * PAD - 98, from;
    int wide;
    from = draw_score(FONT_LARGE, paint_mix(accent(), WHITE, 0.35), panelW - PAD, PAD + 15, 32, name.score);
    draw_medal(from - 24, PAD + 31, 16, name.place, 1);
    box(x, y, w, TALL, 10, paint_alpha(WHITE, 0.08));
    ring(x, y, w, TALL, 10, 1.5, accent());
    wide = text_width(FONT_BODY, name.text);
    if (!name.text[0]) left_text(FONT_BODY, MUTED, x + 14, y, w - 28, TALL, "Your name");
    else if (name.fresh)               /* typing replaces it */
        paint_box(&canvas, D(x + 10), D(y + 8), D(x + 18) + wide, D(y + TALL - 8), D(4), paint_alpha(accent(), 0.45));
    if (name.text[0]) left_text(FONT_BODY, WHITE, x + 14, y, w - 20, TALL, name.text);
    if (GetTickCount() % 1000 < 550)
        paint_box(&canvas, D(x + 14) + wide + 1, D(y + 11), D(x + 15.5) + wide + 1, D(y + TALL - 11), 0, WHITE);
}
static void draw_controls(void)
{
    int i;
    left_text(FONT_SMALL, MUTED, CELL_X + 10, PAD + HEAD, 200, 20, "Keyboard");
    left_text(FONT_SMALL, MUTED, CELL_X + 230, PAD + HEAD, 200, 20, "Gamepad");
    for (i = 0; i < ACT_COUNT; i++) {
        const Item *c = find(ID_CELL + i * 2);
        left_text(FONT_SMALL, cell_action(selected) == i && is_cell(selected) ? WHITE : MUTED,
                  PAD, c->y, CELL_X - PAD, c->h, actionText[i]);
    }
}
static const char *hint(void)
{
    int pad = controls_pad_present();
    if (note[0]) return note;
    if (capture) return cell_pad(selected) ? "Hold several buttons together to use them as one" : "Esc cancels";
    switch (page) {
    case PAGE_MAIN: return pad ? game_is_over() ? "Enter / A: select     Esc / B: close" : "Enter / A: select     Esc / B: resume"
                              : game_is_over() ? "Enter: select     Esc: close" : "Enter: select     Esc: resume";
    case PAGE_NAME: return pad ? "Enter / A: save" : "Enter: save";
    case PAGE_CONTROLS: return pad ? "Enter / A: change     Delete / X: clear     Esc / B: back"
                                   : "Enter: change     Delete: clear     Esc: back";
    case PAGE_TABLES: return game_is_over() ? "" : "Choosing one ends this game";
    }
    return "";
}
static void draw(void)
{
    const char *game = table_name(game_table()), *h = hint();
    char s[96];
    int i;
    blend(0, 0, panelW, panelH, 18, paint_mix(NIGHT, accent(), 0.30), NIGHT, 1);
    ring(0, 0, panelW, panelH, 18, 1.5, paint_alpha(accent(), 0.6));
    switch (page) {
    case PAGE_MAIN:
        title(game, game_is_over() ? "GAME OVER" : "PAUSED");
        left_text(FONT_MEDIUM, WHITE, PAD + 12, find(ID_PLAYERS)->y, 76, ROW, "Players");
        left_text(FONT_MEDIUM, game_is_full() ? WHITE : paint_alpha(MUTED, 0.55), find(ID_ZOOM)->x - 76,
                  find(ID_ZOOM)->y, 76, ROW, "Zoom");
        if (find(ID_BACKBOX))
            left_text(FONT_MEDIUM, game_is_full() ? WHITE : paint_alpha(MUTED, 0.55), find(ID_BACKBOX)->x - 76,
                      find(ID_BACKBOX)->y, 76, ROW, "Backbox");
        break;
    case PAGE_TABLES:   title(game_is_over() ? "Choose what to play" : game, "TABLES"); break;
    case PAGE_NEW:
        title(game, "NEW GAME?");
        left_text(FONT_SMALL, WHITE, PAD, PAD + HEAD + GAP, panelW, 15, "This ends the game you are playing now.");
        break;
    case PAGE_CLEAR:
        title(game, "CLEAR SCORES?");
        left_text(FONT_SMALL, WHITE, PAD, PAD + HEAD + GAP, panelW, 15, "This deletes all high scores of this table.");
        break;
    case PAGE_CONTROLS: title(game, "CONTROLS"); draw_controls(); break;
    case PAGE_SCORES:   title(game, "HIGH SCORES"); draw_scores(); break;
    case PAGE_NAME:
        wsprintfA(s, name.player[0] ? "%s - %.40s" : "%s", game, name.player);
        title(s, "NEW HIGH SCORE");
        draw_name();
        break;
    }
    for (i = 0; i < items; i++) draw_item(&item[i]);
    if (h[0]) middle_text(FONT_SMALL, note[0] ? WHITE : MUTED, 0, panelH - HINT - 3, panelW, HINT, h);
}
static RECT shade;                      /* where the dark window is */
double menu_density(void)
{
    RECT c;
    double d, low;
    GetClientRect(game_window(), &c);
    d = c.bottom / 760.0;                                /* large screens get a larger menu */
    low = c.bottom / 500.0 < 1 ? c.bottom / 500.0 : 1;   /* small windows as much as fits */
    if (d < low) d = low;
    return d > c.right / 712.0 ? c.right / 712.0 : d;
}
static void show(void)                  /* bring both windows up to date */
{
    static POINT at;
    static DWORD drawn;
    RECT c;
    POINT o = { 0, 0 };
    double d;
    int x, y, fade = fading && (dragging || GetTickCount() - fadeStart < FADE_MS);
    if (fading && !fade) { fading = 0; dirty = 1; }
    GetClientRect(game_window(), &c); ClientToScreen(game_window(), &o);
    if (c.right < 50 || c.bottom < 50) return;           /* minimized */
    d = menu_density();
    if (d != density) { density = d; dirty = 1; }
    if ((page == PAGE_NAME || (page == PAGE_SCORES && lit >= 0)) && GetTickCount() - drawn > 40) dirty = 1;
    if (dirty) { lay(); paint_fonts(density); }
    x = o.x + (c.right - (int)D(panelW)) / 2; y = o.y + (c.bottom - (int)D(panelH)) / 2;
    if (dirty || x != at.x || y != at.y) {
        dirty = 0; at.x = x; at.y = y; drawn = GetTickCount();
        if (!canvas_make(&canvas, (int)ceil(D(panelW)), (int)ceil(D(panelH)))) return;
        draw();
        canvas_show(&canvas, win, x, y, fade ? 128 : 250);
    }
    if (shade.left != o.x || shade.top != o.y || shade.right != c.right || shade.bottom != c.bottom) {
        SetRect(&shade, o.x, o.y, c.right, c.bottom);
        SetWindowPos(dim, 0, o.x, o.y, c.right, c.bottom, SWP_NOZORDER | SWP_NOACTIVATE);
    }
    if (fade == IsWindowVisible(dim)) {
        ShowWindow(dim, fade ? SW_HIDE : SW_SHOWNOACTIVATE);
        SetWindowPos(win, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
}

/* ---------- what the buttons do ---------- */
static void go(int p)
{
    if (page == PAGE_MAIN) selectedMain = selected;
    page = p; note[0] = 0;
    if (p != PAGE_SCORES) lit = -1;
    selected = p == PAGE_MAIN ? selectedMain : 0;
    lay(); redraw();
}
static int players(void)
{
    int i;
    for (i = 0; i < 4; i++) if (game_checked(CMD_PLAYERS_1 + i)) return i + 1;
    return 1;
}
static void end_capture(void) { capture = 0; menuKeyWait = 1; redraw(); }
static void captured(int pad, DWORD code)
{
    int action = cell_action(selected);
    end_capture();
    switch (controls_set(action, pad, code)) {
    case SET_OK: break;
    case SET_UNKNOWN: lstrcpyA(note, "That can't be used here."); break;
    case SET_MENU:    lstrcpyA(note, "That one opens this menu. Change that first."); break;
    default:          lstrcpyA(note, "MaximumTilt.ini could not be saved.");
    }
}
static void set_zoom(int v)
{
    settings_set(SET_ZOOM, v);
    fading = 1; fadeStart = GetTickCount();
    game_view_changed();
    redraw();
}
static void start_game(void)           /* choosing the players also starts a game */
{
    menu_close(1);
    game_command(newPlayers == players() ? CMD_NEW_GAME : CMD_PLAYERS_1 + newPlayers - 1);
}
static void back(void)
{
    switch (page) {
    case PAGE_MAIN:   menu_close(1); break;
    case PAGE_CLEAR:  go(PAGE_SCORES); break;
    case PAGE_NAME:   break;                             /* it would lose the score */
    case PAGE_SCORES: if (modal) { menu_close(0); break; } /* fall through */
    default:          go(PAGE_MAIN);
    }
}
static void activate(int id)
{
    const Item *i = find(id);
    if (!i) return;
    note[0] = 0; redraw();
    if (i->off) {
        lstrcpyA(note, id == ID_VIBRATION ? "No gamepad found." : "This works in full screen.");
        return;
    }
    if (is_cell(id)) {
        if (cell_pad(id) && !controls_pad_present()) lstrcpyA(note, "No gamepad found.");
        else { capture = 1; captureReady = 0; captureMask = 0; captureStart = GetTickCount(); }
        return;
    }
    if (id >= ID_TABLE) {
        if (id - ID_TABLE == game_table()) menu_close(1);
        else { menu_close(0); game_switch(id - ID_TABLE); }
        return;
    }
    if (id >= ID_BACKBOX && id < ID_BACKBOX + 3) {
        settings_set(SET_BACKBOX, id - ID_BACKBOX + 1); game_view_changed(); return;
    }
    if (id >= ID_STRENGTH && id < ID_STRENGTH + 3) {
        settings_set(SET_STRENGTH, id - ID_STRENGTH + 1); controls_rumble(0, id - ID_STRENGTH + 1); return;
    }
    if (id >= ID_PLAYERS && id < ID_PLAYERS + 4) {
        newPlayers = id - ID_PLAYERS + 1;
        if (newPlayers != players() && !game_is_over()) lstrcpyA(note, "Choose New game to start with this many.");
        return;
    }
    switch (id) {
    case ID_RESUME:   menu_close(1); break;
    case ID_NEW:      if (game_is_over()) start_game(); else go(PAGE_NEW); break;
    case ID_TABLES:   go(PAGE_TABLES); break;
    case ID_SCORES:   go(PAGE_SCORES); break;
    case ID_CONTROLS: go(PAGE_CONTROLS); break;
    case ID_EXIT:     menu_close(0); game_command(CMD_EXIT); break;
    case ID_FULL:     game_command(CMD_FULL_SCREEN); break;
    case ID_SOUNDS:   game_command(CMD_SOUNDS); break;
    case ID_MUSIC:    game_command(CMD_MUSIC); break;
    case ID_VIBRATION:
        settings_set(SET_VIBRATION, !settings_get(SET_VIBRATION));
        if (settings_get(SET_VIBRATION)) controls_rumble(0, settings_get(SET_STRENGTH));
        break;
    case ID_RATE:     settings_set(SET_FRAME_RATE, !settings_get(SET_FRAME_RATE)); break;
    case ID_RESET:
        lstrcpyA(note, controls_reset() ? "All controls are back to their defaults."
                                        : "MaximumTilt.ini could not be saved.");
        break;
    case ID_YES:
        if (page == PAGE_NEW) start_game();
        else if (page == PAGE_SCORES) go(PAGE_CLEAR);
        else { game_clear_scores(); go(PAGE_SCORES); }
        break;
    case ID_SAVE:     name.saved = 1; break;
    case ID_BACK:     back(); break;
    }
}
static void clear_control(void)
{
    if (!is_cell(selected)) return;
    lstrcpyA(note, controls_set(cell_action(selected), cell_pad(selected), 0) == SET_OK ? "" :
                   "MaximumTilt.ini could not be saved.");
    redraw();
}
/* To the nearest item that way. Up and down stay in the column and go round. */
static void move(int dx, int dy)
{
    const Item *s = find(selected), *best = 0;
    double least = 1e9;
    int i, round;
    note[0] = 0; redraw();
    if (!s) return;
    if (dx && s->kind == SLIDER) {
        if (!s->off) { set_zoom(settings_get(SET_ZOOM) + dx * 5); return; }
        if (dx > 0) return;
    }
    for (round = 0; round < 2 && !best; round++)
        for (i = 0; i < items; i++) {
            const Item *t = &item[i];
            double away, aside;
            if (t == s) continue;
            if (dy) {
                /* a button as wide as the panel belongs to both columns */
                if (t->column != s->column && t->w < panelW * 0.6 && s->w < panelW * 0.6) continue;
                away = (t->y - s->y) * dy;
                if (round) away += 1e4; else if (away < 1) continue;
                aside = t->x > s->x + s->w ? t->x - s->x - s->w : t->x + t->w < s->x ? s->x - t->x - t->w
                      : fabs(t->x - s->x) / 100;
                away += aside / 10;
            } else {
                if (round) continue;
                away = dx > 0 ? t->x - s->x - s->w : s->x - t->x - t->w;
                if (away < -1) continue;
                aside = fabs(t->y + t->h / 2 - s->y - s->h / 2);
                away += aside * 10;
            }
            if (away < least) { least = away; best = t; }
        }
    if (best) selected = best->id;
}

/* ---------- keyboard ---------- */
static void name_char(int c)
{
    int n = lstrlenA(name.text);
    if (c == '\b') { if (name.fresh) name.text[0] = 0; else if (n) name.text[n - 1] = 0; }
    else if (c >= 32) {
        if (name.fresh) name.text[n = 0] = 0;
        if (n < name.size - 1) { name.text[n] = (char)c; name.text[n + 1] = 0; }
    } else return;
    name.fresh = 0;
    redraw();
}
int menu_takes_key(const MSG *m)
{
    int up = m->message == WM_KEYUP || m->message == WM_SYSKEYUP;
    BYTE wp = (BYTE)m->wParam;
    DWORD vk = controls_side_key(m->wParam, m->lParam);
    int first = !(m->lParam & 0x40000000);
    if (up) {
        int ours = swallow[wp];
        swallow[wp] = 0;
        return ours;
    }
    if (!open_) return swallow[wp];     /* still held from working the menu */
    if (m->message == WM_SYSKEYDOWN && !(capture && !cell_pad(selected) && (wp == VK_MENU || wp == VK_F10)))
        return 0;                       /* Alt+F4 and the like */
    swallow[wp] = 1;
    if (capture) {
        if (!first) return 1;           /* repeat of a key already down */
        if (vk == VK_ESCAPE) end_capture();
        else if (!cell_pad(selected)) captured(0, vk);
        return 1;
    }
    if (page == PAGE_NAME) {
        if (vk == VK_RETURN && first) activate(ID_SAVE);
        if (vk == VK_DELETE && name.fresh) name_char('\b');
        if (vk == VK_END || vk == VK_RIGHT) { name.fresh = 0; redraw(); }
        return 1;
    }
    switch (vk) {
    case VK_UP:    move(0, -1); break;
    case VK_DOWN:  move(0, 1);  break;
    case VK_LEFT:  move(-1, 0); break;
    case VK_RIGHT: move(1, 0);  break;
    case VK_RETURN: case VK_SPACE: if (first) activate(selected); break;
    case VK_DELETE: clear_control(); break;
    case VK_ESCAPE:                    /* as the menu key it arrives in menu_poll */
        if (!controls_uses_key(m->wParam, m->lParam)) back();
    }
    return 1;
}

/* ---------- gamepad ---------- */
#define PAD_ANY_UP    (PAD_UP | PAD_SUP)
#define PAD_ANY_DOWN  (PAD_DOWN | PAD_SDOWN)
#define PAD_ANY_LEFT  (PAD_LEFT | PAD_SLEFT)
#define PAD_ANY_RIGHT (PAD_RIGHT | PAD_SRIGHT)
static void poll_pad(void)
{
    static DWORD before, nextRepeat;
    DWORD now = capture ? controls_pad_down() : controls_pad_menu(), t = GetTickCount(), hit = now & ~before;
    const Item *s = find(selected);
    int slide = s && s->kind == SLIDER;
    before = now;
    if (capture) {
        if (!cell_pad(selected)) return;
        if (!now) {
            if (captureMask) captured(1, captureMask);   /* taken when let go */
            captureReady = 1;
        } else if (captureReady) captureMask |= now;
        return;
    }
    if (hit) nextRepeat = t + 400;
    else if (now && (int)(t - nextRepeat) >= 0) {
        hit = now & (PAD_ANY_UP | PAD_ANY_DOWN | (slide ? PAD_ANY_LEFT | PAD_ANY_RIGHT : 0));
        nextRepeat = t + (slide ? 60 : 120);
    }
    if (page == PAGE_NAME) {            /* not the press that was meant for the ball */
        if (hit & (PAD_A | PAD_START) && t - openedAt > 600) activate(ID_SAVE);
        return;
    }
    if (hit & PAD_ANY_UP) move(0, -1);
    else if (hit & PAD_ANY_DOWN) move(0, 1);
    else if (hit & PAD_ANY_LEFT) move(-1, 0);
    else if (hit & PAD_ANY_RIGHT) move(1, 0);
    else if (hit & PAD_A) activate(selected);
    else if (hit & PAD_B) back();
    else if (hit & PAD_X) clear_control();
}

void menu_poll(const int held[ACT_COUNT], int front)
{
    static int menuBefore, exitBefore, padBefore;
    int menuHit, exitHit;
    if (pausedIt && !game_is_paused()) { menu_close(0); return; }   /* resumed elsewhere */
    menuHit = held[ACT_MENU] && !menuBefore; menuBefore = held[ACT_MENU];
    exitHit = held[ACT_EXIT] && !exitBefore; exitBefore = held[ACT_EXIT];
    if (menuKeyWait) { menuHit = 0; if (!held[ACT_MENU]) menuKeyWait = 0; }
    if (padBefore != controls_pad_present()) { padBefore = !padBefore; redraw(); }
    if (front) {
        if (capture && GetTickCount() - captureStart > CAPTURE_MS) end_capture();
        if (page == PAGE_NAME) poll_pad();
        else if (!capture && exitHit && !modal) { menu_close(0); game_command(CMD_EXIT); return; }
        else if (!capture && menuHit) back();
        else poll_pad();
    }
    if (open_) show();
}

/* ---------- windows, mouse, opening and closing ---------- */
static int item_at(int x, int y)
{
    int i;
    for (i = 0; i < items; i++)
        if (x >= D(item[i].x) && x < D(item[i].x + item[i].w) && y >= D(item[i].y) && y < D(item[i].y + item[i].h))
            return item[i].id;
    return 0;
}
static void drag_zoom(int x)
{
    const Item *i = find(ID_ZOOM);
    double part = i ? (x / density - i->x - 11) / (i->w - 22) : 0;
    int v = (int)floor(part * 100 + 0.5);
    if (i && v != settings_get(SET_ZOOM)) set_zoom(v < 0 ? 0 : v > 100 ? 100 : v);
}
static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM wp, LPARAM lp)
{
    static int pressed;
    POINT p;
    int id, x = (short)LOWORD(lp), y = (short)HIWORD(lp);
    if (h == dim) {
        if (m == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
        return DefWindowProcA(h, m, wp, lp);
    }
    switch (m) {
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_MOUSEMOVE:                 /* only when it really moved */
        if (dragging) { drag_zoom(x); return 0; }
        GetCursorPos(&p);              /* and not the menu under it */
        if ((p.x == mouse.x && p.y == mouse.y) || capture || !(id = item_at(x, y))) return 0;
        mouse = p;
        if (id != selected) { selected = id; redraw(); }
        return 0;
    case WM_LBUTTONDOWN:
        pressed = item_at(x, y);
        if (!capture && pressed == ID_ZOOM && !find(ID_ZOOM)->off) {
            selected = ID_ZOOM; dragging = 1; SetCapture(h); drag_zoom(x);
        }
        return 0;
    case WM_LBUTTONUP:
        if (dragging) { ReleaseCapture(); return 0; }
        if (capture) end_capture();
        else if ((id = item_at(x, y)) != 0 && id == pressed) { selected = id; activate(id); }
        return 0;
    case WM_CAPTURECHANGED:
        dragging = 0; fadeStart = GetTickCount();
        return 0;
    }
    return DefWindowProcA(h, m, wp, lp);
}
static int make_windows(void)          /* new ones each time the menu opens */
{
    static const char cls[] = "MaximumTiltMenu";
    const DWORD ex = WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_LAYERED;
    WNDCLASSA wc;
    memset(&wc, 0, sizeof wc);
    wc.lpfnWndProc = proc; wc.hInstance = GetModuleHandleA(0);
    wc.hCursor = LoadCursorA(0, (LPCSTR)IDC_ARROW); wc.lpszClassName = cls;
    wc.hbrBackground = GetStockObject(BLACK_BRUSH);
    RegisterClassA(&wc);               /* fails harmlessly the second time */
    dim = CreateWindowExA(ex, cls, "", WS_POPUP, 0, 0, 10, 10, game_window(), 0, wc.hInstance, 0);
    win = CreateWindowExA(ex, cls, "", WS_POPUP, 0, 0, 10, 10, game_window(), 0, wc.hInstance, 0);
    if (!win || !dim) { if (win) DestroyWindow(win); if (dim) DestroyWindow(dim); return 0; }
    SetLayeredWindowAttributes(dim, 0, 150, LWA_ALPHA);
    return 1;
}
static int appear(int p)
{
    if (open_ || !make_windows()) return 0;
    open_ = 1; page = p; selected = 0; capture = dragging = fading = 0; note[0] = 0; menuKeyWait = 1;
    openedAt = GetTickCount();
    GetCursorPos(&mouse); newPlayers = players();
    SetRectEmpty(&shade);
    ShowWindow(win, SW_SHOWNOACTIVATE);
    redraw();
    show();
    return 1;
}
void menu_open(void)
{
    if (open_) return;
    pausedIt = 0;
    if (!game_is_paused()) { game_command(CMD_PAUSE); pausedIt = game_is_paused(); }
    if (!appear(PAGE_MAIN) && pausedIt) game_command(CMD_PAUSE);
}
void menu_close(int resume)
{
    if (!open_) return;
    open_ = 0; capture = 0; lit = -1;
    if (dragging) ReleaseCapture();
    DestroyWindow(win); DestroyWindow(dim); win = dim = 0;
    settings_save();
    if (resume && pausedIt && game_is_paused()) game_command(CMD_PAUSE);
    pausedIt = 0;
}

/* ---------- in place of the game's own window ---------- */
static void run(void)                  /* until it closes or the name is saved */
{
    MSG m;
    modal = 1;
    while (open_ && !name.saved) {
        while (open_ && !name.saved && PeekMessageA(&m, 0, 0, 0, PM_REMOVE)) {
            if (m.message == WM_QUIT) { name.saved = 1; menu_close(0); PostQuitMessage((int)m.wParam); break; }
            if (m.message >= WM_KEYFIRST && m.message <= WM_KEYLAST) {
                TranslateMessage(&m);
                if (m.message == WM_CHAR) { if (page == PAGE_NAME) name_char((int)m.wParam & 255); }
                else if (!menu_takes_key(&m) && m.message != WM_KEYDOWN) DispatchMessageA(&m);
            } else DispatchMessageA(&m);
        }
        if (open_ && !name.saved) {
            game_poll();
            MsgWaitForMultipleObjects(0, 0, FALSE, 3, QS_ALLINPUT);
        }
    }
    modal = 0;
}
void menu_ask_name(char *text, int size, int place, const char *score, const char *player)
{
    name.text = text; name.size = size; name.place = place; name.score = score; name.player = player;
    name.fresh = 1; name.saved = 0;
    pausedIt = 0;
    if (!appear(PAGE_NAME)) return;
    run();
    menu_close(0);
    name.saved = 0;
}
void menu_show_scores(int newPlace)
{
    pausedIt = 0;
    if (!appear(PAGE_SCORES)) return;
    lit = newPlace;
    run();
}
