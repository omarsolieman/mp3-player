/* Files + Reader: browse the SD card from "0:/" and read .txt files page by page.
 *
 * One TB_APP with two views on the same root: the folder list and the reader (shown/hidden, never
 * deleted while running). FatFs is called directly from these LVGL callbacks (ViewTask): the
 * firmware's FatFs is built re-entrant (per-volume mutex, see notes/fatfs.md).
 * Objects: the folder is never held open across events (open, walk, close in one call); the reader
 * keeps one FIL open while it is shown and closes it on "<" and in close(). */
#include "files.h"

#define ROWS 5                    /* list rows per page */
#define ROW_H 22                  /* 18 px font + 4 px line space */
#define LIST_Y TB_HEADER_H
#define LIST_H (ROWS * ROW_H)
#define NAME_W 88                 /* name column width; sizes go right of it */
#define TEXT_Y TB_HEADER_H
#define TEXT_W 124
#define TEXT_MAXW (TEXT_W - 4)    /* measured lines stay below the label width, so LVGL never re-wraps */
#define LINES 7                   /* 7 x 18 px = 126 <= 136 */
#define WIN 768                   /* file bytes read per page (worst case page ~ 7 x 30 x 3 = 630) */
#define OUT_CAP 400
#define NAMES_CAP 300             /* io->out split: list names [0,300), sizes [300,400) */
#define PATH_CAP 320
#define HIST 32
#define BG 0x102030

struct fb_io {                    /* one lv_mem_alloc block, freed in close() */
    union { FIL fil; DIR dir; } u;   /* the list and the reader never need both at once */
    FILINFO fno;
    uint8_t win[WIN];
    char out[OUT_CAP];
};

struct fb {
    struct fb_io *io;
    lv_obj_t *files_view, *title, *list, *names, *sizes, *pageinfo;
    lv_obj_t *reader_view, *pct, *text;
    char path[PATH_CAP];          /* "0:/" or "0:/a/b" (UTF-8) */
    uint32_t count;               /* visible entries in the folder */
    uint16_t page;
    bool file_open, touching;
    uint8_t hist_n;
    uint8_t gw[96];               /* montserrat_16 advance widths for ' '..'~' (+ '?') */
    uint32_t fsize, pos, next;    /* reader: file size (capped), current page start, next page start */
    uint32_t hist[HIST];          /* previous page starts for exact "back" */
    lv_point_t touch_start, touch_last;
};

/* ------------------------------------------------------------------ small helpers */

static size_t cat(char *dst, size_t at, size_t cap, const char *s)
{
    while (*s && at + 1 < cap) dst[at++] = *s++;
    dst[at] = 0;
    return at;
}

static size_t utoa_(uint32_t v, char *o)
{
    char t[10]; size_t n = 0, k = 0;
    do { t[n++] = '0' + v % 10; v /= 10; } while (v);
    while (n) o[k++] = t[--n];
    o[k] = 0;
    return k;
}

static int glyph_w(const struct fb *st, char c)
{
    return (c >= 0x20 && c < 0x7F) ? st->gw[c - 0x20] : st->gw['?' - 0x20];
}

/* UTF-8 -> ASCII for display: one '?' per non-ASCII character, control characters dropped. */
static size_t sanitize(const char *s, char *o, size_t cap)
{
    size_t k = 0; bool cont = false;
    for (; *s && k + 1 < cap; s++) {
        uint8_t b = (uint8_t)*s;
        if (b >= 0x80 && b < 0xC0 && cont) continue;
        cont = b >= 0x80;
        if (b < 0x20 || b == 0x7F) continue;
        o[k++] = b >= 0x80 ? '?' : (char)b;
    }
    o[k] = 0;
    return k;
}

/* Append `s` (ASCII) to o[at..], cut with "..." so it is at most maxw px wide. */
static size_t fit(const struct fb *st, char *o, size_t at, size_t cap, const char *s, int maxw)
{
    int w = 0, dots = 3 * glyph_w(st, '.');
    size_t n = 0, cut = 0;
    for (; s[n]; n++) {
        w += glyph_w(st, s[n]);
        if (w + dots <= maxw) cut = n + 1;
    }
    if (w <= maxw) cut = n, dots = 0;
    for (size_t i = 0; i < cut && at + 1 < cap; i++) o[at++] = s[i];
    if (dots) at = cat(o, at, cap, "...");
    o[at] = 0;
    return at;
}

