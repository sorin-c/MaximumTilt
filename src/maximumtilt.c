/* MaximumTilt: Windows 11 fixes for the Full Tilt! and Full Tilt! 2 pinball
 * tables (the 32-bit Windows 95 versions).
 *
 * Built as DSOUND.dll and placed beside the table's EXE. The game imports only
 * DirectSoundCreate from DSOUND; every DirectSound export is passed on to the
 * real system DLL. On load it patches the game IN MEMORY (never on disk):
 *   - full screen is a borderless window covering the current monitor, with no
 *     display mode change;
 *   - the table is drawn into a back buffer and scaled to fit, aspect kept,
 *     with black borders;
 *   - the window is centred instead of starting half off the left edge;
 *   - MIDI music plays from a thread of its own, so that switching it does not
 *     hold up the game (see midi.c);
 *   - Full Tilt! 2's CD music plays from files (see cdmusic.c);
 *   - switching the music does not pause the game;
 *   - keyboard and XInput gamepad controls come from MaximumTilt.ini
 *     (see controls.c);
 *   - the table opens at once, without the logo video;
 *   - Esc or Start opens a menu over the table (see menu.c).
 * If the EXE is not one of the builds listed below, nothing is patched.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string.h>
#include <stdlib.h>
#include "cdmusic.h"
#include "controls.h"
#include "menu.h"
#include "midi.h"

/* ---------- DirectSound pass-through ---------- */
static const char *const names[13] = { 0,
  "DirectSoundCreate","DirectSoundEnumerateA","DirectSoundEnumerateW",
  "DllCanUnloadNow","DllGetClassObject","DirectSoundCaptureCreate",
  "DirectSoundCaptureEnumerateA","DirectSoundCaptureEnumerateW","GetDeviceID",
  "DirectSoundFullDuplexCreate","DirectSoundCreate8","DirectSoundCaptureCreate8" };

void *__cdecl resolve(int i) __asm__("_resolve");
__attribute__((used)) void *__cdecl resolve(int i)
{
    static HMODULE real;
    void *p;
    if (!real) {
        char path[MAX_PATH + 16];
        UINT n = GetSystemDirectoryA(path, MAX_PATH);
        if (n && n < MAX_PATH) { lstrcatA(path, "\\dsound.dll"); real = LoadLibraryA(path); }
    }
    p = real ? (void *)GetProcAddress(real, names[i]) : 0;
    if (!p) {
        MessageBoxA(0, "The system dsound.dll could not be loaded.", "Pinball", MB_ICONERROR);
        ExitProcess(1);
    }
    return p;
}
/* tail-jump, so argument counts do not matter */
#define FWD(i) __asm__(".globl _f_" #i "\n_f_" #i ":\n push $" #i \
    "\n call _resolve\n add $4,%esp\n jmp *%eax\n");
FWD(1) FWD(2) FWD(3) FWD(4) FWD(5) FWD(6) FWD(7) FWD(8) FWD(9) FWD(10) FWD(11) FWD(12)

/* ---------- the tables ----------
 * All tables share one engine, but each program has it at different addresses.
 * (The first game's three have the same code addresses.) Addresses are
 * absolute: the EXEs always load at 0x400000. Full Tilt! 2 was built with
 * another compiler, so its functions start differently. */
typedef struct {
    const char *name;
    DWORD stamp, entry;                /* PE time stamp and entry point */
    int   second;                      /* Full Tilt! 2 */
    /* data */
    DWORD hwnd, rect, view, keys, music;
    DWORD palette, full, repaint, noinput, paused, active;
    DWORD scores;                      /* five HighScores, best first */
    DWORD nomovie;                     /* set by the game's own -nomovie switch */
    /* functions */
    DWORD enter, leave, offsets, paint, displaychange, mouse;
    DWORD draw_all, pump, joystick, toggle, music_on, music_off;
    /* where they are called; offsets has a second caller in Full Tilt! 2 */
    DWORD at_offsets, at_offsets2, at_paint, at_displaychange;
    DWORD at_mouse, at_pump, at_joystick, at_music_on;
} Game;
#define FT1_CODE \
      0x408440, 0x408590, 0x408280, 0x408980, 0x4086e0, 0x408aa0, \
      0x41d120, 0x4219e0, 0x401c00, 0x40f6e0, 0x40ebf0, 0x40ebc0, \
      0x408399, 0, 0x4210d9, 0x421189, \
      0x42164e, 0x42235d, 0x42246a, 0x40f75f
