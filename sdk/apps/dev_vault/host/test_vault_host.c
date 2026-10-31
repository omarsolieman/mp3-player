/* PC test of the Vault crypto/format code (not part of the device build: build.py only takes
 * dev_vault/ top-level .c files). Build and run from sdk/apps/dev_vault:
 *   ~/.local/bin/zcc -O2 -DVAULT_HOST -I. host/test_vault_host.c vault_crypto.c vault_format.c vault_time.c -o /tmp/tv
 *   /tmp/tv                          known-answer tests
 *   /tmp/tv vault.bin PASSPHRASE T   also unlock a vault made by tools/vault.py and print
 *                                    its entries with TOTP codes for Unix time T */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "vault_crypto.h"
#include "vault_format.h"
#include "vault_time.h"

static int fails;

static void hex2bin(const char *h, uint8_t *o, size_t *n)
{
    size_t k = 0;
    for (; h[0] && h[1]; h += 2) { unsigned v; sscanf(h, "%2x", &v); o[k++] = (uint8_t)v; }
    *n = k;
}

static void check(const char *name, const uint8_t *got, const char *want_hex)
{
    uint8_t want[256]; size_t n;
    hex2bin(want_hex, want, &n);
    bool ok = memcmp(got, want, n) == 0;
    printf("%-34s %s\n", name, ok ? "ok" : "FAIL");
    if (!ok) fails++;
}

static void check_u(const char *name, uint32_t got, uint32_t want)
{
    printf("%-34s %s (%u)\n", name, got == want ? "ok" : "FAIL", got);
    if (got != want) fails++;
}

static uint8_t big[200];

