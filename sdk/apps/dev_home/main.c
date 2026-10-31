/* Home-screen launcher: replaces the stock home screen (page 1, page_home_create 0xD51494) when built
 * with `build.py --home`. Everything below is derived from the decompiled stock home, see notes/home.md.
 *
 * Two home pages, like the stock home's two tabs (the view-context byte +1 remembers which one is shown):
 *   page 0  stock features on the stock background, with the stock icons, labels and grid positions.
 *           A tap sends exactly what the stock icon callback 0xD5135C sends: view_send_to_pstr(1, 2, item, 4)
 *           on LV_EVENT_SHORT_CLICKED, so pstr_page1_process 0xD24458 runs its usual checks and opens the page.
 *           The 9th grid slot opens page 1.
 *   page 1  our apps (TB_APP registry), opened inside this page like the Toolbox does, plus the stock Alarm.
 * Swipes: left/right gestures send view_send_to_pstr(1, 2, 0, 0x14 / 0x15) like the stock home; the presenter
 * answers with a type 2 / subtype 4 message, which lib/home.c turns into yp3_home_toggle() (switch pages).
 *
 * Ownership: the page-1 slot (freed by the firmware when the page is left) only holds a pointer to our own
 * context. The context, the open app's state and its close() are tied to the root object's LV_EVENT_DELETE,
 * so they are released however the page is left. */
#include "toolbox.h"

extern const struct tb_app __tb_apps_start[], __tb_apps_end[];

/* Stock home data (sdk/syms/home.txt) and the gesture getter the stock home uses (0xD513D4). */
extern const void *const yp3_home_icons[11];
extern const int16_t yp3_home_icon_pos[9][2];
extern const uint32_t yp3_home_label_ids[11];
extern const uint8_t yp3_home_bg[];
uint8_t yp3_indev_gesture_dir(lv_indev_t *indev);
void yp3_home_reply_entry(void);

#define HOME_PAGE 1
#define HOME_SLOT_SIZE 100       /* page_home_create: lv_mem_alloc(100) */
#define VIEW_LAUNCHER 0xFF
#define ITEM_ALARM 6

/* Main-menu item numbers (pstr_page1_process switch) shown on page 0, in grid order. */
static const uint8_t page0_items[8] = {
    0,  /* Music */      2,  /* Video */       3,  /* Pictures */
    4,  /* Recorder */   5,  /* FM */          7,  /* Folder */
    8,  /* Bluetooth */  9,  /* Settings */
};

/* View context (*0x81CA78): +1 = home tab shown last (stock reply 0xD518DA, create 0xD51720),
 * +4 / +0xC / +0x18 = status labels view_icon_create puts on the screen for page 1 (Bluetooth, card,
 * clock); view_clean_all_objs zeroes those three on every page change. */
static inline uint8_t *view_ctx(void) { return *(uint8_t **)0x0081CA78; }
static const uint8_t status_offsets[3] = { 0x04, 0x0C, 0x18 };

struct tb_ctx {
    lv_obj_t *root;
    lv_obj_t *pages[2];
    lv_obj_t *dots[2];
    const struct tb_app *app;    /* open app, NULL on the launcher */
    void *app_state;
    uint8_t next;                /* view to open from the switch timer */
    uint8_t swiped;              /* a gesture happened since the last press: ignore the click */
    uint32_t rng;
};

struct tb_slot { struct tb_ctx *ctx; };   /* what the page slot holds */

static struct tb_slot *slot_get(void)
{
    return *(struct tb_slot **)(view_ctx() + (0x24 + HOME_PAGE) * 4);
}

static struct tb_ctx *ctx_get(void)
{
    struct tb_slot *slot = slot_get();
    return slot ? slot->ctx : NULL;
}

void *tb_state(void)
{
    struct tb_ctx *c = ctx_get();
    return c ? c->app_state : NULL;
}

uint32_t tb_random(void)
{
    struct tb_ctx *c = ctx_get();
    if (!c) return lv_tick_get() * 2654435761u;
    uint32_t x = c->rng;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    return c->rng = x;
}

