/* The games' MIDI music, played from a thread of its own.
 *
 * To start a tune the game opens a MIDI stream, hands over the whole tune and
 * lets it run, looping for ever; to stop it, it resets and closes the stream.
 * Windows can take a tenth of a second over each, and the game stood still
 * meanwhile. Here the game only leaves a note of what it wants, and our thread
 * does the slow part. The tune is copied, so the game may free its own copy.
 *
 * The game stops the music whenever it pauses and starts the same tune afresh
 * afterwards. We note how far a stopped tune had got, and when the next one asked
 * for is the same it goes on from there, on a new stream: pausing and restarting
 * a stream does not do this dependably. Another tune starts from the beginning.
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

typedef struct Part { struct Part *next; int once; MIDIHDR hdr; BYTE data[1]; } Part;
typedef struct {
    MIDIPROPTIMEDIV div;
    Part *first, *last;                /* in playing order */
    Part *lead;                        /* played once before the others, or 0 */
    DWORD sum;                         /* tells tunes apart */
} Tune;
typedef struct { Part *part; DWORD at, wait; } Place;    /* next event, ticks until it */

static CRITICAL_SECTION lock;          /* guards the three below */
static int   request;                  /* counts up with each start and stop */
static Tune *wantTune;                 /* not yet taken by the thread; 0 = silence */
static int   wantPause;
static HANDLE wake;                    /* a request was made, or a part has been played */
static HANDLE quiet;                   /* set while nothing plays and nothing is asked */

static Tune *filling;                  /* what the game is handing over (its thread only) */
static int   asked;                    /* it last asked for a tune, not silence (same) */

static Part *part_new(const void *data, DWORD n)
{
    Part *p = calloc(1, sizeof *p + n);
    if (!p) return 0;
    if (data) memcpy(p->data, data, n);
    p->hdr.lpData = (LPSTR)p->data;
    p->hdr.dwBufferLength = p->hdr.dwBytesRecorded = n;
    return p;
}
static void lead_free(Tune *t)
{
    Part *p, *next;
    for (p = t->lead; p && p->once; p = next) { next = p->next; free(p); }
    t->lead = 0;
}
static void tune_free(Tune *t)
{
    Part *p, *next;
    if (!t) return;
    lead_free(t);
    for (p = t->first; p; p = next) { next = p->next; free(p); }
    free(t);
}

/* ---------- finding the place in a tune ----------
 * Events are three or more DWORDs: ticks to wait, a stream number, the event. */
#define EV(p, at)   ((const DWORD *)((p)->data + (at)))
static DWORD ev_size(const DWORD *e)
{
    return 12 + (e[2] & 0x80000000 ? ((e[2] & 0xffffff) + 3) & ~3 : 0);
}
static int is_tempo(DWORD e)  { return (e >> 24 & 0xbf) == MEVT_TEMPO; }
static int is_short(DWORD e)  { return (e >> 24 & 0xbf) == MEVT_SHORTMSG; }

/* Where the tune is after this many microseconds, or its start if that is unclear. */
static Place place_after(const Tune *t, double us)
{
    Place start = { t->first, 0, 0 }, w = start;
    DWORD div = t->div.dwTimeDiv, tempo = 500000;
    double round = 0;                  /* length of the round we are in */
    if (!t->first || !t->div.cbStruct || !div || div & 0x8000 || t->first->hdr.dwBytesRecorded < 12) return start;
    for (;;) {
        const DWORD *e = EV(w.part, w.at);
        double len = (double)e[0] * tempo / div;
        if (us < len) { w.wait = e[0] - (DWORD)(us * div / tempo); return w; }
        us -= len; round += len;
        if (is_tempo(e[2]) && e[2] & 0xffffff) tempo = e[2] & 0xffffff;
        w.at += ev_size(e);
        while (w.at + 12 > w.part->hdr.dwBytesRecorded) {
            w.at = 0;
            if ((w.part = w.part->next)) continue;
            if (round < 1000) return start;               /* nothing to wait for: no end */
            us -= (double)(LONGLONG)(us / round) * round; /* skip whole rounds */
            w.part = t->first; round = 0;
        }
    }
}
/* Which setting an event makes, or -1 if every one of its kind counts in turn. */
static int setting(DWORD e)
{
    int kind = e >> 4 & 15, ch = e & 15, c = e >> 8 & 127;
    if (kind == 13) return ch;                            /* channel pressure */
    if (kind == 14) return 16 + ch;                       /* pitch bend */
    if (kind != 11 || c == 0 || c == 32 || c == 6 || c == 38 || c >= 96) return -1;
    return 32 + ch * 128 + c;
}
/* Before the tune goes on, a new stream needs the instruments, volumes and tempo that
 * were set earlier in it. Then comes the rest of the part that was playing. */
static int lead_make(Tune *t, Place w)
{
    static const Part *lastPart[32 + 16 * 128];
    static DWORD lastAt[32 + 16 * 128];
    Part *p, *set, *rest;
    DWORD at, n = 0, *out;
    int pass, k;
    for (p = t->first; p != w.part; p = p->next) n += p->hdr.dwBytesRecorded;
    if (!(set = part_new(0, n + w.at + 12))) return 0;
    if (!(rest = part_new(w.part->data + w.at, w.part->hdr.dwBytesRecorded - w.at))) { free(set); return 0; }
    *(DWORD *)rest->data = w.wait;
    memset(lastPart, 0, sizeof lastPart);
    out = (DWORD *)set->data;
    for (pass = 0; pass < 2; pass++)
        for (p = t->first; p; p = p == w.part ? 0 : p->next)
            for (at = 0; at + 12 <= p->hdr.dwBytesRecorded && (p != w.part || at < w.at); at += ev_size(EV(p, at))) {
                const DWORD *e = EV(p, at);
                n = ev_size(e);
                if (is_short(e[2])) {
                    k = e[2] >> 4 & 15;
                    if (k < 11) continue;                 /* a note */
                    k = setting(e[2]);
                } else if (is_tempo(e[2]) || e[2] & 0x80000000) k = -1;
                else continue;
                if (!pass) { if (k >= 0) { lastPart[k] = p; lastAt[k] = at; } continue; }
                if (k >= 0 && (lastPart[k] != p || lastAt[k] != at)) continue;
                memcpy(out, e, n);
                out[0] = 0;
                out += n / 4;
            }
    set->hdr.dwBufferLength = set->hdr.dwBytesRecorded = (BYTE *)out - set->data;
    set->once = rest->once = 1;
    set->next = rest;
    rest->next = w.part->next ? w.part->next : t->first;
    if (set->hdr.dwBytesRecorded) t->lead = set;
    else { free(set); t->lead = rest; }
    return 1;
}

