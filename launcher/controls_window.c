/* The window for choosing keys and gamepad buttons, stored in MaximumTilt.ini.
 *
 * The names of actions, keys and buttons here must match src/controls.c, which
 * reads the file inside the game. */
#include "controls_window.h"
#include <stdio.h>
#include <wchar.h>

enum { ACTIONS = 13, EXIT = 11, MENU = 12, SLOTS = 2, KEPT = 7, COLUMNS = 2 * SLOTS, OWN_KEYS = 6 };
enum { ID_CELL = 200, ID_RESET = 300, ID_CLEAR };
#define TICK 1

/* The keys in brackets are the games' own and always work as well. */
static const struct { const wchar_t *name, *label, *pad, *key; } action[ACTIONS] = {
    { L"left_flipper", L"Left flipper", L"LB, LT" }, { L"right_flipper", L"Right flipper", L"RB, RT" },
    { L"plunger", L"Plunger", L"A" }, { L"nudge_left", L"Nudge left", L"DPadLeft" },
    { L"nudge_right", L"Nudge right", L"DPadRight" }, { L"nudge_up", L"Nudge up", L"DPadUp" },
    { L"pause", L"Pause (F3)", L"" }, { L"new_game", L"New game (F2)", L"" },
    { L"full_screen", L"Full screen (F4)", L"" }, { L"music", L"Music (Ctrl+M)", L"Y" },
    { L"sound", L"Sound (Ctrl+S)", L"" }, { L"exit", L"Exit table", L"" },
    { L"menu", L"In-game menu", L"Start", L"Esc" } };

/* label is what the player sees, where the file's name for it is not clear enough */
typedef struct { DWORD code; const wchar_t *name, *label; } Name;
static const Name keyName[] = {
    { VK_LEFT, L"Left", L"Left arrow" }, { VK_RIGHT, L"Right", L"Right arrow" }, { VK_UP, L"Up", L"Up arrow" },
    { VK_DOWN, L"Down", L"Down arrow" }, { VK_SPACE, L"Space" }, { VK_RETURN, L"Enter" }, { VK_TAB, L"Tab" },
    { VK_ESCAPE, L"Esc" }, { VK_BACK, L"Backspace" }, { VK_INSERT, L"Insert" }, { VK_DELETE, L"Delete" },
    { VK_HOME, L"Home" }, { VK_END, L"End" }, { VK_PRIOR, L"PageUp", L"Page Up" }, { VK_NEXT, L"PageDown", L"Page Down" },
    { VK_LSHIFT, L"LShift", L"Left Shift" }, { VK_RSHIFT, L"RShift", L"Right Shift" },
    { VK_LCONTROL, L"LCtrl", L"Left Ctrl" }, { VK_RCONTROL, L"RCtrl", L"Right Ctrl" },
    { VK_LMENU, L"LAlt", L"Left Alt" }, { VK_RMENU, L"RAlt", L"Right Alt" },
    { VK_OEM_1, L"Semicolon" }, { VK_OEM_PLUS, L"Equals" }, { VK_OEM_COMMA, L"Comma" }, { VK_OEM_MINUS, L"Minus" },
    { VK_OEM_PERIOD, L"Period" }, { VK_OEM_2, L"Slash" }, { VK_OEM_3, L"Backquote" }, { VK_OEM_4, L"LBracket" },
    { VK_OEM_5, L"Backslash" }, { VK_OEM_6, L"RBracket" }, { VK_OEM_7, L"Quote" },
    { VK_ADD, L"NumPlus", L"Num +" }, { VK_SUBTRACT, L"NumMinus", L"Num -" }, { VK_MULTIPLY, L"NumMultiply", L"Num *" },
    { VK_DIVIDE, L"NumDivide", L"Num /" }, { VK_DECIMAL, L"NumPeriod", L"Num ." }, { 0 } };
