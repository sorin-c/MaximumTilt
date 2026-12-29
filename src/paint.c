#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <string.h>
#include "paint.h"

/* ---------- pictures ---------- */
void canvas_free(Canvas *c)
{
    if (c->dc) { SelectObject(c->dc, c->old); DeleteObject(c->bmp); DeleteDC(c->dc); }
    memset(c, 0, sizeof *c);
}
int canvas_make(Canvas *c, int w, int h)
{
    BITMAPINFO bi;
    if (!c->dc || c->w != w || c->h != h) {
        canvas_free(c);
        memset(&bi, 0, sizeof bi);
        bi.bmiHeader.biSize = sizeof bi.bmiHeader;
        bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = -h;
        bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
        if (!(c->dc = CreateCompatibleDC(0))) return 0;
        c->bmp = CreateDIBSection(c->dc, &bi, DIB_RGB_COLORS, (void **)&c->px, 0, 0);
        if (!c->bmp) { DeleteDC(c->dc); c->dc = 0; return 0; }
        c->old = SelectObject(c->dc, c->bmp);
        c->w = w; c->h = h;
    }
    GdiFlush();
    memset(c->px, 0, (size_t)w * h * 4);
    return 1;
}
void canvas_show(Canvas *c, HWND h, int x, int y, BYTE alpha)
{
    POINT at = { x, y }, zero = { 0, 0 };
    SIZE size = { c->w, c->h };
    BLENDFUNCTION blend = { AC_SRC_OVER, 0, alpha, AC_SRC_ALPHA };
    GdiFlush();
    UpdateLayeredWindow(h, 0, &at, &size, c->dc, &zero, 0, &blend, ULW_ALPHA);
}

/* ---------- colours ---------- */
DWORD paint_mix(DWORD a, DWORD b, double part)
{
    DWORD out = 0;
    int i;
    for (i = 0; i < 32; i += 8)
        out |= (DWORD)((a >> i & 255) + ((int)(b >> i & 255) - (int)(a >> i & 255)) * part + 0.5) << i;
    return out;
}
DWORD paint_alpha(DWORD c, double alpha)
{
    return (c & 0xffffff) | (DWORD)((c >> 24) * alpha + 0.5) << 24;
}
static void put(DWORD *px, DWORD c, int cover)     /* cover 0 to 255 */
{
    DWORD a = (c >> 24) * cover / 255, rest = 255 - a, old = *px;
    DWORD rb, ag;
    if (!a) return;
    rb = (c & 0xff00ff) * a + (old & 0xff00ff) * rest + 0x800080;
    ag = ((c >> 8 & 0xff) | 0xff0000) * a + (old >> 8 & 0xff00ff) * rest + 0x800080;
    rb = (rb + (rb >> 8 & 0xff00ff)) >> 8 & 0xff00ff;
    ag = (ag + (ag >> 8 & 0xff00ff)) & 0xff00ff00;
    *px = rb | ag;
}

/* ---------- shapes ---------- */
/* How far a point is outside a rounded box; negative inside. */
static double outside(double x, double y, double x0, double y0, double x1, double y1, double r)
{
    double dx = fabs(x - (x0 + x1) / 2) - (x1 - x0) / 2 + r, dy = fabs(y - (y0 + y1) / 2) - (y1 - y0) / 2 + r;
    if (dx > 0 && dy > 0) return sqrt(dx * dx + dy * dy) - r;
    return (dx > dy ? dx : dy) - r;
}
static int covered(double distance)
{
    return distance <= -0.5 ? 255 : distance >= 0.5 ? 0 : (int)((0.5 - distance) * 255 + 0.5);
}
static void limits(Canvas *c, double x0, double y0, double x1, double y1, RECT *r)
{
    r->left = x0 < 1 ? 0 : (int)x0 - 1; r->top = y0 < 1 ? 0 : (int)y0 - 1;
    r->right = (int)x1 + 2; r->bottom = (int)y1 + 2;
    if (r->right > c->w) r->right = c->w;
    if (r->bottom > c->h) r->bottom = c->h;
}
static DWORD shade(const DWORD *color, int n, double at)
{
    int i;
    if (n == 1 || at <= 0) return color[0];
    if (at >= 1) return color[n - 1];
    at *= n - 1; i = (int)at;
    return paint_mix(color[i], color[i + 1], at - i);
}
static double least(double a, double b) { return a < b ? a : b; }
void paint_blend(Canvas *c, double x0, double y0, double x1, double y1, double round,
                 const DWORD *color, int n, int down)
{
    RECT r;
    int x, y, inner0, inner1;
    if (x1 <= x0 || y1 <= y0) return;
    round = least(round, least(x1 - x0, y1 - y0) / 2);
    limits(c, x0, y0, x1, y1, &r);
    inner0 = (int)(x0 + round) + 2; inner1 = (int)(x1 - round) - 2;
    for (x = r.left; !down && x < r.right; x++) {        /* one colour for each column */
        DWORD col = shade(color, n, (x + 0.5 - x0) / (x1 - x0));
        for (y = r.top; y < r.bottom; y++)
            put(&c->px[y * c->w + x], col, covered(outside(x + 0.5, y + 0.5, x0, y0, x1, y1, round)));
    }
    for (y = r.top; down && y < r.bottom; y++) {
        DWORD col = shade(color, n, (y + 0.5 - y0) / (y1 - y0)), *row = c->px + y * c->w;
        int middle = covered(outside((x0 + x1) / 2, y + 0.5, x0, y0, x1, y1, round));
        for (x = r.left; x < r.right; x++)
            put(&row[x], col, x > inner0 && x < inner1 ? middle
                              : covered(outside(x + 0.5, y + 0.5, x0, y0, x1, y1, round)));
    }
}
void paint_box(Canvas *c, double x0, double y0, double x1, double y1, double round, DWORD color)
{
    paint_blend(c, x0, y0, x1, y1, round, &color, 1, 1);
}
void paint_ring(Canvas *c, double x0, double y0, double x1, double y1, double round, double thick, DWORD color)
{
    RECT r;
    int x, y;
    round = least(round, least(x1 - x0, y1 - y0) / 2);
    limits(c, x0, y0, x1, y1, &r);
    for (y = r.top; y < r.bottom; y++)
        for (x = r.left; x < r.right; x++) {
            double d;
            if (x == (int)(x0 + round) + 2 && y > y0 + thick + 1 && y < y1 - thick - 1 && x1 - round - 2 > x)
                x = (int)(x1 - round) - 2;               /* nothing in the middle */
            d = outside(x + 0.5, y + 0.5, x0, y0, x1, y1, round);
            put(&c->px[y * c->w + x], color, covered(d) * covered(-d - thick) / 255);
        }
}

