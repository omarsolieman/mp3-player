/* The Music app's text font for Arabic (generated data: music_font.c from sdk/tools/gen_arabic_font.py) and the
 * Arabic shaper (music_ar.c). Types mirror the firmware's LVGL 8.0 fmt_txt layout, checked against
 * lv_font_montserrat_16 0xCD796C: lv_font_t {get_glyph_dsc 0xD75FDD, get_glyph_bitmap 0xD75FAD, i16 line_height,
 * i16 base_line, u8 subpx, i8 underline_position, i8 underline_thickness, pad, dsc, user_data}, dsc
 * {bitmap, glyph_dsc, cmaps, kern_dsc, u16 kern_scale, u16 cmap_num:9 bpp:4 kern_classes:1 bitmap_format:2,
 * cache* (RAM: {last_letter, last_glyph_id})}, 16-byte glyph descriptors, 20-byte cmaps. */
#pragma once
#include <stdint.h>
#include <stdbool.h>

typedef struct { uint32_t bitmap_index, adv_w; uint16_t box_w, box_h; int16_t ofs_x, ofs_y; } music_glyph_dsc_t;
typedef struct {
    uint32_t range_start;
    uint16_t range_length, glyph_id_start;
    const uint16_t *unicode_list;
    const void *glyph_id_ofs_list;
    uint16_t list_length;
    uint8_t type, pad;
} music_cmap_t;
typedef struct { const uint8_t *bitmap; const music_glyph_dsc_t *glyphs; int16_t line_height, base_line; } music_font_data_t;

typedef struct { uint16_t base, isolated, final, initial, medial; } music_ar_form_t;   /* PUA code points */
typedef struct { uint16_t alef, isolated, final; } music_ar_lig_t;                     /* lam + alef */
typedef struct { uint16_t cp, pua; } music_ar_extra_t;

extern const music_cmap_t music_font_cmaps[3];
extern const music_font_data_t music_font_data;
extern const music_ar_form_t music_ar_forms[];
extern const uint16_t music_ar_forms_n;
extern const music_ar_lig_t music_ar_ligs[];
extern const uint16_t music_ar_ligs_n;
extern const music_ar_extra_t music_ar_extra[];
extern const uint16_t music_ar_extra_n;

/* A generated font (music_font.c, ui_fonts.c): what ui_font_create() turns into an lv_font_t. */
typedef struct {
    const uint8_t *bitmap;
    const music_glyph_dsc_t *glyphs;
    const music_cmap_t *cmaps;
    uint16_t cmap_num;
    int16_t line_height, base_line;
} ui_font_src_t;

/* The lv_font_t lives in RAM (the glyph cache must be writable): ui_font_create() allocates it, the caller frees it
 * with ui_font_free() after every label using it has been deleted. music_font_create() = the Arabic font. */
void *ui_font_create(const ui_font_src_t *src);
void ui_font_free(void *font);
void *music_font_create(void);
#define music_font_free ui_font_free

/* True if s (UTF-8) contains Arabic letters. */
bool music_ar_has(const char *s);
/* Shapes Arabic in s (UTF-8) and writes it in visual order with the font's PUA code points to out (cap bytes,
 * always NUL-terminated). Latin/digit runs keep their order; an Arabic-first string is laid out right to left. */
void music_ar_shape(const char *s, char *out, uint32_t cap);
bool music_has_cyrillic(const char *s);
void music_translit(const char *s, char *out, uint32_t cap);   /* Cyrillic -> Latin */
