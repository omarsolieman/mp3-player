/* Album art: find the ID3v2 picture frame with FatFs, decode it with the firmware's JPEG decoder.
 *
 * Decoder (notes/album-art.md section 2, checked against the stock caller JpegDecInit 0xD34134):
 *   jd_prepare(jd, in, pool, pool_size, device, mode)  mode 1 = skip APP1 (no EXIF-thumbnail search)
 *   jd_decomp(jd, out, scale)                          scale 0..3 = 1/1..1/8, RGB565 not byte-swapped
 *   in(jd, buf, n):  buf != NULL: read n bytes; buf == NULL: skip n bytes. Returns the count done.
 *   out(jd, bmp, rect): one block of rect->right-left+1 x bottom-top+1 pixels; return 0 to abort.
 * The JDEC is 0x118 bytes plus a vendor block up to 0x11C (the stock one sits at ctx+0x4064 of a 0x4180 ctx);
 * jd_prepare keeps +0xB8/+0xBC, which the stock code points at its strip buffer and flush callback.
 * Everything is allocated from the FreeRTOS heap (os_calloc), never the 40 KiB LVGL pool. */
#include "music_art.h"
#include "files.h"

#define JDEC_SIZE 0x120
#define POOL_SIZE 0x1000
#define HEAD_CAP 256                     /* APIC header bytes we look at (encoding, MIME, type, description) */
#define HEAP_FLOOR (50 * 1024)                 /* the worker never takes the FreeRTOS heap below this: Bluetooth
                                                * playback crashed when a load took it to ~43 KiB (MUSIC.LOG,
                                                * 2026-10-31). Wired playback leaves ~63 KiB, Bluetooth ~46-54 */
#define FATFS_OPEN 0x460                       /* FatFs's own LFN buffer per open */
#define CF_TRUE_COLOR 4
#define YIELD_BYTES 8192

typedef struct { uint16_t left, right, top, bottom; } jrect_t;
typedef unsigned (*jd_in_fn)(void *jd, uint8_t *buf, unsigned n);
typedef int (*jd_out_fn)(void *jd, void *bmp, jrect_t *rect);

int jd_prepare(void *jd, jd_in_fn in, void *pool, unsigned sz_pool, void *dev, int mode);
int jd_decomp(void *jd, jd_out_fn out, uint8_t scale);
void *os_calloc(uint32_t n, uint32_t size);
void vPortFree(void *p);
uint32_t xPortGetFreeHeapSize(void);
void os_sleep_ms(uint32_t ms);

#define JD_DEVICE(jd) (*(struct dev **)((uint8_t *)(jd) + 0x7C))
#define JD_WIDTH(jd) (*(uint16_t *)((uint8_t *)(jd) + 0x1C))
#define JD_HEIGHT(jd) (*(uint16_t *)((uint8_t *)(jd) + 0x1E))
#define JD_STRIP_BUF(jd) (*(void **)((uint8_t *)(jd) + 0xB8))
#define JD_STRIP_FLUSH(jd) (*(void **)((uint8_t *)(jd) + 0xBC))

struct dev {
    FIL *fp;
    uint32_t at, left;                   /* file position, bytes of the picture not read yet */
    uint32_t since_yield;
    uint16_t *px;
    uint32_t sw, sh;                     /* decoded (scaled) size */
    volatile const uint8_t *abort;
};

static void strip_flush_noop(void) {}

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static uint32_t syncsafe(const uint8_t *p) { return (uint32_t)(p[0] & 0x7F) << 21 | (p[1] & 0x7F) << 14 | (p[2] & 0x7F) << 7 | (p[3] & 0x7F); }

static bool read_at(FIL *fp, uint32_t pos, void *buf, unsigned n)
{
    UINT br = 0;
    return f_lseek(fp, pos) == 0 && f_read(fp, buf, n, &br) == 0 && br == n;
}