static size_t fmt_size(uint64_t sz, char *o)
{
    const char units[] = "BKMGT";
    unsigned u = 0; uint32_t rem = 0;
    while (sz >= 1000 && u < 4) { rem = (uint32_t)(sz & 1023); sz >>= 10; u++; }
    size_t k = utoa_((uint32_t)sz, o);
    if (u && sz < 10) { o[k++] = '.'; o[k++] = '0' + rem * 10 / 1024; }
    o[k++] = units[u];
    o[k] = 0;
    return k;
}

static const char *fr_text(FRESULT fr)
{
    switch (fr) {
    case FR_NOT_READY: case FR_INVALID_DRIVE: case FR_NOT_ENABLED: return "No card";
    case FR_NO_FILESYSTEM: return "Card not readable";
    case FR_DISK_ERR: return "Card read error";
    case FR_NO_FILE: case FR_NO_PATH: return "Not found";
    case FR_INVALID_NAME: return "Bad name";
    case FR_NOT_ENOUGH_CORE: return "Low memory";
    case FR_TOO_MANY_OPEN_FILES: return "Too many open files";
    default: return "Card error";
    }
}

static void show_error(lv_obj_t *label, const char *what, FRESULT fr)
{
    lv_label_set_text_fmt(label, "%s\n%s (%d)", what, fr_text(fr), fr);
}

static bool visible(const FILINFO *f)
{
    const char *n = f->fname;
    if (f->fattrib & (AM_HID | AM_SYS)) return false;
    if (n[0] == '.' && (n[1] == 0 || (n[1] == '.' && n[2] == 0))) return false;
    return true;
}

static bool is_text_name(const char *n)
{
    const char *dot = NULL;
    for (const char *p = n; *p; p++) if (*p == '.') dot = p;
    if (!dot) return false;
    const char exts[][4] = { "txt", "log", "md", "csv", "ini", "lrc" };
    for (unsigned e = 0; e < sizeof(exts) / sizeof(exts[0]); e++) {
        const char *x = exts[e], *p = dot + 1;
        while (*x && (*p | 0x20) == *x) p++, x++;
        if (!*x && !*p) return true;
    }
    return false;
}

static bool at_root(const struct fb *st) { return st->path[3] == 0; }   /* "0:/" */

/* ------------------------------------------------------------------ folder list */

static void set_title(struct fb *st)
{
    char t[40];
    const char *last = st->path + 3;
    for (const char *p = st->path; *p; p++) if (*p == '/') last = p + 1;
    if (at_root(st)) last = "Files";
    sanitize(last, t, sizeof(t));
    lv_label_set_text(st->title, t);
}

/* Walk the folder: fill the rows of the current page; with `full`, also count every entry.
 * The folder is opened and closed here, on every path. */
static void list_refresh(struct fb *st, bool full)
{
    struct fb_io *io = st->io;
    if (!io) return;                        /* build() ran out of memory: keep its message */
    char *names = io->out, *sizes = io->out + NAMES_CAP;
    size_t nk = 0, sk = 0;
    uint32_t first = (uint32_t)st->page * ROWS, idx = 0;
    names[0] = sizes[0] = 0;
    set_title(st);

    FRESULT fr = f_opendir(&io->u.dir, st->path);
    if (fr == FR_OK) {
        for (;;) {
            fr = f_readdir(&io->u.dir, &io->fno);
            if (fr != FR_OK || io->fno.fname[0] == 0) break;
            if (!visible(&io->fno)) continue;
            if (idx >= first && idx < first + ROWS) {
                char clean[64], sz[12];
                if (nk) { names[nk++] = '\n'; sizes[sk++] = '\n'; }
                sanitize(io->fno.fname, clean, sizeof(clean));
                nk = fit(st, names, nk, NAMES_CAP, clean, NAME_W - 4);
                if (io->fno.fattrib & AM_DIR) sk = cat(sizes, sk, OUT_CAP - NAMES_CAP, "DIR");
                else { fmt_size(io->fno.fsize, sz); sk = cat(sizes, sk, OUT_CAP - NAMES_CAP, sz); }
            }
            idx++;
            if (!full && idx >= first + ROWS) break;
        }
        f_closedir(&io->u.dir);
    }
    if (full) st->count = fr == FR_OK ? idx : 0;

    if (fr != FR_OK) {
        show_error(st->names, "Can't list folder", fr);
        lv_label_set_text(st->sizes, "");
        st->count = 0;
    } else if (!st->count) {
        lv_label_set_text(st->names, "(empty folder)");
        lv_label_set_text(st->sizes, "");
    } else {
        lv_label_set_text(st->names, names);
        lv_label_set_text(st->sizes, sizes);
    }
    uint32_t pages = st->count ? (st->count + ROWS - 1) / ROWS : 1;
    lv_label_set_text_fmt(st->pageinfo, "%d/%d", (int)st->page + 1, (int)pages);
}

