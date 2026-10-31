/* PC test of music_lrc.c (not part of the device build: build.py only takes top-level .c files).
 *   ~/.local/bin/zcc -O2 -I.. test_lrc.c ../music_lrc.c -o /tmp/tl && /tmp/tl */
#include <stdio.h>
#include <string.h>
#include "music_lrc.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

int main(void)
{
    static struct lrc l;
    static struct lrc_line lines[LRC_MAX_LINES];
    static char text[6144];
    l.line = lines; l.text = text; l.max_lines = LRC_MAX_LINES; l.text_cap = sizeof(text);
    const char *src = "\xEF\xBB\xBF[ar:Someone]\r\n[ti:Song]\n[offset:+500]\n[00:12.50]First line  \n"
                      "[00:05.00][01:00.123]Chorus\n[00:30]Third\n[bad]ignored\n\n[00:31.7]\n";
    CHECK(lrc_parse(&l, src, (uint32_t)strlen(src)) == 5);
    CHECK(l.line[0].ms == 4500 && !strcmp(l.text + l.line[0].text, "Chorus"));
    CHECK(l.line[1].ms == 12000 && !strcmp(l.text + l.line[1].text, "First line"));
    CHECK(l.line[2].ms == 29500 && !strcmp(l.text + l.line[2].text, "Third"));
    CHECK(l.line[3].ms == 31200 && !strcmp(l.text + l.line[3].text, ""));
    CHECK(l.line[4].ms == 59623 && !strcmp(l.text + l.line[4].text, "Chorus"));
    CHECK(lrc_find(&l, 0) == -1);
    CHECK(lrc_find(&l, 4500) == 0);
    CHECK(lrc_find(&l, 20000) == 1);
    CHECK(lrc_find(&l, 999999) == 4);
    char out[64];
    CHECK(lrc_path_for("0:\\MUSIC\\a.b\\Song.mp3", out, sizeof out) && !strcmp(out, "0:\\MUSIC\\a.b\\Song.lrc"));
    CHECK(!lrc_path_for("0:\\MUSIC.X\\noext", out, sizeof out));
    const char *ar = "[00:01.00]\xd9\x85\xd8\xb1\xd8\xad\xd8\xa8\xd8\xa7\n";   /* UTF-8 Arabic kept as is */
    CHECK(lrc_parse(&l, ar, (uint32_t)strlen(ar)) == 1 && !strcmp(l.text, "\xd9\x85\xd8\xb1\xd8\xad\xd8\xa8\xd8\xa7"));
    /* in place, as load_lrc does it: the file read into l.text, parsed from there */
    {
        const char *f = "[00:01.00]One\n[00:03.00][00:05.00]Two again\n[ti:x]\n[00:04]  Three  \n";
        strcpy(text, f);
        CHECK(lrc_parse(&l, text, (uint32_t)strlen(f)) == 4);
        CHECK(!strcmp(text + l.line[0].text, "One") && !strcmp(text + l.line[1].text, "Two again"));
        CHECK(!strcmp(text + l.line[2].text, "Three") && l.line[3].ms == 5000 && !strcmp(text + l.line[3].text, "Two again"));
    }
    /* tight: text_cap / max_lines as load_lrc sizes them never overflow */
    {
        const char *f = "[00:01]a\n[00:02]b\n[00:03]c\n";
        uint32_t n = (uint32_t)strlen(f); strcpy(text, f);
        l.max_lines = (uint16_t)(n / 8 + 1); l.text_cap = n + 1;
        CHECK(lrc_parse(&l, text, n) == 3 && !strcmp(text + l.line[2].text, "c"));
        l.max_lines = LRC_MAX_LINES; l.text_cap = sizeof(text);
    }
    printf(fails ? "%d FAILED\n" : "ALL PASSED\n", fails);
    return fails != 0;
}