#define PAD_LT     0x010000
#define PAD_RT     0x020000
#define PAD_STICK  0x3C0000            /* left, right, up, down */
#define OLD_EXIT   0x0030              /* Back+Start used to exit; the game now ignores it there */
static const Name padName[] = {        /* in the order a combination is written */
    { 0x0020, L"Back" }, { 0x0010, L"Start" }, { 0x0100, L"LB" }, { 0x0200, L"RB" }, { PAD_LT, L"LT" }, { PAD_RT, L"RT" },
    { 0x1000, L"A" }, { 0x2000, L"B" }, { 0x4000, L"X" }, { 0x8000, L"Y" },
    { 0x0004, L"DPadLeft", L"D-pad left" }, { 0x0008, L"DPadRight", L"D-pad right" },
    { 0x0001, L"DPadUp", L"D-pad up" }, { 0x0002, L"DPadDown", L"D-pad down" },
    { 0x0040, L"LStick", L"Left stick press" }, { 0x0080, L"RStick", L"Right stick press" },
    { 0x040000, L"StickLeft", L"Stick left" }, { 0x080000, L"StickRight", L"Stick right" },
    { 0x100000, L"StickUp", L"Stick up" }, { 0x200000, L"StickDown", L"Stick down" }, { 0 } };

static DWORD bound[2][ACTIONS][KEPT + 1];      /* [keyboard, gamepad]; 0 ends each list */
static HWND box, cell[ACTIONS][COLUMNS], label[ACTIONS], head[2], status, reset, clear, save, cancel;
static HFONT font, bold;
static int dpi, waiting, row, column;          /* waiting: for a key or button for that cell */
static DWORD pressed;                          /* gamepad buttons seen while waiting */
static int armed;                              /* they have all been let go first */
static wchar_t (*file)[MAX_PATH];
static int files;

static int px(int n) { return MulDiv(n, dpi, 96); }
static int is_pad(int c) { return c >= SLOTS; }

/* ---------- names ---------- */
static void append(wchar_t *s, int room, const wchar_t *more) { wcsncat(s, more, room - 1 - wcslen(s)); }

static void write_name(int pad, DWORD code, int nice, wchar_t *s, int room)
{
    const Name *n;
    s[0] = 0;
    if (!pad) {
        if ((code >= 'A' && code <= 'Z') || (code >= '0' && code <= '9')) _snwprintf(s, room, L"%c", (int)code);
        else if (code >= VK_F1 && code <= VK_F24) _snwprintf(s, room, L"F%d", (int)(code - VK_F1 + 1));
        else if (code >= VK_NUMPAD0 && code <= VK_NUMPAD9)
            _snwprintf(s, room, nice ? L"Num %d" : L"Num%d", (int)(code - VK_NUMPAD0));
        else for (n = keyName; n->code; n++) if (n->code == code) append(s, room, nice && n->label ? n->label : n->name);
        return;
    }
    for (n = padName; n->code; n++) {
        if (!(code & n->code)) continue;
        if (s[0]) append(s, room, nice ? L" + " : L"+");
        append(s, room, nice && n->label ? n->label : n->name);
    }
}
static wchar_t *trim(wchar_t *s)
{
    wchar_t *e;
    while (*s == ' ' || *s == '\t') s++;
    for (e = s + wcslen(s); e > s && (e[-1] == ' ' || e[-1] == '\t'); ) *--e = 0;
    return s;
}
static DWORD find(const Name *n, const wchar_t *s)
{
    for (; n->code; n++) if (!_wcsicmp(n->name, s)) return n->code;
    return 0;
}
static DWORD read_name(int pad, wchar_t *s)
{
    DWORD mask = 0, bit;
    wchar_t *next, *end;
    if (!pad) {
        wchar_t c = s[0];
        if (c >= 'a' && c <= 'z') c -= 32;
        if (c && !s[1]) return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ? c : 0;
        if (c == 'F') {
            long n = wcstol(s + 1, &end, 10);
            if (!*end && n >= 1 && n <= 24) return VK_F1 + n - 1;
        }
        if (!wcsncmp(s, L"Num", 3) && s[3] >= '0' && s[3] <= '9' && !s[4]) return VK_NUMPAD0 + s[3] - '0';
        return find(keyName, s);
    }
    for (; s; s = next) {
        if ((next = wcschr(s, '+')) != 0) *next++ = 0;
        if (!(bit = find(padName, trim(s)))) return 0;
        mask |= bit;
    }
    return mask;
}

static void remove_at(DWORD *list, int i) { for (; i < KEPT; i++) list[i] = list[i + 1]; }

static int position(const DWORD *list, DWORD code)
{
    int i;
    for (i = 0; list[i]; i++) if (list[i] == code) return i;
    return -1;
}

