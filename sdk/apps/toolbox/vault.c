/* Vault: offline 2FA (TOTP) codes and passwords from an encrypted 0:/vault.bin.
 *
 * The vault is created on a PC with tools/vault.py (format: vault_format.h). The device only
 * reads the card. Flow: passphrase keypad -> PBKDF2 spread over lv_timer ticks ("Unlocking NN%")
 * -> MAC check, decrypt -> entry list (5 rows per page) -> detail: live TOTP code with a seconds
 * bar, or username + hidden password (tap to show).
 * Locking (Lock button, 60 s without touches, leaving the app) wipes the plaintext, the key
 * material, the passphrase and the text of every label that showed a secret, with volatile
 * writes, before freeing. Keys only exist between the end of PBKDF2 and the decryption.
 * Time comes from vault_time.c (firmware clock, local time, minus the vault's UTC offset). */
#include "toolbox.h"
#include "vault_crypto.h"
#include "vault_format.h"
#include "vault_time.h"

#define ROWS 5
#define ROW_H 22
#define LIST_Y TB_HEADER_H
#define LIST_H (ROWS * ROW_H)
#define NAME_W 92
#define MAX_ENTRIES 128
#define MAX_PASS 32
#define IDLE_MS 60000u
#define TICK_MS 20
#define BAR_W 120
#define TEXT_CAP 320
#define BG 0x102030
#define PANEL 0x0b1520
#define PATH "0:/vault.bin"

enum { P_ENTRY, P_KDF, P_LIST, P_DETAIL };
enum { K_LOWER, K_UPPER, K_SYMBOL };

typedef struct { lv_coord_t x1, y1, x2, y2; } va_area_t;   /* lv_area_t */
void lv_obj_get_coords(const lv_obj_t *obj, va_area_t *coords);
uint16_t lv_font_get_glyph_width(const lv_font_t *font, uint32_t letter, uint32_t letter_next);
#define VA_LABEL_LONG_DOT 1
#define VA_LABEL_LONG_CLIP 4
#define VA_TEXT_ALIGN_CENTER 2
#define VA_TEXT_ALIGN_RIGHT 3

struct vault {
    /* lock view */
    lv_obj_t *lock_view, *status, *keys;
    /* list view */
    lv_obj_t *list_view, *names, *kinds, *pageinfo;
    /* detail view */
    lv_obj_t *detail_view, *d_title, *d_body, *d_code, *d_secs, *d_bar, *d_fill, *d_text;
    lv_timer_t *timer;
    lv_timer_t *map_timer;          /* one-shot: keypad layout switch outside the keypad's own event */

    uint8_t phase, kmode, pass_len;
    bool revealed, have_code;
    char pass[MAX_PASS + 1];
    uint8_t *file;                  /* vault file, decrypted in place; NULL when locked */
    uint32_t file_size, pt_len, kdf_total, chunk;
    uint32_t last_touch, last_draw, last_counter;
    int16_t utc_offset;
    uint16_t count, page, sel;
    uint16_t off[MAX_ENTRIES];      /* record offsets in the plaintext */

    union {                         /* crypto scratch, wiped on every lock */
        struct vc_pbkdf2 kdf;
        struct { struct vc_hmac256 h; struct vc_chacha cc; } open;
        struct vc_hmac1 h1;
    } w;
    uint8_t master[32], enc[32], mac[32], tmp[32];
    char text[TEXT_CAP];
};

/* ------------------------------------------------------------------ keypad maps (flash) */

