/* Keyboard and gamepad controls, read from MaximumTilt.ini.
 *
 * The file is looked for beside this DLL, then one folder up, so that one file
 * can serve every table. It is read again whenever it changes. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string.h>
#include <stdlib.h>
#include "controls.h"

#define MAXBIND 8                      /* alternatives per action */

static const char *const actionName[ACT_COUNT] = {
    "left_flipper", "right_flipper", "plunger", "nudge_left", "nudge_right", "nudge_up",
    "pause", "new_game", "full_screen", "music", "sound", "exit" };
static const char *const padDefault[ACT_COUNT] = {
    "LB, LT", "RB, RT", "A", "DPadLeft", "DPadRight", "DPadUp",
    "Start", "", "", "Y", "", "Back+Start" };

typedef struct { const char *name; DWORD code; } Name;
static const Name keyName[] = {
    { "Left", VK_LEFT }, { "Right", VK_RIGHT }, { "Up", VK_UP }, { "Down", VK_DOWN },
    { "Space", VK_SPACE }, { "Enter", VK_RETURN }, { "Tab", VK_TAB }, { "Esc", VK_ESCAPE },
    { "Backspace", VK_BACK }, { "Insert", VK_INSERT }, { "Delete", VK_DELETE },
    { "Home", VK_HOME }, { "End", VK_END }, { "PageUp", VK_PRIOR }, { "PageDown", VK_NEXT },
    { "LShift", VK_LSHIFT }, { "RShift", VK_RSHIFT }, { "LCtrl", VK_LCONTROL },
    { "RCtrl", VK_RCONTROL }, { "LAlt", VK_LMENU }, { "RAlt", VK_RMENU },
    { "Semicolon", VK_OEM_1 }, { "Equals", VK_OEM_PLUS }, { "Comma", VK_OEM_COMMA },
    { "Minus", VK_OEM_MINUS }, { "Period", VK_OEM_PERIOD }, { "Slash", VK_OEM_2 },
    { "Backquote", VK_OEM_3 }, { "LBracket", VK_OEM_4 }, { "Backslash", VK_OEM_5 },
    { "RBracket", VK_OEM_6 }, { "Quote", VK_OEM_7 },
    { "NumPlus", VK_ADD }, { "NumMinus", VK_SUBTRACT }, { "NumMultiply", VK_MULTIPLY },
    { "NumDivide", VK_DIVIDE }, { "NumPeriod", VK_DECIMAL }, { 0, 0 } };

/* XInput's own button bits, then ours for the triggers and left stick */
#define PAD_LT      0x010000
#define PAD_RT      0x020000
#define PAD_SLEFT   0x040000
#define PAD_SRIGHT  0x080000
#define PAD_SUP     0x100000
#define PAD_SDOWN   0x200000
static const Name padName[] = {
    { "DPadUp", 0x0001 }, { "DPadDown", 0x0002 }, { "DPadLeft", 0x0004 },
    { "DPadRight", 0x0008 }, { "Start", 0x0010 }, { "Back", 0x0020 },
    { "LStick", 0x0040 }, { "RStick", 0x0080 }, { "LB", 0x0100 }, { "RB", 0x0200 },
    { "A", 0x1000 }, { "B", 0x2000 }, { "X", 0x4000 }, { "Y", 0x8000 },
    { "LT", PAD_LT }, { "RT", PAD_RT }, { "StickLeft", PAD_SLEFT },
    { "StickRight", PAD_SRIGHT }, { "StickUp", PAD_SUP }, { "StickDown", PAD_SDOWN },
    { 0, 0 } };

static DWORD keys[ACT_COUNT][MAXBIND];  /* virtual key codes, 0 = end */
static DWORD pads[ACT_COUNT][MAXBIND];  /* button masks, 0 = end */
static char  folder[MAX_PATH];          /* of this DLL, with the final backslash */

