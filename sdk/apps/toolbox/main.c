/* Toolbox launcher on the Alarm entry: lists the apps registered with TB_APP() and runs one at a time.
 *
 * Ownership: the page slot (freed by the firmware when the page is left) only holds a pointer to
 * our own context. The context, the open app's state and its close() are tied to the root
 * object's LV_EVENT_DELETE, so they are released however the page is left. */
#include "toolbox.h"

extern const struct tb_app __tb_apps_start[], __tb_apps_end[];

#define VIEW_LAUNCHER 0xFF

struct tb_ctx {
    lv_obj_t *root;
    const struct tb_app *app;    /* open app, NULL on the launcher */
    void *app_state;
    uint8_t next;                /* view to open from the switch timer */
    uint8_t page;                /* launcher page shown (kept while an app is open) */
    uint32_t rng;
};

struct tb_slot { struct tb_ctx *ctx; };   /* what the page slot holds */

static struct tb_ctx *ctx_get(void)
{
    struct tb_slot *slot = yp3_page_state();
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
    const struct tb_app *app = view == VIEW_LAUNCHER ? NULL : &__tb_apps_start[view];
    if (!app || app >= __tb_apps_end) { build_launcher(c); return; }
    if (app->state_size) {
        c->app_state = lv_mem_alloc(app->state_size);
        if (!c->app_state) { build_launcher(c); return; }
        memset(c->app_state, 0, app->state_size);
    }
    c->app = app;
    app->build(c->root, c->app_state);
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

/* ------------------------------------------------------------------ launcher */

static void launch_cb(lv_event_t *e)
{
    go((uint8_t)(uintptr_t)lv_event_get_user_data(e));
}

static void exit_cb(lv_event_t *e) { (void)e; yp3_exit_to_menu(); }

/* Launcher: pages of 2 x 3 tiles (the last tile of the last page is Exit), "<" / ">" in the header.
 * Page buttons rebuild the launcher through go(), like every other view switch. */
#define GRID_COLS 2
#define GRID_ROWS 3
#define PER_PAGE (GRID_COLS * GRID_ROWS)
#define TILE_W 60
#define TILE_H 40
#define TILE_GAP 4
#define LABEL_CENTER 2           /* LV_TEXT_ALIGN_CENTER */

static int tile_count(void) { return (int)(__tb_apps_end - __tb_apps_start) + 1; }   /* + Exit */
static int page_count(void) { return (tile_count() + PER_PAGE - 1) / PER_PAGE; }

static void page_cb(lv_event_t *e)
{
    struct tb_ctx *c = ctx_get();
    if (!c) return;
    int n = page_count(), d = (int)(intptr_t)lv_event_get_user_data(e);
    c->page = (uint8_t)((c->page + n + d) % n);
    go(VIEW_LAUNCHER);
}

static lv_obj_t *tile(lv_obj_t *parent, int slot, const char *name, uint32_t color)
{
    lv_obj_t *t = lv_btn_create(parent);
    tb_style_box(t, color, 8);
    lv_obj_set_size(t, TILE_W, TILE_H);
    lv_obj_set_pos(t, TB_MARGIN + (slot % GRID_COLS) * (TILE_W + TILE_GAP),
                   TB_HEADER_H + 2 + (slot / GRID_COLS) * (TILE_H + TILE_GAP));
    lv_obj_t *l = lv_label_create(t);
    lv_obj_set_width(l, TILE_W - 4);                       /* long names wrap to two lines */
    lv_obj_set_style_text_align(l, LABEL_CENTER, LV_PART_MAIN);
    lv_label_set_text(l, name);
    lv_obj_center(l);
    return t;
}

static void build_launcher(struct tb_ctx *c)
{
    int n = tile_count(), pages = page_count();
    if (c->page >= pages) c->page = 0;

    lv_obj_t *prev = tb_button(c->root, "<", 0x3a4a5a, 24, 20, NULL);      /* header: x 2..100 */
    lv_obj_set_pos(prev, TB_MARGIN, TB_MARGIN);
    lv_obj_add_event_cb(prev, page_cb, LV_EVENT_CLICKED, (void *)(intptr_t)-1);
    lv_obj_t *title = lv_label_create(c->root);
    lv_label_set_text_fmt(title, "Apps %d/%d", c->page + 1, pages);
    lv_obj_set_pos(title, 30, 3);
    lv_obj_t *next = tb_button(c->root, ">", 0x3a4a5a, 24, 20, NULL);
    lv_obj_set_pos(next, 100 - 24, TB_MARGIN);
    lv_obj_add_event_cb(next, page_cb, LV_EVENT_CLICKED, (void *)(intptr_t)1);

    int first = c->page * PER_PAGE;
    for (int i = first; i < n && i < first + PER_PAGE; i++) {
        if (i == n - 1) {
            lv_obj_add_event_cb(tile(c->root, i - first, "Exit", 0xc0392b), exit_cb, LV_EVENT_CLICKED, NULL);
            continue;
        }
        const struct tb_app *a = &__tb_apps_start[i];
        lv_obj_add_event_cb(tile(c->root, i - first, a->name, a->color), launch_cb, LV_EVENT_CLICKED,
                            (void *)(uintptr_t)i);
    }
}

static int app_main(void)
{
    struct tb_slot *slot = yp3_page_begin(sizeof(struct tb_slot));
    if (!slot) return -1;
    struct tb_ctx *c = lv_mem_alloc(sizeof(*c));
    if (!c) return -1;
    memset(c, 0, sizeof(*c));
    slot->ctx = c;
    c->rng = lv_tick_get() * 2654435761u | 1;

    c->root = lv_obj_create(lv_scr_act());
    lv_obj_set_size(c->root, TB_W, TB_H);
    lv_obj_set_pos(c->root, 0, 0);
    tb_style_box(c->root, 0x102030, 0);
    lv_obj_set_style_text_color(c->root, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_style_text_font(c->root, &lv_font_montserrat_16, LV_PART_MAIN);
    lv_obj_add_event_cb(c->root, root_deleted_cb, LV_EVENT_DELETE, c);
    build_launcher(c);
    return 0;
}

YP3_APP("Apps", app_main);
