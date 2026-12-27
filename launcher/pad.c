#include "pad.h"

typedef struct { WORD buttons; BYTE lt, rt; SHORT lx, ly, rx, ry; } Pad;
typedef struct { DWORD packet; Pad pad; } PadState;
typedef DWORD (WINAPI *GetStateFn)(DWORD, PadState *);

static DWORD stick(int x, int y)
{
    return (x < -16000 ? PAD_SLEFT : 0) | (x > 16000 ? PAD_SRIGHT : 0) |
           (y > 16000 ? PAD_SUP : 0) | (y < -16000 ? PAD_SDOWN : 0);
}
int read_pads(DWORD *down, DWORD *right)
{
    static const wchar_t *const dll[] = { L"xinput1_4.dll", L"xinput1_3.dll", L"xinput9_1_0.dll" };
    static GetStateFn get;
    static int looked, there[4];
    static DWORD lastScan;
    DWORD now = GetTickCount();
    int i, n = 0, scan = !looked || now - lastScan > 2000;     /* asking empty slots is slow */
    PadState s;
    if (!looked)
        for (looked = 1, i = 0; i < 3 && !get; i++) {
            HMODULE m = LoadLibraryW(dll[i]);
            if (m) get = (GetStateFn)(void *)GetProcAddress(m, "XInputGetState");
        }
    if (scan) lastScan = now;
    *down = 0;
    if (right) *right = 0;
    for (i = 0; get && i < 4; i++) {
        if (!there[i] && !scan) continue;
        there[i] = get(i, &s) == ERROR_SUCCESS;
        if (!there[i]) continue;
        n++;
        *down |= (s.pad.buttons & 0xf3ff) | stick(s.pad.lx, s.pad.ly) |
                 (s.pad.lt > 60 ? PAD_LT : 0) | (s.pad.rt > 60 ? PAD_RT : 0);
        if (right) *right |= stick(s.pad.rx, s.pad.ry);
    }
    return n;
}
