/* The in-game menu.
 *
 * A borderless window owned by the game's, so it works the same in a window and
 * in full screen and never touches how the game draws. It does not take the
 * focus: the game would pause and stop listening. Keys reach it through the
 * game's message loop, and the gamepad through poll_controls. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string.h>
#include "menu.h"

enum { PAGE_MAIN, PAGE_CONTROLS, PAGE_SCORES };
enum { ROW_RESUME, ROW_NEW, ROW_PLAYERS, ROW_FULL, ROW_SOUNDS, ROW_MUSIC, ROW_CONTROLS,
       ROW_SCORES, ROW_EXIT, MAIN_ROWS };
enum { ROW_RESET = ACT_COUNT, ROW_BACK, CONTROL_ROWS };
enum { ROW_CLEAR, ROW_SCORES_BACK, SCORE_ROWS };
static const char *const mainText[MAIN_ROWS] = {
    "Resume", "New game", "Players", "Full screen", "Sounds", "Music", "Controls",
    "High scores", "Exit" };
static const char *const actionText[ACT_COUNT] = {
    "Left flipper", "Right flipper", "Plunger", "Nudge left", "Nudge right", "Nudge up",
    "Pause", "New game", "Full screen", "Music", "Sounds", "Exit", "This menu" };

#define COL_BACK    RGB(18, 20, 28)
#define COL_EDGE    RGB(90, 98, 122)
#define COL_PICK    RGB(44, 84, 156)
#define COL_CELL    RGB(74, 128, 220)
#define COL_TEXT    RGB(240, 242, 248)
#define COL_DIM     RGB(158, 166, 186)
#define COL_STRIPE  RGB(28, 31, 43)
#define COL_FIRST   RGB(255, 206, 84)  /* the best score */
#define CAPTURE_MS  8000               /* give up waiting for a key or button */

static HWND  win;
static int   open_, page, row, column;  /* column 0 keyboard, 1 gamepad */
static int   newPlayers;                /* for the next new game */
static int   pausedIt;                  /* we paused the game, so we resume it */
static int   capture;                   /* waiting for a new key or button */
static int   captureReady;              /* gamepad was let go since we asked */
static DWORD captureStart, captureMask;
static int   menuKeyWait;               /* ignore the menu key until it is let go */
static BYTE  swallow[256];              /* keys whose release is ours too */
static POINT mouse;                     /* where it last was, on the screen */
static int   clearAsked;                /* Clear scores was chosen once */
static char  note[96];
static int   unit;                      /* height of a row in pixels */
static HFONT font, fontBig, fontSmall;

int menu_is_open(void) { return open_; }
static int rows(void)
{
    return page == PAGE_MAIN ? MAIN_ROWS : page == PAGE_CONTROLS ? CONTROL_ROWS : SCORE_ROWS;
}

/* ---------- layout and drawing ---------- */
static int width(void)
{
    return unit * (page == PAGE_MAIN ? 11 : page == PAGE_CONTROLS ? 18 : 15);
}
static int score_height(void)    { return unit * 5 / 4; }
static int score_top(int i)      { return unit * 5 / 2 + i * score_height(); }
static int row_top(int i)              /* the rows that can be chosen */
{
    if (page == PAGE_SCORES) return score_top(HIGH_SCORES) + unit / 2 + i * unit;
    return unit * (page == PAGE_MAIN ? 2 : 3) + i * unit;
}
static int height(void)  { return row_top(rows()) + unit * 2; }

