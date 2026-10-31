/* Countdown timer with a Pomodoro mode (25 min work / 5 min break, counts finished work rounds).
 * Remaining time is computed from lv_tick_get() differences; the 100 ms timer redraws, detects the
 * end and flashes a full-screen overlay until it is tapped. The overlay is created hidden and only
 * hidden again on tap (never deleted from its own event). */
#include "toolbox.h"

#define WORK_MS (25 * 60000u)
#define BREAK_MS (5 * 60000u)

struct cdown {
    lv_obj_t *mode_label, *time_label, *set_box, *set_labels[2], *status_label;
    lv_obj_t *start_btn, *start_label, *overlay, *overlay_label;
    lv_timer_t *timer;
    uint32_t start_tick;       /* tick of the last Start */
    uint32_t remaining;        /* ms left at the last Start/Stop */
    uint32_t alarm_tick;
    uint8_t set_min, set_sec;  /* timer mode setting */
    uint8_t pomodoro;          /* 0 timer, 1 pomodoro */
    uint8_t phase;             /* pomodoro: 0 work, 1 break */
    uint16_t rounds;           /* finished work phases */
    bool running, alarm;
};

static uint32_t phase_len(const struct cdown *st)
{
    if (st->pomodoro) return st->phase ? BREAK_MS : WORK_MS;
    return (st->set_min * 60u + st->set_sec) * 1000u;
}

static uint32_t remaining_ms(const struct cdown *st)
{
    if (!st->running) return st->remaining;
    uint32_t el = lv_tick_get() - st->start_tick;
    return el >= st->remaining ? 0 : st->remaining - el;
}

static void refresh_time(struct cdown *st)
{
    uint32_t s = (remaining_ms(st) + 999) / 1000;          /* round up: shows 00:00 only at the end */
    lv_label_set_text_fmt(st->time_label, "%02d:%02d", (int)(s / 60), (int)(s % 60));
}

static void refresh(struct cdown *st)
{
    refresh_time(st);
    lv_label_set_text(st->start_label, st->running ? "Pause" : "Start");
    lv_obj_set_style_bg_color(st->start_btn, lv_color_hex(st->running ? 0xe67e22 : 0x27ae60), LV_PART_MAIN);
}