/* ---------- text ----------
 * Letters are drawn FINE times as large and made smaller again. That is as smooth
 * as other programs' text, and keeps the distances between small letters even. */
#define FINE 4
static HFONT font[FONTS];
static int   height[FONTS];
static double fontDensity;
static Canvas mask;                    /* white letters on black, to read how much they cover */

void paint_init(HINSTANCE self)
{
    HRSRC r = FindResourceA(self, MAKEINTRESOURCEA(1), (LPCSTR)RT_RCDATA);
    void *data = r ? LockResource(LoadResource(self, r)) : 0;
    DWORD n;
    if (data) AddFontMemResourceEx(data, SizeofResource(self, r), 0, &n);
}
void paint_fonts(double density)
{
    static const int points[FONTS] = { 15, 18, 21, 32 };
    int i;
    if (density == fontDensity) return;
    fontDensity = density;
    for (i = 0; i < FONTS; i++) {
        if (font[i]) DeleteObject(font[i]);
        height[i] = (int)(points[i] * density + 0.5);
        /* without our font Windows takes the nearest it has */
        font[i] = CreateFontA(height[i] * FINE, 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, ANSI_CHARSET, 0, 0,
                              NONANTIALIASED_QUALITY, VARIABLE_PITCH | FF_SWISS, "Chakra Petch SemiBold");
    }
}
int font_height(int f) { return height[f]; }
static HDC text_dc(int f)
{
    static HDC dc;
    if (!dc) dc = CreateCompatibleDC(0);
    SelectObject(dc, font[f]);
    return dc;
}
int text_width(int f, const char *s)
{
    SIZE size = { 0, 0 };
    GetTextExtentPoint32A(text_dc(f), s, lstrlenA(s), &size);
    return (size.cx + FINE - 1) / FINE;
}
void paint_text(Canvas *c, int f, DWORD color, double left, double top, const char *s)
{
    int x, y, i, k, w, h = height[f] + 4, pad = 4;
    int x0 = (int)floor(left), y0 = (int)floor(top);
    HGDIOBJ old;
    if (!*s) return;
    w = text_width(f, s) + pad * 2;
    if (mask.w < w * FINE || mask.h < h * FINE) {
        if (!canvas_make(&mask, w * FINE > mask.w ? w * FINE : mask.w, h * FINE > mask.h ? h * FINE : mask.h)) return;
    } else for (y = 0; y < h * FINE; y++) memset(mask.px + y * mask.w, 0, w * FINE * 4);
    old = SelectObject(mask.dc, font[f]);
    SetBkMode(mask.dc, TRANSPARENT); SetTextColor(mask.dc, RGB(255, 255, 255));
    TextOutA(mask.dc, pad * FINE, 0, s, lstrlenA(s));
    SelectObject(mask.dc, old);
    GdiFlush();
    for (y = 0; y < h; y++) {
        if (y + y0 < 0 || y + y0 >= c->h) continue;
        for (x = 0; x < w; x++) {
            int count = 0, to = x + x0 - pad;
            if (to < 0 || to >= c->w) continue;
            for (i = 0; i < FINE; i++) {
                const DWORD *m = mask.px + (y * FINE + i) * mask.w + x * FINE;
                for (k = 0; k < FINE; k++) count += (m[k] & 255) != 0;
            }
            if (count) put(&c->px[(y + y0) * c->w + to], color, count * 255 / (FINE * FINE));
        }
    }
}
void paint_text_in(Canvas *c, int f, DWORD color, double x, double y, double room, const char *s)
{
    char t[200];
    int n;
    lstrcpynA(t, s, sizeof t - 4);
    if (text_width(f, t) > room)
        for (n = lstrlenA(t); n > 0; ) {
            lstrcpyA(t + --n, "...");
            if (text_width(f, t) <= room) break;
        }
    paint_text(c, f, color, x, y, t);
}