static const Game games[] = {
    { "Space Cadet", 0x314bd270, 0x2b893, 0,
      0x432008, 0x432030, 0x432900, 0x432f54, 0x432f24,
      0x433540, 0x43622c, 0x436234, 0x432810, 0x437750, 0x437778, 0x432818, 0x43776c,
      FT1_CODE },
    { "Dragon's Keep", 0x314bd33c, 0x2d083, 0,
      0x434008, 0x434030, 0x434900, 0x434f74, 0x434f44,
      0x435560, 0x43822c, 0x438234, 0x434810, 0x439750, 0x439778, 0x434818, 0x43976c,
      FT1_CODE },
    { "Skulduggery", 0x314bd2e6, 0x2e8c3, 0,
      0x435008, 0x435030, 0x435900, 0x435fe4, 0x435fb4,
      0x4365d0, 0x43922c, 0x439234, 0x435810, 0x43a750, 0x43a778, 0x435818, 0x43a76c,
      FT1_CODE },
    { "Alien Daze", 0xa2092159, 0x1000, 1,
      0x447654, 0x447624, 0x4488d8, 0x448570, 0x448544,
      0x44765c, 0x43d64c, 0x43d654, 0x448740, 0x440b18, 0x440b44, 0x448748, 0x440b38,
      0x40be84, 0x40bfac, 0x40bd04, 0x40c338, 0x40c0dc, 0x40c45c,
      0x426d30, 0x42b274, 0x40db0c, 0x4155fc, 0x4034f0, 0x4034d0,
      0x40bdfb, 0x426869, 0x42aab2, 0x42aac3,
      0x42adff, 0x42bc8a, 0x42bda0, 0x4156c4 },
    { "Captain Hero", 0x9f1a2159, 0x1000, 1,
      0x44a39c, 0x44a36c, 0x44b620, 0x44b2b8, 0x44b28c,
      0x44a3a4, 0x444934, 0x44493c, 0x44b488, 0x447e08, 0x447e34, 0x44b490, 0x447e28,
      0x414238, 0x414360, 0x4140b8, 0x4146ec, 0x414490, 0x414810,
      0x42f0c8, 0x43360c, 0x415ec0, 0x41d9b0, 0x40ca74, 0x40ca54,
      0x4141af, 0x42ec01, 0x432e4a, 0x432e5b,
      0x433197, 0x434022, 0x434138, 0x41da78 },
    { "Mad Scientist", 0x9d092159, 0x1000, 1,
      0x4493dc, 0x4493ac, 0x44a660, 0x44a2f8, 0x44a2cc,
      0x4493e4, 0x43e64c, 0x43e654, 0x44a4c8, 0x441a70, 0x441a9c, 0x44a4d0, 0x441a90,
      0x40bef8, 0x40c020, 0x40bd78, 0x40c3ac, 0x40c150, 0x40c4d0,
      0x426e04, 0x42b364, 0x40db80, 0x4156c0, 0x40401c, 0x403ffc,
      0x40be6f, 0x42693d, 0x42aba2, 0x42abb3,
      0x42aeef, 0x42bd7a, 0x42be90, 0x415788 },
};
static const Game *game;

#define G(t,a)     (*(volatile t *)(a))
#define g_hwnd     G(HWND, game->hwnd)
#define g_rect     G(RECT, game->rect)             /* saved windowed rectangle */
#define g_tableW   G(int,  game->view + 0x0c)
#define g_tableH   G(int,  game->view + 0x10)
#define g_offX     G(int,  game->view + 0x1d)
#define g_offY     G(int,  game->view + 0x21)
#define g_keys     ((volatile int *)game->keys)    /* in ACT_ order */
#define g_music    G(int,  game->music)
#define g_palette  G(HPALETTE, game->palette)
#define g_full     G(int,  game->full)
#define g_repaint  G(int,  game->repaint)
#define g_noinput  G(int,  game->noinput)
#define g_paused   G(int,  game->paused)
#define g_active   G(int,  game->active)
#define g_nomovie  G(int,  game->nomovie)

/* calling the game's own functions; all but toggle and mouse take nothing */
#define CALL(f)    (((int (__cdecl *)(void))game->f)())

typedef struct { HDC dc; HBITMAP bmp, old; DWORD *px; int w, h; } Surf;
static Surf src, dst;
static int   *mapX, *mapY;             /* source index per destination pixel */
static BYTE  *wX, *wY;                 /* blend weight, 0..128 */
static int    vx, vy, vw, vh;          /* picture position inside the window */
static double scale;
#define MAXD 48
static RECT   dirty[MAXD];
static int    ndirty;
static LONG   savedStyle;
static ULONG_PTR savedBrush;
static int    entered;

static void surf_free(Surf *s)
{
    if (s->dc) { SelectObject(s->dc, s->old); DeleteObject(s->bmp); DeleteDC(s->dc); }
    memset(s, 0, sizeof *s);
}
static int surf_make(Surf *s, int w, int h)
{
    BITMAPINFO bi;
    if (s->dc && s->w == w && s->h == h) return 1;
    surf_free(s);
    memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
    s->dc = CreateCompatibleDC(0);
    if (!s->dc) return 0;
    s->bmp = CreateDIBSection(s->dc, &bi, DIB_RGB_COLORS, (void **)&s->px, 0, 0);
    if (!s->bmp) { DeleteDC(s->dc); s->dc = 0; return 0; }
    s->old = SelectObject(s->dc, s->bmp);
    memset(s->px, 0, (size_t)w * h * 4);
    s->w = w; s->h = h;
    return 1;
}

