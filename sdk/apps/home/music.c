/* Now Playing: a remote for the stock audio engine (MediaTask), see notes/research.md section 1.
 * It never plays files itself: buttons send the same MediaTask commands the stock music page sends
 * (as audio_cmd_cur / audio_play_from do, but never waiting) and a 100 ms timer reads the presenter's audio state, which the
 * presenter keeps current on every media reply whatever page is shown. Music keeps playing when the app
 * is left. Volume: the hardware keys (the stock volume overlay shows on top).
 *
 * Track info (media-DB path, ID3 title/artist, cover, .lrc lyrics) is loaded by a worker task, never in the
 * view task: the firmware's task watchdog (0xD664CC: every registered task must check in, or /dev/wdog is not
 * refreshed) resets the player when ViewTask blocks on the DB mutex, FatFs and the JPEG decode while
 * MediaTask streams from the same card. The stock Pictures viewer does the same (its own "_pic_proc_" task,
 * os_task_create 0xD1AE94, priority 1, stack 0x400). The view task only starts the worker, polls its done flag
 * and deletes it after it has finished, so os_task_delete never waits in the view task, except in close(),
 * where the worker is told to abort first.
 *
 * Skips are batched: taps only count (and show the target track number); one command goes out after
 * SKIP_QUIET_MS without taps, and the next batch waits for the track to change (or SKIP_COOLDOWN_MS).
 * Commands never wait: MediaTaskQue holds 4 messages and the stock sender waits forever when it is full,
 * which froze the player when skipping fast (media_send). Text: Arabic is shaped into our own font
 * (music_ar.c, music_font.c); the firmware has none with Arabic glyphs. */
#include "toolbox.h"
#include "music_art.h"
#include "music_icons.h"
#include "music_lrc.h"
#include "music_font.h"
#include "ui_fonts.h"
#include "pl_store.h"
#include "music_queue.h"
#include "files.h"
#include "sysx.h"

/* Firmware (sdk/syms/research.txt). */
void *task_by_id(uint32_t id);                   /* 8 = MediaTask, its queue at +0x28 (4 x 32 B) */
int os_queue_send(void *queue, const void *msg, uint32_t timeout);   /* 0 ok, -1 full */
uint8_t media_status(void);                      /* & 0xEF: 0 idle, 1 play, 2 pause */
uint32_t audio_list_count(uint32_t playlist);    /* tracks in a playlist (media DB) */
int audio_get_title(uint32_t playlist, uint32_t index, char *buf, int n);
int audio_get_path(uint32_t playlist, uint32_t index, char *buf);   /* buf >= 0x100 */
uint8_t yp3_indev_gesture_dir(lv_indev_t *indev);   /* gesture direction, as the stock home reads it */
void *os_task_create(void (*fn)(void *), void *arg, const char *name, uint32_t prio, uint32_t stack);
void os_task_delete(void *task);
void *os_calloc(uint32_t n, uint32_t size);
void vPortFree(void *p);
uint32_t xPortGetFreeHeapSize(void);

struct pstr_audio {                              /* 0x81BAC8, notes/research.md "Getters", now-playing-ui.md 3 */
    uint8_t playlist, loop;
    uint8_t pad[2];
    uint32_t pos, duration;                      /* seconds */
    int32_t speed;                               /* +0x0C */
    uint8_t pad2[0x16 - 0x10];
    uint8_t ab;                                  /* +0x16 A-B state */
    uint8_t pad3;
    uint32_t ab_a, ab_b;                         /* +0x18, +0x1C */
    uint32_t index, count;                       /* count: only set once the stock music page picked a list */
};
_Static_assert(__builtin_offsetof(struct pstr_audio, index) == 0x20, "pstr_audio.index");
_Static_assert(__builtin_offsetof(struct pstr_audio, ab_a) == 0x18, "pstr_audio.ab_a");
#define PSTR_AUDIO ((volatile struct pstr_audio *)0x0081BAC8)
#define VENDOR_FONT ((const void *)0x00819AE4)   /* the UI text font: Latin-1, Hebrew, GB2312; no Arabic */

#define TICK_MS 100
#define SKIP_QUIET_MS 400
#define SKIP_COOLDOWN_MS 1500
#define CFG_PATH "0:/MUSIC.CFG"                 /* "lyrics_delay_ms=500" */
#define DELAY_DEFAULT 500                        /* lyrics were early on the device: MediaTask's position runs ahead */
#define DELAY_STEP 250
#define DELAY_MAX 5000
#define SAVE_AFTER_MS 1500
#define STR_CAP 0x100                            /* audio_get_title / audio_get_path need >= 0xFF bytes */
#define LRC_FILE_CAP 12288                       /* bigger .lrc files are read up to this */
#define LRC_HEAP_FLOOR (50 * 1024)               /* as music_art.c's HEAP_FLOOR: a load never takes the heap below */
#define WORKER_PRIO 1                            /* as the stock picture task */
#define WORKER_STACK 0x600                       /* stock picture task: 0x400 */
#define LABEL_DOT 1
#define LABEL_SCROLL_CIRCULAR 3
#define TEXT_CENTER 2
#define GRAD_VER 1
#define LYR_ROWS 4
#define LIST_ROWS 5
#define LIST_CAP 96                              /* bytes kept per song title in the list */
#define SLOT_N (2 + LYR_ROWS + LIST_ROWS)        /* text slots: title, sub, lyric rows, song list rows */
#define SLOT_LIST (2 + LYR_ROWS)
#define INFO_DELAY_MS 2000                       /* the worker reads a new track this long after it starts: the
                                                  * audio engine (and Bluetooth) set up their buffers first */
#define SEL_MAX 99                               /* songs ticked at once (batch add) */
#define TRASH_N 6
/* LVGL's pool is 40 KiB, shared with the stock UI, and its out-of-memory assert spins until the task watchdog
 * resets the player (notes/lvgl.md). So everything beyond Now Playing (song list, play-mode menu, library
 * screens) is built when opened and deleted when closed, and only while this much is free (bytes). */
#define MEM_RESERVE 4096                         /* left for drawing (LVGL's temporary buffers) and the stock popups */
#define MEM_DEBUG 0                              /* 1: heading shows free / biggest block / lowest seen (KiB), and
                                                  * a memory line goes to the log every 2 s */
#define MEM_PANEL 6144
#define MEM_ROW 1024
#include "music_lib.h"
#define SCROLL_TICK_MS 40
#define SCROLL_PAUSE_MS 1500
#define LABEL_WRAP 0
#define LABEL_CLIP 4
#define TEXT_LEFT 1
#define TEXT_RIGHT 3
#define LETTER_SPACE 90                          /* LV_STYLE_TEXT_LETTER_SPACE (inherited, layout refresh) */

/* Layout (128 x 160; the battery icon covers x >= 104, y < 12). The approved design, at 1x. */
#define HEADER_H 16
#define COVER_Y 18
#define COVER_X ((TB_W - MUSIC_ART_SIZE) / 2)
#define TITLE_Y 92
#define SUB_Y 110
#define BAR_Y 127
#define TIME_Y 130
#define CTRL_Y 141
#define LYR_Y 18                                 /* lyrics rows: previous, current (2 lines), next, next */
#define TIMING_Y 70                              /* the timing sheet's top */

#define COL_BG_BOTTOM 0x0e1320
#define COL_BG_TOP 0x1d2440                      /* without a cover */
#define COL_ACCENT 0x3ddc97
#define COL_TEXT 0xeef2f8
#define COL_DIM 0x9aa6ba
#define COL_FAINT 0x56607a
#define COL_TRACK 0x2b3448
#define COL_PANEL 0x1a2133

/* Shared with the worker. The view task writes pl/idx/abort before starting it and reads the results only
 * after done is set; the worker writes nothing after done. Results the view takes over (lrc) are swapped. */
enum { JOB_INFO, JOB_SAVE, JOB_LIST, JOB_LIB };

struct job {
    void *task;                                  /* NULL: no worker */
    uint8_t kind;
    bool cfg_ok;                                 /* JOB_INFO read the settings file (delay) */
    int16_t delay;                               /* JOB_INFO: read; JOB_SAVE: to write */
    uint32_t pl, idx;
    volatile uint8_t done, abort;
    bool path_ok, title_ok, art_ok;
    uint32_t count;
    struct lrc *lrc;                             /* FreeRTOS heap, NULL if none */
    struct music_tags tags;
    char path[STR_CAP];
    char title[STR_CAP];                         /* media-DB name (file name), fallback for tags.title */
    uint32_t list_first;                         /* JOB_LIST: titles of tracks list_first.. (list_n of them) */
    uint8_t list_n;
    char list[LIST_ROWS][LIST_CAP];
    bool list_pick, list_fav;                    /* JOB_LIST for the picker (13): also which rows are in the target */
    uint8_t list_in;                             /* bit r: row r is already in it */
    uint8_t lib_op;                              /* JOB_LIB: the music_lib.inc operation */
};

/* A line of text in a clipping box. Arabic that doesn't fit is scrolled by us, right to left: the firmware calls
 * lv_init(0), which clears LVGL's RTL flag 0x8239AF, so lv_label's own circular scroll (lv_label_refr_text
 * 0xD7E230) always runs left to right and would start with the end of an Arabic line. */
struct slot {
    lv_obj_t *label;
    lv_coord_t box_w, text_w, x;
    uint8_t mode;                                /* long mode for non-Arabic text; LABEL_WRAP: two lines */
    bool small;                                  /* plain ASCII text uses the small UI font */
    uint8_t phase;                               /* 0 pause at the start, 1 moving, 2 pause at the end */
    bool scroll;
    uint32_t t;
};

