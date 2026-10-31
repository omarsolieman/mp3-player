/* Arabic shaping + visual ordering for the Music app's font (music_font.h), and the RAM lv_font_t.
 * Shaping: each letter takes its isolated/final/initial/medial presentation form from its neighbours (dual-
 * joining letters connect on both sides, right-joining ones only to the previous letter); lam + alef becomes a
 * ligature; harakat are dropped. Ordering (a small subset of the Unicode bidi algorithm): the first strong
 * letter sets the paragraph direction; neutrals between two letters of one direction take it, other neutrals
 * take the paragraph's; Arabic runs are reversed, Latin/digit runs keep their order, and in a right-to-left
 * paragraph the runs are laid out from the right. Brackets in right-to-left runs are mirrored. */
#include "music_font.h"

#define MAX_CP 192

enum { D_N, D_L, D_R };                  /* neutral, left-to-right, right-to-left */

static const music_ar_form_t *find_form(uint32_t cp)
{
    int lo = 0, hi = (int)music_ar_forms_n - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (music_ar_forms[mid].base == cp) return &music_ar_forms[mid];
        if (music_ar_forms[mid].base < cp) lo = mid + 1; else hi = mid - 1;
    }
    return 0;
}

static uint16_t extra_pua(uint32_t cp)
{
    for (uint16_t i = 0; i < music_ar_extra_n; i++) if (music_ar_extra[i].cp == cp) return music_ar_extra[i].pua;
    return 0;
}

static bool transparent(uint32_t cp)
{
    return (cp >= 0x610 && cp <= 0x61A) || (cp >= 0x64B && cp <= 0x65F) || cp == 0x670 || (cp >= 0x6D6 && cp <= 0x6ED);
}

static bool is_arabic(uint32_t cp)
{
    return (cp >= 0x600 && cp <= 0x6FF) || (cp >= 0xFB50 && cp <= 0xFDFF) || (cp >= 0xFE70 && cp <= 0xFEFF);
}

/* Joining behaviour of a (non-transparent) code point: does it connect to the next / previous letter? */
static bool joins_next(uint32_t cp)
{
    if (cp == 0x640) return true;                       /* tatweel */
    const music_ar_form_t *f = find_form(cp);
    return f && f->initial;
}

static bool joins_prev(uint32_t cp)
{
    if (cp == 0x640) return true;
    const music_ar_form_t *f = find_form(cp);
    return f && f->final;
}

static uint32_t utf8_next(const char **ps)
{
    const uint8_t *s = (const uint8_t *)*ps;
    uint32_t c = *s++;
    if (c >= 0xF0 && (s[0] & 0xC0) == 0x80 && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80) {
        c = (c & 7) << 18 | (uint32_t)(s[0] & 0x3F) << 12 | (uint32_t)(s[1] & 0x3F) << 6 | (s[2] & 0x3F); s += 3;
    } else if (c >= 0xE0 && (s[0] & 0xC0) == 0x80 && (s[1] & 0xC0) == 0x80) {
        c = (c & 15) << 12 | (uint32_t)(s[0] & 0x3F) << 6 | (s[1] & 0x3F); s += 2;
    } else if (c >= 0xC0 && (s[0] & 0xC0) == 0x80) {
        c = (c & 31) << 6 | (s[0] & 0x3F); s += 1;
    } else if (c >= 0x80) c = '?';
    *ps = (const char *)s;
    return c;
}

static uint32_t put(char *out, uint32_t k, uint32_t cap, uint32_t c)
{
    uint32_t n = c < 0x80 ? 1 : c < 0x800 ? 2 : c < 0x10000 ? 3 : 4;
    if (k + n >= cap) return k;
    if (n == 1) out[k++] = (char)c;
    else if (n == 2) { out[k++] = (char)(0xC0 | c >> 6); out[k++] = (char)(0x80 | (c & 0x3F)); }
    else if (n == 3) { out[k++] = (char)(0xE0 | c >> 12); out[k++] = (char)(0x80 | (c >> 6 & 0x3F)); out[k++] = (char)(0x80 | (c & 0x3F)); }
    else { out[k++] = (char)(0xF0 | c >> 18); out[k++] = (char)(0x80 | (c >> 12 & 0x3F)); out[k++] = (char)(0x80 | (c >> 6 & 0x3F)); out[k++] = (char)(0x80 | (c & 0x3F)); }
    return k;
}

