/* Album art for the Now Playing app: the ID3v2 APIC/PIC picture of the current track, decoded with the
 * firmware's Pictures-viewer JPEG decoder (notes/album-art.md) into a small RGB565 image. */
#pragma once
#include "toolbox.h"

#define MUSIC_ART_SIZE 72

typedef struct {                 /* lv_img_dsc_t (LVGL 8.0): header bits cf:5 zero:3 reserved:2 w:11 h:11 */
    uint32_t header;
    uint32_t data_size;
    const uint8_t *data;
} music_img_dsc_t;

struct music_art {
    music_img_dsc_t dsc;
    uint16_t *px;                /* MUSIC_ART_SIZE^2 pixels, FreeRTOS heap; NULL until the first cover */
    uint32_t avg;                /* average colour of the cover, 0xRRGGBB */
};

struct music_tags {              /* from the ID3v2 tag, UTF-8, "" when missing */
    char title[96];
    char artist[64];
};

/* Reads the ID3v2 tag of the file at path (a media-DB path, "0:\\..."): fills tags (if not NULL) and decodes
 * the cover into a->px. No LVGL calls: it runs in the Music app's worker task (blocking FatFs reads and the
 * JPEG decode must stay off the watchdog-checked ViewTask). Returns early (false) once *abort is set.
 * False when there is no usable cover (no tag, PNG, low memory...); tags may still have been filled. */
bool music_art_decode(struct music_art *a, const char *path, volatile const uint8_t *abort, struct music_tags *tags);
void music_art_show(struct music_art *a, lv_obj_t *img);    /* view task, after a successful decode */
void music_art_clear(lv_obj_t *img);
void music_art_free(struct music_art *a);                   /* the img must not be drawn afterwards */
