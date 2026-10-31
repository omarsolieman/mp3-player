/* Dice & coin: header button cycles 1-3 d6, d4, d8, d10, d12, d20 or a coin; tap the area to roll.
 * A short animation (random faces every 70 ms for 600 ms, measured in ticks) runs from a timer that
 * deletes itself when done; close() deletes it if the app is left mid-roll. */
#include "toolbox.h"

#define ROLL_MS 600
#define DIE 36              /* 3 dice + 2 gaps of 6 = 120 px of the 124 px area */

struct mode { const char *name; uint8_t count, sides; };
static const struct mode modes[] = {
    { "1 x d6", 1, 6 }, { "2 x d6", 2, 6 }, { "3 x d6", 3, 6 }, { "d4", 1, 4 }, { "d8", 1, 8 },
    { "d10", 1, 10 }, { "d12", 1, 12 }, { "d20", 1, 20 }, { "Coin", 1, 2 },
};
#define MODE_N (uint8_t)(sizeof(modes) / sizeof(modes[0]))
#define COIN (MODE_N - 1)

struct dice {
    lv_obj_t *mode_label, *box[3], *val[3], *info_label;
    lv_timer_t *timer;
    uint32_t roll_tick;
    uint8_t mode;
};

static void show_faces(struct dice *st, bool final)
{
    const struct mode *m = &modes[st->mode];
    int sum = 0;
    for (int i = 0; i < m->count; i++) {
        int v = (int)(tb_random() % m->sides) + 1;
        sum += v;
        if (st->mode == COIN) lv_label_set_text(st->val[i], v == 1 ? "Heads" : "Tails");
        else lv_label_set_text_fmt(st->val[i], "%d", v);
    }
    if (!final) lv_label_set_text(st->info_label, "Rolling...");
    else if (st->mode == COIN) lv_label_set_text(st->info_label, "Tap to flip");
    else if (m->count > 1) lv_label_set_text_fmt(st->info_label, "Sum %d", sum);
    else lv_label_set_text(st->info_label, "Tap to roll");
}

static void stop_anim(struct dice *st)
{
    if (st->timer) lv_timer_del(st->timer);
    st->timer = NULL;
}

static void anim_cb(lv_timer_t *t)
{
    struct dice *st = tb_state();   /* not the timer user_data: lv_timer_t layout is unverified */
    (void)t;
    if (!st) return;
    bool done = lv_tick_get() - st->roll_tick >= ROLL_MS;
    show_faces(st, done);
    if (done) stop_anim(st);                               /* deletes t: return right after */
}

static void apply_mode(struct dice *st)
{
    const struct mode *m = &modes[st->mode];
    bool coin = st->mode == COIN;
    lv_coord_t w = coin ? 84 : DIE, gap = 6;
    lv_coord_t x0 = (TB_W - 2 * TB_MARGIN - (m->count * w + (m->count - 1) * gap)) / 2;
    lv_label_set_text(st->mode_label, m->name);
    for (int i = 0; i < 3; i++) {
        if (i >= m->count) { lv_obj_add_flag(st->box[i], LV_OBJ_FLAG_HIDDEN); continue; }
        lv_obj_clear_flag(st->box[i], LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_size(st->box[i], w, coin ? 84 : DIE);
        lv_obj_set_pos(st->box[i], x0 + i * (w + gap), coin ? 8 : 30);
        lv_obj_set_style_radius(st->box[i], coin ? 42 : 8, LV_PART_MAIN);
        lv_obj_set_style_bg_color(st->box[i], lv_color_hex(coin ? 0xd4af37 : 0xf5f5f5), LV_PART_MAIN);
        lv_obj_set_style_text_font(st->val[i], coin ? &lv_font_montserrat_16 : &yp3_font_digits_21, LV_PART_MAIN);
        lv_label_set_text(st->val[i], coin ? "?" : "-");
    }
    lv_label_set_text(st->info_label, coin ? "Tap to flip" : "Tap to roll");
}

static void roll_cb(lv_event_t *e)
{
    struct dice *st = tb_state();
    (void)e;
    if (!st || st->timer) return;                          /* already rolling */
    st->roll_tick = lv_tick_get();
    show_faces(st, false);
    st->timer = lv_timer_create(anim_cb, 70, st);
}

static void mode_cb(lv_event_t *e)
{
    struct dice *st = tb_state();
    (void)e;
    if (!st) return;
    stop_anim(st);
    st->mode = (st->mode + 1) % MODE_N;
    apply_mode(st);
}

static void back_cb(lv_event_t *e) { (void)e; tb_back_to_launcher(); }

static void build(lv_obj_t *root, void *state)
{
    struct dice *st = state;
    lv_obj_t *back = tb_button(root, "<", 0x3a4a5a, 24, 20, back_cb);
    lv_obj_set_pos(back, TB_MARGIN, TB_MARGIN);
    lv_obj_t *mode = tb_button(root, "", 0x8e44ad, 70, 20, mode_cb);       /* x 30..100 */
    lv_obj_set_pos(mode, 30, TB_MARGIN);
    st->mode_label = lv_obj_get_child(mode, 0);

    lv_obj_t *area = lv_obj_create(root);                  /* tap area: y 26..158 */
    tb_style_box(area, 0x1e5631, 8);                       /* felt green */
    lv_obj_set_size(area, TB_W - 2 * TB_MARGIN, TB_H - 26 - TB_MARGIN);
    lv_obj_set_pos(area, TB_MARGIN, 26);
    lv_obj_add_event_cb(area, roll_cb, LV_EVENT_CLICKED, NULL);

    for (int i = 0; i < 3; i++) {
        st->box[i] = lv_obj_create(area);
        tb_style_box(st->box[i], 0xf5f5f5, 8);
        lv_obj_clear_flag(st->box[i], LV_OBJ_FLAG_CLICKABLE);   /* taps go to the area */
        st->val[i] = lv_label_create(st->box[i]);
        lv_obj_set_style_text_color(st->val[i], lv_color_hex(0x202020), LV_PART_MAIN);
        lv_obj_center(st->val[i]);
    }
    st->info_label = lv_label_create(area);
    lv_obj_align(st->info_label, LV_ALIGN_BOTTOM_MID, 0, -10);

    apply_mode(st);
}

static void close_app(void *state) { stop_anim(state); }

TB_APP(43, dice, "Dice", 0xc0392b, sizeof(struct dice), build, close_app);
