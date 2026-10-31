/* Tic-tac-toe: you are X, the CPU (full minimax, random among equally good moves) is O.
 * Who starts alternates every game. Board is a 3x3 btnmatrix; taken cells are disabled. */
#include "toolbox.h"

void lv_btnmatrix_set_btn_ctrl(lv_obj_t *obj, uint16_t btn_id, uint16_t ctrl);
void lv_btnmatrix_clear_btn_ctrl_all(lv_obj_t *obj, uint16_t ctrl);
#define CTRL_DISABLED 0x20
#define CTRL_CHECKED 0x80

#define CELL 34
#define GAP 4
#define BOARD (3 * CELL + 2 * GAP)   /* 110 */

enum { NONE, HUMAN, CPU, DRAW };

struct ttt {
    lv_obj_t *board, *status;
    const char *map[12];
    int8_t b[9];
    bool over, cpu_starts;
};

static const uint8_t LINES[8][3] = {
    {0, 1, 2}, {3, 4, 5}, {6, 7, 8}, {0, 3, 6}, {1, 4, 7}, {2, 5, 8}, {0, 4, 8}, {2, 4, 6}};

static int winner(const int8_t *b)
{
    for (int i = 0; i < 8; i++) {
        int v = b[LINES[i][0]];
        if (v && v == b[LINES[i][1]] && v == b[LINES[i][2]]) return v;
    }
    for (int i = 0; i < 9; i++) if (!b[i]) return NONE;
    return DRAW;
}

/* Score from the CPU's view; quicker wins and slower losses score better. Depth <= 9. */
static int minimax(int8_t *b, int who, int depth)
{
    int w = winner(b);
    if (w == CPU) return 10 - depth;
    if (w == HUMAN) return depth - 10;
    if (w == DRAW) return 0;
    int best = who == CPU ? -100 : 100;
    for (int i = 0; i < 9; i++) {
        if (b[i]) continue;
        b[i] = who;
        int s = minimax(b, who == CPU ? HUMAN : CPU, depth + 1);
        b[i] = NONE;
        if (who == CPU ? s > best : s < best) best = s;
    }
    return best;
}

static int cpu_pick(struct ttt *st)
{
    int empty = 0;
    for (int i = 0; i < 9; i++) if (!st->b[i]) empty++;
    if (empty == 9) {                        /* skip the 9! search: any corner or the centre */
        static const uint8_t opening[5] = {0, 2, 4, 6, 8};
        return opening[tb_random() % 5];
    }
    int best = -1000, pick = -1, ties = 0;
    for (int i = 0; i < 9; i++) {
        if (st->b[i]) continue;
        st->b[i] = CPU;
        int s = minimax(st->b, HUMAN, 1);
        st->b[i] = NONE;
        if (s > best) { best = s; pick = i; ties = 1; }
        else if (s == best && tb_random() % ++ties == 0) pick = i;
    }
    return pick;
}

static void place(struct ttt *st, int i, int who)
{
    st->b[i] = who;
    st->map[i + i / 3] = who == HUMAN ? "X" : "O";
    lv_btnmatrix_set_btn_ctrl(st->board, i, who == HUMAN ? CTRL_DISABLED | CTRL_CHECKED : CTRL_DISABLED);
}

/* Returns true if the game ended. */
static bool check_end(struct ttt *st)
{
    int w = winner(st->b);
    if (w == NONE) { lv_label_set_text(st->status, "Your turn (X)"); return false; }
    st->over = true;
    lv_label_set_text(st->status, w == HUMAN ? "You win!" : w == CPU ? "CPU wins" : "Draw");
    return true;
}

static void cell_cb(lv_event_t *e)
{
    struct ttt *st = tb_state();
    if (!st || st->over) return;
    uint16_t id = lv_btnmatrix_get_selected_btn(lv_event_get_target(e));
    if (id >= 9 || st->b[id]) return;
    place(st, id, HUMAN);
    if (check_end(st)) return;
    int c = cpu_pick(st);
    if (c >= 0) place(st, c, CPU);
    check_end(st);
}

static void new_game(struct ttt *st)
{
    for (int i = 0; i < 9; i++) { st->b[i] = NONE; st->map[i + i / 3] = " "; }
    st->over = false;
    lv_btnmatrix_clear_btn_ctrl_all(st->board, CTRL_DISABLED | CTRL_CHECKED);   /* redraws texts too */
    if (st->cpu_starts) place(st, cpu_pick(st), CPU);
    st->cpu_starts = !st->cpu_starts;
    check_end(st);
}

static void new_game_cb(lv_event_t *e)
{
    (void)e;
    struct ttt *st = tb_state();
    if (st) new_game(st);
}

static void back_cb(lv_event_t *e) { (void)e; tb_back_to_launcher(); }

static void build(lv_obj_t *root, void *state)
{
    struct ttt *st = state;
    lv_obj_t *back = tb_button(root, "<", 0x3a4a5a, 24, 20, back_cb);
    lv_obj_set_pos(back, TB_MARGIN, TB_MARGIN);
    lv_obj_t *again = tb_button(root, "New", 0x8e44ad, 38, 20, new_game_cb);
    lv_obj_set_pos(again, 30, TB_MARGIN);

    for (int i = 0, k = 0; i < 3; i++) {
        st->map[k++] = " "; st->map[k++] = " "; st->map[k++] = " ";
        st->map[k++] = i < 2 ? "\n" : "";
    }
    lv_obj_t *m = lv_btnmatrix_create(root);
    st->board = m;
    lv_btnmatrix_set_map(m, st->map);
    tb_style_box(m, 0x102030, 0);
    yp3_style_num(m, LV_STYLE_PAD_ROW, GAP, LV_PART_MAIN);
    yp3_style_num(m, LV_STYLE_PAD_COLUMN, GAP, LV_PART_MAIN);
    lv_obj_set_size(m, BOARD, BOARD);
    lv_obj_set_pos(m, (TB_W - BOARD) / 2, TB_HEADER_H + 2);
    lv_obj_set_style_bg_opa(m, LV_OPA_COVER, LV_PART_ITEMS);
    lv_obj_set_style_radius(m, 6, LV_PART_ITEMS);
    lv_obj_set_style_text_color(m, lv_color_white(), LV_PART_ITEMS);
    lv_obj_set_style_bg_color(m, lv_color_hex(0x2c3e50), LV_PART_ITEMS);
    lv_obj_set_style_bg_color(m, lv_color_hex(0x4a6580), LV_PART_ITEMS | LV_STATE_PRESSED);
    lv_obj_set_style_bg_color(m, lv_color_hex(0xc0392b), LV_PART_ITEMS | LV_STATE_DISABLED);     /* O */
    lv_obj_set_style_bg_color(m, lv_color_hex(0x2a7de1), LV_PART_ITEMS | LV_STATE_DISABLED | LV_STATE_CHECKED);   /* X */
    lv_obj_add_event_cb(m, cell_cb, LV_EVENT_VALUE_CHANGED, NULL);

    st->status = lv_label_create(root);
    lv_obj_align(st->status, LV_ALIGN_TOP_MID, 0, TB_HEADER_H + 2 + BOARD + 6);   /* stays centred as the text changes */

    new_game(st);
}

TB_APP(32, tictactoe, "Tic-tac-toe", 0x8e44ad, sizeof(struct ttt), build, NULL);
