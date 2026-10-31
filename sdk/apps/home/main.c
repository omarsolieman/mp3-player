/* Home-screen launcher: replaces the stock home screen (page 1, page_home_create 0xD51494) when built
 * with `build.py --home`. Everything below is derived from the decompiled stock home, see notes/home.md.
 *
 * Two home pages, like the stock home's two tabs (the view-context byte +1 remembers which one is shown):
 *   page 0  a 3x3 icon grid (icon font + small labels, ui_fonts.c) of the stock features. A tap sends exactly
 *           what the stock icon callback 0xD5135C sends: view_send_to_pstr(1, 2, item, 4) on
 *           LV_EVENT_SHORT_CLICKED, so pstr_page1_process 0xD24458 runs its usual checks and opens the page.
 *           Music opens our Now Playing app instead; the 9th cell opens page 1.
 *   page 1  our apps (TB_APP registry) as icon tiles, opened inside this page like the Toolbox does, plus the
 *           stock Alarm.
 * Swipes: left/right gestures send view_send_to_pstr(1, 2, 0, 0x14 / 0x15) like the stock home; the presenter
 * answers with a type 2 / subtype 4 message, which lib/home.c turns into yp3_home_toggle() (switch pages).
 *
 * Ownership: the page-1 slot (freed by the firmware when the page is left) only holds a pointer to our own
 * context. The context, the open app's state and its close() are tied to the root object's LV_EVENT_DELETE,
 * so they are released however the page is left. */
#include "toolbox.h"
#include "ui_fonts.h"
#include "files.h"          /* lv_font_get_glyph_width */
#include "sysx.h"

extern const struct tb_app __tb_apps_start[], __tb_apps_end[];

/* The gesture getter the stock home uses (0xD513D4, sdk/syms/home.txt). */
uint8_t yp3_indev_gesture_dir(lv_indev_t *indev);
void yp3_home_reply_entry(void);

#define HOME_PAGE 1
#define HOME_SLOT_SIZE 100       /* page_home_create: lv_mem_alloc(100) */
#define VIEW_LAUNCHER 0xFF
#define BG 0x0e1320              /* the UI's ground and accent colour (also the Music app's) */
#define ACCENT 0x3ddc97
#define ITEM_ALARM 6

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
    uint8_t apps_page;           /* page of the Apps grid (kept while an app is open) */
    uint32_t rng;
    void *font_small, *font_icons;   /* ui_fonts.c, created for the page's lifetime (NULL: out of memory) */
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

const void *tb_font_small(void)
{
    struct tb_ctx *c = ctx_get();
    return c && c->font_small ? c->font_small : (const void *)&lv_font_montserrat_16;
}