/* ID3 text (encoding byte first) -> NUL-terminated UTF-8, truncated at a character boundary. */
static void put_utf8(char *out, uint32_t cap, uint32_t *k, uint32_t cp)
{
    uint8_t b[4]; uint32_t n;
    if (cp < 0x80) { b[0] = (uint8_t)cp; n = 1; }
    else if (cp < 0x800) { b[0] = (uint8_t)(0xC0 | cp >> 6); b[1] = (uint8_t)(0x80 | (cp & 0x3F)); n = 2; }
    else if (cp < 0x10000) { b[0] = (uint8_t)(0xE0 | cp >> 12); b[1] = (uint8_t)(0x80 | (cp >> 6 & 0x3F)); b[2] = (uint8_t)(0x80 | (cp & 0x3F)); n = 3; }
    else { b[0] = (uint8_t)(0xF0 | cp >> 18); b[1] = (uint8_t)(0x80 | (cp >> 12 & 0x3F)); b[2] = (uint8_t)(0x80 | (cp >> 6 & 0x3F)); b[3] = (uint8_t)(0x80 | (cp & 0x3F)); n = 4; }
    if (*k + n >= cap) return;
    for (uint32_t i = 0; i < n; i++) out[(*k)++] = (char)b[i];
}

static void id3_text(const uint8_t *s, uint32_t n, char *out, uint32_t cap)
{
    uint32_t k = 0, i = 1;
    uint8_t enc = n ? s[0] : 0;
    if (enc == 0 || enc == 3) {
        for (; i < n && s[i]; i++) {
            if (enc == 3 || s[i] < 0x80) { if (k + 1 < cap) out[k++] = (char)s[i]; }
            else put_utf8(out, cap, &k, s[i]);
        }
        if (enc == 3) while (k && ((uint8_t)out[k - 1] & 0xC0) == 0x80) {   /* drop a cut multi-byte char */
            uint32_t j = k - 1; while (j && ((uint8_t)out[j] & 0xC0) == 0x80) j--;
            uint8_t lead = (uint8_t)out[j]; uint32_t need = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : 2;
            if (k - j >= need) break;
            k = j;
        }
    } else if (enc == 1 || enc == 2) {
        bool be = enc == 2;
        if (enc == 1 && i + 1 < n) {
            if (s[i] == 0xFF && s[i + 1] == 0xFE) { be = false; i += 2; }
            else if (s[i] == 0xFE && s[i + 1] == 0xFF) { be = true; i += 2; }
        }
        for (; i + 1 < n; i += 2) {
            uint32_t u = be ? (uint32_t)s[i] << 8 | s[i + 1] : (uint32_t)s[i + 1] << 8 | s[i];
            if (!u) break;
            if (u >= 0xD800 && u < 0xDC00 && i + 3 < n) {
                uint32_t lo = be ? (uint32_t)s[i + 2] << 8 | s[i + 3] : (uint32_t)s[i + 3] << 8 | s[i + 2];
                if (lo >= 0xDC00 && lo < 0xE000) { u = 0x10000 + ((u - 0xD800) << 10) + (lo - 0xDC00); i += 2; }
            }
            put_utf8(out, cap, &k, u);
        }
    }
    out[k] = 0;
}

/* Scans the ID3v2 tag at the start of the file: title (TIT2/TT2), artist (TPE1/TP1) and the picture
 * (APIC/PIC; a front cover, type 3, wins over other pictures; JPEG only). Tags with whole-tag
 * unsynchronisation are skipped. Returns true when a picture was found (pos/len = the image bytes). */
