/* Once-per-boot extras, installed when Music first opens (sysx_install in music.c; deliberately not at boot):
 *
 *  1. A second LVGL pool. The firmware's pool is 40 KiB (lv_mem_init 0xD77B04: TLSF over 0x876000, handle in RAM
 *     0x81CFD0) and its out-of-memory assert spins until the task watchdog resets the player. lv_tlsf_add_pool
 *     0xD79228 adds a FreeRTOS-heap block to the same TLSF: allocations spill into it once the first pool is full
 *     (emulated against the firmware's TLSF, notes/lvgl.md). lv_mem_monitor only walks the first pool, so
 *     sysx_mem walks the second one with the monitor's own walker 0xD77AE3. The block is never freed.
 *  2. A log, 0:/MUSIC.LOG. Lines go to a ring buffer and a low-priority task appends them to the card, so the view
 *     task never waits for FatFs. LVGL's own warnings and errors come in through its print callback (RAM 0x81CFC8,
 *     called by 0xD77930 with the formatted line); on "Asserted" (the out-of-memory assert is next to spin) the
 *     callback waits up to a second for the task to write everything out.
 *
 *  State lives in one heap block reached through the print-callback pointer: a Thumb stub at its start (as in
 *  music_queue.c) passes the block to sysx_print, and the magic tells a later sysx_install it is already done.
 *  RAM is cleared on reboot, so the pointer never outlives the block. */
#include <stdarg.h>
#include "sysx.h"
#include "files.h"

#define PRINT_CB_PTR ((void *volatile *)0x0081CFC8)
#define TLSF_HANDLE (*(void *volatile *)0x0081CFD0)
#define MON_WALKER ((void *)0x00D77AE3)
#define MAGIC 0x58535953u                        /* "SYSX" */
#define RING 3072
#define LOG_PATH "0:/MUSIC.LOG"
#define LOG_MAX (256 * 1024)                     /* then the log starts over */
#define POOL_MAX 0x2000                          /* 8 KiB: Music used at most ~35 KiB of the LVGL pools; the
                                                  * FreeRTOS heap is tight while playing (Bluetooth: ~46 KiB) */
#define POOL_MIN 0x2000
#define HEAP_KEEP 0x20000                        /* left in the heap (measured idle): playback takes ~87 KiB */
#define LOG_STACK 0x300                          /* words */
#define LOG_START_MS 3000                        /* first card write this long after Music first opens */
#define FLUSH_MS 500                             /* events reach the card at most this often (and an assert at once);
                                                  * short, so the last moments before a crash are on the card */
#define LOG_OLD "0:/MUSIC.OLD"
#define RUN_PATH "0:/MUSIC.RUN"                  /* exists while a Music session is open: left over = it crashed */
#define FA_OPEN_ALWAYS 0x10
#define SYSX_VERBOSE 0                           /* 1: LVGL warnings too (many: missing glyphs); 0: LVGL errors only */

uint32_t xPortGetFreeHeapSize(void);
void *lv_tlsf_add_pool(void *tlsf, void *mem, uint32_t bytes);
void lv_tlsf_walk_pool(void *pool, void *walker, void *user);
void lv_mem_monitor(struct mem_mon *m);
int lv_vsnprintf(char *buf, uint32_t n, const char *fmt, va_list ap);
int lv_snprintf(char *buf, uint32_t n, const char *fmt, ...);
void *os_calloc(uint32_t n, uint32_t size);
void vPortFree(void *p);
void *os_task_create(void (*fn)(void *), void *arg, const char *name, uint32_t prio, uint32_t stack);
void os_sleep_ms(uint32_t ms);
FRESULT f_unlink(const char *path);
FRESULT f_rename(const char *from, const char *to);

struct sysx {
    uint16_t code[6];                            /* the stub; must stay first (heap blocks are 8-aligned) */
    uint32_t data, fn;                           /* stub literals: this block, sysx_print | 1 */
    uint32_t magic;
    void (*orig)(const char *buf);               /* the print callback before us (normally none) */
    void *pool;
    uint32_t pool_size, heap_at_boot, heap_low;
    volatile uint32_t head, tail;                /* bytes written / flushed; the ring index is the count % RING */
    volatile uint8_t dying;
    volatile uint8_t ev[4];                      /* Music opened (1) / closed (2), in order, for the log task */
    volatile uint32_t ev_head, ev_tail;
    uint32_t flushed;                            /* lv_tick of the last write */
    char ring[RING];
    char line[200];                              /* sysx_log's formatting buffer (ViewTask only) */
    FIL fil __attribute__((aligned(8)));         /* the log task's. yp3.h's FIL is a byte array (alignment 1):
                                                  * unaligned, FatFs's ldrd/strd on its u64 fields hard-faulted */
};
_Static_assert(__builtin_offsetof(struct sysx, fil) % 8 == 0, "FIL must be 8-aligned");
_Static_assert(__builtin_offsetof(struct sysx, data) == 12 && __builtin_offsetof(struct sysx, fn) == 16,
               "the stub's ldr literals are at +12 / +16");

