/* MaximumTilt: Windows 11 fixes for the three Full Tilt! Pinball tables
 * (CADET.EXE, DRAGON.EXE and PIRATES.EXE, the 32-bit Windows 95 versions).
 *
 * Built as DSOUND.dll and placed beside the table's EXE. The game imports only
 * DirectSoundCreate from DSOUND; every DirectSound export is passed on to the
 * real system DLL. On load it patches the game IN MEMORY (never on disk):
 *   - full screen is a borderless window covering the current monitor, with no
 *     display mode change;
 *   - the table is drawn into a back buffer and scaled to fit, aspect kept,
 *     with black borders;
 *   - the window is centred instead of starting half off the left edge;
 *   - MIDI headers are cleared before use, and music is not started and
 *     stopped in the same instant, both of which could crash;
 *   - keyboard and XInput gamepad controls come from MaximumTilt.ini
 *     (see controls.c).
 * If the EXE is not one of the three expected builds, nothing is patched.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string.h>
#include <stdlib.h>
#include "controls.h"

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

/* ---------- the three tables ----------
 * The tables share one engine: its code sits at the same addresses in all
 * three programs, but their data does not. Addresses are absolute (the EXEs
 * always load at 0x400000). */
typedef struct {
    DWORD stamp, entry;                /* PE time stamp and entry point */
    DWORD window;                      /* hwnd, saved rectangle, table size, offsets */
    DWORD options;                     /* player's settings */
    DWORD palette;
    DWORD state;                       /* full screen, repaint, paused, active */
} Game;
static const Game games[] = {
    { 0x314bd270, 0x2b893, 0x432008, 0x432f20, 0x433540, 0x43622c },  /* Space Cadet */
    { 0x314bd33c, 0x2d083, 0x434008, 0x434f40, 0x435560, 0x43822c },  /* Dragon's Keep */
    { 0x314bd2e6, 0x2e8c3, 0x435008, 0x435fb0, 0x4365d0, 0x43922c },  /* Skulduggery */
};
static const Game *game;

#define G(t,a)     (*(volatile t *)(a))
#define g_hwnd     G(HWND, game->window)
#define g_rect     G(RECT, game->window + 0x28)    /* saved windowed rectangle */
#define g_noinput  G(int,  game->window + 0x808)
#define g_tableW   G(int,  game->window + 0x904)
#define g_tableH   G(int,  game->window + 0x908)
#define g_offX     G(int,  game->window + 0x915)
#define g_offY     G(int,  game->window + 0x919)
#define g_music    G(int,  game->options + 0x04)
#define g_keys     ((volatile int *)(game->options + 0x34))  /* in ACT_ order */
#define g_palette  G(HPALETTE, game->palette)
#define g_full     G(int,  game->state)
#define g_repaint  G(int,  game->state + 0x08)
#define g_paused   G(int,  game->state + 0x1524)
#define g_active   G(int,  game->state + 0x154c)
#define game_offsets        ((void (__cdecl *)(void))0x408280)
#define game_paint          ((void (__cdecl *)(void))0x408980)
#define game_displaychange  ((int  (__cdecl *)(void))0x4086e0)
#define game_draw_all       ((void (__cdecl *)(void))0x41d120)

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
static void cover_monitor(void)
{
    MONITORINFO mi;
    mi.cbSize = sizeof mi;
    if (!GetMonitorInfoA(MonitorFromWindow(g_hwnd, MONITOR_DEFAULTTONEAREST), &mi)) return;
    SetWindowPos(g_hwnd, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top,
        mi.rcMonitor.right - mi.rcMonitor.left, mi.rcMonitor.bottom - mi.rcMonitor.top,
        SWP_FRAMECHANGED | SWP_NOCOPYBITS);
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
    game_offsets();
    if (g_full) g_offX = g_offY = 0;   /* the back buffer has no border */
}
static void __cdecl my_paint(void)
{
    HDC hdc;
    if (!g_full || !entered) {
        game_paint();                  /* leaves a thin strip under the table */
        if ((hdc = GetDC(g_hwnd)) != 0) {
            RECT c;
            GetClientRect(g_hwnd, &c);
            c.top = g_offY + g_tableH;
            if (c.top < c.bottom) FillRect(hdc, &c, (HBRUSH)GetStockObject(BLACK_BRUSH));
            ReleaseDC(g_hwnd, hdc);
        }
        return;
    }
    game_draw_all();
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
    if (!g_full || !entered) return game_displaychange();
    cover_monitor();
    InvalidateRect(g_hwnd, 0, FALSE);
    return 0;
}
static DWORD WINAPI my_mouse(DWORD lp)   /* window position -> table position */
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

/* ---------- controls ----------
 * controls.c says which actions are held; here they become key messages using
 * the game's own key settings, exactly as its built-in joystick code does. */
#define game_pump      ((int  (__cdecl *)(void))0x4219e0)
#define game_joystick  ((void (__cdecl *)(void))0x401c00)
#define game_toggle    ((void (WINAPI *)(DWORD))0x40f6e0)   /* flips an option, ticks its menu item */
#define game_music_on  ((void (__cdecl *)(void))0x40ebf0)
#define game_music_off ((void (__cdecl *)(void))0x40ebc0)
#define CMD_MUSIC  202                 /* the game's own menu commands */

static int heldKey[ACT_KEYS];          /* key code we are holding down, or 0 */

