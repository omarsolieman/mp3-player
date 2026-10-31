/* YP3 (Smartlink SL6801, firmware yp3_2.0.40) app SDK.
 * Firmware functions are reached through absolute symbols generated from the sdk/syms files.
 * LVGL in the firmware is v8.0.2: 16-bit colour with LV_COLOR_16_SWAP, int16 coords, 1-byte enums
 * (build with -fshort-enums), no theme (new widgets are unstyled). See notes/lvgl.md. */
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "lv_consts_802.h"

/* ---------------------------------------------------------------- LVGL types */
typedef int16_t lv_coord_t;
typedef struct _lv_obj_t lv_obj_t;
typedef struct _lv_disp_t lv_disp_t;
typedef struct _lv_timer_t lv_timer_t;
typedef struct _lv_font_t lv_font_t;
typedef uint32_t lv_style_selector_t;          /* part | state */

typedef union {
    struct { uint16_t green_h : 3; uint16_t red : 5; uint16_t blue : 5; uint16_t green_l : 3; } ch;
    uint16_t full;
} lv_color_t;                                  /* RGB565, bytes swapped (LV_COLOR_16_SWAP) */

typedef union { int32_t num; const void *ptr; lv_color_t color; } lv_style_value_t;
typedef struct { void *props; uint16_t prop_cnt; } lv_style_t;   /* 8.0.2: 8 bytes, see lv_style_init */

typedef struct _lv_event_t {                   /* layout confirmed in the firmware */
    lv_obj_t *target;
    lv_obj_t *current_target;
    lv_event_code_t code;                      /* 1 byte with -fshort-enums */
    void *user_data;
    void *param;
    struct _lv_event_t *prev;
    uint8_t deleted : 1;
} lv_event_t;

typedef void (*lv_event_cb_t)(lv_event_t *e);
typedef void (*lv_timer_cb_t)(lv_timer_t *t);

static inline lv_color_t lv_color_make(uint8_t r, uint8_t g, uint8_t b)
{
    lv_color_t c;
    c.ch.green_h = g >> 5; c.ch.red = r >> 3; c.ch.blue = b >> 3; c.ch.green_l = (g >> 2) & 7;
    return c;
}
static inline lv_color_t lv_color_hex(uint32_t c) { return lv_color_make(c >> 16, c >> 8, c); }
static inline lv_color_t lv_color_white(void) { return lv_color_make(255, 255, 255); }
static inline lv_color_t lv_color_black(void) { return lv_color_make(0, 0, 0); }

/* ---------------------------------------------------------------- display / screen */
lv_disp_t *lv_disp_get_default(void);
lv_obj_t *lv_disp_get_scr_act(lv_disp_t *disp);
lv_obj_t *lv_disp_get_layer_top(lv_disp_t *disp);
lv_coord_t lv_disp_get_hor_res(lv_disp_t *disp);
lv_coord_t lv_disp_get_ver_res(lv_disp_t *disp);
static inline lv_obj_t *lv_scr_act(void) { return lv_disp_get_scr_act(NULL); }
static inline lv_obj_t *lv_layer_top(void) { return lv_disp_get_layer_top(NULL); }

