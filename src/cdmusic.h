/* Full Tilt! 2's CD music, played from files instead of the disc. */
#ifndef CDMUSIC_H
#define CDMUSIC_H
#include <windows.h>
#include <mmsystem.h>

/* Looks for the music files; 0 if there are none, and the hooks below are not
 * wanted (a real disc in a drive then works as it always did). */
int cdmusic_init(HINSTANCE self);

DWORD WINAPI cdmusic_mciSendCommandA(MCIDEVICEID dev, UINT msg, DWORD_PTR flags, DWORD_PTR param);
DWORD WINAPI cdmusic_GetLogicalDriveStringsA(DWORD size, LPSTR out);
UINT  WINAPI cdmusic_GetDriveTypeA(LPCSTR root);
BOOL  WINAPI cdmusic_GetVolumeInformationA(LPCSTR root, LPSTR name, DWORD size, LPDWORD serial,
    LPDWORD maxlen, LPDWORD flags, LPSTR fs, DWORD fssize);

#endif
