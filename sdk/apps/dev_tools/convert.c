/* Unit converter: length, weight, temperature, volume, speed.
 * Header button cycles the category, the two unit buttons cycle the from/to unit (tap), the keypad
 * types the value ("+/-" sign, "<>" swaps the units). Linear units use a factor to a base unit
 * (m, g, L, m/s); temperature goes through Celsius. Volume units are US customary. */
#include "toolbox.h"

struct unit { const char *name; double f; };              /* f = size of one unit in the base unit */
struct cat { const char *name; const struct unit *u; uint8_t n, def_from, def_to; bool temp; };

static const struct unit length_u[] = {
    { "mm", 0.001 }, { "cm", 0.01 }, { "m", 1 }, { "km", 1000 },
    { "in", 0.0254 }, { "ft", 0.3048 }, { "yd", 0.9144 }, { "mi", 1609.344 },
};
static const struct unit weight_u[] = {
    { "mg", 0.001 }, { "g", 1 }, { "kg", 1000 }, { "t", 1000000 },
    { "oz", 28.349523125 }, { "lb", 453.59237 }, { "st", 6350.29318 },
};
static const struct unit temp_u[] = { { "C", 0 }, { "F", 0 }, { "K", 0 } };
static const struct unit volume_u[] = {
    { "ml", 0.001 }, { "L", 1 }, { "m3", 1000 }, { "tsp", 0.00492892159375 }, { "tbsp", 0.01478676478125 },
    { "floz", 0.0295735295625 }, { "cup", 0.2365882365 }, { "pt", 0.473176473 }, { "qt", 0.946352946 },
    { "gal", 3.785411784 },
};
static const struct unit speed_u[] = {
    { "m/s", 1 }, { "km/h", 1 / 3.6 }, { "mph", 0.44704 }, { "kn", 1852.0 / 3600.0 }, { "ft/s", 0.3048 },
};

#define N(a) (uint8_t)(sizeof(a) / sizeof((a)[0]))
static const struct cat cats[] = {
    { "Length", length_u, N(length_u), 2, 5, false },   /* m -> ft */
    { "Weight", weight_u, N(weight_u), 2, 5, false },   /* kg -> lb */
    { "Temp",   temp_u,   N(temp_u),   0, 1, true },    /* C -> F */
    { "Volume", volume_u, N(volume_u), 1, 9, false },   /* L -> gal */
    { "Speed",  speed_u,  N(speed_u),  1, 2, false },   /* km/h -> mph */
};

struct conv {
    lv_obj_t *cat_label, *from_label, *to_label, *in_label, *out_label;
    char entry[12];            /* typed value, optional leading '-', "" = 0 */
    uint8_t cat, from, to;
};

static double parse_num(const char *s)
{
    bool neg = *s == '-';
    if (neg) s++;
    double v = 0, scale = 0;
    for (; *s; s++) {
        if (*s == '.') { scale = 1; continue; }
        v = v * 10 + (*s - '0');
        if (scale) scale *= 10;
    }
    if (scale) v /= scale;
    return neg ? -v : v;
}

static char *put_digits(char *p, long long v)
{
    char tmp[20]; int n = 0;
    do { tmp[n++] = '0' + v % 10; v /= 10; } while (v);
    while (n) *p++ = tmp[--n];
    return p;
}

/* Fixed point with `dec` decimals (rounded, trailing zeros trimmed). v >= 0, v < 1e12. */
static char *put_fixed(char *p, double v, int dec)
{
    long long mul = 1;
    for (int i = 0; i < dec; i++) mul *= 10;
    long long scaled = (long long)(v * (double)mul + 0.5);
    p = put_digits(p, scaled / mul);
    long long fp = scaled % mul;
    if (fp) {
        char frac[8];
        for (int i = dec - 1; i >= 0; i--) { frac[i] = '0' + fp % 10; fp /= 10; }
        int last = dec - 1;
        while (frac[last] == '0') last--;
        *p++ = '.';
        for (int i = 0; i <= last; i++) *p++ = frac[i];
    }
    return p;
}

/* About 7 significant digits in at most ~9 characters; scientific outside 1e-4 .. 1e8. */
static void format_num(double v, char *out)
{
    char *p = out;
    if (v != v || v > 1e30 || v < -1e30) { const char *e = "Overflow"; while ((*p++ = *e++)); return; }
    if (v < 0) { *p++ = '-'; v = -v; }
    if (v != 0 && (v < 0.0001 || v >= 100000000.0)) {
        int ex = 0;
        while (v >= 10) { v /= 10; ex++; }
        while (v < 1) { v *= 10; ex--; }
        if (v >= 9.99995) { v /= 10; ex++; }              /* would round up to 10.0000 */
        p = put_fixed(p, v, 4);
        *p++ = 'e';
        if (ex < 0) { *p++ = '-'; ex = -ex; }
        p = put_digits(p, ex);
    } else {
        int ip_digits = 1;
        for (double t = 10; v >= t && ip_digits < 9; t *= 10) ip_digits++;
        int dec = 7 - ip_digits;
        if (dec < 0) dec = 0;
        if (dec > 6) dec = 6;
        p = put_fixed(p, v, dec);
    }
    *p = 0;
}

static double to_celsius(uint8_t u, double v) { return u == 1 ? (v - 32) * 5 / 9 : u == 2 ? v - 273.15 : v; }
static double from_celsius(uint8_t u, double c) { return u == 1 ? c * 9 / 5 + 32 : u == 2 ? c + 273.15 : c; }

