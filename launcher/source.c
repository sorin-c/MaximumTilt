#include "source.h"
#include <stdlib.h>
#include <stdarg.h>
#include <wchar.h>
#include "../third_party/miniz/miniz.h"

enum { FOLDER, ZIP, IMAGE };
#define MAX_FILES 200000
#define MAX_DEPTH 12
#define CHUNK 65536

const wchar_t *base_name(const wchar_t *path)
{
    const wchar_t *p = wcsrchr(path, '\\');
    return p ? p + 1 : path;
}
int has_ext(const wchar_t *path, const wchar_t *ext)
{
    const wchar_t *p = wcsrchr(base_name(path), '.');
    return p && !_wcsicmp(p, ext);
}

/* ---------- progress and errors ---------- */
void job_step(Job *j, LONGLONG total, const wchar_t *fmt, ...)
{
    va_list a;
    va_start(a, fmt);
    EnterCriticalSection(&j->lock);
    _vsnwprintf(j->step, 159, fmt, a);
    LeaveCriticalSection(&j->lock);
    va_end(a);
    j->done = 0; j->total = total; j->permille = 0;
}
int job_advance(Job *j, LONGLONG bytes)
{
    j->done += bytes;
    if (j->total > 0) j->permille = (LONG)(j->done >= j->total ? 1000 : j->done * 1000 / j->total);
    if (j->cancel) { j->fatal = 1; return 0; }
    return 1;
}
int job_error(Job *j, const wchar_t *fmt, ...)
{
    va_list a;
    va_start(a, fmt);
    _vsnwprintf(j->error, 511, fmt, a);
    va_end(a);
    return 0;
}
int job_write_error(Job *j, const wchar_t *path)
{
    wchar_t why[256] = L"";
    DWORD e = GetLastError();
    FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, 0, e, 0, why, 256, 0);
    j->fatal = 1;
    return job_error(j, e == ERROR_SHARING_VIOLATION || e == ERROR_ACCESS_DENIED
        ? L"Could not write %ls.\n\nIf a table is running, close it and try again.\n\n%ls"
        : L"Could not write %ls.\n\n%ls", path, why);
}

/* ---------- streams ---------- */
static Stream *stream_new(HANDLE f)
{
    Stream *s;
    LARGE_INTEGER n;
    if (f == INVALID_HANDLE_VALUE) return 0;
    if (!GetFileSizeEx(f, &n) || !(s = calloc(1, sizeof *s))) { CloseHandle(f); return 0; }
    s->file = f; s->size = n.QuadPart;
    return s;
}
Stream *stream_open(const wchar_t *path)
{
    return stream_new(CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, 0, 0));
}
int stream_read(Stream *s, LONGLONG at, void *to, DWORD n)
{
    LARGE_INTEGER p;
    DWORD got;
    if (at < 0 || at > s->size || n > s->size - at) return 0;
    p.QuadPart = at;
    return SetFilePointerEx(s->file, p, 0, FILE_BEGIN) && ReadFile(s->file, to, n, &got, 0) && got == n;
}
void stream_close(Stream *s)
{
    if (!s) return;
    CloseHandle(s->file);
    free(s);
}