static struct sysx *installed(void)
{
    uintptr_t p = (uintptr_t)*PRINT_CB_PTR;
    struct sysx *x = (struct sysx *)(p & ~(uintptr_t)1);
    return (p & 1) && p > 0x800000 && p < 0x900000 && x->magic == MAGIC ? x : NULL;
}

/* Producer side (ViewTask): drops what doesn't fit rather than wait. */
static void put(struct sysx *x, const char *s, uint32_t n)
{
    uint32_t h = x->head;
    if (n > RING - (h - x->tail)) return;
    for (uint32_t i = 0; i < n; i++) x->ring[(h + i) % RING] = s[i];
    x->head = h + n;
}

static uint32_t len(const char *s)
{
    uint32_t n = 0;
    while (s[n]) n++;
    return n;
}

static bool contains(const char *s, const char *w)
{
    for (; *s; s++) {
        uint32_t k = 0;
        while (w[k] && s[k] == w[k]) k++;
        if (!w[k]) return true;
    }
    return false;
}

static void stamp(struct sysx *x)
{
    char t[20];
    uint32_t ms = lv_tick_get();
    int n = lv_snprintf(t, sizeof(t), "[%u.%03u] ", (unsigned)(ms / 1000), (unsigned)(ms % 1000));
    if (n > 0) put(x, t, (uint32_t)n);
}

static void sysx_print(const char *buf, struct sysx *x)
{
    if (x->orig) x->orig(buf);
    if (!SYSX_VERBOSE && !contains(buf, "[Error]")) return;
    uint32_t n = len(buf);
    while (n && (buf[n - 1] == '\n' || buf[n - 1] == '\r')) n--;
    stamp(x);
    put(x, "LVGL ", 5);
    put(x, buf, n);
    put(x, "\n", 1);
    if (contains(buf, "Asserted")) {             /* the assert loop comes next: get the line onto the card */
        put(x, "--- assert: waiting for the log ---\n", 36);
        x->dying = 1;
        for (int i = 0; i < 40 && x->tail != x->head; i++) os_sleep_ms(25);
    }
}

/* Opens the log at its end. A full log becomes MUSIC.OLD (the one before is dropped), so crashes are kept. */
static bool log_open(struct sysx *x)
{
    FIL *fp = &x->fil;
    if (f_open(fp, LOG_PATH, FA_WRITE | FA_OPEN_ALWAYS) != 0) return false;
    uint64_t size = fb_fil_size(fp);
    if (size > LOG_MAX) {
        f_close(fp);
        f_unlink(LOG_OLD);
        f_rename(LOG_PATH, LOG_OLD);
        if (f_open(fp, LOG_PATH, FA_WRITE | FA_OPEN_ALWAYS) != 0) return false;
        size = 0;
    }
    if (f_lseek(fp, size) == 0) return true;
    f_close(fp);
    return false;
}

/* Music opened: a RUN marker still there means the previous session never closed. The line goes straight to
 * the card, ahead of this session's own lines still in the ring. */
static void session_start(struct sysx *x)
{
    FIL *fp = &x->fil;
    bool crashed = f_open(fp, RUN_PATH, FA_READ) == 0;
    if (crashed) f_close(fp);
    if (f_open(fp, RUN_PATH, FA_WRITE | FA_CREATE_ALWAYS) == 0) {
        UINT bw = 0;
        f_write(fp, "music\n", 6, &bw);
        f_close(fp);
    }
    if (crashed && log_open(x)) {
        static const char msg[] = "!!! CRASH: the previous Music session ended without closing (a reboot, or switched "
                                  "off while in Music). Its last lines are just above. !!!\n";
        UINT bw = 0;
        f_write(fp, msg, sizeof(msg) - 1, &bw);
        f_close(fp);
    }
}

static void flush(struct sysx *x)
{
    FIL *fp = &x->fil;
    x->flushed = lv_tick_get();
    if (!log_open(x)) { x->tail = x->head; return; }
    bool ok = true;
    while (ok && x->tail != x->head) {
        uint32_t t = x->tail % RING, n = x->head - x->tail;
        if (n > RING - t) n = RING - t;
        UINT bw = 0;
        ok = f_write(fp, x->ring + t, n, &bw) == 0 && bw == n;
        x->tail += n;
    }
    f_close(fp);
    if (!ok) x->tail = x->head;                  /* a failing card: drop rather than retry forever */
}