static void enter_folder(struct fb *st, const char *name)
{
    size_t n = tb_strlen(st->path), k = n;
    if (st->path[k - 1] != '/') k = cat(st->path, k, PATH_CAP, "/");
    size_t need = tb_strlen(name);
    if (k + need + 1 >= PATH_CAP) {
        st->path[n] = 0;
        lv_label_set_text(st->pageinfo, "too deep");
        return;
    }
    cat(st->path, k, PATH_CAP, name);
    st->page = 0;
    list_refresh(st, true);
}

static void go_parent(struct fb *st)
{
    size_t n = tb_strlen(st->path);
    while (n > 3 && st->path[n - 1] != '/') n--;
    if (n > 3) n--;                         /* drop the '/' too, except the root's */
    st->path[n] = 0;
    st->page = 0;
    list_refresh(st, true);
}

/* ------------------------------------------------------------------ reader */

/* Lay out one page from s[0..len) into `out` (lines separated by '\n', each narrower than
 * TEXT_MAXW): word wrap, tabs as spaces, '\r' and control characters dropped, one '?' per
 * non-ASCII character. Returns the number of input bytes the page used (> 0 when len > 0). */
static uint32_t layout(const struct fb *st, const uint8_t *s, uint32_t len, bool file_start, char *out)
{
    uint32_t i = 0, brk_in = 0;
    int o = 0, brk_out = -1, x = 0, lines = 0;
    bool cont = false, soft = false;
    if (file_start && len >= 3 && s[0] == 0xEF && s[1] == 0xBB && s[2] == 0xBF) i = 3;   /* UTF-8 BOM */
    while (i < len) {
        uint8_t b = s[i];
        if (b == '\n') {
            i++;
            if (++lines >= LINES) break;
            out[o++] = '\n'; x = 0; brk_out = -1; cont = soft = false;
            continue;
        }
        if (b >= 0x80 && b < 0xC0 && cont) { i++; continue; }
        cont = b >= 0x80;
        char c = b == '\t' ? ' ' : b >= 0x80 ? '?' : (char)b;
        if ((uint8_t)c < 0x20 || c == 0x7F || (c == ' ' && soft && x == 0)) { i++; continue; }
        int w = glyph_w(st, c);
        if (x + w > TEXT_MAXW) {            /* soft wrap: at the last space if there is one */
            if (brk_out >= 0) { o = brk_out; i = brk_in; }
            if (++lines >= LINES) break;
            out[o++] = '\n'; x = 0; brk_out = -1; cont = false; soft = true;
            continue;
        }
        out[o++] = c; x += w; i++;
        if (c == ' ') { brk_out = o - 1; brk_in = i; }
        if (o >= OUT_CAP - 2) break;
    }
    out[o] = 0;
    return i ? i : len;
}

static FRESULT read_at(struct fb *st, uint32_t ofs, uint32_t want, UINT *got)
{
    *got = 0;
    FRESULT fr = f_lseek(&st->io->u.fil, ofs);
    if (fr == FR_OK) fr = f_read(&st->io->u.fil, st->io->win, want, got);
    return fr;
}

