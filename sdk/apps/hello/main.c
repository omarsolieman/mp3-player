/* Hello app: replaces the Ebook list page. A counter button, and a Back button that returns to
 * the main menu the same way the stock pages do. App state lives in the page slot (yp3_page_begin). */
#include "yp3.h"

struct hello {
    lv_obj_t *count_label;
    int taps;
};

static void count_cb(lv_event_t *e)
{
    struct hello *st = yp3_page_state();
    (void)e;
    if (!st) return;
    st->taps++;
    lv_label_set_text_fmt(st->count_label, "Taps: %d", st->taps);
}

static void back_cb(lv_event_t *e)
{
    (void)e;
    yp3_exit_to_menu();
}

static lv_obj_t *button(lv_obj_t *parent, const char *text, lv_color_t bg)
{
    lv_obj_t *btn = lv_btn_create(parent);
    lv_obj_set_size(btn, 120, 44);
    lv_obj_set_style_bg_color(btn, bg, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(btn, 8, LV_PART_MAIN);
    lv_obj_t *label = lv_label_create(btn);
    lv_label_set_text(label, text);
    lv_obj_center(label);
    return btn;
}

static int app_main(void)
{
    struct hello *st = yp3_page_begin(sizeof(struct hello));
    if (!st) return -1;

    lv_obj_t *scr = lv_scr_act();
    lv_obj_t *page = lv_obj_create(scr);
    lv_obj_set_size(page, lv_disp_get_hor_res(NULL), lv_disp_get_ver_res(NULL));
    lv_obj_set_pos(page, 0, 0);
    lv_obj_clear_flag(page, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(page, lv_color_hex(0x102030), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(page, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_text_color(page, lv_color_white(), LV_PART_MAIN);
    lv_obj_set_style_text_font(page, &lv_font_montserrat_16, LV_PART_MAIN);

    lv_obj_t *title = lv_label_create(page);
    lv_label_set_text(title, "Hello from the YP3 SDK!");
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 16);

    st->count_label = lv_label_create(page);
    lv_label_set_text(st->count_label, "Taps: 0");
    lv_obj_align(st->count_label, LV_ALIGN_CENTER, 0, -20);

    lv_obj_t *tap = button(page, "Tap me", lv_color_hex(0x2a7de1));
    lv_obj_align(tap, LV_ALIGN_CENTER, 0, 30);
    lv_obj_add_event_cb(tap, count_cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *back = button(page, "Back", lv_color_hex(0xc0392b));
    lv_obj_align(back, LV_ALIGN_BOTTOM_MID, 0, -12);
    lv_obj_add_event_cb(back, back_cb, LV_EVENT_CLICKED, NULL);
    return 0;
}

YP3_APP("Hello", app_main);
