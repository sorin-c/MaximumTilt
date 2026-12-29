/* The full screen view. The game draws into a picture of its own size; from that, this file
 * puts together what is on the screen: the table, enlarged by the Zoom option, and the
 * score panel or only what is written in it (the Backbox option). Full Tilt! 2 has no
 * panel but separate texts. Only what has changed is drawn again. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "settings.h"
#include "view.h"

typedef struct { double x, y, w, h; } Area;
typedef struct {
    const DWORD *px;                   /* 0: one colour */
    int   stride, blend;               /* blend: has transparency, premultiplied */
    DWORD color;
    RECT  from, to;                    /* to: the pixels of the screen it covers */
    int   *mapX, *mapY;                /* first of two source pixels per screen pixel */
    BYTE  *partX, *partY;              /* of the second one, 0 to 128 */
    double x, y, scale;
} Piece;

enum { MAX_PIECES = 32, MAX_CHANGED = 48, MAX_TEXTS = 20 };
static Table  table;
static int    measured;
static int   *rowLeft, *rowRight;      /* first and last column of the table per row */
static RECT   outline, panel, compact, lines[8];
static int    lineCount;
static Piece  piece[MAX_PIECES];
static int    pieces, fixedPieces;     /* the fixed ones come first; the others are texts */
static RECT   changed[MAX_CHANGED];
static int    changes;
static HDC    dc;
static HBITMAP bmp;
static HGDIOBJ oldBmp;
static DWORD *px;                      /* the whole screen */
static int    width, height;
static double unit;                    /* a 440th of the height */
static Area   board;                   /* the table on screen, zoomed */
static double boardScale;

static double least(double a, double b) { return a < b ? a : b; }
static double most(double a, double b)  { return a > b ? a : b; }
static double between(double v, double a, double b) { return v < a ? a : v > b ? b : v; }
static RECT rect(int x, int y, int w, int h) { RECT r = { x, y, x + w, y + h }; return r; }
static int wide(const RECT *r) { return r->right - r->left; }
static int high(const RECT *r) { return r->bottom - r->top; }

/* ---------- drawing ---------- */
static DWORD mix(DWORD a, DWORD b, DWORD w)
{
    DWORD i = 128 - w;
    return ((((a & 0xff00ff) * i + (b & 0xff00ff) * w) >> 7) & 0xff00ff) |
           ((((a >> 8 & 0xff00ff) * i + (b >> 8 & 0xff00ff) * w) << 1) & 0xff00ff00);
}
static DWORD over(DWORD below, DWORD c)
{
    DWORD a = 256 - ((c >> 24) + (c >> 31));
    return c + ((((below & 0xff00ff) * a) >> 8) & 0xff00ff) + ((((below & 0xff00) * a) >> 8) & 0xff00);
}
/* Bilinear, with the blend narrowed to one screen pixel when enlarging: even pixel
 * sizes without the smeared look of plain bilinear. */
