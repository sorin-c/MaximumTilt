#include "games.h"
#include <stdlib.h>
#include <stdio.h>
#include <wchar.h>
#include <shlobj.h>

const Game games[GAMES] = {
    { L"Full Tilt!", L"FullTilt1", L"FULLTILT.EXE", {
        { L"Space Cadet",    L"CADET",  L"CADET",   L"CADET.BMP",   0x314bd270 },
        { L"Skulduggery",    L"PIRATE", L"PIRATES", L"PIRATES.BMP", 0x314bd2e6 },
        { L"Dragon's Keep",  L"DRAGON", L"DRAGON",  L"DRAGON.BMP",  0x314bd33c } } },
    { L"Full Tilt! 2", L"FullTilt2", L"PINBALL2.EXE", {
        { L"Mad Scientist",  L"MAD",    L"MAD",     L"MAD.BMP",     0x9d092159 },
        { L"Alien Daze",     L"ALIEN",  L"ALIEN",   L"ALIEN.BMP",   0xa2092159 },
        { L"Captain Hero",   L"HERO",   L"HERO",    L"HERO.BMP",    0x9f1a2159 } } } };

static wchar_t root[MAX_PATH];

/* ---------- installed games ---------- */
static int exists(const wchar_t *p) { return GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES; }

static void join(wchar_t *out, const wchar_t *a, const wchar_t *b)
{
    _snwprintf(out, MAX_PATH - 1, L"%ls\\%ls", a, b);
    out[MAX_PATH - 1] = 0;
}
void games_init(void)
{
    wchar_t p[MAX_PATH], *c;
    HANDLE f;
    GetModuleFileNameW(0, root, MAX_PATH);
    if ((c = wcsrchr(root, '\\')) != 0) *c = 0;
    join(p, root, L"mxt-write-test.tmp");
    f = CreateFileW(p, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, 0);
    if (f != INVALID_HANDLE_VALUE) { CloseHandle(f); return; }
    /* somewhere like Program Files: use the player's own folder instead */
    if (SHGetFolderPathW(0, CSIDL_LOCAL_APPDATA, 0, 0, p) != S_OK) return;
    join(root, p, L"MaximumTilt");
    CreateDirectoryW(root, 0);
}
const wchar_t *games_root(void) { return root; }
void game_path(int g, wchar_t *out) { join(out, root, games[g].folder); }
void table_path(int g, int t, wchar_t *out)
{
    wchar_t p[MAX_PATH];
    game_path(g, p);
    join(out, p, games[g].table[t].folder);
}
static void exe_path(int g, int t, wchar_t *out)
{
    wchar_t p[MAX_PATH];
    table_path(g, t, p);
    join(out, p, games[g].table[t].exe);
    wcsncat(out, L".EXE", MAX_PATH - 1 - wcslen(out));
}
int table_installed(int g, int t)
{
    wchar_t p[MAX_PATH];
    exe_path(g, t, p);
    return exists(p);
}
static void track_path(int n, wchar_t *out)
{
    wchar_t p[MAX_PATH], name[40];
    game_path(1, p);
    _snwprintf(name, 40, L"CDMusic\\Track%02d.wav", n);
    join(out, p, name);
}
int music_installed(void)
{
    wchar_t p[MAX_PATH];
    int n, have = 0;
    for (n = FIRST_TRACK; n <= LAST_TRACK; n++) { track_path(n, p); have += exists(p); }
    return have;
}