/* ---------- settings file ---------- */
static void read_list(int pad, int a, wchar_t *s)
{
    wchar_t *next;
    int n = 0;
    memset(bound[pad][a], 0, sizeof bound[pad][a]);
    for (; s; s = next) {
        DWORD code;
        if ((next = wcschr(s, ',')) != 0) *next++ = 0;
        if ((code = read_name(pad, trim(s))) != 0 && n < KEPT) bound[pad][a][n++] = code;
    }
}
static void load(const wchar_t *path)          /* 0 for the defaults */
{
    wchar_t s[256];
    int a, pad, i, k;
    for (pad = 0; pad < 2; pad++)
        for (a = 0; a < ACTIONS; a++) {
            const wchar_t *usual = pad ? action[a].pad : action[a].key ? action[a].key : L"";
            if (path) GetPrivateProfileStringW(pad ? L"gamepad" : L"keyboard", action[a].name, usual, s, 256, path);
            else wcscpy(s, usual);
            read_list(pad, a, s);
        }
    if ((k = position(bound[1][EXIT], OLD_EXIT)) >= 0) remove_at(bound[1][EXIT], k);
    /* What opens the menu does nothing else, as in the game. Older files have Start as pause. */
    for (pad = 0; pad < 2; pad++)
        for (a = 0; a < MENU; a++)
            for (i = 0; bound[pad][MENU][i]; i++)
                if ((k = position(bound[pad][a], bound[pad][MENU][i])) >= 0) remove_at(bound[pad][a], k);
}
static int store(const wchar_t *path)
{
    int a, pad, i, ok = 1;
    for (pad = 0; pad < 2; pad++)
        for (a = 0; a < ACTIONS; a++) {
            wchar_t s[512] = L" ", one[160];   /* the space keeps the file tidy */
            for (i = 0; bound[pad][a][i]; i++) {
                write_name(pad, bound[pad][a][i], 0, one, 160);
                if (i) append(s, 512, L", ");
                append(s, 512, one);
            }
            ok &= WritePrivateProfileStringW(pad ? L"gamepad" : L"keyboard", action[a].name, s, path) != 0;
        }
    return ok;
}

/* ---------- cells ---------- */
static void show_cell(int a, int c)
{
    int pad = is_pad(c), slot = c % SLOTS;
    DWORD code = slot && !bound[pad][a][0] ? 0 : bound[pad][a][slot];
    wchar_t s[160];
    if (waiting && a == row && c == column) wcscpy(s, pad ? L"Press a button" : L"Press a key");
    else if (code) write_name(pad, code, 1, s, 160);
    else wcscpy(s, !pad && !slot && a < OWN_KEYS ? L"Game default" : L"");
    SetWindowTextW(cell[a][c], s);
}
static void show_all(void)
{
    int a, c;
    for (a = 0; a < ACTIONS; a++) for (c = 0; c < COLUMNS; c++) show_cell(a, c);
}
static void say(const wchar_t *s)
{
    wchar_t now[300];
    GetWindowTextW(status, now, 300);
    if (wcscmp(now, s)) SetWindowTextW(status, s);     /* only when it changes, or it flickers */
}

static void stop_waiting(const wchar_t *why)
{
    if (!waiting) return;
    waiting = 0;
    KillTimer(box, TICK);
    EnableWindow(clear, FALSE);
    if (GetFocus() == 0 || GetFocus() == clear) SetFocus(cell[row][column]);
    show_cell(row, column);
    say(why);
}
#define USUAL L"Click a box to change it. \"Game default\" is the key set in the game's own F8 window."

static void assign(DWORD code)                 /* 0 clears the cell */
{
    int pad = is_pad(column), slot = column % SLOTS, a, i, n;
    DWORD *list = bound[pad][row];
    wchar_t s[300], name[160];
    wcscpy(s, USUAL);
    for (n = 0; list[n]; n++) ;
    if (slot > n) slot = n;
    if (code && row != MENU && position(bound[pad][MENU], code) >= 0) {
        write_name(pad, code, 1, name, 160);
        _snwprintf(s, 300, L"%ls opens the in-game menu. Change that first to use it here.", name);
        stop_waiting(s);
        return;
    }
    if (pad && row == EXIT && code == OLD_EXIT) {
        stop_waiting(L"Back + Start can't be used to exit. Choose something else, or use the in-game menu.");
        return;
    }
    if (!code) {
        if (slot < n) remove_at(list, slot);
        if (row == MENU && !list[0]) {         /* there must be a way in */
            code = pad ? 0x0010 : VK_ESCAPE;
            slot = 0;
        }
    }
    if (code) {
        if (!list[slot]) list[slot + 1] = 0;
        list[slot] = code;
        for (i = KEPT - 1; i >= 0; i--) if (i != slot && list[i] == code) remove_at(list, i);
        for (a = 0; a < ACTIONS; a++)          /* one key cannot do two things */
            for (i = KEPT - 1; a != row && i >= 0; i--)
                if (bound[pad][a][i] == code) {
                    remove_at(bound[pad][a], i);
                    write_name(pad, code, 1, name, 160);
                    _snwprintf(s, 300, L"%ls was already used for \"%ls\" and has been moved here.", name, action[a].label);
                }
    }
    stop_waiting(s);
    show_all();
}