static void build_map(int *map, BYTE *part, int first, int count, double start, double scale, int low, int high)
{
    int i;
    for (i = 0; i < count; i++) {
        double s = (first + i + 0.5 - start) / scale - 0.5 + low, f;
        int k;
        if (s < low) s = low;
        k = (int)s; f = s - k;
        if (scale > 1) f = between((f - 0.5) * scale + 0.5, 0, 1);
        if (k >= high - 1) { k = high - 2; f = 1; }
        map[i] = k; part[i] = (BYTE)(f * 128 + 0.5);
    }
}
static void empty_pieces(int from)
{
    while (pieces > from) free(piece[--pieces].mapX);
}
static void change(const RECT *r)      /* on the screen */
{
    RECT screen = rect(0, 0, width, height), c;
    int i;
    if (!IntersectRect(&c, r, &screen)) return;
    for (i = 0; i < changes; i++)      /* already in one of them */
        if (c.left >= changed[i].left && c.right <= changed[i].right &&
            c.top >= changed[i].top && c.bottom <= changed[i].bottom) return;
    if (changes == MAX_CHANGED) {      /* full: fold everything into one */
        for (i = 1; i < changes; i++) UnionRect(&changed[0], &changed[0], &changed[i]);
        changes = 1;
    }
    changed[changes++] = c;
}
/* A part of a picture, its top left corner at x, y; px 0: one colour of that size. */
static void add(const DWORD *from, int stride, RECT part, double x, double y, double scale, int blend, DWORD color)
{
    RECT screen = rect(0, 0, width, height), to;
    Piece *p = &piece[pieces];
    int w, h;
    if (pieces == MAX_PIECES || wide(&part) < 1 || high(&part) < 1) return;
    to.left = (int)floor(x + 0.5); to.right = (int)floor(x + wide(&part) * scale + 0.5);
    to.top = (int)floor(y + 0.5);  to.bottom = (int)floor(y + high(&part) * scale + 0.5);
    if (!IntersectRect(&to, &to, &screen)) return;
    memset(p, 0, sizeof *p);
    p->px = from; p->stride = stride; p->from = part; p->to = to; p->blend = blend; p->color = color;
    p->x = x; p->y = y; p->scale = scale;
    if (from) {
        if (wide(&part) < 2 || high(&part) < 2) return;
        w = wide(&to); h = high(&to);
        if (!(p->mapX = malloc((size_t)(w + h) * 5))) return;
        p->mapY = p->mapX + w; p->partX = (BYTE *)(p->mapY + h); p->partY = p->partX + w;
        build_map(p->mapX, p->partX, to.left, w, x, scale, part.left, part.right);
        build_map(p->mapY, p->partY, to.top, h, y, scale, part.top, part.bottom);
    }
    pieces++;
}

/* ---------- the balls ----------
 * They are drawn at the exact place, but what is in front of one stays with the table. */
typedef struct { Ball b; RECT to; int *mapX, *mapY, *hideX, *hideY; BYTE *partX, *partY, *softX, *softY; } Shown;
static Shown ball[VIEW_BALLS];
static int   balls;
static void place_ball(Shown *s)
{
    const Piece *p = &piece[0];        /* the table */
    const Ball *b = &s->b;
    double left, top, hideX, hideY;
    int w, h;
    free(s->mapX); s->mapX = 0;
    SetRectEmpty(&s->to);
    if (!px || !pieces || !b->px) return;
    left = p->x + (b->x - p->from.left) * p->scale;     hideX = p->x + (b->atX - p->from.left) * p->scale;
    top = p->y + (b->y - p->from.top) * p->scale;       hideY = p->y + (b->atY - p->from.top) * p->scale;
    s->to.left = (int)floor(left); s->to.right = (int)ceil(left + b->w * p->scale);
    s->to.top = (int)floor(top);   s->to.bottom = (int)ceil(top + b->h * p->scale);
    if (!IntersectRect(&s->to, &s->to, &p->to)) return;
    w = wide(&s->to); h = high(&s->to);
    if (!(s->mapX = malloc((size_t)(w + h) * 10))) { SetRectEmpty(&s->to); return; }
    s->mapY = s->mapX + w; s->hideX = s->mapY + h; s->hideY = s->hideX + w;
    s->partX = (BYTE *)(s->hideY + h); s->partY = s->partX + w; s->softX = s->partY + h; s->softY = s->softX + w;
    build_map(s->mapX, s->partX, s->to.left, w, left, p->scale, 0, b->w);
    build_map(s->mapY, s->partY, s->to.top, h, top, p->scale, 0, b->h);
    build_map(s->hideX, s->softX, s->to.left, w, hideX, p->scale, 0, b->w);
    build_map(s->hideY, s->softY, s->to.top, h, hideY, p->scale, 0, b->h);
}
static void draw_ball(const Shown *s, const RECT *r)
{
    const Ball *b = &s->b;
    RECT c;
    int x, y;
    if (!IntersectRect(&c, r, &s->to)) return;
    for (y = c.top; y < c.bottom; y++) {
        int v = y - s->to.top;
        const DWORD *p = b->px + s->mapY[v] * b->w, *q = p + b->w;
        const DWORD *m = b->clear + s->hideY[v] * b->w, *n = m + b->w;
        DWORD *d = px + (size_t)y * width, fy = s->partY[v], my = s->softY[v];
        for (x = c.left; x < c.right; x++) {
            int u = x - s->to.left, k = s->mapX[u], j = s->hideX[u];
            DWORD fx = s->partX[u], mx = s->softX[u], clear;
            DWORD t = mix(mix(p[k], p[k + 1], fx), mix(q[k], q[k + 1], fx), fy);
            if (!t) continue;
            clear = ((m[j] * (128 - mx) + m[j + 1] * mx) * (128 - my) + (n[j] * (128 - mx) + n[j + 1] * mx) * my) >> 14;
            if (clear) d[x] = over(d[x], clear < 128 ? mix(0, t, clear) : t);
        }
    }
}
static void draw(const RECT *r)
{
    int i, x, y;
    for (y = r->top; y < r->bottom; y++) memset(px + (size_t)y * width + r->left, 0, wide(r) * 4);
    for (i = 0; i < pieces; i++) {
        const Piece *p = &piece[i];
        RECT c;
        if (!IntersectRect(&c, r, &p->to)) continue;   /* a ball is always within the table */
        for (y = c.top; y < c.bottom; y++) {
            DWORD *d = px + (size_t)y * width, fy;
            const DWORD *a, *b;
            const int *mx = p->mapX - p->to.left;
            const BYTE *wx = p->partX - p->to.left;
            if (!p->px) { for (x = c.left; x < c.right; x++) d[x] = over(d[x], p->color); continue; }
            a = p->px + (size_t)p->mapY[y - p->to.top] * p->stride; b = a + p->stride;
            fy = p->partY[y - p->to.top];
            if (p->blend) for (x = c.left; x < c.right; x++) {
                int k = mx[x];
                DWORD v = mix(mix(a[k], a[k + 1], wx[x]), mix(b[k], b[k + 1], wx[x]), fy);
                if (v) d[x] = over(d[x], v);
            } else for (x = c.left; x < c.right; x++) {
                int k = mx[x];
                d[x] = mix(mix(a[k], a[k + 1], wx[x]), mix(b[k], b[k + 1], wx[x]), fy);
            }
        }
        if (!i) for (x = 0; x < balls; x++) draw_ball(&ball[x], r);
    }
}