/* ---------- our own files ---------- */
static int put_resource(int id, const wchar_t *path, int replace)
{
    HRSRC r = FindResourceW(0, MAKEINTRESOURCEW(id), (LPCWSTR)RT_RCDATA);
    DWORD size = SizeofResource(0, r), n, same = 0;
    const void *data = LockResource(LoadResource(0, r));
    Stream *s = stream_open(path);
    HANDLE f;
    if (!data) { stream_close(s); return 0; }
    if (s) {
        if (!replace) same = 1;
        else if (s->size == size) {
            BYTE *old = malloc(size);
            same = old && stream_read(s, 0, old, size) && !memcmp(old, data, size);
            free(old);
        }
        stream_close(s);
        if (same) return 1;
    }
    f = CreateFileW(path, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0);
    if (f == INVALID_HANDLE_VALUE) return 0;
    same = WriteFile(f, data, size, &n, 0) && n == size;
    CloseHandle(f);
    return same;
}
void settings_path(int g, wchar_t *out)
{
    wchar_t p[MAX_PATH];
    game_path(g, p);
    join(out, p, L"MaximumTilt.ini");
    if (!exists(out)) {                /* start with the controls chosen for the other game */
        wchar_t q[MAX_PATH];
        game_path(!g, p);
        join(q, p, L"MaximumTilt.ini");
        if (CopyFileW(q, out, TRUE)) return;
    }
    put_resource(2, out, 0);           /* never replaces the player's settings */
}
int prepare_table(int g, int t)
{
    wchar_t p[MAX_PATH], q[MAX_PATH];
    settings_path(g, p);
    table_path(g, t, p);
    join(q, p, L"DSOUND.dll");
    return put_resource(1, q, 1);
}

/* ---------- writing files ---------- */
static int make_folders(const wchar_t *file)   /* every folder leading to file, below root */
{
    wchar_t p[MAX_PATH], *c;
    wcscpy(p, file);
    for (c = p + wcslen(root) + 1; (c = wcschr(c, '\\')) != 0; c++) {
        *c = 0;
        if (!CreateDirectoryW(p, 0) && GetLastError() != ERROR_ALREADY_EXISTS) return 0;
        *c = '\\';
    }
    return 1;
}
typedef struct { HANDLE f; Job *j; const wchar_t *path; } Out;
static int to_file(void *to, const void *data, DWORD n)
{
    Out *o = to;
    DWORD w;
    if (!job_advance(o->j, n)) return 0;
    if (WriteFile(o->f, data, n, &w, 0) && w == n) return 1;
    return job_write_error(o->j, o->path);
}
static int out_open(Out *o, Job *j, const wchar_t *path)
{
    o->j = j; o->path = path;
    if (!make_folders(path)) return job_write_error(j, path);
    SetFileAttributesW(path, FILE_ATTRIBUTE_NORMAL);   /* copies from a CD can be read-only */
    o->f = CreateFileW(path, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0);
    return o->f != INVALID_HANDLE_VALUE || job_write_error(j, path);
}
static int out_close(Out *o, int ok)
{
    CloseHandle(o->f);
    if (!ok) DeleteFileW(o->path);
    return ok;
}
static int copy_out(Job *j, Source *s, int i, const wchar_t *path)
{
    Out o;
    int ok;
    if (!out_open(&o, j, path)) return 0;
    ok = source_copy(s, i, to_file, &o);
    if (!ok && !j->fatal) job_error(j, L"%ls could not be read. The file it comes from may be damaged.",
                                    base_name(s->file[i].path));
    return out_close(&o, ok);
}

