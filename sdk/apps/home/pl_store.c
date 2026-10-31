/* Playlist files (see pl_store.h). The pure helpers build on the PC with -DPL_HOST. */
#include "pl_store.h"

static char lower(char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }
static bool sep(char c) { return c == '/' || c == '\\'; }

bool pl_same_path(const char *a, const char *b)
{
    if (a[0] && a[1] == ':') a += 2;
    if (b[0] && b[1] == ':') b += 2;
    while (sep(*a)) a++;
    while (sep(*b)) b++;
    for (; *a && *b; a++, b++) {
        if (sep(*a) && sep(*b)) continue;
        if (lower(*a) != lower(*b)) return false;
    }
    return !*a && !*b;
}

bool pl_line_to_path(const char *line, uint32_t n, char *out, uint32_t cap)
{
    while (n && (line[n - 1] == '\r' || line[n - 1] == '\n' || line[n - 1] == ' ')) n--;
    uint32_t i = 0;
    if (n >= 3 && (uint8_t)line[0] == 0xEF && (uint8_t)line[1] == 0xBB && (uint8_t)line[2] == 0xBF) i = 3;
    while (i < n && line[i] == ' ') i++;
    if (i >= n || line[i] == '#') return false;
    if (n - i >= 2 && line[i + 1] == ':') i += 2;              /* "0:\..." */
    else if (n - i >= 3 && line[i] == '.' && line[i + 1] == '.' && sep(line[i + 2])) i += 3;   /* "../..." */
    while (i < n && sep(line[i])) i++;
    if (i >= n || cap < 4) return false;
    uint32_t k = 0;
    out[k++] = '0'; out[k++] = ':'; out[k++] = '\\';
    for (; i < n && k + 1 < cap; i++) out[k++] = sep(line[i]) ? '\\' : line[i];
    if (i < n) return false;                                   /* didn't fit */
    out[k] = 0;
    return true;
}

bool pl_path_to_line(const char *path, char *out, uint32_t cap)
{
    if (path[0] && path[1] == ':') path += 2;
    while (sep(*path)) path++;
    uint32_t k = 0;
    if (cap < 4) return false;
    out[k++] = '.'; out[k++] = '.'; out[k++] = '/';
    for (; *path && k + 1 < cap; path++) out[k++] = sep(*path) ? '/' : *path;
    if (*path) return false;
    out[k] = 0;
    return true;
}