static const char *const map_lower[] = {
    "a", "b", "c", "d", "e", "f", "g", "\n",
    "h", "i", "j", "k", "l", "m", "n", "\n",
    "o", "p", "q", "r", "s", "t", "\n",
    "u", "v", "w", "x", "y", "z", "\n",
    "AB", "1#", "<", "OK", ""
};
static const char *const map_upper[] = {
    "A", "B", "C", "D", "E", "F", "G", "\n",
    "H", "I", "J", "K", "L", "M", "N", "\n",
    "O", "P", "Q", "R", "S", "T", "\n",
    "U", "V", "W", "X", "Y", "Z", "\n",
    "ab", "1#", "<", "OK", ""
};
static const char *const map_symbol[] = {   /* same button count: set_map never reallocates */
    "1", "2", "3", "4", "5", "6", "7", "\n",
    "8", "9", "0", ".", "-", "_", "@", "\n",
    "!", "#", "$", "%", "&", "*", "\n",
    "+", "=", "?", "/", ":", ",", "\n",
    "ab", "AB", "<", "OK", ""
};

/* ------------------------------------------------------------------ helpers */

static size_t cat(char *dst, size_t at, size_t cap, const char *s)
{
    while (*s && at + 1 < cap) dst[at++] = *s++;
    dst[at] = 0;
    return at;
}

/* Vault strings are UTF-8; labels show ASCII only: '?' per non-ASCII character. */
static char ascii_at(struct vf_str s, uint32_t i, bool *skip)
{
    uint8_t b = s.p[i];
    *skip = b >= 0x80 && b < 0xC0;                    /* UTF-8 continuation byte */
    return b >= 0x80 ? '?' : (b < 0x20 || b == 0x7F) ? ' ' : (char)b;
}

static int glyph_w(char c) { return lv_font_get_glyph_width(&lv_font_montserrat_16, (uint8_t)c, 0); }

/* Append s as ASCII, at most max_chars characters; when maxw > 0 also cut with ".." so the
 * result is at most maxw pixels of montserrat_16 (keeps list rows on one line). */
static size_t cat_str(char *dst, size_t at, size_t cap, struct vf_str s, size_t max_chars, int maxw)
{
    bool skip;
    int total = 0, w = 0, dots = 2 * glyph_w('.');
    size_t chars = 0;
    if (maxw > 0)
        for (uint32_t i = 0; i < s.n; i++) { char c = ascii_at(s, i, &skip); if (!skip) total += glyph_w(c); }
    for (uint32_t i = 0; i < s.n && at + 3 < cap; i++) {
        char c = ascii_at(s, i, &skip);
        if (skip) continue;
        if (maxw > 0 && total > maxw) {
            w += glyph_w(c);
            if (w + dots > maxw) return cat(dst, at, cap, "..");
        }
        if (++chars > max_chars) return cat(dst, at, cap, "..");
        dst[at++] = c;
        dst[at] = 0;
    }
    return at;
}

/* Wipe the label's own text buffer, then set the new text (old buffers are freed unwiped by LVGL). */
static void set_secret(lv_obj_t *label, const char *text)
{
    char *old = lv_label_get_text(label);
    if (old) vc_wipe(old, tb_strlen(old));
    lv_label_set_text(label, text);
}

static void touch(struct vault *st) { st->last_touch = lv_tick_get(); }

