/* The games' MIDI music, played from a thread of its own. */
#ifndef MIDI_H
#define MIDI_H
#include <windows.h>
#include <mmsystem.h>

int  midi_init(void);
void midi_leaving(void);               /* the game is closing: finish each stop at once */

/* what the game calls instead of Windows */
UINT WINAPI midi_StreamOpen(HMIDISTRM *out, UINT *dev, DWORD n, DWORD_PTR cb, DWORD_PTR user, DWORD how);
UINT WINAPI midi_StreamProperty(HMIDISTRM h, BYTE *data, DWORD what);
UINT WINAPI midi_PrepareHeader(HMIDIOUT h, MIDIHDR *hdr, UINT size);
UINT WINAPI midi_UnprepareHeader(HMIDIOUT h, MIDIHDR *hdr, UINT size);
UINT WINAPI midi_StreamOut(HMIDISTRM h, MIDIHDR *hdr, UINT size);
UINT WINAPI midi_StreamRestart(HMIDISTRM h);
UINT WINAPI midi_StreamPause(HMIDISTRM h);
UINT WINAPI midi_OutReset(HMIDIOUT h);
UINT WINAPI midi_StreamClose(HMIDISTRM h);

#endif
