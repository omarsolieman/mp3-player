/* Playlist playback through the firmware's next-track logic (notes/playlists.md section 1, re-checked here):
 *
 *  MediaTask's play-state handler 0xD62894 decides the next index for next (case 5, also sent on natural track
 *  end) and previous (case 4) after calling D602F4 = "push {r3,lr}; r0 = 3; blx *(0x81CBA4)": a RAM function
 *  pointer (default 0xD22B31) that returns the loop mode (pstr_audio[1]). Then, on the media state struct
 *  0x81CBB0 (literal loaded into r5; +0x14 count, +0x18 index):
 *    next, mode 0:  index = index + 1 >= count ? 0 : index + 1          (0xD62C2A)
 *    prev, mode 0:  index = (index ? index : count) - 1                  (0xD62B20)
 *  and the path for that index comes from the media DB (0xD60334), playlist type +0x10.
 *  So the hook, called with arg 3, sets index to want-1 (next) or want+1 (prev) and returns 0 (loop all): the
 *  firmware's own arithmetic then lands on `want`. Direction: at the hook's entry [sp+4] is D602F4's saved LR,
 *  0xD62AA1 after the previous-call site 0xD62A9C, 0xD62C05 after the next-call site 0xD62C00; any other caller
 *  (other states, arg != 3) gets the original getter's answer.
 *
 *  The hook runs in MediaTask, also after the Music app is closed, so its state can't live in the app's state
 *  block: one FreeRTOS-heap block (never freed once installed) holds a 20-byte Thumb stub that loads the block
 *  address and sp into r1/r2 and jumps to pq_hook, followed by the queue. RAM is cleared on reboot, so a later
 *  firmware flash can never leave the pointer aimed at stale code. */
#include "music_queue.h"
#include "toolbox.h"

#define GETTER_PTR ((void *volatile *)0x0081CBA4)
#define GETTER_STOCK 0x00D22B31u
#define MEDIA_COUNT (*(volatile uint32_t *)(0x0081CBB0 + 0x14))
#define MEDIA_INDEX (*(volatile uint32_t *)(0x0081CBB0 + 0x18))
#define MEDIA_TYPE (*(volatile uint32_t *)(0x0081CBB0 + 0x10))
/* D602F4's return address (its caller's bl + 4, Thumb bit set) at each prev / next site. MediaTask has four state
 * handlers, each with its own pair and the same index arithmetic (notes/playlists.md, 2026-10-31): knowing only
 * the third pair let a track end or a skip in the other states (e.g. after a Bluetooth pause/resume, which goes
 * through stop) fall back to the stock index + 1. */
static const uint32_t ret_prev[4] = { 0x00D61707u, 0x00D62379u, 0x00D62AA1u, 0x00D63377u };
static const uint32_t ret_next[4] = { 0x00D61837u, 0x00D624A5u, 0x00D62C05u, 0x00D63505u };

static bool is_ret(const uint32_t *t, uint32_t a)
{
    for (int i = 0; i < 4; i++) if (t[i] == a) return true;
    return false;
}
#define MAGIC 0x31514C50u                /* "PLQ1" */

void *os_calloc(uint32_t n, uint32_t size);

struct pq {
    uint16_t code[6];                    /* the stub; must stay first (4-aligned heap block) */
    uint32_t data, fn;                   /* stub literals: this block, pq_hook | 1 */
    uint32_t magic;
    uint32_t (*orig)(uint32_t arg);
    volatile uint8_t active;
    uint8_t shuffle;
    uint16_t n, pos;
    uint32_t rng;
    uint16_t idx[PQ_MAX];
};
_Static_assert(__builtin_offsetof(struct pq, data) == 12 && __builtin_offsetof(struct pq, fn) == 16,
               "the stub's ldr literals are at +12 / +16");

static uint32_t pq_hook(uint32_t arg, struct pq *q, const uint32_t *sp)
{
    uint32_t r = q->orig(arg);
    if (arg != 3 || !q->active || !q->n) return r;
    uint32_t ret = sp[1];
    bool prev = is_ret(ret_prev, ret);
    if (!prev && !is_ret(ret_next, ret)) return r;
    uint32_t count = MEDIA_COUNT;
    if (MEDIA_TYPE != 0 || MEDIA_INDEX != q->idx[q->pos]) { q->active = 0; return r; }   /* played elsewhere */
    uint8_t mode = r & 3;
    if (mode == 2 && !prev && (r & 0xC0) != 0x80) return r;    /* loop one: natural end replays */
    uint16_t pos = q->pos;
    if (prev) pos = pos ? pos - 1 : q->n - 1;
    else if (q->shuffle || mode == 1) {
        if (q->n > 1) {
            uint16_t p;
            do { q->rng = q->rng * 1103515245u + 12345u; p = (uint16_t)((q->rng >> 16) % q->n); } while (p == pos);
            pos = p;
        }
    } else if (pos + 1 < q->n) pos++;
    else if (mode == 3) { q->active = 0; return r; }           /* in order: the firmware stops at its end */
    else pos = 0;
    uint32_t want = q->idx[pos];
    if (want >= count) { q->active = 0; return r; }
    q->pos = pos;
    MEDIA_INDEX = prev ? (want + 1 >= count ? 0 : want + 1) : (want ? want - 1 : count - 1);
    return 0;                                                  /* loop all: index +1 / -1 lands on want */
}

static struct pq *installed(void)
{
    uintptr_t p = (uintptr_t)*GETTER_PTR;
    struct pq *q = (struct pq *)(p & ~(uintptr_t)1);
    return (p & 1) && p > 0x800000 && p < 0x900000 && q->magic == MAGIC ? q : NULL;
}

static struct pq *install(void)
{
    struct pq *q = installed();
    if (q) return q;
    if ((uintptr_t)*GETTER_PTR != GETTER_STOCK) return NULL;  /* someone else's getter: leave it alone */
    q = os_calloc(1, sizeof(*q));
    if (!q) return NULL;
    static const uint16_t stub[6] = {
        0x4902,                          /* ldr r1, [pc, #8]   -> data (this block) */
        0x466A,                          /* mov r2, sp */
        0x4B02,                          /* ldr r3, [pc, #8]   -> fn */
        0x4718,                          /* bx r3 */
        0xBF00, 0xBF00,                  /* nop, nop (pad to the literals at +12) */
    };
    for (int i = 0; i < 6; i++) q->code[i] = stub[i];
    q->data = (uint32_t)(uintptr_t)q;
    q->fn = (uint32_t)(uintptr_t)pq_hook | 1;
    q->orig = (uint32_t (*)(uint32_t))GETTER_STOCK;
    q->magic = MAGIC;
    q->rng = lv_tick_get() | 1;
    *GETTER_PTR = (void *)((uintptr_t)q | 1);                  /* one aligned word store: MediaTask-safe */
    return q;
}

bool pq_start(const uint16_t *idx, uint16_t n, uint16_t pos, bool shuffle)
{
    struct pq *q = install();
    if (!q || !n) return false;
    q->active = 0;
    if (n > PQ_MAX) n = PQ_MAX;
    for (uint16_t i = 0; i < n; i++) q->idx[i] = idx[i];
    q->n = n;
    q->pos = pos < n ? pos : 0;
    q->shuffle = shuffle;
    q->active = 1;
    return true;
}

void pq_stop(void)
{
    struct pq *q = installed();
    if (q) q->active = 0;
}

bool pq_active(void)
{
    struct pq *q = installed();
    return q && q->active;
}