/* ---------- measuring the picture ---------- */
static int seen_at(int x, int y)
{
    DWORD c;
    if (x < 0 || y < 0 || x >= table.w || y >= table.h) return 0;
    c = table.px[(size_t)y * table.w + x];
    return (c >> 16 & 255) > 24 || (c >> 8 & 255) > 24 || (c & 255) > 24;
}
static RECT both(RECT a, RECT b) { RECT r; UnionRect(&r, &a, &b); return r; }
/* Moves an edge of a text box outwards, over the dark margin, to the far side of the line
 * around it. */
static int line_edge(const RECT *box, int edge, int step, int column)
{
    int i, k, reach = table.h / 20;
    for (i = 0; i < reach; i++) {
        int at = edge + i * step, n = 0, all = column ? high(box) : wide(box);
        for (k = 0; k < all; k++)
            n += column ? seen_at(at, box->top + k) : seen_at(box->left + k, at);
        if (n > all * 3 / 4) return at;
    }
    return edge;
}
static RECT line_around(RECT box)
{
    RECT r;
    r.left = line_edge(&box, box.left, -1, 1); r.right = line_edge(&box, box.right - 1, 1, 1) + 1;
    r.top = line_edge(&box, box.top, -1, 0);   r.bottom = line_edge(&box, box.bottom - 1, 1, 0) + 1;
    return r;
}
static void hide_lines(RECT f)
{
    enum { THICK = 3 };
    lines[lineCount++] = rect(f.left - 1, f.top - 1, wide(&f) + 2, THICK);
    lines[lineCount++] = rect(f.left - 1, f.bottom - 2, wide(&f) + 2, THICK);
    lines[lineCount++] = rect(f.left - 1, f.top - 1, THICK, high(&f) + 2);
    lines[lineCount++] = rect(f.right - 2, f.top - 1, THICK, high(&f) + 2);
}
static RECT seen_area(int left, int right)
{
    RECT r = { right, table.h, left, 0 };
    int x, y;
    for (y = 0; y < table.h; y++)
        for (x = left; x < right; x++)
            if (seen_at(x, y)) {
                if (x < r.left) r.left = x;
                if (x >= r.right) r.right = x + 1;
                if (y < r.top) r.top = y;
                r.bottom = y + 1;
            }
    if (r.right <= r.left) r = rect(left, 0, right - left, table.h);
    return r;
}
void view_measure(const Table *t)
{
    int x, y, end;
    table = *t;
    /* the empty space between the table and the panel is there on all three */
    end = table.first ? table.w * 62 / 100 : table.w;
    free(rowLeft);
    rowLeft = malloc(table.h * 2 * sizeof(int));
    measured = rowLeft != 0;
    if (!measured) return;
    rowRight = rowLeft + table.h;
    for (y = 0; y < table.h; y++) {
        rowLeft[y] = table.w; rowRight[y] = -1;
        for (x = 0; x < end; x++)
            if (seen_at(x, y)) { if (x < rowLeft[y]) rowLeft[y] = x; rowRight[y] = x; }
    }
    outline = seen_area(0, end);
    outline.top = 0; outline.bottom = table.h;
    lineCount = 0;
    if (!table.first) {                /* some labels reach a little past the outline */
        InflateRect(&outline, table.w / 70, 0);
        if (outline.left < 0) outline.left = 0;
        if (outline.right > table.w) outline.right = table.w;
        return;
    }
    panel = seen_area(end, table.w);
    {
        RECT numbers = both(table.score, table.player), texts = both(table.upper, table.lower);
        compact = both(line_around(numbers), line_around(texts));
        if (IsRectEmpty(&table.lower)) { hide_lines(line_around(numbers)); hide_lines(line_around(texts)); }
    }
}
int view_measured(void) { return measured; }
void view_players(int n)  { table.players = n; }