/* ---------------------------------------------------------------- objects */
lv_obj_t *lv_obj_create(lv_obj_t *parent);
void lv_obj_del(lv_obj_t *obj);
void lv_obj_clean(lv_obj_t *obj);
void lv_obj_set_pos(lv_obj_t *obj, lv_coord_t x, lv_coord_t y);
void lv_obj_set_size(lv_obj_t *obj, lv_coord_t w, lv_coord_t h);
void lv_obj_set_width(lv_obj_t *obj, lv_coord_t w);
void lv_obj_set_height(lv_obj_t *obj, lv_coord_t h);
lv_coord_t lv_obj_get_width(const lv_obj_t *obj);
lv_coord_t lv_obj_get_height(const lv_obj_t *obj);
void lv_obj_align(lv_obj_t *obj, lv_align_t align, lv_coord_t x_ofs, lv_coord_t y_ofs);
void lv_obj_align_to(lv_obj_t *obj, const lv_obj_t *base, lv_align_t align, lv_coord_t x_ofs, lv_coord_t y_ofs);
static inline void lv_obj_center(lv_obj_t *obj) { lv_obj_align(obj, LV_ALIGN_CENTER, 0, 0); }
void lv_obj_add_flag(lv_obj_t *obj, lv_obj_flag_t f);
void lv_obj_clear_flag(lv_obj_t *obj, lv_obj_flag_t f);
bool lv_obj_has_flag(const lv_obj_t *obj, lv_obj_flag_t f);
void lv_obj_add_state(lv_obj_t *obj, lv_state_t state);
void lv_obj_clear_state(lv_obj_t *obj, lv_state_t state);
void lv_obj_invalidate(const lv_obj_t *obj);
void lv_obj_update_layout(const lv_obj_t *obj);
lv_obj_t *lv_obj_get_parent(const lv_obj_t *obj);
lv_obj_t *lv_obj_get_child(const lv_obj_t *obj, int32_t id);
uint32_t lv_obj_get_child_cnt(const lv_obj_t *obj);
void lv_obj_set_parent(lv_obj_t *obj, lv_obj_t *parent);
lv_disp_t *lv_obj_get_disp(const lv_obj_t *obj);
void lv_obj_set_scroll_dir(lv_obj_t *obj, lv_dir_t dir);
void lv_obj_set_flex_flow(lv_obj_t *obj, uint32_t flow);
void lv_obj_set_flex_align(lv_obj_t *obj, uint32_t main_place, uint32_t cross_place, uint32_t track_place);
void lv_obj_set_layout(lv_obj_t *obj, uint32_t layout);

/* ---------------------------------------------------------------- styles */
void lv_style_init(lv_style_t *style);
void lv_style_reset(lv_style_t *style);
void lv_style_set_prop(lv_style_t *style, lv_style_prop_t prop, lv_style_value_t value);
void lv_obj_add_style(lv_obj_t *obj, lv_style_t *style, lv_style_selector_t selector);
void lv_obj_set_local_style_prop(lv_obj_t *obj, lv_style_prop_t prop, lv_style_value_t value, lv_style_selector_t selector);

static inline void yp3_style_num(lv_obj_t *o, lv_style_prop_t p, int32_t v, lv_style_selector_t s)
{ lv_style_value_t x = { .num = v }; lv_obj_set_local_style_prop(o, p, x, s); }
static inline void yp3_style_ptr(lv_obj_t *o, lv_style_prop_t p, const void *v, lv_style_selector_t s)
{ lv_style_value_t x = { .ptr = v }; lv_obj_set_local_style_prop(o, p, x, s); }
static inline void yp3_style_color(lv_obj_t *o, lv_style_prop_t p, lv_color_t v, lv_style_selector_t s)
{ lv_style_value_t x = { .num = 0 }; x.color = v; lv_obj_set_local_style_prop(o, p, x, s); }

#define lv_obj_set_style_bg_color(o, c, s)     yp3_style_color(o, LV_STYLE_BG_COLOR, c, s)
#define lv_obj_set_style_bg_opa(o, v, s)       yp3_style_num(o, LV_STYLE_BG_OPA, v, s)
#define lv_obj_set_style_text_color(o, c, s)   yp3_style_color(o, LV_STYLE_TEXT_COLOR, c, s)
#define lv_obj_set_style_text_font(o, f, s)    yp3_style_ptr(o, LV_STYLE_TEXT_FONT, f, s)
#define lv_obj_set_style_text_align(o, v, s)   yp3_style_num(o, LV_STYLE_TEXT_ALIGN, v, s)
#define lv_obj_set_style_radius(o, v, s)       yp3_style_num(o, LV_STYLE_RADIUS, v, s)
#define lv_obj_set_style_border_width(o, v, s) yp3_style_num(o, LV_STYLE_BORDER_WIDTH, v, s)
#define lv_obj_set_style_border_color(o, c, s) yp3_style_color(o, LV_STYLE_BORDER_COLOR, c, s)
#define lv_obj_set_style_border_opa(o, v, s)   yp3_style_num(o, LV_STYLE_BORDER_OPA, v, s)
#define lv_obj_set_style_pad_all(o, v, s)      do { yp3_style_num(o, LV_STYLE_PAD_TOP, v, s); yp3_style_num(o, LV_STYLE_PAD_BOTTOM, v, s); \
                                                    yp3_style_num(o, LV_STYLE_PAD_LEFT, v, s); yp3_style_num(o, LV_STYLE_PAD_RIGHT, v, s); } while (0)

