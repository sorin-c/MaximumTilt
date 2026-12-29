#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "controls.h"
#include "settings.h"

static const struct { const char *name; int usual, low, high; } option[SETTINGS] = {
    { "layout", LAYOUT_ORIGINAL, LAYOUT_ORIGINAL, LAYOUT_CENTERED },
    { "backbox", BACKBOX_FULL, BACKBOX_FULL, BACKBOX_TEXT },
    { "show_frame_rate", 0, 0, 1 }, { "vibration", 1, 0, 1 }, { "vibration_strength", 2, 1, 3 } };
static int value[SETTINGS], saved[SETTINGS];
static const char where[] = "Software\\MaximumTilt";

void settings_load(void)
{
    char path[MAX_PATH + 32];
    int i;
    controls_file(path);
    for (i = 0; i < SETTINGS; i++) {
        value[i] = (int)GetPrivateProfileIntA("options", option[i].name, option[i].usual, path);
        if (value[i] < option[i].low || value[i] > option[i].high) value[i] = option[i].usual;
        saved[i] = value[i];
    }
}
int settings_get(int i) { return value[i]; }
void settings_set(int i, int v)
{
    value[i] = v < option[i].low ? option[i].low : v > option[i].high ? option[i].high : v;
}
void settings_save(void)
{
    char path[MAX_PATH + 32], text[16];
    int i;
    controls_file(path);
    for (i = 0; i < SETTINGS; i++) {
        if (value[i] == saved[i]) continue;
        wsprintfA(text, "%d", value[i]);
        if (WritePrivateProfileStringA("options", option[i].name, text, path)) saved[i] = value[i];
    }
}

void settings_last_name(char *out, int size)
{
    HKEY k;
    DWORD type, n = size - 1;
    out[0] = 0;
    if (RegOpenKeyExA(HKEY_CURRENT_USER, where, 0, KEY_QUERY_VALUE, &k)) return;
    if (RegQueryValueExA(k, "LastName", 0, &type, (BYTE *)out, &n) || type != REG_SZ) n = 0;
    out[n] = 0;
    RegCloseKey(k);
}
void settings_remember_name(const char *name)
{
    HKEY k;
    if (!*name || RegCreateKeyExA(HKEY_CURRENT_USER, where, 0, 0, 0, KEY_SET_VALUE, 0, &k, 0)) return;
    RegSetValueExA(k, "LastName", 0, REG_SZ, (const BYTE *)name, lstrlenA(name) + 1);
    RegCloseKey(k);
}
