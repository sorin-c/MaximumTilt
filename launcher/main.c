/* The MaximumTilt launcher window: pick a game, pick a table, play. A game that is
 * not installed yet shows how to add it instead.
 *
 * The pictures are the original selector's, read from the player's installed copy. */
#define COBJMACROS
#include "games.h"
#include "controls_window.h"
#include "pad.h"
#include <commctrl.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

#define ART_W 580                      /* the original background */
#define ART_H 388
#define TILE  120                      /* the original table pictures */
#define EDGE  3
#define TILE_Y 131

enum { ID_PLAY = 1, ID_TILE = 100, ID_GAME = 110, ID_ADD = 120, ID_CONTROLS, ID_FILE, ID_FOLDER, ID_CANCEL };
#define PAD_TIMER 2
#define WM_INSTALLED (WM_APP + 1)
#define WM_PLAYED    (WM_APP + 2)

static HWND win, tile[TABLES], tab[GAMES], play, add, controls, pickFile, pickFolder, cancel, bar;
static HFONT font, bold, big;
static HBITMAP art[GAMES], pic[GAMES][TABLES];          /* original size, 32-bit */
static HBITMAP back, tileBack[TABLES];                  /* scaled, for the current page */
static int game, chosen, hot = -1, installing, playing, inMenu;
static double zoom;                                     /* screen pixels per art pixel */
static int artW, artH, barH, dpi = 96;
static Job job;
static Found found;
static wchar_t picked[MAX_PATH];

static int px(int n) { return MulDiv(n, dpi, 96); }
static int any_table(int g) { int t; for (t = 0; t < TABLES; t++) if (table_installed(g, t)) return 1; return 0; }

/* Nothing left to add: all six tables, and the CD music */
static int have_everything(void)
{
    int g, t;
    for (g = 0; g < GAMES; g++) for (t = 0; t < TABLES; t++) if (!table_installed(g, t)) return 0;
    return music_installed() > 0;
}