static void run_command(int action)
{
    static const WORD menu[ACT_COUNT - ACT_KEYS] = { 402, 101, 403, CMD_MUSIC, 201, 105 };
    int id = menu[action - ACT_KEYS];
    if (id == CMD_MUSIC) {             /* the menu command would also pause */
        game_toggle(CMD_MUSIC);
        if (!g_music) game_music_off();
        else if (!g_paused) game_music_on();   /* otherwise resuming starts it */
    } else SendMessageA(g_hwnd, WM_COMMAND, id, 0);
}

static void poll_controls(void)
{
    static LARGE_INTEGER freq, last;
    static int before[ACT_COUNT], wasFront;
    LARGE_INTEGER now;
    int want[ACT_COUNT], i, front;

    if (!freq.QuadPart) QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&now);     /* the main loop spins: read every 2 ms */
    if ((now.QuadPart - last.QuadPart) * 500 < freq.QuadPart) return;
    last = now;

    front = g_active && GetForegroundWindow() == g_hwnd;
    controls_read(want, front);
    if (front && wasFront)             /* once per press; these work while paused */
        for (i = ACT_KEYS; i < ACT_COUNT; i++)
            if (want[i] && !before[i]) run_command(i);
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
        if (controls_uses_key(m->wParam, m->lParam)) return 0;
        for (i = 0; i < ACT_KEYS; i++)
            if (controls_moved(i) && (int)m->wParam == g_keys[i]) return 0;
    }
    return DispatchMessageA(m);
}
static LONG WINAPI crash_filter(EXCEPTION_POINTERS *e);
static int __cdecl my_pump(void)
{
    static int ready;
    int running;
    if (!ready) { ready = 1; SetUnhandledExceptionFilter(crash_filter); }
    running = game_pump();
    if (running) poll_controls();
    return running;
}
/* The old joystick option would read the same pad and fight over the buttons. */
static void __cdecl my_joystick(void)
{
    if (!controls_pad_present()) game_joystick();
}

/* ---------- music ----------
 * The game builds its MIDI stream headers in uncleared memory and sets only
 * some fields. The reserved ones, which belong to Windows and must start at
 * zero, hold leftovers of other data, so starting the music can crash.
 * Layout: lpData, length, recorded, user, flags, next, reserved, offset,
 * reserved[8]. */
typedef UINT (WINAPI *PrepareFn)(HANDLE, DWORD *, UINT);
static PrepareFn real_prepare;
static UINT WINAPI my_midiOutPrepareHeader(HANDLE h, DWORD *hdr, UINT size)
{
    if (hdr && size == 64 && !(hdr[4] & 2 /* MHDR_PREPARED */))
        memset(hdr + 4, 0, 12 * sizeof(DWORD));
    return real_prepare(h, hdr, size);
}

/* Called where switching the music option on would start playing. Ctrl+M and
 * the menu pause the game straight afterwards, so the original opened, filled,
 * reset and closed the MIDI stream in one go. Resuming starts it anyway. */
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
static void install(HINSTANCE self)
{
    static const BYTE enter[6] = { 0x81, 0xEC, 0xA4, 0, 0, 0 };
    static const struct { const char *name; void *to; } hook[] = {
        { "StretchDIBits", my_StretchDIBits }, { "FindWindowA", my_FindWindowA },
        { "DrawTextA", my_DrawTextA }, { "ReleaseDC", my_ReleaseDC },
        { "DispatchMessageA", my_DispatchMessageA },
        { "midiOutPrepareHeader", my_midiOutPrepareHeader } };
    enum { HOOKS = sizeof hook / sizeof *hook };
    BYTE *b = (BYTE *)GetModuleHandleA(0);
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(b + ((IMAGE_DOS_HEADER *)b)->e_lfanew);
    DWORD slot[HOOKS];
    int i;
    if ((DWORD)b != 0x400000) return;
    for (i = 0; i < (int)(sizeof games / sizeof *games); i++)
        if (nt->FileHeader.TimeDateStamp == games[i].stamp &&
            nt->OptionalHeader.AddressOfEntryPoint == games[i].entry) game = &games[i];
    if (!game) return;
    /* the code must be what we expect, and use the data addresses above */
    if (memcmp((void *)0x408440, enter, 6) || *(WORD *)0x408590 != 0x3D83 ||
        *(DWORD *)0x408592 != game->state + 0x10) return;
    if (!is_call(0x408399, 0x408280) || !is_call(0x4210d9, 0x408980) ||
        !is_call(0x421189, 0x4086e0) || !is_call(0x42164e, 0x408aa0) ||
        !is_call(0x42235d, 0x4219e0) || !is_call(0x42246a, 0x401c00) ||
        !is_call(0x40f75f, 0x40ebf0)) return;
    for (i = 0; i < HOOKS; i++)
        if (!(slot[i] = import_slot(hook[i].name))) return;
    controls_init(self);
    branch(0x408440, 0xE9, my_enter);
    branch(0x408590, 0xE9, my_leave);
    branch(0x408399, 0xE8, my_offsets);
    branch(0x4210d9, 0xE8, my_paint);
    branch(0x421189, 0xE8, my_displaychange);
    branch(0x42164e, 0xE8, my_mouse);
    branch(0x42235d, 0xE8, my_pump);
    branch(0x42246a, 0xE8, my_joystick);
    branch(0x40f75f, 0xE8, my_music_option);
    real_prepare = *(PrepareFn *)slot[HOOKS - 1];
    for (i = 0; i < HOOKS; i++) poke(slot[i], &hook[i].to, 4);
}
BOOL WINAPI DllMain(HINSTANCE h, DWORD why, LPVOID r)
{
    (void)r;
    if (why == DLL_PROCESS_ATTACH) { DisableThreadLibraryCalls(h); install(h); }
    return TRUE;
}
