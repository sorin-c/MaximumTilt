/* Full Tilt! 2's CD music, played from files instead of the disc.
 *
 * The game looks for a CD-ROM drive holding a disc named PINBALL2 and plays its
 * audio tracks through MCI. When CDMusic\Track02.wav and so on exist beside the
 * table's folder (or in it), we stand in for that drive and for the CD player.
 * A thread of our own does the playing, so that starting a track never makes
 * the game stutter. Like the MIDI music, a stopped track is held, and goes on
 * from there if the game asks for the same one next. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <string.h>
#include "cdmusic.h"

#define DRIVE    "?:\\"                /* a drive name that cannot really exist */
#define DEVICE   0x4d54                /* our MCI device number */
#define LAST     99                    /* highest track a CD can have */
#define HOLD     (-1)                  /* fall silent, ready to go on */
#define STOP     0
#define BUFFERS  4
#define BUFSIZE  (44100 * 4 / 10)      /* a tenth of a second */

static char folder[MAX_PATH + 32];     /* holding the tracks, with the final backslash */
static CRITICAL_SECTION lock;          /* guards the four below */
static int  request;                   /* counts up with each play or stop */
static int  wantFrom, wantTo;          /* tracks from..to-1, or HOLD or STOP and 0 */
static HWND wantTell;                  /* window to tell when they have played */
static HANDLE wake;                    /* a request was made, or a buffer is free */

/* ---------- playing thread ---------- */
static HWAVEOUT out;
static WAVEFORMATEX outFormat;
static WAVEHDR head[BUFFERS];
static BYTE    data[BUFFERS][BUFSIZE];
static HANDLE  file = INVALID_HANDLE_VALUE;
static DWORD   left;                   /* bytes of the track still to read */

static void close_file(void)
{
    if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
    file = INVALID_HANDLE_VALUE;
}
static int read_exact(void *p, DWORD n)
{
    DWORD got;
    return ReadFile(file, p, n, &got, 0) && got == n;
}
static int open_out(const WAVEFORMATEX *f)
{
    int i;
    if (out && !memcmp(f, &outFormat, sizeof *f)) return 1;
    if (out) {
        waveOutReset(out);
        for (i = 0; i < BUFFERS; i++) waveOutUnprepareHeader(out, &head[i], sizeof head[i]);
        waveOutClose(out); out = 0;
    }
    if (waveOutOpen(&out, WAVE_MAPPER, f, (DWORD_PTR)wake, 0, CALLBACK_EVENT)) { out = 0; return 0; }
    outFormat = *f;
    memset(head, 0, sizeof head);
    for (i = 0; i < BUFFERS; i++) {
        head[i].lpData = (LPSTR)data[i];
        head[i].dwBufferLength = BUFSIZE;
        if (waveOutPrepareHeader(out, &head[i], sizeof head[i])) { waveOutClose(out); out = 0; return 0; }
        head[i].dwFlags |= WHDR_DONE;  /* free to fill */
    }
    return 1;
}
/* Opens a PCM .wav and leaves the file at the start of its sound. */
static int open_track(int track)
{
    char path[MAX_PATH + 64];
    DWORD h[3], c[2];
    WAVEFORMATEX f;
    int known = 0;
    close_file();
    wsprintfA(path, "%sTrack%02d.wav", folder, track);
    file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING,
                       FILE_FLAG_SEQUENTIAL_SCAN, 0);
    if (file == INVALID_HANDLE_VALUE) return 0;
    if (read_exact(h, 12) && h[0] == 0x46464952 && h[2] == 0x45564157)       /* RIFF, WAVE */
        while (read_exact(c, 8)) {
            if (c[0] == 0x20746d66 && c[1] >= 16 && c[1] < 0x10000) {        /* fmt */
                memset(&f, 0, sizeof f);
                if (!read_exact(&f, 16)) break;
                known = f.wFormatTag == WAVE_FORMAT_PCM && f.nBlockAlign;
                SetFilePointer(file, (c[1] - 16 + 1) & ~1, 0, FILE_CURRENT);
            } else if (c[0] == 0x61746164) {                                 /* data */
                if (!known || !open_out(&f)) break;
                left = c[1];
                return 1;
            } else SetFilePointer(file, (c[1] + 1) & ~1, 0, FILE_CURRENT);
        }
    close_file();
    return 0;
}
static DWORD WINAPI player(void *unused)
{
    int seen = 0, track = 0, to = 0, busy = 0, i;
    int from = 0, held = 0;            /* what was asked for; it is waiting to go on */
    HWND tell = 0;
    (void)unused;
    for (;;) {
        int fresh = 0, askFrom = 0, askTo = 0;
        WaitForSingleObject(wake, INFINITE);
        EnterCriticalSection(&lock);
        if (seen != request) {
            fresh = 1; seen = request;
            askFrom = wantFrom; askTo = wantTo;
            if (askFrom > 0) tell = wantTell;
        }
        LeaveCriticalSection(&lock);
        if (fresh && busy && askFrom == HOLD) {
            if (out && !held) waveOutPause(out);
            held = 1;
        } else if (fresh && busy && askFrom == from && askTo == to &&
                   !(held && out && waveOutRestart(out))) {
            held = 0;                            /* it goes on */
        } else if (fresh) {
            if (out) {
                waveOutReset(out);               /* silence, and every buffer is free */
                if (held) waveOutRestart(out);
            }
            held = 0;
            close_file();
            from = track = askFrom; to = askTo;
            busy = track > 0 && open_track(track);
        }
        if (!busy || held || !out) continue;
        for (i = 0; i < BUFFERS; i++) {
            DWORD n, got = 0;
            if (!(head[i].dwFlags & WHDR_DONE)) continue;
            while (file != INVALID_HANDLE_VALUE && !got) {
                n = left < BUFSIZE ? left : BUFSIZE;
                n -= n % outFormat.nBlockAlign;
                if (n && ReadFile(file, data[i], n, &got, 0) && got) left -= got;
                else {                           /* track over: on to the next, if any */
                    got = 0;
                    if (++track >= to || !open_track(track)) close_file();
                    else if (!(head[i].dwFlags & WHDR_DONE)) break;
                }
            }
            if (!got) break;
            head[i].dwBufferLength = got;
            head[i].dwFlags &= ~WHDR_DONE;
            if (waveOutWrite(out, &head[i], sizeof head[i])) { head[i].dwFlags |= WHDR_DONE; break; }
        }
        if (file == INVALID_HANDLE_VALUE) {      /* wait for the last buffers to play */
            for (i = 0; i < BUFFERS && head[i].dwFlags & WHDR_DONE; i++) ;
            if (i == BUFFERS) {
                busy = 0;
                EnterCriticalSection(&lock);     /* say nothing if it was stopped meanwhile */
                if (seen == request && tell)
                    PostMessageA(tell, MM_MCINOTIFY, MCI_NOTIFY_SUCCESSFUL, DEVICE);
                LeaveCriticalSection(&lock);
            }
        }
    }
    return 0;
}
static void ask(int from, int to, HWND tell)
{
    static HANDLE thread;
    if (!thread) {
        DWORD id;
        thread = CreateThread(0, 0, player, 0, 0, &id);
        if (thread) SetThreadPriority(thread, THREAD_PRIORITY_ABOVE_NORMAL);
    }
    EnterCriticalSection(&lock);
    request++; wantFrom = from; wantTo = to; wantTell = tell;
    LeaveCriticalSection(&lock);
    SetEvent(wake);
}