/* ---------- file lists ---------- */
static int add(Source *s, const wchar_t *path, LONGLONG size, DWORD where)
{
    if (s->count >= MAX_FILES) return 0;
    if (s->count == s->room) {
        int room = s->room ? s->room * 2 : 256;
        Entry *f = realloc(s->file, room * sizeof *f);
        if (!f) return 0;
        s->file = f; s->room = room;
    }
    if (!(s->file[s->count].path = _wcsdup(path))) return 0;
    s->file[s->count].size = size;
    s->file[s->count++].where = where;
    return 1;
}
static void walk_folder(Source *s, const wchar_t *under, int depth)
{
    wchar_t p[MAX_PATH];
    WIN32_FIND_DATAW d;
    HANDLE h;
    if (_snwprintf(p, MAX_PATH - 1, L"%ls\\%ls*", s->root, under) < 0) return;
    p[MAX_PATH - 1] = 0;
    if ((h = FindFirstFileW(p, &d)) == INVALID_HANDLE_VALUE) return;
    do {
        if (d.cFileName[0] == '.' && (!d.cFileName[1] || (d.cFileName[1] == '.' && !d.cFileName[2]))) continue;
        if (wcslen(under) + wcslen(d.cFileName) + 2 > MAX_PATH) continue;
        wcscpy(p, under); wcscat(p, d.cFileName);
        if (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (depth && !(d.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
                wcscat(p, L"\\");
                walk_folder(s, p, depth - 1);
            }
        } else if (!add(s, p, ((LONGLONG)d.nFileSizeHigh << 32) | d.nFileSizeLow, 0)) break;
    } while (FindNextFileW(h, &d));
    FindClose(h);
}
Source *source_folder(const wchar_t *path, int deep)
{
    Source *s;
    size_t n = wcslen(path);
    if (n >= MAX_PATH || !(s = calloc(1, sizeof *s))) return 0;
    s->kind = FOLDER;
    wcscpy(s->root, path);
    if (n && s->root[n - 1] == '\\') s->root[n - 1] = 0;
    walk_folder(s, L"", deep ? 6 : 0);
    return s;
}

static size_t zip_read(void *from, mz_uint64 at, void *to, size_t n)
{
    return stream_read(from, at, to, n) ? n : 0;
}
Source *source_zip(Stream *st)
{
    Source *s = calloc(1, sizeof *s);
    mz_zip_archive *z = calloc(1, sizeof *z);
    mz_uint i;
    if (!s || !z || !st) { free(s); free(z); stream_close(st); return 0; }
    s->kind = ZIP; s->stream = st; s->zip = z;
    z->m_pRead = zip_read; z->m_pIO_opaque = st;
    if (!mz_zip_reader_init(z, st->size, 0)) { free(z); s->zip = 0; source_close(s); return 0; }
    for (i = 0; i < mz_zip_reader_get_num_files(z); i++) {
        mz_zip_archive_file_stat f;
        wchar_t p[MZ_ZIP_MAX_ARCHIVE_FILENAME_SIZE], *c;
        if (!mz_zip_reader_file_stat(z, i, &f) || f.m_is_directory || f.m_is_encrypted) continue;
        if (!MultiByteToWideChar(f.m_bit_flag & 0x800 ? CP_UTF8 : 437, 0, f.m_filename, -1, p,
                                 MZ_ZIP_MAX_ARCHIVE_FILENAME_SIZE)) continue;
        for (c = p; *c; c++) if (*c == '/') *c = '\\';
        if (!add(s, p, f.m_uncomp_size, i)) break;
    }
    return s;
}

/* ---------- CD images (ISO 9660) ---------- */
static DWORD le32(const BYTE *p) { return p[0] | p[1] << 8 | p[2] << 16 | (DWORD)p[3] << 24; }

static int read_sector(Source *s, DWORD n, BYTE *to)
{
    return stream_read(s->stream, (LONGLONG)n * s->sector + s->skip, to, 2048);
}
static void walk_image(Source *s, DWORD at, DWORD size, const wchar_t *under, int depth)
{
    BYTE b[2048];
    DWORD k;
    if (size > 4 << 20) return;        /* no real folder is this big */
    for (k = 0; k < (size + 2047) / 2048; k++) {
        int o = 0;
        if (!read_sector(s, at + k, b)) return;
        while (o + 34 <= 2048 && b[o] >= 34 && o + b[o] <= 2048) {
            const BYTE *r = b + o;
            int n = r[32], i, base = (int)wcslen(under);
            wchar_t p[MAX_PATH];
            o += r[0];
            if (33 + n > r[0] || (n == 1 && r[33] < 2)) continue;  /* itself and its parent */
            if (base + n + 2 > MAX_PATH) continue;
            wcscpy(p, under);
            for (i = 0; i < n && r[33 + i] != ';'; i++) p[base + i] = r[33 + i];
            if (i && p[base + i - 1] == '.') i--;
            i += base;
            p[i] = 0;
            if (r[25] & 2) {
                if (depth) { wcscat(p, L"\\"); walk_image(s, le32(r + 2), le32(r + 10), p, depth - 1); }
            } else if (!add(s, p, le32(r + 10), le32(r + 2))) return;
        }
    }
}
Source *source_image(Stream *st)
{
    static const struct { int sector, skip; } shape[] = { { 2352, 16 }, { 2048, 0 }, { 2352, 24 }, { 2336, 8 } };
    Source *s = calloc(1, sizeof *s);
    BYTE b[2048];
    int i;
    if (!s || !st) { free(s); stream_close(st); return 0; }
    s->kind = IMAGE; s->stream = st;
    for (i = 0; i < 4; i++) {
        s->sector = shape[i].sector; s->skip = shape[i].skip;
        if (read_sector(s, 16, b) && b[0] == 1 && !memcmp(b + 1, "CD001", 5)) {
            walk_image(s, le32(b + 158), le32(b + 166), L"", MAX_DEPTH);
            return s;
        }
    }
    source_close(s);
    return 0;
}

void source_close(Source *s)
{
    int i;
    if (!s) return;
    if (s->zip) { mz_zip_reader_end(s->zip); free(s->zip); }
    stream_close(s->stream);
    for (i = 0; i < s->count; i++) free(s->file[i].path);
    free(s->file);
    free(s);
}

/* ---------- reading files ---------- */
static int copy_stream(Stream *st, Sink sink, void *to)
{
    BYTE *b = malloc(CHUNK);
    LONGLONG at = 0;
    int ok = b != 0;
    while (ok && at < st->size) {
        DWORD n = st->size - at < CHUNK ? (DWORD)(st->size - at) : CHUNK;
        ok = stream_read(st, at, b, n) && sink(to, b, n);
        at += n;
    }
    free(b);
    return ok;
}
static Stream *open_in_folder(Source *s, int i)
{
    wchar_t p[MAX_PATH * 2];
    _snwprintf(p, MAX_PATH * 2 - 1, L"%ls\\%ls", s->root, s->file[i].path);
    p[MAX_PATH * 2 - 1] = 0;
    return stream_open(p);
}
typedef struct { Sink sink; void *to; } Pass;
static size_t zip_write(void *ctx, mz_uint64 at, const void *data, size_t n)
{
    Pass *p = ctx;
    (void)at;
    return p->sink(p->to, data, (DWORD)n) ? n : 0;
}
int source_copy(Source *s, int i, Sink sink, void *to)
{
    Entry *e = &s->file[i];
    if (s->kind == ZIP) {
        Pass p = { sink, to };
        return mz_zip_reader_extract_to_callback(s->zip, e->where, zip_write, &p, 0);
    }
    if (s->kind == FOLDER) {
        Stream *st = open_in_folder(s, i);
        int ok = st && copy_stream(st, sink, to);
        stream_close(st);
        return ok;
    } else {
        BYTE b[2048];
        LONGLONG left = e->size;
        DWORD at = e->where;
        while (left > 0) {
            DWORD n = left < 2048 ? (DWORD)left : 2048;
            if (!read_sector(s, at++, b) || !sink(to, b, n)) return 0;
            left -= n;
        }
        return 1;
    }
}

typedef struct { BYTE *data; DWORD size, room; } Memory;
static int to_memory(void *to, const void *data, DWORD n)
{
    Memory *m = to;
    if (n > m->room - m->size) return 0;
    memcpy(m->data + m->size, data, n);
    m->size += n;
    return 1;
}
BYTE *source_load(Source *s, int i, DWORD limit, DWORD *size)
{
    Memory m = { 0, 0, 0 };
    if (s->file[i].size > limit) return 0;
    m.room = (DWORD)s->file[i].size;
    if (!(m.data = calloc(1, m.room + 1))) return 0;
    if (!source_copy(s, i, to_memory, &m)) { free(m.data); return 0; }
    *size = m.size;
    return m.data;
}

typedef struct { HANDLE f; Job *j; } Temp;
static int to_temp(void *to, const void *data, DWORD n)
{
    Temp *t = to;
    DWORD w;
    if (!job_advance(t->j, n)) return 0;
    if (WriteFile(t->f, data, n, &w, 0) && w == n) return 1;
    job_write_error(t->j, t->j->temp);
    return 0;
}
Stream *source_stream(Source *s, int i, Job *j)
{
    wchar_t p[MAX_PATH];
    Temp t = { INVALID_HANDLE_VALUE, j };
    if (s->kind == FOLDER) {
        Stream *st = open_in_folder(s, i);
        if (!st) job_error(j, L"Could not open %ls.", s->file[i].path);
        return st;
    }
    if (s->kind == IMAGE) return 0;    /* an image inside an image is not a thing we need */
    job_step(j, s->file[i].size, L"Unpacking %ls", base_name(s->file[i].path));
    if (GetTempFileNameW(j->temp, L"mxt", 0, p))
        t.f = CreateFileW(p, GENERIC_READ | GENERIC_WRITE, 0, 0, CREATE_ALWAYS,
                          FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, 0);
    if (t.f == INVALID_HANDLE_VALUE) { job_write_error(j, j->temp); return 0; }
    if (!source_copy(s, i, to_temp, &t)) {
        if (!j->fatal) job_error(j, L"%ls inside the zip is damaged.", base_name(s->file[i].path));
        CloseHandle(t.f);
        return 0;
    }
    return stream_new(t.f);
}