/* Bilinear with the blend narrowed to one destination pixel when enlarging:
 * even pixel sizes without the smeared look of plain bilinear. */
static void build_map(int *m, BYTE *w, int out, int in)
{
    double step = (double)in / out;
    int i;
    for (i = 0; i < out; i++) {
        double s = (i + 0.5) * step - 0.5, f;
        int k;
        if (s < 0) s = 0;
        k = (int)s; f = s - k;
        if (scale > 1) { f = (f - 0.5) * scale + 0.5; f = f < 0 ? 0 : f > 1 ? 1 : f; }
        if (k >= in - 1) { k = in - 2; f = 1; }
        m[i] = k; w[i] = (BYTE)(f * 128 + 0.5);
    }
}

static void mark(int x0, int y0, int x1, int y1)
{
    RECT *r;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > src.w) x1 = src.w;
    if (y1 > src.h) y1 = src.h;
    if (x0 >= x1 || y0 >= y1) return;
    if (ndirty == MAXD) {              /* full: fold everything into one */
        int i;
        for (i = 1; i < MAXD; i++) UnionRect(&dirty[0], &dirty[0], &dirty[i]);
        ndirty = 1;
    }
    r = &dirty[ndirty++];
    r->left = x0; r->top = y0; r->right = x1; r->bottom = y1;
}

/* Make buffers match the table and the window. */
static int prepare(void)
{
    RECT wr;
    int ww, wh, tw = g_tableW, th = g_tableH, changed;
    if (!g_full || !entered || tw < 2 || th < 2 || IsIconic(g_hwnd)) return 0;
    GetWindowRect(g_hwnd, &wr);
    ww = wr.right - wr.left; wh = wr.bottom - wr.top;
    if (ww < 2 || wh < 2) return 0;
    changed = !src.dc || !dst.dc || src.w != tw || src.h != th || dst.w != ww || dst.h != wh;
    if (!changed) return 1;
    if (!surf_make(&src, tw, th) || !surf_make(&dst, ww, wh)) return 0;
    memset(dst.px, 0, (size_t)ww * wh * 4);
    scale = (double)ww / tw;
    if ((double)wh / th < scale) scale = (double)wh / th;
    vw = (int)(tw * scale + 0.5); vh = (int)(th * scale + 0.5);
    if (vw > ww) vw = ww;
    if (vh > wh) vh = wh;
    vx = (ww - vw) / 2; vy = (wh - vh) / 2;
    free(mapX); free(mapY); free(wX); free(wY);
    mapX = malloc(vw * sizeof(int)); mapY = malloc(vh * sizeof(int));
    wX = malloc(vw); wY = malloc(vh);
    if (!mapX || !mapY || !wX || !wY) { surf_free(&dst); return 0; }
    build_map(mapX, wX, vw, tw); build_map(mapY, wY, vh, th);
    ndirty = 0; mark(0, 0, tw, th);
    return 1;
}

static DWORD mix(DWORD a, DWORD b, DWORD w)
{
    DWORD i = 128 - w;
    DWORD rb = (((a & 0xff00ff) * i + (b & 0xff00ff) * w) >> 7) & 0xff00ff;
    DWORD g  = (((a & 0x00ff00) * i + (b & 0x00ff00) * w) >> 7) & 0x00ff00;
    return rb | g;
}

static void present(HDC hdc)
{
    POINT o = { 0, 0 };
    RECT wr;
    int n;
    ClientToScreen(g_hwnd, &o); GetWindowRect(g_hwnd, &wr);
    o.x -= wr.left; o.y -= wr.top;     /* non-zero y while the menu is shown */
    for (n = 0; n < ndirty; n++) {
        RECT *r = &dirty[n];
        int x0 = (int)((r->left - 1) * scale) - 1, x1 = (int)((r->right + 1) * scale) + 2;
        int y0 = (int)((r->top - 1) * scale) - 1,  y1 = (int)((r->bottom + 1) * scale) + 2;
        int x, y;
        if (x0 < 0) x0 = 0;
        if (y0 < 0) y0 = 0;
        if (x1 > vw) x1 = vw;
        if (y1 > vh) y1 = vh;
        for (y = y0; y < y1; y++) {
            const DWORD *a = src.px + mapY[y] * src.w, *b = a + src.w;
            DWORD *d = dst.px + (y + vy) * dst.w + vx, fy = wY[y];
            for (x = x0; x < x1; x++) {
                int k = mapX[x]; DWORD fx = wX[x];
                d[x] = mix(mix(a[k], a[k + 1], fx), mix(b[k], b[k + 1], fx), fy);
            }
        }
        BitBlt(hdc, x0 + vx - o.x, y0 + vy - o.y, x1 - x0, y1 - y0,
               dst.dc, x0 + vx, y0 + vy, SRCCOPY);
    }
    ndirty = 0;
}

