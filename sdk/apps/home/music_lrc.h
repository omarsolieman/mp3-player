/* Lyrics for the Now Playing app: a ".lrc" file next to the song ("Song.mp3" -> "Song.lrc"), standard
 * "[mm:ss.xx]text" lines (several time tags per line allowed, [offset:+/-ms] honoured, other tags ignored).
 * Loaded by the Music worker task (FatFs), read by the view task once the worker is done. */
#pragma once
#include <stdint.h>
#include <stdbool.h>

#define LRC_MAX_LINES 160

struct lrc_line { uint32_t ms; uint16_t text; };   /* text: offset into lrc.text */

/* One block sized to the file (music.c load_lrc): line[max_lines], then text[text_cap]. */
struct lrc {
    uint16_t count, max_lines;
    uint32_t text_cap;
    struct lrc_line *line;               /* sorted by time */
    char *text;                          /* UTF-8, NUL-separated */
};

/* Parses lrc text (not NUL-terminated, n bytes) into l. src may be l->text itself (in place: the kept text
 * never overtakes what is still to be read). Returns the number of timed lines. */
uint16_t lrc_parse(struct lrc *l, const char *src, uint32_t n);
/* Index of the line shown at ms (the last line with time <= ms), or -1 before the first line. */
int lrc_find(const struct lrc *l, uint32_t ms);
/* "0:\\dir\\Song.mp3" -> "0:\\dir\\Song.lrc" in out (cap bytes). False if there is no extension or no room. */
bool lrc_path_for(const char *song, char *out, uint32_t cap);