static bool id3_scan(FIL *fp, uint8_t *buf, struct music_tags *tags, uint32_t *pos, uint32_t *len)
{
    if (!read_at(fp, 0, buf, 10) || buf[0] != 'I' || buf[1] != 'D' || buf[2] != '3') return false;
    uint8_t ver = buf[3], flags = buf[5];
    if (ver < 2 || ver > 4 || (flags & 0x80)) return false;
    uint32_t end = 10 + syncsafe(buf + 6), p = 10;
    if (ver >= 3 && (flags & 0x40)) {                    /* extended header */
        if (!read_at(fp, 10, buf, 4)) return false;
        p += ver == 3 ? 4 + be32(buf) : syncsafe(buf);
    }
    bool found = false, cover = false;
    unsigned hdr = ver == 2 ? 6 : 10;
    while (p + hdr <= end) {
        if (!read_at(fp, p, buf, hdr) || buf[0] == 0) break;   /* padding */
        uint32_t size = ver == 2 ? (uint32_t)buf[3] << 16 | buf[4] << 8 | buf[5] : ver == 3 ? be32(buf + 4) : syncsafe(buf + 4);
        uint32_t body = p + hdr;
        if (size == 0 || body + size > end) break;
        bool v2 = ver == 2;
        bool pic = v2 ? buf[0] == 'P' && buf[1] == 'I' && buf[2] == 'C'
                      : buf[0] == 'A' && buf[1] == 'P' && buf[2] == 'I' && buf[3] == 'C';
        bool title = v2 ? buf[0] == 'T' && buf[1] == 'T' && buf[2] == '2'
                        : buf[0] == 'T' && buf[1] == 'I' && buf[2] == 'T' && buf[3] == '2';
        bool artist = v2 ? buf[0] == 'T' && buf[1] == 'P' && buf[2] == '1'
                         : buf[0] == 'T' && buf[1] == 'P' && buf[2] == 'E' && buf[3] == '1';
        bool plain = v2 || (buf[9] & (ver == 3 ? 0xC0 : 0x0F)) == 0;   /* no compression/encryption/unsync */
        unsigned n = size < HEAD_CAP ? size : HEAD_CAP, i;
        if (plain && (title || artist) && tags) {
            if (!read_at(fp, body, buf, n)) break;
            if (title) id3_text(buf, n, tags->title, sizeof(tags->title));
            else id3_text(buf, n, tags->artist, sizeof(tags->artist));
        } else if (plain && pic && !cover) {
            if (!read_at(fp, body, buf, n)) break;
            uint8_t enc = buf[0];
            if (v2) i = 4;                               /* enc, "JPG"/"PNG" */
            else { for (i = 1; i < n && buf[i]; i++) {} i++; }   /* enc, MIME\0 */
            uint8_t type = i < n ? buf[i] : 0;
            i++;
            if (enc == 1 || enc == 2) { while (i + 1 < n && (buf[i] || buf[i + 1])) i += 2; i += 2; }
            else { while (i < n && buf[i]) i++; i++; }
            if (i + 2 <= n && buf[i] == 0xFF && buf[i + 1] == 0xD8) {
                *pos = body + i;
                *len = size - i;
                found = true;
                cover = type == 3;
            }
        }
        p = body + size;
    }
    return found;
}

static unsigned in_cb(void *jd, uint8_t *buf, unsigned n)
{
    struct dev *d = JD_DEVICE(jd);
    if (*d->abort) return 0;                                  /* jd_* returns JDR_INP */
    if (n > d->left) n = d->left;
    if (d->since_yield >= YIELD_BYTES) { d->since_yield = 0; os_sleep_ms(1); }   /* let MediaTask run */
    d->since_yield += n;
    if (buf) {
        UINT br = 0;
        if (f_read(d->fp, buf, n, &br) != 0) return 0;
        d->at += br;
        d->left -= br;
        return br;
    }
    if (f_lseek(d->fp, d->at + n) != 0) return 0;
    d->at += n;
    d->left -= n;
    return n;
}

/* Nearest-neighbour resample of each decoded block into the MUSIC_ART_SIZE square, byte-swapped for
 * LV_COLOR_16_SWAP. Target pixel t maps to source pixel t * s / MUSIC_ART_SIZE. */
static int out_cb(void *jd, void *bmp, jrect_t *r)
{
    struct dev *d = JD_DEVICE(jd);
    if (*d->abort) return 0;                                  /* JDR_INTR */
    const uint16_t *src = bmp;
    uint32_t bw = (uint32_t)r->right - r->left + 1, N = MUSIC_ART_SIZE;
    uint32_t ty = ((uint32_t)r->top * N + d->sh - 1) / d->sh;
    for (; ty < N; ty++) {
        uint32_t sy = ty * d->sh / N;
        if (sy > r->bottom) break;
        uint32_t tx = ((uint32_t)r->left * N + d->sw - 1) / d->sw;
        for (; tx < N; tx++) {
            uint32_t sx = tx * d->sw / N;
            if (sx > r->right) break;
            uint16_t v = src[(sy - r->top) * bw + (sx - r->left)];
            d->px[ty * N + tx] = (uint16_t)(v >> 8 | v << 8);
        }
    }
    return 1;
}

void music_art_clear(lv_obj_t *img)
{
    lv_obj_add_flag(img, LV_OBJ_FLAG_HIDDEN);
}