size_t tb_strlen(const char *s) { size_t n = 0; while (s[n]) n++; return n; }

/* ------------------------------------------------------------------ widgets */

void tb_style_box(lv_obj_t *o, uint32_t bg, int radius)
{
    lv_obj_set_style_bg_color(o, lv_color_hex(bg), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(o, radius, LV_PART_MAIN);
    lv_obj_set_style_border_width(o, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(o, 0, LV_PART_MAIN);
    lv_obj_clear_flag(o, LV_OBJ_FLAG_SCROLLABLE);
}

lv_obj_t *tb_button(lv_obj_t *parent, const char *text, uint32_t bg, lv_coord_t w, lv_coord_t h, lv_event_cb_t cb)
{
    lv_obj_t *btn = lv_btn_create(parent);
    lv_obj_set_size(btn, w, h);
    tb_style_box(btn, bg, 6);
    lv_obj_t *label = lv_label_create(btn);
    lv_label_set_text(label, text);
    lv_obj_center(label);
    if (cb) lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, NULL);
    return btn;
}

void tb_style_keypad(lv_obj_t *m)
{
    tb_style_box(m, 0x102030, 0);
    yp3_style_num(m, LV_STYLE_PAD_ROW, 3, LV_PART_MAIN);
    yp3_style_num(m, LV_STYLE_PAD_COLUMN, 3, LV_PART_MAIN);
    lv_obj_set_style_bg_color(m, lv_color_hex(0x2c3e50), LV_PART_ITEMS);
    lv_obj_set_style_bg_opa(m, LV_OPA_COVER, LV_PART_ITEMS);
    lv_obj_set_style_radius(m, 6, LV_PART_ITEMS);
    lv_obj_set_style_text_color(m, lv_color_white(), LV_PART_ITEMS);
    lv_obj_set_style_bg_color(m, lv_color_hex(0x2a7de1), LV_PART_ITEMS | LV_STATE_PRESSED);
}

static void back_cb(lv_event_t *e) { (void)e; tb_back_to_launcher(); }

lv_obj_t *tb_header(lv_obj_t *root, const char *title)
{
    lv_obj_t *back = tb_button(root, "<", 0x3a4a5a, 24, 20, back_cb);
    lv_obj_set_pos(back, TB_MARGIN, TB_MARGIN);
    lv_obj_t *label = lv_label_create(root);
    lv_label_set_text(label, title);
    lv_obj_set_pos(label, 30, 3);
    return label;
}

/* ------------------------------------------------------------------ status labels */

/* The page-1 status labels sit on the screen above our root and would cover an app's header row. */
static void status_show(bool show)
{
    for (unsigned i = 0; i < sizeof(status_offsets); i++) {
        lv_obj_t *o = *(lv_obj_t **)(view_ctx() + status_offsets[i]);
        if (!o) continue;
        if (show) lv_obj_clear_flag(o, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
    }
}

/* ------------------------------------------------------------------ app lifetime */

/* Order matters: stop the app (its timers), then delete its objects (some keep pointers into the
 * state, e.g. btnmatrix maps), and only then free the state. */
static void stop_app(struct tb_ctx *c)
{
    if (c->app && c->app->close && c->app_state) c->app->close(c->app_state);
}

static void free_app(struct tb_ctx *c)
{
    if (c->app_state) lv_mem_free(c->app_state);
    c->app = NULL;
    c->app_state = NULL;
}

static void build_launcher(struct tb_ctx *c);

static void open_view(struct tb_ctx *c, uint8_t view)
{
    stop_app(c);
    lv_obj_clean(c->root);
    free_app(c);
    c->pages[0] = c->pages[1] = c->dots[0] = c->dots[1] = NULL;
    const struct tb_app *app = view == VIEW_LAUNCHER ? NULL : &__tb_apps_start[view];
    if (!app || app >= __tb_apps_end) { build_launcher(c); return; }
    if (app->state_size) {
        c->app_state = lv_mem_alloc(app->state_size);
        if (!c->app_state) { build_launcher(c); return; }
        memset(c->app_state, 0, app->state_size);
    }
    /* The app's root: what the Toolbox root is (dark, white montserrat_16 text). */
    lv_obj_t *box = lv_obj_create(c->root);
    lv_obj_set_size(box, TB_W, TB_H);
    lv_obj_set_pos(box, 0, 0);
    tb_style_box(box, 0x102030, 0);
    lv_obj_set_style_text_color(box, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_style_text_font(box, &lv_font_montserrat_16, LV_PART_MAIN);
    c->app = app;
    status_show(false);
    app->build(box, c->app_state);
}

/* Views switch from a timer, so the button that asked for the switch is not deleted mid-event. */
static void switch_timer_cb(lv_timer_t *t)
{
    struct tb_ctx *c = ctx_get();
    lv_timer_del(t);
    if (c) open_view(c, c->next);
}

static void go(uint8_t view)
{
    struct tb_ctx *c = ctx_get();
    if (!c) return;
    c->next = view;
    lv_timer_create(switch_timer_cb, 0, NULL);
}

void tb_back_to_launcher(void) { go(VIEW_LAUNCHER); }

/* LVGL 8.0 sends LV_EVENT_DELETE to an object before deleting its children, so the app's
 * objects are cleaned here first, while its state is still valid. */
static void root_deleted_cb(lv_event_t *e)
{
    struct tb_ctx *c = lv_event_get_user_data(e);
    stop_app(c);
    lv_obj_clean(c->root);
    free_app(c);
    lv_mem_free(c);
}

/* ------------------------------------------------------------------ home pages */

static void show_page(struct tb_ctx *c, uint8_t page)
{
    if (!c->pages[0] || !c->pages[1]) return;
    page = page ? 1 : 0;
    view_ctx()[1] = page;
    for (int i = 0; i < 2; i++) {
        if (i == page) lv_obj_clear_flag(c->pages[i], LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(c->pages[i], LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_style_bg_color(c->dots[i], lv_color_hex(i == page ? 0xffffff : 0x606060), LV_PART_MAIN);
    }
}

/* lib/home.c calls this for the presenter's type 2 / subtype 4 reply to a swipe (stock: switch tab). */
void yp3_home_toggle(void)
{
    struct tb_ctx *c = ctx_get();
    if (!c || c->app) return;
    show_page(c, view_ctx()[1] ? 0 : 1);
}

/* Stock icon callback 0xD5135C: SHORT_CLICKED -> view_send_to_pstr(1, 2, item, 4). The presenter swallows
 * the first tap after a swipe itself (pstr_ctx+0x66 'Z', "busy_pro" timer), so no filtering here. */
static void stock_item_cb(lv_event_t *e)
{
    view_send_to_pstr(HOME_PAGE, 2, (uint16_t)(uintptr_t)lv_event_get_user_data(e), 4);
}

/* Stock gesture branch (0xD513D0): LEFT -> event 0x14, RIGHT -> event 0x15, page 1, grp 2, ctrl 0. */
static void gesture_cb(lv_event_t *e)
{
    struct tb_ctx *c = lv_event_get_user_data(e);
    c->swiped = 1;
    if (c->app) return;                        /* apps (2048, Snake) use swipes themselves */
    uint8_t dir = yp3_indev_gesture_dir(lv_indev_get_act());
    if (dir & LV_DIR_LEFT) view_send_to_pstr(HOME_PAGE, 2, 0, 0x14);
    if (dir & LV_DIR_RIGHT) view_send_to_pstr(HOME_PAGE, 2, 0, 0x15);
}

/* Our own buttons act on CLICKED unless the press turned into a swipe (a pressed object keeps the press,
 * so the release after a swipe still clicks it). user_data: action. */
enum { ACT_PAGE0 = 0xF0, ACT_PAGE1 = 0xF1 };

static void own_button_cb(lv_event_t *e)
{
    struct tb_ctx *c = ctx_get();
    if (!c) return;
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_PRESSED) { c->swiped = 0; return; }
    if (code != LV_EVENT_CLICKED || c->swiped) return;
    uint8_t act = (uint8_t)(uintptr_t)lv_event_get_user_data(e);
    if (act == ACT_PAGE0) show_page(c, 0);
    else if (act == ACT_PAGE1) show_page(c, 1);
    else go(act);
}

static lv_obj_t *own_button(lv_obj_t *parent, const char *text, uint32_t bg, lv_coord_t w, lv_coord_t h, uint8_t act)
{
    lv_obj_t *b = tb_button(parent, text, bg, w, h, NULL);
    lv_obj_set_style_text_font(b, &lv_font_montserrat_16, LV_PART_MAIN);
    lv_obj_add_event_cb(b, own_button_cb, LV_EVENT_ALL, (void *)(uintptr_t)act);
    return b;
}

/* One stock grid cell, built the way page_home_create builds it (0xD5159C..0xD51634). */
static lv_obj_t *stock_cell(lv_obj_t *page, int slot, uint8_t item)
{
    lv_obj_t *icon = lv_img_create(page);
    lv_obj_add_flag(icon, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(icon, stock_item_cb, LV_EVENT_SHORT_CLICKED, (void *)(uintptr_t)item);
    lv_img_set_src(icon, yp3_home_icons[item]);
    lv_obj_set_pos(icon, yp3_home_icon_pos[slot][0], yp3_home_icon_pos[slot][1]);
    return icon;
}

static void cell_label(lv_obj_t *page, lv_obj_t *above, const char *text)
{
    lv_obj_t *label = lv_label_create(page);   /* font: inherited from the screen, as on the stock home */
    lv_label_set_text(label, text);
    lv_obj_set_width(label, 36);
    lv_label_set_long_mode(label, 3);           /* LV_LABEL_LONG_SCROLL_CIRCULAR */
    lv_obj_set_style_text_align(label, 2, LV_PART_MAIN);   /* center */
    lv_obj_set_style_text_color(label, lv_color_black(), LV_PART_MAIN);
    lv_obj_align_to(label, above, LV_ALIGN_OUT_BOTTOM_MID, 0, 0);
}

static lv_obj_t *page_box(lv_obj_t *root, uint32_t bg)
{
    lv_obj_t *p = lv_obj_create(root);
    lv_obj_set_size(p, TB_W, TB_H);
    lv_obj_set_pos(p, 0, 0);
    tb_style_box(p, bg, 0);
    return p;
}

static void build_page0(struct tb_ctx *c)
{
    lv_obj_t *p = c->pages[0] = page_box(c->root, 0x000000);
    lv_obj_t *bg = lv_img_create(p);
    lv_img_set_src(bg, yp3_home_bg);
    lv_obj_set_pos(bg, 0, 0);
    for (int i = 0; i < 8; i++) {
        uint8_t item = page0_items[i];
        cell_label(p, stock_cell(p, i, item), lang_str(yp3_home_label_ids[item]));
    }
    /* Slot 8: our apps (page 1). Same 29x29 footprint as a stock icon. */
    lv_obj_t *apps = own_button(p, "+", 0x2a7de1, 29, 29, ACT_PAGE1);   /* ASCII: symbol glyphs unverified */
    lv_obj_set_style_text_color(apps, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_pos(apps, yp3_home_icon_pos[8][0], yp3_home_icon_pos[8][1]);
    cell_label(p, apps, "Apps");
}

#define P1_TOP 16                /* status row: clock / card / Bluetooth / battery (y < 16 on the stock home) */
#define P1_LIST_Y (P1_TOP + 24)
#define P1_LIST_H (148 - P1_LIST_Y)   /* page dots at y 150 */

static void build_page1(struct tb_ctx *c)
{
    lv_obj_t *p = c->pages[1] = page_box(c->root, 0x102030);
    lv_obj_set_style_text_color(p, lv_color_white(), LV_PART_MAIN);

    lv_obj_t *back = own_button(p, "<", 0x3a4a5a, 24, 20, ACT_PAGE0);
    lv_obj_set_pos(back, TB_MARGIN, P1_TOP + 1);
    lv_obj_t *title = lv_label_create(p);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_16, LV_PART_MAIN);
    lv_label_set_text(title, "Apps");
    lv_obj_set_pos(title, 30, P1_TOP + 2);

    lv_obj_t *list = lv_obj_create(p);
    tb_style_box(list, 0x102030, 0);
    lv_obj_add_flag(list, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(list, LV_DIR_VER);
    lv_obj_set_size(list, TB_W, P1_LIST_H);
    lv_obj_set_pos(list, 0, P1_LIST_Y);
    int n = __tb_apps_end - __tb_apps_start;
    if (n > 0xEF) n = 0xEF;                    /* actions 0xF0.. are page switches */
    for (int i = 0; i < n; i++) {
        lv_obj_t *b = own_button(list, __tb_apps_start[i].name, __tb_apps_start[i].color, TB_W - 8, 30, (uint8_t)i);
        lv_obj_set_pos(b, 4, i * 34);
    }
    /* Stock Alarm (main-menu item 6) keeps its place in the stock menu order; its label is localized,
     * so it keeps the screen's font instead of montserrat. */
    lv_obj_t *alarm = lv_btn_create(list);
    lv_obj_set_size(alarm, TB_W - 8, 30);
    tb_style_box(alarm, 0x7f5a2a, 6);
    lv_obj_set_pos(alarm, 4, n * 34);
    lv_obj_add_event_cb(alarm, stock_item_cb, LV_EVENT_SHORT_CLICKED, (void *)(uintptr_t)ITEM_ALARM);
    lv_obj_t *label = lv_label_create(alarm);
    lv_label_set_text(label, lang_str(yp3_home_label_ids[ITEM_ALARM]));
    lv_obj_center(label);
}

static void build_launcher(struct tb_ctx *c)
{
    build_page0(c);
    build_page1(c);
    for (int i = 0; i < 2; i++) {              /* stock: two 6x6 LEDs at (57,150) and (67,150) */
        lv_obj_t *d = c->dots[i] = lv_obj_create(c->root);
        tb_style_box(d, 0x606060, 3);
        lv_obj_clear_flag(d, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_size(d, 6, 6);
        lv_obj_set_pos(d, 57 + 10 * i, 150);
    }
    status_show(true);
    show_page(c, view_ctx()[1]);
}

/* ------------------------------------------------------------------ entry */

static int app_main(void)
{
    struct tb_slot *slot = lv_mem_alloc(HOME_SLOT_SIZE);
    if (!slot) return -1;
    memset(slot, 0, HOME_SLOT_SIZE);
    /* A non-NULL slot before anything can fail: the firmware frees it when the page is left. */
    *(struct tb_slot **)(view_ctx() + (0x24 + HOME_PAGE) * 4) = slot;
    struct tb_ctx *c = lv_mem_alloc(sizeof(*c));
    if (!c) return -1;
    memset(c, 0, sizeof(*c));
    slot->ctx = c;
    c->rng = lv_tick_get() * 2654435761u | 1;

    c->root = lv_obj_create(lv_scr_act());
    lv_obj_set_size(c->root, TB_W, TB_H);
    lv_obj_set_pos(c->root, 0, 0);
    tb_style_box(c->root, 0x102030, 0);
    /* Gestures from any child bubble up to the first ancestor without GESTURE_BUBBLE (children get it
     * from lv_obj_constructor 0xD688B6): stop them at the root. */
    lv_obj_clear_flag(c->root, LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_add_event_cb(c->root, gesture_cb, LV_EVENT_GESTURE, c);
    lv_obj_add_event_cb(c->root, root_deleted_cb, LV_EVENT_DELETE, c);
    build_launcher(c);
    return 0;
}

__attribute__((section(".yp3_header"), used))
const struct yp3_app_header yp3_app_header = {
    YP3_APP_MAGIC, 2, sizeof(struct yp3_app_header), app_main, "Home", yp3_home_reply_entry };
