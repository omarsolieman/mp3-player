/* Minesweeper: 8x9 cells, 10 mines. Tap reveals, long press flags. The first tap is always safe
 * (mines are placed afterwards, away from it); tapping a number whose flags are all set opens the rest.
 * The board is one btnmatrix: checked = revealed, disabled = flagged, both = exploded / wrong flag.
 * Cells are found from the touch point, because the btnmatrix does not select disabled buttons. */
#include "toolbox.h"

void lv_btnmatrix_set_btn_ctrl(lv_obj_t *obj, uint16_t btn_id, uint16_t ctrl);
void lv_btnmatrix_clear_btn_ctrl(lv_obj_t *obj, uint16_t btn_id, uint16_t ctrl);
#define CTRL_DISABLED 0x20
#define CTRL_CHECKED 0x80

#define COLS 8
#define ROWS 9
#define CELLS (COLS * ROWS)
#define MINES 10
#define BOARD_X 0
#define BOARD_Y (TB_HEADER_H + 1)
#define BOARD_W (COLS * 15 + COLS - 1)   /* 127 */
#define BOARD_H (ROWS * 14 + ROWS - 1)   /* 134: ends at y 159 */

#define C_MINE 1
#define C_OPEN 2
#define C_FLAG 4

enum { G_FRESH, G_PLAY, G_LOST, G_WON };

struct mines {
    lv_obj_t *board, *info, *new_btn;
    const char *map[CELLS + ROWS];
    uint8_t cell[CELLS];
    uint8_t stack[CELLS];
    uint8_t opened, flags, game;
    lv_point_t press;
};

static const char *const NUM_TXT[9] = {" ", "1", "2", "3", "4", "5", "6", "7", "8"};

static void show(struct mines *st, int i, const char *text, uint16_t ctrl)
{
    st->map[i + i / COLS] = text;            /* one "\n" entry per earlier row */
    lv_btnmatrix_clear_btn_ctrl(st->board, i, CTRL_CHECKED | CTRL_DISABLED);   /* also redraws */
    if (ctrl) lv_btnmatrix_set_btn_ctrl(st->board, i, ctrl);
}

static int neighbours(int i, uint8_t out[8])
{
    int r = i / COLS, c = i % COLS, n = 0;
    for (int dr = -1; dr <= 1; dr++)
        for (int dc = -1; dc <= 1; dc++) {
            int rr = r + dr, cc = c + dc;
            if ((dr || dc) && rr >= 0 && rr < ROWS && cc >= 0 && cc < COLS) out[n++] = rr * COLS + cc;
        }
    return n;
}

static int count_around(const struct mines *st, int i, uint8_t bit)
{
    uint8_t nb[8];
    int n = neighbours(i, nb), k = 0;
    for (int j = 0; j < n; j++) if (st->cell[nb[j]] & bit) k++;
    return k;
}

static void update_info(struct mines *st)
{
    if (st->game == G_LOST) lv_label_set_text(st->info, "Lost");
    else if (st->game == G_WON) lv_label_set_text(st->info, "Win");
    else lv_label_set_text_fmt(st->info, "%d", MINES - st->flags);
}

static void place_mines(struct mines *st, int safe)
{
    int sr = safe / COLS, sc = safe % COLS, placed = 0;
    while (placed < MINES) {                 /* 63 cells qualify, so this ends */
        int p = tb_random() % CELLS;
        int dr = p / COLS - sr, dc = p % COLS - sc;
        if (st->cell[p] & C_MINE) continue;
        if (dr >= -1 && dr <= 1 && dc >= -1 && dc <= 1) continue;
        st->cell[p] |= C_MINE;
        placed++;
    }
}

static void lose(struct mines *st, int hit)
{
    st->game = G_LOST;
    for (int i = 0; i < CELLS; i++) {
        uint8_t c = st->cell[i];
        if ((c & C_MINE) && !(c & C_FLAG))
            show(st, i, "*", i == hit ? CTRL_CHECKED | CTRL_DISABLED : CTRL_CHECKED);
        else if ((c & C_FLAG) && !(c & C_MINE))
            show(st, i, "x", CTRL_CHECKED | CTRL_DISABLED);
    }
    lv_obj_set_style_bg_color(st->new_btn, lv_color_hex(0xc0392b), LV_PART_MAIN);
    update_info(st);
}

static void win(struct mines *st)
{
    st->game = G_WON;
    for (int i = 0; i < CELLS; i++)
        if ((st->cell[i] & C_MINE) && !(st->cell[i] & C_FLAG)) {
            st->cell[i] |= C_FLAG;
            show(st, i, "F", CTRL_DISABLED);
        }
    st->flags = MINES;
    lv_obj_set_style_bg_color(st->new_btn, lv_color_hex(0x27ae60), LV_PART_MAIN);
    update_info(st);
}