void music_art_free(struct music_art *a)
{
    if (a->px) vPortFree(a->px);
    a->px = NULL;
}

void music_art_show(struct music_art *a, lv_obj_t *img)
{
    a->dsc.header = CF_TRUE_COLOR | (uint32_t)MUSIC_ART_SIZE << 10 | (uint32_t)MUSIC_ART_SIZE << 21;
    a->dsc.data_size = MUSIC_ART_SIZE * MUSIC_ART_SIZE * 2;
    a->dsc.data = (const uint8_t *)a->px;
    lv_img_set_src(img, &a->dsc);
    lv_obj_clear_flag(img, LV_OBJ_FLAG_HIDDEN);
    lv_obj_invalidate(img);
}

bool music_art_decode(struct music_art *a, const char *path, volatile const uint8_t *abort, struct music_tags *tags)
{
    bool ok = false;
    uint32_t heap = xPortGetFreeHeapSize();
    uint32_t tags_need = sizeof(FIL) + HEAD_CAP + FATFS_OPEN;
    uint32_t art_need = tags_need + JDEC_SIZE + POOL_SIZE + (a->px ? 0 : MUSIC_ART_SIZE * MUSIC_ART_SIZE * 2);
    if (heap < tags_need + HEAP_FLOOR) return false;   /* title/artist fall back to the DB name */
    bool art = heap >= art_need + HEAP_FLOOR;
    FIL *fp = os_calloc(1, sizeof(FIL));
    uint8_t *jd = os_calloc(1, (art ? JDEC_SIZE : 0) + HEAD_CAP);   /* the APIC header buffer follows the JDEC */
    void *pool = art ? os_calloc(1, POOL_SIZE) : NULL;
    if (art && !a->px) a->px = os_calloc(MUSIC_ART_SIZE * MUSIC_ART_SIZE, 2);
    if (!fp || !jd || (art && (!pool || !a->px))) goto out;
    if (f_open(fp, path, FA_READ | FA_OPEN_EXISTING) != 0) goto out;

    uint32_t pos, len;
    struct dev d = { fp, 0, 0, 0, a->px, 0, 0, abort };
    if (!art) {                                      /* tags only */
        id3_scan(fp, jd, tags, &pos, &len);
        f_close(fp);
        goto out;
    }
    if (id3_scan(fp, jd + JDEC_SIZE, tags, &pos, &len) && !*abort && f_lseek(fp, pos) == 0) {
        d.at = pos;
        d.left = len;
        JD_STRIP_BUF(jd) = jd + JDEC_SIZE;               /* never used with our out_cb; valid anyway */
        JD_STRIP_FLUSH(jd) = (void *)strip_flush_noop;
        if (jd_prepare(jd, in_cb, pool, POOL_SIZE, &d, 1) == 0) {
            uint32_t w = JD_WIDTH(jd), h = JD_HEIGHT(jd);
            uint8_t s = 1;                               /* 1/2 at least (notes/album-art.md: scale 0 risk) */
            while (s < 3 && (w >> (s + 1)) >= MUSIC_ART_SIZE && (h >> (s + 1)) >= MUSIC_ART_SIZE) s++;
            d.sw = (w + (1u << s) - 1) >> s;
            d.sh = (h + (1u << s) - 1) >> s;
            memset(a->px, 0, MUSIC_ART_SIZE * MUSIC_ART_SIZE * 2);
            ok = d.sw && d.sh && jd_decomp(jd, out_cb, s) == 0;
            if (ok) {                                    /* average colour, for the background tint */
                uint32_t r = 0, g = 0, b = 0, n = MUSIC_ART_SIZE * MUSIC_ART_SIZE;
                for (uint32_t i = 0; i < n; i++) {
                    uint16_t v = (uint16_t)(a->px[i] >> 8 | a->px[i] << 8);
                    r += v >> 11; g += v >> 5 & 0x3F; b += v & 0x1F;
                }
                a->avg = (r / n) << 19 | (g / n) << 10 | (b / n) << 3;
            }
        }
    }
    f_close(fp);
out:
    if (pool) vPortFree(pool);
    if (jd) vPortFree(jd);
    if (fp) vPortFree(fp);
    return ok && !*abort;
}