/* ---------- settings file ---------- */
static void complain(const char *section, const char *action, const char *text)
{
    char path[MAX_PATH + 32], line[512];
    DWORD n;
    HANDLE f;
    wsprintfA(path, "%sMaximumTilt.log", folder);
    f = CreateFileA(path, GENERIC_WRITE, FILE_SHARE_READ, 0, OPEN_ALWAYS, 0, 0);
    if (f == INVALID_HANDLE_VALUE) return;
    SetFilePointer(f, 0, 0, FILE_END);
    n = wsprintfA(line, "MaximumTilt.ini [%s] %s: \"%.100s\" is not understood and was ignored\r\n",
                  section, action, text);
    WriteFile(f, line, n, &n, 0);
    CloseHandle(f);
}
static DWORD find_name(const Name *list, const char *s)
{
    for (; list->name; list++) if (!lstrcmpiA(list->name, s)) return list->code;
    return 0;
}
static DWORD parse_key(const char *s)
{
    char *end;
    long n;
    if (s[0] && !s[1]) {               /* one letter or digit */
        char c = s[0];
        if (c >= 'a' && c <= 'z') c -= 32;
        return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ? (DWORD)c : 0;
    }
    if (s[0] == 'F' || s[0] == 'f') {  /* F1 to F24 */
        n = strtol(s + 1, &end, 10);
        if (!*end && n >= 1 && n <= 24) return VK_F1 + n - 1;
    }
    if (!strncmp(s, "Num", 3) && s[3] >= '0' && s[3] <= '9' && !s[4])
        return VK_NUMPAD0 + s[3] - '0';
    return find_name(keyName, s);
}
static char *trim(char *s)
{
    char *e;
    while (*s == ' ' || *s == '\t') s++;
    for (e = s + strlen(s); e > s && (e[-1] == ' ' || e[-1] == '\t'); ) *--e = 0;
    return s;
}
static DWORD parse_pad(char *s)        /* one button, or several joined by + */
{
    DWORD mask = 0, bit;
    char *next;
    for (; s; s = next) {
        if ((next = strchr(s, '+')) != 0) *next++ = 0;
        if (!(bit = find_name(padName, trim(s)))) return 0;
        mask |= bit;
    }
    return mask;
}
static void parse_list(const char *section, int action, char *s, DWORD *out, int pad)
{
    int n = 0;
    char *next, whole[128];
    memset(out, 0, MAXBIND * sizeof *out);
    for (; s; s = next) {
        DWORD code;
        if ((next = strchr(s, ',')) != 0) *next++ = 0;
        s = trim(s);
        if (!*s) continue;
        lstrcpynA(whole, s, sizeof whole);
        code = pad ? parse_pad(s) : parse_key(s);
        if (!code) complain(section, actionName[action], whole);
        else if (n < MAXBIND - 1) out[n++] = code;
    }
}
static void load(const char *path)
{
    char text[256];
    int i;
    for (i = 0; i < ACT_COUNT; i++) {
        GetPrivateProfileStringA("keyboard", actionName[i], "", text, sizeof text, path);
        parse_list("keyboard", i, text, keys[i], 0);
        GetPrivateProfileStringA("gamepad", actionName[i], padDefault[i], text, sizeof text, path);
        parse_list("gamepad", i, text, pads[i], 1);
    }
}
static int find_file(char *path, FILETIME *when)
{
    WIN32_FILE_ATTRIBUTE_DATA a;
    int up;
    for (up = 0; up < 2; up++) {
        wsprintfA(path, up ? "%s..\\MaximumTilt.ini" : "%sMaximumTilt.ini", folder);
        if (GetFileAttributesExA(path, GetFileExInfoStandard, &a)) {
            *when = a.ftLastWriteTime;
            return up + 1;
        }
    }
    memset(when, 0, sizeof *when);
    return 0;
}
static void refresh(void)              /* at most once a second */
{
    static DWORD lastLook;
    static FILETIME loaded;
    static int first = 1, from;
    char path[MAX_PATH + 32];
    FILETIME when;
    DWORD t = GetTickCount();
    int found;
    if (!first && t - lastLook < 1000) return;
    lastLook = t;
    found = find_file(path, &when);
    if (first || found != from || CompareFileTime(&when, &loaded)) {
        first = 0; from = found; loaded = when;
        load(path);                    /* a missing file gives the defaults */
    }
}

void controls_init(HINSTANCE self)
{
    char *p;
    if (!GetModuleFileNameA(self, folder, MAX_PATH) || !(p = strrchr(folder, '\\'))) folder[0] = 0;
    else p[1] = 0;
}