/* ---------------------------------------------------------------- events / timers / memory */
struct _lv_event_dsc_t *lv_obj_add_event_cb(lv_obj_t *obj, lv_event_cb_t cb, lv_event_code_t filter, void *user_data);
lv_event_code_t lv_event_get_code(lv_event_t *e);
lv_obj_t *lv_event_get_target(lv_event_t *e);
void *lv_event_get_user_data(lv_event_t *e);
void *lv_event_get_param(lv_event_t *e);
int lv_event_send(lv_obj_t *obj, lv_event_code_t code, void *param);
static inline lv_obj_t *lv_event_get_current_target(lv_event_t *e) { return e->current_target; }

typedef struct _lv_indev_t lv_indev_t;
typedef struct { lv_coord_t x; lv_coord_t y; } lv_point_t;
lv_indev_t *lv_indev_get_act(void);                     /* the input device being processed */
void lv_indev_get_vect(const lv_indev_t *indev, lv_point_t *point);   /* movement since the last read */
void lv_indev_get_point(const lv_indev_t *indev, lv_point_t *point);  /* current touch position */

lv_timer_t *lv_timer_create(lv_timer_cb_t cb, uint32_t period_ms, void *user_data);
void lv_timer_del(lv_timer_t *timer);
/* lv_timer_t layout is unverified in this build: get state in timer callbacks with yp3_page_state()/tb_state(). */
uint32_t lv_tick_get(void);
uint32_t lv_tick_elaps(uint32_t prev_tick);
void *lv_mem_alloc(size_t size);
void lv_mem_free(void *p);                     /* 40 KiB pool shared with the stock UI: keep apps small */

/* ---------------------------------------------------------------- widgets */
lv_obj_t *lv_label_create(lv_obj_t *parent);
void lv_label_set_text(lv_obj_t *label, const char *text);
void lv_label_set_text_fmt(lv_obj_t *label, const char *fmt, ...);
void lv_label_set_text_static(lv_obj_t *label, const char *text);
void lv_label_set_long_mode(lv_obj_t *label, uint8_t mode);
void lv_label_set_recolor(lv_obj_t *label, bool en);
char *lv_label_get_text(const lv_obj_t *label);

lv_obj_t *lv_btn_create(lv_obj_t *parent);

lv_obj_t *lv_btnmatrix_create(lv_obj_t *parent);
void lv_btnmatrix_set_map(lv_obj_t *obj, const char *map[]);
uint16_t lv_btnmatrix_get_selected_btn(const lv_obj_t *obj);
const char *lv_btnmatrix_get_btn_text(const lv_obj_t *obj, uint16_t btn_id);
#define LV_BTNMATRIX_BTN_NONE 0xFFFF

lv_obj_t *lv_textarea_create(lv_obj_t *parent);
void lv_textarea_add_text(lv_obj_t *obj, const char *txt);
void lv_textarea_add_char(lv_obj_t *obj, uint32_t c);
void lv_textarea_del_char(lv_obj_t *obj);
void lv_textarea_set_text(lv_obj_t *obj, const char *txt);
const char *lv_textarea_get_text(const lv_obj_t *obj);
void lv_textarea_set_one_line(lv_obj_t *obj, bool en);
void lv_textarea_set_max_length(lv_obj_t *obj, uint32_t num);
void lv_textarea_set_accepted_chars(lv_obj_t *obj, const char *list);

lv_obj_t *lv_keyboard_create(lv_obj_t *parent);
void lv_keyboard_set_textarea(lv_obj_t *kb, lv_obj_t *ta);

lv_obj_t *lv_bar_create(lv_obj_t *parent);
void lv_bar_set_range(lv_obj_t *obj, int32_t min, int32_t max);
void lv_bar_set_value(lv_obj_t *obj, int32_t value, uint8_t anim);
lv_obj_t *lv_img_create(lv_obj_t *parent);
void lv_img_set_src(lv_obj_t *obj, const void *src);
lv_obj_t *lv_roller_create(lv_obj_t *parent);
void lv_roller_set_options(lv_obj_t *obj, const char *options, uint8_t mode);
uint16_t lv_roller_get_selected(const lv_obj_t *obj);
lv_obj_t *lv_dropdown_create(lv_obj_t *parent);
uint16_t lv_dropdown_get_selected(const lv_obj_t *obj);
lv_obj_t *lv_switch_create(lv_obj_t *parent);
lv_obj_t *lv_led_create(lv_obj_t *parent);