/* ---------- pictures ---------- */
static HBITMAP new_bitmap(int w, int h, DWORD **bits)
{
    BITMAPINFO bi;
    memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
    return CreateDIBSection(0, &bi, DIB_RGB_COLORS, (void **)bits, 0, 0);
}
/* 8-bit uncompressed only. Some of these say they have 257 colours, which GDI refuses. */
static HBITMAP decode(const BYTE *b, DWORD size)
{
    BITMAPINFOHEADER h;
    DWORD colours, *out;
    LONGLONG at, stride;
    HBITMAP bmp;
    int x, y;
    if (size < sizeof h) return 0;
    memcpy(&h, b, sizeof h);
    colours = h.biClrUsed ? h.biClrUsed : 256;
    if (h.biSize < sizeof h || h.biSize > size || h.biBitCount != 8 || h.biCompression || colours > 1024 ||
        h.biWidth < 1 || h.biWidth > 4096 || h.biHeight < 1 || h.biHeight > 4096) return 0;
    at = (LONGLONG)h.biSize + colours * 4;
    stride = (h.biWidth + 3) & ~3;
    if (at + stride * h.biHeight > size || !(bmp = new_bitmap(h.biWidth, h.biHeight, &out))) return 0;
    for (y = 0; y < h.biHeight; y++)
        for (x = 0; x < h.biWidth; x++) {
            DWORD c = b[at + stride * (h.biHeight - 1 - y) + x], v = 0;
            if (c < colours) memcpy(&v, b + h.biSize + c * 4, 4);
            out[y * h.biWidth + x] = v & 0xffffff;
        }
    return bmp;
}
static HBITMAP load_picture(const wchar_t *path)
{
    Stream *s = stream_open(path);
    HBITMAP b = 0;
    BYTE *p;
    if (s && s->size > 14 && s->size < 4 << 20 && (p = malloc((size_t)s->size)) != 0) {
        if (stream_read(s, 0, p, (DWORD)s->size) && p[0] == 'B' && p[1] == 'M')
            b = decode(p + 14, (DWORD)s->size - 14);
        free(p);
    }
    stream_close(s);
    return b;
}
static HBITMAP load_background(const wchar_t *exe)
{
    HMODULE m = LoadLibraryExW(exe, 0, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    HRSRC r = m ? FindResourceW(m, L"BKGND_BMP", (LPCWSTR)RT_BITMAP) : 0;
    const BYTE *p = r ? LockResource(LoadResource(m, r)) : 0;
    HBITMAP b = p ? decode(p, SizeofResource(m, r)) : 0;
    if (m) FreeLibrary(m);
    return b;
}
static void load_art(void)
{
    wchar_t p[MAX_PATH], q[MAX_PATH * 2];
    int g, t;
    for (g = 0; g < GAMES; g++) {
        if (art[g]) DeleteObject(art[g]);
        game_path(g, p);
        _snwprintf(q, MAX_PATH * 2, L"%ls\\%ls", p, games[g].menu);
        art[g] = load_background(q);
        for (t = 0; t < TABLES; t++) {
            if (pic[g][t]) DeleteObject(pic[g][t]);
            table_path(g, t, p);
            _snwprintf(q, MAX_PATH * 2, L"%ls\\%ls", p, games[g].table[t].bmp);
            pic[g][t] = table_installed(g, t) ? load_picture(q) : 0;
        }
    }
}
/* Smooth scaling: GDI's own is blocky when enlarging. */
static HBITMAP scale(HBITMAP from, int w, int h)
{
    BITMAP b;
    DWORD *out;
    HBITMAP to;
    int x, y, k;
    if (!from || !GetObject(from, sizeof b, &b) || !(to = new_bitmap(w, h, &out))) return 0;
    GdiFlush();
    for (y = 0; y < h; y++) {
        int fy = (int)(((LONGLONG)(2 * y + 1) * b.bmHeight * 128) / h) - 128, y0, y1;
        if (fy < 0) fy = 0;
        y0 = fy >> 8; y1 = y0 + 1 < b.bmHeight ? y0 + 1 : y0; fy &= 255;
        for (x = 0; x < w; x++) {
            int fx = (int)(((LONGLONG)(2 * x + 1) * b.bmWidth * 128) / w) - 128, x0, x1;
            const BYTE *p[4];
            BYTE *o = (BYTE *)&out[y * w + x];
            if (fx < 0) fx = 0;
            x0 = fx >> 8; x1 = x0 + 1 < b.bmWidth ? x0 + 1 : x0; fx &= 255;
            p[0] = (BYTE *)b.bmBits + y0 * b.bmWidthBytes + x0 * 4;
            p[1] = (BYTE *)b.bmBits + y0 * b.bmWidthBytes + x1 * 4;
            p[2] = (BYTE *)b.bmBits + y1 * b.bmWidthBytes + x0 * 4;
            p[3] = (BYTE *)b.bmBits + y1 * b.bmWidthBytes + x1 * 4;
            for (k = 0; k < 3; k++)
                o[k] = ((p[0][k] * (256 - fx) + p[1][k] * fx) * (256 - fy) +
                        (p[2][k] * (256 - fx) + p[3][k] * fx) * fy) >> 16;
        }
    }
    return to;
}
static void draw_bitmap(HDC dc, HBITMAP b, int x, int y)
{
    BITMAP i;
    HDC m = CreateCompatibleDC(dc);
    HGDIOBJ old = SelectObject(m, b);
    GetObject(b, sizeof i, &i);
    BitBlt(dc, x, y, i.bmWidth, abs(i.bmHeight), m, 0, 0, SRCCOPY);
    SelectObject(m, old);
    DeleteDC(m);
}

/* ---------- layout ---------- */
static int page_ready(void) { return !installing && any_table(game); }

static void place(HWND h, int x, int y, int w, int hgt, int show)
{
    MoveWindow(h, x, y, w, hgt, TRUE);
    ShowWindow(h, show ? SW_SHOWNA : SW_HIDE);
}
static void layout(void)
{
    int t, g, y = artH + (barH - px(32)) / 2, x, ready = page_ready(), size = (int)((TILE + 2 * EDGE) * zoom + .5);
    HWND focus = GetFocus();
    if (ready && !table_installed(game, chosen))
        for (t = TABLES - 1; t >= 0; t--) if (table_installed(game, t)) chosen = t;
    if (back) DeleteObject(back);
    back = scale(ready ? art[game] : 0, artW, artH);
    for (t = 0; t < TABLES; t++) {
        int inner = size - 2 * (int)(EDGE * zoom + .5);
        if (tileBack[t]) DeleteObject(tileBack[t]);
        tileBack[t] = scale(pic[game][t], inner, inner);
        SetWindowTextW(tile[t], games[game].table[t].name);
        place(tile[t], (int)((52 + 175 * t) * zoom + .5), (int)((TILE_Y) * zoom + .5), size, size,
              ready && table_installed(game, t));
    }
    for (g = 0, x = px(12); g < GAMES; g++, x += px(98)) {
        SendMessageW(tab[g], BM_SETCHECK, g == game ? BST_CHECKED : BST_UNCHECKED, 0);
        SetWindowLongW(tab[g], GWL_STYLE, (GetWindowLongW(tab[g], GWL_STYLE) & ~WS_TABSTOP) | (g == game ? WS_TABSTOP : 0));
        place(tab[g], x, y, px(92), px(32), 1);
        EnableWindow(tab[g], !installing);
    }
    x = artW - px(12) - px(96);  place(play, x, y, px(96), px(32), 1);
    EnableWindow(play, ready);
    x -= px(8) + px(92);         place(controls, x, y, px(92), px(32), 1);
    EnableWindow(controls, ready);
    x -= px(8) + px(130);        place(add, x, y, px(130), px(32), !have_everything());
    EnableWindow(add, !installing);
    place(pickFile, artW / 2 - px(210), artH / 2 + px(20), px(204), px(36), !ready && !installing);
    place(pickFolder, artW / 2 + px(6), artH / 2 + px(20), px(204), px(36), !ready && !installing);
    place(bar, artW / 2 - px(210), artH / 2, px(420), px(18), installing);
    place(cancel, artW / 2 - px(60), artH / 2 + px(40), px(120), px(32), installing);
    if (!focus || !IsWindowVisible(focus) || !IsWindowEnabled(focus))
        SetFocus(ready ? tile[chosen] : installing ? cancel : pickFile);
    InvalidateRect(win, 0, TRUE);
}
static HFONT make_font(int points, int weight)
{
    return CreateFontW(-MulDiv(points, dpi, 72), 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, 0, 0,
                       CLEARTYPE_QUALITY, 0, L"Segoe UI");
}
static int window_dpi(void)
{
    typedef UINT (WINAPI *Fn)(HWND);
    Fn f = (Fn)(void *)GetProcAddress(GetModuleHandleA("user32"), "GetDpiForWindow");
    HDC dc;
    int n;
    if (f) return f(win);
    dc = GetDC(0); n = GetDeviceCaps(dc, LOGPIXELSX); ReleaseDC(0, dc);
    return n;
}
/* One and a half times the original at 100% scaling, less if the screen is small. */
static void resize(int centre)
{
    MONITORINFO m;
    RECT r = { 0, 0, 0, 0 };
    HWND all[] = { tile[0], tile[1], tile[2], tab[0], tab[1], play, add, controls, pickFile, pickFolder, cancel };
    HFONT old[3] = { font, bold, big };
    int i, w, h, frameW, frameH;
    dpi = window_dpi();
    font = make_font(10, FW_NORMAL); bold = make_font(10, FW_SEMIBOLD);
    big = make_font(20, FW_SEMIBOLD);
    for (i = 0; i < 11; i++) SendMessageW(all[i], WM_SETFONT, (WPARAM)(all[i] == play ? bold : font), TRUE);
    for (i = 0; i < 3; i++) if (old[i]) DeleteObject(old[i]);
    m.cbSize = sizeof m;
    GetMonitorInfoW(MonitorFromWindow(win, MONITOR_DEFAULTTONEAREST), &m);
    AdjustWindowRect(&r, GetWindowLongW(win, GWL_STYLE), FALSE);
    frameW = r.right - r.left; frameH = r.bottom - r.top;
    barH = px(56);
    zoom = 1.5 * dpi / 96;
    w = m.rcWork.right - m.rcWork.left - frameW - px(20);
    h = m.rcWork.bottom - m.rcWork.top - frameH - barH - px(20);
    if (zoom * ART_W > w) zoom = (double)w / ART_W;
    if (zoom * ART_H > h) zoom = (double)h / ART_H;
    if (zoom < 1) zoom = 1;
    artW = (int)(ART_W * zoom + .5); artH = (int)(ART_H * zoom + .5);
    w = artW + frameW; h = artH + barH + frameH;
    SetWindowPos(win, 0, (m.rcWork.left + m.rcWork.right - w) / 2, (m.rcWork.top + m.rcWork.bottom - h) / 2,
                 w, h, SWP_NOZORDER | SWP_NOACTIVATE | (centre ? 0 : SWP_NOMOVE));
    layout();
}

/* ---------- painting ---------- */
static void text(HDC dc, HFONT f, COLORREF c, int x, int y, int w, int h, UINT how, const wchar_t *s)
{
    RECT r = { x, y, x + w, y + h };
    SelectObject(dc, f);
    SetTextColor(dc, c);
    DrawTextW(dc, s, -1, &r, how | DT_NOPREFIX);
}
static void paint(HDC dc)
{
    RECT r = { 0, artH, artW, artH + barH };
    int x = px(12) + 2 * px(98) + px(8), w = artW - x - px(12) - px(96) - px(8) - px(92) - px(8) - px(130) - px(8);
    HFONT old = SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    FillRect(dc, &r, GetSysColorBrush(COLOR_3DFACE));
    if (back) draw_bitmap(dc, back, 0, 0);
    else {
        int y;
        for (y = 0; y < artH; y++) {   /* deep blue, darker towards the bottom */
            int k = 255 - 170 * y / artH;
            HBRUSH b = CreateSolidBrush(RGB(26 * k / 255, 30 * k / 255, 74 * k / 255));
            r.top = y; r.bottom = y + 1;
            FillRect(dc, &r, b);
            DeleteObject(b);
        }
    }
    if (page_ready()) {
        text(dc, bold, GetSysColor(COLOR_BTNTEXT), x, artH, w, barH, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS | DT_SINGLELINE,
             games[game].table[chosen].name);
    } else if (installing) {
        wchar_t s[160];
        EnterCriticalSection(&job.lock);
        wcscpy(s, job.step);
        LeaveCriticalSection(&job.lock);
        text(dc, big, RGB(255, 255, 255), 0, artH / 2 - px(90), artW, px(40), DT_CENTER | DT_SINGLELINE, L"Installing");
        text(dc, font, RGB(215, 220, 245), px(20), artH / 2 - px(34), artW - px(40), px(24),
             DT_CENTER | DT_SINGLELINE | DT_PATH_ELLIPSIS, s);
    } else {
        wchar_t s[80];
        _snwprintf(s, 80, L"Add %ls", games[game].name);
        text(dc, big, RGB(255, 255, 255), 0, artH / 2 - px(110), artW, px(40), DT_CENTER | DT_SINGLELINE, s);
        text(dc, font, RGB(215, 220, 245), px(60), artH / 2 - px(62), artW - px(120), px(70), DT_CENTER | DT_WORDBREAK,
             L"Choose your copy of the game: a zip, a CD image (.iso, .img, .bin, .cue), the CD itself or a folder.\n"
             L"You can also drop it on this window. You only need the games you want to play.");
    }
    SelectObject(dc, old);
}
static void paint_tile(const DRAWITEMSTRUCT *d)
{
    int t = d->CtlID - ID_TILE, edge = (int)(EDGE * zoom + .5), w = d->rcItem.right;
    HBRUSH b = CreateSolidBrush(t == chosen ? RGB(255, 208, 48) : t == hot ? RGB(230, 230, 230) : RGB(0, 0, 0));
    FillRect(d->hDC, &d->rcItem, b);
    DeleteObject(b);
    if (tileBack[t]) draw_bitmap(d->hDC, tileBack[t], edge, edge);
    else {
        RECT r = { edge, edge, w - edge, w - edge };
        FillRect(d->hDC, &r, GetStockObject(BLACK_BRUSH));
        SetBkMode(d->hDC, TRANSPARENT);
        text(d->hDC, bold, RGB(255, 255, 255), edge, w / 2 - px(10), w - 2 * edge, px(24), DT_CENTER, games[game].table[t].name);
    }
}

/* ---------- installing ---------- */
static DWORD WINAPI install_thread(void *unused)
{
    int ok = install_from(&job, picked, &found);
    (void)unused;
    PostMessageW(win, WM_INSTALLED, ok, 0);
    return 0;
}
static void start_install(const wchar_t *path)
{
    HANDLE h;
    if (installing || playing) return;
    lstrcpynW(picked, path, MAX_PATH);
    job.cancel = 0; job.permille = 0; job.fatal = 0; job.error[0] = 0;
    installing = 1;
    layout();
    SetTimer(win, 1, 100, 0);
    if ((h = CreateThread(0, 0, install_thread, 0, 0, 0)) != 0) CloseHandle(h);
    else PostMessageW(win, WM_INSTALLED, 0, 0);
}
static void installed(int ok)
{
    int g, had = any_table(game), problem = job.fatal && !job.cancel;
    wchar_t s[900] = L"";
    KillTimer(win, 1);
    installing = 0;
    load_art();
    for (g = GAMES - 1; g >= 0; g--) if (found.tables[g] && !(had && found.tables[game])) { game = g; chosen = 0; }
    layout();
    if (job.cancel) return;
    if (!ok || problem) { MessageBoxW(win, job.error[0] ? job.error : L"The installation could not be started.", L"Maximum Tilt!", MB_ICONWARNING); return; }
    if (found.tables[1] && !found.music && !music_installed())
        wcscat(s, L"Full Tilt! 2 is installed, but this copy doesn't include the CD music, so the tables "
                  L"will use their simpler MIDI music.\n\nTo add it, choose a CD image that has a .cue file.\n\n");
    for (g = 0; g < GAMES; g++)
        if (found.tables[g] && found.tables[g] != 7) {
            wcscat(s, games[g].name);
            wcscat(s, L": not all three tables were in this copy.\n\n");
        }
    if (found.strange)
        wcscat(s, L"This is a different version from the ones Maximum Tilt! was made for. The tables were "
                  L"installed, but full screen, controls and other fixes may not work in them.\n\n");
    if (s[0]) MessageBoxW(win, s, L"Maximum Tilt!", MB_ICONINFORMATION);
}
static void choose(int folder)
{
    static const COMDLG_FILTERSPEC types[] = {
        { L"Zips and CD images", L"*.zip;*.iso;*.img;*.bin;*.cue" }, { L"All files", L"*.*" } };
    IFileOpenDialog *d;
    IShellItem *item;
    wchar_t *path, p[MAX_PATH] = L"";
    DWORD o;
    if (FAILED(CoCreateInstance(&CLSID_FileOpenDialog, 0, CLSCTX_INPROC_SERVER, &IID_IFileOpenDialog, (void **)&d))) return;
    IFileOpenDialog_GetOptions(d, &o);
    IFileOpenDialog_SetOptions(d, o | FOS_FORCEFILESYSTEM | (folder ? FOS_PICKFOLDERS : FOS_FILEMUSTEXIST));
    if (!folder) IFileOpenDialog_SetFileTypes(d, 2, types);
    IFileOpenDialog_SetTitle(d, folder ? L"Choose the folder or CD with the game" : L"Choose your copy of the game");
    if (SUCCEEDED(IFileOpenDialog_Show(d, win)) && SUCCEEDED(IFileOpenDialog_GetResult(d, &item))) {
        if (SUCCEEDED(IShellItem_GetDisplayName(item, SIGDN_FILESYSPATH, &path))) {
            if (wcslen(path) < MAX_PATH) wcscpy(p, path);
            CoTaskMemFree(path);
        }
        IShellItem_Release(item);
    }
    IFileOpenDialog_Release(d);
    if (p[0]) start_install(p);
}
static void add_menu(void)
{
    HMENU m = CreatePopupMenu();
    RECT r;
    AppendMenuW(m, 0, ID_FILE, L"Zip or CD image...");
    AppendMenuW(m, 0, ID_FOLDER, L"Folder or CD...");
    GetWindowRect(add, &r);
    inMenu = 1;
    TrackPopupMenu(m, TPM_BOTTOMALIGN, r.left, r.top, 0, win, 0);
    inMenu = 0;
    DestroyMenu(m);
}

/* ---------- playing ---------- */
static DWORD WINAPI wait_thread(void *process)
{
    DWORD code = 0;
    WaitForSingleObject(process, INFINITE);
    GetExitCodeProcess(process, &code);
    CloseHandle(process);
    PostMessageW(win, WM_PLAYED, code, 0);
    return 0;
}
/* The tables only understand plain (ANSI) paths; short names get round that. */
static void plain_path(wchar_t *p)
{
    wchar_t s[MAX_PATH];
    BOOL lost = FALSE;
    DWORD n;
    WideCharToMultiByte(CP_ACP, WC_NO_BEST_FIT_CHARS, p, -1, 0, 0, 0, &lost);
    if (lost && (n = GetShortPathNameW(p, s, MAX_PATH)) != 0 && n < MAX_PATH) wcscpy(p, s);
}
static void start_table(void)
{
    wchar_t dir[MAX_PATH], exe[MAX_PATH * 2], line[MAX_PATH * 2 + 4], s[600], why[256] = L"";
    STARTUPINFOW si = { sizeof si };
    PROCESS_INFORMATION pi;
    HANDLE h;
    if (!page_ready() || playing || !table_installed(game, chosen)) return;
    if (!prepare_table(game, chosen)) {
        MessageBoxW(win, L"Maximum Tilt! could not update its files in the table's folder.\n\n"
                         L"If the table is already running, close it and try again.", L"Maximum Tilt!", MB_ICONWARNING);
        return;
    }
    table_path(game, chosen, dir);
    plain_path(dir);
    _snwprintf(exe, MAX_PATH * 2, L"%ls\\%ls.EXE", dir, games[game].table[chosen].exe);
    _snwprintf(line, MAX_PATH * 2 + 4, L"\"%ls\"", exe);
    if (!CreateProcessW(exe, line, 0, 0, FALSE, 0, 0, dir, &si, &pi)) {
        FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, 0, GetLastError(), 0, why, 256, 0);
        _snwprintf(s, 600, L"%ls could not be started.\n\n%ls", games[game].table[chosen].name, why);
        s[599] = 0;
        MessageBoxW(win, s, L"Maximum Tilt!", MB_ICONWARNING);
        return;
    }
    CloseHandle(pi.hThread);
    SetEnvironmentVariableW(L"MAXIMUMTILT_FULL", 0);
    playing = 1;
    AllowSetForegroundWindow(pi.dwProcessId);
    if ((h = CreateThread(0, 0, wait_thread, pi.hProcess, 0, 0)) != 0) { CloseHandle(h); ShowWindow(win, SW_HIDE); }
    else { CloseHandle(pi.hProcess); playing = 0; }
}