static void show(lv_obj_t *o, bool on)
{
    if (on) lv_obj_clear_flag(o, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
}

static void show_view(struct vault *st, uint8_t phase)
{
    st->phase = phase;
    show(st->lock_view, phase == P_ENTRY || phase == P_KDF);
    show(st->list_view, phase == P_LIST);
    show(st->detail_view, phase == P_DETAIL);
}

static void show_stars(struct vault *st)
{
    char s[MAX_PASS + 1];
    uint8_t n = st->pass_len;
    for (uint8_t i = 0; i < n; i++) s[i] = '*';
    s[n] = 0;
    lv_label_set_text(st->status, n ? s : "Passphrase");
    lv_obj_set_style_text_color(st->status, lv_color_hex(n ? 0xffffff : 0x9fb3c8), LV_PART_MAIN);
}

static void status_msg(struct vault *st, const char *msg, uint32_t color)
{
    lv_label_set_text(st->status, msg);
    lv_obj_set_style_text_color(st->status, lv_color_hex(color), LV_PART_MAIN);
}

/* ------------------------------------------------------------------ lock / wipe */

static void wipe_all(struct vault *st)
{
    if (st->file) {
        vc_wipe(st->file, st->file_size);
        lv_mem_free(st->file);
        st->file = NULL;
    }
    vc_wipe(&st->w, sizeof(st->w));
    vc_wipe(st->master, sizeof(st->master));
    vc_wipe(st->enc, sizeof(st->enc));
    vc_wipe(st->mac, sizeof(st->mac));
    vc_wipe(st->tmp, sizeof(st->tmp));
    vc_wipe(st->pass, sizeof(st->pass));
    vc_wipe(st->text, sizeof(st->text));
    vc_wipe(st->off, sizeof(st->off));
    st->pass_len = 0;
    st->file_size = st->pt_len = st->count = st->page = st->sel = 0;
    st->revealed = st->have_code = false;
    if (st->names) {
        set_secret(st->names, "");
        set_secret(st->kinds, "");
        set_secret(st->d_title, "");
        set_secret(st->d_code, "");
        set_secret(st->d_text, "");
    }
}

static void lock(struct vault *st, const char *why)
{
    wipe_all(st);
    show_view(st, P_ENTRY);
    if (why) status_msg(st, why, 0x9fb3c8);
    else show_stars(st);
}

/* ------------------------------------------------------------------ list */

static bool entry_at(struct vault *st, uint16_t i, struct vf_entry *e)
{
    uint32_t pos = st->off[i];
    return i < st->count && vf_next(st->file + VF_HDR, st->pt_len, &pos, e);
}

static void list_refresh(struct vault *st)
{
    size_t nk = 0, kk = 0;
    char *names = st->text, *kinds = st->text + 260;   /* 5 x ~45 names, 5 x 4 kinds */
    struct vf_entry e;
    names[0] = kinds[0] = 0;
    for (uint16_t r = 0; r < ROWS; r++) {
        uint16_t i = st->page * ROWS + r;
        if (!entry_at(st, i, &e)) break;
        if (r) { names[nk++] = '\n'; kinds[kk++] = '\n'; }
        nk = cat_str(names, nk, 255, e.label, 40, NAME_W - 4);
        kk = cat(kinds, kk, 50, e.type == VF_TOTP ? "2FA" : "PW");
    }
    set_secret(st->names, st->count ? names : "(empty vault)");
    set_secret(st->kinds, kinds);
    vc_wipe(st->text, sizeof(st->text));
    uint16_t pages = st->count ? (st->count + ROWS - 1) / ROWS : 1;
    lv_label_set_text_fmt(st->pageinfo, "%d/%d", (int)st->page + 1, (int)pages);
}

/* ------------------------------------------------------------------ detail */

static void draw_totp(struct vault *st, bool force)
{
    struct vf_entry e;
    uint32_t now;
    st->last_draw = lv_tick_get();
    if (!entry_at(st, st->sel, &e) || e.type != VF_TOTP) return;
    if (e.algo != 1) {
        show(st->d_code, false); show(st->d_bar, false); show(st->d_secs, false);
        lv_label_set_text(st->d_text, "Only SHA1\nis supported");
        return;
    }
    if (!vault_unix_time(st->utc_offset, &now)) {
        show(st->d_code, false); show(st->d_bar, false); show(st->d_secs, false);
        lv_label_set_text(st->d_text, "No clock\nSet the date\nand time");
        st->have_code = false;
        return;
    }
    uint32_t counter = now / e.period, left = e.period - now % e.period;
    if (force || !st->have_code || counter != st->last_counter) {
        uint32_t code = vc_totp(&st->w.h1, e.secret.p, e.secret.n, counter, e.digits);
        char s[12];
        for (int i = e.digits - 1; i >= 0; i--) { s[i] = (char)('0' + code % 10); code /= 10; }
        s[e.digits] = 0;
        set_secret(st->d_code, s);
        vc_wipe(s, sizeof(s));
        st->last_counter = counter;
        st->have_code = true;
        show(st->d_code, true); show(st->d_bar, true); show(st->d_secs, true);
    }
    uint8_t c[5];                                  /* player clock, to compare with a phone */
    if (vault_local_clock(c))
        lv_label_set_text_fmt(st->d_text, "%02d.%02d %02d:%02d:%02d", c[0], c[1], c[2], c[3], c[4]);
    lv_label_set_text_fmt(st->d_secs, "%d", (int)left);
    lv_obj_set_width(st->d_fill, (lv_coord_t)(left * BAR_W / e.period));
    lv_obj_set_style_bg_color(st->d_fill, lv_color_hex(left <= 5 ? 0xe74c3c : 0x27ae60), LV_PART_MAIN);
}

static void draw_password(struct vault *st)
{
    struct vf_entry e;
    size_t k = 0;
    if (!entry_at(st, st->sel, &e)) return;
    char *t = st->text;
    k = cat(t, k, TEXT_CAP, "User:\n");
    k = cat_str(t, k, TEXT_CAP, e.user, 80, 0);
    k = cat(t, k, TEXT_CAP, "\nPassword:\n");
    if (st->revealed) k = cat_str(t, k, TEXT_CAP, e.pass, 80, 0);
    else k = cat(t, k, TEXT_CAP, "******** (tap)");
    if (e.note.n) {
        k = cat(t, k, TEXT_CAP, "\nNote:\n");
        k = cat_str(t, k, TEXT_CAP, e.note, 80, 0);
    }
    set_secret(st->d_text, t);
    vc_wipe(st->text, sizeof(st->text));
}

static void open_detail(struct vault *st, uint16_t i)
{
    struct vf_entry e;
    char title[48];
    st->sel = i;
    if (!entry_at(st, i, &e)) return;
    title[0] = 0;
    cat_str(title, 0, sizeof(title), e.label, 40, 0);
    set_secret(st->d_title, title);
    vc_wipe(title, sizeof(title));
    st->revealed = st->have_code = false;
    set_secret(st->d_code, "");
    set_secret(st->d_text, "");
    show(st->d_code, false); show(st->d_bar, false); show(st->d_secs, false);
    show_view(st, P_DETAIL);
    if (e.type == VF_TOTP) {
        lv_obj_set_pos(st->d_text, 2, 8);
        draw_totp(st, true);
    } else {
        lv_obj_set_pos(st->d_text, 2, 2);
        draw_password(st);
    }
}

/* ------------------------------------------------------------------ unlock */

static uint32_t ld32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

/* Reads 0:/vault.bin into st->file. Returns an error message or NULL. */
static const char *load_file(struct vault *st)
{
    FIL *fil = lv_mem_alloc(sizeof(FIL));
    if (!fil) return "Low memory";
    memset(fil, 0, sizeof(FIL));
    const char *err = NULL;
    FRESULT fr = f_open(fil, PATH, FA_READ | FA_OPEN_EXISTING);
    if (fr != 0) {
        lv_mem_free(fil);
        return fr == 4 || fr == 5 ? "No vault.bin" : fr == 3 ? "No card" : "Card error";
    }
    uint64_t size = *(const uint64_t *)((const uint8_t *)fil + 0x10);   /* FIL.obj.objsize */
    if (size < VF_HDR + VF_MAC || size > VF_MAX_FILE) {
        err = size > VF_MAX_FILE ? "File too big" : "Bad file";
    } else {
        st->file = lv_mem_alloc((size_t)size);
        if (!st->file) {
            err = "Low memory";
        } else {
            UINT got = 0;
            st->file_size = (uint32_t)size;
            fr = f_read(fil, st->file, (UINT)size, &got);
            if (fr != 0 || got != size) err = "Read error";
        }
    }
    f_close(fil);
    lv_mem_free(fil);
    return err;
}

static void start_unlock(struct vault *st)
{
    uint32_t iterations = 0;
    const char *err = load_file(st);
    if (!err) {
        int r = vf_check_header(st->file, st->file_size, &iterations);
        if (r == VF_ERR_VERSION) err = "New version";
        else if (r == VF_ERR_SIZE) err = ld32(st->file + 40) > VF_MAX_CT ? "File too big" : "Bad file";
        else if (r) err = "Bad file";
    }
    if (err) {
        lock(st, err);
        return;
    }
    vc_pbkdf2_start(&st->w.kdf, (const uint8_t *)st->pass, st->pass_len, vf_salt(st->file), 16, iterations, 1);
    vc_wipe(st->pass, sizeof(st->pass));
    st->pass_len = 0;
    st->kdf_total = iterations;
    st->chunk = 200;
    st->phase = P_KDF;
    status_msg(st, "Unlocking..", 0xf1c40f);
}

static void finish_unlock(struct vault *st)
{
    vc_pbkdf2_finish(&st->w.kdf, st->master);
    vf_split_keys(&st->w.open.h, st->master, st->enc, st->mac);
    vc_wipe(st->master, sizeof(st->master));
    int r = vf_open(st->file, st->file_size, st->enc, st->mac, &st->w.open.h, &st->w.open.cc, st->tmp);
    vc_wipe(st->enc, sizeof(st->enc));
    vc_wipe(st->mac, sizeof(st->mac));
    vc_wipe(&st->w, sizeof(st->w));
    if (r != VF_OK) {
        lock(st, "Wrong pass");
        lv_obj_set_style_text_color(st->status, lv_color_hex(0xe74c3c), LV_PART_MAIN);
        return;
    }
    st->pt_len = vf_ct_len(st->file);
    st->count = 0;
    st->utc_offset = 0;
    uint32_t pos = 0;
    struct vf_entry e;
    while (vf_next(st->file + VF_HDR, st->pt_len, &pos, &e)) {
        if (e.type == VF_SETTINGS) st->utc_offset = e.utc_offset_min;
        else if (st->count < MAX_ENTRIES) st->off[st->count++] = (uint16_t)e.at;
    }
    vc_wipe(&e, sizeof(e));
    st->page = 0;
    touch(st);
    show_stars(st);
    show_view(st, P_LIST);
    list_refresh(st);
}

/* ------------------------------------------------------------------ timer */

static void tick_cb(lv_timer_t *t)
{
    struct vault *st = tb_state();   /* lv_timer_t layout is unverified: no user_data */
    (void)t;
    if (!st) return;
    if (st->phase == P_KDF) {
        uint32_t t0 = lv_tick_get();
        bool more = vc_pbkdf2_step(&st->w.kdf, st->chunk);
        uint32_t el = lv_tick_elaps(t0);
        if (el < 25 && st->chunk < 5000) st->chunk += st->chunk / 2;    /* aim for ~25-60 ms per tick */
        else if (el > 60 && st->chunk > 50) st->chunk /= 2;
        if (more) {
            uint32_t left = st->w.kdf.left, done = st->kdf_total - left;
            int pct = (int)(st->kdf_total > 100000 ? done / (st->kdf_total / 100) : done * 100 / st->kdf_total);
            lv_label_set_text_fmt(st->status, "Unlocking %d%%", pct);
        } else {
            finish_unlock(st);
        }
        touch(st);
        return;
    }
    bool sensitive = st->file || st->pass_len;
    if (sensitive && lv_tick_elaps(st->last_touch) > IDLE_MS) {
        lock(st, "Locked (idle)");
        return;
    }
    if (st->phase == P_DETAIL && lv_tick_elaps(st->last_draw) >= 250) {
        struct vf_entry e;
        if (entry_at(st, st->sel, &e) && e.type == VF_TOTP) draw_totp(st, false);
    }
}

/* ------------------------------------------------------------------ events */

static void map_switch_cb(lv_timer_t *t)
{
    struct vault *st = tb_state();
    lv_timer_del(t);
    if (!st) return;
    st->map_timer = NULL;
    lv_btnmatrix_set_map(st->keys, (const char **)(st->kmode == K_UPPER ? map_upper :
                                                   st->kmode == K_LOWER ? map_lower : map_symbol));
}

static void key_cb(lv_event_t *e)
{
    struct vault *st = tb_state();
    lv_obj_t *m = lv_event_get_target(e);
    uint16_t id = lv_btnmatrix_get_selected_btn(m);
    if (!st || id == LV_BTNMATRIX_BTN_NONE || st->phase != P_ENTRY) return;
    const char *k = lv_btnmatrix_get_btn_text(m, id);
    if (!k) return;
    touch(st);
    if (k[0] == 'O' && k[1] == 'K') {
        if (st->pass_len) start_unlock(st);
        return;
    }
    if (k[1]) {                                  /* mode keys: AB / ab / 1# */
        st->kmode = k[0] == 'A' ? K_UPPER : k[0] == 'a' ? K_LOWER : K_SYMBOL;
        if (!st->map_timer) st->map_timer = lv_timer_create(map_switch_cb, 0, NULL);
        return;
    }
    if (k[0] == '<') {
        if (st->pass_len) st->pass[--st->pass_len] = 0;
    } else if (st->pass_len < MAX_PASS) {
        st->pass[st->pass_len++] = k[0];
        st->pass[st->pass_len] = 0;
    }
    show_stars(st);
}

static void lock_cb(lv_event_t *e)
{
    struct vault *st = tb_state();
    (void)e;
    if (st) lock(st, NULL);
}

static void list_cb(lv_event_t *e)
{
    struct vault *st = tb_state();
    lv_indev_t *indev = lv_indev_get_act();
    if (!st || st->phase != P_LIST || !indev) return;
    touch(st);
    lv_point_t p; va_area_t a;
    lv_indev_get_point(indev, &p);
    lv_obj_get_coords(lv_event_get_target(e), &a);
    int row = (p.y - a.y1) / ROW_H;
    if (row < 0 || row >= ROWS) return;
    uint16_t i = st->page * ROWS + row;
    if (i < st->count) open_detail(st, i);
}

static void page_cb(lv_event_t *e)
{
    struct vault *st = tb_state();
    if (!st || st->phase != P_LIST) return;
    touch(st);
    bool down = lv_event_get_user_data(e) != NULL;
    if (down && (uint32_t)(st->page + 1) * ROWS < st->count) st->page++;
    else if (!down && st->page) st->page--;
    else return;
    list_refresh(st);
}

static void detail_back_cb(lv_event_t *e)
{
    struct vault *st = tb_state();
    (void)e;
    if (!st || st->phase != P_DETAIL) return;
    touch(st);
    st->revealed = st->have_code = false;
    set_secret(st->d_code, "");
    set_secret(st->d_text, "");
    show_view(st, P_LIST);
}

static void detail_tap_cb(lv_event_t *e)
{
    struct vault *st = tb_state();
    struct vf_entry en;
    if (!st || st->phase != P_DETAIL) return;
    touch(st);
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) return;
    if (entry_at(st, st->sel, &en) && en.type == VF_PASSWORD) {
        st->revealed = !st->revealed;
        draw_password(st);
    }
}