static void free_fonts(void)
{
    if (font) { DeleteObject(font); DeleteObject(fontBig); DeleteObject(fontSmall); }
    font = 0;
}
static HFONT make_font(int px, int weight)
{
    return CreateFontA(-px, 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, 0, 0,
                       CLEARTYPE_QUALITY, VARIABLE_PITCH | FF_SWISS, "Segoe UI");
}
static void place(void)                /* size to the game's window and centre on it */
{
    RECT c, now;
    POINT o = { 0, 0 };
    int u, x, y;
    GetClientRect(game_window(), &c); ClientToScreen(game_window(), &o);
    u = c.bottom / 24;
    if (u > c.right / 20) u = c.right / 20;
    if (u < 18) u = 18;
    if (u > 64) u = 64;
    if (u != unit || !font) {
        unit = u; free_fonts();
        font = make_font(u * 6 / 10, FW_NORMAL);
        fontBig = make_font(u * 8 / 10, FW_SEMIBOLD);
        fontSmall = make_font(u * 45 / 100, FW_NORMAL);
        InvalidateRect(win, 0, FALSE);
    }
    x = o.x + (c.right - width()) / 2; y = o.y + (c.bottom - height()) / 2;
    GetWindowRect(win, &now);
    if (now.left != x || now.top != y || now.right - now.left != width() ||
        now.bottom - now.top != height())
        SetWindowPos(win, 0, x, y, width(), height(), SWP_NOZORDER | SWP_NOACTIVATE);
}
static void text(HDC dc, HFONT f, COLORREF col, int x0, int y, int x1, int h, UINT how, const char *s)
{
    RECT r = { x0, y, x1, y + h };
    SelectObject(dc, f); SetTextColor(dc, col);
    DrawTextA(dc, s, -1, &r, how | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
}
static void box(HDC dc, int x0, int y0, int x1, int y1, COLORREF col)
{
    RECT r = { x0, y0, x1, y1 };
    HBRUSH b = CreateSolidBrush(col);
    FillRect(dc, &r, b); DeleteObject(b);
}
static int players(void)
{
    int i;
    for (i = 0; i < 4; i++) if (game_checked(CMD_PLAYERS_1 + i)) return i + 1;
    return 1;
}
static int cell_left(int col) { return unit * (col ? 12 : 6); }

static void draw_main(HDC dc)
{
    int i, pad = unit * 8 / 10, r = width() - pad;
    for (i = 0; i < MAIN_ROWS; i++) {
        int y = row_top(i);
        char v[16] = "";
        if (i == row) box(dc, unit / 4, y, width() - unit / 4, y + unit, COL_PICK);
        if (i == ROW_PLAYERS) wsprintfA(v, i == row ? "<  %d  >" : "%d", newPlayers);
        if (i == ROW_FULL)   lstrcpyA(v, game_checked(CMD_FULL_SCREEN) ? "On" : "Off");
        if (i == ROW_SOUNDS) lstrcpyA(v, game_checked(CMD_SOUNDS) ? "On" : "Off");
        if (i == ROW_MUSIC)  lstrcpyA(v, game_checked(CMD_MUSIC) ? "On" : "Off");
        text(dc, font, COL_TEXT, pad, y, r, unit, DT_LEFT, mainText[i]);
        if (v[0]) text(dc, font, i == row ? COL_TEXT : COL_DIM, pad, y, r, unit, DT_RIGHT, v);
    }
}
static void draw_controls(HDC dc)
{
    int i, c, pad = unit * 8 / 10;
    text(dc, fontSmall, COL_DIM, cell_left(0) + unit / 4, unit * 2, cell_left(1), unit, DT_LEFT, "Keyboard");
    text(dc, fontSmall, COL_DIM, cell_left(1) + unit / 4, unit * 2, width(), unit, DT_LEFT, "Gamepad");
    for (i = 0; i < CONTROL_ROWS; i++) {
        int y = row_top(i);
        if (i == row) box(dc, unit / 4, y, width() - unit / 4, y + unit, COL_PICK);
        if (i >= ACT_COUNT) {
            text(dc, font, COL_TEXT, pad, y, width(), unit, DT_LEFT,
                 i == ROW_RESET ? "Reset all controls" : "Back");
            continue;
        }
        text(dc, font, COL_TEXT, pad, y, cell_left(0), unit, DT_LEFT, actionText[i]);
        for (c = 0; c < 2; c++) {
            char s[128];
            int x0 = cell_left(c), x1 = c ? width() - unit / 2 : cell_left(1) - unit / 8;
            int here = i == row && c == column;
            if (here) box(dc, x0, y + 2, x1, y + unit - 2, COL_CELL);
            if (here && capture) lstrcpyA(s, c ? "Press a button..." : "Press a key...");
            else controls_text(i, c, c || i >= ACT_KEYS ? 0 : game_key(i), s, sizeof s);
            text(dc, font, here ? COL_TEXT : COL_DIM, x0 + unit / 4, y, x1, unit, DT_LEFT, s);
        }
    }
}
static void score_text(int n, char *out)       /* 1234567 -> 1,234,567 */
{
    char digits[16];
    int i, len = wsprintfA(digits, "%d", n);
    for (i = 0; i < len; i++) {
        *out++ = digits[i];
        if (i < len - 1 && (len - 1 - i) % 3 == 0) *out++ = ',';
    }
    *out = 0;
}
static int have_scores(void) { return game_high_scores()[0].score >= 0; }
static void draw_scores(HDC dc)
{
    const HighScore *list = game_high_scores();
    int i, pad = unit * 8 / 10, name = pad + unit * 5 / 4, right = width() - pad, h = score_height();
    for (i = 0; i < HIGH_SCORES; i++) {
        int y = score_top(i), used = list[i].score >= 0;
        COLORREF col = !used ? COL_DIM : i ? COL_TEXT : COL_FIRST;
        HFONT f = used && !i ? fontBig : font;
        SIZE size;
        char s[24], who[sizeof list[i].name + 1];
        if (!(i & 1)) box(dc, unit / 4, y, width() - unit / 4, y + h, COL_STRIPE);
        wsprintfA(s, "%d", i + 1);
        text(dc, f, used && !i ? col : COL_DIM, pad, y, name, h, DT_LEFT, s);
        if (!used) { text(dc, f, col, name, y, right, h, DT_LEFT, "-"); continue; }
        lstrcpynA(who, list[i].name, sizeof who);
        score_text(list[i].score, s);
        text(dc, f, col, name, y, right, h, DT_RIGHT, s);
        GetTextExtentPoint32A(dc, s, lstrlenA(s), &size);    /* the name gets the rest */
        text(dc, f, col, name, y, right - size.cx - unit / 2, h, DT_LEFT, who[0] ? who : "(no name)");
    }
    for (i = 0; i < SCORE_ROWS; i++) {
        int y = row_top(i);
        if (i == row) box(dc, unit / 4, y, width() - unit / 4, y + unit, COL_PICK);
        text(dc, font, i == ROW_CLEAR && !have_scores() ? COL_DIM : COL_TEXT, pad, y, right, unit,
             DT_LEFT, i == ROW_SCORES_BACK ? "Back" : clearAsked ? "Yes, clear them all" : "Clear scores");
    }
}
static void draw(HDC to)
{
    int w = width(), h = height();
    const char *hint;
    char title[64];
    HDC dc = CreateCompatibleDC(to);
    HBITMAP bmp = CreateCompatibleBitmap(to, w, h), old = SelectObject(dc, bmp);
    HGDIOBJ oldFont = GetCurrentObject(dc, OBJ_FONT);
    box(dc, 0, 0, w, h, COL_EDGE);
    box(dc, 2, 2, w - 2, h - 2, COL_BACK);
    SetBkMode(dc, TRANSPARENT);
    wsprintfA(title, "%s high scores", game_name());
    text(dc, fontBig, COL_TEXT, 0, unit / 3, w, unit * 3 / 2, DT_CENTER,
         page == PAGE_MAIN ? game_name() : page == PAGE_CONTROLS ? "Controls" : title);
    if (page == PAGE_MAIN) draw_main(dc);
    else if (page == PAGE_CONTROLS) draw_controls(dc);
    else draw_scores(dc);
    if (note[0]) hint = note;
    else if (capture) hint = column ? "Hold several buttons together to use them as one" : "Esc cancels";
    else if (page == PAGE_CONTROLS)
        hint = controls_pad_present() ? "Enter / A: change     Delete / X: clear     Esc / B: back"
                                      : "Enter: change     Delete: clear     Esc: back";
    else if (page == PAGE_SCORES)
        hint = controls_pad_present() ? "Enter / A: select     Esc / B: back"
                                      : "Enter: select     Esc: back";
    else hint = controls_pad_present() ? "Enter / A: select     Esc / B: resume"
                                       : "Enter: select     Esc: resume";
    text(dc, fontSmall, note[0] ? COL_TEXT : COL_DIM, 0, h - unit * 3 / 2, w, unit, DT_CENTER, hint);
    BitBlt(to, 0, 0, w, h, dc, 0, 0, SRCCOPY);
    SelectObject(dc, oldFont); SelectObject(dc, old);
    DeleteObject(bmp); DeleteDC(dc);
}
static void redraw(void) { InvalidateRect(win, 0, FALSE); }

/* ---------- what the rows do ---------- */
static void go(int p)
{
    row = p == PAGE_SCORES ? ROW_SCORES_BACK : p != PAGE_MAIN ? 0 :
          page == PAGE_CONTROLS ? ROW_CONTROLS : page == PAGE_SCORES ? ROW_SCORES : 0;
    page = p; column = controls_pad_present(); note[0] = 0; clearAsked = 0;
    place(); redraw();
}
/* The game starts again at once when this changes, so it waits for New game. */
static void set_players(int n)
{
    if (n >= 1 && n <= 4) newPlayers = n;
    if (newPlayers != players()) lstrcpyA(note, "Choose New game to start with this many.");
}
static void end_capture(void) { capture = 0; menuKeyWait = 1; redraw(); }
static void captured(int pad, DWORD code)
{
    int action = row;
    end_capture();
    switch (controls_set(action, pad, code)) {
    case SET_OK: break;
    case SET_UNKNOWN: lstrcpyA(note, "That can't be used here."); break;
    case SET_MENU:    lstrcpyA(note, "That one opens this menu. Change that first."); break;
    default:          lstrcpyA(note, "MaximumTilt.ini could not be saved.");
    }
}
static void activate(void)
{
    note[0] = 0;
    if (page == PAGE_CONTROLS) {
        if (row == ROW_BACK) go(PAGE_MAIN);
        else if (row == ROW_RESET) {
            lstrcpyA(note, controls_reset() ? "All controls are back to their defaults."
                                            : "MaximumTilt.ini could not be saved.");
        } else if (column && !controls_pad_present()) lstrcpyA(note, "No gamepad found.");
        else { capture = 1; captureReady = 0; captureMask = 0; captureStart = GetTickCount(); }
        redraw();
        return;
    }
    if (page == PAGE_SCORES) {
        if (row == ROW_SCORES_BACK) { go(PAGE_MAIN); return; }
        if (!have_scores()) lstrcpyA(note, "There are no scores yet.");
        else if (!clearAsked) {        /* it can't be undone, so ask first */
            clearAsked = 1;
            lstrcpyA(note, "Clear every score for this table? This can't be undone.");
        } else {
            game_clear_scores(); clearAsked = 0;
            lstrcpyA(note, "The scores are cleared.");
        }
        redraw();
        return;
    }
    switch (row) {
    case ROW_RESUME:   menu_close(1); return;
    case ROW_NEW:
        menu_close(1);                 /* choosing the players also starts a game */
        game_command(newPlayers == players() ? CMD_NEW_GAME : CMD_PLAYERS_1 + newPlayers - 1);
        return;
    case ROW_PLAYERS:  set_players(newPlayers % 4 + 1); break;
    case ROW_FULL:     game_command(CMD_FULL_SCREEN); break;
    case ROW_SOUNDS:   game_command(CMD_SOUNDS); break;
    case ROW_MUSIC:    game_command(CMD_MUSIC); break;
    case ROW_CONTROLS: go(PAGE_CONTROLS); return;
    case ROW_SCORES:   go(PAGE_SCORES); return;
    case ROW_EXIT:     menu_close(0); game_command(CMD_EXIT); return;
    }
    redraw();
}
static void back(void) { if (page == PAGE_MAIN) menu_close(1); else go(PAGE_MAIN); }
static void clear_control(void)
{
    if (page != PAGE_CONTROLS || row >= ACT_COUNT) return;
    lstrcpyA(note, controls_set(row, column, 0) == SET_OK ? "" : "MaximumTilt.ini could not be saved.");
    redraw();
}
static void move(int dx, int dy)
{
    if (dy || !clearAsked) note[0] = 0;
    if (dy) clearAsked = 0;
    if (dy) row = (row + dy + rows()) % rows();
    if (dx && page == PAGE_CONTROLS) column = dx > 0;
    if (dx && page == PAGE_MAIN) {
        if (row == ROW_PLAYERS) set_players(newPlayers + dx);
        else if (row >= ROW_FULL && row <= ROW_MUSIC) activate();
    }
    redraw();
}

/* ---------- keyboard ---------- */
int menu_takes_key(const MSG *m)
{
    int up = m->message == WM_KEYUP || m->message == WM_SYSKEYUP;
    BYTE wp = (BYTE)m->wParam;
    DWORD vk = controls_side_key(m->wParam, m->lParam);
    if (up) {
        int ours = swallow[wp];
        swallow[wp] = 0;
        return ours;
    }
    if (!open_) return swallow[wp];     /* still held from working the menu */
    if (m->message == WM_SYSKEYDOWN && !(capture && !column && (wp == VK_MENU || wp == VK_F10)))
        return 0;                       /* Alt+F4 and the like */
    swallow[wp] = 1;
    if (capture) {
        if (m->lParam & 0x40000000) return 1;      /* repeat of a key already down */
        if (vk == VK_ESCAPE) end_capture();
        else if (!column) captured(0, vk);
        return 1;
    }
    switch (vk) {
    case VK_UP:    move(0, -1); break;
    case VK_DOWN:  move(0, 1);  break;
    case VK_LEFT:  move(-1, 0); break;
    case VK_RIGHT: move(1, 0);  break;
    case VK_RETURN: case VK_SPACE: if (!(m->lParam & 0x40000000)) activate(); break;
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
    DWORD now = controls_pad_down(), t = GetTickCount(), hit = now & ~before;
    before = now;
    if (capture) {
        if (!column) return;
        if (!now) {
            if (captureMask) captured(1, captureMask);   /* taken when let go */
            captureReady = 1;
        } else if (captureReady) captureMask |= now;
        return;
    }
    if (hit) nextRepeat = t + 400;
    else if (now && (int)(t - nextRepeat) >= 0) {
        hit = now & (PAD_ANY_UP | PAD_ANY_DOWN); nextRepeat = t + 120;
    }
    if (hit & PAD_ANY_UP) move(0, -1);
    else if (hit & PAD_ANY_DOWN) move(0, 1);
    else if (hit & PAD_ANY_LEFT) move(-1, 0);
    else if (hit & PAD_ANY_RIGHT) move(1, 0);
    else if (hit & PAD_A) activate();
    else if (hit & PAD_B) back();
    else if (hit & PAD_X) clear_control();
}

void menu_poll(const int held[ACT_COUNT], int front)
{
    static int menuBefore, exitBefore;
    int menuHit, exitHit;
    if (pausedIt && !game_is_paused()) { menu_close(0); return; }   /* resumed elsewhere */
    place();
    menuHit = held[ACT_MENU] && !menuBefore; menuBefore = held[ACT_MENU];
    exitHit = held[ACT_EXIT] && !exitBefore; exitBefore = held[ACT_EXIT];
    if (menuKeyWait) { menuHit = 0; if (!held[ACT_MENU]) menuKeyWait = 0; }
    if (!front) return;
    if (capture && GetTickCount() - captureStart > CAPTURE_MS) end_capture();
    if (!capture && exitHit) { menu_close(0); game_command(CMD_EXIT); return; }
    if (!capture && menuHit) { back(); return; }
    poll_pad();
}

/* ---------- window, mouse, opening and closing ---------- */
static int row_at(int y)
{
    int i = y >= row_top(0) ? (y - row_top(0)) / unit : -1;
    return i < rows() ? i : -1;
}
static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM wp, LPARAM lp)
{
    POINT p;
    int i, x = (short)LOWORD(lp), y = (short)HIWORD(lp);
    switch (m) {
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_ERASEBKGND:    return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        if (font) draw(dc);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_MOUSEMOVE:                 /* only when it really moved */
        GetCursorPos(&p);              /* and not the menu under it */
        if ((p.x == mouse.x && p.y == mouse.y) || capture || (i = row_at(y)) < 0) return 0;
        mouse = p;
        if (i != row || (page == PAGE_CONTROLS && (x >= cell_left(1)) != column)) {
            if (i != row && clearAsked) { clearAsked = 0; note[0] = 0; }
            row = i;
            if (page == PAGE_CONTROLS) column = x >= cell_left(1);
            redraw();
        }
        return 0;
    case WM_LBUTTONUP:
        if (capture) end_capture();
        else if ((i = row_at(y)) >= 0) {
            if (i != row) clearAsked = 0;
            row = i;
            if (page == PAGE_CONTROLS) column = x >= cell_left(1);
            activate();
        }
        return 0;
    }
    return DefWindowProcA(h, m, wp, lp);
}
static int make_window(void)
{
    static const char cls[] = "MaximumTiltMenu";
    WNDCLASSA wc;
    if (win && IsWindow(win)) return 1;
    memset(&wc, 0, sizeof wc);
    wc.lpfnWndProc = proc; wc.hInstance = GetModuleHandleA(0);
    wc.hCursor = LoadCursorA(0, (LPCSTR)IDC_ARROW); wc.lpszClassName = cls;
    RegisterClassA(&wc);               /* fails harmlessly the second time */
    win = CreateWindowExA(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_LAYERED, cls, "",
                          WS_POPUP, 0, 0, 10, 10, game_window(), 0, wc.hInstance, 0);
    if (!win) return 0;
    SetLayeredWindowAttributes(win, 0, 240, LWA_ALPHA);
    return 1;
}
void menu_open(void)
{
    if (open_ || !make_window()) return;
    pausedIt = 0;
    if (!game_is_paused()) { game_command(CMD_PAUSE); pausedIt = game_is_paused(); }
    open_ = 1; page = PAGE_MAIN; row = ROW_RESUME; capture = 0; note[0] = 0; menuKeyWait = 1;
    clearAsked = 0;
    GetCursorPos(&mouse); newPlayers = players();
    place(); redraw();
    ShowWindow(win, SW_SHOWNOACTIVATE);
}
void menu_close(int resume)
{
    if (!open_) return;
    open_ = 0; capture = 0;
    ShowWindow(win, SW_HIDE);
    if (resume && pausedIt && game_is_paused()) game_command(CMD_PAUSE);
}