static int ours(HDC hdc)
{
    return g_full && entered && hdc && WindowFromDC(hdc) == g_hwnd && prepare();
}

/* ---------- replacements for the game's GDI calls ---------- */
static int WINAPI my_StretchDIBits(HDC hdc, int x, int y, int w, int h, int sx, int sy,
    int sw, int sh, const void *bits, const BITMAPINFO *bi, UINT use, DWORD rop)
{
    if (ours(hdc)) {
        HPALETTE old = 0;
        int r;
        GdiFlush();
        if (g_palette) { old = SelectPalette(src.dc, g_palette, FALSE); RealizePalette(src.dc); }
        r = StretchDIBits(src.dc, x, y, w, h, sx, sy, sw, sh, bits, bi, use, rop);
        if (old) SelectPalette(src.dc, old, FALSE);
        GdiFlush();
        mark(x, y, x + w, y + h);
        return r;
    }
    return StretchDIBits(hdc, x, y, w, h, sx, sy, sw, sh, bits, bi, use, rop);
}
static int WINAPI my_DrawTextA(HDC hdc, LPCSTR s, int n, LPRECT rc, UINT f)
{
    if (ours(hdc)) {
        int r;
        SetTextColor(src.dc, GetTextColor(hdc)); SetBkMode(src.dc, GetBkMode(hdc));
        r = DrawTextA(src.dc, s, n, rc, f);
        GdiFlush();
        mark(rc->left, rc->top, rc->right, rc->bottom);
        return r;
    }
    return DrawTextA(hdc, s, n, rc, f);
}
static int WINAPI my_ReleaseDC(HWND h, HDC hdc)
{
    if (h == g_hwnd && ndirty && ours(hdc)) present(hdc);
    return ReleaseDC(h, hdc);
}

/* The game works out the free desktop area from the taskbar rectangle, but only
 * understands Windows 95's, which overhung the screen edges. On current Windows
 * it decides the desktop is 1 pixel wide and puts its window half off screen.
 * With no taskbar reported it centres on the whole desktop. */
static HWND WINAPI my_FindWindowA(LPCSTR cls, LPCSTR title)
{
    if (cls && HIWORD((DWORD)cls) && !lstrcmpA(cls, "Shell_TrayWnd")) return 0;
    return FindWindowA(cls, title);
}

/* ---------- replacements for the game's full screen code ---------- */
/* Windows cuts its older title bar style to shape with a window region. That
 * region can outlive the title bar, and then shows only a window-sized part of
 * the full screen picture. */