struct music {
    lv_obj_t *root, *cover, *art_img, *note_img, *title, *sub, *lyr_box, *lyr[LYR_ROWS];
    lv_obj_t *bar, *knob, *t_pos, *t_dur, *play_icon, *heading, *lib_btn, *pill, *sheet;
    lv_obj_t *mode_icon, *mode_one, *mode_menu, *mode_check[4];
    uint8_t shown_mode;
    lv_obj_t *list_box, *list_row[LIST_ROWS];
    bool list_view, list_want;                   /* list_want: a page of titles must be loaded */
    uint32_t list_first;                         /* first track shown in the list */
    uint32_t swipe_tick;                         /* a pressed row still clicks on release after a swipe */
    /* Batch add (design 11-13): ticking songs in the song list. pick: adding to one playlist from it (13), which
     * lists all songs (playlist 0) and shows the ones already in it ticked and grey. */
    bool sel_mode, pick, pick_fav, long_pressed, add_many;
    uint8_t sel_n, list_in;
    uint32_t sel_pl, pick_count;
    uint16_t sel[SEL_MAX];                       /* indexes in list sel_pl */
    char pick_name[PL_NAME_CAP];
    lv_obj_t *sel_box[LIST_ROWS], *sel_bar, *sel_label, *sel_page, *add_title;
    /* Library / playlists (music_lib.inc) */
    struct lib *lib;                             /* FreeRTOS heap while the app is open, NULL until first used */
    lv_obj_t *lib_panel, *lib_scroll, *pl_panel, *pl_more, *pl_title, *pl_sub, *pl_menu;
    lv_obj_t *pl_row[4], *pl_num[4], *add_panel, *add_song, *add_list, *new_panel, *new_name, *new_kb, *add_btn;
    lv_timer_t *kb_timer;
    lv_obj_t *trash[TRASH_N];                    /* closed screens, deleted by trash_timer */
    lv_timer_t *trash_timer;
    uint32_t mem_low, low_tick, mem_logged, alive_tick;
    uint32_t track_tick;                         /* when the track changed (0: on open, load at once) */                  /* MEM_DEBUG: lowest free seen; when LOW MEM was shown */
    void (*after)(struct music *st);             /* runs once the trash is gone: opens the next screen */
    int after_arg;
    char new_buf[32];
    uint8_t new_len;
    bool new_add, kb_digits;
    lv_timer_t *timer, *scroll_timer;
    struct slot slot[SLOT_N];
    uint32_t shown_index, shown_pos, shown_dur, count;
    uint32_t pos_tick;                           /* lv_tick when pstr_audio.pos last changed */
    uint8_t shown_state;
    bool loaded, lyrics_view;
    int lyr_line;                                /* line shown, -2 = none yet */
    lv_obj_t *sync_label;
    int16_t lyr_delay;                           /* ms the lyrics are shown later than MediaTask's position */
    bool cfg_loaded, save_dirty;
    uint32_t save_tick;
    int16_t skip_pending;
    uint32_t skip_tap, skip_sent;
    uint32_t skip_from;                          /* index when the last batch was sent */
    struct lrc *lrc;
    void *font_ar;                               /* music_font_create(): Arabic + Latin, NULL if out of memory */
    char shaped[384], line[192], lat[256];
    struct job job;
    struct music_art art;
};

static uint8_t play_state(void) { return media_status() & 0xEF; }

/* audio_send_media_cmd 0xD22048 without its wait-forever: MediaTaskQue holds 4 messages, and a ViewTask blocked
 * on it froze the player (notes/now-playing-ui.md section 3). Same 32-byte message; -1 when the queue is full.
 * audio_cmd_cur(c) = media_send(c, playlist, index, pos); audio_play_from(s) = media_send(0, playlist, index, s). */
static int media_send(uint8_t cmd, uint8_t pl, uint32_t idx, uint32_t t)
{
    uint8_t m[32] = { 0x0B, 0x08, 7 };
    m[8] = cmd;
    m[9] = pl;
    for (int i = 0; i < 4; i++) { m[13 + i] = (uint8_t)(idx >> 8 * i); m[17 + i] = (uint8_t)(t >> 8 * i); }
    void *task = task_by_id(8);
    return task ? os_queue_send((uint8_t *)task + 0x28, m, 0) : -1;
}

static int media_cmd_cur(uint8_t cmd)
{
    return media_send(cmd, PSTR_AUDIO->playlist, PSTR_AUDIO->index, PSTR_AUDIO->pos);
}

/* Tracks in the current list: the presenter's cached count, else the one the worker read from the DB. */
static uint32_t list_count(struct music *st)
{
    uint32_t n = PSTR_AUDIO->count;
    return n ? n : st->count;
}

/* Tracks in the song list: the playing list, or all songs for the picker (13). */
static uint32_t list_total(struct music *st)
{
    return st->pick ? st->pick_count : list_count(st);
}

static int sel_find(const struct music *st, uint32_t idx)
{
    for (int i = 0; i < st->sel_n; i++) if (st->sel[i] == idx) return i;
    return -1;
}

/* The worker is adding the ticked songs: they must not change under it. */
static bool sel_busy(const struct music *st)
{
    return st->lib && (st->lib->op || (st->job.task && st->job.kind == JOB_LIB));
}

static struct slot *slot_of(struct music *st, lv_obj_t *l)
{
    for (int i = 0; i < SLOT_N; i++) if (st->slot[i].label == l) return &st->slot[i];
    return NULL;
}

static lv_coord_t text_width(const void *font, const char *s)
{
    const uint8_t *p = (const uint8_t *)s;
    lv_coord_t w = 0;
    while (*p) {
        uint32_t c = *p++;
        if (c >= 0xE0) { c = (c & 15) << 12 | (uint32_t)(p[0] & 0x3F) << 6 | (p[1] & 0x3F); p += 2; }
        else if (c >= 0xC0) { c = (c & 31) << 6 | (p[0] & 0x3F); p += 1; }
        w += (lv_coord_t)lv_font_get_glyph_width((const lv_font_t *)font, c, 0);
    }
    return w;
}

static bool is_ascii(const char *t)
{
    while (*t) if ((uint8_t)*t++ >= 0x80) return false;
    return true;
}

/* Back to plain text: the firmware font (the small UI font for ASCII in small slots), full box width, the
 * label's own long mode. */
static void slot_plain(struct music *st, lv_obj_t *l, const char *t)
{
    struct slot *s = slot_of(st, l);
    lv_obj_set_style_text_font(l, s && s->small && is_ascii(t) ? tb_font_small() : VENDOR_FONT, LV_PART_MAIN);
    if (!s) return;
    s->scroll = false;
    lv_label_set_long_mode(l, s->mode);
    lv_obj_set_width(l, s->box_w);
    lv_obj_set_style_text_align(l, TEXT_CENTER, LV_PART_MAIN);
    lv_obj_set_pos(l, 0, 0);
}

/* st->shaped = t split at a word boundary into two lines that fit w (the second one may be cut), each shaped. */
static void ar_two_lines(struct music *st, const char *t, lv_coord_t w)
{
    uint32_t n = 0, cut = 0;
    while (t[n] && n < sizeof(st->line) - 1) {
        uint32_t e = n;
        while (t[e] && t[e] != ' ') e++;         /* next word end */
        if (e >= sizeof(st->line)) break;
        for (uint32_t i = 0; i < e; i++) st->line[i] = t[i];
        st->line[e] = 0;
        music_ar_shape(st->line, st->shaped, sizeof(st->shaped));
        if (cut && text_width(st->font_ar, st->shaped) > w) break;
        cut = e;
        n = t[e] ? e + 1 : e;
    }
    if (!cut) cut = n;
    for (uint32_t i = 0; i < cut; i++) st->line[i] = t[i];
    st->line[cut] = 0;
    music_ar_shape(st->line, st->shaped, sizeof(st->shaped));
    uint32_t k = 0;
    while (st->shaped[k]) k++;
    const char *rest = t[cut] ? t + cut + 1 : t + cut;
    if (*rest && k + 2 < sizeof(st->shaped)) {
        st->shaped[k++] = '\n';
        music_ar_shape(rest, st->shaped + k, sizeof(st->shaped) - k);
    }
}

/* Arabic goes through the shaper and our font, laid out right to left; everything else uses the firmware's UI
 * font (Latin-1, CJK). */
static void set_text(struct music *st, lv_obj_t *l, const char *t)
{
    if (music_has_cyrillic(t)) { music_translit(t, st->lat, sizeof(st->lat)); t = st->lat; }   /* no Cyrillic font */
    struct slot *s = slot_of(st, l);
    if (!st->font_ar || !music_ar_has(t) || !s) {
        slot_plain(st, l, t);
        lv_label_set_text(l, t);
        return;
    }
    lv_obj_set_style_text_font(l, st->font_ar, LV_PART_MAIN);
    if (s->mode == LABEL_WRAP) {                 /* two lines, each shaped on its own so it reads right to left */
        ar_two_lines(st, t, s->box_w);
        s->scroll = false;
        lv_label_set_long_mode(l, LABEL_CLIP);
        lv_obj_set_width(l, s->box_w);
        lv_obj_set_style_text_align(l, TEXT_RIGHT, LV_PART_MAIN);
        lv_obj_set_pos(l, 0, 0);
        lv_label_set_text(l, st->shaped);
        return;
    }
    music_ar_shape(t, st->shaped, sizeof(st->shaped));
    lv_label_set_long_mode(l, LABEL_CLIP);
    s->text_w = text_width(st->font_ar, st->shaped);
    if (s->text_w <= s->box_w) {                 /* fits: centred, still */
        s->scroll = false;
        lv_obj_set_width(l, s->box_w);
        lv_obj_set_style_text_align(l, TEXT_CENTER, LV_PART_MAIN);
        lv_obj_set_pos(l, 0, 0);
    } else {                                     /* too long: show its start (right end), scroll if allowed */
        lv_obj_set_width(l, s->text_w + 2);
        lv_obj_set_style_text_align(l, TEXT_LEFT, LV_PART_MAIN);
        s->x = s->box_w - s->text_w - 2;
        lv_obj_set_pos(l, s->x, 0);
        s->scroll = s->mode == LABEL_SCROLL_CIRCULAR;
        s->phase = 0;
        s->t = lv_tick_get();
    }
    lv_label_set_text(l, st->shaped);
}

static void scroll_cb(lv_timer_t *t)
{
    struct music *st = tb_state();   /* lv_timer_t layout is unverified: no user_data */
    (void)t;
    if (!st) return;
    uint32_t now = lv_tick_get();
    for (int i = 0; i < SLOT_N; i++) {
        struct slot *s = &st->slot[i];
        if (!s->scroll) continue;
        if (s->phase != 1) {
            if (now - s->t < SCROLL_PAUSE_MS) continue;
            if (s->phase == 2) { s->x = s->box_w - s->text_w - 2; lv_obj_set_pos(s->label, s->x, 0); s->phase = 0; s->t = now; continue; }
            s->phase = 1;
        }
        if (++s->x >= 0) { s->x = 0; s->phase = 2; s->t = now; }
        lv_obj_set_pos(s->label, s->x, 0);
    }
}

/* ------------------------------------------------------------------ worker task */