/* ---------- only what is written in the panel ---------- */
enum { NUMBER, SCORE, UPPER, LOWER, WRITTEN };
static DWORD *lettersFrom, *letters;   /* the part of the game's picture, and the result */
static RECT   written[WRITTEN];        /* in the game's picture */
static int    lettersPlayers;

static void find_letters(int which, RECT box, BYTE *distance)
{
    RECT r = { table.w, table.h, 0, 0 };
    int x, y, w = wide(&compact);
    if (!IntersectRect(&box, &box, &compact)) return;
    for (y = box.top; y < box.bottom; y++)
        for (x = box.left; x < box.right; x++)
            if (seen_at(x, y)) {
                distance[(y - compact.top) * w + x - compact.left] = 0;
                if (x < r.left) r.left = x;
                if (x >= r.right) r.right = x + 1;
                if (y < r.top) r.top = y;
                r.bottom = y + 1;
            }
    if (r.right > r.left) written[which] = r;
}
/* Returns 1 when something else is written. */
static int read_letters(void)
{
    enum { FAR_ = 5 };                 /* how close to a letter: 0 part of one, 5 further away */
    static const BYTE shade[] = { 255, 255, 255, 190, 80, 0 };
    int w = wide(&compact), h = high(&compact), n = w * h, x, y, i, step, same = 1;
    BYTE *distance, *dotted;
    DWORD plain = 0, made = 0xff000000;
    if (w < 3 || h < 3) return 0;
    if (!letters) {
        letters = malloc((size_t)n * 8);
        if (!letters) return 0;
        lettersFrom = letters + n;
        same = 0;
    }
    for (y = 0; same && y < h; y++)
        same = !memcmp(lettersFrom + y * w, table.px + (compact.top + y) * table.w + compact.left, w * 4);
    if (same && lettersPlayers == table.players) return 0;
    if (!(distance = malloc((size_t)n * 2))) return 0;
    lettersPlayers = table.players;
    for (y = 0; y < h; y++)
        memcpy(lettersFrom + y * w, table.px + (compact.top + y) * table.w + compact.left, w * 4);
    dotted = distance + n;
    memset(distance, FAR_, n);
    memset(written, 0, sizeof written);
    if (table.players > 1) find_letters(NUMBER, table.player, distance);   /* says nothing in a game for one */
    find_letters(SCORE, table.score, distance);
    find_letters(UPPER, table.upper, distance);
    find_letters(LOWER, table.lower, distance);
    /* the letters are finely dotted, which only looks solid on black */
    memcpy(dotted, distance, n);
    for (y = 1; y < h - 1; y++)
        for (x = 1; x < w - 1; x++) {
            int next[4], k, count = 0;
            i = y * w + x;
            if (!dotted[i]) continue;
            next[0] = i - 1; next[1] = i + 1; next[2] = i - w; next[3] = i + w;
            for (k = 0; k < 4; k++) if (!dotted[next[k]]) { count++; letters[i] = lettersFrom[next[k]]; }
            if (count >= 3) distance[i] = 0;
        }
    for (y = 0; y < h; y++) for (x = 0; x < w; x++) if (!dotted[y * w + x]) letters[y * w + x] = lettersFrom[y * w + x];
    for (step = 1; step < FAR_; step++)
        for (y = 0; y < h; y++)
            for (x = 0; x < w; x++) {
                int nx, ny;
                if (distance[y * w + x] != step - 1) continue;
                for (ny = y > 0 ? y - 1 : 0; ny <= y + 1 && ny < h; ny++)
                    for (nx = x > 0 ? x - 1 : 0; nx <= x + 1 && nx < w; nx++)
                        if (distance[ny * w + nx] > step) distance[ny * w + nx] = (BYTE)step;
            }
    for (i = 0; i < n; i++) {
        /* the table's own colour but brighter, with a dark edge, to be readable on any part
         * of the table; what is dim stays dimmer, which is how Skulduggery shows a choice */
        int part[3], k, top = 1;
        double bright;
        if (distance[i]) { letters[i] = (DWORD)shade[distance[i]] << 24; continue; }
        if (letters[i] == plain) { letters[i] = made; continue; }   /* there are only a few colours */
        plain = letters[i];
        for (k = 0; k < 3; k++) { part[k] = letters[i] >> (k * 8) & 255; if (part[k] > top) top = part[k]; }
        bright = 255 * pow(top / 255.0, 0.35);
        letters[i] = 0xff000000;
        for (k = 0; k < 3; k++) letters[i] |= (DWORD)(bright * pow((double)part[k] / top, 1.3)) << (k * 8);
        made = letters[i];
    }
    free(distance);
    return 1;
}