/* ---------- playing thread ---------- */
static HMIDISTRM out;
static Tune *tune;                     /* playing, or stopped and kept (out is 0) */
static Part *due;                      /* the part that finishes next */
static LARGE_INTEGER since;            /* when it last began to run */
static double played;                  /* microseconds it ran before that */

static Part *after(const Part *p) { return p->next ? p->next : tune->first; }
static void run(int on)
{
    LARGE_INTEGER now, freq;
    QueryPerformanceCounter(&now);
    if (on) { midiStreamRestart(out); QueryPerformanceCounter(&since); return; }
    QueryPerformanceFrequency(&freq);
    played += (now.QuadPart - since.QuadPart) * 1e6 / freq.QuadPart;
}
static void unprepare(Part *p)
{
    if (p->hdr.dwFlags & MHDR_PREPARED) midiOutUnprepareHeader((HMIDIOUT)out, &p->hdr, sizeof p->hdr);
    p->hdr.dwFlags = 0;
}
/* Silence. The tune is kept, and "played" says how far it got. */
static void stop(int running)
{
    Part *p;
    if (out) {
        if (running) run(0);
        midiOutReset((HMIDIOUT)out);
        for (p = tune->lead; p && p->once; p = p->next) unprepare(p);
        for (p = tune->first; p; p = p->next) unprepare(p);
        midiStreamClose(out);
        lead_free(tune);
    }
    out = 0; due = 0;
}
static int queue(Part *p)
{
    return !midiOutPrepareHeader((HMIDIOUT)out, &p->hdr, sizeof p->hdr) &&
           !midiStreamOut(out, &p->hdr, sizeof p->hdr);
}
static void start(Tune *t)
{
    UINT dev = MIDI_MAPPER;
    Part *p, *loop;
    int same = tune && tune->sum == t->sum;
    tune_free(tune);
    tune = t;
    if (!same) played = 0;
    if (!t->first) return;
    if (played > 0) lead_make(t, place_after(t, played));
    if (midiStreamOpen(&out, &dev, 1, (DWORD_PTR)wake, 0, CALLBACK_EVENT)) { out = 0; lead_free(t); return; }
    if (t->div.cbStruct) midiStreamProperty(out, (BYTE *)&t->div, MIDIPROP_SET | MIDIPROP_TIMEDIV);
    for (p = t->lead; p && p->once; p = p->next) if (!queue(p)) { stop(0); return; }
    loop = p ? p : t->first;
    p = loop;
    do { if (!queue(p)) { stop(0); return; } } while ((p = after(p)) != loop);
    due = t->lead ? t->lead : t->first;
}
static DWORD WINAPI player(void *unused)
{
    int seen = 0, paused = 1;          /* a new stream does not run yet */
    (void)unused;
    for (;;) {
        int fresh = 0, pause, i;
        Tune *t = 0;
        WaitForSingleObject(wake, out ? 50 : INFINITE);
        EnterCriticalSection(&lock);
        if (seen != request) { fresh = 1; seen = request; t = wantTune; wantTune = 0; }
        pause = wantPause;
        LeaveCriticalSection(&lock);
        if (fresh) {
            stop(!paused);
            paused = 1;
            if (t) start(t);
        }
        if (out && pause != paused) {
            if (pause) midiStreamPause(out);
            run(!pause);
            paused = pause;
        }
        /* played parts go to the back of the queue; at most each of them once */
        for (i = 0; out && due && (due->hdr.dwFlags & MHDR_DONE) && i < 1000; i++) {
            due->hdr.dwFlags &= ~MHDR_DONE;
            if (!due->once && midiStreamOut(out, &due->hdr, sizeof due->hdr)) { due = 0; break; }
            due = after(due);
        }
        EnterCriticalSection(&lock);
        if (!out && seen == request) SetEvent(quiet);
        LeaveCriticalSection(&lock);
    }
    return 0;
}
static void ask(Tune *t)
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
    request++; wantTune = t; wantPause = 0;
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
    if (!asked) WaitForSingleObject(quiet, 2000);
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
    DWORD i;
    (void)h; (void)size;
    if (!filling) return 0;
    if (!(p = part_new(hdr->lpData, hdr->dwBytesRecorded))) return MMSYSERR_NOMEM;
    for (i = 0; i < hdr->dwBytesRecorded; i++) filling->sum = (filling->sum ^ p->data[i]) * 16777619 + 1;
    if (filling->last) filling->last->next = p; else filling->first = p;
    filling->last = p;
    return 0;
}
UINT WINAPI midi_StreamRestart(HMIDISTRM h)
{
    (void)h;
    if (filling) { ask(filling); filling = 0; } else ask_pause(0);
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
    ask(0);
    if (quitting) WaitForSingleObject(quiet, 2000);
    return 0;
}