static struct lrc *load_lrc(const char *song)
{
    char *path = os_calloc(1, STR_CAP);
    FIL *fp = os_calloc(1, sizeof(FIL));
    struct lrc *l = NULL;
    if (!path || !fp || !lrc_path_for(song, path, STR_CAP)) goto out;
    if (f_open(fp, path, FA_READ | FA_OPEN_EXISTING) != 0) goto out;
    uint64_t size = fb_fil_size(fp);
    uint32_t n = size > LRC_FILE_CAP ? LRC_FILE_CAP : (uint32_t)size;
    /* One block sized to the file: header, lines (a timed line is >= 8 bytes), text. The file is read into the
     * text area and parsed in place: ~n + n/8*8 bytes instead of 7.4 KiB + a copy of the file. */
    uint32_t lines = n / 8 + 1 < LRC_MAX_LINES ? n / 8 + 1 : LRC_MAX_LINES;
    uint32_t need = sizeof(struct lrc) + lines * sizeof(struct lrc_line) + n + 1;
    UINT br = 0;
    if (n && xPortGetFreeHeapSize() >= need + LRC_HEAP_FLOOR && (l = os_calloc(1, need))) {
        l->line = (struct lrc_line *)(l + 1);
        l->text = (char *)(l->line + lines);
        l->max_lines = (uint16_t)lines;
        l->text_cap = n + 1;
        if (f_read(fp, l->text, n, &br) != 0 || lrc_parse(l, l->text, br) == 0) { vPortFree(l); l = NULL; }
    }
    f_close(fp);
out:
    if (fp) vPortFree(fp);
    if (path) vPortFree(path);
    return l;
}

static int16_t read_delay(bool *ok)
{
    FIL *fp = os_calloc(1, sizeof(FIL));
    char buf[40] = { 0 };
    UINT br = 0;
    int32_t v = DELAY_DEFAULT, sign = 1;
    *ok = false;
    if (fp && f_open(fp, CFG_PATH, FA_READ | FA_OPEN_EXISTING) == 0) {
        if (f_read(fp, buf, sizeof(buf) - 1, &br) == 0) {
            const char *p = buf;
            while (*p && *p != '=') p++;
            if (*p == '=') {
                p++;
                if (*p == '-') { sign = -1; p++; }
                v = 0;
                while (*p >= '0' && *p <= '9') v = v * 10 + (*p++ - '0');
                v *= sign;
                if (v < -DELAY_MAX || v > DELAY_MAX) v = DELAY_DEFAULT;
                *ok = true;
            }
        }
        f_close(fp);
    }
    if (fp) vPortFree(fp);
    return (int16_t)v;
}