/* ---------- finding tables ---------- */
static int same_folder(const wchar_t *file, const wchar_t *folder, size_t n)
{
    return !_wcsnicmp(file, folder, n) && !wcschr(file + n, '\\');
}
static int find_file(Source *s, const wchar_t *folder, size_t n, const wchar_t *name)
{
    int i;
    for (i = 0; i < s->count; i++)
        if (same_folder(s->file[i].path, folder, n) && !_wcsicmp(s->file[i].path + n, name)) return i;
    return -1;
}
enum { NOT_A_TABLE, WINDOWS31, OTHER_VERSION, KNOWN_VERSION };
static int classify(Source *s, int i, const Table *t)
{
    DWORD size, at;
    BYTE *b = source_load(s, i, 4 << 20, &size);
    int kind = NOT_A_TABLE;
    if (!b) return 0;
    if (size > 0x40 && b[0] == 'M' && b[1] == 'Z') {
        memcpy(&at, b + 0x3c, 4);
        if (at < size && size - at >= 12) {
            if (b[at] == 'N' && b[at + 1] == 'E') kind = WINDOWS31;
            else if (!memcmp(b + at, "PE\0\0\x4c\x01", 6)) {
                DWORD stamp;
                memcpy(&stamp, b + at + 8, 4);
                kind = stamp == t->stamp ? KNOWN_VERSION : OTHER_VERSION;
            }
        }
    }
    free(b);
    return kind;
}
static int safe_path(const wchar_t *p)         /* stays inside the folder it is joined to */
{
    return !wcsstr(p, L"..") && !wcschr(p, ':') && *p != '\\';
}
/* A table is its EXE, DAT and BMP, and everything under SOUND. */
static int belongs(const wchar_t *file, const wchar_t *folder, size_t n, const Table *t)
{
    const wchar_t *p = file + n;
    size_t k = wcslen(t->exe);
    if (_wcsnicmp(file, folder, n)) return 0;
    if (!_wcsnicmp(p, L"SOUND\\", 6)) return safe_path(p);
    return !_wcsnicmp(p, t->exe, k) && (!_wcsicmp(p + k, L".DAT") || !_wcsicmp(p + k, L".BMP"));
}
static int copy_table(Job *j, Source *s, int exe, int g, int t)
{
    const Table *tab = &games[g].table[t];
    const wchar_t *folder = s->file[exe].path;
    size_t n = base_name(folder) - folder;
    wchar_t to[MAX_PATH], target[MAX_PATH], p[MAX_PATH];
    LONGLONG total = s->file[exe].size;
    int i;
    for (i = 0; i < s->count; i++)
        if (belongs(s->file[i].path, folder, n, tab)) total += s->file[i].size;
    job_step(j, total, L"Installing %ls", tab->name);
    table_path(g, t, to);
    exe_path(g, t, target);
    /* The EXE goes last and marks the table as complete. */
    SetFileAttributesW(target, FILE_ATTRIBUTE_NORMAL);
    if (!DeleteFileW(target) && exists(target)) return job_write_error(j, target);
    for (i = 0; i < s->count; i++) {
        if (!belongs(s->file[i].path, folder, n, tab)) continue;
        join(p, to, s->file[i].path + n);
        if (!copy_out(j, s, i, p)) return 0;
    }
    if (!copy_out(j, s, exe, target)) return 0;
    return prepare_table(g, t) || job_write_error(j, to);
}
/* The original menu program and the help, from the folder above a table. */
static void copy_extras(Job *j, Source *s, const wchar_t *table, int g)
{
    static const wchar_t *const ext[] = { L".HLP", L".CNT", L".GID", L".AVI" };
    size_t n = base_name(table) - table;
    wchar_t to[MAX_PATH], p[MAX_PATH];
    int i, k;
    if (!n) return;
    for (n--; n && table[n - 1] != '\\'; n--) ;
    game_path(g, to);
    for (i = 0; i < s->count && !j->fatal; i++) {
        const wchar_t *f = s->file[i].path;
        int want;
        if (!same_folder(f, table, n) || !safe_path(f + n)) continue;
        want = !_wcsicmp(f + n, games[g].menu);
        for (k = 0; k < 4; k++) want |= has_ext(f, ext[k]) && s->file[i].size < 1 << 20;
        if (!want) continue;
        join(p, to, f + n);
        copy_out(j, s, i, p);          /* nice to have: a table plays without them */
    }
}
/* Is this one of our own installed tables? They must not be copied onto themselves. */
static int is_ours(Source *s, int i)
{
    wchar_t p[MAX_PATH * 2], own[MAX_PATH];
    int g;
    if (!s->root[0]) return 0;
    _snwprintf(p, MAX_PATH * 2 - 1, L"%ls\\%ls", s->root, s->file[i].path);
    p[MAX_PATH * 2 - 1] = 0;
    for (g = 0; g < GAMES; g++) {
        game_path(g, own);
        if (!_wcsnicmp(p, own, wcslen(own)) && p[wcslen(own)] == '\\') return 1;
    }
    return 0;
}
static int complete(const Found *f)
{
    return f->tables[0] == 7 && f->tables[1] == 7 && f->music;
}
static void take_tables(Job *j, Source *s, Found *f)
{
    int g, t, i, best[TABLES], kind[TABLES];
    for (g = 0; g < GAMES; g++) {
        for (t = 0; t < TABLES; t++) {
            const Table *tab = &games[g].table[t];
            wchar_t exe[20], dat[20];
            best[t] = -1; kind[t] = 0;
            if (f->tables[g] & 1 << t) continue;
            _snwprintf(exe, 20, L"%ls.EXE", tab->exe);
            _snwprintf(dat, 20, L"%ls.DAT", tab->exe);
            for (i = 0; i < s->count && kind[t] < KNOWN_VERSION; i++) {
                const wchar_t *p = s->file[i].path, *b = base_name(p);
                int k;
                if (_wcsicmp(b, exe) || is_ours(s, i) || find_file(s, p, b - p, dat) < 0) continue;
                k = classify(s, i, tab);
                if (k == WINDOWS31) f->old16 = 1;
                if (k > WINDOWS31 && k > kind[t]) { kind[t] = k; best[t] = i; }
            }
        }
        for (t = 0; t < TABLES; t++) {
            if (best[t] < 0) continue;
            if (!copy_table(j, s, best[t], g, t)) { if (j->fatal) return; continue; }
            if (!f->tables[g]) copy_extras(j, s, s->file[best[t]].path, g);
            f->tables[g] |= 1 << t;
            if (kind[t] == OTHER_VERSION) f->strange = 1;
            if (j->fatal) return;
        }
    }
}