static void render_page(struct fb *st)
{
    UINT got;
    FRESULT fr = read_at(st, st->pos, WIN, &got);
    if (fr != FR_OK) {
        show_error(st->text, "Read failed", fr);
        st->next = st->pos;
        return;
    }
    st->io->out[0] = 0;
    uint32_t used = got ? layout(st, st->io->win, got, st->pos == 0, st->io->out) : 0;
    st->next = st->pos + used;
    if (!got && !st->pos) lv_label_set_text(st->text, "(empty file)");
    else lv_label_set_text(st->text, st->io->out);
    uint32_t pct = !st->fsize ? 100 : st->fsize > 0x1000000 ? st->next / (st->fsize / 100)
                                                            : st->next * 100 / st->fsize;
    if (pct > 100 || !got) pct = 100;
    lv_label_set_text_fmt(st->pct, "%d%%", (int)pct);
}

static void next_page(struct fb *st)
{
    if (st->next <= st->pos || st->next >= st->fsize) return;
    if (st->hist_n == HIST) {               /* forget the oldest; "back" then re-flows from an anchor */
        for (int i = 1; i < HIST; i++) st->hist[i - 1] = st->hist[i];
        st->hist_n--;
    }
    st->hist[st->hist_n++] = st->pos;
    st->pos = st->next;
    render_page(st);
}

/* No history: re-flow from up to WIN bytes earlier (from a line start) and take the last page
 * that starts before the current one. */
static uint32_t find_prev(struct fb *st)
{
    uint32_t cur = st->pos, anchor = cur > WIN ? cur - WIN : 0, i = 0;
    UINT got;
    if (read_at(st, anchor, cur - anchor, &got) != FR_OK || !got) return anchor;
    const uint8_t *w = st->io->win;
    if (anchor) {
        while (i < got && w[i] != '\n') i++;
        if (i < got) i++; else for (i = 0; i < got && (w[i] & 0xC0) == 0x80; i++) {}
    }
    uint32_t last = i;
    while (i < got) {
        last = i;
        i += layout(st, w + i, got - i, anchor + i == 0, st->io->out);
    }
    return anchor + last;
}

static void prev_page(struct fb *st)
{
    if (!st->pos) return;
    st->pos = st->hist_n ? st->hist[--st->hist_n] : find_prev(st);
    render_page(st);
}

