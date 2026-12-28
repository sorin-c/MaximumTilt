/* The games' MIDI music, played from a thread of its own.
 *
 * To start a tune the game opens a MIDI stream, hands over the whole tune and
 * lets it run, looping for ever; to stop it, it resets and closes the stream.
 * Windows can take a tenth of a second over each, and the game stood still
 * meanwhile. Here the game only leaves a note of what it wants, and our thread
 * does the slow part. The tune is copied, so the game may free its own copy.
 *
 * The game stops the music whenever it pauses and starts the same tune afresh
 * afterwards. We only hold a stopped tune, and when the next one asked for is the
 * same it goes on from where it was. Another tune starts from the beginning.
 *
 * The game also builds its headers in uncleared memory, leaving leftovers in
 * fields that belong to Windows, which could crash. Ours start at zero. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <stdlib.h>
#include <string.h>
#include "midi.h"

#define HANDLE_VALUE 0x4d54            /* the stream the game believes it has */

typedef struct Part { struct Part *next; MIDIHDR hdr; BYTE data[1]; } Part;
typedef struct { MIDIPROPTIMEDIV div; Part *first, *last; } Tune;

static CRITICAL_SECTION lock;          /* guards the four below */
static int   request;                  /* counts up with each start and stop */
static Tune *wantTune;                 /* not yet taken by the thread; 0 = silence */
static int   wantEnd;                  /* with silence: let go of the device as well */
static int   wantPause;
static HANDLE wake;                    /* a request was made, or a part has been played */
static HANDLE quiet;                   /* set while the device is closed and nothing is asked */

static Tune *filling;                  /* what the game is handing over (its thread only) */
static int   asked;                    /* it last asked for a tune, not silence (same) */

static void tune_free(Tune *t)
{
    Part *p, *next;
    if (!t) return;
    for (p = t->first; p; p = next) { next = p->next; free(p); }
    free(t);
}

static int tune_same(const Tune *a, const Tune *b)
{
    const Part *p, *q;
    if (memcmp(&a->div, &b->div, sizeof a->div)) return 0;
    for (p = a->first, q = b->first; p && q; p = p->next, q = q->next)
        if (p->hdr.dwBytesRecorded != q->hdr.dwBytesRecorded ||
            memcmp(p->data, q->data, p->hdr.dwBytesRecorded)) return 0;
    return !p && !q;
}

/* ---------- playing thread ---------- */
static HMIDISTRM out;
static Tune *tune;
static Part *due;                      /* the part that finishes next */

static void stop(void)
{
    Part *p;
    if (out) {
        midiOutReset((HMIDIOUT)out);
        for (p = tune->first; p; p = p->next)
            if (p->hdr.dwFlags & MHDR_PREPARED) midiOutUnprepareHeader((HMIDIOUT)out, &p->hdr, sizeof p->hdr);
        midiStreamClose(out);
    }
    out = 0; due = 0;
    tune_free(tune); tune = 0;
}
static void start(Tune *t)
{
    UINT dev = MIDI_MAPPER;
    Part *p;
    tune = t;
    if (midiStreamOpen(&out, &dev, 1, (DWORD_PTR)wake, 0, CALLBACK_EVENT)) { out = 0; stop(); return; }
    if (t->div.cbStruct) midiStreamProperty(out, (BYTE *)&t->div, MIDIPROP_SET | MIDIPROP_TIMEDIV);
    for (p = t->first; p; p = p->next)
        if (midiOutPrepareHeader((HMIDIOUT)out, &p->hdr, sizeof p->hdr) ||
            midiStreamOut(out, &p->hdr, sizeof p->hdr)) { stop(); return; }
    due = t->first;
}
/* A paused stream may leave notes sounding. Instruments and volumes stay as they are. */
static void hush(void)
{
    DWORD c;
    for (c = 0; c < 16; c++) {
        midiOutShortMsg((HMIDIOUT)out, 0x78b0 | c);       /* all sound off */
        midiOutShortMsg((HMIDIOUT)out, 0x7bb0 | c);       /* all notes off */
    }
}
static DWORD WINAPI player(void *unused)
{
    int seen = 0, paused = 1;          /* a new stream does not run yet */
    int held = 0;                      /* stopped by the game, kept for later */
    (void)unused;
    for (;;) {
        int fresh = 0, pause, end, i;
        Tune *t = 0;
        WaitForSingleObject(wake, out ? 50 : INFINITE);
        EnterCriticalSection(&lock);
        if (seen != request) { fresh = 1; seen = request; t = wantTune; wantTune = 0; }
        pause = wantPause; end = wantEnd;
        LeaveCriticalSection(&lock);
        if (fresh) {
            held = !t && !end;
            if (t && out && due && tune_same(t, tune)) {
                if (!paused || pause || !midiStreamRestart(out)) {
                    tune_free(t); t = 0;                  /* it goes on */
                    if (!pause) paused = 0;
                }
            } else if (!t && !end && !due) end = 1;       /* nothing worth keeping */
            if (t || end) { stop(); paused = 1; }
            if (t) start(t);
        }
        if (held) pause = 1;
        if (out && pause != paused) {
            if (pause) { midiStreamPause(out); hush(); } else midiStreamRestart(out);
            paused = pause;
        }
        /* played parts go to the back of the queue; at most each of them once */
        for (i = 0; out && due && (due->hdr.dwFlags & MHDR_DONE) && i < 1000; i++) {
            due->hdr.dwFlags &= ~MHDR_DONE;
            if (midiStreamOut(out, &due->hdr, sizeof due->hdr)) { due = 0; break; }
            due = due->next ? due->next : tune->first;
        }
        EnterCriticalSection(&lock);
        if (!out && seen == request) SetEvent(quiet);
        LeaveCriticalSection(&lock);
    }
    return 0;
}
static void ask(Tune *t, int end)
{
    static HANDLE thread;
    Tune *old;
    DWORD id;
    asked = t != 0;
    if (!thread) {
        thread = CreateThread(0, 0, player, 0, 0, &id);
        if (thread) SetThreadPriority(thread, THREAD_PRIORITY_ABOVE_NORMAL);
    }
    EnterCriticalSection(&lock);
    old = wantTune;
    request++; wantTune = t; wantEnd = end; wantPause = 0;
    ResetEvent(quiet);
    LeaveCriticalSection(&lock);
    tune_free(old);
    SetEvent(wake);
}
static void ask_pause(int on)
{
    EnterCriticalSection(&lock);
    wantPause = on;
    LeaveCriticalSection(&lock);
    SetEvent(wake);
}

