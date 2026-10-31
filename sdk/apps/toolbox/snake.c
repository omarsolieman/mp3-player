/* Snake: swipe anywhere on the board to turn. The 12x13 board is one btnmatrix whose
 * per-button ctrl bits pick the cell look (checked = body, disabled = food, both = head). */
#include "toolbox.h"

void lv_btnmatrix_set_btn_ctrl(lv_obj_t *obj, uint16_t btn_id, uint16_t ctrl);
void lv_btnmatrix_clear_btn_ctrl(lv_obj_t *obj, uint16_t btn_id, uint16_t ctrl);
void lv_btnmatrix_clear_btn_ctrl_all(lv_obj_t *obj, uint16_t ctrl);
#define CTRL_DISABLED 0x20     /* drawn with LV_STATE_DISABLED (verified in the firmware) */
#define CTRL_CHECKED 0x80      /* drawn with LV_STATE_CHECKED */

#define COLS 12
#define ROWS 13
#define CELLS (COLS * ROWS)
#define CELL_PX 9
#define BOARD_W (COLS * CELL_PX + COLS - 1)   /* 119: 1 px gaps */
#define BOARD_H (ROWS * CELL_PX + ROWS - 1)   /* 129 */
#define SWIPE_PX 14

enum { EMPTY, BODY, FOOD, HEAD };
enum { RUN_WAIT, RUN_GO, RUN_OVER };

struct snake {
    lv_obj_t *board, *score_label, *msg;
    lv_timer_t *timer;
    const char *map[CELLS + ROWS];   /* CELLS buttons, ROWS-1 "\n", "" */
    uint8_t ring[CELLS];             /* body cells, ring[head] is the head, oldest is the tail */
    uint8_t cell[CELLS];             /* EMPTY/BODY/FOOD/HEAD */
    uint16_t head, len, interval;
    uint8_t dir, queue[2], nq, run;
    uint32_t last_move;
    lv_point_t touch_start;
    bool touching, swiped;
};

static const int8_t DX[4] = {0, 1, 0, -1};   /* up, right, down, left */
static const int8_t DY[4] = {-1, 0, 1, 0};

static void set_cell(struct snake *st, int i, uint8_t v)
{
    static const uint16_t ctrl[4] = {0, CTRL_CHECKED, CTRL_DISABLED, CTRL_CHECKED | CTRL_DISABLED};
    st->cell[i] = v;
    lv_btnmatrix_clear_btn_ctrl(st->board, i, CTRL_CHECKED | CTRL_DISABLED);
    if (ctrl[v]) lv_btnmatrix_set_btn_ctrl(st->board, i, ctrl[v]);
}

static void show_msg(struct snake *st, const char *text)
{
    if (text) {
        lv_label_set_text(st->msg, text);
        lv_obj_align(st->msg, LV_ALIGN_CENTER, 0, 12);
        lv_obj_clear_flag(st->msg, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(st->msg, LV_OBJ_FLAG_HIDDEN);
    }
}

static void spawn_food(struct snake *st)
{
    int free_cells = CELLS - st->len;
    if (free_cells <= 0) return;
    int k = tb_random() % free_cells;
    for (int i = 0; i < CELLS; i++) {
        if (st->cell[i] != EMPTY) continue;
        if (!k--) { set_cell(st, i, FOOD); return; }
    }
}

static void update_score(struct snake *st)
{
    lv_label_set_text_fmt(st->score_label, "%d", st->len - 3);
}

static void new_game(struct snake *st)
{
    lv_btnmatrix_clear_btn_ctrl_all(st->board, CTRL_CHECKED | CTRL_DISABLED);
    memset(st->cell, 0, sizeof(st->cell));
    int start = (ROWS / 2) * COLS + 2;      /* three cells heading right */
    for (int i = 0; i < 3; i++) {
        st->ring[i] = start + i;
        set_cell(st, start + i, i == 2 ? HEAD : BODY);
    }
    st->head = 2;
    st->len = 3;
    st->dir = 1;
    st->nq = 0;
    st->interval = 220;
    st->run = RUN_WAIT;
    spawn_food(st);
    update_score(st);
    show_msg(st, "Swipe to go");
}

static void game_over(struct snake *st, bool won)
{
    st->run = RUN_OVER;
    show_msg(st, won ? "You win!" : "Game over");
}

static void step(struct snake *st)
{
    if (st->nq) {
        st->dir = st->queue[0];
        st->queue[0] = st->queue[1];
        st->nq--;
    }
    int h = st->ring[st->head];
    int x = h % COLS + DX[st->dir], y = h / COLS + DY[st->dir];
    if (x < 0 || x >= COLS || y < 0 || y >= ROWS) { game_over(st, false); return; }
    int n = y * COLS + x;
    bool eat = st->cell[n] == FOOD;
    int tail = st->ring[(st->head + CELLS - st->len + 1) % CELLS];
    /* Moving onto the tail is fine when not growing: the tail leaves in the same step. */
    if (st->cell[n] == BODY && (eat || n != tail)) { game_over(st, false); return; }

    if (eat) st->len++;
    else set_cell(st, tail, EMPTY);
    set_cell(st, h, BODY);
    st->head = (st->head + 1) % CELLS;
    st->ring[st->head] = n;
    set_cell(st, n, HEAD);

    if (eat) {
        update_score(st);
        if (st->len >= CELLS) { game_over(st, true); return; }
        spawn_food(st);
        int iv = 220 - 6 * (st->len - 3);
        st->interval = iv < 90 ? 90 : iv;
    }
}

static void tick_cb(lv_timer_t *t)
{
    (void)t;
    struct snake *st = tb_state();
    if (!st || st->run != RUN_GO) return;
    if (lv_tick_elaps(st->last_move) < st->interval) return;
    st->last_move = lv_tick_get();
    step(st);
}

static void push_dir(struct snake *st, uint8_t d)
{
    if (st->run == RUN_OVER) return;
    uint8_t last = st->nq ? st->queue[st->nq - 1] : st->dir;
    if (d == last || d == ((last + 2) & 3)) return;   /* no repeats, no reversing */
    if (st->nq < 2) st->queue[st->nq++] = d;
    if (st->run == RUN_WAIT) {
        st->run = RUN_GO;
        st->last_move = lv_tick_get();
        show_msg(st, NULL);
    }
}

/* Turns fire while the finger is still moving, so several swipes can follow each other. */
static void board_cb(lv_event_t *e)
{
    struct snake *st = tb_state();
    if (!st) return;
    lv_event_code_t code = lv_event_get_code(e);
    lv_indev_t *indev = lv_indev_get_act();
    if (code == LV_EVENT_PRESSED) {
        if (!indev) return;
        lv_indev_get_point(indev, &st->touch_start);
        st->touching = true;
        st->swiped = st->run != RUN_OVER;   /* only a tap that starts after game over restarts */
    } else if (code == LV_EVENT_PRESSING) {
        if (!indev || !st->touching) return;
        lv_point_t p;
        lv_indev_get_point(indev, &p);
        int dx = p.x - st->touch_start.x, dy = p.y - st->touch_start.y;
        int ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
        if (ax < SWIPE_PX && ay < SWIPE_PX) return;
        if (ax > ay) push_dir(st, dx < 0 ? 3 : 1);
        else push_dir(st, dy < 0 ? 0 : 2);
        st->touch_start = p;
        st->swiped = true;
    } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        if (st->touching && !st->swiped && st->run == RUN_OVER) new_game(st);   /* tap restarts */
        st->touching = false;
    }
}

