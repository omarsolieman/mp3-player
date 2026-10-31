/* Toolbox plug-in API, home-screen variant (apps/dev_home, built with `build.py --home`).
 * Same API as apps/toolbox/toolbox.h, so the Toolbox apps (one .c file each, defining TB_APP(...))
 * build here unchanged. The launcher (main.c) is the player's home screen (page 1): it shows the stock
 * features and the registered apps, opens one app at a time on the 128x160 screen and owns its
 * lifetime: state is allocated zeroed before build() and freed after close().
 *
 * Rules for apps (see also sdk/include/yp3.h and README.md):
 *  - no writable globals or statics; keep everything in the state block, get it with tb_state()
 *  - build the UI on `root` (128x160, already styled dark with white montserrat_16 text)
 *  - delete every lv_timer you create in close(); the launcher calls it when the app is left,
 *    including when the user leaves the home page (e.g. a stock popup changes the page)
 *  - never delete the object that is sending the current event; use tb_back_to_launcher()
 *  - fonts: lv_font_montserrat_16 (ASCII) and yp3_font_digits_12 / _21 ("-./0-9:" only)
 *  - the stock battery icon covers x >= 104, y < 12 on top of everything. The other home status
 *    labels (clock, card, Bluetooth) are hidden while an app is open (see notes/home.md). */
#pragma once
#include "yp3.h"

#define TB_W 128
#define TB_H 160
#define TB_HEADER_H 24          /* tb_header() row: "<" button + title */
#define TB_MARGIN 2

struct tb_app {
    const char *name;           /* launcher button text */
    uint32_t color;             /* launcher button colour, 0xRRGGBB */
    uint16_t state_size;        /* bytes of zeroed state passed to build() */
    void (*build)(lv_obj_t *root, void *state);
    void (*close)(void *state); /* optional: delete timers etc. Objects are deleted by the launcher */
};

/* order: launcher position (sorted as text, use two digits: 10, 20, ...); id: C identifier */
#define TB_APP(order, id, ...) \
    __attribute__((section(".tb_apps." #order), used)) \
    const struct tb_app tb_app_##id = { __VA_ARGS__ }

const void *tb_font_small(void);                /* small UI text font (ui_fonts.c), montserrat_16 if none */
const void *tb_font_icons(void);                /* icon font (ICON_* in ui_fonts.h), NULL if none */
void *tb_state(void);                         /* state of the open app, NULL if none */
void tb_back_to_launcher(void);               /* safe to call from any event callback */
uint32_t tb_random(void);                     /* xorshift32, seeded from lv_tick_get() */

void tb_style_box(lv_obj_t *o, uint32_t bg, int radius);   /* opaque, no border/padding/scrolling */
lv_obj_t *tb_button(lv_obj_t *parent, const char *text, uint32_t bg,
                    lv_coord_t w, lv_coord_t h, lv_event_cb_t cb);
lv_obj_t *tb_header(lv_obj_t *root, const char *title);    /* returns the title label */
void tb_style_keypad(lv_obj_t *btnmatrix);                 /* dark keys, blue when pressed */
size_t tb_strlen(const char *s);