static void write_delay(int16_t d)
{
    FIL *fp = os_calloc(1, sizeof(FIL));
    char buf[32] = "lyrics_delay_ms=";
    uint32_t k = 16, v = d < 0 ? (uint32_t)-d : (uint32_t)d;
    char tmp[8]; int n = 0;
    if (d < 0) buf[k++] = '-';
    do { tmp[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (n) buf[k++] = tmp[--n];
    buf[k++] = '\n';
    UINT bw = 0;
    if (fp && f_open(fp, CFG_PATH, FA_WRITE | FA_CREATE_ALWAYS) == 0) {
        f_write(fp, buf, k, &bw);
        f_close(fp);
    }
    if (fp) vPortFree(fp);
}

static void lib_work(struct music *st, uint8_t op);
static void lib_done(struct music *st, uint8_t op);

/* Worker side: is a song (by pl_path_hash) in the playlist the picker adds to (lib->hash, OP_PICK_LOAD)? */
static bool lib_has_hash(const struct lib *L, uint32_t h)
{
    if (!L) return false;
    for (int i = 0; i < L->n_hash; i++) if (L->hash[i] == h) return true;
    return false;
}

static void worker(void *arg)
{
    struct music *st = arg;
    struct job *j = &st->job;
    if (j->kind == JOB_SAVE) { write_delay(j->delay); j->done = 1; return; }
    if (j->kind == JOB_LIB) { lib_work(st, j->lib_op); j->done = 1; return; }
    if (j->kind == JOB_LIST) {
        j->count = audio_list_count(j->pl);
        for (uint8_t i = 0; i < j->list_n && !j->abort; i++) {
            memset(j->title, 0, sizeof(j->title));
            j->list[i][0] = 0;
            if (j->list_first + i >= j->count) continue;
            if (audio_get_title(j->pl, j->list_first + i, j->title, 1) < 1) continue;
            uint32_t k = 0;
            while (k < LIST_CAP - 1 && j->title[k]) { j->list[i][k] = j->title[k]; k++; }
            while (k && ((uint8_t)j->list[i][k] & 0xC0) == 0x80) k--;   /* don't cut a UTF-8 character */
            j->list[i][k] = 0;
            if (j->list_pick && audio_get_path(j->pl, j->list_first + i, j->title) == 1 && j->title[0]) {
                uint32_t mask = 0;
                bool in = j->list_fav ? db_like_test(j->title, &mask) == 0 && (mask & 1)
                                      : lib_has_hash(st->lib, pl_path_hash(j->title));
                if (in) j->list_in |= (uint8_t)(1u << i);
            }
        }
        j->done = 1;
        return;
    }
    if (!st->cfg_loaded) j->delay = read_delay(&j->cfg_ok);
    memset(j->path, 0, sizeof(j->path));
    memset(j->title, 0, sizeof(j->title));
    memset(&j->tags, 0, sizeof(j->tags));
    j->count = audio_list_count(j->pl);
    j->path_ok = audio_get_path(j->pl, j->idx, j->path) == 1 && j->path[0];
    if (!j->abort) j->title_ok = audio_get_title(j->pl, j->idx, j->title, 1) >= 1 && j->title[0];
    j->title[STR_CAP - 1] = 0;
    if (j->path_ok && !j->abort) j->art_ok = music_art_decode(&st->art, j->path, &j->abort, &j->tags);
    if (j->path_ok && !j->abort) j->lrc = load_lrc(j->path);
    j->done = 1;
}

static void start_job(struct music *st, uint8_t kind, uint32_t pl, uint32_t idx)
{
    struct job *j = &st->job;
    j->kind = kind;
    j->list_first = st->list_first;
    j->list_n = LIST_ROWS;
    j->cfg_ok = false;
    if (kind == JOB_SAVE) j->delay = st->lyr_delay;
    j->pl = pl;
    j->idx = idx;
    j->done = j->abort = 0;
    if (kind == JOB_INFO) j->path_ok = j->title_ok = j->art_ok = false;   /* others keep the playing song's path
                                                                             * (the Add sheet uses it) */
    j->list_in = 0;
    j->lrc = NULL;
    j->task = os_task_create(worker, st, "music_info", WORKER_PRIO, WORKER_STACK);
}

static void drop_lrc(struct lrc **l)
{
    if (*l) vPortFree(*l);
    *l = NULL;
}

/* ------------------------------------------------------------------ view */

static void set_bg(struct music *st, uint32_t top)
{
    lv_obj_set_style_bg_color(st->root, lv_color_hex(top), LV_PART_MAIN);
}

/* Cover tint: the average colour darkened to ~35 %, so white text stays readable. */
static uint32_t tint(uint32_t c)
{
    uint32_t r = (c >> 16 & 0xFF) * 35 / 100, g = (c >> 8 & 0xFF) * 35 / 100, b = (c & 0xFF) * 35 / 100;
    return r << 16 | g << 8 | b;
}

static void update_lyrics(struct music *st, bool force);
static void list_recolor(struct music *st);
static bool list_build(struct music *st);
static bool mode_menu_build(struct music *st);
static bool lyr_build(struct music *st);
static bool sheet_build(struct music *st);

static void show_sync(struct music *st)
{
    int d = st->lyr_delay, a = d < 0 ? -d : d;
    if (st->sheet) lv_label_set_text_fmt(st->sync_label, "%s%d.%02ds", d < 0 ? "-" : "+", a / 1000, a % 1000 / 10);
    lv_label_set_text_fmt(lv_obj_get_child(st->pill, 1), "%s%d.%ds", d < 0 ? "-" : "+", a / 1000, a % 1000 / 100);
}

/* user_data: -1 = show the lyrics earlier, +1 = later. Saved by a worker once the taps stop. */
static void sync_cb(lv_event_t *e)
{
    struct music *st = tb_state();
    if (!st) return;
    int d = st->lyr_delay + (int)(intptr_t)lv_event_get_user_data(e) * DELAY_STEP;
    if (d < -DELAY_MAX || d > DELAY_MAX) return;
    st->lyr_delay = (int16_t)d;
    st->save_dirty = true;
    st->save_tick = lv_tick_get();
    show_sync(st);
    update_lyrics(st, true);
}

static void show_lyrics_rows(struct music *st, int cur)
{
    for (int r = 0; r < LYR_ROWS; r++) {
        int i = cur - 1 + r;                     /* one line before the current one */
        const char *t = "";
        if (st->lrc && i >= 0 && i < st->lrc->count) t = st->lrc->text + st->lrc->line[i].text;
        else if (r == 1 && !st->lrc) t = st->loaded ? "No lyrics for this song" : "";
        set_text(st, st->lyr[r], t[0] ? t : (st->lrc && i >= 0 && i < st->lrc->count ? "..." : ""));
    }
}

static void update_lyrics(struct music *st, bool force)
{
    int cur = -1;
    if (st->lrc) {
        int32_t ms = (int32_t)st->shown_pos * 1000;
        if (play_state() == 1) { uint32_t el = lv_tick_get() - st->pos_tick; ms += el > 999 ? 999 : (int32_t)el; }
        ms -= st->lyr_delay;
        cur = ms < 0 ? -1 : lrc_find(st->lrc, (uint32_t)ms);
    }
    if (!force && cur == st->lyr_line) return;
    st->lyr_line = cur;
    if (st->lyrics_view && st->lyr_box) show_lyrics_rows(st, cur);
    else if (st->lrc) set_text(st, st->sub, cur >= 0 ? st->lrc->text + st->lrc->line[cur].text : "");
}

static void show_sub(struct music *st)
{
    if (st->lrc) { update_lyrics(st, true); return; }
    set_text(st, st->sub, st->job.tags.artist[0] && st->loaded ? st->job.tags.artist : "");
}

static void show(lv_obj_t *o, bool on)
{
    if (on) lv_obj_clear_flag(o, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
}


static bool mem_ok_(uint32_t need, const char *who)
{
    struct mem_mon m;
    sysx_mem(&m);
    bool ok = m.free_size >= need + MEM_RESERVE && m.free_biggest >= 2048;
    if (need != MEM_ROW || !ok)
        sysx_log("music: %s free %u biggest %u -> %s", who, (unsigned)m.free_size, (unsigned)m.free_biggest,
                 ok ? "build" : "refused");
    return ok;
}
#define mem_ok(need) mem_ok_(need, __func__)

static void low_mem(struct music *st)
{
    struct mem_mon m;
    sysx_mem(&m);
    lv_label_set_text_fmt(st->heading, "LOW MEM %d.%dK", (int)(m.free_size / 1024), (int)(m.free_size % 1024 * 10 / 1024));
    sysx_log("music: LOW MEM, free %u biggest %u", (unsigned)m.free_size, (unsigned)m.free_biggest);
    st->low_tick = lv_tick_get() | 1;
}

static void trash_cb(lv_timer_t *t)
{
    struct music *st = tb_state();
    lv_timer_del(t);
    if (!st) return;
    st->trash_timer = NULL;
    int n = 0;
    for (int i = 0; i < TRASH_N; i++)
        if (st->trash[i]) { lv_obj_del(st->trash[i]); st->trash[i] = NULL; n++; }
    struct mem_mon m;
    sysx_mem(&m);
    sysx_log("music: closed %d screen(s), free %u biggest %u", n, (unsigned)m.free_size, (unsigned)m.free_biggest);
    void (*f)(struct music *) = st->after;
    st->after = NULL;
    if (f) f(st);
}

/* Closes a screen: hidden now, deleted on the next timer pass (LVGL 8.0 keeps using an object whose event is
 * running, and these are closed from their own buttons), and forgotten. */
static void drop(struct music *st, lv_obj_t **o)
{
    if (!*o) return;
    lv_obj_add_flag(*o, LV_OBJ_FLAG_HIDDEN);
    int i = 0;
    while (i < TRASH_N && st->trash[i]) i++;
    if (i < TRASH_N) st->trash[i] = *o;          /* else it stays hidden until the app closes */
    *o = NULL;
    if (!st->trash_timer) st->trash_timer = lv_timer_create(trash_cb, 0, NULL);
}

/* Replaces a screen: closes *o and opens the next one (f) only after it is deleted, so the two never share
 * the pool. */
static void swap(struct music *st, lv_obj_t **o, void (*f)(struct music *st), int arg)
{
    drop(st, o);
    st->after = f;
    st->after_arg = arg;
    if (!st->trash_timer) st->trash_timer = lv_timer_create(trash_cb, 0, NULL);
}

/* Runs f once the closed screens are deleted (like swap, for a screen already closed). */
static void then(struct music *st, void (*f)(struct music *st))
{
    st->after = f;
    if (!st->trash_timer) st->trash_timer = lv_timer_create(trash_cb, 0, NULL);
}

static void list_drop(struct music *st)
{
    if (!st->list_box) return;
    for (int r = 0; r < LIST_ROWS; r++) {
        struct slot *s = &st->slot[SLOT_LIST + r];
        s->label = NULL;
        s->scroll = false;
        st->list_row[r] = NULL;
        st->sel_box[r] = NULL;
    }
    st->sel_label = st->sel_page = NULL;
    drop(st, &st->list_box);
    drop(st, &st->sel_bar);
}

static void lyr_drop(struct music *st)
{
    if (!st->lyr_box) return;
    for (int r = 0; r < LYR_ROWS; r++) {
        struct slot *s = &st->slot[2 + r];
        s->label = NULL;
        s->scroll = false;
        st->lyr[r] = NULL;
    }
    drop(st, &st->lyr_box);
}

static void set_lyrics_view(struct music *st, bool on)
{
    if (on != st->lyrics_view) sysx_log("music: lyrics %s", on ? "on" : "off");
    if (on && !lyr_build(st)) return;            /* stays as it is, "LOW MEMORY" in the heading */
    if (!on) lyr_drop(st);
    st->lyrics_view = on;
    st->list_view = false;
    list_drop(st);
    show(st->add_btn, !on);
    lv_obj_set_style_text_color(lv_obj_get_child(st->lib_btn, 0), lv_color_hex(COL_DIM), LV_PART_MAIN);
    show(st->cover, !on);
    show(lv_obj_get_parent(st->title), !on);
    show(lv_obj_get_parent(st->sub), !on);
    if (on) show(st->lyr_box, true);
    show(st->lib_btn, !on);
    show(st->pill, on);
    drop(st, &st->sheet);
    lv_label_set_text(st->heading, on ? "LYRICS" : "NOW PLAYING");
    drop(st, &st->mode_menu);
    st->lyr_line = -2;
    show_sub(st);
    update_lyrics(st, true);
}

static void show_track_number(struct music *st, uint32_t idx)
{
    uint32_t c = list_count(st);
    slot_plain(st, st->title, "");
    if (c) lv_label_set_text_fmt(st->title, "Track %d / %d", (int)idx + 1, (int)c);
    else lv_label_set_text_fmt(st->title, "Track %d", (int)idx + 1);
}

/* Track changed: show what we know now, load the rest in the worker. A worker still busy with an older
 * track is told to stop; poll_job() starts the next one when it has. */
static void track_changed(struct music *st, bool at_open)
{
    st->track_tick = at_open ? 0 : lv_tick_get();
    sysx_log("music: track %u -> %u, heap %u (min %u)", (unsigned)st->shown_index, (unsigned)PSTR_AUDIO->index,
             (unsigned)sysx_heap_free(), (unsigned)sysx_heap_min());
    st->shown_index = PSTR_AUDIO->index;
    st->loaded = false;
    if (st->job.task) st->job.abort = 1;
    drop_lrc(&st->lrc);
    sysx_log("music: track change: lyrics freed%s", st->lyrics_view ? ", lyrics view open" : "");
    show_track_number(st, st->shown_index);
    slot_plain(st, st->sub, "");
    lv_label_set_text(st->sub, "");
    music_art_clear(st->art_img);
    lv_obj_clear_flag(st->note_img, LV_OBJ_FLAG_HIDDEN);
    set_bg(st, COL_BG_TOP);
    st->lyr_line = -2;
    if (st->lyrics_view) show_lyrics_rows(st, -1);
    if (st->list_view) list_recolor(st);
    sysx_log("music: track change: screen updated");
}

/* ------------------------------------------------------------------ song list */

static void list_heading(struct music *st)
{
    if (st->sel_mode) {
        if (!st->pick) lv_label_set_text_fmt(st->heading, "%d SELECTED", st->sel_n);
        else if (st->pick_fav) lv_label_set_text(st->heading, "ADD TO FAVORITES");
        else if (is_ascii(st->pick_name)) lv_label_set_text_fmt(st->heading, "ADD TO %s", st->pick_name);
        else lv_label_set_text(st->heading, "ADD SONGS");
        if (st->sel_label) {
            if (st->pick) lv_label_set_text_fmt(st->sel_label, st->sel_n ? "Add %d" : "Tick songs", st->sel_n);
            else lv_label_set_text(st->sel_label, st->sel_n ? "Add to playlist" : "Tick songs");
        }
        return;
    }
    uint32_t c = list_total(st);
    if (c) lv_label_set_text_fmt(st->heading, "SONGS %d-%d / %d", (int)st->list_first + 1,
                                 (int)(st->list_first + LIST_ROWS < c ? st->list_first + LIST_ROWS : c), (int)c);
    else lv_label_set_text(st->heading, "SONGS");
}

static void list_recolor(struct music *st)
{
    uint32_t cur = st->pick ? UINT32_MAX : PSTR_AUDIO->index;   /* the picker lists all songs, not the playing list */
    if (!st->list_box) return;
    for (int r = 0; r < LIST_ROWS; r++) {
        uint32_t idx = st->list_first + r;
        lv_obj_set_style_text_color(st->list_row[r], lv_color_hex(idx == cur ? COL_ACCENT : COL_TEXT), LV_PART_MAIN);
        if (!st->sel_mode) continue;
        bool in = st->pick && (st->list_in >> r & 1), on = in || sel_find(st, idx) >= 0;
        lv_obj_t *b = st->sel_box[r];
        lv_obj_set_style_bg_color(b, lv_color_hex(in ? 0x56607a : on ? COL_ACCENT : 0x1a2234), LV_PART_MAIN);
        lv_obj_set_style_border_color(b, lv_color_hex(in ? 0x56607a : on ? COL_ACCENT : 0x3a4560), LV_PART_MAIN);
        show(lv_obj_get_child(b, 0), on);
        lv_obj_set_style_bg_color(lv_obj_get_parent(b), lv_color_hex(on && !in ? 0x16302a : 0x1a2234), LV_PART_MAIN);
        yp3_style_num(lv_obj_get_parent(b), LV_STYLE_OPA, in ? 140 : 255, LV_PART_MAIN);
    }
}

static void show_list(struct music *st, const struct job *j)
{
    uint32_t c = list_total(st), cur = st->pick ? UINT32_MAX : PSTR_AUDIO->index;
    if (!st->list_box) return;
    st->list_in = j ? j->list_in : 0;
    for (int r = 0; r < LIST_ROWS; r++) {
        lv_obj_t *l = st->list_row[r];
        bool here = st->list_first + r < c;
        show(lv_obj_get_parent(lv_obj_get_parent(l)), here);
        if (!here) continue;
        lv_obj_set_style_text_color(l, lv_color_hex(st->list_first + r == cur ? COL_ACCENT : COL_TEXT), LV_PART_MAIN);
        if (j && j->list[r][0]) set_text(st, l, j->list[r]);
        else {
            slot_plain(st, l, "");
            lv_label_set_text_fmt(l, "Track %d", (int)(st->list_first + r) + 1);
        }
    }
    if (!c) {
        show(lv_obj_get_parent(lv_obj_get_parent(st->list_row[0])), true);
        slot_plain(st, st->list_row[0], "");
        lv_label_set_text(st->list_row[0], st->loaded ? "No songs" : "...");
    }
    list_recolor(st);
    list_heading(st);
}

/* Shows the page holding track `first` (rounded down to a page) and asks the worker for its titles. */
static void list_page(struct music *st, uint32_t first)
{
    uint32_t c = list_total(st);
    if (c && first >= c) first = (c - 1) / LIST_ROWS * LIST_ROWS;
    st->list_first = first / LIST_ROWS * LIST_ROWS;
    if (st->job.task && st->job.kind == JOB_LIST) st->job.abort = 1;
    st->list_want = true;
    show_list(st, NULL);
}

/* The song list replaces cover, title and subtitle (like the lyrics view); it opens on the playing track's page. */
static void set_list_view(struct music *st, bool on)
{
    set_lyrics_view(st, false);
    if (on && !list_build(st)) return;           /* stays on Now Playing, "LOW MEMORY" in the heading */
    st->list_view = on;
    show(st->cover, !on);
    show(lv_obj_get_parent(st->title), !on);
    show(lv_obj_get_parent(st->sub), !on);
    if (on) show(st->list_box, true);
    if (on && st->sel_bar) show(st->sel_bar, true);
    show(st->add_btn, !on);
    lv_obj_set_style_text_color(lv_obj_get_child(st->lib_btn, 0), lv_color_hex(on ? COL_ACCENT : COL_DIM), LV_PART_MAIN);
    if (on) list_page(st, st->sel_mode ? st->list_first : PSTR_AUDIO->index);   /* select mode keeps its page */
    else lv_label_set_text(st->heading, "NOW PLAYING");
}

static void list_step(struct music *st, int dir)
{
    uint32_t c = list_total(st);
    if (dir < 0 && st->list_first >= LIST_ROWS) list_page(st, st->list_first - LIST_ROWS);
    else if (dir > 0 && st->list_first + LIST_ROWS < c) list_page(st, st->list_first + LIST_ROWS);
}

static void poll_job(struct music *st)
{
    struct job *j = &st->job;
    if (j->task) {
        if (!j->done) return;
        os_task_delete(j->task);                 /* finished: returns at once */
        j->task = NULL;
        if (j->kind == JOB_INFO && !st->cfg_loaded && !j->abort) {
            st->cfg_loaded = true;               /* missing file: keep the default */
            if (j->cfg_ok) { st->lyr_delay = j->delay; show_sync(st); }
        }
        if (j->count && j->kind == JOB_LIST && j->list_pick) st->pick_count = j->count;
        else if (j->count) st->count = j->count;
        if (j->kind == JOB_LIB) lib_done(st, j->lib_op);
        if (j->kind == JOB_LIST && !j->abort && st->list_view && j->list_first == st->list_first)
            show_list(st, j);
        if (j->kind == JOB_INFO)
            sysx_log("music: loader done, track %u%s%s, heap %u", (unsigned)j->idx, j->art_ok ? ", cover" : "",
                     j->abort ? ", stopped" : "", (unsigned)sysx_heap_free());
        if (j->kind == JOB_INFO && !j->art_ok && st->art.px && sysx_heap_free() < 56 * 1024) {
            music_art_clear(st->art_img);        /* low heap (Bluetooth): give the 10 KiB cover buffer back */
            music_art_free(&st->art);
        }
        if (j->kind == JOB_INFO && j->idx == st->shown_index && !j->abort) {
            const char *t = j->tags.title[0] ? j->tags.title : j->title_ok ? j->title : NULL;
            if (t) set_text(st, st->title, t);
            else show_track_number(st, j->idx);
            if (j->art_ok) {
                music_art_show(&st->art, st->art_img);
                lv_obj_add_flag(st->note_img, LV_OBJ_FLAG_HIDDEN);
                set_bg(st, tint(st->art.avg));
            }
            st->lrc = j->lrc;
            j->lrc = NULL;
            st->loaded = true;
            st->lyr_line = -2;
            show_sub(st);
        }
        drop_lrc(&j->lrc);
    }
    if (!st->loaded && !j->task && st->skip_pending == 0 && lv_tick_get() - st->track_tick >= INFO_DELAY_MS) {
        sysx_log("music: loader start, track %u, heap %u", (unsigned)st->shown_index, (unsigned)sysx_heap_free());
        start_job(st, JOB_INFO, PSTR_AUDIO->playlist, st->shown_index);
        if (!j->task) st->loaded = true;         /* no worker: number only */
    }
    if (st->lib && st->lib->op && st->loaded && !j->task) {
        uint8_t op = st->lib->op;
        st->lib->op = 0;
        j->lib_op = op;                          /* before the task exists: it may run at once */
        start_job(st, JOB_LIB, 0, 0);
    }
    if (st->list_want && st->list_view && !j->task) {
        st->list_want = false;
        j->list_pick = st->pick;
        j->list_fav = st->pick_fav;
        start_job(st, JOB_LIST, st->pick ? 0 : PSTR_AUDIO->playlist, 0);
    }
    if (st->save_dirty && st->loaded && !j->task && lv_tick_get() - st->save_tick >= SAVE_AFTER_MS) {
        st->save_dirty = false;
        start_job(st, JOB_SAVE, 0, 0);
    }
}

static void show_time(lv_obj_t *l, uint32_t s)
{
    lv_label_set_text_fmt(l, "%d:%02d", (int)(s / 60), (int)(s % 60));
}

/* ------------------------------------------------------------------ skipping */

/* One batch of n skips. Playing/paused: one step = next/prev (MediaTask picks the track, loop/shuffle aware,
 * like the stock keynext 0xD2CA3C), several = play the target track. Idle: like the stock page, only the
 * presenter's index moves (plus position and A-B reset); the next Play starts that track. False if MediaTask's
 * queue is full (the batch stays pending and is retried). */
static bool send_skip(struct music *st, int16_t n)
{
    volatile struct pstr_audio *a = PSTR_AUDIO;
    uint8_t s = play_state();
    uint32_t idx = a->index, c = list_count(st);
    if ((s == 1 || s == 2) && (n == 1 || n == -1 || !c)) {
        if (media_cmd_cur(n > 0 ? 5 : 4) != 0) return false;
        if ((a->loop & 0x3F) == 2) a->loop = (uint8_t)((a->loop & 0x3F) | (n > 0 ? 0x80 : 0x40));
        return true;
    }
    if (!c) return true;                         /* idle and no count yet: nothing sensible to do */
    int32_t t = ((int32_t)(idx % c) + n) % (int32_t)c;
    if (t < 0) t += (int32_t)c;
    if (s == 1 || s == 2) return media_send(0, a->playlist, (uint32_t)t, 0) == 0;
    a->index = (uint32_t)t;
    a->pos = 0;
    a->ab = 0; a->ab_a = 0; a->ab_b = 0;
    return true;
}

static void tick_skip(struct music *st)
{
    if (!st->skip_pending) return;
    uint32_t now = lv_tick_get();
    if (now - st->skip_tap < SKIP_QUIET_MS) return;
    if (st->skip_sent && PSTR_AUDIO->index == st->skip_from && now - st->skip_sent < SKIP_COOLDOWN_MS) return;
    uint32_t from = PSTR_AUDIO->index;
    if (!send_skip(st, st->skip_pending)) return;  /* queue full: retry on the next tick */
    sysx_log("music: skip %d from %u", st->skip_pending, (unsigned)from);
    st->skip_pending = 0;
    st->skip_sent = now;
    st->skip_from = from;
}

static void skip_cb(lv_event_t *e)
{
    struct music *st = tb_state();
    if (!st) return;
    int16_t d = (int16_t)(intptr_t)lv_event_get_user_data(e);
    sysx_log("music: skip tap %d, state %u%s, heap %u", d, (unsigned)play_state(), st->lyrics_view ? ", lyrics" : "",
             (unsigned)sysx_heap_free());
    if (st->skip_pending * d < 0) st->skip_pending = 0;    /* direction changed: start over */
    if (st->skip_pending > -99 && st->skip_pending < 99) st->skip_pending += d;
    st->skip_tap = lv_tick_get();
    if (st->job.task) st->job.abort = 1;         /* free the card for MediaTask */
    uint32_t idx = PSTR_AUDIO->index, c = list_count(st);
    if (c) {
        int32_t t = ((int32_t)(idx % c) + st->skip_pending) % (int32_t)c;
        if (t < 0) t += (int32_t)c;
        show_track_number(st, (uint32_t)t);
    } else {
        slot_plain(st, st->title, "");
        lv_label_set_text_fmt(st->title, "%s %d", st->skip_pending > 0 ? "Next" : "Back", (int)
                              (st->skip_pending > 0 ? st->skip_pending : -st->skip_pending));
    }
    slot_plain(st, st->sub, "");
    lv_label_set_text(st->sub, "");
}

/* ------------------------------------------------------------------ play mode */

/* pstr_audio+1, low 2 bits: the stock "Loop mode" page (presenter 0xD30D68) writes the chosen list row there
 * (0 Loop all, 1 Shuffle, 2 Loop single, 3 Sequential play: lang ids 0x82 0x83 0x81 0xC9) and the presenter
 * reads it live when it picks the next track; no media command is involved. */
static const char *const mode_names[4] = { "Loop all", "Shuffle", "Loop one", "In order" };
static const char *const mode_glyphs[4] = { ICON_REPEAT, ICON_SHUFFLE, ICON_REPEAT, ICON_ORDER };

static void show_mode(struct music *st)
{
    uint8_t m = PSTR_AUDIO->loop & 3;
    st->shown_mode = m;
    lv_label_set_text(st->mode_icon, tb_font_icons() ? mode_glyphs[m] : "?");
    lv_obj_set_style_text_color(st->mode_icon, lv_color_hex(m == 3 ? COL_DIM : COL_ACCENT), LV_PART_MAIN);
    show(st->mode_one, m == 2);
    if (st->mode_menu)
        for (int i = 0; i < 4; i++) show(st->mode_check[i], i == m);
}

static void mode_menu_cb(lv_event_t *e)
{
    struct music *st = tb_state();
    (void)e;
    if (!st) return;
    drop(st, &st->sheet);
    if (st->mode_menu) { drop(st, &st->mode_menu); return; }
    if (!mode_menu_build(st)) return;
    show_mode(st);
    show(st->mode_menu, true);
}

static void mode_pick_cb(lv_event_t *e)
{
    struct music *st = tb_state();
    if (!st) return;
    PSTR_AUDIO->loop = (uint8_t)(uintptr_t)lv_event_get_user_data(e);   /* as the stock loop page does */
    show_mode(st);
    drop(st, &st->mode_menu);
}

/* ------------------------------------------------------------------ refresh */

static void refresh(struct music *st, bool force)
{
    const volatile struct pstr_audio *a = PSTR_AUDIO;
    if (force || a->index != st->shown_index) track_changed(st, force);
    tick_skip(st);
    poll_job(st);
    uint8_t s = play_state();
    if (force || s != st->shown_state) {
        if (!force) sysx_log("music: state %u -> %u, heap %u (min %u)", (unsigned)st->shown_state, (unsigned)s,
                             (unsigned)sysx_heap_free(), (unsigned)sysx_heap_min());
        st->shown_state = s;
        lv_img_set_src(st->play_icon, s == 1 ? (const void *)&music_icon_pause : (const void *)&music_icon_play);
    }
    uint32_t pos = a->pos, dur = a->duration;
    if (force || pos != st->shown_pos || dur != st->shown_dur) {
        if (pos != st->shown_pos) st->pos_tick = lv_tick_get();
        st->shown_pos = pos;
        st->shown_dur = dur;
        if (pos > dur) pos = dur;
        show_time(st->t_pos, pos);
        show_time(st->t_dur, dur);
        lv_bar_set_range(st->bar, 0, dur ? (int32_t)dur : 1);
        lv_bar_set_value(st->bar, (int32_t)pos, 0);
        lv_obj_set_pos(st->knob, (lv_coord_t)(8 + (dur ? pos * (TB_W - 16) / dur : 0) - 3), BAR_Y - 2);
    }
    if (st->lrc) update_lyrics(st, false);
    if ((PSTR_AUDIO->loop & 3) != st->shown_mode) show_mode(st);
}

static void tick_cb(lv_timer_t *t)
{
    struct music *st = tb_state();   /* lv_timer_t layout is unverified: no user_data */
    (void)t;
    if (!st) return;
    refresh(st, false);
    if (lv_tick_get() - st->alive_tick >= 10000) {   /* crash log: when it stopped, and the state then */
        struct mem_mon a;
        sysx_mem(&a);
        st->alive_tick = lv_tick_get();
        sysx_log("music: alive, LVGL free %u (biggest %u), heap %u (low %u), track %u state %u%s%s", (unsigned)a.free_size,
                 (unsigned)a.free_biggest, (unsigned)sysx_heap_free(), (unsigned)sysx_heap_min(),
                 (unsigned)PSTR_AUDIO->index, (unsigned)play_state(), st->lyrics_view ? ", lyrics" : "",
                 st->sel_mode ? ", selecting" : "");
    }
#if MEM_DEBUG
    struct mem_mon m;
    sysx_mem(&m);
    if (!st->mem_low || m.free_size < st->mem_low) st->mem_low = m.free_size;
    if (lv_tick_get() - st->mem_logged >= 2000) {
        st->mem_logged = lv_tick_get();
        sysx_log("music: mem free %u biggest %u low %u, heap %u (min %u), track %u state %u", (unsigned)m.free_size,
                 (unsigned)m.free_biggest, (unsigned)st->mem_low, (unsigned)sysx_heap_free(), (unsigned)sysx_heap_min(),
                 (unsigned)PSTR_AUDIO->index, (unsigned)play_state());
    }
    if (st->low_tick && lv_tick_get() - st->low_tick < 3000) return;   /* keep "LOW MEM" readable */
    st->low_tick = 0;
    if (st->list_view) return;
    #define KB1(v) (int)((v) / 1024), (int)((v) % 1024 * 10 / 1024)
    lv_label_set_text_fmt(st->heading, "%d.%d %d.%d %d.%d", KB1(m.free_size), KB1(m.free_biggest), KB1(st->mem_low));
    #undef KB1
#endif
}

/* ------------------------------------------------------------------ buttons */

/* Same decisions as the stock play/pause button (page4_btnm_process 0xD2CD38, ctrl 1). */
static void play_cb(lv_event_t *e)
{
    (void)e;
    sysx_log("music: play/pause tap, state %u, heap %u (min %u)", (unsigned)play_state(), (unsigned)sysx_heap_free(),
             (unsigned)sysx_heap_min());
    uint8_t s = play_state();                    /* a full queue drops the tap, like a missed press */
    if (s == 1) media_cmd_cur(2);
    else if (s == 2) media_cmd_cur(3);
    else media_send(0, PSTR_AUDIO->playlist, PSTR_AUDIO->index, PSTR_AUDIO->pos);   /* idle: resume / start */
}

static void cover_cb(lv_event_t *e)
{
    struct music *st = tb_state();
    (void)e;
    if (st) set_lyrics_view(st, !st->lyrics_view);
}

static void sel_leave(struct music *st);

static void back_cb(lv_event_t *e)
{
    struct music *st = tb_state();
    (void)e;
    if (st && st->sel_mode) { if (!sel_busy(st)) sel_leave(st); return; }   /* back = cancel the selection */
    tb_back_to_launcher();
}

/* A tap area (transparent unless bg) with a child centred in it: an image (img) or an icon-font glyph (glyph). */
static lv_obj_t *button(lv_obj_t *root, lv_coord_t x, lv_coord_t y, lv_coord_t w, lv_coord_t h, uint32_t bg,
                        int radius, lv_event_cb_t cb, intptr_t ud, const music_icon_t *img, const char *glyph,
                        uint32_t color)
{
    lv_obj_t *b = lv_obj_create(root);
    tb_style_box(b, bg, radius);
    if (!bg) lv_obj_set_style_bg_opa(b, 0, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(b, 50, LV_PART_MAIN | LV_STATE_PRESSED);
    lv_obj_set_style_bg_color(b, lv_color_white(), LV_PART_MAIN | LV_STATE_PRESSED);
    lv_obj_set_size(b, w, h);
    lv_obj_set_pos(b, x, y);
    lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, (void *)ud);
    lv_obj_t *c;
    if (img) {
        c = lv_img_create(b);
        lv_img_set_src(c, img);
    } else {
        c = lv_label_create(b);
        if (tb_font_icons()) lv_obj_set_style_text_font(c, tb_font_icons(), LV_PART_MAIN);
        lv_obj_set_style_text_color(c, lv_color_hex(color), LV_PART_MAIN);
        lv_label_set_text(c, tb_font_icons() ? glyph : "?");
    }
    lv_obj_center(c);
    return c;
}

static lv_obj_t *small_label(lv_obj_t *parent, lv_coord_t x, lv_coord_t y, lv_coord_t w, uint8_t align, uint32_t color)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, tb_font_small(), LV_PART_MAIN);
    lv_obj_set_style_text_color(l, lv_color_hex(color), LV_PART_MAIN);
    lv_obj_set_style_text_align(l, align, LV_PART_MAIN);
    lv_obj_set_width(l, w);
    lv_obj_set_pos(l, x, y);
    lv_label_set_text(l, "");
    return l;
}

/* A label; with slot >= 0 it sits in a transparent clipping box (w x h) so Arabic can be scrolled inside. */
static lv_obj_t *text(struct music *st, int slot, lv_obj_t *parent, lv_coord_t x, lv_coord_t y, lv_coord_t w,
                      lv_coord_t h, uint32_t color, uint8_t mode, bool small)
{
    if (slot >= 0) {
        lv_obj_t *box = lv_obj_create(parent);
        tb_style_box(box, 0, 0);
        lv_obj_set_style_bg_opa(box, 0, LV_PART_MAIN);
        lv_obj_clear_flag(box, LV_OBJ_FLAG_CLICKABLE);         /* taps go to the cover / lyrics area */
        lv_obj_set_size(box, w, h);
        lv_obj_set_pos(box, x, y);
        parent = box;
        x = y = 0;
    }
    lv_obj_t *l = lv_label_create(parent);
    lv_label_set_long_mode(l, mode);
    lv_obj_set_width(l, w);
    lv_obj_set_style_text_align(l, TEXT_CENTER, LV_PART_MAIN);
    lv_obj_set_style_text_color(l, lv_color_hex(color), LV_PART_MAIN);
    lv_obj_set_pos(l, x, y);
    lv_label_set_text(l, "");
    if (slot >= 0) {
        struct slot *s = &st->slot[slot];
        s->label = l; s->box_w = w; s->mode = mode; s->small = small;
    }
    return l;
}

static void lib_open(struct music *st);

/* The list button: the Library (from the song list: back to Now Playing). */
static void library_cb(lv_event_t *e)
{
    struct music *st = tb_state();
    (void)e;
    if (!st) return;
    if (st->list_view) set_list_view(st, false);
    else lib_open(st);
}

/* A song in the list: play it from the start (cmd 0 with that index, like a multi-step skip). */
static void sel_toggle(struct music *st, uint32_t i, uint32_t r)
{
    if (sel_busy(st) || (st->pick && (st->list_in >> r & 1))) return;   /* already in the playlist: stays */
    int k = sel_find(st, i);
    if (k >= 0) st->sel[k] = st->sel[--st->sel_n];
    else if (st->sel_n < SEL_MAX) st->sel[st->sel_n++] = (uint16_t)i;
    list_recolor(st);
    list_heading(st);
}

static void add_many_open(struct music *st);

static void row_cb(lv_event_t *e)
{
    struct music *st = tb_state();
    if (!st) return;
    if (st->long_pressed) { st->long_pressed = false; return; }   /* the release that ends a hold */
    uint32_t r = (uint32_t)(uintptr_t)lv_event_get_user_data(e), i = st->list_first + r;
    if (i >= list_total(st) || lv_tick_get() - st->swipe_tick < 400) return;
    if (st->sel_mode) { sel_toggle(st, i, r); return; }
    if (media_send(0, PSTR_AUDIO->playlist, i, 0) == 0) set_list_view(st, false);
}

/* Holding a song (not in select mode): add just that one (the Add sheet, design 12 with one song). */
static void row_long_cb(lv_event_t *e)
{
    struct music *st = tb_state();
    if (!st || st->sel_mode || sel_busy(st)) return;
    uint32_t i = st->list_first + (uint32_t)(uintptr_t)lv_event_get_user_data(e);
    if (i >= list_total(st) || i > 0xFFFF) return;
    st->long_pressed = true;
    st->sel_pl = PSTR_AUDIO->playlist;
    st->sel[0] = (uint16_t)i;
    st->sel_n = 1;
    add_many_open(st);
}

static void page_cb(lv_event_t *e)
{
    struct music *st = tb_state();
    if (st) list_step(st, (int)(intptr_t)lv_event_get_user_data(e));
}

/* Swipe up: next page, swipe down: previous page. */
static void list_gesture_cb(lv_event_t *e)
{
    struct music *st = tb_state();
    (void)e;
    if (!st) return;
    uint8_t d = yp3_indev_gesture_dir(lv_indev_get_act());
    st->swipe_tick = lv_tick_get();
    if (d & LV_DIR_TOP) list_step(st, 1);
    else if (d & LV_DIR_BOTTOM) list_step(st, -1);
}

static void sheet_cb(lv_event_t *e)
{
    struct music *st = tb_state();
    if (!st) return;
    if (!lv_event_get_user_data(e)) drop(st, &st->sheet);
    else if (sheet_build(st)) show(st->sheet, true);
}

#include "music_lib.inc"

/* Lyrics view (replaces cover, title and subtitle; tap it to go back): previous, current (two lines, with
 * an accent mark), next, the one after. */
static bool lyr_build(struct music *st)
{
    if (st->lyr_box) return true;
    if (!mem_ok(MEM_PANEL)) { low_mem(st); return false; }
    lv_obj_t *root = st->root;
    st->lyr_box = lv_obj_create(root);
    tb_style_box(st->lyr_box, 0, 0);
    lv_obj_set_style_bg_opa(st->lyr_box, 0, LV_PART_MAIN);
    lv_obj_set_size(st->lyr_box, TB_W, BAR_Y - LYR_Y - 3);
    lv_obj_set_pos(st->lyr_box, 0, LYR_Y);
    lv_obj_add_flag(st->lyr_box, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(st->lyr_box, cover_cb, LV_EVENT_CLICKED, NULL);
    st->lyr[0] = text(st, 2, st->lyr_box, 8, 2, TB_W - 16, 19, COL_FAINT, LABEL_DOT, false);
    lv_obj_t *mark = lv_obj_create(st->lyr_box);
    tb_style_box(mark, COL_ACCENT, 1);
    lv_obj_clear_flag(mark, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(mark, 2, 34);
    lv_obj_set_pos(mark, 3, 24);
    st->lyr[1] = text(st, 3, st->lyr_box, 8, 22, TB_W - 16, 38, 0xffffff, LABEL_WRAP, false);
    st->lyr[2] = text(st, 4, st->lyr_box, 8, 64, TB_W - 16, 19, COL_DIM, LABEL_DOT, false);
    st->lyr[3] = text(st, 5, st->lyr_box, 8, 84, TB_W - 16, 19, COL_FAINT, LABEL_DOT, false);
    lv_obj_add_flag(st->lyr_box, LV_OBJ_FLAG_HIDDEN);
    return true;
}

/* Lyrics timing sheet: earlier / later in 0.25 s steps, saved to MUSIC.CFG by a worker. */
static bool sheet_build(struct music *st)
{
    if (st->sheet) return true;
    if (!mem_ok(MEM_PANEL)) { low_mem(st); return false; }
    lv_obj_t *root = st->root;
    st->sheet = lv_obj_create(root);
    tb_style_box(st->sheet, COL_PANEL, 10);
    lv_obj_set_size(st->sheet, TB_W, TB_H - TIMING_Y + 10);
    lv_obj_set_pos(st->sheet, 0, TIMING_Y);
    lv_obj_add_flag(st->sheet, LV_OBJ_FLAG_CLICKABLE);       /* swallows taps meant for what is under it */
    lv_obj_t *handle = lv_obj_create(st->sheet);
    tb_style_box(handle, 0x3a4560, 2);
    lv_obj_set_size(handle, 20, 3);
    lv_obj_set_pos(handle, (TB_W - 20) / 2, 5);
    lv_obj_t *cap = lv_label_create(st->sheet);
    lv_obj_set_style_text_font(cap, &lv_font_montserrat_16, LV_PART_MAIN);
    lv_obj_set_style_text_color(cap, lv_color_hex(COL_TEXT), LV_PART_MAIN);
    lv_label_set_text(cap, "Lyrics timing");
    lv_obj_align(cap, LV_ALIGN_TOP_MID, 0, 11);
    lv_obj_t *minus = tb_button(st->sheet, "-", 0x2b3448, 26, 26, NULL);
    lv_obj_set_style_radius(minus, 13, LV_PART_MAIN);
    lv_obj_set_pos(minus, 14, 33);
    lv_obj_add_event_cb(minus, sync_cb, LV_EVENT_CLICKED, (void *)(intptr_t)-1);
    lv_obj_t *plus = tb_button(st->sheet, "+", 0x2b3448, 26, 26, NULL);
    lv_obj_set_style_radius(plus, 13, LV_PART_MAIN);
    lv_obj_set_pos(plus, TB_W - 14 - 26, 33);
    lv_obj_add_event_cb(plus, sync_cb, LV_EVENT_CLICKED, (void *)(intptr_t)1);
    st->sync_label = lv_label_create(st->sheet);
    lv_obj_set_style_text_font(st->sync_label, &lv_font_montserrat_16, LV_PART_MAIN);
    lv_obj_set_style_text_color(st->sync_label, lv_color_hex(COL_ACCENT), LV_PART_MAIN);
    lv_obj_set_style_text_align(st->sync_label, TEXT_CENTER, LV_PART_MAIN);
    lv_obj_set_width(st->sync_label, 60);
    lv_obj_set_pos(st->sync_label, (TB_W - 60) / 2, 37);
    lv_obj_t *hint = small_label(st->sheet, 0, 61, TB_W, TEXT_CENTER, COL_DIM);
    lv_label_set_text(hint, "- earlier   later +");
    lv_obj_t *done = tb_button(st->sheet, "Done", COL_ACCENT, TB_W - 28, 16, NULL);
    lv_obj_set_style_radius(done, 8, LV_PART_MAIN);
    lv_obj_set_style_text_color(done, lv_color_hex(COL_BG_BOTTOM), LV_PART_MAIN);
    lv_obj_set_style_text_font(done, tb_font_small(), LV_PART_MAIN);
    lv_obj_set_pos(done, 14, 76);
    lv_obj_add_event_cb(done, sheet_cb, LV_EVENT_CLICKED, (void *)0);
    lv_obj_add_flag(st->sheet, LV_OBJ_FLAG_HIDDEN);
    show_sync(st);
    return true;
}

/* Song list (the library button): 5 rows, page arrows on the right, swipe up/down to page. */
static bool list_build(struct music *st)
{
    if (st->list_box) return true;
    if (!mem_ok(MEM_PANEL)) { low_mem(st); return false; }
    lv_obj_t *root = st->root;
    st->list_box = lv_obj_create(root);
    tb_style_box(st->list_box, 0, 0);
    lv_obj_set_style_bg_opa(st->list_box, 0, LV_PART_MAIN);
    lv_obj_set_size(st->list_box, TB_W, BAR_Y - LYR_Y - 3);
    lv_obj_set_pos(st->list_box, 0, LYR_Y);
    lv_obj_clear_flag(st->list_box, LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_add_event_cb(st->list_box, list_gesture_cb, LV_EVENT_GESTURE, NULL);
    bool sel = st->sel_mode;                     /* select mode (design 11/13): a tick box in front of each title */
    for (int r = 0; r < LIST_ROWS; r++) {
        lv_obj_t *row = lv_obj_create(st->list_box);
        tb_style_box(row, 0x1a2234, 5);
        lv_obj_set_style_bg_color(row, lv_color_hex(0x2f3b57), LV_PART_MAIN | LV_STATE_PRESSED);
        lv_obj_set_size(row, TB_W - 24, 19);
        lv_obj_set_pos(row, 3, 1 + r * 21);
        lv_obj_add_flag(row, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(row, row_cb, LV_EVENT_CLICKED, (void *)(uintptr_t)r);
        lv_obj_add_event_cb(row, row_long_cb, LV_EVENT_LONG_PRESSED, (void *)(uintptr_t)r);
        if (sel) {
            lv_obj_t *b = lv_obj_create(row);
            tb_style_box(b, 0x1a2234, 3);
            lv_obj_set_style_border_width(b, 1, LV_PART_MAIN);
            lv_obj_set_style_border_color(b, lv_color_hex(0x3a4560), LV_PART_MAIN);
            lv_obj_clear_flag(b, LV_OBJ_FLAG_CLICKABLE);
            lv_obj_set_size(b, 11, 11);
            lv_obj_set_pos(b, 4, 4);
            lv_obj_t *tick = icon_label(b, ICON_CHECK, COL_BG_BOTTOM, 0, 0);
            lv_obj_center(tick);
            lv_obj_add_flag(tick, LV_OBJ_FLAG_HIDDEN);
            st->sel_box[r] = b;
        }
        st->list_row[r] = text(st, 6 + r, row, sel ? 18 : 4, 0, sel ? TB_W - 46 : TB_W - 32, 19, COL_TEXT, LABEL_DOT, true);
    }
    /* Right column: page up, select (in select mode: tick the whole page), page down. */
    button(st->list_box, TB_W - 20, 0, 20, 34, 0, 6, page_cb, -1, NULL, ICON_UP, COL_DIM);
    st->sel_page = button(st->list_box, TB_W - 20, 36, 20, 34, 0, 6, sel_page_cb, 0, NULL, ICON_CHECK,
                          sel ? COL_ACCENT : COL_DIM);
    button(st->list_box, TB_W - 20, 72, 20, 34, 0, 6, page_cb, 1, NULL, ICON_DOWN, COL_DIM);
    lv_obj_add_flag(st->list_box, LV_OBJ_FLAG_HIDDEN);
    if (sel) {                                   /* covers the progress bar and the controls */
        st->sel_bar = lv_obj_create(root);
        tb_style_box(st->sel_bar, COL_BG_BOTTOM, 0);
        lv_obj_add_flag(st->sel_bar, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_size(st->sel_bar, TB_W, TB_H - (BAR_Y - 3));
        lv_obj_set_pos(st->sel_bar, 0, BAR_Y - 3);
        lv_obj_t *go = tb_button(st->sel_bar, "", COL_ACCENT, TB_W - 16, 22, sel_go_cb);
        lv_obj_set_style_radius(go, 11, LV_PART_MAIN);
        lv_obj_set_style_text_color(go, lv_color_hex(COL_BG_BOTTOM), LV_PART_MAIN);
        lv_obj_set_style_text_font(go, tb_font_small(), LV_PART_MAIN);
        lv_obj_set_pos(go, 8, (TB_H - (BAR_Y - 3) - 22) / 2);
        st->sel_label = lv_obj_get_child(go, 0);
        lv_obj_add_flag(st->sel_bar, LV_OBJ_FLAG_HIDDEN);
    }
    return true;
}

/* Play-mode menu: a sheet over the lower part. */
static bool mode_menu_build(struct music *st)
{
    if (st->mode_menu) return true;
    if (!mem_ok(MEM_PANEL)) { low_mem(st); return false; }
    lv_obj_t *root = st->root;
    st->mode_menu = lv_obj_create(root);
    tb_style_box(st->mode_menu, COL_PANEL, 10);
    lv_obj_set_size(st->mode_menu, TB_W, TB_H - 52 + 10);
    lv_obj_set_pos(st->mode_menu, 0, 52);
    lv_obj_add_flag(st->mode_menu, LV_OBJ_FLAG_CLICKABLE);   /* swallows taps meant for what is under it */
    lv_obj_t *mh = lv_obj_create(st->mode_menu);
    tb_style_box(mh, 0x3a4560, 2);
    lv_obj_set_size(mh, 20, 3);
    lv_obj_set_pos(mh, (TB_W - 20) / 2, 5);
    lv_obj_t *mt = lv_label_create(st->mode_menu);
    lv_obj_set_style_text_font(mt, &lv_font_montserrat_16, LV_PART_MAIN);
    lv_obj_set_style_text_color(mt, lv_color_hex(COL_TEXT), LV_PART_MAIN);
    lv_label_set_text(mt, "Play mode");
    lv_obj_align(mt, LV_ALIGN_TOP_MID, 0, 10);
    for (int i = 0; i < 4; i++) {
        lv_obj_t *row = lv_obj_create(st->mode_menu);
        tb_style_box(row, 0x232c42, 6);
        lv_obj_set_style_bg_color(row, lv_color_hex(0x2f3b57), LV_PART_MAIN | LV_STATE_PRESSED);
        lv_obj_set_size(row, TB_W - 12, 19);
        lv_obj_set_pos(row, 6, 31 + i * 21);
        lv_obj_add_flag(row, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(row, mode_pick_cb, LV_EVENT_CLICKED, (void *)(uintptr_t)i);
        lv_obj_t *ic = lv_label_create(row);
        if (tb_font_icons()) lv_obj_set_style_text_font(ic, tb_font_icons(), LV_PART_MAIN);
        lv_obj_set_style_text_color(ic, lv_color_hex(COL_DIM), LV_PART_MAIN);
        lv_label_set_text(ic, tb_font_icons() ? mode_glyphs[i] : "");
        lv_obj_set_pos(ic, 6, 1);
        lv_obj_t *nm = small_label(row, 26, 3, 70, TEXT_LEFT, COL_TEXT);
        lv_label_set_text(nm, mode_names[i]);
        st->mode_check[i] = lv_label_create(row);
        if (tb_font_icons()) lv_obj_set_style_text_font(st->mode_check[i], tb_font_icons(), LV_PART_MAIN);
        lv_obj_set_style_text_color(st->mode_check[i], lv_color_hex(COL_ACCENT), LV_PART_MAIN);
        lv_label_set_text(st->mode_check[i], tb_font_icons() ? ICON_CHECK : "*");
        lv_obj_set_pos(st->mode_check[i], TB_W - 12 - 18, 1);
    }
    lv_obj_add_flag(st->mode_menu, LV_OBJ_FLAG_HIDDEN);
    return true;
}

static void build(lv_obj_t *root, void *state)
{
    struct music *st = state;
    sysx_install();                              /* first Music open after boot: extra LVGL pool + log. Not at boot,
                                                  * so a fault in it can never boot-loop the player */
    sysx_session(true);
    st->root = root;
    st->lyr_line = -2;
    st->lyr_delay = DELAY_DEFAULT;
    st->font_ar = music_font_create();
    lv_obj_set_style_text_font(root, VENDOR_FONT, LV_PART_MAIN);
    yp3_style_color(root, LV_STYLE_BG_GRAD_COLOR, lv_color_hex(COL_BG_BOTTOM), LV_PART_MAIN);
    yp3_style_num(root, LV_STYLE_BG_GRAD_DIR, GRAD_VER, LV_PART_MAIN);
    set_bg(st, COL_BG_TOP);

    /* Header: back, a small spaced caption (the battery icon sits at the right). */
    button(root, 0, 0, 26, HEADER_H, 0, 0, back_cb, 0, NULL, ICON_BACK, COL_TEXT);
    st->heading = small_label(root, 24, 2, TB_W - 48, TEXT_CENTER, COL_DIM);
    yp3_style_num(st->heading, LETTER_SPACE, 1, LV_PART_MAIN);
    lv_label_set_text(st->heading, "NOW PLAYING");

    /* Cover (tap: lyrics view). */
    st->cover = lv_obj_create(root);
    tb_style_box(st->cover, 0x2a3350, 6);
    lv_obj_set_size(st->cover, MUSIC_ART_SIZE, MUSIC_ART_SIZE);
    lv_obj_set_pos(st->cover, COVER_X, COVER_Y);
    lv_obj_add_flag(st->cover, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(st->cover, cover_cb, LV_EVENT_CLICKED, NULL);
    st->note_img = lv_img_create(st->cover);
    lv_img_set_src(st->note_img, &music_icon_note);
    yp3_style_num(st->note_img, LV_STYLE_OPA, 110, LV_PART_MAIN);
    lv_obj_center(st->note_img);
    st->art_img = lv_img_create(st->cover);
    lv_obj_set_pos(st->art_img, 0, 0);
    music_art_clear(st->art_img);

    st->title = text(st, 0, root, 4, TITLE_Y, TB_W - 8, 19, COL_TEXT, LABEL_SCROLL_CIRCULAR, false);
    st->sub = text(st, 1, root, 4, SUB_Y, TB_W - 8, 17, COL_DIM, LABEL_SCROLL_CIRCULAR, true);



    /* Progress: a full-width slim bar with a knob, the times on their own line below it. */
    st->bar = lv_bar_create(root);
    lv_obj_set_size(st->bar, TB_W - 16, 3);
    lv_obj_set_pos(st->bar, 8, BAR_Y);
    lv_obj_set_style_bg_color(st->bar, lv_color_hex(COL_TRACK), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(st->bar, 255, LV_PART_MAIN);
    lv_obj_set_style_radius(st->bar, 2, LV_PART_MAIN);
    lv_obj_set_style_bg_color(st->bar, lv_color_hex(COL_ACCENT), LV_PART_INDICATOR);
    lv_obj_set_style_radius(st->bar, 2, LV_PART_INDICATOR);
    st->knob = lv_obj_create(root);
    tb_style_box(st->knob, 0xffffff, 4);
    lv_obj_clear_flag(st->knob, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(st->knob, 7, 7);
    st->t_pos = small_label(root, 8, TIME_Y, 40, TEXT_LEFT, COL_DIM);
    st->t_dur = small_label(root, TB_W - 8 - 40, TIME_Y, 40, TEXT_RIGHT, COL_DIM);

    /* Controls: library (or the timing pill in the lyrics view), prev, a round mint play/pause, next, lyrics. */
    st->lib_btn = lv_obj_get_parent(button(root, 0, CTRL_Y, 24, 19, 0, 6, library_cb, 0, NULL, ICON_LIST, COL_DIM));
    /* Header: add the playing song to playlists (design 10). */
    st->add_btn = lv_obj_get_parent(button(root, 80, 0, 22, HEADER_H, 0, 4, add_open_cb, 0, NULL, ICON_PLUS, COL_ACCENT));
    st->pill = lv_obj_create(root);
    tb_style_box(st->pill, 0x1c2436, 9);
    lv_obj_set_size(st->pill, 42, 17);
    lv_obj_set_pos(st->pill, 1, CTRL_Y + 1);
    lv_obj_add_flag(st->pill, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(st->pill, sheet_cb, LV_EVENT_CLICKED, (void *)1);
    lv_obj_t *clock = lv_label_create(st->pill);
    if (tb_font_icons()) lv_obj_set_style_text_font(clock, tb_font_icons(), LV_PART_MAIN);
    lv_obj_set_style_text_color(clock, lv_color_hex(COL_ACCENT), LV_PART_MAIN);
    lv_label_set_text(clock, tb_font_icons() ? ICON_CLOCK : "");
    lv_obj_set_pos(clock, 2, 0);
    small_label(st->pill, 16, 1, 26, TEXT_LEFT, COL_TEXT);   /* child 1: "+0.5s" */
    lv_obj_add_flag(st->pill, LV_OBJ_FLAG_HIDDEN);
    button(root, 32, CTRL_Y, 22, 19, 0, 6, skip_cb, -1, &music_icon_prev, NULL, 0);
    st->play_icon = button(root, (TB_W - 22) / 2, CTRL_Y - 2, 22, 22, COL_ACCENT, 11, play_cb, 0, &music_icon_play, NULL, 0);
    button(root, TB_W - 32 - 22, CTRL_Y, 22, 19, 0, 6, skip_cb, 1, &music_icon_next, NULL, 0);
    /* Play mode (lyrics: tap the cover): the current mode's icon, a "1" on it for Loop one; opens a menu. */
    st->mode_icon = button(root, TB_W - 24, CTRL_Y, 24, 19, 0, 6, mode_menu_cb, 0, NULL, ICON_REPEAT, COL_ACCENT);
    st->mode_one = small_label(lv_obj_get_parent(st->mode_icon), 15, 6, 8, TEXT_LEFT, COL_ACCENT);
    lv_label_set_text(st->mode_one, "1");

    show_mode(st);


    show_sync(st);                               /* the pill's "+0.5s" */
    refresh(st, true);
    st->timer = lv_timer_create(tick_cb, TICK_MS, NULL);
    st->scroll_timer = lv_timer_create(scroll_cb, SCROLL_TICK_MS, NULL);
}

/* The launcher frees the state after close(): the worker must be gone by then. Abort makes the decode stop at
 * its next read or block; a DB/FatFs call already running finishes first. */
static void close_app(void *state)
{
    struct music *st = state;
    sysx_session(false);
    if (st->timer) lv_timer_del(st->timer);
    st->timer = NULL;
    if (st->scroll_timer) lv_timer_del(st->scroll_timer);
    st->scroll_timer = NULL;
    if (st->job.task) {
        st->job.abort = 1;
        os_task_delete(st->job.task);
        st->job.task = NULL;
    }
    if (st->kb_timer) lv_timer_del(st->kb_timer);
    st->kb_timer = NULL;
    if (st->trash_timer) lv_timer_del(st->trash_timer);  /* the trash goes with the root */
    st->trash_timer = NULL;
    drop_lrc(&st->job.lrc);
    drop_lrc(&st->lrc);
    if (st->lib) vPortFree(st->lib);              /* the worker is gone: nothing else holds it */
    st->lib = NULL;
    music_art_free(&st->art);
    /* The launcher deletes our objects right after close(), before anything is drawn again. */
    music_font_free(st->font_ar);
    st->font_ar = NULL;
}

TB_APP(05, music, "Music", 0x1db954, sizeof(struct music), build, close_app);