static uint32_t mirror(uint32_t c)
{
    switch (c) {
    case '(': return ')'; case ')': return '(';
    case '[': return ']'; case ']': return '[';
    case '{': return '}'; case '}': return '{';
    case '<': return '>'; case '>': return '<';
    default: return c;
    }
}

/* Cyrillic -> Latin letters (the fonts have no Cyrillic): Russian/Ukrainian transliteration, other code points
 * unchanged. U+0410..U+044F in alphabet order, then the few extra letters. */
static const char *const cyr[64] = {
    "A", "B", "V", "G", "D", "E", "Zh", "Z", "I", "Y", "K", "L", "M", "N", "O", "P",
    "R", "S", "T", "U", "F", "Kh", "Ts", "Ch", "Sh", "Sch", "", "Y", "", "E", "Yu", "Ya",
    "a", "b", "v", "g", "d", "e", "zh", "z", "i", "y", "k", "l", "m", "n", "o", "p",
    "r", "s", "t", "u", "f", "kh", "ts", "ch", "sh", "sch", "", "y", "", "e", "yu", "ya",
};

static const char *cyr_extra(uint32_t c)
{
    switch (c) {
    case 0x401: case 0x404: return "E";          /* Yo, Ukrainian Ye */
    case 0x451: case 0x454: return "e";
    case 0x406: case 0x407: return "I";          /* Ukrainian I, Yi */
    case 0x456: case 0x457: return "i";
    case 0x490: return "G";
    case 0x491: return "g";
    default: return 0;
    }
}

bool music_has_cyrillic(const char *s)
{
    for (; *s; s++) if ((uint8_t)*s == 0xD0 || (uint8_t)*s == 0xD1 || (uint8_t)*s == 0xD2) return true;
    return false;
}

void music_translit(const char *s, char *out, uint32_t cap)
{
    uint32_t k = 0;
    while (*s) {
        const char *at = s;
        uint32_t c = utf8_next(&s);
        const char *r = c >= 0x410 && c <= 0x44F ? cyr[c - 0x410] : cyr_extra(c);
        if (r) { while (*r && k + 1 < cap) out[k++] = *r++; continue; }
        if (c >= 0x400 && c <= 0x4FF) { if (k + 1 < cap) out[k++] = '?'; continue; }
        uint32_t n = (uint32_t)(s - at);                 /* anything else: copied as it was */
        if (k + n >= cap) break;
        while (at < s) out[k++] = *at++;
    }
    out[k < cap ? k : cap - 1] = 0;
}

bool music_ar_has(const char *s)
{
    while (*s) if (is_arabic(utf8_next(&s))) return true;
    return false;
}

void music_ar_shape(const char *s, char *out, uint32_t cap)
{
    uint16_t in[MAX_CP], vis[MAX_CP];            /* 16-bit: ~1 KiB of ViewTask stack instead of 1.8 */
    uint8_t dir[MAX_CP];
    uint32_t n = 0, m = 0;
    while (*s && n < MAX_CP) {
        uint32_t c = utf8_next(&s);
        if (c > 0xFFFF) c = '?';                         /* outside the BMP: no glyph for it anyway */
        if (!transparent(c)) in[n++] = (uint16_t)c;
    }
    /* shape (logical order) */
    for (uint32_t i = 0; i < n; i++) {
        uint32_t c = in[i];
        const music_ar_form_t *f = find_form(c);
        bool prev = i > 0 && joins_next(in[i - 1]) && joins_prev(c);
        if (c == 0x644 && i + 1 < n) {                   /* lam + alef ligature */
            const music_ar_lig_t *lig = 0;
            for (uint16_t k = 0; k < music_ar_ligs_n; k++) if (music_ar_ligs[k].alef == in[i + 1]) lig = &music_ar_ligs[k];
            if (lig) {
                vis[m] = prev && lig->final ? lig->final : lig->isolated;
                dir[m++] = D_R;
                i++;
                continue;
            }
        }
        if (f) {
            bool next = i + 1 < n && joins_next(c) && joins_prev(in[i + 1]);
            uint16_t g = prev && next && f->medial ? f->medial : prev && f->final ? f->final
                       : next && f->initial ? f->initial : f->isolated;
            if (!g) g = f->isolated ? f->isolated : f->final;
            if (g) { vis[m] = g; dir[m++] = D_R; }
            continue;
        }
        uint16_t e = extra_pua(c);
        if (e) {                                         /* Arabic digits read left to right, like numbers */
            vis[m] = e;
            dir[m++] = (c >= 0x660 && c <= 0x669) ? D_L : D_R;
            continue;
        }
        if (is_arabic(c)) continue;                     /* no glyph */
        vis[m] = (uint16_t)c;
        dir[m++] = ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c >= 0xC0) ? D_L : D_N;
    }
    /* paragraph direction and neutrals */
    uint8_t para = D_L;
    for (uint32_t i = 0; i < m; i++) if (dir[i] != D_N) { para = dir[i]; break; }
    for (uint32_t i = 0; i < m;) {
        if (dir[i] != D_N) { i++; continue; }
        uint32_t j = i;
        while (j < m && dir[j] == D_N) j++;
        uint8_t before = i ? dir[i - 1] : para, after = j < m ? dir[j] : para;
        uint8_t d = before == after ? before : para;
        for (uint32_t k = i; k < j; k++) dir[k] = d;
        i = j;
    }
    /* runs -> visual order */
    uint32_t k = 0;
    if (para == D_R) {
        for (uint32_t end = m; end > 0;) {
            uint32_t start = end;
            while (start > 0 && dir[start - 1] == dir[end - 1]) start--;
            if (dir[end - 1] == D_R) for (uint32_t i = end; i > start; i--) k = put(out, k, cap, mirror(vis[i - 1]));
            else for (uint32_t i = start; i < end; i++) k = put(out, k, cap, vis[i]);
            end = start;
        }
    } else {
        for (uint32_t start = 0; start < m;) {
            uint32_t end = start;
            while (end < m && dir[end] == dir[start]) end++;
            if (dir[start] == D_R) for (uint32_t i = end; i > start; i--) k = put(out, k, cap, mirror(vis[i - 1]));
            else for (uint32_t i = start; i < end; i++) k = put(out, k, cap, vis[i]);
            start = end;
        }
    }
    out[k < cap ? k : cap - 1] = 0;
}

