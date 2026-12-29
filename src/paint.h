/* Smooth shapes and text on a picture with transparency, for the menu's windows. */
#ifndef PAINT_H
#define PAINT_H
#include <windows.h>

typedef struct { HDC dc; HBITMAP bmp; HGDIOBJ old; DWORD *px; int w, h; } Canvas;   /* premultiplied ARGB */

/* Colours are 0xAARRGGBB. */
#define WHITE 0xffffffffu
DWORD paint_mix(DWORD a, DWORD b, double part);
DWORD paint_alpha(DWORD c, double alpha);

int  canvas_make(Canvas *c, int w, int h);         /* also empties it */
void canvas_free(Canvas *c);
void canvas_show(Canvas *c, HWND h, int x, int y, BYTE alpha);  /* in a layered window */

/* n colours blend into each other from left to right, or from top to bottom. */
void paint_blend(Canvas *c, double x0, double y0, double x1, double y1, double round,
                 const DWORD *color, int n, int down);
void paint_box(Canvas *c, double x0, double y0, double x1, double y1, double round, DWORD color);
void paint_ring(Canvas *c, double x0, double y0, double x1, double y1, double round, double thick, DWORD color);

enum { FONT_SMALL, FONT_MEDIUM, FONT_BODY, FONT_LARGE, FONTS };
void paint_init(HINSTANCE self);                   /* the DLL that holds the font */
void paint_fonts(double density);                  /* their size; cheap when it has not changed */
int  font_height(int font);
int  text_width(int font, const char *s);
void paint_text(Canvas *c, int font, DWORD color, double x, double y, const char *s);
/* The same, cut off with dots where it gets wider than room. */
void paint_text_in(Canvas *c, int font, DWORD color, double x, double y, double room, const char *s);

#endif