static void log_task(void *arg)
{
    struct sysx *x = arg;
    os_sleep_ms(LOG_START_MS);                   /* let Music settle before touching the card */
    for (;;) {
        os_sleep_ms(x->dying ? 10 : 200);
        bool closing = false;
        while (x->ev_tail != x->ev_head) {       /* opens and closes in the order they happened */
            uint8_t ev = x->ev[x->ev_tail % 4];
            if (ev == 2) {                       /* closed normally: its lines, then no marker */
                if (x->tail != x->head) flush(x);
                f_unlink(RUN_PATH);
            } else session_start(x);
            x->ev_tail++;
            closing = ev == 2;
        }
        bool due = x->dying || closing || lv_tick_get() - x->flushed >= FLUSH_MS;
        if (x->tail != x->head && due) flush(x);
    }
}

void sysx_install(void)
{
    if (installed()) return;
    uint32_t heap = xPortGetFreeHeapSize();
    struct sysx *x = os_calloc(1, sizeof(*x));
    if (!x) return;
    static const uint16_t stub[6] = {
        0x4902,                                  /* ldr r1, [pc, #8]   -> data (this block) */
        0x466A,                                  /* mov r2, sp */
        0x4B02,                                  /* ldr r3, [pc, #8]   -> fn */
        0x4718,                                  /* bx r3 */
        0xBF00, 0xBF00,                          /* nop, nop (pad to the literals at +12) */
    };
    for (int i = 0; i < 6; i++) x->code[i] = stub[i];
    x->data = (uint32_t)(uintptr_t)x;
    x->fn = (uint32_t)(uintptr_t)sysx_print | 1;
    x->magic = MAGIC;
    x->heap_at_boot = heap;
    x->orig = (void (*)(const char *))*PRINT_CB_PTR;

    uint32_t keep = HEAP_KEEP + sizeof(*x) + LOG_STACK * 4;
    uint32_t sz = heap > keep ? (heap - keep) & ~0xFFFu : 0;
    if (sz > POOL_MAX) sz = POOL_MAX;
    if (sz >= POOL_MIN && TLSF_HANDLE) {
        void *m = os_calloc(1, sz);
        if (m) {
            x->pool = lv_tlsf_add_pool(TLSF_HANDLE, m, sz);
            if (x->pool) x->pool_size = sz;
            else vPortFree(m);
        }
    }
    __asm volatile("dsb" ::: "memory");
    *PRINT_CB_PTR = (void *)((uintptr_t)x | 1);  /* one aligned word store */
    os_task_create(log_task, x, "sysx_log", 1, LOG_STACK);
}

void sysx_session(bool start)
{
    struct sysx *x = installed();
    if (!x) return;
    if (start) {
        uint32_t ms = lv_tick_get();
        sysx_log("=== Music opened, %u.%03u s after boot. Extra LVGL pool %u, heap free %u ===", (unsigned)(ms / 1000),
                 (unsigned)(ms % 1000), (unsigned)x->pool_size, (unsigned)xPortGetFreeHeapSize());
    } else sysx_log("=== Music closed ===");
    if (x->ev_head - x->ev_tail < 4) { x->ev[x->ev_head % 4] = start ? 1 : 2; x->ev_head++; }
}

void sysx_mem(struct mem_mon *m)
{
    lv_mem_monitor(m);
    struct sysx *x = installed();
    if (x && x->pool) {
        lv_tlsf_walk_pool(x->pool, MON_WALKER, m);
        m->total += x->pool_size;
    }
}

uint32_t sysx_heap_free(void)
{
    uint32_t f = xPortGetFreeHeapSize();
    struct sysx *x = installed();
    if (x && (!x->heap_low || f < x->heap_low)) x->heap_low = f;
    return f;
}

/* The lowest heap free seen by sysx_heap_free (ours: FreeRTOS's own minimum sits in ROM code we haven't read). */
uint32_t sysx_heap_min(void)
{
    struct sysx *x = installed();
    return x ? x->heap_low : 0;
}

void sysx_log(const char *fmt, ...)
{
    struct sysx *x = installed();
    if (!x) return;
    stamp(x);
    va_list ap;
    va_start(ap, fmt);
    int n = lv_vsnprintf(x->line, sizeof(x->line) - 1, fmt, ap);
    va_end(ap);
    if (n < 0) return;
    if ((uint32_t)n > sizeof(x->line) - 2) n = sizeof(x->line) - 2;
    x->line[n++] = '\n';
    put(x, x->line, (uint32_t)n);
}
