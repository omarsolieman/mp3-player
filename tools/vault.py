#!/usr/bin/env python3
"""Create and edit the encrypted vault for the YP3 "Vault" app (2FA codes + passwords).

    python3 vault.py create                          new empty vault (asks for a passphrase twice)
    python3 vault.py add-totp LABEL SECRET_BASE32 [--digits 6] [--period 30]
    python3 vault.py add-totp LABEL 'otpauth://totp/...?...secret=...'
    python3 vault.py add-password LABEL USER [--note TEXT]      (prompts for the password)
    python3 vault.py list | remove LABEL | set-utc-offset MINUTES | export
    python3 vault.py -f other.bin list                          (default file: vault.bin)

Copy the file to the SD card root as vault.bin. The device only reads it.
The passphrase is typed on the player's keypad, so it may only use: a-z A-Z 0-9 and . - _ @ ! # $ % & * + = ? / : ,
(at most 32 characters). The player clock is local time: set the UTC offset (WIB = 420).

File format: sdk/apps/dev_vault/vault_format.h. Python 3 standard library only.
"""
import datetime
import argparse, getpass, hashlib, hmac, os, secrets, struct, sys, urllib.parse

MAGIC = b"YPVT"
VERSION, KDF_PBKDF2_SHA256 = 1, 1
HDR = 44
MAX_CT = 2048                      # VF_MAX_CT on the device (keeps the app under ~8 KB of RAM)
MIN_ITER, MAX_ITER = 1000, 1000000
DEFAULT_ITER = 15000               # ~0.7-1.5 s on the player (est. ~10k cycles per iteration at 100-200 MHz)
KEYPAD = set("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-_@!#$%&*+=?/:,")
MAX_PASS = 32
T_TOTP, T_PASSWORD, T_SETTINGS = 1, 2, 3

# ------------------------------------------------------------------ ChaCha20 (RFC 8439), pure Python

def _rotl(v, c):
    return ((v << c) & 0xFFFFFFFF) | (v >> (32 - c))

def _qr(x, a, b, c, d):
    x[a] = (x[a] + x[b]) & 0xFFFFFFFF; x[d] = _rotl(x[d] ^ x[a], 16)
    x[c] = (x[c] + x[d]) & 0xFFFFFFFF; x[b] = _rotl(x[b] ^ x[c], 12)
    x[a] = (x[a] + x[b]) & 0xFFFFFFFF; x[d] = _rotl(x[d] ^ x[a], 8)
    x[c] = (x[c] + x[d]) & 0xFFFFFFFF; x[b] = _rotl(x[b] ^ x[c], 7)

def chacha20_block(key, counter, nonce):
    state = [0x61707865, 0x3320646E, 0x79622D32, 0x6B206574, *struct.unpack("<8I", key),
             counter & 0xFFFFFFFF, *struct.unpack("<3I", nonce)]
    x = state[:]
    for _ in range(10):
        _qr(x, 0, 4, 8, 12); _qr(x, 1, 5, 9, 13); _qr(x, 2, 6, 10, 14); _qr(x, 3, 7, 11, 15)
        _qr(x, 0, 5, 10, 15); _qr(x, 1, 6, 11, 12); _qr(x, 2, 7, 8, 13); _qr(x, 3, 4, 9, 14)
    return struct.pack("<16I", *[(a + b) & 0xFFFFFFFF for a, b in zip(x, state)])