/* ---------- what the game sees ---------- */
int midi_init(void)
{
    InitializeCriticalSection(&lock);
    wake = CreateEventA(0, FALSE, FALSE, 0);
    quiet = CreateEventA(0, TRUE, TRUE, 0);
    return wake && quiet;
}
/* An external synthesizer would hold its last notes if we left before the stop. */
static int quitting;
void midi_leaving(void)
{
    quitting = 1;
    if (!asked) { ask(0, 1); WaitForSingleObject(quiet, 2000); }
}

UINT WINAPI midi_StreamOpen(HMIDISTRM *h, UINT *dev, DWORD n, DWORD_PTR cb, DWORD_PTR user, DWORD how)
{
    (void)dev; (void)n; (void)cb; (void)user; (void)how;
    tune_free(filling);
    if (!(filling = calloc(1, sizeof *filling))) return MMSYSERR_NOMEM;
    *h = (HMIDISTRM)HANDLE_VALUE;
    return 0;
}
UINT WINAPI midi_StreamProperty(HMIDISTRM h, BYTE *data, DWORD what)
{
    (void)h;
    if (filling && what == (MIDIPROP_SET | MIDIPROP_TIMEDIV)) memcpy(&filling->div, data, sizeof filling->div);
    return 0;
}
UINT WINAPI midi_PrepareHeader(HMIDIOUT h, MIDIHDR *hdr, UINT size)
{
    (void)h; (void)hdr; (void)size;
    return 0;
}
UINT WINAPI midi_UnprepareHeader(HMIDIOUT h, MIDIHDR *hdr, UINT size)
{
    (void)h; (void)hdr; (void)size;
    return 0;
}
UINT WINAPI midi_StreamOut(HMIDISTRM h, MIDIHDR *hdr, UINT size)
{
    Part *p;
    (void)h; (void)size;
    if (!filling) return 0;
    if (!(p = calloc(1, sizeof *p + hdr->dwBytesRecorded))) return MMSYSERR_NOMEM;
    memcpy(p->data, hdr->lpData, hdr->dwBytesRecorded);
    p->hdr.lpData = (LPSTR)p->data;
    p->hdr.dwBufferLength = p->hdr.dwBytesRecorded = hdr->dwBytesRecorded;
    if (filling->last) filling->last->next = p; else filling->first = p;
    filling->last = p;
    return 0;
}
UINT WINAPI midi_StreamRestart(HMIDISTRM h)
{
    (void)h;
    if (filling) { ask(filling, 0); filling = 0; } else ask_pause(0);
    return 0;
}
UINT WINAPI midi_StreamPause(HMIDISTRM h)
{
    (void)h;
    ask_pause(1);
    return 0;
}
UINT WINAPI midi_OutReset(HMIDIOUT h)
{
    (void)h;
    return 0;                          /* the game always closes the stream next */
}
UINT WINAPI midi_StreamClose(HMIDISTRM h)
{
    (void)h;
    tune_free(filling); filling = 0;
    ask(0, quitting);
    if (quitting) WaitForSingleObject(quiet, 2000);
    return 0;
}