/* Opens cell i; zero cells open their neighbours with an explicit stack (each cell pushed once). */
static void reveal(struct mines *st, int i)
{
    if (st->game >= G_LOST || (st->cell[i] & (C_OPEN | C_FLAG))) return;
    if (st->game == G_FRESH) { place_mines(st, i); st->game = G_PLAY; }
    if (st->cell[i] & C_MINE) { lose(st, i); return; }

    int sp = 0;
    st->cell[i] |= C_OPEN;
    st->stack[sp++] = i;
    while (sp) {
        int k = st->stack[--sp];
        int n = count_around(st, k, C_MINE);
        show(st, k, NUM_TXT[n], CTRL_CHECKED);
        st->opened++;
        if (n) continue;
        uint8_t nb[8];
        int m = neighbours(k, nb);
        for (int j = 0; j < m; j++) {
            if (st->cell[nb[j]] & (C_OPEN | C_FLAG | C_MINE)) continue;
            st->cell[nb[j]] |= C_OPEN;
            st->stack[sp++] = nb[j];
        }
    }
    if (st->opened == CELLS - MINES) win(st);
}

static void tap(struct mines *st, int i)
{
    if (!(st->cell[i] & C_OPEN)) { reveal(st, i); return; }
    /* Chord: an opened number with exactly that many flags around opens its other neighbours. */
    int n = count_around(st, i, C_MINE);
    if (!n || count_around(st, i, C_FLAG) != n) return;
    uint8_t nb[8];
    int m = neighbours(i, nb);
    for (int j = 0; j < m && st->game == G_PLAY; j++) reveal(st, nb[j]);
}

static void toggle_flag(struct mines *st, int i)
{
    if (st->game >= G_LOST || (st->cell[i] & C_OPEN)) return;
    st->cell[i] ^= C_FLAG;
    if (st->cell[i] & C_FLAG) { st->flags++; show(st, i, "F", CTRL_DISABLED); }
    else { st->flags--; show(st, i, " ", 0); }
    update_info(st);
}

static int cell_at(const lv_point_t *p)
{
    int x = p->x - BOARD_X, y = p->y - BOARD_Y;
    if (x < 0 || y < 0 || x >= BOARD_W || y >= BOARD_H) return -1;
    return (y * ROWS / BOARD_H) * COLS + x * COLS / BOARD_W;
}

static void board_cb(lv_event_t *e)
{
    struct mines *st = tb_state();
    if (!st) return;
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_PRESSED) {
        lv_indev_t *indev = lv_indev_get_act();
        if (indev) lv_indev_get_point(indev, &st->press);
        else st->press.x = st->press.y = -1;
        return;
    }
    int i = cell_at(&st->press);              /* the cell under the finger when it went down */
    if (i < 0) return;
    if (code == LV_EVENT_LONG_PRESSED) toggle_flag(st, i);
    else if (code == LV_EVENT_SHORT_CLICKED) tap(st, i);   /* not sent after a long press */
}

static void new_game(struct mines *st)
{
    for (int i = 0; i < CELLS; i++) { st->cell[i] = 0; show(st, i, " ", 0); }
    st->opened = st->flags = 0;
    st->game = G_FRESH;
    lv_obj_set_style_bg_color(st->new_btn, lv_color_hex(0x7f8c8d), LV_PART_MAIN);
    update_info(st);
}

static void new_game_cb(lv_event_t *e)
{
    (void)e;
    struct mines *st = tb_state();
    if (st) new_game(st);
}

static void back_cb(lv_event_t *e) { (void)e; tb_back_to_launcher(); }

static void build(lv_obj_t *root, void *state)
{
    struct mines *st = state;
    lv_obj_t *back = tb_button(root, "<", 0x3a4a5a, 24, 20, back_cb);
    lv_obj_set_pos(back, TB_MARGIN, TB_MARGIN);
    st->new_btn = tb_button(root, "New", 0x7f8c8d, 34, 20, new_game_cb);
    lv_obj_set_pos(st->new_btn, 30, TB_MARGIN);
    st->info = lv_label_create(root);        /* x 68..104, left of the battery icon */
    lv_obj_set_pos(st->info, 68, 3);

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
    lv_obj_set_pos(m, BOARD_X, BOARD_Y);
    lv_obj_set_style_bg_opa(m, LV_OPA_COVER, LV_PART_ITEMS);
    lv_obj_set_style_radius(m, 2, LV_PART_ITEMS);
    lv_obj_set_style_text_color(m, lv_color_white(), LV_PART_ITEMS);
    lv_obj_set_style_bg_color(m, lv_color_hex(0x5d6d7e), LV_PART_ITEMS);
    lv_obj_set_style_bg_color(m, lv_color_hex(0x85929e), LV_PART_ITEMS | LV_STATE_PRESSED);
    lv_obj_set_style_bg_color(m, lv_color_hex(0x1c2833), LV_PART_ITEMS | LV_STATE_CHECKED);
    lv_obj_set_style_bg_color(m, lv_color_hex(0xe67e22), LV_PART_ITEMS | LV_STATE_DISABLED);
    lv_obj_set_style_bg_color(m, lv_color_hex(0xc0392b), LV_PART_ITEMS | LV_STATE_CHECKED | LV_STATE_DISABLED);
    lv_obj_add_event_cb(m, board_cb, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(m, board_cb, LV_EVENT_LONG_PRESSED, NULL);
    lv_obj_add_event_cb(m, board_cb, LV_EVENT_SHORT_CLICKED, NULL);
    lv_obj_clear_flag(m, LV_OBJ_FLAG_SCROLL_CHAIN);

    new_game(st);
}

TB_APP(31, mines, "Minesweeper", 0x7f8c8d, sizeof(struct mines), build, NULL);