/* ---------- where everything goes ---------- */
/* How far the table reaches on screen between two heights. */
static void table_edges(const Area *a, double top, double bottom, double *left, double *right)
{
    double scale = a->h / table.h;
    int y, last;
    *left = a->x + a->w; *right = a->x;
    if (bottom < a->y || top > a->y + a->h) return;
    y = (int)between((top - a->y) / scale, 0, table.h - 1);
    last = (int)between((bottom - a->y) / scale, 0, table.h - 1);
    for (; y <= last; y++) {
        if (rowRight[y] < rowLeft[y]) continue;
        *left = least(*left, a->x + (rowLeft[y] - outline.left) * scale);
        *right = most(*right, a->x + (rowRight[y] + 1 - outline.left) * scale);
    }
}
/* The largest panel with its top right corner at right, top that stays clear of the table
 * and above bottom. It covers the table only when it would get narrower than minWidth. */
static Area fit_panel(const RECT *part, const Area *a, double right, double top, double bottom,
                      double maxWidth, double minWidth, double gap)
{
    double aspect = (double)high(part) / wide(part), w = least(maxWidth, (bottom - top) / aspect);
    double tableLeft, tableRight;
    Area r;
    for (; w > minWidth; w -= 1) {
        table_edges(a, top, top + w * aspect, &tableLeft, &tableRight);
        if (right - w >= tableRight + gap) break;
    }
    r.x = right - w; r.y = top; r.w = w; r.h = w * aspect;
    return r;
}

