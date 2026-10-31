/* PC test of music_ar.c: prints the shaped code points (hex, one line per string) for the font preview.
 *   ~/.local/bin/zcc -O2 -DMUSIC_HOST -I.. test_ar.c ../music_ar.c ../music_font.c -o /tmp/ta && /tmp/ta */
#include <stdio.h>
#include <string.h>
#include "music_font.h"

static void dump(const char *s)
{
    char out[512];
    music_ar_shape(s, out, sizeof out);
    const unsigned char *p = (const unsigned char *)out;
    while (*p) {
        unsigned c = *p++;
        if (c >= 0xE0) { c = (c & 15) << 12 | (p[0] & 0x3F) << 6 | (p[1] & 0x3F); p += 2; }
        else if (c >= 0xC0) { c = (c & 31) << 6 | (p[0] & 0x3F); p += 1; }
        printf("%x ", c);
    }
    printf("\n");
}

int main(int argc, char **argv)
{
    if (argc > 1) { for (int i = 1; i < argc; i++) dump(argv[i]); return 0; }
    dump("\xd9\x8a\xd8\xb2\xd9\x86 \xd8\xad\xd9\x8a\xd9\x81\xd8\xa7\xd9\x88\xd9\x8a");   /* yazan haifawi */
    return 0;
}