def chacha20_xor(key, counter, nonce, data):
    out = bytearray(data)
    for i in range(0, len(out), 64):
        ks = chacha20_block(key, counter + i // 64, nonce)
        for j in range(min(64, len(out) - i)):
            out[i + j] ^= ks[j]
    return bytes(out)

# ------------------------------------------------------------------ keys and file

def derive_keys(passphrase, salt, iterations):
    master = hashlib.pbkdf2_hmac("sha256", passphrase.encode(), salt, iterations, 32)
    enc = hmac.new(master, b"YPVT enc", hashlib.sha256).digest()
    mac = hmac.new(master, b"YPVT mac", hashlib.sha256).digest()
    return enc, mac

def seal(plaintext, passphrase, iterations):
    if len(plaintext) > MAX_CT:
        sys.exit(f"vault too large: {len(plaintext)} bytes of data, the player accepts at most {MAX_CT}")
    salt, nonce = secrets.token_bytes(16), secrets.token_bytes(12)
    enc, mac = derive_keys(passphrase, salt, iterations)
    ct = chacha20_xor(enc, 1, nonce, plaintext)
    head = MAGIC + bytes([VERSION, KDF_PBKDF2_SHA256]) + b"\0\0" + struct.pack("<I", iterations) + salt + nonce \
        + struct.pack("<I", len(ct))
    body = head + ct
    return body + hmac.new(mac, body, hashlib.sha256).digest()

def unseal(blob, passphrase):
    if len(blob) < HDR + 32 or blob[:4] != MAGIC:
        sys.exit("not a vault file")
    if blob[4] != VERSION or blob[5] != KDF_PBKDF2_SHA256:
        sys.exit(f"unsupported vault version {blob[4]}/{blob[5]}")
    iterations, = struct.unpack_from("<I", blob, 8)
    salt, nonce = blob[12:28], blob[28:40]
    n, = struct.unpack_from("<I", blob, 40)
    if len(blob) != HDR + n + 32:
        sys.exit("vault file has the wrong size (truncated?)")
    enc, mac = derive_keys(passphrase, salt, iterations)
    if not hmac.compare_digest(hmac.new(mac, blob[:HDR + n], hashlib.sha256).digest(), blob[HDR + n:]):
        sys.exit("wrong passphrase or damaged file")
    return chacha20_xor(enc, 1, nonce, blob[HDR:HDR + n]), iterations

# ------------------------------------------------------------------ records

def _str(b):
    if isinstance(b, str):
        b = b.encode()
    if len(b) > 255:
        sys.exit("a field is longer than 255 bytes")
    return bytes([len(b)]) + b

def encode(vault):
    out = bytearray()
    def rec(t, body):
        out.extend(struct.pack("<BH", t, len(body)) + body)
    rec(T_SETTINGS, struct.pack("<h", vault["utc_offset"]))
    for e in vault["entries"]:
        if e["type"] == "totp":
            rec(T_TOTP, struct.pack("<BBH", 1, e["digits"], e["period"]) + _str(e["label"]) + _str(e["secret"]))
        else:
            rec(T_PASSWORD, _str(e["label"]) + _str(e["user"]) + _str(e["password"]) + _str(e["note"]))
    return bytes(out)

def decode(pt):
    vault, pos = {"utc_offset": 0, "entries": []}, 0
    def take(b, at):
        n = b[at]
        return b[at + 1:at + 1 + n], at + 1 + n
    while pos + 3 <= len(pt):
        t, blen = struct.unpack_from("<BH", pt, pos)
        if t == 0:
            break
        b = pt[pos + 3:pos + 3 + blen]
        pos += 3 + blen
        if t == T_SETTINGS:
            vault["utc_offset"], = struct.unpack_from("<h", b, 0)
        elif t == T_TOTP:
            algo, digits, period = struct.unpack_from("<BBH", b, 0)
            label, at = take(b, 4)
            secret, at = take(b, at)
            vault["entries"].append({"type": "totp", "label": label.decode(errors="replace"), "secret": secret,
                                     "digits": digits, "period": period, "algo": algo})
        elif t == T_PASSWORD:
            f, at = [], 0
            for _ in range(4):
                v, at = take(b, at)
                f.append(v.decode(errors="replace"))
            vault["entries"].append({"type": "password", "label": f[0], "user": f[1], "password": f[2], "note": f[3]})
    return vault

# ------------------------------------------------------------------ helpers

def b32decode(s):
    s = "".join(s.split()).replace("-", "").upper().rstrip("=")
    alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZ234567"
    acc = bits = 0
    out = bytearray()
    for ch in s:
        if ch not in alphabet:
            sys.exit(f"invalid base32 character {ch!r} in the secret")
        acc = (acc << 5) | alphabet.index(ch); bits += 5
        if bits >= 8:
            bits -= 8
            out.append((acc >> bits) & 0xFF)
    if not out:
        sys.exit("empty secret")
    return bytes(out)

def parse_otpauth(uri):
    u = urllib.parse.urlparse(uri)
    if u.scheme != "otpauth" or u.netloc.lower() != "totp":
        sys.exit("only otpauth://totp/ URIs are supported")
    q = {k.lower(): v[0] for k, v in urllib.parse.parse_qs(u.query).items()}
    if "secret" not in q:
        sys.exit("the URI has no secret")
    if q.get("algorithm", "SHA1").upper() != "SHA1":
        sys.exit("only SHA1 TOTP is supported by the player")
    return q["secret"], int(q.get("digits", 6)), int(q.get("period", 30))

def ask_passphrase(confirm=False):
    p = getpass.getpass("Vault passphrase: ")
    if confirm:
        bad = sorted(set(p) - KEYPAD)
        if bad:
            sys.exit(f"the player keypad can't type: {''.join(bad)!r}")
        if not 1 <= len(p) <= MAX_PASS:
            sys.exit(f"use 1..{MAX_PASS} characters")
        if len(p) < 8:
            print("warning: short passphrase; anyone with the file can try guesses offline", file=sys.stderr)
        if getpass.getpass("Repeat passphrase: ") != p:
            sys.exit("passphrases don't match")
    return p

def load(path):
    try:
        blob = open(path, "rb").read()
    except FileNotFoundError:
        sys.exit(f"{path} not found (run 'create' first)")
    pw = ask_passphrase()
    pt, iterations = unseal(blob, pw)
    return decode(pt), pw, iterations

def save(path, vault, pw, iterations):
    blob = seal(encode(vault), pw, iterations)
    tmp = path + ".tmp"
    fd = os.open(tmp, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
    with os.fdopen(fd, "wb") as fh:
        fh.write(blob)
    os.replace(tmp, path)
    print(f"saved {path} ({len(blob)} bytes, {len(vault['entries'])} entries); copy it to the card root as vault.bin")

def find(vault, label):
    return [i for i, e in enumerate(vault["entries"]) if e["label"] == label]

# ------------------------------------------------------------------ commands

def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("-f", "--file", default="vault.bin", help="vault file (default vault.bin)")
    sub = ap.add_subparsers(dest="cmd", required=True)
    c = sub.add_parser("create", help="create a new empty vault")
    c.add_argument("--iterations", type=int, default=DEFAULT_ITER, help=f"PBKDF2 iterations (default {DEFAULT_ITER})")
    # Default: this computer's timezone (the player clock is set to the same local time).
    c.add_argument("--utc-offset", type=int, default=round(datetime.datetime.now().astimezone().utcoffset().total_seconds() / 60),
                   help="minutes east of UTC (default: this computer's timezone; WIB = 420)")
    c.add_argument("--force", action="store_true", help="overwrite an existing file")
    t = sub.add_parser("add-totp", help="add a TOTP (2FA) entry")
    t.add_argument("label"); t.add_argument("secret", help="base32 secret or otpauth://totp/ URI")
    t.add_argument("--digits", type=int, default=None); t.add_argument("--period", type=int, default=None)
    p = sub.add_parser("add-password", help="add a password entry (prompts for the password)")
    p.add_argument("label"); p.add_argument("user"); p.add_argument("--note", default="")
    sub.add_parser("list", help="list entry labels")
    r = sub.add_parser("remove", help="remove an entry by label"); r.add_argument("label")
    o = sub.add_parser("set-utc-offset", help="minutes east of UTC (WIB = 420)"); o.add_argument("minutes", type=int)
    sub.add_parser("export", help="decrypt everything to stdout (careful!)")
    a = ap.parse_args()

    if a.cmd == "create":
        if os.path.exists(a.file) and not a.force:
            sys.exit(f"{a.file} exists (use --force to overwrite)")
        if not MIN_ITER <= a.iterations <= MAX_ITER:
            sys.exit(f"iterations must be {MIN_ITER}..{MAX_ITER}")
        pw = ask_passphrase(confirm=True)
        save(a.file, {"utc_offset": a.utc_offset, "entries": []}, pw, a.iterations)
        return

    vault, pw, iterations = load(a.file)
    if a.cmd == "list":
        print(f"UTC offset: {vault['utc_offset']} min, PBKDF2 iterations: {iterations}")
        for e in vault["entries"]:
            extra = f"{e['digits']} digits / {e['period']} s" if e["type"] == "totp" else f"user {e['user']}"
            print(f"  [{'2FA' if e['type'] == 'totp' else 'PW '}] {e['label']}  ({extra})")
        print(f"{len(encode(vault))} of {MAX_CT} bytes used")
        return
    if a.cmd == "export":
        print("WARNING: plaintext secrets follow. Don't save or share this output.", file=sys.stderr)
        alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZ234567"
        print(f"utc_offset_minutes: {vault['utc_offset']}")
        for e in vault["entries"]:
            if e["type"] == "totp":
                bits = "".join(f"{b:08b}" for b in e["secret"])
                bits += "0" * (-len(bits) % 5)
                b32 = "".join(alphabet[int(bits[i:i + 5], 2)] for i in range(0, len(bits), 5))
                print(f"totp\t{e['label']}\tsecret={b32}\tdigits={e['digits']}\tperiod={e['period']}")
            else:
                print(f"password\t{e['label']}\tuser={e['user']}\tpassword={e['password']}\tnote={e['note']}")
        return
    if a.cmd == "add-totp":
        if find(vault, a.label):
            sys.exit(f"an entry named {a.label!r} exists")
        secret, digits, period = a.secret, 6, 30
        if secret.lower().startswith("otpauth://"):
            secret, digits, period = parse_otpauth(secret)
        digits = a.digits or digits
        period = a.period or period
        if digits not in (6, 7, 8) or not 1 <= period <= 65535:
            sys.exit("digits must be 6..8 and period 1..65535")
        raw = b32decode(secret)
        if len(raw) > 64:
            sys.exit("secret longer than 64 bytes")
        vault["entries"].append({"type": "totp", "label": a.label, "secret": raw, "digits": digits, "period": period})
    elif a.cmd == "add-password":
        if find(vault, a.label):
            sys.exit(f"an entry named {a.label!r} exists")
        pw1 = getpass.getpass(f"Password for {a.label}: ")
        if getpass.getpass("Repeat: ") != pw1:
            sys.exit("passwords don't match")
        vault["entries"].append({"type": "password", "label": a.label, "user": a.user, "password": pw1, "note": a.note})
    elif a.cmd == "remove":
        idx = find(vault, a.label)
        if not idx:
            sys.exit(f"no entry named {a.label!r}")
        del vault["entries"][idx[0]]
    elif a.cmd == "set-utc-offset":
        if not -720 <= a.minutes <= 840:
            sys.exit("offset must be -720..840 minutes")
        vault["utc_offset"] = a.minutes
    save(a.file, vault, pw, iterations)

if __name__ == "__main__":
    main()