/* The Small backbox: the texts at the table's top left, the score at its top right. */
static struct { int shown; double left, right, minLeft, maxRight, top, scale, gap; } row;
static void place_row_text(int which, double x)
{
    enum { EDGE = 4 };
    RECT r = written[which], all = compact;
    if (IsRectEmpty(&r)) return;
    InflateRect(&r, EDGE, EDGE);
    IntersectRect(&r, &r, &all);
    x += (r.left - written[which].left) * row.scale;
    add(letters, wide(&compact), rect(r.left - compact.left, r.top - compact.top, wide(&r), high(&r)),
        x, row.top + (r.top - written[which].top) * row.scale, row.scale, 1, 0);
}
static void place_row(void)
{
    int first = IsRectEmpty(&table.lower) ? UPPER : LOWER;
    double number = IsRectEmpty(&written[NUMBER]) ? 0 : wide(&written[NUMBER]) * row.scale + row.gap * 3;
    double firstWidth = wide(&written[first]) * row.scale;
    double x = most(row.left - row.gap - firstWidth, row.minLeft);
    double score = least(row.right + row.gap, row.maxRight - number - wide(&written[SCORE]) * row.scale);
    int i;
    if (fixedPieces < pieces) for (i = fixedPieces; i < pieces; i++) change(&piece[i].to);
    empty_pieces(fixedPieces);
    place_row_text(first, x);
    place_row_text(NUMBER, score);     /* apart, so that "1 0" is not read as ten */
    place_row_text(SCORE, score + number);
    if (first != UPPER) {
        double w = wide(&written[UPPER]) * row.scale;
        place_row_text(UPPER, most(least((row.left + row.right - w) / 2, score - row.gap - w), x + firstWidth + row.gap));
    }
    for (i = fixedPieces; i < pieces; i++) change(&piece[i].to);
}

/* Full Tilt! 2: beside the table at about their original heights, as far out as the screen
 * allows; over a larger table on a dark ground. */
static Text   text[MAX_TEXTS];
static int    texts;
static double pictureX, pictureY, pictureScale;       /* of the whole table, not zoomed */
static void place_texts(void)
{
    double gap = 8 * unit, zoomed = settings_get(SET_ZOOM) > 0 || height > width;
    int i, side;
    for (i = fixedPieces; i < pieces; i++) change(&piece[i].to);
    empty_pieces(fixedPieces);
    for (side = 0; side < 2; side++) { /* player, score and ball at the right, the rest at the left */
        int order[MAX_TEXTS], n = 0, k, first;
        double tops[MAX_TEXTS], outer = side ? width - gap : gap, scale, margin, bottom = pictureY, widest = 1;
        for (i = 0; i < texts; i++) {
            if ((text[i].x > table.w / 2) != side) continue;
            for (k = n++; k > 0 && text[order[k - 1]].y > text[i].y; k--) order[k] = order[k - 1];
            order[k] = i;
            widest = most(widest, text[i].w);
        }
        margin = side ? outer - (pictureX + table.w * pictureScale) : pictureX - outer;
        scale = between((margin + 180 * pictureScale) / 216, pictureScale, pictureScale * 1.6);
        if (zoomed) scale = least(scale, width * 0.16 / widest);
        for (k = 0; k < n; k++) {
            tops[k] = most(pictureY + text[order[k]].y * pictureScale, bottom);
            bottom = tops[k] + text[order[k]].h * scale;
        }
        for (k = n; k-- > 0;)
            tops[k] = least(tops[k], (k + 1 < n ? tops[k + 1] : height - gap) - text[order[k]].h * scale);
        for (first = 0; zoomed && first < n; first = k) {      /* lines that belong together share one */
            double w = 0, end = 0, top = tops[first] - gap / 2;
            for (k = first; k < n && (k == first || tops[k] < end + gap * 2); k++) {
                w = most(w, text[order[k]].w * scale);
                end = tops[k] + text[order[k]].h * scale;
            }
            add(0, 0, rect(0, 0, (int)(w + gap), (int)(end + gap / 2 - top)),
                (side ? outer - w : outer) - gap / 2, top, 1, 1, 0xaa000000);
        }
        for (k = 0; k < n; k++) {
            const Text *t = &text[order[k]];
            add(t->px, t->w, rect(0, 0, t->w, t->h), side ? outer - t->w * scale : outer, tops[k], scale, 1, 0);
        }
    }
    for (i = fixedPieces; i < pieces; i++) change(&piece[i].to);
}
void view_texts(const Text *t, int n)
{
    texts = n < MAX_TEXTS ? n : MAX_TEXTS;
    memcpy(text, t, texts * sizeof *t);
    if (measured && px && !table.first) place_texts();
}

int view_text_count(void) { return texts; }