static void kats(void)
{
    struct vc_sha256 s; struct vc_sha1 s1; struct vc_hmac256 h; struct vc_hmac1 h1;
    struct vc_pbkdf2 p; struct vc_chacha cc;
    uint8_t out[64], key[200], msg[200]; size_t kl;

    vc_sha256_init(&s); vc_sha256_update(&s, "abc", 3); vc_sha256_final(&s, out);
    check("SHA-256 abc", out, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    const char *m448 = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    vc_sha256_init(&s); vc_sha256_update(&s, m448, strlen(m448)); vc_sha256_final(&s, out);
    check("SHA-256 448-bit", out, "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    vc_sha1_init(&s1); vc_sha1_update(&s1, "abc", 3); vc_sha1_final(&s1, out);
    check("SHA-1 abc", out, "a9993e364706816aba3e25717850c26c9cd0d89d");
    vc_sha1_init(&s1); vc_sha1_update(&s1, m448, strlen(m448)); vc_sha1_final(&s1, out);
    check("SHA-1 448-bit", out, "84983e441c3bd26ebaae4aa1f95129e5e54670f1");

    /* RFC 4231 */
    memset(key, 0x0b, 20);
    vc_hmac_sha256(&h, key, 20, (const uint8_t *)"Hi There", 8, out);
    check("RFC4231 TC1", out, "b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7");
    vc_hmac_sha256(&h, (const uint8_t *)"Jefe", 4, (const uint8_t *)"what do ya want for nothing?", 28, out);
    check("RFC4231 TC2", out, "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843");
    memset(key, 0xaa, 20); memset(msg, 0xdd, 50);
    vc_hmac_sha256(&h, key, 20, msg, 50, out);
    check("RFC4231 TC3", out, "773ea91e36800e46854db8ebd09181a72959098b3ef8c122d9635514ced565fe");
    hex2bin("0102030405060708090a0b0c0d0e0f10111213141516171819", key, &kl); memset(msg, 0xcd, 50);
    vc_hmac_sha256(&h, key, kl, msg, 50, out);
    check("RFC4231 TC4", out, "82558a389a443c0ea4cc819899f2083a85f0faa3e578f8077a2e3ff46729665b");
    memset(key, 0xaa, 131);
    const char *t6 = "Test Using Larger Than Block-Size Key - Hash Key First";
    vc_hmac_sha256(&h, key, 131, (const uint8_t *)t6, strlen(t6), out);
    check("RFC4231 TC6", out, "60e431591ee0b67f0d8a26aacbf5b77f8e0bc6213728c5140546040f0ee37f54");
    const char *t7 = "This is a test using a larger than block-size key and a larger than block-size data. "
                     "The key needs to be hashed before being used by the HMAC algorithm.";
    vc_hmac_sha256(&h, key, 131, (const uint8_t *)t7, strlen(t7), out);
    check("RFC4231 TC7", out, "9b09ffa71b942fcb27635fbcd5b0e944bfdc63644f0713938a7f51535c3a35e2");
    /* RFC 2202 HMAC-SHA1 TC1 */
    memset(key, 0x0b, 20);
    vc_hmac_sha1(&h1, key, 20, (const uint8_t *)"Hi There", 8, out);
    check("RFC2202 HMAC-SHA1 TC1", out, "b617318655057264e28bc0b6fb378c8ef146be00");

    /* PBKDF2-HMAC-SHA256 (RFC 7914 section 11 and the widely published RFC 6070-style vectors) */
    struct { const char *p, *s; uint32_t c; const char *dk; } pv[] = {
        { "password", "salt", 1, "120fb6cffcf8b32c43e7225256c4f837a86548c92ccc35480805987cb70be17b" },
        { "password", "salt", 2, "ae4d0c95af6b46d32d0adff928f06dd02a303f8ef3c251dfd6e2d85a95474c43" },
        { "password", "salt", 4096, "c5e478d59288c841aa530db6845c4c8d962893a001ce4e11a4963873aa98134a" },
        { "passwordPASSWORDpassword", "saltSALTsaltSALTsaltSALTsaltSALTsalt", 4096,
          "348c89dbcbd32b2f32d814b8116e84cf2b17347ebc1800181c4e2a1fb8dd53e1" },
    };
    for (unsigned i = 0; i < sizeof(pv) / sizeof(pv[0]); i++) {
        char name[40];
        vc_pbkdf2_start(&p, (const uint8_t *)pv[i].p, strlen(pv[i].p), (const uint8_t *)pv[i].s, strlen(pv[i].s), pv[i].c, 1);
        while (vc_pbkdf2_step(&p, 7)) {}            /* odd chunk size: exercises the incremental path */
        vc_pbkdf2_finish(&p, out);
        snprintf(name, sizeof(name), "PBKDF2-SHA256 c=%u #%u", pv[i].c, i);
        check(name, out, pv[i].dk);
    }
    /* RFC 7914: P="passwd" S="salt" c=1 dkLen=64 (blocks 1 and 2) */
    vc_pbkdf2_start(&p, (const uint8_t *)"passwd", 6, (const uint8_t *)"salt", 4, 1, 1);
    vc_pbkdf2_finish(&p, out);
    vc_pbkdf2_start(&p, (const uint8_t *)"passwd", 6, (const uint8_t *)"salt", 4, 1, 2);
    vc_pbkdf2_finish(&p, out + 32);
    check("RFC7914 PBKDF2 dkLen=64", out, "55ac046e56e3089fec1691c22544b605f94185216dde0465e68b9d57c20dacbc"
                                          "49ca9cccf179b645991664b39d77ef317c71b845b1e30bd509112041d3a19783");
    /* long passphrase (> 64 bytes, hashed first); reference from Python hashlib */
    vc_pbkdf2_start(&p, big, 100, (const uint8_t *)"salt", 4, 3, 1);
    while (vc_pbkdf2_step(&p, 1000)) {}
    vc_pbkdf2_finish(&p, out);
    check("PBKDF2 100-byte key (hashlib)", out, "78f6c65846fcadc67104e4884bec75d5a999195435ec570b89e45d4e39bd3f07");

    /* RFC 8439 2.3.2 block, 2.4.2 encryption */
    uint8_t k[32], n12[12]; size_t tmp;
    hex2bin("000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f", k, &tmp);
    hex2bin("000000090000004a00000000", n12, &tmp);
    vc_chacha20_block(&cc, k, 1, n12, out);
    check("RFC8439 2.3.2 block", out, "10f1e7e4d13b5915500fdd1fa32071c4c7d1f4c733c068030422aa9ac3d46c4e"
                                      "d2826446079faa0914c2d705d98b02a2b5129cd1de164eb9cbd083e8a2503c4e");
    const char *sun = "Ladies and Gentlemen of the class of '99: If I could offer you only one tip for the future, "
                      "sunscreen would be it.";
    size_t sl = strlen(sun);
    memcpy(msg, sun, sl);
    hex2bin("000000000000004a00000000", n12, &tmp);
    vc_chacha20_xor(&cc, k, 1, n12, msg, sl);
    check("RFC8439 2.4.2 encrypt", msg,
          "6e2e359a2568f98041ba0728dd0d6981e97e7aec1d4360c20a27afccfd9fae0bf91b65c5524733ab8f593dabcd62b3571639d624e651"
          "52ab8f530c359f0861d807ca0dbf500d6a6156a38e088a22b65e52bc514d16ccf806818ce91ab77937365af90bbf74a35be6b40b8eedf2"
          "785e42874d");
    printf("%-34s %zu bytes\n", "", sl);

    /* base32 + RFC 6238 SHA1 TOTP (secret "12345678901234567890", 8 digits, 30 s) */
    int bl = vc_base32_decode("GEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQ", msg, sizeof(msg));
    check_u("base32 decode length", (uint32_t)bl, 20);
    check("base32 decode bytes", msg, "3132333435363738393031323334353637383930");
    struct { uint64_t t; uint32_t code; } tv[] = {
        { 59, 94287082 }, { 1111111109, 7081804 }, { 1111111111, 14050471 },
        { 1234567890, 89005924 }, { 2000000000, 69279037 }, { 20000000000ull, 65353130 },
    };
    for (unsigned i = 0; i < sizeof(tv) / sizeof(tv[0]); i++) {
        char name[40];
        snprintf(name, sizeof(name), "RFC6238 SHA1 T=%llu", (unsigned long long)tv[i].t);
        check_u(name, vc_totp(&h1, msg, 20, tv[i].t / 30, 8), tv[i].code);
    }
    check_u("TOTP 6 digits T=59", vc_totp(&h1, msg, 20, 1, 6), 287082);

    /* civil time -> Unix */
    check_u("civil 1970-01-01", vault_civil_to_unix(1970, 1, 1, 0, 0, 0), 0);
    check_u("civil 2009-02-13 23:31:30", vault_civil_to_unix(2009, 2, 13, 23, 31, 30), 1234567890);
    check_u("civil 2026-10-29 00:00", vault_civil_to_unix(2026, 10, 29, 0, 0, 0), 1793232000);
    check_u("civil 2024-02-29 12:00", vault_civil_to_unix(2024, 2, 29, 12, 0, 0), 1709208000);
    check_u("civil 2100-03-01", vault_civil_to_unix(2100, 3, 1, 0, 0, 0), 4107542400u);
    uint8_t c[32] = {1}, d[32] = {1};
    check_u("ct compare equal", vc_equal_ct(c, d, 32), 1);
    d[31] = 2;
    check_u("ct compare differs", vc_equal_ct(c, d, 32), 0);
}

static void print_str(const char *k, struct vf_str s) { printf(" %s=%.*s", k, s.n, (const char *)s.p); }

static int open_vault(const char *path, const char *pass, uint64_t t)
{
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); return 1; }
    static uint8_t buf[VF_MAX_FILE + 1];
    size_t size = fread(buf, 1, sizeof(buf), f);
    fclose(f);
    uint32_t it;
    int r = vf_check_header(buf, (uint32_t)size, &it);
    if (r) { printf("header error %d\n", r); return 1; }
    struct vc_pbkdf2 p; struct vc_hmac256 h; struct vc_chacha cc; struct vc_hmac1 h1;
    uint8_t master[32], enc[32], mac[32], tmp[32];
    clock_t c0 = clock();
    vc_pbkdf2_start(&p, (const uint8_t *)pass, strlen(pass), vf_salt(buf), 16, it, 1);
    while (vc_pbkdf2_step(&p, 512)) {}
    vc_pbkdf2_finish(&p, master);
    double sec = (double)(clock() - c0) / CLOCKS_PER_SEC;
    vf_split_keys(&h, master, enc, mac);
    r = vf_open(buf, (uint32_t)size, enc, mac, &h, &cc, tmp);
    printf("vault: %u iterations, %.3f s on this PC (%.0f it/s), open -> %s\n", it, sec, it / sec,
           r == VF_OK ? "OK" : "AUTH FAIL");
    if (r) return 2;
    uint32_t len = vf_ct_len(buf), pos = 0;
    struct vf_entry e;
    while (vf_next(buf + VF_HDR, len, &pos, &e)) {
        if (e.type == VF_SETTINGS) printf("settings utc_offset=%d\n", e.utc_offset_min);
        else if (e.type == VF_TOTP) {
            printf("totp"); print_str("label", e.label);
            printf(" digits=%u period=%u code=%0*u\n", e.digits, e.period, e.digits,
                   vc_totp(&h1, e.secret.p, e.secret.n, t / e.period, e.digits));
        } else if (e.type == VF_PASSWORD) {
            printf("password"); print_str("label", e.label); print_str("user", e.user);
            print_str("pass", e.pass); print_str("note", e.note); printf("\n");
        }
    }
    return 0;
}

int main(int argc, char **argv)
{
    for (int i = 0; i < 100; i++) big[i] = (uint8_t)('A' + i % 26);
    kats();
    printf("%s: %d failure(s)\n", fails ? "FAILED" : "ALL PASSED", fails);
    if (argc >= 4) return open_vault(argv[1], argv[2], strtoull(argv[3], NULL, 10)) || fails;
    return fails != 0;
}