/* A table was chosen in another table's menu, which says so through its exit code
 * (my_ExitProcess in src/maximumtilt.c): 0x4d54, full screen, table. */
static int start_next(DWORD code)
{
    static const BYTE order[][2] = { { 0, 0 }, { 0, 2 }, { 0, 1 }, { 1, 1 }, { 1, 2 }, { 1, 0 } };
    int t = code & 255;
    if (code >> 16 != 0x4d54 || t >= (int)(sizeof order / sizeof *order) ||
        !table_installed(order[t][0], order[t][1])) return 0;
    if (game != order[t][0]) { game = order[t][0]; layout(); }
    chosen = order[t][1];
    SetEnvironmentVariableW(L"MAXIMUMTILT_FULL", code >> 8 & 255 ? L"1" : L"0");
    start_table();
    return playing;
}

/* ---------- window ---------- */
static void select_table(int t)
{
    int i;
    chosen = t;
    for (i = 0; i < TABLES; i++) InvalidateRect(tile[i], 0, FALSE);    /* the window's own repaint skips them */
    SetFocus(tile[t]);
    InvalidateRect(win, 0, FALSE);
}
static void step_table(int by)         /* through the tables of both games */
{
    int k = game * TABLES + chosen, all = GAMES * TABLES;
    do k = (k + by + all) % all; while (!table_installed(k / TABLES, k % TABLES));
    chosen = k % TABLES;
    if (game != k / TABLES) { game = k / TABLES; layout(); }
    select_table(chosen);
}
static void other_game(void)
{
    if (!any_table(!game)) return;
    game = !game;
    layout();
    select_table(chosen);
}
/* The gamepad works while this window is in front. After anything else, such as a
 * table, it must be let go first, so that one press never does two things. */
