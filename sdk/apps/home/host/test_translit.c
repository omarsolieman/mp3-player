/* PC test of music_translit (music_ar.c).
 *   ~/.local/bin/zcc -O2 -DMUSIC_HOST -I.. test_translit.c ../music_ar.c ../music_font.c -o /tmp/tt && /tmp/tt */
#include <stdio.h>
#include <string.h>
#include "music_font.h"

static int fails;
static void t(const char *in, const char *want, unsigned cap)
{
    char out[256];
    music_translit(in, out, cap);
    if (strcmp(out, want)) { printf("FAIL [%s] -> [%s], want [%s]\n", in, out, want); fails++; }
}

int main(void)
{
    t("Ваккумная песня", "Vakkumnaya pesnya", 256);
    t("ЩУКА и Ёжик", "SchUKA i Ezhik", 256);
    t("Plain English 123", "Plain English 123", 256);
    t("يزن حيفاوي", "يزن حيفاوي", 256);                /* Arabic untouched */
    t("Mixé Привет!", "Mixé Privet!", 256);              /* Latin-1 untouched */
    t("Їжак ґава", "Izhak gava", 256);                  /* Ukrainian */
    t("объём", "obem", 256);                            /* hard/soft signs dropped */
    t("Щщщ", "Sch", 4);                                 /* cut at the buffer, never past it */
    t("Ж", "Z", 2);                                    /* a long letter is cut at the buffer too */
    t("ab", "a", 2);
    t("", "", 8);
    t("Ӂ", "?", 8);                                     /* other Cyrillic: '?' */
    printf("%s (%d failure%s); has_cyrillic: %d %d\n", fails ? "FAILED" : "ALL PASSED", fails, fails == 1 ? "" : "s",
           music_has_cyrillic("Привет"), music_has_cyrillic("Hello é ي"));
    return fails != 0;
}