const void *tb_font_icons(void)
{
    struct tb_ctx *c = ctx_get();
    return c ? c->font_icons : NULL;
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
void *os_calloc(uint32_t n, uint32_t size);
void vPortFree(void *p);

static void stop_app(struct tb_ctx *c)
{
    if (c->app && c->app->close && c->app_state) c->app->close(c->app_state);
}

static void free_app(struct tb_ctx *c)
{
    if (c->app_state) vPortFree(c->app_state);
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
        c->app_state = os_calloc(1, app->state_size);       /* FreeRTOS heap: the LVGL pool is kept for objects */
        if (!c->app_state) { build_launcher(c); return; }
    }
    /* The app's root: what the Toolbox root is (dark, white montserrat_16 text). */
    lv_obj_t *box = lv_obj_create(c->root);
    lv_obj_set_size(box, TB_W, TB_H);
    lv_obj_set_pos(box, 0, 0);
    tb_style_box(box, BG, 0);
    lv_obj_set_style_text_color(box, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_style_text_font(box, &lv_font_montserrat_16, LV_PART_MAIN);
    c->app = app;
    status_show(false);
    struct mem_mon m;
    sysx_mem(&m);
    sysx_log("open %s: LVGL free %u (biggest %u) of %u, heap %u", app->name, (unsigned)m.free_size,
             (unsigned)m.free_biggest, (unsigned)m.total, (unsigned)sysx_heap_free());
    app->build(box, c->app_state);
    sysx_mem(&m);
    sysx_log("built %s: LVGL free %u (biggest %u)", app->name, (unsigned)m.free_size, (unsigned)m.free_biggest);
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
    ui_font_free(c->font_small);
    ui_font_free(c->font_icons);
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
        lv_obj_set_style_bg_color(c->dots[i], lv_color_hex(i == page ? ACCENT : 0x3a4560), LV_PART_MAIN);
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
enum { ACT_PAGE0 = 0xF0, ACT_PAGE1 = 0xF1, ACT_MORE = 0xF2 };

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
    else if (act == ACT_MORE) { c->apps_page++; go(VIEW_LAUNCHER); }   /* rebuilt from a timer */
    else go(act);
}

static lv_obj_t *page_box(lv_obj_t *root, uint32_t bg)
{
    lv_obj_t *p = lv_obj_create(root);
    lv_obj_set_size(p, TB_W, TB_H);
    lv_obj_set_pos(p, 0, 0);
    tb_style_box(p, bg, 0);
    return p;
}

/* ------------------------------------------------------------------ icon grid (both pages) */

#define GRID_TOP 17              /* status row (clock, card, Bluetooth, battery) above */
#define CELL_W 42
#define HOME_TILE 30
#define HOME_ROW 44
#define APPS_TILE 24
#define APPS_ROW 40

/* A rounded colour tile with a white icon and a small label under it; returns the tile (the tap target). */
static lv_obj_t *icon_tile(struct tb_ctx *c, lv_obj_t *page, int col, lv_coord_t y, lv_coord_t size,
                           uint32_t color, const char *icon, const char *text)
{
    lv_obj_t *t = lv_obj_create(page);
    tb_style_box(t, color, size / 4 + 1);
    lv_obj_set_size(t, size, size);
    lv_obj_set_pos(t, col * CELL_W + (CELL_W - size) / 2, y);
    lv_obj_add_flag(t, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *g = lv_label_create(t);
    if (c->font_icons) lv_obj_set_style_text_font(g, c->font_icons, LV_PART_MAIN);
    lv_obj_set_style_text_color(g, lv_color_white(), LV_PART_MAIN);
    lv_label_set_text(g, c->font_icons ? icon : "?");
    lv_obj_center(g);
    lv_obj_t *l = lv_label_create(page);
    lv_obj_set_style_text_font(l, tb_font_small(), LV_PART_MAIN);
    lv_obj_set_style_text_color(l, lv_color_hex(0xdfe5ef), LV_PART_MAIN);
    lv_obj_set_style_text_align(l, 2, LV_PART_MAIN);   /* centre */
    lv_label_set_long_mode(l, 1);                       /* dot: labels are chosen to fit */
    lv_obj_set_width(l, CELL_W);
    lv_obj_set_pos(l, col * CELL_W, y + size + 1);
    lv_coord_t w = 0;                                   /* too wide ("Bluetooth"): tighten the letters */
    for (const char *q = text; *q; q++) w += lv_font_get_glyph_width(tb_font_small(), (uint8_t)*q, 0);
    if (w > CELL_W - 2) yp3_style_num(l, 90, -1, LV_PART_MAIN);   /* LV_STYLE_TEXT_LETTER_SPACE */
    lv_label_set_text(l, text);
    return t;
}

static void own_tile(lv_obj_t *t, uint8_t act)
{
    lv_obj_add_event_cb(t, own_button_cb, LV_EVENT_ALL, (void *)(uintptr_t)act);
}

/* Stock features keep the stock tap: view_send_to_pstr(1, 2, item, 4) on SHORT_CLICKED (stock cb 0xD5135C). */
static void stock_tile(lv_obj_t *t, uint8_t item)
{
    lv_obj_add_event_cb(t, stock_item_cb, LV_EVENT_SHORT_CLICKED, (void *)(uintptr_t)item);
}

static bool same(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return !*a && !*b;
}

static int find_app(const char *name)
{
    int n = __tb_apps_end - __tb_apps_start;
    for (int i = 0; i < n; i++) if (same(__tb_apps_start[i].name, name)) return i;
    return -1;
}

struct home_item { uint8_t item; uint32_t color; const char *icon, *label; };   /* item 0xFF: Music app */
static const struct home_item home_items[8] = {
    { 0xFF, 0xff5a5f, ICON_MUSIC, "Music" },      { 2, 0x3b82f6, ICON_VIDEO, "Video" },
    { 3, 0xf59e0b, ICON_PHOTO, "Photos" },        { 4, 0xa855f7, ICON_MIC, "Record" },
    { 5, 0x22c55e, ICON_RADIO, "Radio" },         { 7, 0xeab308, ICON_FOLDER, "Files" },
    { 8, 0x0ea5e9, ICON_BLUETOOTH, "Bluetooth" }, { 9, 0x64748b, ICON_SETTINGS, "Settings" },
};

/* Page 0: the stock features (stock taps, so the presenter keeps its checks and DB scans) and Apps. Music opens
 * our Now Playing app; its library button opens the stock music list. */
static void build_page0(struct tb_ctx *c)
{
    lv_obj_t *p = c->pages[0] = page_box(c->root, BG);
    int music = find_app("Music");
    for (int i = 0; i < 9; i++) {
        lv_coord_t y = GRID_TOP + (i / 3) * HOME_ROW;
        if (i == 8) {
            lv_obj_t *t = icon_tile(c, p, 2, y, HOME_TILE, 0x1c2436, ICON_APPS, "Apps");
            lv_obj_set_style_border_width(t, 2, LV_PART_MAIN);
            lv_obj_set_style_border_color(t, lv_color_hex(ACCENT), LV_PART_MAIN);
            lv_obj_set_style_text_color(lv_obj_get_child(t, 0), lv_color_hex(ACCENT), LV_PART_MAIN);
            own_tile(t, ACT_PAGE1);
            continue;
        }
        const struct home_item *h = &home_items[i];
        lv_obj_t *t = icon_tile(c, p, i % 3, y, HOME_TILE, h->color, h->icon, h->label);
        if (h->item != 0xFF) stock_tile(t, h->item);
        else if (music >= 0) own_tile(t, (uint8_t)music);
        else stock_tile(t, 0);
    }
}

struct app_icon { const char *name, *icon; };
static const struct app_icon app_icons[] = {
    { "Music", ICON_MUSIC }, { "Calc", ICON_CALC }, { "2048", ICON_GRID }, { "Snake", ICON_GAMEPAD },
    { "Mines", ICON_BOMB }, { "XO", ICON_TIMES }, { "Simon", ICON_DOT }, { "Chrono", ICON_CLOCK },
    { "Timer", ICON_HOURGLASS }, { "Units", ICON_EXCHANGE }, { "Dice", ICON_CUBE }, { "Counter", ICON_PLUS },
    { "Files", ICON_FILE }, { "Vault", ICON_LOCK },
};

static const char *icon_for(const char *name)
{
    for (unsigned i = 0; i < sizeof(app_icons) / sizeof(app_icons[0]); i++)
        if (same(app_icons[i].name, name)) return app_icons[i].icon;
    return ICON_BOLT;
}

#define P1_TOP 16                /* status row: clock / card / Bluetooth / battery (y < 16 on the stock home) */
#define APPS_GRID_Y (P1_TOP + 24)
#define PER_PAGE 8               /* 3 x 3 grid, the last cell is "More" when there are more pages */

/* Page 1: the TB_APP apps and the stock Alarm as icon tiles, 8 per page plus "More" (cycles the pages). */
static void build_page1(struct tb_ctx *c)
{
    lv_obj_t *p = c->pages[1] = page_box(c->root, BG);
    lv_obj_set_style_text_color(p, lv_color_white(), LV_PART_MAIN);

    int n = __tb_apps_end - __tb_apps_start;
    if (n > 0xEF) n = 0xEF;                    /* actions 0xF0.. are page switches */
    int items = n + 1;                         /* + stock Alarm */
    int pages = items <= PER_PAGE + 1 ? 1 : (items + PER_PAGE - 1) / PER_PAGE;
    int per = pages == 1 ? PER_PAGE + 1 : PER_PAGE;
    if (c->apps_page >= pages) c->apps_page = 0;

    lv_obj_t *back = lv_obj_create(p);         /* back: a small rounded tile with a chevron */
    tb_style_box(back, 0x1c2436, 6);
    lv_obj_set_size(back, 24, 20);
    lv_obj_set_pos(back, TB_MARGIN, P1_TOP + 2);
    lv_obj_add_flag(back, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *chev = lv_label_create(back);
    if (c->font_icons) lv_obj_set_style_text_font(chev, c->font_icons, LV_PART_MAIN);
    lv_label_set_text(chev, c->font_icons ? ICON_BACK : "<");
    lv_obj_center(chev);
    own_tile(back, ACT_PAGE0);
    lv_obj_t *title = lv_label_create(p);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_16, LV_PART_MAIN);
    if (pages > 1) lv_label_set_text_fmt(title, "Apps %d/%d", c->apps_page + 1, pages);
    else lv_label_set_text(title, "Apps");
    lv_obj_set_pos(title, 32, P1_TOP + 3);

    int first = c->apps_page * per;
    for (int i = first, slot = 0; i < items && i < first + per; i++, slot++) {
        lv_coord_t y = APPS_GRID_Y + (slot / 3) * APPS_ROW;
        if (i < n) {
            const struct tb_app *a = &__tb_apps_start[i];
            own_tile(icon_tile(c, p, slot % 3, y, APPS_TILE, a->color, icon_for(a->name), a->name), (uint8_t)i);
            continue;
        }
        stock_tile(icon_tile(c, p, slot % 3, y, APPS_TILE, 0xd97706, ICON_BELL, "Alarm"), ITEM_ALARM);   /* stock item 6 */
    }
    if (pages > 1) {
        own_tile(icon_tile(c, p, 2, APPS_GRID_Y + 2 * APPS_ROW, APPS_TILE, 0x2b3448, ICON_MORE, "More"), ACT_MORE);
    }
}

static void build_launcher(struct tb_ctx *c)
{
    build_page0(c);
    build_page1(c);
    for (int i = 0; i < 2; i++) {              /* stock: two 6x6 LEDs at (57,150) and (67,150) */
        lv_obj_t *d = c->dots[i] = lv_obj_create(c->root);
        tb_style_box(d, 0x606060, 2);
        lv_obj_clear_flag(d, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_size(d, 5, 5);
        lv_obj_set_pos(d, 58 + 8 * i, 154);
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
    c->font_small = ui_font_create(&ui_small);
    c->font_icons = ui_font_create(&ui_icons);

    c->root = lv_obj_create(lv_scr_act());
    lv_obj_set_size(c->root, TB_W, TB_H);
    lv_obj_set_pos(c->root, 0, 0);
    tb_style_box(c->root, BG, 0);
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
