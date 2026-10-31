/* PC test of the pure parts of pl_store.c.
 *   ~/.local/bin/zcc -O2 -DPL_HOST -I.. test_pl.c ../pl_store.c -o /tmp/tp && /tmp/tp */
#include <stdio.h>
#include <string.h>
#include "pl_store.h"

static int fails;
struct got { int n; char p[8][256]; };
static void got_song(void *ctx, const char *path) { struct got *g = ctx; if (g->n < 8) strcpy(g->p[g->n++], path); }
static uint32_t old_hash(const char *p)            /* music_lib.inc path_hash, before it moved here */
{
    uint32_t h = 2166136261u;
    if (p[0] && p[1] == ':') p += 2;
    while (*p == '/' || *p == '\\') p++;
    for (; *p; p++) { char c = *p == '/' ? '\\' : *p; if (c >= 'A' && c <= 'Z') c += 32; h = (h ^ (uint8_t)c) * 16777619u; }
    return h;
}
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

int main(void)
{
    char p[256];
    CHECK(pl_line_to_path("../MUSIC/a b.mp3\r", 17, p, sizeof p) && !strcmp(p, "0:\\MUSIC\\a b.mp3"));
    CHECK(pl_line_to_path("/MUSIC/x.mp3", 12, p, sizeof p) && !strcmp(p, "0:\\MUSIC\\x.mp3"));
    CHECK(pl_line_to_path("0:\\Songs\\y.mp3", 14, p, sizeof p) && !strcmp(p, "0:\\Songs\\y.mp3"));
    CHECK(pl_line_to_path("\xEF\xBB\xBFMUSIC\\z.mp3", 14, p, sizeof p) && !strcmp(p, "0:\\MUSIC\\z.mp3"));
    CHECK(!pl_line_to_path("#EXTINF:123,Song", 16, p, sizeof p));
    CHECK(!pl_line_to_path("   ", 3, p, sizeof p));
    CHECK(pl_path_to_line("0:\\MUSIC\\a.mp3", p, sizeof p) && !strcmp(p, "../MUSIC/a.mp3"));
    CHECK(pl_same_path("0:\\Music\\A.MP3", "/music/a.mp3"));
    CHECK(!pl_same_path("0:\\Music\\A.MP3", "/music/b.mp3"));
    CHECK(pl_name_ok("Gym") && pl_name_ok("\xd8\xb9\xd8\xb1\xd8\xa8\xd9\x8a") && !pl_name_ok("a/b") && !pl_name_ok("") && !pl_name_ok(".x"));
    const char *buf = "#EXTM3U\n../MUSIC/1.mp3\n#EXTINF:1,x\n/MUSIC/2.mp3\r\n\n0:\\MUSIC\\3.mp3";
    uint32_t pos = 0; int n = 0;
    while (pl_next(buf, &pos, p, sizeof p)) n++;
    CHECK(n == 3 && !strcmp(p, "0:\\MUSIC\\3.mp3"));
    /* pl_path_hash: same file, same hash (as the playlist player's own path_hash) */
    CHECK(pl_path_hash("0:\\MUSIC\\A b.MP3") == pl_path_hash("/music/a b.mp3"));
    CHECK(pl_path_hash("0:\\MUSIC\\a.mp3") != pl_path_hash("0:\\MUSIC\\b.mp3"));
    CHECK(pl_path_hash("0:\\MUSIC\\a.mp3") == old_hash("0:\\MUSIC\\a.mp3"));
    CHECK(pl_path_hash("x/Y.mp3") == old_hash("x/Y.mp3"));
    /* streaming scan == pl_next, for every chunk size */
    for (unsigned cs = 1; cs <= 9; cs++) {
        struct pl_scan sc; struct got g = { 0 };
        pl_scan_init(&sc);
        for (unsigned o = 0; o < strlen(buf); o += cs) {
            unsigned k = strlen(buf) - o < cs ? strlen(buf) - o : cs;
            pl_scan_feed(&sc, buf + o, k, got_song, &g);
        }
        pl_scan_end(&sc, got_song, &g);
        CHECK(g.n == 3 && !strcmp(g.p[0], "0:\\MUSIC\\1.mp3") && !strcmp(g.p[1], "0:\\MUSIC\\2.mp3") && !strcmp(g.p[2], "0:\\MUSIC\\3.mp3"));
    }
    /* a line longer than a path is skipped, the next one still read */
    {
        static char big[2000]; struct pl_scan sc; struct got g = { 0 };
        memset(big, 'x', 600); strcpy(big + 600, ".mp3\n../MUSIC/ok.mp3\n");
        pl_scan_init(&sc); pl_scan_feed(&sc, big, strlen(big), got_song, &g); pl_scan_end(&sc, got_song, &g);
        CHECK(g.n == 1 && !strcmp(g.p[0], "0:\\MUSIC\\ok.mp3"));
    }
    printf(fails ? "%d FAILED\n" : "ALL PASSED\n", fails);
    return fails != 0;
}
