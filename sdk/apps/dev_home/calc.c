/* Calculator: + - x /, decimals, backspace; doubles with 6 decimal places of output. */
#include "toolbox.h"

struct calc {
    lv_obj_t *display;
    char entry[16];              /* number being typed, "" when none */
    char op;                     /* pending operator or 0 */
    bool have_acc, error;
    double acc;
};

static double parse_num(const char *s)
{
    double v = 0, scale = 0;
    for (; *s; s++) {
        if (*s == '.') { scale = 1; continue; }
        v = v * 10 + (*s - '0');
        if (scale) scale *= 10;
    }
    return scale ? v / scale : v;
}

static void format_num(double v, char *out)
{
    char *p = out;
    if (v != v || v > 1e15 || v < -1e15) { const char *e = "Overflow"; while ((*p++ = *e++)); return; }
    if (v < 0) { *p++ = '-'; v = -v; }
    long long scaled = (long long)(v * 1000000.0 + 0.5);   /* 6 decimals, rounded */
    long long ip = scaled / 1000000, fp = scaled % 1000000;
    char tmp[20]; int n = 0;
    do { tmp[n++] = '0' + ip % 10; ip /= 10; } while (ip);
    while (n) *p++ = tmp[--n];
    if (fp) {
        *p++ = '.';
        char frac[6];
        for (int i = 5; i >= 0; i--) { frac[i] = '0' + fp % 10; fp /= 10; }
        int last = 5;
        while (frac[last] == '0') last--;
        for (int i = 0; i <= last; i++) *p++ = frac[i];
    }
    *p = 0;
}

static double apply(struct calc *st, double a, char op, double b)
{
    switch (op) {
    case '+': return a + b;
    case '-': return a - b;
    case 'x': return a * b;
    case '/': if (b == 0) { st->error = true; return 0; } return a / b;
    }
    return b;
}

static void refresh(struct calc *st)
{
    char buf[32];
    if (st->error) { lv_label_set_text(st->display, "Error"); return; }
    if (st->entry[0]) { lv_label_set_text(st->display, st->entry); return; }
    format_num(st->have_acc ? st->acc : 0, buf);
    if (st->op) { size_t n = tb_strlen(buf); buf[n] = ' '; buf[n + 1] = st->op; buf[n + 2] = 0; }
    lv_label_set_text(st->display, buf);
}

static void key_cb(lv_event_t *e)
{
    struct calc *st = tb_state();
    lv_obj_t *m = lv_event_get_target(e);
    uint16_t id = lv_btnmatrix_get_selected_btn(m);
    if (!st || id == LV_BTNMATRIX_BTN_NONE) return;
    char k = lv_btnmatrix_get_btn_text(m, id)[0];
    size_t n = tb_strlen(st->entry);

    if (k == 'C') {
        st->entry[0] = 0; st->op = 0; st->have_acc = false; st->error = false; st->acc = 0;
    } else if (st->error) {
        return;                                  /* only C clears an error */
    } else if (k >= '0' && k <= '9') {
        if (!st->op && st->have_acc && !n) st->have_acc = false;   /* typing after '=' starts over */
        if (n == 1 && st->entry[0] == '0') n = 0;
        if (n < 12) { st->entry[n] = k; st->entry[n + 1] = 0; }
    } else if (k == '.') {
        for (size_t i = 0; i < n; i++) if (st->entry[i] == '.') return;
        if (!n) { st->entry[0] = '0'; n = 1; }
        st->entry[n] = '.'; st->entry[n + 1] = 0;
    } else if (k == '<') {
        if (n) st->entry[n - 1] = 0;
    } else if (k == '=') {
        if (st->op && n) {
            st->acc = apply(st, st->acc, st->op, parse_num(st->entry));
            st->op = 0; st->entry[0] = 0; st->have_acc = true;
        }
    } else {                                     /* + - x / */
        if (n) {
            double v = parse_num(st->entry);
            st->acc = (st->have_acc && st->op) ? apply(st, st->acc, st->op, v) : v;
            st->have_acc = true; st->entry[0] = 0;
        } else if (!st->have_acc) {
            st->acc = 0; st->have_acc = true;
        }
        st->op = k;
    }
    refresh(st);
}

static const char *const keys_map[] = {
    "7", "8", "9", "/", "\n",
    "4", "5", "6", "x", "\n",
    "1", "2", "3", "-", "\n",
    "0", ".", "=", "+", "\n",
    "C", "<", ""
};

static void build(lv_obj_t *root, void *state)
{
    struct calc *st = state;
    tb_header(root, "Calc");

    lv_obj_t *box = lv_obj_create(root);                  /* display: y 24..50 */
    tb_style_box(box, 0x0b1520, 4);
    lv_obj_set_size(box, TB_W - 2 * TB_MARGIN, 26);
    lv_obj_set_pos(box, TB_MARGIN, TB_HEADER_H);
    st->display = lv_label_create(box);
    lv_obj_align(st->display, LV_ALIGN_RIGHT_MID, -4, 0);

    lv_obj_t *keys = lv_btnmatrix_create(root);           /* keypad: y 53..158, five rows */
    lv_btnmatrix_set_map(keys, (const char **)keys_map);
    lv_obj_set_size(keys, TB_W - 2 * TB_MARGIN, TB_H - (TB_HEADER_H + 29) - TB_MARGIN);
    lv_obj_set_pos(keys, TB_MARGIN, TB_HEADER_H + 29);
    tb_style_keypad(keys);
    lv_obj_add_event_cb(keys, key_cb, LV_EVENT_VALUE_CHANGED, NULL);
    refresh(st);
}

TB_APP(10, calc, "Calculator", 0x2a7de1, sizeof(struct calc), build, NULL);
