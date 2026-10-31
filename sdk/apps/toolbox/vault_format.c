/* vault.bin parsing, authentication and decryption. Format: vault_format.h. */
#include "vault_format.h"

static uint32_t ld32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

int vf_check_header(const uint8_t *f, uint32_t size, uint32_t *iterations)
{
    if (size < VF_HDR + VF_MAC || f[0] != 'Y' || f[1] != 'P' || f[2] != 'V' || f[3] != 'T') return VF_ERR_FORMAT;
    if (f[4] != 1 || f[5] != 1) return VF_ERR_VERSION;
    uint32_t it = ld32(f + 8), n = ld32(f + 40);
    if (it < VF_MIN_ITER || it > VF_MAX_ITER) return VF_ERR_FORMAT;
    if (n > VF_MAX_CT || size != VF_HDR + n + VF_MAC) return VF_ERR_SIZE;
    *iterations = it;
    return VF_OK;
}

void vf_split_keys(struct vc_hmac256 *work, const uint8_t master[32], uint8_t enc[32], uint8_t mac[32])
{
    vc_hmac_sha256(work, master, 32, (const uint8_t *)"YPVT enc", 8, enc);
    vc_hmac_sha256(work, master, 32, (const uint8_t *)"YPVT mac", 8, mac);
}

int vf_open(uint8_t *f, uint32_t size, const uint8_t enc[32], const uint8_t mac[32],
            struct vc_hmac256 *work, struct vc_chacha *cc, uint8_t tmp[32])
{
    uint32_t n = size - VF_HDR - VF_MAC;
    vc_hmac_sha256(work, mac, 32, f, VF_HDR + n, tmp);
    bool ok = vc_equal_ct(tmp, f + VF_HDR + n, VF_MAC);
    vc_wipe(tmp, 32);
    if (!ok) return VF_ERR_AUTH;
    vc_chacha20_xor(cc, enc, 1, f + 28, f + VF_HDR, n);
    return VF_OK;
}

static bool take_str(const uint8_t *b, uint32_t blen, uint32_t *at, struct vf_str *s)
{
    if (*at >= blen) return false;
    uint8_t n = b[*at];
    if (blen - *at - 1 < n) return false;
    s->n = n;
    s->p = b + *at + 1;
    *at += 1u + n;
    return true;
}

bool vf_next(const uint8_t *pt, uint32_t len, uint32_t *pos, struct vf_entry *e)
{
    for (;;) {
        uint32_t p = *pos;
        if (len - p < 3 || p >= len) return false;
        uint8_t type = pt[p];
        uint32_t blen = pt[p + 1] | (uint32_t)pt[p + 2] << 8;
        if (type == VF_END || len - p - 3 < blen) return false;
        const uint8_t *b = pt + p + 3;
        uint32_t at = 0;
        *pos = p + 3 + blen;
        vc_wipe(e, sizeof(*e));
        e->type = type;
        e->at = (uint16_t)p;
        if (type == VF_TOTP) {
            if (blen < 4) return false;
            e->algo = b[0]; e->digits = b[1]; e->period = (uint16_t)(b[2] | b[3] << 8);
            at = 4;
            if (!take_str(b, blen, &at, &e->label) || !take_str(b, blen, &at, &e->secret)) return false;
            if (e->digits < 6 || e->digits > 8 || !e->period || !e->secret.n) return false;
            return true;
        }
        if (type == VF_PASSWORD) {
            return take_str(b, blen, &at, &e->label) && take_str(b, blen, &at, &e->user) &&
                   take_str(b, blen, &at, &e->pass) && take_str(b, blen, &at, &e->note);
        }
        if (type == VF_SETTINGS) {
            if (blen < 2) return false;
            e->utc_offset_min = (int16_t)(b[0] | b[1] << 8);
            return true;
        }
        /* unknown record type: skip */
    }
}