static void open_reader(struct fb *st, const char *name)
{
    size_t n = tb_strlen(st->path), k = n;
    if (st->path[k - 1] != '/') k = cat(st->path, k, PATH_CAP, "/");
    if (k + tb_strlen(name) + 1 >= PATH_CAP) {
        st->path[n] = 0;
        lv_label_set_text(st->pageinfo, "too long");
        return;
    }
    cat(st->path, k, PATH_CAP, name);
    FRESULT fr = f_open(&st->io->u.fil, st->path, FA_READ | FA_OPEN_EXISTING);
    st->path[n] = 0;                        /* path stays the folder */
    if (fr != FR_OK) {
        show_error(st->names, "Can't open file", fr);
        lv_label_set_text(st->sizes, "");
        st->count = 0;                      /* next tap on ^/v re-lists the folder */
        return;
    }
    st->file_open = true;
    uint64_t sz = fb_fil_size(&st->io->u.fil);
    st->fsize = sz > 0xFFFFFF00u ? 0xFFFFFF00u : (uint32_t)sz;   /* huge files: first ~4 GB only */
    st->pos = st->next = 0;
    st->hist_n = 0;
    lv_obj_add_flag(st->files_view, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(st->reader_view, LV_OBJ_FLAG_HIDDEN);
    render_page(st);
}

static void close_file(struct fb *st)
{
    if (st->file_open) {
        f_close(&st->io->u.fil);
        st->file_open = false;
    }
}

/* ------------------------------------------------------------------ events */

static void list_cb(lv_event_t *e)
{
    struct fb *st = tb_state();
    lv_indev_t *indev = lv_indev_get_act();
    if (!st || st->file_open || !indev || !st->count) return;
    lv_point_t p; fb_area_t a;
    lv_indev_get_point(indev, &p);
    lv_obj_get_coords(lv_event_get_target(e), &a);
    int row = (p.y - a.y1) / ROW_H;
    if (row < 0 || row >= ROWS) return;
    uint32_t want = (uint32_t)st->page * ROWS + row, idx = 0;
    if (want >= st->count) return;

    struct fb_io *io = st->io;
    FRESULT fr = f_opendir(&io->u.dir, st->path);
    bool found = false;
    if (fr == FR_OK) {
        while ((fr = f_readdir(&io->u.dir, &io->fno)) == FR_OK && io->fno.fname[0]) {
            if (!visible(&io->fno)) continue;
            if (idx++ == want) { found = true; break; }
        }
        f_closedir(&io->u.dir);             /* closed before the FIL reuses the same memory */
    }
    if (!found) { list_refresh(st, true); return; }   /* folder changed or error: re-list */
    if (io->fno.fattrib & AM_DIR) enter_folder(st, io->fno.fname);
    else if (is_text_name(io->fno.fname)) open_reader(st, io->fno.fname);
    else lv_label_set_text(st->pageinfo, "not text");
}

static void files_back_cb(lv_event_t *e)
{
    struct fb *st = tb_state();
    (void)e;
    if (!st || st->file_open) return;
    if (at_root(st)) tb_back_to_launcher();
    else go_parent(st);
}

static void page_up_cb(lv_event_t *e)
{
    struct fb *st = tb_state();
    (void)e;
    if (!st || st->file_open) return;
    if (!st->count) { st->page = 0; list_refresh(st, true); return; }   /* retry after an error */
    if (st->page) { st->page--; list_refresh(st, false); }
}

static void page_down_cb(lv_event_t *e)
{
    struct fb *st = tb_state();
    (void)e;
    if (!st || st->file_open) return;
    if (!st->count) { st->page = 0; list_refresh(st, true); return; }
    if ((uint32_t)(st->page + 1) * ROWS < st->count && st->page < 0xFFFF) { st->page++; list_refresh(st, false); }
}

static void reader_back_cb(lv_event_t *e)
{
    struct fb *st = tb_state();
    (void)e;
    if (!st) return;
    close_file(st);
    lv_obj_add_flag(st->reader_view, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(st->files_view, LV_OBJ_FLAG_HIDDEN);
    list_refresh(st, true);
}

/* Tap the left/right half for the previous/next page, or swipe (left/up = next). */
static void text_cb(lv_event_t *e)
{
    struct fb *st = tb_state();
    if (!st || !st->file_open) return;
    lv_event_code_t code = lv_event_get_code(e);
    lv_indev_t *indev = lv_indev_get_act();
    if (code == LV_EVENT_PRESSED) {
        if (!indev) return;
        lv_indev_get_point(indev, &st->touch_start);
        st->touch_last = st->touch_start;
        st->touching = true;
    } else if (code == LV_EVENT_PRESSING) {
        if (indev && st->touching) lv_indev_get_point(indev, &st->touch_last);
    } else if ((code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) && st->touching) {
        st->touching = false;
        int32_t dx = st->touch_last.x - st->touch_start.x, dy = st->touch_last.y - st->touch_start.y;
        int32_t ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
        bool next;
        if (ax < 12 && ay < 12) next = st->touch_last.x >= TB_W / 2;
        else if (ax > ay) next = dx < 0;
        else next = dy < 0;
        if (next) next_page(st); else prev_page(st);
    }
}

/* ------------------------------------------------------------------ build / close */

static lv_obj_t *panel(lv_obj_t *parent, lv_coord_t x, lv_coord_t y, lv_coord_t w, lv_coord_t h)
{
    lv_obj_t *o = lv_obj_create(parent);
    tb_style_box(o, BG, 0);
    lv_obj_set_size(o, w, h);
    lv_obj_set_pos(o, x, y);
    return o;
}

static lv_obj_t *label(lv_obj_t *parent, lv_coord_t x, lv_coord_t y, lv_coord_t w, const char *text)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_label_set_text(l, text);
    lv_obj_set_pos(l, x, y);
    if (w) lv_obj_set_width(l, w);
    return l;
}

static void build(lv_obj_t *root, void *state)
{
    struct fb *st = state;
    for (int c = 0x20; c < 0x7F; c++) st->gw[c - 0x20] = (uint8_t)lv_font_get_glyph_width(&lv_font_montserrat_16, c, 0);
    cat(st->path, 0, PATH_CAP, "0:/");

    /* Folder list: "<" title | rows (name, size) | ^ page v */
    st->files_view = panel(root, 0, 0, TB_W, TB_H);
    lv_obj_t *b = tb_button(st->files_view, "<", 0x3a4a5a, 24, 20, files_back_cb);
    lv_obj_set_pos(b, TB_MARGIN, TB_MARGIN);
    st->title = label(st->files_view, 30, 3, 72, "");        /* stops before the battery icon */
    lv_label_set_long_mode(st->title, FB_LABEL_LONG_DOT);

    st->list = panel(st->files_view, 0, LIST_Y, TB_W, LIST_H);
    lv_obj_set_style_bg_color(st->list, lv_color_hex(0x0b1520), LV_PART_MAIN);
    lv_obj_add_event_cb(st->list, list_cb, LV_EVENT_CLICKED, NULL);
    st->names = label(st->list, 3, 2, NAME_W, "");
    st->sizes = label(st->list, NAME_W, 2, TB_W - NAME_W - 3, "");
    yp3_style_num(st->names, LV_STYLE_TEXT_LINE_SPACE, ROW_H - 18, LV_PART_MAIN);
    yp3_style_num(st->sizes, LV_STYLE_TEXT_LINE_SPACE, ROW_H - 18, LV_PART_MAIN);
    lv_obj_set_style_text_align(st->sizes, FB_TEXT_ALIGN_RIGHT, LV_PART_MAIN);
    lv_obj_set_style_text_color(st->sizes, lv_color_hex(0x9fb3c8), LV_PART_MAIN);
    lv_label_set_long_mode(st->names, FB_LABEL_LONG_CLIP);
    lv_label_set_long_mode(st->sizes, FB_LABEL_LONG_CLIP);

    lv_coord_t fy = LIST_Y + LIST_H + 2, fh = TB_H - fy - TB_MARGIN;
    b = tb_button(st->files_view, "^", 0x2c3e50, 34, fh, page_up_cb);
    lv_obj_set_pos(b, TB_MARGIN, fy);
    b = tb_button(st->files_view, "v", 0x2c3e50, 34, fh, page_down_cb);
    lv_obj_set_pos(b, TB_W - 34 - TB_MARGIN, fy);
    st->pageinfo = label(st->files_view, 38, fy + 2, 52, "");
    lv_obj_set_style_text_align(st->pageinfo, 2 /* CENTER */, LV_PART_MAIN);
    lv_label_set_long_mode(st->pageinfo, FB_LABEL_LONG_CLIP);

    /* Reader: "<" percent | text (tap halves / swipe) */
    st->reader_view = panel(root, 0, 0, TB_W, TB_H);
    lv_obj_add_flag(st->reader_view, LV_OBJ_FLAG_HIDDEN);
    b = tb_button(st->reader_view, "<", 0x3a4a5a, 24, 20, reader_back_cb);
    lv_obj_set_pos(b, TB_MARGIN, TB_MARGIN);
    st->pct = label(st->reader_view, 30, 3, 70, "");
    lv_obj_t *page = panel(st->reader_view, 0, TEXT_Y, TB_W, TB_H - TEXT_Y);
    lv_obj_set_style_bg_color(page, lv_color_hex(0x0b1520), LV_PART_MAIN);
    lv_obj_clear_flag(page, LV_OBJ_FLAG_SCROLL_CHAIN);
    lv_obj_add_event_cb(page, text_cb, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(page, text_cb, LV_EVENT_PRESSING, NULL);
    lv_obj_add_event_cb(page, text_cb, LV_EVENT_RELEASED, NULL);
    lv_obj_add_event_cb(page, text_cb, LV_EVENT_PRESS_LOST, NULL);
    st->text = label(page, 2, 1, TEXT_W, "");
    lv_label_set_long_mode(st->text, FB_LABEL_LONG_CLIP);
    lv_obj_clear_flag(st->text, LV_OBJ_FLAG_CLICKABLE);

    st->io = lv_mem_alloc(sizeof(struct fb_io));
    if (!st->io) { lv_label_set_text(st->names, "Out of memory"); return; }
    memset(st->io, 0, sizeof(struct fb_io));
    list_refresh(st, true);
}

static void fb_close(void *state)
{
    struct fb *st = state;
    if (!st->io) return;
    close_file(st);                         /* the folder is never left open between events */
    lv_mem_free(st->io);
    st->io = NULL;
}

TB_APP(50, files, "Files", 0x16a085, sizeof(struct fb), build, fb_close);
