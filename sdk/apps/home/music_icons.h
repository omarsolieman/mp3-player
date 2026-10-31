/* Icons for the Now Playing app (generated: sdk/tools/gen_icons.py -> music_icons.c). */
#pragma once
#include <stdint.h>

typedef struct { uint32_t header; uint32_t data_size; const uint8_t *data; } music_icon_t;   /* lv_img_dsc_t */

extern const music_icon_t music_icon_play, music_icon_pause, music_icon_next, music_icon_prev,
    music_icon_back, music_icon_note;