static void free_screen(void)
{
    empty_pieces(0);
    if (dc) { SelectObject(dc, oldBmp); DeleteObject(bmp); DeleteDC(dc); }
    dc = 0; px = 0; changes = 0;
}
void view_free(void)
{
    free_screen();
    free(letters); letters = 0;
    texts = 0; measured = 0;
}
static int make_screen(int w, int h)
{
    BITMAPINFO bi;
    if (px && w == width && h == height) return 1;
    free_screen();
    memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
    if (!(dc = CreateCompatibleDC(0))) return 0;
    bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, (void **)&px, 0, 0);
    if (!bmp) { DeleteDC(dc); dc = 0; px = 0; return 0; }
    oldBmp = SelectObject(dc, bmp);
    width = w; height = h;
    return 1;
}
/* The table in the middle of the screen, or as far left of it as shift says; zoomed, its
 * lower edge stays at the bottom so that the flippers are always in sight, and they are in
 * the middle, which they reach within the first fifth of the slider. */
static void place_board(double zoom, double shift)
{
    double scale = least((double)width / wide(&outline), (double)height / table.h);
    double soon = least((zoom - 1) * 10, 1), middle = width / 2.0, x, y, left, right;
    Area a;
    a.w = wide(&outline) * scale; a.h = table.h * scale;
    a.x = (width - a.w) / 2;
    a.y = height >= width ? height - a.h : (height - a.h) / 2;
    if (!table.first) {                /* things stick out at the sides; the lower edge looks like the middle */
        table_edges(&a, a.y + a.h * 0.93, a.y + a.h, &left, &right);
        if (left < right) a.x = between(a.x + (width - left - right) / 2, 0, most(width - a.w, 0));
    }
    a.x -= shift * (1 - soon);
    pictureX = a.x - outline.left * scale; pictureY = a.y; pictureScale = scale;
    x = a.x + (table.flippers - outline.left) * scale;     /* the flippers */
    y = a.y + a.h;
    board.x = middle + (a.x - middle) * zoom - (x - middle) * zoom * soon;
    board.y = y - a.h * zoom;
    board.w = a.w * zoom; board.h = a.h * zoom;
    boardScale = scale * zoom;
}
static int layout(int w, int h)
{
    double zoom = 1 + settings_get(SET_ZOOM) / 200.0, edge, gap, right, top, bottom, natural, shift, room;
    int style = settings_get(SET_BACKBOX), i;
    RECT all;
    if (!measured || w < 2 || h < 2 || !make_screen(w, h)) return 0;
    unit = least(w, h) / 440.0;
    edge = 10 * unit; gap = 6 * unit;
    right = w - edge; top = edge; bottom = h - edge;
    empty_pieces(0);
    changes = 0;
    all = rect(0, 0, w, h);
    change(&all);
    row.shown = 0;
    place_board(zoom, 0);
    if (!table.first) {
        add(table.px, table.w, rect(0, 0, table.w, table.h), board.x - outline.left * boardScale, board.y, boardScale, 0, 0);
        fixedPieces = pieces;
        place_texts();
        return 1;
    }
    if (style == BACKBOX_SMALL) {
        double unused, line = high(&table.score);
        add(table.px, table.w, outline, board.x, board.y, boardScale, 0, 0);
        fixedPieces = pieces;
        row.shown = 1;
        row.scale = 19 * unit / line; row.gap = line * row.scale / 2;
        row.top = top; row.minLeft = edge; row.maxRight = right;
        table_edges(&board, top, top + high(&table.upper) * row.scale, &row.left, &unused);
        table_edges(&board, top, top + line * row.scale, &unused, &row.right);
        read_letters();
        place_row();
        return 1;
    }
    {
        const RECT *part = style == BACKBOX_TEXT ? &compact : &panel;
        double minWidth = zoom > 1 ? w * 0.14 : 8, scale;
        Area p;
        natural = wide(part) * pictureScale;
        room = pictureX + outline.left * pictureScale;     /* left of the table */
        /* a screen that is not wide enough for both has the table a little to the left */
        for (shift = 0; ; shift += 8) {
            place_board(zoom, least(shift, room));
            p = fit_panel(part, &board, least(right, pictureX + outline.right * pictureScale + gap * 4 + natural),
                          top, h > w ? h / 2 : bottom, natural, minWidth, gap);
            if (p.w >= natural * 0.85 || shift >= room || h > w) break;
        }
        add(table.px, table.w, outline, board.x, board.y, boardScale, 0, 0);
        scale = p.w / wide(part);
        if (style == BACKBOX_TEXT) {
            read_letters();
            add(letters, wide(&compact), rect(0, 0, wide(&compact), high(&compact)), p.x, p.y, scale, 1, 0);
        } else {
            add(table.px, table.w, *part, p.x, p.y, scale, 0, 0);
            for (i = 0; i < lineCount; i++) {
                RECT l = lines[i];
                add(0, 0, rect(0, 0, (int)ceil(wide(&l) * scale), (int)ceil(high(&l) * scale)),
                    p.x + (l.left - part->left) * scale, p.y + (l.top - part->top) * scale, 1, 1, 0xff000000);
            }
        }
        fixedPieces = pieces;
    }
    return 1;
}