/* ---------- gamepad ---------- */
typedef struct { WORD buttons; BYTE lt, rt; SHORT lx, ly, rx, ry; } Pad;
typedef struct { DWORD packet; Pad pad; } PadState;
typedef DWORD (WINAPI *GetStateFn)(DWORD, PadState *);

static int read_pads(DWORD *down)              /* number of gamepads connected */
{
    static GetStateFn get;
    static int looked;
    static const wchar_t *const dll[] = { L"xinput1_4.dll", L"xinput1_3.dll", L"xinput9_1_0.dll" };
    int i, n = 0;
    PadState s;
    if (!looked)
        for (looked = 1, i = 0; i < 3 && !get; i++) {
            HMODULE m = LoadLibraryW(dll[i]);
            if (m) get = (GetStateFn)(void *)GetProcAddress(m, "XInputGetState");
        }
    *down = 0;
    for (i = 0; get && i < 4; i++) {
        if (get(i, &s) != ERROR_SUCCESS) continue;
        n++;
        *down |= s.pad.buttons & 0xf3ff;
        if (s.pad.lt > 60) *down |= PAD_LT;
        if (s.pad.rt > 60) *down |= PAD_RT;
        if (s.pad.lx < -16000) *down |= 0x040000;
        if (s.pad.lx >  16000) *down |= 0x080000;
        if (s.pad.ly >  16000) *down |= 0x100000;
        if (s.pad.ly < -16000) *down |= 0x200000;
    }
    return n;
}
static void tick(void)
{
    DWORD down;
    int n = read_pads(&down);
    if (!waiting || !is_pad(column)) return;
    say(n ? L"Press a button, or hold several together. Esc cancels."
          : L"No gamepad found. Connect an Xbox-style gamepad, or press Esc to cancel.");
    if (!armed) { armed = !down; return; }
    if (pressed & PAD_STICK) down &= ~PAD_STICK;       /* a diagonal counts as its first direction */
    else if (down & PAD_STICK) down = (down & ~PAD_STICK) | ((down & PAD_STICK) & -(down & PAD_STICK));
    pressed |= down;
    if (pressed && !down) {                    /* the held stick is masked above: look again */
        read_pads(&down);
        if (!down) assign(pressed);
    }
}

/* ---------- keyboard ---------- */
static void take_key(WPARAM wp, LPARAM lp)
{
    DWORD vk = (DWORD)wp;
    wchar_t s[160];
    if (vk == VK_ESCAPE && (row != MENU || is_pad(column))) { stop_waiting(USUAL); return; }
    if (is_pad(column)) return;
    if (vk == VK_SHIFT) vk = ((lp >> 16) & 0xff) == 0x36 || GetKeyState(VK_RSHIFT) < 0 ? VK_RSHIFT : VK_LSHIFT;
    else if (vk == VK_CONTROL) vk = lp & 0x1000000 ? VK_RCONTROL : VK_LCONTROL;
    else if (vk == VK_MENU) vk = lp & 0x1000000 ? VK_RMENU : VK_LMENU;
    write_name(0, vk, 0, s, 160);
    if (s[0]) assign(vk);
    else say(L"That key can't be used. Press another one, or Esc to cancel.");
}
static void wait_for(int a, int c)
{
    stop_waiting(USUAL);
    row = a; column = c; waiting = 1; pressed = 0; armed = 0;
    show_cell(a, c);
    EnableWindow(clear, TRUE);
    if (is_pad(c)) { SetTimer(box, TICK, 30, 0); tick(); }
    else say(a == MENU ? L"Press a key." : L"Press a key. Esc cancels.");
}