/* ---------- CD images with a cue sheet ---------- */
enum { MAX_TRACKS = 99, SECTOR = 2352 };
typedef struct { int number, audio, file; LONGLONG at; } Track;        /* at: bytes into its file */
typedef struct { wchar_t file[MAX_TRACKS][MAX_PATH]; int files; Track track[MAX_TRACKS]; int tracks; } Cue;

static int read_cue(Source *s, int i, Cue *c)
{
    DWORD size;
    BYTE *b = source_load(s, i, 1 << 20, &size);
    char *line, *next;
    size_t n = base_name(s->file[i].path) - s->file[i].path;
    int usable = 0;
    if (!b) return 0;
    memset(c, 0, sizeof *c);
    for (line = (char *)b; line; line = next) {
        int a, m, sec, fr;
        char kind[16];
        if ((next = strpbrk(line, "\r\n")) != 0) *next++ = 0;
        while (*line == ' ' || *line == '\t') line++;
        if (!_strnicmp(line, "FILE ", 5) && c->files < MAX_TRACKS) {
            wchar_t name[MAX_PATH];
            char *p = line + 5, *e;
            while (*p == ' ') p++;
            if (*p == '"') { p++; e = strchr(p, '"'); } else e = strrchr(p, ' ');
            if (!e) continue;
            *e++ = 0;
            usable = strstr(e, "BINARY") != 0;
            if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, p, -1, name, MAX_PATH) &&
                !MultiByteToWideChar(CP_ACP, 0, p, -1, name, MAX_PATH)) name[0] = 0;
            _snwprintf(c->file[c->files], MAX_PATH - 1, L"%.*ls%ls", (int)n, s->file[i].path, base_name(name));
            c->files++;
        } else if (sscanf(line, "TRACK %d %15s", &a, kind) == 2 && c->files && c->tracks < MAX_TRACKS) {
            Track *t = &c->track[c->tracks++];
            t->number = a; t->file = c->files - 1; t->at = -1;
            t->audio = usable && !_stricmp(kind, "AUDIO");
        } else if (c->tracks && sscanf(line, "INDEX %d %d:%d:%d", &a, &m, &sec, &fr) == 4 && a == 1)
            c->track[c->tracks - 1].at = ((m * 60 + sec) * 75 + fr) * (LONGLONG)SECTOR;
    }
    free(b);
    return c->files > 0;
}
static int cue_file(Source *s, Cue *c, int f)
{
    int i;
    for (i = 0; i < s->count; i++) if (!_wcsicmp(s->file[i].path, c->file[f])) return i;
    return -1;
}
static int write_track(Job *j, Stream *st, LONGLONG at, LONGLONG size, int number)
{
    struct { char riff[4]; DWORD len; char wave[8]; DWORD fmtLen; WORD fmt, ch; DWORD rate, bytes;
             WORD align, bits; char data[4]; DWORD dataLen; } h =
        { "RIFF", (DWORD)size + 36, "WAVEfmt ", 16, 1, 2, 44100, 176400, 4, 16, "data", (DWORD)size };
    wchar_t p[MAX_PATH], part[MAX_PATH + 8];
    BYTE *b = malloc(65536);
    Out o;
    int ok;
    track_path(number, p);
    wcscpy(part, p); wcscat(part, L".part");
    if (!b || !out_open(&o, j, part)) { free(b); return 0; }
    for (ok = to_file(&o, &h, sizeof h); ok && size > 0; ) {
        DWORD n = size < 65536 ? (DWORD)size : 65536;
        ok = stream_read(st, at, b, n) || job_error(j, L"The CD music could not be read.");
        ok = ok && to_file(&o, b, n);
        at += n; size -= n;
    }
    free(b);
    if (!out_close(&o, ok)) return 0;
    return MoveFileExW(part, p, MOVEFILE_REPLACE_EXISTING) || job_write_error(j, p);
}
/* data is the file the first track is in, already open. Some copies have one file
 * for the whole disc, others one file per track. */