static void new_game_cb(lv_event_t *e)
{
    (void)e;
    struct snake *st = tb_state();
    if (st) new_game(st);
}

static void back_cb(lv_event_t *e) { (void)e; tb_back_to_launcher(); }

static void build(lv_obj_t *root, void *state)
{
    struct snake *st = state;
    lv_obj_t *back = tb_button(root, "<", 0x3a4a5a, 24, 20, back_cb);
    lv_obj_set_pos(back, TB_MARGIN, TB_MARGIN);
    lv_obj_t *again = tb_button(root, "New", 0x27ae60, 38, 20, new_game_cb);
    lv_obj_set_pos(again, 30, TB_MARGIN);
    st->score_label = lv_label_create(root);
    lv_obj_set_style_text_font(st->score_label, &yp3_font_digits_12, LV_PART_MAIN);
    lv_obj_set_pos(st->score_label, 74, 6);

    int k = 0;
    for (int r = 0; r < ROWS; r++) {
        for (int c = 0; c < COLS; c++) st->map[k++] = " ";   /* "" would end the map */
        st->map[k++] = r < ROWS - 1 ? "\n" : "";
    }
    lv_obj_t *m = lv_btnmatrix_create(root);
    st->board = m;
    lv_btnmatrix_set_map(m, st->map);
    tb_style_box(m, 0x0b1520, 0);
    yp3_style_num(m, LV_STYLE_PAD_ROW, 1, LV_PART_MAIN);
    yp3_style_num(m, LV_STYLE_PAD_COLUMN, 1, LV_PART_MAIN);
    lv_obj_set_size(m, BOARD_W, BOARD_H);
    lv_obj_set_pos(m, (TB_W - BOARD_W) / 2, TB_HEADER_H + 2);
    lv_obj_set_style_bg_opa(m, LV_OPA_COVER, LV_PART_ITEMS);
    lv_obj_set_style_radius(m, 1, LV_PART_ITEMS);
    lv_obj_set_style_bg_color(m, lv_color_hex(0x1b2a38), LV_PART_ITEMS);
    lv_obj_set_style_bg_color(m, lv_color_hex(0x27ae60), LV_PART_ITEMS | LV_STATE_CHECKED);
    lv_obj_set_style_bg_color(m, lv_color_hex(0xe74c3c), LV_PART_ITEMS | LV_STATE_DISABLED);
    lv_obj_set_style_bg_color(m, lv_color_hex(0xa9f5c4), LV_PART_ITEMS | LV_STATE_CHECKED | LV_STATE_DISABLED);
    lv_obj_add_event_cb(m, board_cb, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(m, board_cb, LV_EVENT_PRESSING, NULL);
    lv_obj_add_event_cb(m, board_cb, LV_EVENT_RELEASED, NULL);
    lv_obj_add_event_cb(m, board_cb, LV_EVENT_PRESS_LOST, NULL);
    lv_obj_clear_flag(m, LV_OBJ_FLAG_SCROLL_CHAIN);

    st->msg = lv_label_create(root);              /* not clickable: touches reach the board */
    tb_style_box(st->msg, 0x34495e, 4);
    lv_obj_set_style_pad_all(st->msg, 3, LV_PART_MAIN);

    new_game(st);
    st->timer = lv_timer_create(tick_cb, 20, NULL);
}

static void close_app(void *state)
{
    struct snake *st = state;
    if (st->timer) lv_timer_del(st->timer);
    st->timer = NULL;
}

TB_APP(30, snake, "Snake", 0x27ae60, sizeof(struct snake), build, close_app);