/* ---------- window ---------- */
static HWND child(const wchar_t *class, const wchar_t *text, DWORD style, int id)
{
    return CreateWindowExW(0, class, text, WS_CHILD | WS_VISIBLE | style, 0, 0, 0, 0, box, (HMENU)(INT_PTR)id,
                           GetModuleHandleW(0), 0);
}
static void create_children(void)
{
    int a, c;
    head[0] = child(L"STATIC", L"Keyboard", 0, 0);
    head[1] = child(L"STATIC", L"Gamepad", 0, 0);
    for (a = 0; a < ACTIONS; a++) {
        label[a] = child(L"STATIC", action[a].label, SS_CENTERIMAGE, 0);
        for (c = 0; c < COLUMNS; c++)
            cell[a][c] = child(L"BUTTON", L"", WS_TABSTOP, ID_CELL + a * COLUMNS + c);
    }
    status = child(L"STATIC", USUAL, SS_NOPREFIX, 0);
    clear = child(L"BUTTON", L"Clear", WS_TABSTOP | WS_DISABLED, ID_CLEAR);
    reset = child(L"BUTTON", L"Restore defaults", WS_TABSTOP, ID_RESET);
    save = child(L"BUTTON", L"Save", WS_TABSTOP | BS_DEFPUSHBUTTON, IDOK);
    cancel = child(L"BUTTON", L"Cancel", WS_TABSTOP, IDCANCEL);
}
static HFONT make_font(int weight)
{
    return CreateFontW(-MulDiv(10, dpi, 72), 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
}
static BOOL CALLBACK give_font(HWND h, LPARAM unused)
{
    (void)unused;
    SendMessageW(h, WM_SETFONT, (WPARAM)(h == head[0] || h == head[1] ? bold : font), TRUE);
    return TRUE;
}
enum { MARGIN = 16, LABEL_W = 116, CELL_W = 128, ROW_H = 32, GAP = 14 };
static void layout(int new_dpi, const RECT *at)
{
    HFONT old1 = font, old2 = bold;
    RECT r = { 0, 0, 0, 0 };
    int a, c, w, h, y;
    dpi = new_dpi;
    font = make_font(FW_NORMAL); bold = make_font(FW_SEMIBOLD);
    EnumChildWindows(box, give_font, 0);
    if (old1) { DeleteObject(old1); DeleteObject(old2); }
#define COLUMN_X(c) px(MARGIN + LABEL_W + (c) * (CELL_W + 4) + ((c) >= SLOTS ? GAP : 0))
    w = COLUMN_X(COLUMNS) + px(MARGIN - 4);
    y = px(12);
    MoveWindow(head[0], COLUMN_X(0) + px(2), y, px(CELL_W), px(20), TRUE);
    MoveWindow(head[1], COLUMN_X(SLOTS) + px(2), y, px(CELL_W), px(20), TRUE);
    y += px(24);
    for (a = 0; a < ACTIONS; a++, y += px(ROW_H)) {
        MoveWindow(label[a], px(MARGIN), y, px(LABEL_W - 4), px(ROW_H - 4), TRUE);
        for (c = 0; c < COLUMNS; c++) MoveWindow(cell[a][c], COLUMN_X(c), y, px(CELL_W), px(ROW_H - 4), TRUE);
    }
    y += px(10);
    MoveWindow(status, px(MARGIN), y + px(6), w - px(2 * MARGIN + 100), px(22), TRUE);
    MoveWindow(clear, w - px(MARGIN + 92), y, px(92), px(30), TRUE);
    y += px(46);
    MoveWindow(reset, px(MARGIN), y, px(140), px(32), TRUE);
    MoveWindow(save, w - px(MARGIN + 92 + 8 + 92), y, px(92), px(32), TRUE);
    MoveWindow(cancel, w - px(MARGIN + 92), y, px(92), px(32), TRUE);
    h = y + px(32 + 14);
    AdjustWindowRect(&r, GetWindowLongW(box, GWL_STYLE), FALSE);
    w += r.right - r.left; h += r.bottom - r.top;
    if (at) SetWindowPos(box, 0, at->left, at->top, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
    else {
        MONITORINFO m;
        int x;
        m.cbSize = sizeof m;
        GetWindowRect(GetWindow(box, GW_OWNER), &r);
        GetMonitorInfoW(MonitorFromRect(&r, MONITOR_DEFAULTTONEAREST), &m);
        x = (r.left + r.right - w) / 2; y = (r.top + r.bottom - h) / 2;
        if (x + w > m.rcWork.right) x = m.rcWork.right - w;
        if (y + h > m.rcWork.bottom) y = m.rcWork.bottom - h;
        if (x < m.rcWork.left) x = m.rcWork.left;
        if (y < m.rcWork.top) y = m.rcWork.top;
        SetWindowPos(box, 0, x, y, w, h, SWP_NOZORDER);
    }
    InvalidateRect(box, 0, TRUE);
}
static void close_box(void)
{
    EnableWindow(GetWindow(box, GW_OWNER), TRUE);      /* first, or another program comes to the front */
    DestroyWindow(box);
}
static void command(int id)
{
    int i, ok = 1;
    if (id >= ID_CELL && id < ID_CELL + ACTIONS * COLUMNS) {
        wait_for((id - ID_CELL) / COLUMNS, (id - ID_CELL) % COLUMNS);
        return;
    }
    if (id == ID_CLEAR) { if (waiting) assign(0); return; }
    stop_waiting(USUAL);
    if (id == ID_RESET) { load(0); show_all(); say(L"Defaults restored. Press Save to keep them."); }
    if (id == IDCANCEL) { close_box(); return; }
    if (id != IDOK) return;
    for (i = 0; i < files; i++) ok &= store(file[i]);
    if (ok) close_box();
    else MessageBoxW(box, L"The controls could not be saved. Check that MaximumTilt.ini in the game's folder "
                          L"is not read-only.", L"MaximumTilt", MB_ICONWARNING);
}
static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case WM_COMMAND: if (HIWORD(w) == BN_CLICKED) command(LOWORD(w)); return 0;
    case WM_TIMER: tick(); return 0;
    case WM_ACTIVATE:
        if (LOWORD(w) == WA_INACTIVE) stop_waiting(USUAL);
        break;
    case WM_CTLCOLORSTATIC: SetBkMode((HDC)w, TRANSPARENT); return (LRESULT)GetSysColorBrush(COLOR_3DFACE);
    case WM_DPICHANGED: layout(HIWORD(w), (RECT *)l); return 0;
    case WM_CLOSE: close_box(); return 0;
    case WM_DESTROY:
        KillTimer(h, TICK);
        box = 0;
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
void controls_window(HWND owner, wchar_t list[][MAX_PATH], int count)
{
    static int registered;
    WNDCLASSW wc = { 0 };
    MSG m;
    HDC dc;
    typedef UINT (WINAPI *Fn)(HWND);
    Fn f = (Fn)(void *)GetProcAddress(GetModuleHandleA("user32"), "GetDpiForWindow");
    int now;
    if (box || !count) return;
    if (!registered) {
        wc.lpfnWndProc = proc; wc.hInstance = GetModuleHandleW(0); wc.lpszClassName = L"MaximumTiltControls";
        wc.hCursor = LoadCursorW(0, (LPCWSTR)IDC_ARROW); wc.hbrBackground = GetSysColorBrush(COLOR_3DFACE);
        registered = RegisterClassW(&wc) != 0;
    }
    file = list; files = count; waiting = 0;
    box = CreateWindowExW(WS_EX_DLGMODALFRAME, L"MaximumTiltControls", L"Controls",
                          WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN, 0, 0, 100, 100, owner, 0, GetModuleHandleW(0), 0);
    if (!box) return;
    load(file[0]);
    create_children();
    if (f) now = f(owner); else { dc = GetDC(0); now = GetDeviceCaps(dc, LOGPIXELSX); ReleaseDC(0, dc); }
    layout(now, 0);
    show_all();
    EnableWindow(owner, FALSE);
    ShowWindow(box, SW_SHOW);
    SetFocus(cell[0][0]);
    while (box) {
        int got = GetMessageW(&m, 0, 0, 0);
        if (got <= 0) { if (!got) PostQuitMessage((int)m.wParam); break; }
        if (waiting && (m.message == WM_KEYDOWN || m.message == WM_SYSKEYDOWN)) {
            if (!(m.lParam & 0x40000000)) take_key(m.wParam, m.lParam);    /* not a held key repeating */
            continue;
        }
        if (waiting && (m.message == WM_KEYUP || m.message == WM_SYSKEYUP)) continue;
        if (!IsDialogMessageW(box, &m)) { TranslateMessage(&m); DispatchMessageW(&m); }
    }
    DeleteObject(font); DeleteObject(bold);
    font = bold = 0;
}
