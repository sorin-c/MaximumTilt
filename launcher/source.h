/* Places game files can come from: a folder, a zip, or a CD image. Each opens as a
 * flat list of files that can be read or copied out. */
#ifndef SOURCE_H
#define SOURCE_H
#include <windows.h>

/* Shared by everything that runs on the worker thread. */
typedef struct Job Job;
struct Job {
    volatile LONG cancel;
    volatile LONG permille;            /* progress of the current step, 0 to 1000 */
    wchar_t step[160];                 /* guarded by lock */
    CRITICAL_SECTION lock;
    wchar_t error[512];                /* the latest thing that went wrong */
    int fatal;                         /* stop: cancelled, or the disk cannot be written */
    wchar_t temp[MAX_PATH];            /* folder for temporary files, no final backslash */
    LONGLONG done, total;
};
void job_step(Job *j, LONGLONG total, const wchar_t *fmt, ...);
int  job_advance(Job *j, LONGLONG bytes);      /* 0 when cancelled */
int  job_error(Job *j, const wchar_t *fmt, ...);        /* always returns 0 */
int  job_write_error(Job *j, const wchar_t *path);      /* uses GetLastError(); returns 0 */

/* Random access to one file */
typedef struct Stream Stream;
struct Stream {
    HANDLE file;
    LONGLONG size;
};
Stream *stream_open(const wchar_t *path);
int  stream_read(Stream *s, LONGLONG at, void *to, DWORD n);    /* all n bytes, or 0 */
void stream_close(Stream *s);

typedef struct { wchar_t *path; LONGLONG size; DWORD where; } Entry;   /* path uses backslashes */
typedef struct {
    int kind;
    Entry *file;
    int count, room;
    Stream *stream;
    void *zip;
    int sector, skip;                  /* CD image: bytes per sector, bytes before its data */
    wchar_t root[MAX_PATH];
} Source;

Source *source_folder(const wchar_t *path, int deep);
Source *source_zip(Stream *s);         /* these two own the stream, also when they fail */
Source *source_image(Stream *s);
void source_close(Source *s);

typedef int (*Sink)(void *to, const void *data, DWORD n);       /* 0 to stop */
int   source_copy(Source *s, int i, Sink sink, void *to);
BYTE *source_load(Source *s, int i, DWORD limit, DWORD *size);  /* free() it */
Stream *source_stream(Source *s, int i, Job *j);                /* unpacks to a temporary file if it must */

const wchar_t *base_name(const wchar_t *path);
int  has_ext(const wchar_t *path, const wchar_t *ext);
#endif