static void refresh(struct conv *st)
{
    const struct cat *c = &cats[st->cat];
    char buf[24];
    lv_label_set_text(st->cat_label, c->name);
    lv_label_set_text(st->from_label, c->u[st->from].name);
    lv_label_set_text(st->to_label, c->u[st->to].name);
    lv_label_set_text(st->in_label, st->entry[0] ? st->entry : "0");

    double v = parse_num(st->entry), r;
    if (c->temp) r = from_celsius(st->to, to_celsius(st->from, v));
    else r = v * c->u[st->from].f / c->u[st->to].f;
    format_num(r, buf);
    lv_label_set_text(st->out_label, buf);
}

static void cat_cb(lv_event_t *e)
{
    struct conv *st = tb_state();
    (void)e;
    if (!st) return;
    st->cat = (st->cat + 1) % N(cats);
    st->from = cats[st->cat].def_from;
    st->to = cats[st->cat].def_to;
    refresh(st);
}

static void unit_cb(lv_event_t *e)
{
    struct conv *st = tb_state();
    if (!st) return;
    uint8_t n = cats[st->cat].n;
    if (lv_event_get_user_data(e)) st->to = (st->to + 1) % n;
    else st->from = (st->from + 1) % n;
    refresh(st);
}

static void key_cb(lv_event_t *e)
{
    struct conv *st = tb_state();
    lv_obj_t *m = lv_event_get_target(e);
    uint16_t id = lv_btnmatrix_get_selected_btn(m);
    if (!st || id == LV_BTNMATRIX_BTN_NONE) return;
    char k = lv_btnmatrix_get_btn_text(m, id)[0];
    size_t n = tb_strlen(st->entry);
    bool neg = st->entry[0] == '-';
    size_t digits = n - neg;                               /* characters after the sign */

    if (k >= '0' && k <= '9') {
        if (digits == 1 && st->entry[neg] == '0') { n--; digits = 0; }   /* replace a lone 0 */
        if (digits < 9) { st->entry[n] = k; st->entry[n + 1] = 0; }
    } else if (k == '.') {
        for (size_t i = 0; i < n; i++) if (st->entry[i] == '.') return;
        if (digits >= 9) return;
        if (!digits) st->entry[n++] = '0';
        st->entry[n] = '.'; st->entry[n + 1] = 0;
    } else if (k == 'D') {                                 /* Del */
        if (n) st->entry[n - 1] = 0;
        if (st->entry[0] == '-' && !st->entry[1]) st->entry[0] = 0;
    } else if (k == 'C') {
        st->entry[0] = 0;
    } else if (k == '+') {                                 /* +/- */
        if (neg) {
            for (size_t i = 0; i < n; i++) st->entry[i] = st->entry[i + 1];
        } else {
            if (!n) { st->entry[0] = '0'; st->entry[1] = 0; n = 1; }
            for (size_t i = n + 1; i > 0; i--) st->entry[i] = st->entry[i - 1];
            st->entry[0] = '-';
        }
    } else if (k == '<') {                                 /* <> swap units */
        uint8_t t = st->from; st->from = st->to; st->to = t;
    }
    refresh(st);
}

static const char *const keys_map[] = {
    "7", "8", "9", "Del", "\n",
    "4", "5", "6", "C", "\n",
    "1", "2", "3", "+/-", "\n",
    "0", ".", "<>", ""
};

static void back_cb(lv_event_t *e) { (void)e; tb_back_to_launcher(); }

static lv_obj_t *value_row(lv_obj_t *root, lv_coord_t y, lv_obj_t **unit_label, lv_obj_t **value_label, uintptr_t to)
{
    lv_obj_t *b = tb_button(root, "", to ? 0x16a085 : 0x2a7de1, 44, 22, NULL);
    lv_obj_set_pos(b, TB_MARGIN, y);
    lv_obj_add_event_cb(b, unit_cb, LV_EVENT_CLICKED, (void *)to);
    *unit_label = lv_obj_get_child(b, 0);
    lv_obj_t *box = lv_obj_create(root);
    tb_style_box(box, 0x0b1520, 4);
    lv_obj_set_size(box, TB_W - 48 - TB_MARGIN, 22);
    lv_obj_set_pos(box, 48, y);
    *value_label = lv_label_create(box);
    if (to) lv_obj_set_style_text_color(*value_label, lv_color_hex(0x7fe0ff), LV_PART_MAIN);
    lv_obj_align(*value_label, LV_ALIGN_RIGHT_MID, -3, 0);
    return box;
}

static void build(lv_obj_t *root, void *state)
{
    struct conv *st = state;
    lv_obj_t *back = tb_button(root, "<", 0x3a4a5a, 24, 20, back_cb);
    lv_obj_set_pos(back, TB_MARGIN, TB_MARGIN);
    lv_obj_t *cat = tb_button(root, "", 0x8e44ad, 70, 20, cat_cb);         /* x 30..100 */
    lv_obj_set_pos(cat, 30, TB_MARGIN);
    st->cat_label = lv_obj_get_child(cat, 0);

    value_row(root, 25, &st->from_label, &st->in_label, 0);               /* y 25..47 */
    value_row(root, 50, &st->to_label, &st->out_label, 1);                /* y 50..72 */

    lv_obj_t *keys = lv_btnmatrix_create(root);                           /* y 76..158 */
    lv_btnmatrix_set_map(keys, (const char **)keys_map);
    lv_obj_set_size(keys, TB_W - 2 * TB_MARGIN, TB_H - 76 - TB_MARGIN);
    lv_obj_set_pos(keys, TB_MARGIN, 76);
    tb_style_keypad(keys);
    lv_obj_add_event_cb(keys, key_cb, LV_EVENT_VALUE_CHANGED, NULL);

    st->from = cats[0].def_from;
    st->to = cats[0].def_to;
    refresh(st);
}

TB_APP(42, convert, "Converter", 0x2980b9, sizeof(struct conv), build, NULL);
