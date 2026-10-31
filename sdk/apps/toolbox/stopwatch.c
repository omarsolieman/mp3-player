/* Stopwatch with laps: Start/Stop, Lap (while running) / Reset (while stopped).
 * Time is computed from lv_tick_get() differences (unsigned, so tick wraparound is harmless);
 * the 100 ms timer only redraws. The newest 4 lap times are listed, newest first. */
#include "toolbox.h"

#define SW_LAPS 4

struct stopwatch {
    lv_obj_t *time_label, *laps_label, *start_btn, *start_label, *lap_label;
    lv_timer_t *timer;
    uint32_t start_tick;          /* tick of the last Start */
    uint32_t accum;               /* ms counted before the last Start */
    uint32_t lap_mark;            /* total ms at the previous lap */
    uint32_t laps[SW_LAPS];       /* lap durations; laps[(lap_count - 1) % SW_LAPS] is the newest */
    uint32_t lap_count;
    bool running;
};

static uint32_t elapsed(const struct stopwatch *st)
{
    return st->accum + (st->running ? lv_tick_get() - st->start_tick : 0);
}

/* "mm:ss.t" (minutes grow past 99 if needed); returns the end of the string. */
static char *put_time(char *p, uint32_t ms)
{
    uint32_t min = ms / 60000, sec = ms / 1000 % 60, tenth = ms / 100 % 10;
    char tmp[10]; int n = 0;
    do { tmp[n++] = '0' + min % 10; min /= 10; } while (min);
    if (n < 2) tmp[n++] = '0';
    while (n) *p++ = tmp[--n];
    *p++ = ':';
    *p++ = '0' + sec / 10; *p++ = '0' + sec % 10;
    *p++ = '.';
    *p++ = '0' + tenth;
    *p = 0;
    return p;
}

static char *put_uint(char *p, uint32_t v)
{
    char tmp[10]; int n = 0;
    do { tmp[n++] = '0' + v % 10; v /= 10; } while (v);
    while (n) *p++ = tmp[--n];
    *p = 0;
    return p;
}

static void show_time(struct stopwatch *st)
{
    char buf[16];
    put_time(buf, elapsed(st));
    lv_label_set_text(st->time_label, buf);
}

static void show_laps(struct stopwatch *st)
{
    char buf[SW_LAPS * 20 + 1], *p = buf;
    *p = 0;
    uint32_t shown = st->lap_count < SW_LAPS ? st->lap_count : SW_LAPS;
    for (uint32_t i = 0; i < shown; i++) {
        uint32_t num = st->lap_count - i;                  /* 1-based lap number */
        if (i) *p++ = '\n';
        p = put_uint(p, num);
        *p++ = ' '; *p++ = ' ';
        p = put_time(p, st->laps[(num - 1) % SW_LAPS]);
    }
    lv_label_set_text(st->laps_label, buf);
}

static void show_buttons(struct stopwatch *st)
{
    lv_label_set_text(st->start_label, st->running ? "Stop" : "Start");
    lv_obj_set_style_bg_color(st->start_btn, lv_color_hex(st->running ? 0xc0392b : 0x27ae60), LV_PART_MAIN);
    lv_label_set_text(st->lap_label, st->running ? "Lap" : "Reset");
}

static void tick_cb(lv_timer_t *t)
{
    struct stopwatch *st = tb_state();   /* lv_timer_t layout is unverified: no user_data */
    (void)t;
    if (!st) return;
    if (st->running) show_time(st);
}

static void start_cb(lv_event_t *e)
{
    struct stopwatch *st = tb_state();
    (void)e;
    if (!st) return;
    if (st->running) {
        st->accum = elapsed(st);
        st->running = false;
    } else {
        st->start_tick = lv_tick_get();
        st->running = true;
    }
    show_buttons(st);
    show_time(st);
}

static void lap_cb(lv_event_t *e)
{
    struct stopwatch *st = tb_state();
    (void)e;
    if (!st) return;
    if (st->running) {
        uint32_t total = elapsed(st);
        st->laps[st->lap_count % SW_LAPS] = total - st->lap_mark;
        st->lap_mark = total;
        st->lap_count++;
    } else {
        st->accum = 0;
        st->lap_mark = 0;
        st->lap_count = 0;
        show_time(st);
    }
    show_laps(st);
}

static void build(lv_obj_t *root, void *state)
{
    struct stopwatch *st = state;
    tb_header(root, "Chrono");

    lv_obj_t *box = lv_obj_create(root);                   /* time: y 24..56 */
    tb_style_box(box, 0x0b1520, 4);
    lv_obj_set_size(box, TB_W - 2 * TB_MARGIN, 32);
    lv_obj_set_pos(box, TB_MARGIN, TB_HEADER_H);
    st->time_label = lv_label_create(box);
    lv_obj_set_style_text_font(st->time_label, &yp3_font_digits_21, LV_PART_MAIN);
    lv_obj_set_style_text_color(st->time_label, lv_color_hex(0x7fe0ff), LV_PART_MAIN);
    lv_obj_center(st->time_label);

    st->start_btn = tb_button(root, "Start", 0x27ae60, 60, 26, start_cb);   /* buttons: y 60..86 */
    lv_obj_set_pos(st->start_btn, TB_MARGIN, 60);
    st->start_label = lv_obj_get_child(st->start_btn, 0);
    lv_obj_t *lap = tb_button(root, "Reset", 0x3a4a5a, 60, 26, lap_cb);
    lv_obj_set_pos(lap, TB_W - TB_MARGIN - 60, 60);
    st->lap_label = lv_obj_get_child(lap, 0);

    st->laps_label = lv_label_create(root);                /* laps: y 90..160, 4 lines */
    lv_obj_set_pos(st->laps_label, 6, 90);

    show_time(st);
    show_laps(st);
    show_buttons(st);
    st->timer = lv_timer_create(tick_cb, 100, st);
}

static void close_app(void *state)
{
    struct stopwatch *st = state;
    if (st->timer) lv_timer_del(st->timer);
    st->timer = NULL;
}

TB_APP(40, stopwatch, "Chrono", 0x16a085, sizeof(struct stopwatch), build, close_app);