static void drop_region(void)
{
    RECT r;
    if (GetWindowRgnBox(g_hwnd, &r) == ERROR) return;       /* it has none */
    SetWindowRgn(g_hwnd, 0, TRUE);
    InvalidateRect(g_hwnd, 0, FALSE);
}
static void cover_monitor(void)
{
    MONITORINFO mi;
    mi.cbSize = sizeof mi;
    if (!GetMonitorInfoA(MonitorFromWindow(g_hwnd, MONITOR_DEFAULTTONEAREST), &mi)) return;
    SetWindowPos(g_hwnd, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top,
        mi.rcMonitor.right - mi.rcMonitor.left, mi.rcMonitor.bottom - mi.rcMonitor.top,
        SWP_FRAMECHANGED | SWP_NOCOPYBITS);
    drop_region();
}
static int __cdecl my_enter(void)
{
    if (!entered) {
        savedStyle = GetWindowLongA(g_hwnd, GWL_STYLE);
        savedBrush = SetClassLongA(g_hwnd, GCL_HBRBACKGROUND, 0);  /* no grey erase */
        entered = 1;
    }
    SetWindowLongA(g_hwnd, GWL_STYLE,
        GetWindowLongA(g_hwnd, GWL_STYLE) & ~(WS_CAPTION | WS_MAXIMIZE));
    cover_monitor();
    return 0;
}
static int __cdecl my_leave(void)
{
    if (entered) {
        entered = 0;
        SetClassLongA(g_hwnd, GCL_HBRBACKGROUND, savedBrush);
        SetWindowLongA(g_hwnd, GWL_STYLE,
            (GetWindowLongA(g_hwnd, GWL_STYLE) & ~(WS_CAPTION | WS_MAXIMIZE)) |
            (savedStyle & (WS_CAPTION | WS_MAXIMIZE)));
        SetWindowPos(g_hwnd, 0, g_rect.left, g_rect.top, g_rect.right - g_rect.left,
            g_rect.bottom - g_rect.top,
            SWP_FRAMECHANGED | SWP_NOCOPYBITS | SWP_NOZORDER | SWP_NOACTIVATE);
        surf_free(&src); surf_free(&dst); ndirty = 0;
    }
    return 0;
}
static void __cdecl my_offsets(void)
{
    CALL(offsets);
    if (g_full) g_offX = g_offY = 0;   /* the back buffer has no border */
}
static void __cdecl my_paint(void)
{
    HDC hdc;
    if (!g_full || !entered) {
        CALL(paint);                  /* leaves a thin strip under the table */
        if ((hdc = GetDC(g_hwnd)) != 0) {
            RECT c;
            GetClientRect(g_hwnd, &c);
            c.top = g_offY + g_tableH;
            if (c.top < c.bottom) FillRect(hdc, &c, (HBRUSH)GetStockObject(BLACK_BRUSH));
            ReleaseDC(g_hwnd, hdc);
        }
        return;
    }
    CALL(draw_all);
    g_repaint = 0;
    if (!prepare()) return;
    hdc = GetDC(g_hwnd);
    if (hdc) {                         /* everything, borders included */
        POINT o = { 0, 0 };
        RECT wr;
        mark(0, 0, src.w, src.h); present(hdc);
        ClientToScreen(g_hwnd, &o); GetWindowRect(g_hwnd, &wr);
        BitBlt(hdc, wr.left - o.x, wr.top - o.y, dst.w, dst.h, dst.dc, 0, 0, SRCCOPY);
        ReleaseDC(g_hwnd, hdc);
    }
}
static int __cdecl my_displaychange(void)
{
    if (!g_full || !entered) return CALL(displaychange);
    cover_monitor();
    InvalidateRect(g_hwnd, 0, FALSE);
    return 0;
}
static DWORD table_pos(DWORD lp)       /* window position -> table position */
{
    int x = (short)LOWORD(lp), y = (short)HIWORD(lp);
    if (g_full && entered && prepare()) {
        POINT o = { 0, 0 };
        RECT wr;
        ClientToScreen(g_hwnd, &o); GetWindowRect(g_hwnd, &wr);
        x = (int)((x + o.x - wr.left - vx) / scale);
        y = (int)((y + o.y - wr.top - vy) / scale);
    } else { x -= g_offX; y -= g_offY; }
    return MAKELONG(x, y);
}
static DWORD WINAPI  my_mouse(DWORD lp)  { return table_pos(lp); }
static DWORD __cdecl my_mouse2(DWORD lp) { return table_pos(lp); }

/* ---------- controls ----------
 * controls.c says which actions are held; here they become key messages using
 * the game's own key settings, exactly as its built-in joystick code does. */
/* Flips an option and ticks its menu item. The first game's function removes its
 * argument from the stack and the second's leaves it there, so the stack pointer
 * is put back by hand. Written as two C calls, GCC 13 merges them into one of the
 * first kind, which crashes the second game. */
static __attribute__((noinline)) void game_toggle(DWORD id)
{
    DWORD fn = game->toggle;
    __asm__ volatile ("movl %%esp, %%esi\n\t"
                      "pushl %1\n\t"
                      "call *%0\n\t"
                      "movl %%esi, %%esp"
                      : "+a"(fn), "+d"(id) : : "ecx", "esi", "memory", "cc");
}
static HMENU gameMenu;                 /* it is taken off the window in full screen */
static DWORD WINAPI my_CheckMenuItem(HMENU m, UINT id, UINT how)
{
    gameMenu = m;
    return CheckMenuItem(m, id, how);
}
static int heldKey[ACT_KEYS];          /* key code we are holding down, or 0 */

/* what menu.c asks of the game */
const char *game_name(void) { return game->name; }
HWND game_window(void)      { return g_hwnd; }
int  game_is_paused(void)   { return g_paused; }
int  game_key(int action)   { return g_keys[action]; }
int  game_checked(int id)
{
    UINT s = gameMenu ? GetMenuState(gameMenu, id, MF_BYCOMMAND) : (UINT)-1;
    return s != (UINT)-1 && (s & MF_CHECKED);
}
const HighScore *game_high_scores(void) { return (const HighScore *)game->scores; }
void game_clear_scores(void)           /* as the game does; it saves them when it closes */
{
    HighScore *s = (HighScore *)game->scores;
    int i;
    for (i = 0; i < HIGH_SCORES; i++) { s[i].name[0] = 0; s[i].score = -999; }
}
void game_command(int id)
{
    if (id == CMD_MUSIC) {             /* the menu command would also pause */
        game_toggle(CMD_MUSIC);
        if (!g_music) CALL(music_off);
        else if (!g_paused) CALL(music_on);   /* otherwise resuming starts it */
    } else SendMessageA(g_hwnd, WM_COMMAND, id, 0);
}
/* Ctrl+M and the Music item on the game's own menu bar arrive here too, and the
 * game would pause after switching. */
