/* MaximumTilt: Windows 11 fixes for the Full Tilt! and Full Tilt! 2 pinball
 * tables (the 32-bit Windows 95 versions).
 *
 * Built as DSOUND.dll and placed beside the table's EXE. The game imports only
 * DirectSoundCreate from DSOUND; every DirectSound export is passed on to the
 * real system DLL. On load it patches the game IN MEMORY (never on disk):
 *   - full screen is a borderless window covering the current monitor, with no
 *     display mode change;
 *   - the table is drawn into a back buffer and put on the screen from there, as
 *     large as it fits or larger, with the scores beside it (see view.c);
 *   - the window is centred instead of starting half off the left edge;
 *   - MIDI music plays from a thread of its own, so that switching it does not
 *     hold up the game (see midi.c);
 *   - Full Tilt! 2's CD music plays from files (see cdmusic.c);
 *   - switching the music does not pause the game;
 *   - keyboard and XInput gamepad controls come from MaximumTilt.ini
 *     (see controls.c);
 *   - the table opens at once, without the logo video;
 *   - Esc or Start opens a menu over the table, which also shows the high scores
 *     and asks for the name of a new one (see menu.c).
 * If the EXE is not one of the builds listed below, nothing is patched.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string.h>
#include <math.h>
#include <stdlib.h>
#include "cdmusic.h"
#include "controls.h"
#include "menu.h"
#include "midi.h"
#include "paint.h"
#include "settings.h"
#include "view.h"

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
    int   flippers;                    /* halfway between the tips of the lower two, 1024ths of the picture */
    /* Full Tilt! 1: the pointers to the table and to its text boxes. Full Tilt! 2: its
     * list of text boxes, and the functions that take one off the picture and put it on. */
    DWORD box[3];
    /* functions */
    DWORD enter, leave, offsets, paint, displaychange, mouse;
    DWORD draw_all, pump, joystick, toggle, music_on, music_off;
    /* where they are called; offsets has a second caller in Full Tilt! 2 */
    DWORD at_offsets, at_offsets2, at_paint, at_displaychange;
    DWORD at_mouse, at_pump, at_joystick, at_music_on;
    /* the balls: draws all of them, draws one, and works out where one goes; the last two
     * with the only place that calls them for this */
    DWORD balls, ball, at_ball, place, at_place;
} Game;
#define FT1_CODE \
      0x408440, 0x408590, 0x408280, 0x408980, 0x4086e0, 0x408aa0, \
      0x41d120, 0x4219e0, 0x401c00, 0x40f6e0, 0x40ebf0, 0x40ebc0, \
      0x408399, 0, 0x4210d9, 0x421189, \
      0x42164e, 0x42235d, 0x42246a, 0x40f75f, \
      0x41c540, 0x4227e0, 0x41c656, 0x41c1a0, 0x402b59