static int take_music(Job *j, Source *s, Cue *c, Stream *data)
{
    LONGLONG total = 0;
    int i, got = 0, pass;
    for (pass = 0; pass < 2; pass++) {
        if (pass && total) job_step(j, total, L"Copying the CD music");
        for (i = 1; i < c->tracks && !j->fatal; i++) {
            Track *t = &c->track[i];
            int own = t->file != c->track[0].file, k;
            LONGLONG end = -1;
            Stream *st = data;
            if (!t->audio || t->at < 0 || t->number < FIRST_TRACK || t->number > LAST_TRACK) continue;
            if (own) {
                if (!pass || (k = cue_file(s, c, t->file)) < 0 || !(st = source_stream(s, k, j))) continue;
                job_step(j, st->size, L"Copying the CD music (track %d)", t->number);
            }
            if (i + 1 < c->tracks && c->track[i + 1].file == t->file) end = c->track[i + 1].at;
            if (end < 0 || end > st->size) end = st->size;
            if (end > t->at) {
                if (pass) got += write_track(j, st, t->at, end - t->at, t->number);
                else total += end - t->at;
            }
            if (own) stream_close(st);
        }
    }
    return got;
}
/* c is 0 for an image without a cue sheet */
static void take_image(Job *j, Source *s, int i, Cue *c, Found *f)
{
    Stream *st = source_stream(s, i, j);
    Source *cd;
    if (!st) return;
    if (!(cd = source_image(st))) return;       /* closes st; not every .bin is a CD */
    take_tables(j, cd, f);
    if (c && !j->fatal && f->tables[1] && !f->music) {
        int two = 0, k;                         /* only the music of a Full Tilt! 2 disc */
        for (k = 0; k < cd->count; k++) two |= !_wcsicmp(base_name(cd->file[k].path), L"HERO.DAT");
        if (two) f->music = take_music(j, s, c, cd->stream);
    }
    source_close(cd);
}
static int is_image(const wchar_t *p)
{
    return has_ext(p, L".bin") || has_ext(p, L".img") || has_ext(p, L".iso");
}
/* only: the one file the player picked, or -1 for all. */
static void take_all(Job *j, Source *s, Found *f, int only, int deep)
{
    Cue *c = malloc(sizeof *c);
    char *seen = calloc(1, s->count + 1);
    int i;
    if (c && seen) {
        if (only < 0) take_tables(j, s, f);
        for (i = 0; i < s->count && !j->fatal && !complete(f); i++) {
            int k;
            if (!has_ext(s->file[i].path, L".cue") || !read_cue(s, i, c)) continue;
            if ((k = cue_file(s, c, c->tracks ? c->track[0].file : 0)) < 0) {
                if (only == i) job_error(j, L"This .cue file needs %ls beside it.", base_name(c->file[0]));
                continue;
            }
            if (seen[k] || (only >= 0 && only != i && only != k)) continue;
            seen[k] = 1;
            take_image(j, s, k, c, f);
        }
        for (i = 0; i < s->count && !j->fatal && !complete(f); i++) {
            if (seen[i] || (only >= 0 && only != i) || !is_image(s->file[i].path)) continue;
            if (only < 0 && s->file[i].size < 1 << 20) continue;
            take_image(j, s, i, 0, f);
        }
        for (i = 0; i < s->count && !j->fatal && deep && !complete(f); i++) {
            Stream *st;
            Source *z;
            if ((only >= 0 && only != i) || !has_ext(s->file[i].path, L".zip")) continue;
            if (!(st = source_stream(s, i, j))) continue;
            if (!(z = source_zip(st))) {
                job_error(j, L"%ls is not a complete zip file.", base_name(s->file[i].path));
                continue;
            }
            take_all(j, z, f, -1, 0);
            source_close(z);
        }
    }
    free(c);
    free(seen);
}