static WNDPROC gameProc;
static LRESULT CALLBACK my_window(HWND h, UINT m, WPARAM wp, LPARAM lp)
{
    if (m == WM_COMMAND && LOWORD(wp) == CMD_MUSIC) { game_command(CMD_MUSIC); return 0; }
    return CallWindowProcA(gameProc, h, m, wp, lp);
}
static void run_command(int action)
{
    static const WORD menu[] = { CMD_PAUSE, CMD_NEW_GAME, CMD_FULL_SCREEN, CMD_MUSIC,
                                 CMD_SOUNDS, CMD_EXIT };
    game_command(menu[action - ACT_KEYS]);
}
/* Let go of everything first: a paused game does not notice releases. */
static void open_menu(void)
{
    int i;
    for (i = 0; i < ACT_KEYS; i++) {
        heldKey[i] = 0;
        SendMessageA(g_hwnd, WM_KEYUP, g_keys[i], 0);
    }
    menu_open();
}

static void poll_controls(void)
{
    static LARGE_INTEGER freq, last;
    static DWORD lastRegion;
    static int before[ACT_COUNT], mute[ACT_COUNT], wasFront;
    LARGE_INTEGER now;
    int want[ACT_COUNT], i, front;

    if (!freq.QuadPart) QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&now);     /* the main loop spins: read every 2 ms */
    if ((now.QuadPart - last.QuadPart) * 500 < freq.QuadPart) return;
    last = now;

    if (g_full && entered && GetTickCount() - lastRegion > 100) {
        lastRegion = GetTickCount();
        drop_region();                 /* Windows may set it again later */
    }
    front = g_active && GetForegroundWindow() == g_hwnd;
    controls_read(want, front);
    if (menu_is_open()) {
        menu_poll(want, front);
        memcpy(mute, want, sizeof mute);
        memcpy(before, want, sizeof before);
        wasFront = front;
        return;
    }
    for (i = 0; i < ACT_COUNT; i++)    /* held since the menu was open: not for the game */
        if (!want[i]) mute[i] = 0; else if (mute[i]) want[i] = 0;
    if (front && wasFront) {           /* once per press; these work while paused */
        if (want[ACT_MENU] && !before[ACT_MENU]) open_menu();
        else for (i = ACT_KEYS; i < ACT_MENU; i++)
            if (want[i] && !before[i]) run_command(i);
    }
    memcpy(before, want, sizeof before);
    wasFront = front;

    /* While paused or in the demo the game ignores releases, so wait: anything
     * let go meanwhile is released as soon as it listens again. */
    if (g_paused || g_noinput) return;
    for (i = 0; i < ACT_KEYS; i++) {
        if (front && want[i] && !heldKey[i]) {
            heldKey[i] = g_keys[i];
            SendMessageA(g_hwnd, WM_KEYDOWN, heldKey[i], 0);
        } else if (!(front && want[i]) && heldKey[i]) {
            int k = heldKey[i];
            heldKey[i] = 0;
            SendMessageA(g_hwnd, WM_KEYUP, k, 0);
        }
    }
}

/* Keys handled by poll_controls must not reach the game a second time. Nor may
 * the game's own key for an action that MaximumTilt.ini has moved elsewhere. */
static LRESULT WINAPI my_DispatchMessageA(const MSG *m)
{
    if (m->hwnd == g_hwnd && m->hwnd && (m->message == WM_KEYDOWN || m->message == WM_KEYUP ||
        m->message == WM_SYSKEYDOWN || m->message == WM_SYSKEYUP)) {
        int i;
        if (menu_takes_key(m)) return 0;
        if (controls_uses_key(m->wParam, m->lParam)) return 0;
        for (i = 0; i < ACT_KEYS; i++)
            if (controls_moved(i) && (int)m->wParam == g_keys[i]) return 0;
    }
    return DispatchMessageA(m);
}
/* The game's shortcuts wait while the menu is open. */
static int WINAPI my_TranslateAcceleratorA(HWND h, HACCEL a, MSG *m)
{
    return menu_is_open() ? 0 : TranslateAcceleratorA(h, a, m);
}
static LONG WINAPI crash_filter(EXCEPTION_POINTERS *e);
static void remember_music(void);
static int __cdecl my_pump(void)
{
    static int ready;
    int running;
    if (!ready) { ready = 1; SetUnhandledExceptionFilter(crash_filter); }
    if (!gameProc && g_hwnd)
        gameProc = (WNDPROC)SetWindowLongA(g_hwnd, GWL_WNDPROC, (LONG)my_window);
    running = CALL(pump);
    if (running) { poll_controls(); remember_music(); }
    else midi_leaving();
    return running;
}
/* The old joystick option would read the same pad and fight over the buttons. */
static void __cdecl my_joystick(void)
{
    if (!controls_pad_present()) CALL(joystick);
}