/* ---------- what the game sees ---------- */
int cdmusic_init(HINSTANCE self)
{
    static const char *const where[] = { "CDMusic\\", "..\\CDMusic\\" };
    char base[MAX_PATH], path[MAX_PATH + 64], *p;
    int i;
    if (!GetModuleFileNameA(self, base, MAX_PATH) || !(p = strrchr(base, '\\'))) return 0;
    p[1] = 0;
    for (i = 0; i < 2; i++) {
        wsprintfA(folder, "%s%s", base, where[i]);
        wsprintfA(path, "%sTrack02.wav", folder);
        if (GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES) {
            InitializeCriticalSection(&lock);
            wake = CreateEventA(0, FALSE, FALSE, 0);
            return wake != 0;
        }
    }
    return 0;
}

DWORD WINAPI cdmusic_mciSendCommandA(MCIDEVICEID dev, UINT msg, DWORD_PTR flags, DWORD_PTR param)
{
    if (msg == MCI_OPEN) {
        MCI_OPEN_PARMSA *o = (MCI_OPEN_PARMSA *)param;
        if ((flags & MCI_OPEN_TYPE) && !(flags & MCI_OPEN_TYPE_ID) &&
            !lstrcmpiA(o->lpstrDeviceType, "cdaudio")) {
            o->wDeviceID = DEVICE;
            return 0;
        }
    } else if (dev == DEVICE) {
        if (msg == MCI_PLAY) {         /* tracks are the low byte: the game asks for TMSF */
            MCI_PLAY_PARMS *q = (MCI_PLAY_PARMS *)param;
            ask(flags & MCI_FROM ? MCI_TMSF_TRACK(q->dwFrom) : 1,
                flags & MCI_TO ? MCI_TMSF_TRACK(q->dwTo) : LAST + 1,
                flags & MCI_NOTIFY ? (HWND)q->dwCallback : 0);
        } else if (msg == MCI_STOP || msg == MCI_PAUSE) ask(HOLD, 0, 0);
        else if (msg == MCI_CLOSE) ask(STOP, 0, 0);
        return 0;
    }
    return mciSendCommandA(dev, msg, flags, param);
}
DWORD WINAPI cdmusic_GetLogicalDriveStringsA(DWORD size, LPSTR text)
{
    if (size < sizeof DRIVE + 1) return sizeof DRIVE + 1;
    memcpy(text, DRIVE "\0", sizeof DRIVE + 1);
    return sizeof DRIVE;
}
UINT WINAPI cdmusic_GetDriveTypeA(LPCSTR root)
{
    return root && !lstrcmpA(root, DRIVE) ? DRIVE_CDROM : GetDriveTypeA(root);
}
BOOL WINAPI cdmusic_GetVolumeInformationA(LPCSTR root, LPSTR name, DWORD size, LPDWORD serial,
    LPDWORD maxlen, LPDWORD flags, LPSTR fs, DWORD fssize)
{
    if (root && !lstrcmpA(root, DRIVE)) {
        if (name && size) lstrcpynA(name, "PINBALL2", size);
        return TRUE;
    }
    return GetVolumeInformationA(root, name, size, serial, maxlen, flags, fs, fssize);
}