static void activity_cb(lv_event_t *e)
{
    struct vault *st = tb_state();
    (void)e;
    if (st) touch(st);
}

/* ------------------------------------------------------------------ build / close */

static lv_obj_t *panel(lv_obj_t *parent, lv_coord_t x, lv_coord_t y, lv_coord_t w, lv_coord_t h, uint32_t bg)
{
    lv_obj_t *o = lv_obj_create(parent);
    tb_style_box(o, bg, 0);
    lv_obj_set_size(o, w, h);
    lv_obj_set_pos(o, x, y);
    return o;
}

static lv_obj_t *label(lv_obj_t *parent, lv_coord_t x, lv_coord_t y, lv_coord_t w, const char *text)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_label_set_text(l, text);
    lv_obj_set_pos(l, x, y);
    if (w) lv_obj_set_width(l, w);
    return l;
}

static void build(lv_obj_t *root, void *state)
{
    struct vault *st = state;
    lv_obj_t *b;

    /* Lock view: header | passphrase box y 24..44 | keypad y 46..158 */
    st->lock_view = panel(root, 0, 0, TB_W, TB_H, BG);
    tb_header(st->lock_view, "Vault");
    lv_obj_t *box = panel(st->lock_view, TB_MARGIN, TB_HEADER_H, TB_W - 2 * TB_MARGIN, 20, PANEL);
    lv_obj_set_style_radius(box, 4, LV_PART_MAIN);
    st->status = label(box, 3, 1, TB_W - 2 * TB_MARGIN - 6, "");
    lv_label_set_long_mode(st->status, VA_LABEL_LONG_CLIP);
    st->keys = lv_btnmatrix_create(st->lock_view);
    lv_btnmatrix_set_map(st->keys, (const char **)map_lower);
    lv_obj_set_size(st->keys, TB_W - 2 * TB_MARGIN, TB_H - (TB_HEADER_H + 22) - TB_MARGIN);
    lv_obj_set_pos(st->keys, TB_MARGIN, TB_HEADER_H + 22);
    tb_style_keypad(st->keys);
    yp3_style_num(st->keys, LV_STYLE_PAD_ROW, 2, LV_PART_MAIN);
    yp3_style_num(st->keys, LV_STYLE_PAD_COLUMN, 2, LV_PART_MAIN);
    lv_obj_add_event_cb(st->keys, key_cb, LV_EVENT_VALUE_CHANGED, NULL);

    /* List view: "<" Vault [Lock] | 5 rows | ^ n/m v */
    st->list_view = panel(root, 0, 0, TB_W, TB_H, BG);
    tb_header(st->list_view, "Vault");
    b = tb_button(st->list_view, "Lock", 0xc0392b, 44, 20, lock_cb);
    lv_obj_set_pos(b, 56, TB_MARGIN);
    lv_obj_t *list = panel(st->list_view, 0, LIST_Y, TB_W, LIST_H, PANEL);
    lv_obj_add_event_cb(list, list_cb, LV_EVENT_CLICKED, NULL);
    st->names = label(list, 3, 2, NAME_W, "");
    st->kinds = label(list, NAME_W, 2, TB_W - NAME_W - 3, "");
    yp3_style_num(st->names, LV_STYLE_TEXT_LINE_SPACE, ROW_H - 18, LV_PART_MAIN);
    yp3_style_num(st->kinds, LV_STYLE_TEXT_LINE_SPACE, ROW_H - 18, LV_PART_MAIN);
    lv_obj_set_style_text_align(st->kinds, VA_TEXT_ALIGN_RIGHT, LV_PART_MAIN);
    lv_obj_set_style_text_color(st->kinds, lv_color_hex(0x9fb3c8), LV_PART_MAIN);
    lv_label_set_long_mode(st->names, VA_LABEL_LONG_CLIP);
    lv_label_set_long_mode(st->kinds, VA_LABEL_LONG_CLIP);
    lv_obj_clear_flag(st->names, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(st->kinds, LV_OBJ_FLAG_CLICKABLE);
    lv_coord_t fy = LIST_Y + LIST_H + 2, fh = TB_H - fy - TB_MARGIN;
    b = tb_button(st->list_view, "^", 0x2c3e50, 34, fh, NULL);
    lv_obj_add_event_cb(b, page_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_set_pos(b, TB_MARGIN, fy);
    b = tb_button(st->list_view, "v", 0x2c3e50, 34, fh, NULL);
    lv_obj_add_event_cb(b, page_cb, LV_EVENT_CLICKED, (void *)1);
    lv_obj_set_pos(b, TB_W - 34 - TB_MARGIN, fy);
    st->pageinfo = label(st->list_view, 38, fy + 2, 52, "");
    lv_obj_set_style_text_align(st->pageinfo, VA_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_label_set_long_mode(st->pageinfo, VA_LABEL_LONG_CLIP);

    /* Detail view: "<" title | body (scrolls for long password entries) */
    st->detail_view = panel(root, 0, 0, TB_W, TB_H, BG);
    b = tb_button(st->detail_view, "<", 0x3a4a5a, 24, 20, detail_back_cb);
    lv_obj_set_pos(b, TB_MARGIN, TB_MARGIN);
    st->d_title = label(st->detail_view, 30, 3, 72, "");
    lv_label_set_long_mode(st->d_title, VA_LABEL_LONG_DOT);
    st->d_body = panel(st->detail_view, 0, TB_HEADER_H, TB_W, TB_H - TB_HEADER_H, PANEL);
    lv_obj_add_flag(st->d_body, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(st->d_body, LV_DIR_VER);
    lv_obj_add_event_cb(st->d_body, detail_tap_cb, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(st->d_body, detail_tap_cb, LV_EVENT_CLICKED, NULL);
    st->d_text = label(st->d_body, 2, 2, TB_W - 4, "");
    lv_obj_clear_flag(st->d_text, LV_OBJ_FLAG_CLICKABLE);
    st->d_code = label(st->d_body, 0, 30, TB_W, "");
    lv_obj_set_style_text_font(st->d_code, &yp3_font_digits_21, LV_PART_MAIN);
    lv_obj_set_style_text_align(st->d_code, VA_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_set_style_text_color(st->d_code, lv_color_hex(0x5dade2), LV_PART_MAIN);
    st->d_bar = panel(st->d_body, (TB_W - BAR_W) / 2, 72, BAR_W, 8, 0x2c3e50);
    lv_obj_set_style_radius(st->d_bar, 3, LV_PART_MAIN);
    st->d_fill = panel(st->d_bar, 0, 0, BAR_W, 8, 0x27ae60);
    lv_obj_set_style_radius(st->d_fill, 3, LV_PART_MAIN);
    lv_obj_clear_flag(st->d_bar, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(st->d_fill, LV_OBJ_FLAG_CLICKABLE);
    st->d_secs = label(st->d_body, 0, 88, TB_W, "");
    lv_obj_set_style_text_font(st->d_secs, &yp3_font_digits_12, LV_PART_MAIN);
    lv_obj_set_style_text_align(st->d_secs, VA_TEXT_ALIGN_CENTER, LV_PART_MAIN);
    lv_obj_set_style_text_color(st->d_secs, lv_color_hex(0x9fb3c8), LV_PART_MAIN);

    lv_obj_add_event_cb(st->lock_view, activity_cb, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(st->list_view, activity_cb, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(list, activity_cb, LV_EVENT_PRESSED, NULL);

    st->kmode = K_LOWER;
    lock(st, NULL);
    touch(st);
    st->timer = lv_timer_create(tick_cb, TICK_MS, NULL);
}

static void vault_close(void *state)
{
    struct vault *st = state;
    if (st->timer) {
        lv_timer_del(st->timer);
        st->timer = NULL;
    }
    if (st->map_timer) {
        lv_timer_del(st->map_timer);
        st->map_timer = NULL;
    }
    wipe_all(st);                   /* objects are still alive here: their texts get wiped too */
}

TB_APP(60, vault, "Vault", 0x8e44ad, sizeof(struct vault), build, vault_close);