static const Game games[] = {
    { "Space Cadet", 0x314bd270, 0x2b893, 0,
      0x432008, 0x432030, 0x432900, 0x432f54, 0x432f24,
      0x433540, 0x43622c, 0x436234, 0x432810, 0x437750, 0x437778, 0x432818, 0x43776c,
      311, { 0x43721c, 0x438b24, 0x438b44 },
      FT1_CODE },
    { "Dragon's Keep", 0x314bd33c, 0x2d083, 0,
      0x434008, 0x434030, 0x434900, 0x434f74, 0x434f44,
      0x435560, 0x43822c, 0x438234, 0x434810, 0x439750, 0x439778, 0x434818, 0x43976c,
      271, { 0x43921c, 0x439d1c, 0 },
      FT1_CODE },
    { "Skulduggery", 0x314bd2e6, 0x2e8c3, 0,
      0x435008, 0x435030, 0x435900, 0x435fe4, 0x435fb4,
      0x4365d0, 0x43922c, 0x439234, 0x435810, 0x43a750, 0x43a778, 0x435818, 0x43a76c,
      305, { 0x43a21c, 0x43ad3c, 0 },
      FT1_CODE },
    { "Alien Daze", 0xa2092159, 0x1000, 1,
      0x447654, 0x447624, 0x4488d8, 0x448570, 0x448544,
      0x44765c, 0x43d64c, 0x43d654, 0x448740, 0x440b18, 0x440b44, 0x448748, 0x440b38,
      511, { 0x447020, 0x40278c, 0x402644 },
      0x40be84, 0x40bfac, 0x40bd04, 0x40c338, 0x40c0dc, 0x40c45c,
      0x426d30, 0x42b274, 0x40db0c, 0x4155fc, 0x4034f0, 0x4034d0,
      0x40bdfb, 0x426869, 0x42aab2, 0x42aac3,
      0x42adff, 0x42bc8a, 0x42bda0, 0x4156c4,
      0x42607c, 0x42c158, 0x426172, 0x426c28, 0x405851 },
    { "Captain Hero", 0x9f1a2159, 0x1000, 1,
      0x44a39c, 0x44a36c, 0x44b620, 0x44b2b8, 0x44b28c,
      0x44a3a4, 0x444934, 0x44493c, 0x44b488, 0x447e08, 0x447e34, 0x44b490, 0x447e28,
      511, { 0x449d68, 0x40bd10, 0x40bbc8 },
      0x414238, 0x414360, 0x4140b8, 0x4146ec, 0x414490, 0x414810,
      0x42f0c8, 0x43360c, 0x415ec0, 0x41d9b0, 0x40ca74, 0x40ca54,
      0x4141af, 0x42ec01, 0x432e4a, 0x432e5b,
      0x433197, 0x434022, 0x434138, 0x41da78,
      0x42e414, 0x4344f0, 0x42e50a, 0x42efc0, 0x40edd5 },
    { "Mad Scientist", 0x9d092159, 0x1000, 1,
      0x4493dc, 0x4493ac, 0x44a660, 0x44a2f8, 0x44a2cc,
      0x4493e4, 0x43e64c, 0x43e654, 0x44a4c8, 0x441a70, 0x441a9c, 0x44a4d0, 0x441a90,
      511, { 0x448da8, 0x4032a8, 0x403160 },
      0x40bef8, 0x40c020, 0x40bd78, 0x40c3ac, 0x40c150, 0x40c4d0,
      0x426e04, 0x42b364, 0x40db80, 0x4156c0, 0x40401c, 0x403ffc,
      0x40be6f, 0x42693d, 0x42aba2, 0x42abb3,
      0x42aeef, 0x42bd7a, 0x42be90, 0x415788,
      0x426150, 0x42c248, 0x426246, 0x426cfc, 0x4063ad },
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
#define g_mode     G(int,  game->noinput - 8)      /* 1: a game is being played */
#define g_paused   G(int,  game->paused)
#define g_active   G(int,  game->active)
#define g_nomovie  G(int,  game->nomovie)

/* calling the game's own functions; all but toggle and mouse take nothing */
#define CALL(f)    (((int (__cdecl *)(void))game->f)())

typedef struct { HDC dc; HBITMAP bmp, old; DWORD *px; int w, h; } Surf;
static Surf src;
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

static int covered(int *w, int *h)      /* the size of the screen, which the window covers */
{
    RECT wr;
    if (!g_full || !entered || IsIconic(g_hwnd)) return 0;
    GetWindowRect(g_hwnd, &wr);
    *w = wr.right - wr.left; *h = wr.bottom - wr.top;
    return *w > 1 && *h > 1;
}
static RECT game_box(DWORD at)
{
    int *v = (int *)at;
    RECT r = { v[0], v[1], v[0] + v[2], v[1] + v[3] }, all = { 0, 0, src.w, src.h };
    IntersectRect(&r, &r, &all);
    return r;
}
static int players(void)
{
    int i;
    for (i = 0; i < 4; i++) if (game_checked(CMD_PLAYERS_1 + i)) return i + 1;
    return 1;
}
/* What view.c has to know about the picture, which must be complete. */
static void measure(void)
{
    Table t;
    memset(&t, 0, sizeof t);
    t.px = src.px; t.w = src.w; t.h = src.h; t.first = !game->second; t.players = players();
    t.flippers = game->flippers * src.w / 1024.0;
    if (t.first) {
        DWORD table = G(DWORD, game->box[0]), upper = G(DWORD, game->box[1]);
        DWORD lower = game->box[2] ? G(DWORD, game->box[2]) : 0;
        if (!table || !upper || !G(DWORD, table + 0x4a) || !G(DWORD, table + 0x52)) return;
        t.score = game_box(G(DWORD, table + 0x4a) + 0xc);
        t.player = game_box(G(DWORD, table + 0x52) + 0xc);
        t.upper = game_box(upper + 0x42);
        if (lower) t.lower = game_box(lower + 0x42);
    }
    view_measure(&t);
}
/* Make the back buffer match the table and the view match the window. */
static int prepare(void)
{
    static int lastW, lastH;
    int w, h, tw = g_tableW, th = g_tableH;
    if (tw < 2 || th < 2 || !covered(&w, &h)) return 0;
    if (src.w != tw || src.h != th) { view_free(); if (!surf_make(&src, tw, th)) return 0; lastW = 0; }
    if (!view_measured()) lastW = 0;   /* my_paint does it */
    else if (w != lastW || h != lastH) {
        if (!view_layout(w, h)) return 0;
        lastW = w; lastH = h;
    }
    return 1;
}

/* Where the window's corner is from the point that its drawing starts at. */
static POINT corner(void)
{
    POINT o = { 0, 0 };
    RECT wr;
    ClientToScreen(g_hwnd, &o); GetWindowRect(g_hwnd, &wr);
    o.x = wr.left - o.x; o.y = wr.top - o.y;   /* non-zero y while the menu is shown */
    return o;
}
/* The game draws as often as it can, thousands of times a second. What can be seen of that
 * is one picture for each time that the screen is refreshed. */
static int frames, refresh = 60;       /* seen since show_rate last looked */
static void count_frame(void)
{
    static LONGLONG before;
    LARGE_INTEGER now, freq;
    QueryPerformanceFrequency(&freq); QueryPerformanceCounter(&now);
    now.QuadPart = now.QuadPart / 1000 * refresh / (freq.QuadPart / 1000);
    if (now.QuadPart != before) { before = now.QuadPart; frames++; }
}
static void present(HDC hdc)
{
    POINT o = corner();
    if (view_waiting()) view_show(hdc, o.x, o.y, 0);
}

/* Full Tilt! 2 writes its texts on the picture. In full screen they are moved out of it,
 * far to the right, so that view.c can put them where there is room. */
enum { TEXT_BOXES = 20, BOX_SIZE = 0x3a, ASIDE = 0x1000 };
typedef struct { int x, y, w, h, justify; DWORD picture; } TextBox;
typedef struct { int none; BYTE *bits; DWORD bits2; int w, h, stride; } GamePicture;
static void move_texts(int aside)
{
    int i;
    if (!game->second) return;
    for (i = 0; i < TEXT_BOXES; i++) {
        DWORD at = game->box[0] + i * BOX_SIZE;
        TextBox *b = (TextBox *)at;
        int by = aside ? ASIDE : -ASIDE;
        if (b->w <= 0 || (b->x >= ASIDE) == aside) continue;
        b->x += by;
        if (!b->picture) continue;
        ((void (__cdecl *)(DWORD))game->box[1])(at + 0x18);
        G(int, b->picture + 0x1d) += by;
        ((void (__cdecl *)(DWORD, DWORD, int, int))game->box[2])(at + 0x18, b->picture, 0, 1);
    }
    ((void (__cdecl *)(void))(game->draw_all - 0x970))();  /* brings the picture up to date, even while paused */
}
static void read_texts(void)
{
    static DWORD *made[TEXT_BOXES], last;
    static int room[TEXT_BOXES];
    Text t[TEXT_BOXES];
    PALETTEENTRY color[256];
    DWORD sum = 2166136261u;
    int i, x, y, n = 0;
    if (!game->second || !view_measured() || !g_palette) return;
    memset(color, 0, sizeof color);
    GetPaletteEntries(g_palette, 0, 256, color);
    for (i = 0; i < TEXT_BOXES; i++) {
        TextBox *b = (TextBox *)(game->box[0] + i * BOX_SIZE);
        GamePicture *p = (GamePicture *)b->picture;
        if (b->w <= 0 || b->x < ASIDE || !p || p->w < 2 || p->h < 2 || p->w > 1024 || p->h > 256) continue;
        if (room[i] < p->w * p->h) {
            DWORD *m = realloc(made[i], p->w * p->h * 4);
            if (!m) continue;
            made[i] = m; room[i] = p->w * p->h;
        }
        t[n].x = G(int, b->picture + 0x1d) - ASIDE; t[n].y = G(int, b->picture + 0x21);
        t[n].w = p->w; t[n].h = p->h; t[n].px = made[i];
        sum = ((sum ^ i) * 16777619 ^ t[n].x) * 16777619 ^ t[n].y;
        sum = (sum * 16777619 ^ p->w) * 16777619 ^ p->h;
        for (y = 0; y < p->h; y++) {   /* stored bottom up; 0 is empty */
            const BYTE *from = p->bits + (p->h - 1 - y) * p->stride;
            for (x = 0; x < p->w; x++) {
                const PALETTEENTRY *c = &color[from[x]];
                DWORD v = from[x] ? 0xff000000 | c->peRed << 16 | c->peGreen << 8 | c->peBlue : 0;
                made[i][y * p->w + x] = v;
                sum = (sum ^ v) * 16777619;
            }
        }
        n++;
    }
    if (sum == last && n == view_text_count()) return;
    last = sum;
    view_texts(t, n);
}

/* ---------- the balls ----------
 * The games draw a ball at whole dots of their picture, which looks jerky once the picture
 * is enlarged. In full screen they do not draw it at all: view.c does, at the exact place.
 * (Taken over from the mobile version.) */
typedef struct {
    DWORD sprite;                      /* the game's, 0: free */
    double x, y;                       /* where its picture belongs, before the game rounds it */
    double atX, atY, asideX, asideY;   /* gliding: how far away it still was when it began */
    LARGE_INTEGER since, start;
    LONGLONG length;
    int still;                         /* drawn this often without having moved */
} Tracked;
static Tracked tracked[VIEW_BALLS];
static Tracked *track(DWORD sprite, int make)
{
    static int next;
    int i;
    for (i = 0; i < VIEW_BALLS; i++) if (tracked[i].sprite == sprite) return &tracked[i];
    if (!make) return 0;
    next = (next + 1) % VIEW_BALLS;
    memset(&tracked[next], 0, sizeof *tracked);
    tracked[next].sprite = sprite;
    return &tracked[next];
}
/* Full Tilt! 1: puts a point of the table on the picture. The addresses of what it uses
 * are read from its code, because they differ between the tables. */
static float WINAPI my_place(float *at, int *to)
{
    typedef float (WINAPI *Place)(float *, int *);
    typedef void (WINAPI *Turn)(DWORD, float *, float *);
    const DWORD code = game->place;
    float r = ((Place)code)(at, to), v[3], by;
    Tracked *t = track(G(DWORD, (DWORD)at - 0x9f + 0x32), 1);
    ((Turn)0x40da90)(G(DWORD, code + 0x0f), at, v);
    if (v[2] == 0) return r;
    by = G(float, G(DWORD, code + 0x36)) / v[2];
    /* cutting off the fraction, as the game does, moves things by half a dot on average */
    t->x = v[0] * by + G(float, G(DWORD, code + 0x4c)) - 0.5;
    t->y = v[1] * by + G(float, G(DWORD, code + 0x65)) - 0.5;
    return r;
}
/* Full Tilt! 2: gives the ball its picture and place, which the caller has just rounded. */
static __attribute__((noinline)) void __cdecl my_place2(DWORD sprite, DWORD picture, float depth, int x, int y)
{
    const DWORD frame = *(DWORD *)__builtin_frame_address(0);      /* the caller's */
    Tracked *t = track(sprite, 1);
    t->x = G(float, frame - 0x18); t->y = G(float, frame - 0x1c);
    ((void (__cdecl *)(DWORD, DWORD, float, int, int))game->place)(sprite, picture, depth, x, y);
}
/* The tractor beam of Alien Daze does not roll a ball but puts it 10 to 30 dots further
 * every 27 ms. It glides there instead, in the time that it has waited before. A ball that
 * rolls is somewhere else each time it is drawn. */
static void glide(Tracked *t, double *x, double *y)
{
    LARGE_INTEGER now, freq;
    double dx = t->atX - *x, dy = t->atY - *y, away = sqrt(dx * dx + dy * dy), left = 0;
    LONGLONG waited;
    QueryPerformanceCounter(&now); QueryPerformanceFrequency(&freq);
    if (t->length) {
        left = 1 - (double)(now.QuadPart - t->start.QuadPart) / t->length;
        if (left <= 0) { left = 0; t->length = 0; }
    }
    if (away > 0) {
        waited = now.QuadPart - t->since.QuadPart;
        if (away > 1.5 && away < 40 && t->still >= 3 &&
            waited * 1000 >= freq.QuadPart * 14 && waited * 1000 <= freq.QuadPart * 45) {
            t->asideX = dx + t->asideX * left; t->asideY = dy + t->asideY * left;
            t->start = now; t->length = waited; left = 1;
        }
        t->atX = *x; t->atY = *y; t->since = now; t->still = 0;
    } else if (t->still < 1000) t->still++;
    *x += t->asideX * left; *y += t->asideY * left;
}

#pragma pack(push, 1)
typedef struct { short w, h, stride; const WORD *at; } Depths;     /* stored bottom up */
#pragma pack(pop)
static Ball  seen[VIEW_BALLS];
static int   seenBalls;
static DWORD ballColors[256];
static int add_ball(DWORD sprite, const GamePicture *p, const Depths *z, WORD depth)
{
    static DWORD *room[VIEW_BALLS];
    static int size[VIEW_BALLS];
    Ball *b = &seen[seenBalls];
    Tracked *t = track(sprite, 0);
    int gx = G(int, sprite), gy = G(int, sprite + 4), i, x, y, w, h, n;
    double bx = gx, by = gy;
    if (seenBalls == VIEW_BALLS || p->w < 1 || p->h < 1 || p->w > 256 || p->h > 256) return 0;
    if (t) {
        double ex = t->x, ey = t->y;
        if (!game->second) { ex -= p->w / 2; ey -= p->h / 2; }
        if (fabs(ex - gx) <= 1 && fabs(ey - gy) <= 1) { bx = ex; by = ey; }
        if (game == &games[3]) glide(t, &bx, &by);
    }
    /* its picture has an empty edge of one dot; what hides it is looked up around where it is */
    w = p->w + 2; h = p->h + 2; n = w * h;
    if (size[seenBalls] < n) {
        DWORD *m = realloc(room[seenBalls], n * 8);
        if (!m) return 0;
        room[seenBalls] = m; size[seenBalls] = n;
    }
    b->px = room[seenBalls]; b->clear = b->px + n;
    b->x = bx - 1; b->y = by - 1; b->w = w; b->h = h;
    b->atX = (int)floor(b->x); b->atY = (int)floor(b->y);
    memset(b->px, 0, n * 4);
    for (y = 0; y < p->h; y++) {
        const BYTE *from = (const BYTE *)p->bits2 + (p->h - 1 - y) * p->stride;
        for (x = 0; x < p->w; x++) if (from[x]) b->px[(y + 1) * w + x + 1] = ballColors[from[x]];
    }
    for (i = y = 0; y < h; y++)
        for (x = 0; x < w; x++, i++) {
            int zx = b->atX + x, zy = z->h - 1 - (b->atY + y);
            b->clear[i] = zx < 0 || zy < 0 || zx >= z->w || zy >= z->h || z->at[zy * z->stride + zx] > depth ? 128 : 0;
        }
    seenBalls++;
    return 1;
}
static int balls_apart(void) { return g_full && entered && g_palette; }
#define BALL_ARGUMENTS int w, int h, void *to, int x, int y, const Depths *z, int zx, int zy, \
    const GamePicture *from, int sx, int sy, int depth
#define BALL_VALUES w, h, to, x, y, z, zx, zy, from, sx, sy, depth
static DWORD ball_sprite(const GamePicture *from, int x, int y)
{
    /* the game's list of balls and their number, from its code */
    DWORD list = G(DWORD, game->balls + (game->second ? 0x0a : 0x30));
    DWORD count = game->second ? list + 4 : G(DWORD, game->balls + 5), at = G(DWORD, list);
    int i, n = at ? G(int, count) : 0;
    for (i = 0; i < n; i++, at += 4) {
        DWORD s = G(DWORD, at);
        if (G(DWORD, s + 0xc) == (DWORD)from && G(int, s) == x && G(int, s + 4) == y) return s;
    }
    return 0;
}
static void WINAPI my_ball(BALL_ARGUMENTS)
{
    DWORD sprite = balls_apart() ? ball_sprite(from, x - sx, y - sy) : 0;
    if (!sprite || !add_ball(sprite, from, z, (WORD)depth))
        ((void (WINAPI *)(BALL_ARGUMENTS))game->ball)(BALL_VALUES);
}
static void __cdecl my_ball2(BALL_ARGUMENTS)
{
    DWORD sprite = balls_apart() ? ball_sprite(from, x - sx, y - sy) : 0;
    if (!sprite || !add_ball(sprite, from, z, (WORD)depth))
        ((void (__cdecl *)(BALL_ARGUMENTS))game->ball)(BALL_VALUES);
}
static void __cdecl my_balls(void)
{
    if (balls_apart()) {
        PALETTEENTRY c[256];
        int i;
        memset(c, 0, sizeof c);
        GetPaletteEntries(g_palette, 0, 256, c);
        for (i = 0; i < 256; i++) ballColors[i] = 0xff000000 | c[i].peRed << 16 | c[i].peGreen << 8 | c[i].peBlue;
    }
    seenBalls = 0;
    CALL(balls);
    view_balls(seen, balls_apart() ? seenBalls : 0);
}

static int ours(HDC hdc)
{
    return g_full && entered && hdc && WindowFromDC(hdc) == g_hwnd && prepare();
}

/* ---------- replacements for the game's GDI calls ---------- */
static int drawn;
static int WINAPI my_StretchDIBits(HDC hdc, int x, int y, int w, int h, int sx, int sy,
    int sw, int sh, const void *bits, const BITMAPINFO *bi, UINT use, DWORD rop)
{
    if (w > 0 && h > 0 && hdc && WindowFromDC(hdc) == g_hwnd) drawn = 1;
    if (ours(hdc)) {
        HPALETTE old = 0;
        int r;
        GdiFlush();
        if (g_palette) { old = SelectPalette(src.dc, g_palette, FALSE); RealizePalette(src.dc); }
        r = StretchDIBits(src.dc, x, y, w, h, sx, sy, sw, sh, bits, bi, use, rop);
        if (old) SelectPalette(src.dc, old, FALSE);
        GdiFlush();
        view_changed(x, y, x + w, y + h);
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
        view_changed(rc->left, rc->top, rc->right, rc->bottom);
        return r;
    }
    return DrawTextA(hdc, s, n, rc, f);
}
static int WINAPI my_ReleaseDC(HWND h, HDC hdc)
{
    if (h == g_hwnd && drawn) {
        drawn = 0;
        if (settings_get(SET_FRAME_RATE)) count_frame();
        if (ours(hdc)) present(hdc);
    }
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
        move_texts(1);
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
        move_texts(0);
        SetClassLongA(g_hwnd, GCL_HBRBACKGROUND, savedBrush);
        SetWindowLongA(g_hwnd, GWL_STYLE,
            (GetWindowLongA(g_hwnd, GWL_STYLE) & ~(WS_CAPTION | WS_MAXIMIZE)) |
            (savedStyle & (WS_CAPTION | WS_MAXIMIZE)));
        SetWindowPos(g_hwnd, 0, g_rect.left, g_rect.top, g_rect.right - g_rect.left,
            g_rect.bottom - g_rect.top,
            SWP_FRAMECHANGED | SWP_NOCOPYBITS | SWP_NOZORDER | SWP_NOACTIVATE);
        surf_free(&src); view_free();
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
    if (!view_measured()) { measure(); read_texts(); if (!prepare()) return; }
    hdc = GetDC(g_hwnd);
    if (hdc) {                         /* everything, borders included */
        POINT o = corner();
        view_changed(0, 0, src.w, src.h);
        view_show(hdc, o.x, o.y, 1);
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
static void show_now(void)
{
    HDC hdc;
    if (!view_waiting() || !(hdc = GetDC(g_hwnd))) return;
    present(hdc);
    ReleaseDC(g_hwnd, hdc);
}
void game_view_changed(void)
{
    int w, h;
    if (covered(&w, &h) && view_layout(w, h)) show_now();
}
static DWORD table_pos(DWORD lp)       /* window position -> table position */
{
    int x = (short)LOWORD(lp), y = (short)HIWORD(lp);
    if (g_full && entered && prepare()) {
        POINT o = corner();
        x -= o.x; y -= o.y;
        view_to_table(&x, &y);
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
HWND game_window(void)      { return g_hwnd; }
int  game_table(void)       { return (int)(game - games); }
const char *table_name(int t) { return games[t].name; }
int  game_is_first(void)    { return !game->second; }
int  game_is_over(void)     { return g_mode != 1; }
int  game_is_full(void)     { return g_full && entered; }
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
static void let_go(void)
{
    int i;
    for (i = 0; i < ACT_KEYS; i++) {
        heldKey[i] = 0;
        SendMessageA(g_hwnd, WM_KEYUP, g_keys[i], 0);
    }
}
static void open_menu(void) { let_go(); menu_open(); }

/* ---------- the frame rate ----------
 * A small window of its own in the lower left corner: pictures seen in the last second. */
static void show_rate(void)
{
    static HWND win;
    static Canvas c;
    static DWORD start;
    static RECT at;
    DWORD now = GetTickCount();
    int show = settings_get(SET_FRAME_RATE) && !IsIconic(g_hwnd);
    RECT r;
    POINT o = { 0, 0 };
    if (!show) {
        if (win) { DestroyWindow(win); win = 0; canvas_free(&c); }
        start = 0; frames = 0;
        return;
    }
    if (!win) {
        win = CreateWindowExA(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, "Static", "",
                              WS_POPUP | WS_DISABLED, 0, 0, 1, 1, g_hwnd, 0, 0, 0);
        if (!win) return;
        SetRectEmpty(&at);
    }
    GetClientRect(g_hwnd, &r); ClientToScreen(g_hwnd, &o); OffsetRect(&r, o.x, o.y);
    if (!start) {
        HDC hdc = GetDC(g_hwnd);
        refresh = hdc ? GetDeviceCaps(hdc, VREFRESH) : 0;
        if (refresh < 30) refresh = 60;
        if (hdc) ReleaseDC(g_hwnd, hdc);
        start = now;
    }
    if (now - start >= 1000 || !EqualRect(&r, &at)) {
        static int rate;
        char s[24];
        double density = menu_density();
        int w = (int)(64 * density), h = (int)(24 * density);
        if (now - start >= 1000) { rate = MulDiv(frames, 1000, now - start); start = now; frames = 0; }
        paint_fonts(density);
        if (!canvas_make(&c, w, h)) return;
        wsprintfA(s, "%d fps", rate);
        paint_box(&c, 0, 0, w, h, 6 * density, 0xaa000000);
        paint_text(&c, FONT_SMALL, WHITE, (w - text_width(FONT_SMALL, s)) / 2, (h - font_height(FONT_SMALL)) / 2, s);
        canvas_show(&c, win, r.left + (int)(8 * density), r.bottom - h - (int)(8 * density), 255);
        if (IsRectEmpty(&at)) ShowWindow(win, SW_SHOWNOACTIVATE);
        at = r;
    }
}

void game_poll(void)
{
    static LARGE_INTEGER freq, last;
    static DWORD lastRegion, lastTexts;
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
    if (GetTickCount() - lastTexts >= 15) {
        lastTexts = GetTickCount();
        if (g_full && entered && view_measured()) {
            view_players(players());
            read_texts();
            show_now();
        }
        show_rate();
    }
    controls_rumble_poll();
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
            if (i <= ACT_RIGHT_FLIPPER && settings_get(SET_VIBRATION) && controls_pad_down())
                controls_rumble(i == ACT_RIGHT_FLIPPER, settings_get(SET_STRENGTH));
        } else if (!(front && want[i]) && heldKey[i]) {
            int k = heldKey[i];
            heldKey[i] = 0;
            SendMessageA(g_hwnd, WM_KEYUP, k, 0);
        }
    }
}

/* Keys handled by game_poll must not reach the game a second time. Nor may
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
static void follow_screen(void);
static int __cdecl my_pump(void)
{
    static int ready;
    int running;
    if (!ready) { ready = 1; SetUnhandledExceptionFilter(crash_filter); }
    if (!gameProc && g_hwnd)
        gameProc = (WNDPROC)SetWindowLongA(g_hwnd, GWL_WNDPROC, (LONG)my_window);
    running = CALL(pump);
    if (running) {
        static int followed;
        if (!followed && g_hwnd && IsWindowVisible(g_hwnd)) { followed = 1; follow_screen(); }
        game_poll(); remember_music();
    }
    else midi_leaving();
    return running;
}
/* ---------- the high score window ----------
 * The game's own is made as usual, so that the game fills it in and saves the name
 * from it, but it stays out of sight and ours asks for the name instead. */
enum { ID_SCORE = 0x1f5, ID_NAME = 0x259, ID_OK = 0x6f };
static HWND  scoreBox;
static int   scoreResult;
static BOOL WINAPI my_EndDialog(HWND h, INT_PTR result)
{
    if (h != scoreBox) return EndDialog(h, result);
    scoreResult = (int)result;
    return TRUE;
}
/* The game's window as an invisible part of the table's: nothing gets activated. */
static HWND make_hidden(HINSTANCE inst, LPCSTR name, HWND parent, DLGPROC proc, LPARAM lp)
{
    HRSRC r = FindResourceA(inst, name, (LPCSTR)RT_DIALOG);
    DWORD size = r ? SizeofResource(inst, r) : 0, *t;
    const void *from = r ? LockResource(LoadResource(inst, r)) : 0;
    HWND h;
    if (!from || !(t = malloc(size))) return 0;
    memcpy(t, from, size);
    {
        DWORD *style = t[0] == 0xffff0001 ? &t[3] : &t[0];
        *style = (*style & ~(WS_VISIBLE | WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME)) | WS_CHILD;
    }
    h = CreateDialogIndirectParamA(inst, (LPCDLGTEMPLATEA)t, parent, proc, lp);
    free(t);
    return h;
}
static INT_PTR WINAPI my_DialogBoxParamA(HINSTANCE inst, LPCSTR name, HWND parent, DLGPROC proc, LPARAM lp)
{
    int place = -1, i;
    if (!HIWORD((DWORD)name) || lstrcmpiA(name, "dlg_highscores") || scoreBox || menu_is_open() ||
        !(scoreBox = make_hidden(inst, name, g_hwnd, proc, lp)))
        return DialogBoxParamA(inst, name, parent, proc, lp);
    let_go();
    for (i = 0; i < HIGH_SCORES; i++)  /* it shows the field for the name in the new line */
        if (GetWindowLongA(GetDlgItem(scoreBox, ID_NAME + i), GWL_STYLE) & WS_VISIBLE) place = i;
    if (place >= 0) {
        char text[32], score[40], player[32] = "";
        if (!game_checked(CMD_PLAYERS_1))   /* the game suggests "Player 2" and so on */
            GetDlgItemTextA(scoreBox, ID_NAME + place, player, sizeof player);
        GetDlgItemTextA(scoreBox, ID_SCORE + place, score, sizeof score);
        settings_last_name(text, sizeof text);
        menu_ask_name(text, sizeof text, place, score, player);
        SetDlgItemTextA(scoreBox, ID_NAME + place, text);
        settings_remember_name(text);
    }
    scoreResult = 0;
    SendMessageA(scoreBox, WM_COMMAND, ID_OK, 0);
    DestroyWindow(scoreBox);
    scoreBox = 0;
    SetFocus(g_hwnd);
    menu_show_scores(place);
    return scoreResult;
}

/* ---------- changing the table ----------
 * This table closes in the usual way, so that it saves everything, and the other one
 * starts at the very end. When our launcher started this one, it is told through the
 * exit code to start the other: 0x4d54, full screen, table. */
static int nextTable = -1, nextFull;
static int table_file(int t, char *out)
{
    static const char *const file[TABLES] = { "CADET\\CADET.EXE", "DRAGON\\DRAGON.EXE", "PIRATE\\PIRATES.EXE",
        "ALIEN\\ALIEN.EXE", "HERO\\HERO.EXE", "MAD\\MAD.EXE" };
    char dir[MAX_PATH], *p;
    int i;
    if (!GetModuleFileNameA(0, dir, MAX_PATH)) return 0;
    for (i = 0; i < (games[t].second == game->second ? 2 : 3); i++) {
        if (!(p = strrchr(dir, '\\'))) return 0;
        *p = 0;
    }
    if (lstrlenA(dir) > MAX_PATH - 40) return 0;
    if (i == 3) lstrcatA(dir, games[t].second ? "\\FullTilt2" : "\\FullTilt1");
    wsprintfA(out, "%s\\%s", dir, file[t]);
    if (GetFileAttributesA(out) != INVALID_FILE_ATTRIBUTES) return 1;
    if (t != 2) return 0;
    wsprintfA(out, "%s\\PIRATES\\PIRATES.EXE", dir);  /* its folder in some archives */
    return GetFileAttributesA(out) != INVALID_FILE_ATTRIBUTES;
}
int table_installed(int t)
{
    char path[MAX_PATH + 32];
    return t == game_table() || table_file(t, path);
}
void game_switch(int t)
{
    nextTable = t; nextFull = game_is_full();
    game_command(CMD_EXIT);
}
static void WINAPI my_ExitProcess(UINT code)
{
    char path[MAX_PATH + 32], line[MAX_PATH + 34], *p;
    if (nextTable >= 0) {
        if (GetEnvironmentVariableA("MAXIMUMTILT_LAUNCHER", line, 4))
            code = 0x4d540000 | nextFull << 8 | nextTable;
        else if (table_file(nextTable, path)) {
            STARTUPINFOA si;
            PROCESS_INFORMATION pi;
            memset(&si, 0, sizeof si); si.cb = sizeof si;
            SetEnvironmentVariableA("MAXIMUMTILT_FULL", nextFull ? "1" : "0");
            wsprintfA(line, "\"%s\"", path);
            p = strrchr(path, '\\'); *p = 0;
            if (CreateProcessA(0, line, 0, 0, FALSE, 0, 0, path, &si, &pi)) {
                AllowSetForegroundWindow(pi.dwProcessId);
                CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
            }
        }
    }
    ExitProcess(code);
}
/* A table chosen in the menu opens the way the one before it was shown. */
static void follow_screen(void)
{
    char v[4];
    if (!GetEnvironmentVariableA("MAXIMUMTILT_FULL", v, sizeof v)) return;
    SetEnvironmentVariableA("MAXIMUMTILT_FULL", 0);
    if ((v[0] == '1') != (g_full != 0)) {
        int paused = g_paused;
        game_command(CMD_FULL_SCREEN);
        if (g_paused && !paused) game_command(CMD_PAUSE);
    }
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
static void replace_calls(DWORD of, void *to)      /* all in the program's code */
{
    BYTE *b = (BYTE *)0x400000;
    IMAGE_SECTION_HEADER *s = IMAGE_FIRST_SECTION((IMAGE_NT_HEADERS *)(b + ((IMAGE_DOS_HEADER *)b)->e_lfanew));
    DWORD at = 0x400000 + s->VirtualAddress, end = at + s->Misc.VirtualSize - 5;
    for (; at < end; at++) if (is_call(at, of)) { branch(at, 0xE8, to); at += 4; }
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
        !is_call(g->at_music_on, g->music_on) || !is_call(g->at_ball, g->ball) || !is_call(g->at_place, g->place) ||
        (g->at_offsets2 && !is_call(g->at_offsets2, g->offsets))) return;
    for (i = 0; i < HOOKS; i++) if (!import_slot(hook[i].name)) return;
    if (!midi_init()) return;
    controls_init(self);
    settings_load();
    paint_init(self);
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
    replace_calls(g->balls, my_balls);
    branch(g->at_ball, 0xE8, g->second ? (void *)my_ball2 : (void *)my_ball);
    branch(g->at_place, 0xE8, g->second ? (void *)my_place2 : (void *)my_place);
    for (i = 0; i < HOOKS; i++) hook_import(hook[i].name, hook[i].to);
    if (!g->second) hook_import("RegSetValueExA", my_RegSetValueExA);
    hook_import("DialogBoxParamA", my_DialogBoxParamA);
    hook_import("EndDialog", my_EndDialog);
    hook_import("ExitProcess", my_ExitProcess);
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
