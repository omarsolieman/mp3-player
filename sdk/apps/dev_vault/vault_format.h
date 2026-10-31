/* vault.bin format (all integers little-endian). Written by tools/vault.py, read-only on the device.
 *
 *   off  size  field
 *    0     4   magic "YPVT"
 *    4     1   version = 1
 *    5     1   kdf = 1 (PBKDF2-HMAC-SHA256)
 *    6     2   reserved = 0
 *    8     4   PBKDF2 iteration count (device accepts 1000 .. 1000000)
 *   12    16   salt
 *   28    12   ChaCha20 nonce
 *   40     4   ciphertext length N (device accepts N <= VF_MAX_CT)
 *   44     N   ciphertext
 *   44+N  32   MAC = HMAC-SHA256(mac_key, bytes 0 .. 44+N)   (encrypt-then-MAC)
 *
 * Keys: master = PBKDF2-HMAC-SHA256(passphrase UTF-8, salt, iterations, 32 bytes)
 *       enc_key = HMAC-SHA256(master, "YPVT enc"), mac_key = HMAC-SHA256(master, "YPVT mac")
 * Cipher: ChaCha20 (RFC 8439 block function), 96-bit nonce, block counter starting at 1.
 *
 * Plaintext: a list of records [u8 type][u16 body length][body], ended by the data or type 0.
 *   type 1 TOTP:     u8 algo (1 = SHA1), u8 digits (6..8), u16 period (s), str label, str secret (raw bytes)
 *   type 2 password: str label, str username, str password, str note
 *   type 3 settings: i16 utc_offset_minutes (local = UTC + offset; WIB = +420)
 *   other types are skipped. str = u8 length + bytes (UTF-8; the device shows non-ASCII as '?'). */
#pragma once
#include "vault_crypto.h"

#define VF_HDR 44
#define VF_MAC 32
#define VF_MAX_CT 2048
#define VF_MAX_FILE (VF_HDR + VF_MAX_CT + VF_MAC)
#define VF_MIN_ITER 1000u
#define VF_MAX_ITER 1000000u

enum { VF_OK = 0, VF_ERR_FORMAT, VF_ERR_VERSION, VF_ERR_SIZE, VF_ERR_AUTH };
enum { VF_END = 0, VF_TOTP = 1, VF_PASSWORD = 2, VF_SETTINGS = 3 };

struct vf_str { const uint8_t *p; uint8_t n; };

struct vf_entry {
    uint8_t type;
    uint16_t at;                /* offset of the record in the plaintext */
    struct vf_str label;
    /* TOTP */
    struct vf_str secret;
    uint8_t algo, digits;
    uint16_t period;
    /* password */
    struct vf_str user, pass, note;
    /* settings */
    int16_t utc_offset_min;
};

/* Checks magic, version and sizes; returns VF_OK and the iteration count. */
int vf_check_header(const uint8_t *file, uint32_t size, uint32_t *iterations);
static inline const uint8_t *vf_salt(const uint8_t *file) { return file + 12; }

/* master -> enc/mac keys (work is scratch). */
void vf_split_keys(struct vc_hmac256 *work, const uint8_t master[32], uint8_t enc[32], uint8_t mac[32]);

/* Verifies the MAC in constant time; only then decrypts the ciphertext in place (file + VF_HDR).
 * Returns VF_OK or VF_ERR_AUTH (wrong passphrase or damaged file). */
int vf_open(uint8_t *file, uint32_t size, const uint8_t enc[32], const uint8_t mac[32],
            struct vc_hmac256 *work, struct vc_chacha *cc, uint8_t tmp[32]);

static inline uint32_t vf_ct_len(const uint8_t *file)
{ return (uint32_t)file[40] | (uint32_t)file[41] << 8 | (uint32_t)file[42] << 16 | (uint32_t)file[43] << 24; }

/* Parses the record at *pos; advances *pos. Returns false at the end or on a malformed record. */
bool vf_next(const uint8_t *pt, uint32_t len, uint32_t *pos, struct vf_entry *e);