static void read_gamepad(void)
{
    static int ready;
    static DWORD held, next;
    DWORD down, right, way, now = GetTickCount();
    if (playing || inMenu || !page_ready() || GetForegroundWindow() != win) { ready = 0; return; }
    read_pads(&down, &right);
    if (!ready) {
        if (down | right) return;
        ready = 1; held = 0;
    }
    right |= down;
    way = right & (PAD_SLEFT | PAD_LEFT) ? PAD_LEFT : right & (PAD_SRIGHT | PAD_RIGHT) ? PAD_RIGHT
        : right & (PAD_SUP | PAD_UP) ? PAD_UP : right & (PAD_SDOWN | PAD_DOWN) ? PAD_DOWN : 0;
    down = way | (down & (PAD_A | PAD_START));
    if (down & ~held & (PAD_A | PAD_START)) { ready = 0; start_table(); return; }
    if (way && (way != (held & 15) || (int)(now - next) >= 0)) {       /* repeats while held */
        next = now + (way != (held & 15) ? 450 : 220);
        if (way == PAD_LEFT) step_table(-1);
        else if (way == PAD_RIGHT) step_table(1);
        else if (!(held & 15)) other_game();
    }
    held = down;
}
static HWND child(const wchar_t *class, const wchar_t *label, DWORD style, int id)
{
    return CreateWindowExW(0, class, label, WS_CHILD | style, 0, 0, 0, 0, win, (HMENU)(INT_PTR)id, GetModuleHandleW(0), 0);
}
static LRESULT CALLBACK tile_proc(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR ref)
{
    if (m == WM_MOUSEMOVE && hot != (int)id) {
        TRACKMOUSEEVENT e = { sizeof e, TME_LEAVE, h, 0 };
        hot = (int)id;
        TrackMouseEvent(&e);
        InvalidateRect(h, 0, FALSE);
    } else if (m == WM_MOUSELEAVE) {
        hot = -1;
        InvalidateRect(h, 0, FALSE);
    } else if (m == WM_SETCURSOR) {
        SetCursor(LoadCursorW(0, (LPCWSTR)IDC_HAND));
        return TRUE;
    }
    (void)ref;
    return DefSubclassProc(h, m, w, l);
}
static void create_children(void)
{
    int i;
    for (i = 0; i < TABLES; i++) {
        tile[i] = child(L"BUTTON", L"", BS_OWNERDRAW | WS_TABSTOP, ID_TILE + i);
        SetWindowSubclass(tile[i], tile_proc, i, 0);
    }
    for (i = 0; i < GAMES; i++)
        tab[i] = child(L"BUTTON", games[i].name, BS_RADIOBUTTON | BS_PUSHLIKE | (i ? 0 : WS_GROUP), ID_GAME + i);
    add = child(L"BUTTON", L"Add game files...", WS_TABSTOP | WS_GROUP, ID_ADD);
    controls = child(L"BUTTON", L"Controls...", WS_TABSTOP, ID_CONTROLS);
    play = child(L"BUTTON", L"Play", WS_TABSTOP | BS_DEFPUSHBUTTON, ID_PLAY);
    pickFile = child(L"BUTTON", L"Choose zip or CD image...", WS_TABSTOP, ID_FILE);
    pickFolder = child(L"BUTTON", L"Choose folder or CD...", WS_TABSTOP, ID_FOLDER);
    cancel = child(L"BUTTON", L"Cancel", WS_TABSTOP, ID_CANCEL);
    bar = child(PROGRESS_CLASSW, L"", 0, 0);
    SendMessageW(bar, PBM_SETRANGE32, 0, 1000);
}
/* One set of controls for all the tables; what the current game has is shown. */
static void open_controls(void)
{
    wchar_t p[GAMES][MAX_PATH];
    int g, n = 1;
    settings_path(game, p[0]);
    for (g = 0; g < GAMES; g++) if (g != game && any_table(g)) settings_path(g, p[n++]);
    controls_window(win, p, n);
    SetFocus(tile[chosen]);
}
static void command(int id, int code)
{
    if (id >= ID_TILE && id < ID_TILE + TABLES) {
        if (code == BN_CLICKED || code == BN_DOUBLECLICKED) select_table(id - ID_TILE);
        if (code == BN_DOUBLECLICKED) start_table();
    } else if (id >= ID_GAME && id < ID_GAME + GAMES) {
        if (code != BN_CLICKED || game == id - ID_GAME) return;
        game = id - ID_GAME; chosen = 0;
        layout();
    } else switch (id) {
    case ID_PLAY: start_table(); break;
    case ID_ADD: add_menu(); break;
    case ID_FILE: choose(0); break;
    case ID_FOLDER: choose(1); break;
    case ID_CANCEL: if (installing) { job.cancel = 1; EnableWindow(cancel, FALSE); } break;
    case ID_CONTROLS: open_controls(); break;
    }
}
static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case WM_CREATE:
        win = h;
        create_children();
        DragAcceptFiles(h, TRUE);
        return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps), mem = CreateCompatibleDC(dc);
        HBITMAP b = CreateCompatibleBitmap(dc, artW, artH + barH);
        HGDIOBJ old = SelectObject(mem, b);
        paint(mem);
        BitBlt(dc, 0, 0, artW, artH + barH, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old);
        DeleteObject(b); DeleteDC(mem);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_DRAWITEM: paint_tile((DRAWITEMSTRUCT *)l); return TRUE;
    case WM_COMMAND: command(LOWORD(w), HIWORD(w)); return 0;
    case WM_DROPFILES: {
        wchar_t p[MAX_PATH];
        if (DragQueryFileW((HDROP)w, 0, p, MAX_PATH)) { SetForegroundWindow(h); start_install(p); }
        DragFinish((HDROP)w);
        return 0;
    }
    case WM_TIMER: {
        RECT r = { 0, artH / 2 - px(36), artW, artH / 2 - px(8) };
        if (w == PAD_TIMER) { read_gamepad(); return 0; }
        SendMessageW(bar, PBM_SETPOS, job.permille, 0);
        InvalidateRect(h, &r, FALSE);
        return 0;
    }
    case WM_INSTALLED:
        EnableWindow(cancel, TRUE);
        installed((int)w);
        return 0;
    case WM_PLAYED:
        playing = 0;
        if (start_next((DWORD)w)) return 0;
        ShowWindow(h, SW_SHOW);
        SetForegroundWindow(h);
        SetFocus(tile[chosen]);
        return 0;
    case WM_DPICHANGED: {
        RECT *r = (RECT *)l;
        SetWindowPos(h, 0, r->left, r->top, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        resize(0);
        return 0;
    }
    case WM_CLOSE:
        if (installing) {
            job.cancel = 1;            /* leave once the copying has stopped tidily */
            while (installing) {
                MSG q;
                if (!GetMessageW(&q, 0, 0, 0)) break;
                if (q.message == WM_INSTALLED) installing = 0; else DispatchMessageW(&q);
            }
        }
        DestroyWindow(h);
        return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
static int keys(MSG *m)                /* arrows move between tables, Enter plays */
{
    int t, on = m->hwnd == win;
    if (m->message != WM_KEYDOWN || !page_ready()) return 0;
    for (t = 0; t < TABLES; t++) on |= m->hwnd == tile[t];
    if (!on) return 0;
    if (m->wParam == VK_LEFT) step_table(-1);
    else if (m->wParam == VK_RIGHT) step_table(1);
    else if (m->wParam == VK_UP || m->wParam == VK_DOWN) other_game();
    else if (m->wParam == VK_RETURN) start_table();
    else return 0;
    return 1;
}
/* MaximumTilt.exe /install <file or folder> installs without a window; the exit code is 0 if it worked. */
static int quiet_install(const wchar_t *path)
{
    wchar_t s[700];
    char u[2000];
    DWORD n;
    int ok = install_from(&job, path, &found);
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    if (ok) _snwprintf(s, 700, L"Installed: Full Tilt! tables %d, Full Tilt! 2 tables %d, music tracks %d\n%ls\n",
                       found.tables[0], found.tables[1], found.music, job.error);
    else _snwprintf(s, 700, L"%ls\n", job.error);
    s[699] = 0;
    n = WideCharToMultiByte(CP_UTF8, 0, s, -1, u, sizeof u, 0, 0);
    if (out && n) WriteFile(out, u, n - 1, &n, 0);
    return ok && !job.fatal ? 0 : 1;
}
int WINAPI wWinMain(HINSTANCE self, HINSTANCE unused, wchar_t *line, int show)
{
    INITCOMMONCONTROLSEX cc = { sizeof cc, ICC_STANDARD_CLASSES | ICC_PROGRESS_CLASS };
    WNDCLASSW wc = { 0 };
    MSG m;
    wchar_t **arg;
    int n;
    (void)unused; (void)line;
    InitializeCriticalSection(&job.lock);
    games_init();
    arg = CommandLineToArgvW(GetCommandLineW(), &n);
    if (arg && n == 3 && !_wcsicmp(arg[1], L"/install")) return quiet_install(arg[2]);
    CoInitializeEx(0, COINIT_APARTMENTTHREADED);
    InitCommonControlsEx(&cc);
    wc.lpfnWndProc = proc; wc.hInstance = self; wc.lpszClassName = L"MaximumTiltLauncher";
    wc.hCursor = LoadCursorW(0, (LPCWSTR)IDC_ARROW);
    wc.hIcon = LoadIconW(self, MAKEINTRESOURCEW(1));
    RegisterClassW(&wc);
    if (!CreateWindowExW(0, wc.lpszClassName, L"Maximum Tilt!",
                         WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN,
                         CW_USEDEFAULT, CW_USEDEFAULT, 100, 100, 0, 0, self, 0)) return 1;
    /* Bring every table up to date, also for playing without the launcher. One that is
     * running can't be changed now, but starting it from here tries again. */
    for (n = 0; n < GAMES * TABLES; n++)
        if (table_installed(n / TABLES, n % TABLES)) prepare_table(n / TABLES, n % TABLES);
    game = !any_table(0) && any_table(1);
    load_art();
    resize(1);
    SetTimer(win, PAD_TIMER, 30, 0);
    SetEnvironmentVariableW(L"MAXIMUMTILT_LAUNCHER", L"1");   /* tells the tables that we wait for them */
    ShowWindow(win, show);
    SetFocus(page_ready() ? tile[chosen] : pickFile);
    while (GetMessageW(&m, 0, 0, 0) > 0)
        if (!keys(&m) && !IsDialogMessageW(win, &m)) { TranslateMessage(&m); DispatchMessageW(&m); }
    return 0;
}
