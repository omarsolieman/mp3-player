/* Portable crypto for the Vault app: SHA-1, SHA-256, HMAC, PBKDF2-HMAC-SHA256 (incremental),
 * ChaCha20 (RFC 8439), base32, constant-time compare and a wipe that the compiler can't drop.
 * No libc, no globals, no tables in RAM (the SHA-256 round constants are `static const`, in flash).
 * Every context lives in caller memory (the app state), so stack use stays small and the
 * context can be wiped. Builds unchanged on the PC (host/test_vault_host.c). */
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

void vc_wipe(void *p, size_t n);                              /* volatile zero fill */
void vc_copy(void *dst, const void *src, size_t n);
bool vc_equal_ct(const uint8_t *a, const uint8_t *b, size_t n); /* constant time */

/* ---------------------------------------------------------------- SHA-256 */
struct vc_sha256 {
    uint32_t h[8];
    uint32_t w[16];             /* message schedule (rolling), kept here instead of on the stack */
    uint8_t buf[64];
    uint64_t len;               /* bytes hashed so far */
    uint32_t n;                 /* bytes in buf */
};
void vc_sha256_init(struct vc_sha256 *c);
void vc_sha256_update(struct vc_sha256 *c, const void *data, size_t len);
void vc_sha256_final(struct vc_sha256 *c, uint8_t out[32]);

/* HMAC-SHA256. `work` is scratch (wiped before returning). key may be any length. */
struct vc_hmac256 { struct vc_sha256 sha; uint8_t pad[64]; uint8_t inner[32]; };
void vc_hmac_sha256(struct vc_hmac256 *work, const uint8_t *key, size_t klen,
                    const uint8_t *msg, size_t mlen, uint8_t out[32]);

/* ---------------------------------------------------------------- SHA-1 (for TOTP) */
struct vc_sha1 {
    uint32_t h[5];
    uint32_t w[16];
    uint8_t buf[64];
    uint64_t len;
    uint32_t n;
};
void vc_sha1_init(struct vc_sha1 *c);
void vc_sha1_update(struct vc_sha1 *c, const void *data, size_t len);
void vc_sha1_final(struct vc_sha1 *c, uint8_t out[20]);

struct vc_hmac1 { struct vc_sha1 sha; uint8_t pad[64]; uint8_t inner[20]; };
void vc_hmac_sha1(struct vc_hmac1 *work, const uint8_t *key, size_t klen,
                  const uint8_t *msg, size_t mlen, uint8_t out[20]);

/* ---------------------------------------------------------------- PBKDF2-HMAC-SHA256, one 32-byte block
 * Incremental so the device can spread the work over several lv_timer ticks:
 *   vc_pbkdf2_start(...); while (vc_pbkdf2_step(&p, 500)) {...}; vc_pbkdf2_finish(&p, out);
 * block_index is the PBKDF2 block number i (1 for the first 32 bytes of output). */
struct vc_pbkdf2 {
    uint32_t ih[8], oh[8];      /* SHA-256 state after the ipad / opad block */
    uint32_t h[8];
    uint32_t w[16];
    uint8_t blk[64];            /* U (32 bytes) + fixed SHA-256 padding for a 96-byte message */
    uint8_t t[32];              /* running XOR of all U */
    uint32_t left;              /* iterations still to run */
    struct vc_hmac256 hm;       /* scratch for the first iteration */
};
void vc_pbkdf2_start(struct vc_pbkdf2 *p, const uint8_t *pass, size_t plen,
                     const uint8_t *salt, size_t slen, uint32_t iterations, uint32_t block_index);
bool vc_pbkdf2_step(struct vc_pbkdf2 *p, uint32_t max_iterations);   /* true while work is left */
void vc_pbkdf2_finish(struct vc_pbkdf2 *p, uint8_t out[32]);         /* copies T and wipes p */

/* ---------------------------------------------------------------- ChaCha20 (RFC 8439) */
struct vc_chacha { uint32_t in[16], x[16]; uint8_t ks[64]; };
void vc_chacha20_block(struct vc_chacha *c, const uint8_t key[32], uint32_t counter,
                       const uint8_t nonce[12], uint8_t out[64]);
/* XOR data in place with the keystream starting at block `counter`. */
void vc_chacha20_xor(struct vc_chacha *c, const uint8_t key[32], uint32_t counter,
                     const uint8_t nonce[12], uint8_t *data, size_t len);

/* ---------------------------------------------------------------- base32 (RFC 4648)
 * Accepts upper/lower case, ignores spaces, '-' and '=' padding. Returns bytes written or -1. */
int vc_base32_decode(const char *s, uint8_t *out, size_t cap);

/* ---------------------------------------------------------------- TOTP (RFC 6238, HMAC-SHA1) */
uint32_t vc_totp(struct vc_hmac1 *work, const uint8_t *secret, size_t slen, uint64_t counter, int digits);
