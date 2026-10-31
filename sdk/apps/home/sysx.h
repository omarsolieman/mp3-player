/* Once-per-boot extras for the home build: a second LVGL pool and an SD-card log (sysx.c). */
#pragma once
#include <stdint.h>
#include <stdbool.h>

struct mem_mon {                                 /* lv_mem_monitor_t (8.0.2; 0xD77B3C fills +0, +8, +12, +24, +25) */
    uint32_t total, free_cnt, free_size, free_biggest, used_cnt, max_used;
    uint8_t used_pct, frag_pct;
};

void sysx_install(void);                         /* idempotent: the first call after boot does the work */
void sysx_mem(struct mem_mon *m);                /* lv_mem_monitor over both pools */
uint32_t sysx_heap_free(void);                   /* FreeRTOS heap */
uint32_t sysx_heap_min(void);                    /* lowest sysx_heap_free() reading since boot */
void sysx_session(bool start);                   /* Music opened / closed: the crash marker (MUSIC.RUN) */
void sysx_log(const char *fmt, ...);             /* one line to 0:/MUSIC.LOG (buffered; a task writes it) */