int install_from(Job *j, const wchar_t *path, Found *f)
{
    wchar_t folder[MAX_PATH];
    DWORD a = GetFileAttributesW(path);
    Source *s;
    int only = -1, i;
    memset(f, 0, sizeof *f);
    wcscpy(j->temp, root);
    job_step(j, 0, L"Looking for tables");
    if (a == INVALID_FILE_ATTRIBUTES || wcslen(path) >= MAX_PATH) return job_error(j, L"Could not open %ls.", path);
    wcscpy(folder, path);
    if (!(a & FILE_ATTRIBUTE_DIRECTORY)) {
        const wchar_t *b = base_name(path);
        if (!is_image(path) && !has_ext(path, L".zip") && !has_ext(path, L".cue"))
            return job_error(j, L"Maximum Tilt! can't read %ls.\n\nChoose a .zip, .iso, .img, .bin or .cue file, "
                                L"or a folder with the game in it.", b);
        folder[b - path] = 0;
        if (!(s = source_folder(folder, 0))) return job_error(j, L"Could not open %ls.", path);
        for (i = 0; i < s->count; i++) if (!_wcsicmp(s->file[i].path, b)) only = i;
        if (only < 0) { source_close(s); return job_error(j, L"Could not open %ls.", path); }
    } else if (!(s = source_folder(folder, 1))) return job_error(j, L"Could not open %ls.", path);
    take_all(j, s, f, only, 1);
    source_close(s);
    if (f->tables[0] || f->tables[1]) return 1;
    if (j->fatal) return 0;
    if (f->old16)
        return job_error(j, L"This copy only has the Windows 3.1 version of the game, which Windows 11 can't run.\n\n"
                            L"Please choose a copy that has the Windows 95 version, such as an image of the original CD.");
    if (j->error[0]) return 0;
    return job_error(j, L"No Full Tilt! tables were found in %ls.", *base_name(path) ? base_name(path) : path);
}