static void refresh_mode(struct cdown *st)
{
    lv_label_set_text(st->mode_label, st->pomodoro ? "Pomo" : "Timer");
    if (st->pomodoro) {
        lv_obj_add_flag(st->set_box, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(st->status_label, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text_fmt(st->status_label, "%s\nRounds: %d", st->phase ? "Break 5 min" : "Work 25 min",
                              (int)st->rounds);
    } else {
        lv_obj_clear_flag(st->set_box, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(st->status_label, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text_fmt(st->set_labels[0], "Min %02d", (int)st->set_min);
        lv_label_set_text_fmt(st->set_labels[1], "Sec %02d", (int)st->set_sec);
    }
    refresh(st);
}

static void start_running(struct cdown *st)
{
    st->start_tick = lv_tick_get();
    st->running = true;
}

static void tick_cb(lv_timer_t *t)
{
    struct cdown *st = tb_state();   /* lv_timer_t layout is unverified: no user_data */
    (void)t;
    if (!st) return;
    if (st->running && remaining_ms(st) == 0) {
        st->running = false;
        st->remaining = 0;
        st->alarm = true;
        st->alarm_tick = lv_tick_get();
        if (st->pomodoro && st->phase == 0) st->rounds++;
        lv_label_set_text(st->overlay_label, !st->pomodoro ? "Time's up!\n\nTap" :
                          st->phase ? "Break over!\n\nTap" : "Work done!\n\nTap");
        lv_obj_clear_flag(st->overlay, LV_OBJ_FLAG_HIDDEN);
        refresh_mode(st);
    }
    if (st->alarm) {
        bool on = ((lv_tick_get() - st->alarm_tick) / 300) & 1;
        lv_obj_set_style_bg_color(st->overlay, lv_color_hex(on ? 0xffffff : 0xe02020), LV_PART_MAIN);
        lv_obj_set_style_text_color(st->overlay_label, on ? lv_color_black() : lv_color_white(), LV_PART_MAIN);
    }
    if (st->running) refresh_time(st);
}

static void overlay_cb(lv_event_t *e)
{
    struct cdown *st = tb_state();
    (void)e;
    if (!st || !st->alarm) return;
    st->alarm = false;
    lv_obj_add_flag(st->overlay, LV_OBJ_FLAG_HIDDEN);
    if (st->pomodoro) {                       /* next phase starts right away */
        st->phase ^= 1;
        st->remaining = phase_len(st);
        start_running(st);
    } else {
        st->remaining = phase_len(st);        /* back to the set time, stopped */
    }
    refresh_mode(st);
}

static void start_cb(lv_event_t *e)
{
    struct cdown *st = tb_state();
    (void)e;
    if (!st || st->alarm) return;
    if (st->running) {
        st->remaining = remaining_ms(st);
        st->running = false;
    } else if (st->remaining) {
        start_running(st);
    }
    refresh(st);
}

static void reset_cb(lv_event_t *e)
{
    struct cdown *st = tb_state();
    (void)e;
    if (!st || st->alarm) return;
    /* Pomodoro: a second Reset on an already reset phase clears the rounds and goes back to work. */
    if (st->pomodoro && !st->running && st->remaining == phase_len(st)) {
        st->rounds = 0;
        st->phase = 0;
    }
    st->running = false;
    st->remaining = phase_len(st);
    refresh_mode(st);
}

static void mode_cb(lv_event_t *e)
{
    struct cdown *st = tb_state();
    (void)e;
    if (!st || st->alarm) return;
    st->pomodoro ^= 1;
    st->phase = 0;
    st->running = false;
    st->remaining = phase_len(st);
    refresh_mode(st);
}

/* user_data: 0 min-, 1 min+, 2 sec-, 3 sec+. Minutes clamp to 0..99, seconds wrap 0..59. */
static void adjust_cb(lv_event_t *e)
{
    struct cdown *st = tb_state();
    if (!st || st->running || st->alarm || st->pomodoro) return;
    switch ((uintptr_t)lv_event_get_user_data(e)) {
    case 0: if (st->set_min > 0) st->set_min--; break;
    case 1: if (st->set_min < 99) st->set_min++; break;
    case 2: st->set_sec = st->set_sec ? st->set_sec - 1 : 59; break;
    default: st->set_sec = st->set_sec < 59 ? st->set_sec + 1 : 0; break;
    }
    st->remaining = phase_len(st);
    refresh_mode(st);
}

static void back_cb(lv_event_t *e) { (void)e; tb_back_to_launcher(); }

static lv_obj_t *small_button(lv_obj_t *parent, const char *text, lv_coord_t x, lv_coord_t y, uintptr_t id)
{
    lv_obj_t *b = tb_button(parent, text, 0x34495e, 30, 22, NULL);
    lv_obj_set_pos(b, x, y);
    lv_obj_add_event_cb(b, adjust_cb, LV_EVENT_SHORT_CLICKED, (void *)id);
    lv_obj_add_event_cb(b, adjust_cb, LV_EVENT_LONG_PRESSED_REPEAT, (void *)id);
    return b;
}

static void build(lv_obj_t *root, void *state)
{
    struct cdown *st = state;
    st->set_min = 5;

    lv_obj_t *back = tb_button(root, "<", 0x3a4a5a, 24, 20, back_cb);
    lv_obj_set_pos(back, TB_MARGIN, TB_MARGIN);
    lv_obj_t *mode = tb_button(root, "Timer", 0x8e44ad, 70, 20, mode_cb);   /* x 30..100 */
    lv_obj_set_pos(mode, 30, TB_MARGIN);
    st->mode_label = lv_obj_get_child(mode, 0);

    lv_obj_t *box = lv_obj_create(root);                   /* time: y 26..60 */
    tb_style_box(box, 0x0b1520, 4);
    lv_obj_set_size(box, TB_W - 2 * TB_MARGIN, 34);
    lv_obj_set_pos(box, TB_MARGIN, 26);
    st->time_label = lv_label_create(box);
    lv_obj_set_style_text_font(st->time_label, &yp3_font_digits_21, LV_PART_MAIN);
    lv_obj_set_style_text_color(st->time_label, lv_color_hex(0xffd166), LV_PART_MAIN);
    lv_obj_center(st->time_label);

    st->set_box = lv_obj_create(root);                     /* timer setting: y 64..112 */
    tb_style_box(st->set_box, 0x102030, 0);
    lv_obj_set_size(st->set_box, TB_W, 48);
    lv_obj_set_pos(st->set_box, 0, 64);
    for (int r = 0; r < 2; r++) {
        st->set_labels[r] = lv_label_create(st->set_box);
        lv_obj_set_pos(st->set_labels[r], 4, r * 26 + 2);
        small_button(st->set_box, "-", 62, r * 26, r * 2);
        small_button(st->set_box, "+", 96, r * 26, r * 2 + 1);
    }

    st->status_label = lv_label_create(root);              /* pomodoro status: y 66..104 */
    lv_obj_set_pos(st->status_label, 6, 68);

    st->start_btn = tb_button(root, "Start", 0x27ae60, 60, 30, start_cb);   /* y 118..148 */
    lv_obj_set_pos(st->start_btn, TB_MARGIN, 118);
    st->start_label = lv_obj_get_child(st->start_btn, 0);
    lv_obj_t *reset = tb_button(root, "Reset", 0x3a4a5a, 60, 30, reset_cb);
    lv_obj_set_pos(reset, TB_W - TB_MARGIN - 60, 118);

    st->overlay = lv_obj_create(root);                     /* alarm: full screen, on top, hidden */
    tb_style_box(st->overlay, 0xe02020, 0);
    lv_obj_set_size(st->overlay, TB_W, TB_H);
    lv_obj_set_pos(st->overlay, 0, 0);
    lv_obj_add_flag(st->overlay, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_event_cb(st->overlay, overlay_cb, LV_EVENT_CLICKED, NULL);
    st->overlay_label = lv_label_create(st->overlay);
    lv_label_set_text(st->overlay_label, "");
    lv_obj_center(st->overlay_label);

    st->remaining = phase_len(st);
    refresh_mode(st);
    st->timer = lv_timer_create(tick_cb, 100, st);
}

static void close_app(void *state)
{
    struct cdown *st = state;
    if (st->timer) lv_timer_del(st->timer);
    st->timer = NULL;
}

TB_APP(41, timer, "Timer", 0xe67e22, sizeof(struct cdown), build, close_app);
