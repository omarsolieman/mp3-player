/* FatFs and LVGL declarations used by the Files app that yp3.h doesn't have.
 * Evidence for every layout and value: notes/fatfs.md. All symbols already exist in
 * sdk/syms/firmware.txt (FatFs) and sdk/syms/lvgl.txt (LVGL), so no extra syms file is needed. */
#pragma once
#include "toolbox.h"

/* ---------------------------------------------------------------- FatFs R0.13/0.14, exFAT build
 * yp3.h already has FIL, DIR (both opaque 600 bytes, real sizes 0x258 / 0x58), f_open, f_close,
 * f_read. Names and paths are UTF-8 (FF_LFN_UNICODE = 2), separators '/' or '\\', drive "0:". */
typedef struct {
    uint64_t fsize;          /* +0x00 file size (0 for folders) */
    uint16_t fdate;          /* +0x08 */
    uint16_t ftime;          /* +0x0A */
    uint8_t fattrib;         /* +0x0C AM_* bits */
    char altname[13];        /* +0x0D short 8.3 name */
    char fname[256];         /* +0x1A long name, UTF-8, NUL-terminated, "" = end of folder */
} FILINFO;                   /* 0x120 bytes: the firmware allocates exactly os_malloc(0x120) for one */

_Static_assert(__builtin_offsetof(FILINFO, fattrib) == 0x0C, "FILINFO.fattrib");
_Static_assert(__builtin_offsetof(FILINFO, fname) == 0x1A, "FILINFO.fname");
_Static_assert(sizeof(FILINFO) == 0x120, "FILINFO size");

#define AM_RDO 0x01
#define AM_HID 0x02
#define AM_SYS 0x04
#define AM_DIR 0x10
#define AM_ARC 0x20

#define FR_OK 0
#define FR_DISK_ERR 1
#define FR_NOT_READY 3
#define FR_NO_FILE 4
#define FR_NO_PATH 5
#define FR_INVALID_NAME 6
#define FR_INVALID_DRIVE 11
#define FR_NOT_ENABLED 12
#define FR_NO_FILESYSTEM 13
#define FR_NOT_ENOUGH_CORE 17
#define FR_TOO_MANY_OPEN_FILES 18

FRESULT f_lseek(FIL *fp, uint64_t ofs);          /* ofs in r2:r3, as the stock callers pass it */
FRESULT f_opendir(DIR *dp, const char *path);
FRESULT f_closedir(DIR *dp);
FRESULT f_readdir(DIR *dp, FILINFO *fno);        /* fno == NULL rewinds */

/* FIL.obj.objsize: the u64 file size at FIL+0x10 (f_size() in FatFs; f_read compares fptr +0x38 with it). */
static inline uint64_t fb_fil_size(const FIL *fp) { return *(const uint64_t *)((const uint8_t *)fp + 0x10); }

/* ---------------------------------------------------------------- LVGL 8.0.2 */
typedef struct { lv_coord_t x1, y1, x2, y2; } fb_area_t;      /* lv_area_t */
void lv_obj_get_coords(const lv_obj_t *obj, fb_area_t *coords);
uint16_t lv_font_get_glyph_width(const lv_font_t *font, uint32_t letter, uint32_t letter_next);
#define FB_TEXT_ALIGN_RIGHT 3                    /* lv_text_align_t: AUTO, LEFT, CENTER, RIGHT */
#define FB_LABEL_LONG_DOT 1
#define FB_LABEL_LONG_CLIP 4