/* ---------- keyboard ---------- */
int controls_uses_key(WPARAM wp, LPARAM lp)
{
    DWORD vk = wp;
    int i, j;
    if (vk == VK_SHIFT) vk = ((lp >> 16) & 0xff) == 0x36 ? VK_RSHIFT : VK_LSHIFT;
    else if (vk == VK_CONTROL) vk = lp & 0x1000000 ? VK_RCONTROL : VK_LCONTROL;
    else if (vk == VK_MENU) vk = lp & 0x1000000 ? VK_RMENU : VK_LMENU;
    for (i = 0; i < ACT_COUNT; i++)
        for (j = 0; keys[i][j]; j++) if (keys[i][j] == vk) return 1;
    return 0;
}
int controls_moved(int action) { return keys[action][0] != 0; }

/* ---------- gamepad (XInput) ---------- */
typedef struct { WORD buttons; BYTE lt, rt; SHORT lx, ly, rx, ry; } Pad;
typedef struct { DWORD packet; Pad pad; } PadState;
typedef DWORD (WINAPI *GetStateFn)(DWORD, PadState *);
#define TRIGGER_ON  60                 /* of 255; lower to let go, so it cannot chatter */
#define TRIGGER_OFF 40
#define STICK_ON    16000              /* of 32767, likewise */
#define STICK_OFF   12000

static GetStateFn getState;
static int padSlot = -1;               /* controller in use, or -1 */

int controls_pad_present(void) { return padSlot >= 0; }

static void find_xinput(void)
{
    static const char *const dll[] = { "xinput1_4.dll", "xinput1_3.dll", "xinput9_1_0.dll" };
    int i;
    for (i = 0; i < 3 && !getState; i++) {
        HMODULE m = LoadLibraryA(dll[i]);
        if (m) getState = (GetStateFn)(void *)GetProcAddress(m, "XInputGetState");
    }
}
static DWORD read_pad(void)
{
    static DWORD lastScan, before;
    static int looked, scanned;
    PadState st;
    DWORD now;
    int i, on;
    if (!looked) { looked = 1; find_xinput(); }
    if (!getState) return 0;
    if (padSlot >= 0 && getState(padSlot, &st) != ERROR_SUCCESS) padSlot = -1;
    if (padSlot < 0) {                 /* asking empty slots is slow: every 2 s */
        DWORD t = GetTickCount();
        before = 0;
        if (scanned && t - lastScan <= 2000) return 0;
        scanned = 1; lastScan = t;
        for (i = 0; i < 4 && padSlot < 0; i++)
            if (getState(i, &st) == ERROR_SUCCESS) padSlot = i;
        if (padSlot < 0) return 0;
    }
    now = st.pad.buttons;
    if (st.pad.lt > (before & PAD_LT ? TRIGGER_OFF : TRIGGER_ON)) now |= PAD_LT;
    if (st.pad.rt > (before & PAD_RT ? TRIGGER_OFF : TRIGGER_ON)) now |= PAD_RT;
    on = before & PAD_SLEFT  ? STICK_OFF : STICK_ON; if (st.pad.lx < -on) now |= PAD_SLEFT;
    on = before & PAD_SRIGHT ? STICK_OFF : STICK_ON; if (st.pad.lx >  on) now |= PAD_SRIGHT;
    on = before & PAD_SDOWN  ? STICK_OFF : STICK_ON; if (st.pad.ly < -on) now |= PAD_SDOWN;
    on = before & PAD_SUP    ? STICK_OFF : STICK_ON; if (st.pad.ly >  on) now |= PAD_SUP;
    before = now;
    return now;
}
/* Back+Start must not also count as Start on its own. */
static int part_of_larger(DWORD mask, DWORD down)
{
    int i, j;
    for (i = 0; i < ACT_COUNT; i++)
        for (j = 0; pads[i][j]; j++) {
            DWORD m = pads[i][j];
            if (m != mask && (m & mask) == mask && (m & down) == m) return 1;
        }
    return 0;
}

void controls_read(int held[ACT_COUNT], int front)
{
    static int padSeen;
    DWORD down;
    int i, j;
    refresh();
    down = read_pad();
    if (padSlot < 0) padSeen = 0;
    else if (!padSeen) {               /* ignore buttons already down at first sight */
        if (down) down = 0; else padSeen = 1;
    }
    for (i = 0; i < ACT_COUNT; i++) {
        held[i] = 0;
        for (j = 0; front && keys[i][j]; j++)
            if (GetAsyncKeyState(keys[i][j]) & 0x8000) held[i] = 1;
        for (j = 0; pads[i][j]; j++)
            if ((down & pads[i][j]) == pads[i][j] && !part_of_larger(pads[i][j], down)) held[i] = 1;
    }
}