bool pl_name_ok(const char *name)
{
    uint32_t n = 0;
    for (; name[n]; n++) {
        char c = name[n];
        if (c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|')
            return false;
    }
    return n > 0 && n < PL_NAME_CAP && name[0] != '.' && name[0] != ' ';
}

bool pl_next(const char *buf, uint32_t *pos, char *path, uint32_t cap)
{
    while (buf[*pos]) {
        uint32_t s = *pos, e = s;
        while (buf[e] && buf[e] != '\n') e++;
        *pos = buf[e] ? e + 1 : e;
        if (pl_line_to_path(buf + s, e - s, path, cap)) return true;
    }
    return false;
}

/* FNV-1a over the path as pl_same_path compares it (no "0:", no leading separators, lower case, '/' = '\'). */
uint32_t pl_path_hash(const char *p)
{
    uint32_t h = 2166136261u;
    if (p[0] && p[1] == ':') p += 2;
    while (sep(*p)) p++;
    for (; *p; p++) h = (h ^ (uint8_t)lower(sep(*p) ? '\\' : *p)) * 16777619u;
    return h;
}

void pl_scan_init(struct pl_scan *s)
{
    s->len = 0;
    s->skip = false;
    s->raw = NULL;
}

/* One line done: its path to song(), unless it was too long to keep. */
static void scan_line(struct pl_scan *s, void (*song)(void *ctx, const char *path), void *ctx)
{
    char path[PL_PATH_CAP];
    bool is_song = !s->skip && pl_line_to_path(s->line, s->len, path, sizeof(path));
    if (s->raw && !s->skip) s->raw(ctx, s->line, s->len, is_song ? path : NULL);
    else if (is_song && song) song(ctx, path);
    s->len = 0;
    s->skip = false;
}

void pl_scan_feed(struct pl_scan *s, const char *data, uint32_t n, void (*song)(void *ctx, const char *path), void *ctx)
{
    for (uint32_t i = 0; i < n; i++) {
        if (data[i] == '\n') { scan_line(s, song, ctx); continue; }
        if (s->len < sizeof(s->line)) s->line[s->len++] = data[i];
        else s->skip = true;
    }
}

void pl_scan_end(struct pl_scan *s, void (*song)(void *ctx, const char *path), void *ctx)
{
    if (s->len || s->skip) scan_line(s, song, ctx);
}

#ifndef PL_HOST
#include "files.h"

#define FA_OPEN_ALWAYS 0x10
#define FA_CREATE_NEW_ 0x04
#define FR_EXIST 8

void *os_calloc(uint32_t n, uint32_t size);
void vPortFree(void *p);
FRESULT f_mkdir(const char *path);
FRESULT f_unlink(const char *path);
FRESULT f_rename(const char *from, const char *to);

/* "0:/PLAYLIST/<name>.m3u" */
static bool file_of(const char *name, char *out, uint32_t cap)
{
    const char *d = PL_DIR "/";
    uint32_t k = 0;
    if (!pl_name_ok(name)) return false;
    for (; *d && k + 1 < cap; d++) out[k++] = *d;
    for (; *name && k + 1 < cap; name++) out[k++] = *name;
    const char *x = ".m3u";
    for (; *x && k + 1 < cap; x++) out[k++] = *x;
    if (*name || *x) return false;
    out[k] = 0;
    return true;
}

static bool write_all(const char *file, const char *data, uint32_t n, uint8_t mode, bool append)
{
    FIL *fp = os_calloc(1, sizeof(FIL));
    bool ok = false;
    UINT bw = 0;
    if (fp && f_open(fp, file, mode) == 0) {
        ok = (!append || f_lseek(fp, fb_fil_size(fp)) == 0) && f_write(fp, data, n, &bw) == 0 && bw == n;
        ok = f_close(fp) == 0 && ok;
    }
    if (fp) vPortFree(fp);
    return ok;
}

int pl_list(char (*names)[PL_NAME_CAP], int max)
{
    DIR *dir = os_calloc(1, sizeof(DIR));
    FILINFO *fi = os_calloc(1, sizeof(FILINFO));
    int n = 0;
    if (dir && fi && f_opendir(dir, PL_DIR) == 0) {
        while (n < max && f_readdir(dir, fi) == 0 && fi->fname[0]) {
            if (fi->fattrib & AM_DIR) continue;
            uint32_t len = 0;
            while (fi->fname[len]) len++;
            if (len < 5 || len - 4 >= PL_NAME_CAP) continue;
            const char *x = fi->fname + len - 4;
            if (x[0] != '.' || lower(x[1]) != 'm' || lower(x[2]) != '3' || lower(x[3]) != 'u') continue;
            for (uint32_t i = 0; i < len - 4; i++) names[n][i] = fi->fname[i];
            names[n][len - 4] = 0;
            for (int k = n; k > 0; k--) {        /* insertion sort, case-insensitive */
                const char *a = names[k - 1], *b = names[k];
                while (*a && lower(*a) == lower(*b)) { a++; b++; }
                if (lower(*a) <= lower(*b)) break;
                char t[PL_NAME_CAP];
                for (int i = 0; i < PL_NAME_CAP; i++) { t[i] = names[k][i]; names[k][i] = names[k - 1][i]; names[k - 1][i] = t[i]; }
            }
            n++;
        }
        f_closedir(dir);
    }
    if (fi) vPortFree(fi);
    if (dir) vPortFree(dir);
    return n;
}

int pl_read(const char *name, char *buf, uint32_t cap)
{
    char file[PL_PATH_CAP];
    FIL *fp = os_calloc(1, sizeof(FIL));
    int r = -1;
    UINT br = 0;
    if (fp && file_of(name, file, sizeof(file)) && f_open(fp, file, FA_READ) == 0) {
        if (f_read(fp, buf, cap - 1, &br) == 0) { buf[br] = 0; r = (int)br; }
        f_close(fp);
    }
    if (fp) vPortFree(fp);
    return r;
}

struct count { int n; };
static void count_song(void *ctx, const char *path) { (void)path; ((struct count *)ctx)->n++; }

int pl_count(const char *name)
{
    struct count c = { 0 };
    return pl_scan_file(name, count_song, &c) < 0 ? -1 : c.n;
}

struct has { const char *song; bool found; };
static void has_song(void *ctx, const char *path)
{
    struct has *h = ctx;
    if (!h->found) h->found = pl_same_path(path, h->song);
}

bool pl_has(const char *name, const char *song)
{
    struct has h = { song, false };
    return pl_scan_file(name, has_song, &h) >= 0 && h.found;
}

bool pl_create(const char *name)
{
    char file[PL_PATH_CAP];
    f_mkdir(PL_DIR);                                           /* FR_EXIST when it is already there */
    return file_of(name, file, sizeof(file)) && write_all(file, "#EXTM3U\n", 8, FA_WRITE | FA_CREATE_NEW_, false);
}

bool pl_add(const char *name, const char *song)
{
    return pl_has(name, song) || pl_append(name, song);
}

bool pl_append(const char *name, const char *song)
{
    char file[PL_PATH_CAP], line[PL_PATH_CAP + 2];
    if (!file_of(name, file, sizeof(file)) || !pl_path_to_line(song, line, PL_PATH_CAP)) return false;
    f_mkdir(PL_DIR);
    uint32_t n = 0;
    while (line[n]) n++;
    line[n++] = '\n';
    return write_all(file, line, n, FA_WRITE | FA_OPEN_ALWAYS, true);
}

/* Copies the playlist line by line to <name>.tmp without that song, then swaps the files (the old one is kept
 * as .bak until the new one is in place). 512-byte buffers instead of the whole file twice. */
struct rm {
    FIL in __attribute__((aligned(8)));
    FIL out __attribute__((aligned(8)));
    struct pl_scan scan;
    char chunk[512], obuf[512];
    uint32_t on;
    const char *song;
    bool ok, removed;
};

static void rm_flush(struct rm *r)
{
    UINT bw = 0;
    if (r->on && (f_write(&r->out, r->obuf, r->on, &bw) != 0 || bw != r->on)) r->ok = false;
    r->on = 0;
}

static void rm_line(void *ctx, const char *line, uint32_t n, const char *path)
{
    struct rm *r = ctx;
    if (path && pl_same_path(path, r->song)) { r->removed = true; return; }
    for (uint32_t i = 0; i <= n; i++) {
        if (r->on == sizeof(r->obuf)) rm_flush(r);
        r->obuf[r->on++] = i < n ? line[i] : '\n';
    }
}

bool pl_remove(const char *name, const char *song)
{
    char file[PL_PATH_CAP], tmp[PL_PATH_CAP + 8], bak[PL_PATH_CAP + 8];
    struct rm *r = os_calloc(1, sizeof(struct rm));
    bool ok = false;
    if (!r || !file_of(name, file, sizeof(file))) goto out;
    uint32_t k = 0;
    while (file[k]) { tmp[k] = bak[k] = file[k]; k++; }
    tmp[k] = '.'; tmp[k + 1] = 't'; tmp[k + 2] = 'm'; tmp[k + 3] = 'p'; tmp[k + 4] = 0;
    bak[k] = '.'; bak[k + 1] = 'b'; bak[k + 2] = 'a'; bak[k + 3] = 'k'; bak[k + 4] = 0;
    if (f_open(&r->in, file, FA_READ) != 0) goto out;
    if (f_open(&r->out, tmp, FA_WRITE | FA_CREATE_ALWAYS) != 0) { f_close(&r->in); goto out; }
    r->song = song;
    r->ok = true;
    pl_scan_init(&r->scan);
    r->scan.raw = rm_line;
    UINT br = 0;
    while (r->ok && f_read(&r->in, r->chunk, sizeof(r->chunk), &br) == 0 && br) pl_scan_feed(&r->scan, r->chunk, br, NULL, r);
    pl_scan_end(&r->scan, NULL, r);
    rm_flush(r);
    f_close(&r->in);
    r->ok = f_close(&r->out) == 0 && r->ok;
    if (!r->ok || !r->removed) { f_unlink(tmp); ok = r->ok; goto out; }   /* not in it: nothing to change */
    f_unlink(bak);
    if (f_rename(file, bak) != 0) { f_unlink(tmp); goto out; }
    if (f_rename(tmp, file) != 0) { f_rename(bak, file); goto out; }
    f_unlink(bak);
    ok = true;
out:
    if (r) vPortFree(r);
    return ok;
}

bool pl_delete(const char *name)
{
    char file[PL_PATH_CAP];
    return file_of(name, file, sizeof(file)) && f_unlink(file) == 0;
}

bool pl_rename(const char *from, const char *to)
{
    char a[PL_PATH_CAP], b[PL_PATH_CAP];
    return file_of(from, a, sizeof(a)) && file_of(to, b, sizeof(b)) && f_rename(a, b) == 0;
}
struct hashes { uint32_t *out; int n, max; };

static void add_hash(void *ctx, const char *path)
{
    struct hashes *h = ctx;
    if (h->n < h->max) h->out[h->n++] = pl_path_hash(path);
}

/* Streams a playlist through a 512-byte buffer, song() gets each song's path: no whole-file copy on the heap
 * (this runs while music plays, when the heap is at its tightest: ~46 KiB free with Bluetooth). */
int pl_scan_file(const char *name, void (*song)(void *ctx, const char *path), void *ctx)
{
    struct buf { FIL fil __attribute__((aligned(8))); struct pl_scan scan; char chunk[512]; } *b = os_calloc(1, sizeof(struct buf));
    char file[PL_PATH_CAP];
    int r = -1;
    if (b && file_of(name, file, sizeof(file)) && f_open(&b->fil, file, FA_READ) == 0) {
        pl_scan_init(&b->scan);
        UINT br = 0;
        while (f_read(&b->fil, b->chunk, sizeof(b->chunk), &br) == 0 && br) pl_scan_feed(&b->scan, b->chunk, br, song, ctx);
        pl_scan_end(&b->scan, song, ctx);
        f_close(&b->fil);
        r = 0;
    }
    if (b) vPortFree(b);
    return r;
}

int pl_hashes(const char *name, uint32_t *out, int max)
{
    struct hashes h = { out, 0, max };
    return pl_scan_file(name, add_hash, &h) < 0 ? -1 : h.n;
}
#endif
