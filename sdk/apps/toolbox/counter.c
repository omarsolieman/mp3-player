/* Tally counter: three independent counters (tabs 1/2/3), +1, -1 and Reset.
 * Reset needs a second tap ("Sure?"); any other button cancels it. Values live only while the app is open. */
#include "toolbox.h"

#define CNT_N 3
#define CNT_MAX 999999
#define CNT_MIN (-99999)

struct counter {
    lv_obj_t *value_label, *tabs[CNT_N], *reset_btn, *reset_label;
    int32_t value[CNT_N];
    uint8_t sel;
    bool confirm;
};

static const uint32_t tab_colors[CNT_N] = { 0x2a7de1, 0x27ae60, 0xd35400 };

static void refresh(struct counter *st)
{
    lv_label_set_text_fmt(st->value_label, "%d", (int)st->value[st->sel]);
    lv_obj_align(st->value_label, LV_ALIGN_CENTER, 0, 0);
    for (int i = 0; i < CNT_N; i++)
        lv_obj_set_style_bg_color(st->tabs[i], lv_color_hex(i == st->sel ? tab_colors[i] : 0x3a4a5a), LV_PART_MAIN);
    lv_label_set_text(st->reset_label, st->confirm ? "Sure?" : "Reset");
    lv_obj_set_style_bg_color(st->reset_btn, lv_color_hex(st->confirm ? 0xc0392b : 0x5d4037), LV_PART_MAIN);
}

static void tab_cb(lv_event_t *e)
{
    struct counter *st = tb_state();
    if (!st) return;
    st->sel = (uint8_t)(uintptr_t)lv_event_get_user_data(e);
    st->confirm = false;
    refresh(st);
}

static void step_cb(lv_event_t *e)
{
    struct counter *st = tb_state();
    if (!st) return;
    int32_t v = st->value[st->sel] + (int32_t)(intptr_t)lv_event_get_user_data(e);
    if (v > CNT_MAX) v = CNT_MAX;
    if (v < CNT_MIN) v = CNT_MIN;
    st->value[st->sel] = v;
    st->confirm = false;
    refresh(st);
}

static void reset_cb(lv_event_t *e)
{
    struct counter *st = tb_state();
    (void)e;
    if (!st) return;
    if (st->confirm) st->value[st->sel] = 0;
    st->confirm = !st->confirm;
    refresh(st);
}

static void back_cb(lv_event_t *e) { (void)e; tb_back_to_launcher(); }

static void build(lv_obj_t *root, void *state)
{
    struct counter *st = state;
    static const char *const names[CNT_N] = { "1", "2", "3" };

    lv_obj_t *back = tb_button(root, "<", 0x3a4a5a, 24, 20, back_cb);
    lv_obj_set_pos(back, TB_MARGIN, TB_MARGIN);
    for (int i = 0; i < CNT_N; i++) {                      /* tabs: x 30..100, before the battery icon */
        st->tabs[i] = tb_button(root, names[i], 0x3a4a5a, 22, 20, NULL);
        lv_obj_set_pos(st->tabs[i], 30 + i * 24, TB_MARGIN);
        lv_obj_add_event_cb(st->tabs[i], tab_cb, LV_EVENT_CLICKED, (void *)(uintptr_t)i);
    }

    lv_obj_t *box = lv_obj_create(root);                   /* value: y 26..62 */
    tb_style_box(box, 0x0b1520, 4);
    lv_obj_set_size(box, TB_W - 2 * TB_MARGIN, 36);
    lv_obj_set_pos(box, TB_MARGIN, 26);
    st->value_label = lv_label_create(box);
    lv_obj_set_style_text_font(st->value_label, &yp3_font_digits_21, LV_PART_MAIN);
    lv_obj_set_style_text_color(st->value_label, lv_color_hex(0xffd166), LV_PART_MAIN);

    lv_obj_t *plus = tb_button(root, "+1", 0x2a7de1, TB_W - 2 * TB_MARGIN, 52, NULL);   /* y 66..118 */
    lv_obj_set_pos(plus, TB_MARGIN, 66);
    lv_obj_add_event_cb(plus, step_cb, LV_EVENT_CLICKED, (void *)(intptr_t)1);

    lv_obj_t *minus = tb_button(root, "-1", 0x34495e, 60, 36, NULL);                     /* y 122..158 */
    lv_obj_set_pos(minus, TB_MARGIN, 122);
    lv_obj_add_event_cb(minus, step_cb, LV_EVENT_CLICKED, (void *)(intptr_t)-1);

    st->reset_btn = tb_button(root, "Reset", 0x5d4037, 60, 36, reset_cb);
    lv_obj_set_pos(st->reset_btn, TB_W - TB_MARGIN - 60, 122);
    st->reset_label = lv_obj_get_child(st->reset_btn, 0);

    refresh(st);
}

TB_APP(44, counter, "Counter", 0x8e44ad, sizeof(struct counter), build, NULL);