/* ---------- music ---------- */
/* The games save this option only when closed normally; save it when it changes. */
static void remember_music(void)
{
    static int saved = -1;
    DWORD now = g_music != 0;
    HKEY k;
    if (saved != (int)now && saved >= 0 &&
        !RegOpenKeyExA(HKEY_CURRENT_USER, game->second ? "Software\\Maxis\\FullTilt2" :
                       "Software\\Cinematronics\\Pinball", 0, KEY_SET_VALUE, &k)) {
        RegSetValueExA(k, "Music", 0, REG_DWORD, (BYTE *)&now, sizeof now);
        RegCloseKey(k);
    }
    saved = now;
}

/* Called where switching the music option on would start playing. game_command
 * starts it instead, and not while the game is paused. */
static void __cdecl my_music_option(void) { }

/* ---------- crash report: written to MaximumTilt-crash.txt only if the game dies ---------- */
static void where(char *out, DWORD a)
{
    char path[MAX_PATH] = "?";
    HMODULE m = 0;
    if (GetModuleHandleExA(6 /* from address, no reference */, (LPCSTR)a, &m) && m)
        GetModuleFileNameA(m, path, MAX_PATH);
    wsprintfA(out, "%s+%lx", path, a - (DWORD)m);
}
static LONG WINAPI crash_filter(EXCEPTION_POINTERS *e)
{
    char file[MAX_PATH + 32], at[MAX_PATH + 32], line[MAX_PATH + 128], *p;
    EXCEPTION_RECORD *r = e->ExceptionRecord;
    CONTEXT *c = e->ContextRecord;
    DWORD n, *s = (DWORD *)c->Esp;
    HANDLE f;
    int i, hits = 0;
    if (!GetModuleFileNameA(0, file, MAX_PATH) || !(p = strrchr(file, '\\')))
        return EXCEPTION_CONTINUE_SEARCH;
    lstrcpyA(p + 1, "MaximumTilt-crash.txt");
    f = CreateFileA(file, GENERIC_WRITE, FILE_SHARE_READ, 0, CREATE_ALWAYS, 0, 0);
    if (f == INVALID_HANDLE_VALUE) return EXCEPTION_CONTINUE_SEARCH;
    where(at, (DWORD)r->ExceptionAddress);
    n = wsprintfA(line, "%08lx at %s\r\neax %lx ebx %lx ecx %lx edx %lx esi %lx edi %lx ebp %lx esp %lx\r\n",
        r->ExceptionCode, at, c->Eax, c->Ebx, c->Ecx, c->Edx, c->Esi, c->Edi, c->Ebp, c->Esp);
    WriteFile(f, line, n, &n, 0);
    for (i = 0; i < 400 && hits < 40 && !IsBadReadPtr(s + i, 4); i++) {
        where(at, s[i]);
        if (at[0] == '?') continue;
        n = wsprintfA(line, "  [%x] %s\r\n", i * 4, at);
        WriteFile(f, line, n, &n, 0); hits++;
    }
    CloseHandle(f);
    return EXCEPTION_CONTINUE_SEARCH;
}

/* ---------- install ---------- */
static void poke(DWORD a, const void *p, int n)
{
    DWORD old;
    if (VirtualProtect((void *)a, n, PAGE_EXECUTE_READWRITE, &old)) {
        memcpy((void *)a, p, n);
        VirtualProtect((void *)a, n, old, &old);
        FlushInstructionCache(GetCurrentProcess(), (void *)a, n);
    }
}
static void branch(DWORD at, BYTE op, void *to)
{
    BYTE b[5];
    DWORD rel = (DWORD)to - (at + 5);
    b[0] = op; memcpy(b + 1, &rel, 4);
    poke(at, b, 5);
}
static int is_call(DWORD at, DWORD to)
{
    return *(BYTE *)at == 0xE8 && at + 5 + *(DWORD *)(at + 1) == to;
}
/* Address of the game's pointer to an imported function, or 0. */
static DWORD import_slot(const char *name)
{
    BYTE *b = (BYTE *)0x400000;
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(b + ((IMAGE_DOS_HEADER *)b)->e_lfanew);
    IMAGE_IMPORT_DESCRIPTOR *d = (IMAGE_IMPORT_DESCRIPTOR *)(b +
        nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress);
    for (; d->Name; d++) {
        DWORD *n = (DWORD *)(b + d->OriginalFirstThunk), i;
        if (!d->OriginalFirstThunk) continue;
        for (i = 0; n[i]; i++)
            if (!(n[i] & IMAGE_ORDINAL_FLAG32) &&
                !strcmp((char *)((IMAGE_IMPORT_BY_NAME *)(b + n[i]))->Name, name))
                return (DWORD)((DWORD *)(b + d->FirstThunk) + i);
    }
    return 0;
}
static void hook_import(const char *name, void *to)
{
    DWORD slot = import_slot(name);
    if (slot) poke(slot, &to, 4);
}
/* Full Tilt! 1 stores every string one character short (it passes lstrlen(s + 1), not
   lstrlen(s) + 1), which damages the high scores and the entries for its table selector. */