int view_layout(int w, int h)
{
    int i, ok = layout(w, h);
    for (i = 0; i < balls; i++) place_ball(&ball[i]);
    return ok;
}

/* ---------- showing it ---------- */
void view_changed(int x0, int y0, int x1, int y1)
{
    RECT r = { x0, y0, x1, y1 }, c, to;
    int i;
    if (!px) return;
    for (i = 0; i < pieces; i++) {
        const Piece *p = &piece[i];
        if (p->px != table.px || !IntersectRect(&c, &r, &p->from)) continue;
        to.left = (int)floor(p->x + (c.left - 1 - p->from.left) * p->scale) - 1;
        to.top = (int)floor(p->y + (c.top - 1 - p->from.top) * p->scale) - 1;
        to.right = (int)ceil(p->x + (c.right + 1 - p->from.left) * p->scale) + 1;
        to.bottom = (int)ceil(p->y + (c.bottom + 1 - p->from.top) * p->scale) + 1;
        if (IntersectRect(&to, &to, &p->to)) change(&to);
    }
    if (table.first && settings_get(SET_BACKBOX) != BACKBOX_FULL && IntersectRect(&c, &r, &compact) && read_letters()) {
        if (row.shown) place_row();
        else for (i = 0; i < pieces; i++) if (piece[i].px == letters) change(&piece[i].to);
    }
}
void view_balls(const Ball *b, int n)
{
    int i, bytes;
    for (i = 0; i < n || i < balls; i++) {
        Shown *s = &ball[i];
        RECT before = s->to, both_;
        if (i >= n) { change(&before); SetRectEmpty(&s->to); s->b.w = 0; continue; }
        bytes = b[i].w * b[i].h * 4;
        if (i < balls && s->b.x == b[i].x && s->b.y == b[i].y && s->b.w == b[i].w && s->b.h == b[i].h &&
            s->b.px && !memcmp(s->b.px, b[i].px, bytes) && !memcmp(s->b.clear, b[i].clear, bytes)) continue;
        if (i >= balls) SetRectEmpty(&before);
        free(s->b.px);
        s->b = b[i];
        if ((s->b.px = malloc(bytes * 2)) != 0) {
            memcpy(s->b.px, b[i].px, bytes);
            s->b.clear = s->b.px + b[i].w * b[i].h;
            memcpy(s->b.clear, b[i].clear, bytes);
        }
        place_ball(s);
        if (IntersectRect(&both_, &before, &s->to)) { UnionRect(&both_, &before, &s->to); change(&both_); }
        else { change(&before); change(&s->to); }
    }
    balls = n;
}
int view_waiting(void) { return changes; }
void view_show(HDC to, int x, int y, int everything)
{
    int i;
    if (!px) return;
    for (i = 0; i < changes; i++) {
        const RECT *r = &changed[i];
        draw(r);
        if (!everything) BitBlt(to, x + r->left, y + r->top, wide(r), high(r), dc, r->left, r->top, SRCCOPY);
    }
    changes = 0;
    if (everything) BitBlt(to, x, y, width, height, dc, 0, 0, SRCCOPY);
}
void view_to_table(int *x, int *y)
{
    if (!px || boardScale <= 0) return;
    *x = (int)floor((*x - board.x) / boardScale) + outline.left;
    *y = (int)floor((*y - board.y) / boardScale);
}
