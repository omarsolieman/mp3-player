/* Portable crypto for the Vault app. See vault_crypto.h. Test vectors: host/test_vault_host.c. */
#include "vault_crypto.h"

void vc_wipe(void *p, size_t n)
{
    volatile uint8_t *v = p;
    while (n--) *v++ = 0;
}

void vc_copy(void *dst, const void *src, size_t n)
{
    uint8_t *d = dst;
    const uint8_t *s = src;
    while (n--) *d++ = *s++;
}

bool vc_equal_ct(const uint8_t *a, const uint8_t *b, size_t n)
{
    uint8_t diff = 0;
    for (size_t i = 0; i < n; i++) diff |= a[i] ^ b[i];
    return diff == 0;
}

static uint32_t rol(uint32_t x, int n) { return (x << n) | (x >> (32 - n)); }
static uint32_t ror(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }
static uint32_t ld32be(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static void st32be(uint8_t *p, uint32_t v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }
static uint32_t ld32le(const uint8_t *p) { return (uint32_t)p[3] << 24 | (uint32_t)p[2] << 16 | (uint32_t)p[1] << 8 | p[0]; }
static void st32le(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }

/* ------------------------------------------------------------------ SHA-256 */

static const uint32_t K256[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
};

static const uint32_t H256[8] = {
    0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19,
};

static void sha256_compress(uint32_t h[8], uint32_t w[16], const uint8_t blk[64])
{
    uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
    for (int i = 0; i < 16; i++) w[i] = ld32be(blk + 4 * i);
    for (int i = 0; i < 64; i++) {
        uint32_t wi;
        if (i < 16) {
            wi = w[i];
        } else {
            uint32_t w15 = w[(i - 15) & 15], w2 = w[(i - 2) & 15];
            uint32_t s0 = ror(w15, 7) ^ ror(w15, 18) ^ (w15 >> 3);
            uint32_t s1 = ror(w2, 17) ^ ror(w2, 19) ^ (w2 >> 10);
            wi = w[i & 15] = w[i & 15] + s0 + w[(i - 7) & 15] + s1;
        }
        uint32_t t1 = hh + (ror(e, 6) ^ ror(e, 11) ^ ror(e, 25)) + ((e & f) ^ (~e & g)) + K256[i] + wi;
        uint32_t t2 = (ror(a, 2) ^ ror(a, 13) ^ ror(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
        hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
    }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
}

void vc_sha256_init(struct vc_sha256 *c)
{
    vc_copy(c->h, H256, sizeof(H256));
    c->len = 0;
    c->n = 0;
}

void vc_sha256_update(struct vc_sha256 *c, const void *data, size_t len)
{
    const uint8_t *p = data;
    c->len += len;
    while (len--) {
        c->buf[c->n++] = *p++;
        if (c->n == 64) { sha256_compress(c->h, c->w, c->buf); c->n = 0; }
    }
}

void vc_sha256_final(struct vc_sha256 *c, uint8_t out[32])
{
    uint64_t bits = c->len * 8;
    c->buf[c->n++] = 0x80;
    if (c->n > 56) {
        while (c->n < 64) c->buf[c->n++] = 0;
        sha256_compress(c->h, c->w, c->buf);
        c->n = 0;
    }
    while (c->n < 56) c->buf[c->n++] = 0;
    st32be(c->buf + 56, (uint32_t)(bits >> 32));
    st32be(c->buf + 60, (uint32_t)bits);
    sha256_compress(c->h, c->w, c->buf);
    for (int i = 0; i < 8; i++) st32be(out + 4 * i, c->h[i]);
    vc_wipe(c, sizeof(*c));
}

void vc_hmac_sha256(struct vc_hmac256 *m, const uint8_t *key, size_t klen,
                    const uint8_t *msg, size_t mlen, uint8_t out[32])
{
    vc_wipe(m->pad, 64);
    if (klen > 64) {
        vc_sha256_init(&m->sha);
        vc_sha256_update(&m->sha, key, klen);
        vc_sha256_final(&m->sha, m->pad);
    } else {
        vc_copy(m->pad, key, klen);
    }
    for (int i = 0; i < 64; i++) m->pad[i] ^= 0x36;
    vc_sha256_init(&m->sha);
    vc_sha256_update(&m->sha, m->pad, 64);
    vc_sha256_update(&m->sha, msg, mlen);
    vc_sha256_final(&m->sha, m->inner);
    for (int i = 0; i < 64; i++) m->pad[i] ^= 0x36 ^ 0x5c;
    vc_sha256_init(&m->sha);
    vc_sha256_update(&m->sha, m->pad, 64);
    vc_sha256_update(&m->sha, m->inner, 32);
    vc_sha256_final(&m->sha, out);
    vc_wipe(m, sizeof(*m));
}

/* ------------------------------------------------------------------ SHA-1 */

static void sha1_compress(uint32_t h[5], uint32_t w[16], const uint8_t blk[64])
{
    uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
    for (int i = 0; i < 16; i++) w[i] = ld32be(blk + 4 * i);
    for (int i = 0; i < 80; i++) {
        uint32_t wi, f, k;
        if (i < 16) wi = w[i];
        else wi = w[i & 15] = rol(w[(i - 3) & 15] ^ w[(i - 8) & 15] ^ w[(i - 14) & 15] ^ w[i & 15], 1);
        if (i < 20)      { f = (b & c) | (~b & d);          k = 0x5a827999; }
        else if (i < 40) { f = b ^ c ^ d;                   k = 0x6ed9eba1; }
        else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8f1bbcdc; }
        else             { f = b ^ c ^ d;                   k = 0xca62c1d6; }
        uint32_t t = rol(a, 5) + f + e + k + wi;
        e = d; d = c; c = rol(b, 30); b = a; a = t;
    }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
}

void vc_sha1_init(struct vc_sha1 *c)
{
    c->h[0] = 0x67452301; c->h[1] = 0xefcdab89; c->h[2] = 0x98badcfe; c->h[3] = 0x10325476; c->h[4] = 0xc3d2e1f0;
    c->len = 0;
    c->n = 0;
}

void vc_sha1_update(struct vc_sha1 *c, const void *data, size_t len)
{
    const uint8_t *p = data;
    c->len += len;
    while (len--) {
        c->buf[c->n++] = *p++;
        if (c->n == 64) { sha1_compress(c->h, c->w, c->buf); c->n = 0; }
    }
}

void vc_sha1_final(struct vc_sha1 *c, uint8_t out[20])
{
    uint64_t bits = c->len * 8;
    c->buf[c->n++] = 0x80;
    if (c->n > 56) {
        while (c->n < 64) c->buf[c->n++] = 0;
        sha1_compress(c->h, c->w, c->buf);
        c->n = 0;
    }
    while (c->n < 56) c->buf[c->n++] = 0;
    st32be(c->buf + 56, (uint32_t)(bits >> 32));
    st32be(c->buf + 60, (uint32_t)bits);
    sha1_compress(c->h, c->w, c->buf);
    for (int i = 0; i < 5; i++) st32be(out + 4 * i, c->h[i]);
    vc_wipe(c, sizeof(*c));
}

void vc_hmac_sha1(struct vc_hmac1 *m, const uint8_t *key, size_t klen,
                  const uint8_t *msg, size_t mlen, uint8_t out[20])
{
    vc_wipe(m->pad, 64);
    if (klen > 64) {
        vc_sha1_init(&m->sha);
        vc_sha1_update(&m->sha, key, klen);
        vc_sha1_final(&m->sha, m->pad);
    } else {
        vc_copy(m->pad, key, klen);
    }
    for (int i = 0; i < 64; i++) m->pad[i] ^= 0x36;
    vc_sha1_init(&m->sha);
    vc_sha1_update(&m->sha, m->pad, 64);
    vc_sha1_update(&m->sha, msg, mlen);
    vc_sha1_final(&m->sha, m->inner);
    for (int i = 0; i < 64; i++) m->pad[i] ^= 0x36 ^ 0x5c;
    vc_sha1_init(&m->sha);
    vc_sha1_update(&m->sha, m->pad, 64);
    vc_sha1_update(&m->sha, m->inner, 20);
    vc_sha1_final(&m->sha, out);
    vc_wipe(m, sizeof(*m));
}

/* ------------------------------------------------------------------ PBKDF2-HMAC-SHA256
 * Each iteration after the first is U = HMAC(P, U_prev) with a 32-byte message: the inner and
 * outer hashes are one compression each, started from the precomputed ipad/opad states. The
 * 64-byte block holds U followed by the fixed padding for a (64 + 32)-byte message. */

static void pad_block_96(uint8_t blk[64])
{
    for (int i = 32; i < 64; i++) blk[i] = 0;
    blk[32] = 0x80;
    blk[62] = 0x03;             /* length = 96 bytes = 0x300 bits */
}

void vc_pbkdf2_start(struct vc_pbkdf2 *p, const uint8_t *pass, size_t plen,
                     const uint8_t *salt, size_t slen, uint32_t iterations, uint32_t block_index)
{
    struct vc_hmac256 *m = &p->hm;
    uint8_t idx[4];
    vc_wipe(p, sizeof(*p));
    vc_wipe(m->pad, 64);
    if (plen > 64) {
        vc_sha256_init(&m->sha);
        vc_sha256_update(&m->sha, pass, plen);
        vc_sha256_final(&m->sha, m->pad);
    } else {
        vc_copy(m->pad, pass, plen);
    }
    for (int i = 0; i < 64; i++) m->pad[i] ^= 0x36;
    vc_copy(p->ih, H256, 32);
    sha256_compress(p->ih, p->w, m->pad);
    for (int i = 0; i < 64; i++) m->pad[i] ^= 0x36 ^ 0x5c;
    vc_copy(p->oh, H256, 32);
    sha256_compress(p->oh, p->w, m->pad);

    /* U1 = HMAC(P, salt || INT(i)) through the generic path, starting from the saved states. */
    st32be(idx, block_index);
    vc_copy(m->sha.h, p->ih, 32); m->sha.len = 64; m->sha.n = 0;
    vc_sha256_update(&m->sha, salt, slen);
    vc_sha256_update(&m->sha, idx, 4);
    vc_sha256_final(&m->sha, m->inner);
    vc_copy(m->sha.h, p->oh, 32); m->sha.len = 64; m->sha.n = 0;
    vc_sha256_update(&m->sha, m->inner, 32);
    vc_sha256_final(&m->sha, p->blk);
    vc_wipe(m, sizeof(*m));

    pad_block_96(p->blk);
    vc_copy(p->t, p->blk, 32);
    p->left = iterations ? iterations - 1 : 0;
}

bool vc_pbkdf2_step(struct vc_pbkdf2 *p, uint32_t max_iterations)
{
    while (p->left && max_iterations--) {
        vc_copy(p->h, p->ih, 32);
        sha256_compress(p->h, p->w, p->blk);           /* inner: H(ipad || U) */
        for (int i = 0; i < 8; i++) st32be(p->blk + 4 * i, p->h[i]);
        vc_copy(p->h, p->oh, 32);
        sha256_compress(p->h, p->w, p->blk);           /* outer: H(opad || inner) */
        for (int i = 0; i < 8; i++) {
            st32be(p->blk + 4 * i, p->h[i]);
            p->t[4 * i] ^= p->blk[4 * i];     p->t[4 * i + 1] ^= p->blk[4 * i + 1];
            p->t[4 * i + 2] ^= p->blk[4 * i + 2]; p->t[4 * i + 3] ^= p->blk[4 * i + 3];
        }
        p->left--;
    }
    return p->left != 0;
}

void vc_pbkdf2_finish(struct vc_pbkdf2 *p, uint8_t out[32])
{
    vc_copy(out, p->t, 32);
    vc_wipe(p, sizeof(*p));
}

/* ------------------------------------------------------------------ ChaCha20 */

#define QR(a, b, c, d) \
    x[a] += x[b]; x[d] = rol(x[d] ^ x[a], 16); \
    x[c] += x[d]; x[b] = rol(x[b] ^ x[c], 12); \
    x[a] += x[b]; x[d] = rol(x[d] ^ x[a], 8);  \
    x[c] += x[d]; x[b] = rol(x[b] ^ x[c], 7);

void vc_chacha20_block(struct vc_chacha *c, const uint8_t key[32], uint32_t counter,
                       const uint8_t nonce[12], uint8_t out[64])
{
    uint32_t *in = c->in, *x = c->x;
    in[0] = 0x61707865; in[1] = 0x3320646e; in[2] = 0x79622d32; in[3] = 0x6b206574;
    for (int i = 0; i < 8; i++) in[4 + i] = ld32le(key + 4 * i);
    in[12] = counter;
    for (int i = 0; i < 3; i++) in[13 + i] = ld32le(nonce + 4 * i);
    for (int i = 0; i < 16; i++) x[i] = in[i];
    for (int r = 0; r < 10; r++) {
        QR(0, 4, 8, 12) QR(1, 5, 9, 13) QR(2, 6, 10, 14) QR(3, 7, 11, 15)
        QR(0, 5, 10, 15) QR(1, 6, 11, 12) QR(2, 7, 8, 13) QR(3, 4, 9, 14)
    }
    for (int i = 0; i < 16; i++) st32le(out + 4 * i, x[i] + in[i]);
}

void vc_chacha20_xor(struct vc_chacha *c, const uint8_t key[32], uint32_t counter,
                     const uint8_t nonce[12], uint8_t *data, size_t len)
{
    while (len) {
        size_t n = len < 64 ? len : 64;
        vc_chacha20_block(c, key, counter++, nonce, c->ks);
        for (size_t i = 0; i < n; i++) data[i] ^= c->ks[i];
        data += n;
        len -= n;
    }
    vc_wipe(c, sizeof(*c));
}

/* ------------------------------------------------------------------ base32 */

int vc_base32_decode(const char *s, uint8_t *out, size_t cap)
{
    uint32_t acc = 0;
    int bits = 0;
    size_t n = 0;
    for (; *s; s++) {
        char ch = *s;
        int v;
        if (ch == ' ' || ch == '-' || ch == '=') continue;
        if (ch >= 'a' && ch <= 'z') ch -= 32;
        if (ch >= 'A' && ch <= 'Z') v = ch - 'A';
        else if (ch >= '2' && ch <= '7') v = ch - '2' + 26;
        else return -1;
        acc = (acc << 5) | (uint32_t)v;
        bits += 5;
        if (bits >= 8) {
            bits -= 8;
            if (n >= cap) return -1;
            out[n++] = (uint8_t)(acc >> bits);
        }
    }
    return (int)n;
}

/* ------------------------------------------------------------------ TOTP */

uint32_t vc_totp(struct vc_hmac1 *work, const uint8_t *secret, size_t slen, uint64_t counter, int digits)
{
    uint8_t msg[8], mac[20];
    for (int i = 7; i >= 0; i--) { msg[i] = (uint8_t)counter; counter >>= 8; }
    vc_hmac_sha1(work, secret, slen, msg, 8, mac);
    int off = mac[19] & 15;
    uint32_t bin = (uint32_t)(mac[off] & 0x7f) << 24 | (uint32_t)mac[off + 1] << 16 |
                   (uint32_t)mac[off + 2] << 8 | mac[off + 3];
    vc_wipe(mac, sizeof(mac));
    uint32_t mod = 1;
    for (int i = 0; i < digits; i++) mod *= 10;
    return bin % mod;
}