static LONG WINAPI my_RegSetValueExA(HKEY k, LPCSTR name, DWORD r, DWORD type, const BYTE *data, DWORD size)
{
    if (type == REG_SZ && data) size = lstrlenA((LPCSTR)data) + 1;
    return RegSetValueExA(k, name, r, type, data, size);
}

/* Straight to the table: no logo video, and none of the first game's two seconds
 * of waiting once the table is on the screen. */
static void skip_intro(void)
{
    static const BYTE wait[] = { 0x3d, 0xd0, 0x07, 0, 0 };       /* cmp eax, 2000 */
    static const DWORD none = 0;
    g_nomovie = 1;
    if (!game->second && !memcmp((void *)0x4221d0, wait, sizeof wait)) poke(0x4221d1, &none, 4);
}
static void install(HINSTANCE self)
{
    static const struct { const char *name; void *to; } hook[] = {
        { "StretchDIBits", my_StretchDIBits }, { "FindWindowA", my_FindWindowA },
        { "DrawTextA", my_DrawTextA }, { "ReleaseDC", my_ReleaseDC },
        { "DispatchMessageA", my_DispatchMessageA }, { "CheckMenuItem", my_CheckMenuItem },
        { "TranslateAcceleratorA", my_TranslateAcceleratorA },
        { "midiStreamOpen", midi_StreamOpen }, { "midiStreamProperty", midi_StreamProperty },
        { "midiOutPrepareHeader", midi_PrepareHeader },
        { "midiOutUnprepareHeader", midi_UnprepareHeader },
        { "midiStreamOut", midi_StreamOut }, { "midiStreamRestart", midi_StreamRestart },
        { "midiStreamPause", midi_StreamPause }, { "midiOutReset", midi_OutReset },
        { "midiStreamClose", midi_StreamClose } };
    enum { HOOKS = sizeof hook / sizeof *hook };
    BYTE *b = (BYTE *)GetModuleHandleA(0);
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(b + ((IMAGE_DOS_HEADER *)b)->e_lfanew);
    const Game *g;
    int i;
    if ((DWORD)b != 0x400000) return;
    for (i = 0; i < (int)(sizeof games / sizeof *games); i++)
        if (nt->FileHeader.TimeDateStamp == games[i].stamp &&
            nt->OptionalHeader.AddressOfEntryPoint == games[i].entry) game = &games[i];
    if (!(g = game)) return;
    /* the code must be what we expect */
    if (!is_call(g->at_offsets, g->offsets) || !is_call(g->at_paint, g->paint) ||
        !is_call(g->at_displaychange, g->displaychange) || !is_call(g->at_mouse, g->mouse) ||
        !is_call(g->at_pump, g->pump) || !is_call(g->at_joystick, g->joystick) ||
        !is_call(g->at_music_on, g->music_on) ||
        (g->at_offsets2 && !is_call(g->at_offsets2, g->offsets))) return;
    for (i = 0; i < HOOKS; i++) if (!import_slot(hook[i].name)) return;
    if (!midi_init()) return;
    controls_init(self);
    skip_intro();
    branch(g->enter, 0xE9, my_enter);
    branch(g->leave, 0xE9, my_leave);
    branch(g->at_offsets, 0xE8, my_offsets);
    if (g->at_offsets2) branch(g->at_offsets2, 0xE8, my_offsets);
    branch(g->at_paint, 0xE8, my_paint);
    branch(g->at_displaychange, 0xE8, my_displaychange);
    branch(g->at_mouse, 0xE8, g->second ? (void *)my_mouse2 : (void *)my_mouse);
    branch(g->at_pump, 0xE8, my_pump);
    branch(g->at_joystick, 0xE8, my_joystick);
    branch(g->at_music_on, 0xE8, my_music_option);
    for (i = 0; i < HOOKS; i++) hook_import(hook[i].name, hook[i].to);
    if (!g->second) hook_import("RegSetValueExA", my_RegSetValueExA);
    if (g->second && cdmusic_init(self)) {
        hook_import("mciSendCommandA", cdmusic_mciSendCommandA);
        hook_import("GetLogicalDriveStringsA", cdmusic_GetLogicalDriveStringsA);
        hook_import("GetDriveTypeA", cdmusic_GetDriveTypeA);
        hook_import("GetVolumeInformationA", cdmusic_GetVolumeInformationA);
    }
}
BOOL WINAPI DllMain(HINSTANCE h, DWORD why, LPVOID r)
{
    (void)r;
    if (why == DLL_PROCESS_ATTACH) { DisableThreadLibraryCalls(h); install(h); }
    return TRUE;
}
