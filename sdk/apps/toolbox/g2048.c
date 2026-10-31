/* 2048: swipe the 4x4 board; swipes are measured from absolute touch points. */
#include "toolbox.h"

struct g2048 {
    lv_obj_t *tiles[16], *tile_labels[16], *score_label;
    uint16_t grid[16];
    uint32_t score;
    lv_point_t touch_start, touch_last;
    bool touching;
};

static void spawn(struct g2048 *st)
{
    int empty[16], n = 0;
    for (int i = 0; i < 16; i++) if (!st->grid[i]) empty[n++] = i;
    if (n) st->grid[empty[tb_random() % n]] = (tb_random() % 10) ? 2 : 4;
}

static uint32_t tile_color(uint16_t v)
{
    switch (v) {
    case 0: return 0xcdc1b4;   case 2: return 0xeee4da;   case 4: return 0xede0c8;
    case 8: return 0xf2b179;   case 16: return 0xf59563;  case 32: return 0xf67c5f;
    case 64: return 0xf65e3b;  case 128: return 0xedcf72; case 256: return 0xedcc61;
    case 512: return 0xedc850; case 1024: return 0xedc53f; default: return 0xedc22e;
    }
}

static bool can_move(const struct g2048 *st)
{
    for (int i = 0; i < 16; i++) {
        if (!st->grid[i]) return true;
        if (i % 4 < 3 && st->grid[i] == st->grid[i + 1]) return true;
        if (i < 12 && st->grid[i] == st->grid[i + 4]) return true;
    }
    return false;
}

static void refresh(struct g2048 *st)
{
    for (int i = 0; i < 16; i++) {
        uint16_t v = st->grid[i];
        lv_obj_set_style_bg_color(st->tiles[i], lv_color_hex(tile_color(v)), LV_PART_MAIN);
        lv_obj_set_style_text_color(st->tile_labels[i], v <= 4 ? lv_color_hex(0x776e65) : lv_color_white(), LV_PART_MAIN);
        if (v) lv_label_set_text_fmt(st->tile_labels[i], "%d", v);
        else lv_label_set_text(st->tile_labels[i], "");
    }
    /* The digit font has no letters: "-" marks game over ("-1234"). */
    lv_label_set_text_fmt(st->score_label, can_move(st) ? "%d" : "-%d", (int)st->score);
}

/* Slide one line of 4 cells (indexes in movement order) towards line[0]. Returns true if anything moved. */
static bool slide_line(struct g2048 *st, const int line[4])
{
    uint16_t v[4], out[4] = {0, 0, 0, 0};
    int n = 0;
    for (int i = 0; i < 4; i++) if ((v[i] = st->grid[line[i]])) v[n++] = v[i];
    int o = 0;
    for (int i = 0; i < n; i++) {
        if (i + 1 < n && v[i] == v[i + 1]) { out[o++] = v[i] * 2; st->score += v[i] * 2; i++; }
        else out[o++] = v[i];
    }
    bool moved = false;
    for (int i = 0; i < 4; i++) {
        if (st->grid[line[i]] != out[i]) moved = true;
        st->grid[line[i]] = out[i];
    }
    return moved;
}

static void move(struct g2048 *st, int dir)   /* 0 left, 1 right, 2 up, 3 down */
{
    bool moved = false;
    for (int k = 0; k < 4; k++) {
        int line[4];
        for (int i = 0; i < 4; i++) {
            switch (dir) {
            case 0: line[i] = k * 4 + i; break;
            case 1: line[i] = k * 4 + 3 - i; break;
            case 2: line[i] = i * 4 + k; break;
            default: line[i] = (3 - i) * 4 + k; break;
            }
        }
        moved |= slide_line(st, line);
    }
    if (moved) spawn(st);
    refresh(st);
}

/* A finger sliding off the board ends as PRESS_LOST and still counts. */
static void board_cb(lv_event_t *e)
{
    struct g2048 *st = tb_state();
    if (!st) return;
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
        if (ax < 12 && ay < 12) return;
        if (ax > ay) move(st, dx < 0 ? 0 : 1);
        else move(st, dy < 0 ? 2 : 3);
    }
}

static void new_game(struct g2048 *st)
{
    for (int i = 0; i < 16; i++) st->grid[i] = 0;
    st->score = 0;
    spawn(st); spawn(st);
    refresh(st);
}

static void new_game_cb(lv_event_t *e)
{
    struct g2048 *st = tb_state();
    (void)e;
    if (st) new_game(st);
}

static void back_cb(lv_event_t *e) { (void)e; tb_back_to_launcher(); }

static void build(lv_obj_t *root, void *state)
{
    struct g2048 *st = state;
    /* Header row: "<" | "New" | score (digit font, stops before the battery icon at x 104). */
    lv_obj_t *back = tb_button(root, "<", 0x3a4a5a, 24, 20, back_cb);
    lv_obj_set_pos(back, TB_MARGIN, TB_MARGIN);
    lv_obj_t *again = tb_button(root, "New", 0x8f7a66, 38, 20, new_game_cb);
    lv_obj_set_pos(again, 30, TB_MARGIN);
    st->score_label = lv_label_create(root);
    lv_obj_set_style_text_font(st->score_label, &yp3_font_digits_12, LV_PART_MAIN);
    lv_obj_set_pos(st->score_label, 72, 6);

    /* Board: 124 px on 128x160 (26 px cells, 4 px gaps). */
    lv_coord_t gap = 4, avail = TB_W - 2 * TB_MARGIN;
    lv_coord_t cell = (avail - 5 * gap) / 4, size = cell * 4 + gap * 5;
    lv_obj_t *board = lv_obj_create(root);
    tb_style_box(board, 0xbbada0, 6);
    lv_obj_set_size(board, size, size);
    lv_obj_set_pos(board, (TB_W - size) / 2, TB_HEADER_H + 2);
    lv_obj_add_event_cb(board, board_cb, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(board, board_cb, LV_EVENT_PRESSING, NULL);
    lv_obj_add_event_cb(board, board_cb, LV_EVENT_RELEASED, NULL);
    lv_obj_add_event_cb(board, board_cb, LV_EVENT_PRESS_LOST, NULL);
    lv_obj_clear_flag(board, LV_OBJ_FLAG_SCROLL_CHAIN);      /* drags must not start a scroll behind the board */

    for (int i = 0; i < 16; i++) {
        lv_obj_t *t = lv_obj_create(board);
        tb_style_box(t, tile_color(0), 4);
        lv_obj_clear_flag(t, LV_OBJ_FLAG_CLICKABLE);         /* touches go to the board */
        lv_obj_set_size(t, cell, cell);
        lv_obj_set_pos(t, gap + (i % 4) * (cell + gap), gap + (i / 4) * (cell + gap));
        st->tiles[i] = t;
        st->tile_labels[i] = lv_label_create(t);
        lv_obj_set_style_text_font(st->tile_labels[i], &yp3_font_digits_12, LV_PART_MAIN);
        lv_obj_center(st->tile_labels[i]);
    }
    new_game(st);
}

TB_APP(20, g2048, "2048", 0xd38b2c, sizeof(struct g2048), build, NULL);
