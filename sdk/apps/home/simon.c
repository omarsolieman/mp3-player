/* Simon: four pads flash a sequence that grows by one each round; tap it back.
 * One 40 ms lv_timer drives the playback; deadlines come from lv_tick_get(). */
#include "toolbox.h"

#define MAX_LEN 50
#define PAD_W 60
#define PAD_H 56
#define PAD_GAP 4
#define PADS_Y (TB_HEADER_H + 2)

enum { P_IDLE, P_NEXT, P_SHOW_ON, P_SHOW_OFF, P_INPUT, P_OVER };

struct simon {
    lv_obj_t *pad[4], *level_label, *status;
    lv_timer_t *timer;
    uint32_t due;
    uint8_t seq[MAX_LEN];
    uint8_t len, pos, phase;
};

static const uint32_t DIM[4] = {0x1e6b3a, 0x8b2a20, 0x8a7408, 0x1f4e79};
static const uint32_t LIT[4] = {0x2ef08a, 0xff5a46, 0xffe14d, 0x5dc8ff};

static void light(struct simon *st, int i, bool on)
{
    lv_obj_set_style_bg_color(st->pad[i], lv_color_hex(on ? LIT[i] : DIM[i]), LV_PART_MAIN);
}

static void all_off(struct simon *st)
{
    for (int i = 0; i < 4; i++) light(st, i, false);
}

static uint32_t on_time(const struct simon *st)
{
    return st->len < 6 ? 450 : st->len < 12 ? 350 : 260;
}

static void schedule(struct simon *st, uint8_t phase, uint32_t ms)
{
    st->phase = phase;
    st->due = lv_tick_get() + ms;
}

static void tick_cb(lv_timer_t *t)
{
    (void)t;
    struct simon *st = tb_state();
    if (!st) return;
    if (st->phase != P_NEXT && st->phase != P_SHOW_ON && st->phase != P_SHOW_OFF) return;
    if ((int32_t)(lv_tick_get() - st->due) < 0) return;

    switch (st->phase) {
    case P_NEXT:                             /* add a step and start playing from the top */
        st->seq[st->len++] = tb_random() % 4;
        lv_label_set_text_fmt(st->level_label, "%d", st->len);
        lv_label_set_text(st->status, "Watch");
        all_off(st);
        st->pos = 0;
        light(st, st->seq[0], true);
        schedule(st, P_SHOW_ON, on_time(st));
        break;
    case P_SHOW_ON:
        light(st, st->seq[st->pos], false);
        schedule(st, P_SHOW_OFF, 160);
        break;
    case P_SHOW_OFF:
        if (++st->pos < st->len) {
            light(st, st->seq[st->pos], true);
            schedule(st, P_SHOW_ON, on_time(st));
        } else {
            st->pos = 0;
            st->phase = P_INPUT;
            lv_label_set_text(st->status, "Your turn");
        }
        break;
    }
}

static void pad_cb(lv_event_t *e)
{
    struct simon *st = tb_state();
    if (!st) return;
    int i = (int)(uintptr_t)lv_event_get_user_data(e);
    lv_event_code_t code = lv_event_get_code(e);
    if (code != LV_EVENT_PRESSED) {          /* released / press lost: drop the press light */
        if (st->phase == P_INPUT || st->phase == P_NEXT || st->phase == P_OVER) light(st, i, false);
        return;
    }
    if (st->phase != P_INPUT) return;
    light(st, i, true);
    if (i != st->seq[st->pos]) {
        st->phase = P_OVER;
        lv_label_set_text_fmt(st->status, "Wrong! Score %d", st->len - 1);
        light(st, st->seq[st->pos], true);   /* show the pad that was expected */
        return;
    }
    if (++st->pos < st->len) return;
    if (st->len >= MAX_LEN) {
        st->phase = P_OVER;
        lv_label_set_text(st->status, "You win!");
        return;
    }
    lv_label_set_text(st->status, "Good!");
    schedule(st, P_NEXT, 800);
}

static void start_cb(lv_event_t *e)
{
    (void)e;
    struct simon *st = tb_state();
    if (!st) return;
    st->len = 0;
    st->pos = 0;
    all_off(st);
    lv_label_set_text(st->level_label, "0");
    lv_label_set_text(st->status, "Get ready");
    schedule(st, P_NEXT, 500);
}

static void back_cb(lv_event_t *e) { (void)e; tb_back_to_launcher(); }

static void build(lv_obj_t *root, void *state)
{
    struct simon *st = state;
    lv_obj_t *back = tb_button(root, "<", 0x3a4a5a, 24, 20, back_cb);
    lv_obj_set_pos(back, TB_MARGIN, TB_MARGIN);
    lv_obj_t *go = tb_button(root, "Go", 0x16a085, 38, 20, start_cb);
    lv_obj_set_pos(go, 30, TB_MARGIN);
    st->level_label = lv_label_create(root);
    lv_obj_set_style_text_font(st->level_label, &yp3_font_digits_12, LV_PART_MAIN);
    lv_obj_set_pos(st->level_label, 74, 6);
    lv_label_set_text(st->level_label, "0");

    for (int i = 0; i < 4; i++) {
        lv_obj_t *p = tb_button(root, "", DIM[i], PAD_W, PAD_H, NULL);
        lv_obj_set_style_radius(p, 10, LV_PART_MAIN);
        lv_obj_set_pos(p, PAD_GAP / 2 + (i % 2) * (PAD_W + PAD_GAP), PADS_Y + (i / 2) * (PAD_H + PAD_GAP));
        lv_obj_add_event_cb(p, pad_cb, LV_EVENT_PRESSED, (void *)(uintptr_t)i);
        lv_obj_add_event_cb(p, pad_cb, LV_EVENT_RELEASED, (void *)(uintptr_t)i);
        lv_obj_add_event_cb(p, pad_cb, LV_EVENT_PRESS_LOST, (void *)(uintptr_t)i);
        st->pad[i] = p;
    }

    st->status = lv_label_create(root);
    lv_obj_align(st->status, LV_ALIGN_TOP_MID, 0, PADS_Y + 2 * PAD_H + PAD_GAP);   /* stays centred as the text changes */
    lv_label_set_text(st->status, "Press Go");

    st->phase = P_IDLE;
    st->timer = lv_timer_create(tick_cb, 40, NULL);
}

static void close_app(void *state)
{
    struct simon *st = state;
    if (st->timer) lv_timer_del(st->timer);
    st->timer = NULL;
}

TB_APP(33, simon, "Simon", 0x16a085, sizeof(struct simon), build, close_app);