#ifndef MUSIC_HOST
#include "toolbox.h"

#define FONT_GET_GLYPH_DSC 0x00D75FDD            /* lv_font_get_glyph_dsc_fmt_txt (montserrat_16's) */
#define FONT_GET_GLYPH_BITMAP 0x00D75FAD         /* lv_font_get_bitmap_fmt_txt */

struct ram_font {
    struct {                                     /* lv_font_t, 0x18 bytes */
        uint32_t get_glyph_dsc, get_glyph_bitmap;
        int16_t line_height, base_line;
        uint8_t subpx;
        int8_t underline_position, underline_thickness, pad;
        const void *dsc, *user_data;
    } font;
    struct {                                     /* lv_font_fmt_txt_dsc_t */
        const uint8_t *bitmap;
        const music_glyph_dsc_t *glyphs;
        const music_cmap_t *cmaps;
        const void *kern_dsc;
        uint16_t kern_scale;
        uint16_t bits;                           /* cmap_num:9 bpp:4 kern_classes:1 bitmap_format:2 */
        void *cache;
    } dsc;
    uint32_t cache[2];                           /* last_letter, last_glyph_id */
};
_Static_assert(sizeof(((struct ram_font *)0)->font) == 0x18, "lv_font_t");
_Static_assert(__builtin_offsetof(struct ram_font, dsc) + 0x14 == __builtin_offsetof(struct ram_font, dsc.cache), "dsc.cache");

void *ui_font_create(const ui_font_src_t *src)
{
    struct ram_font *f = lv_mem_alloc(sizeof(*f));
    if (!f) return 0;
    memset(f, 0, sizeof(*f));
    f->font.get_glyph_dsc = FONT_GET_GLYPH_DSC;
    f->font.get_glyph_bitmap = FONT_GET_GLYPH_BITMAP;
    f->font.line_height = src->line_height;
    f->font.base_line = src->base_line;
    f->font.dsc = &f->dsc;
    f->dsc.bitmap = src->bitmap;
    f->dsc.glyphs = src->glyphs;
    f->dsc.cmaps = src->cmaps;
    f->dsc.bits = (uint16_t)(src->cmap_num | 4 << 9);   /* 4 bpp, no kerning, plain bitmaps */
    f->dsc.cache = f->cache;
    return f;
}

void ui_font_free(void *font)
{
    if (font) lv_mem_free(font);
}

void *music_font_create(void)
{
    ui_font_src_t src = { music_font_data.bitmap, music_font_data.glyphs, music_font_cmaps, 3,
                          music_font_data.line_height, music_font_data.base_line };
    return ui_font_create(&src);
}
#endif
