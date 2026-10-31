/* .lrc parser (pure C, no firmware calls, so it also builds on the PC: sdk/apps/home/host/test_lrc.c). */
#include "music_lrc.h"

static bool is_digit(char c) { return c >= '0' && c <= '9'; }

/* Parses "mm:ss", "mm:ss.x", "mm:ss.xx", "mm:ss.xxx" (also ':' before the fraction) at s..e. */
static bool parse_time(const char *s, const char *e, uint32_t *ms)
{
    uint32_t min = 0, sec = 0, frac = 0, fdig = 0;
    if (s >= e || !is_digit(*s)) return false;
    while (s < e && is_digit(*s)) min = min * 10 + (uint32_t)(*s++ - '0');
    if (s >= e || *s++ != ':' || s >= e || !is_digit(*s)) return false;
    while (s < e && is_digit(*s)) sec = sec * 10 + (uint32_t)(*s++ - '0');
    if (s < e && (*s == '.' || *s == ':')) {
        s++;
        while (s < e && is_digit(*s)) { if (fdig < 3) { frac = frac * 10 + (uint32_t)(*s - '0'); fdig++; } s++; }
    }
    if (s != e || sec > 59) return false;
    while (fdig < 3) { frac *= 10; fdig++; }
    *ms = (min * 60 + sec) * 1000 + frac;
    return true;
}

static int32_t parse_offset(const char *s, const char *e)
{
    int32_t sign = 1, v = 0;
    if (s < e && (*s == '+' || *s == '-')) { if (*s == '-') sign = -1; s++; }
    while (s < e && is_digit(*s)) v = v * 10 + (*s++ - '0');
    return sign * v;
}

uint16_t lrc_parse(struct lrc *l, const char *src, uint32_t n)
{
    const char *p = src, *end = src + n;
    uint32_t used = 0;
    int32_t offset = 0;
    l->count = 0;
    if (n >= 3 && (uint8_t)p[0] == 0xEF && (uint8_t)p[1] == 0xBB && (uint8_t)p[2] == 0xBF) p += 3;   /* UTF-8 BOM */
    while (p < end) {
        const char *eol = p;
        while (eol < end && *eol != '\n' && *eol != '\r') eol++;
        /* leading tags */
        uint32_t times[8];
        int nt = 0;
        const char *q = p;
        while (q < eol && *q == '[') {
            const char *close = q + 1;
            while (close < eol && *close != ']') close++;
            if (close >= eol) break;
            uint32_t ms;
            if (parse_time(q + 1, close, &ms)) { if (nt < 8) times[nt++] = ms; }
            else if (close - q > 8 && q[1] == 'o' && q[2] == 'f' && q[3] == 'f' && q[4] == 's' && q[5] == 'e' &&
                     q[6] == 't' && q[7] == ':')
                offset = parse_offset(q + 8, close);
            q = close + 1;
        }
        if (nt) {
            while (q < eol && (*q == ' ' || *q == '\t')) q++;
            const char *te = eol;
            while (te > q && (te[-1] == ' ' || te[-1] == '\t')) te--;
            uint32_t len = (uint32_t)(te - q);
            if (used + len + 1 > l->text_cap) break;               /* text full: keep what fits */
            uint16_t at = (uint16_t)used;
            for (uint32_t i = 0; i < len; i++) l->text[used++] = q[i];
            l->text[used++] = 0;
            for (int i = 0; i < nt && l->count < l->max_lines; i++) {
                /* insertion sort: files are nearly always in order already */
                uint16_t k = l->count++;
                while (k && l->line[k - 1].ms > times[i]) { l->line[k] = l->line[k - 1]; k--; }
                l->line[k].ms = times[i];
                l->line[k].text = at;
            }
        }
        p = eol;
        while (p < end && (*p == '\n' || *p == '\r')) p++;
    }
    /* [offset:+N] shows lyrics N ms earlier (positive = sooner), as most players do. */
    for (uint16_t i = 0; i < l->count; i++) {
        int32_t t = (int32_t)l->line[i].ms - offset;
        l->line[i].ms = t < 0 ? 0 : (uint32_t)t;
    }
    return l->count;
}

int lrc_find(const struct lrc *l, uint32_t ms)
{
    int lo = 0, hi = (int)l->count - 1, best = -1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (l->line[mid].ms <= ms) { best = mid; lo = mid + 1; }
        else hi = mid - 1;
    }
    return best;
}

bool lrc_path_for(const char *song, char *out, uint32_t cap)
{
    uint32_t n = 0, dot = 0;
    while (song[n]) { if (song[n] == '.') dot = n; else if (song[n] == '\\' || song[n] == '/') dot = 0; n++; }
    if (!dot || dot + 5 > cap) return false;
    for (uint32_t i = 0; i < dot; i++) out[i] = song[i];
    out[dot] = '.'; out[dot + 1] = 'l'; out[dot + 2] = 'r'; out[dot + 3] = 'c'; out[dot + 4] = 0;
    return true;
}