extern const lv_font_t lv_font_montserrat_16;  /* the only upstream font in the image (ASCII + symbols) */
extern const lv_font_t yp3_font_digits_12;     /* stock digit fonts: only "-./0123456789:" */
extern const lv_font_t yp3_font_digits_21;

/* Display: 128 x 160 portrait (hard-coded in the board config, literal 0x00A00080 at 0xD1B73C).
 * The stock battery icon sits on the top layer at roughly x 104-127, y 0-11. */
#define YP3_SCREEN_W 128
#define YP3_SCREEN_H 160

/* ---------------------------------------------------------------- firmware services (notes/framework.md) */
int printf(const char *fmt, ...);                        /* ROM debug log (UART), harmless if unconnected */
void *memcpy(void *dst, const void *src, size_t n);
void *memset(void *dst, int val, size_t n);
size_t strlen(const char *s);
void delay_ms(uint32_t ms);                              /* blocks the view task: keep it short */
const char *lang_str(int id);                            /* localized UI string */

/* FatFs (exFAT build). The card is already mounted as "0:". */
typedef struct { uint8_t opaque[600]; } FIL;             /* oversized on purpose; allocate on the heap */
typedef struct { uint8_t opaque[600]; } DIR;
typedef unsigned int UINT;
typedef int FRESULT;                                     /* 0 = FR_OK */
#define FA_READ 0x01
#define FA_WRITE 0x02
#define FA_OPEN_EXISTING 0x00
#define FA_CREATE_ALWAYS 0x08
FRESULT f_open(FIL *fp, const char *path, uint8_t mode);
FRESULT f_close(FIL *fp);
FRESULT f_read(FIL *fp, void *buf, UINT btr, UINT *br);
FRESULT f_write(FIL *fp, const void *buf, UINT btw, UINT *bw);

/* ---------------------------------------------------------------- app <-> page framework
 * The app replaces the Alarm page (main menu item 6, page 0x1E), whose presenter opens it without
 * any card or media-database checks. Its entry runs in the view task (view_page_create, 0xD47940)
 * right after the old page was cleaned, builds its UI on lv_scr_act() and returns 0. The page's
 * reply-table entry points at sdk/lib (yp3_reply), so the presenter's alarm updates never reach
 * stock code that would read app state. Everything on the screen is deleted when the page is left. */
#define YP3_APP_PAGE 0x1E
void view_send_to_pstr(uint16_t page, uint16_t grp, uint16_t ctrl, uint16_t event);

static inline void *yp3_page_begin(size_t state_size)  /* returns zeroed app state, NULL on failure */
{
    if (state_size < 0x50) state_size = 0x50;            /* the framework expects at least 0x50 bytes */
    void *st = lv_mem_alloc(state_size);
    if (!st) return NULL;
    memset(st, 0, state_size);
    uint8_t *view_ctx = *(uint8_t **)0x0081CA78;
    *(void **)(view_ctx + (0x24 + YP3_APP_PAGE) * 4) = st;
    return st;
}
static inline void *yp3_page_state(void)
{
    return *(void **)(*(uint8_t **)0x0081CA78 + (0x24 + YP3_APP_PAGE) * 4);
}
/* Same message the stock Alarm Back button sends (0xD4ACD4): page 0x1E, grp 1, ctrl 0, event 0x14. */
static inline void yp3_exit_to_menu(void) { view_send_to_pstr(YP3_APP_PAGE, 1, 0, 0x14); }

/* ---------------------------------------------------------------- app header */
#define YP3_APP_MAGIC 0x50415059u              /* "YPAP" */
struct yp3_app_header {
    uint32_t magic;
    uint16_t sdk_version;
    uint16_t header_size;
    int (*entry)(void);                        /* return 0 = page created */
    const char *name;
    void (*reply)(void);                       /* reply-table stub (sdk/lib/reply.S) */
};
void yp3_reply_entry(void);

#define YP3_APP(app_name, entry_fn) \
    __attribute__((section(".yp3_header"), used)) \
    const struct yp3_app_header yp3_app_header = { \
        YP3_APP_MAGIC, 2, sizeof(struct yp3_app_header), entry_fn, app_name, yp3_reply_entry }
