"""Place an app blob into a copy of the stock firmware image and apply hook patches.

usage: mkimage.py STOCK.bin APP.bin OUT.bin [--at 0x1C4000] [--patch FILEOFF:OLDHEX:NEWHEX ...]

Each --patch checks that the stock bytes at FILEOFF equal OLDHEX before writing NEWHEX,
so a patch made for another firmware version fails loudly instead of corrupting code.
Prints the 4 KiB sectors that differ from stock (what a sector-level flasher must write).
"""
import argparse, hashlib

SECTOR = 0x1000
CONFIG_STORE = 0x1FC000          # device key/value settings: never overwritten

ap = argparse.ArgumentParser()
ap.add_argument("stock"); ap.add_argument("app"); ap.add_argument("out")
ap.add_argument("--at", type=lambda s: int(s, 0), default=0x1C4000)
ap.add_argument("--patch", action="append", default=[])
ap.add_argument("--bl", action="append", default=[], help="FILEOFF:OLDHEX - redirect that BL to the app entry")
ap.add_argument("--name-ptr", action="append", default=[],
                help="FILEOFF:OLDHEX - replace that string pointer with the app's name (header word +12)")
ap.add_argument("--reply-ptr", action="append", default=[],
                help="FILEOFF:OLDHEX - replace that code pointer with the app's reply stub (header word +16)")
a = ap.parse_args()

img = bytearray(open(a.stock, "rb").read())
stock = bytes(img)
app = open(a.app, "rb").read()

if a.at % SECTOR:
    raise SystemExit(f"app offset {a.at:#x} is not 4 KiB aligned")
if a.at + len(app) > CONFIG_STORE:
    raise SystemExit(f"app ({len(app)} bytes) would overlap the config store at {CONFIG_STORE:#x}")
area = img[a.at:a.at + len(app)]
if area.count(0xFF) != len(area) and area.count(0) != len(area):
    raise SystemExit(f"target area {a.at:#x}+{len(app):#x} is not free (all 0xFF or all 0x00) in the stock image")
img[a.at:a.at + len(app)] = app

def thumb_bl(src, dst):
    """Encode a Thumb-2 BL at CPU address src that calls dst."""
    off = dst - (src + 4)
    if not -(1 << 24) <= off < (1 << 24):
        raise SystemExit(f"BL from {src:#x} to {dst:#x} out of range")
    s = (off >> 24) & 1
    i1, i2 = (off >> 23) & 1, (off >> 22) & 1
    j1, j2 = (1 - i1) ^ s, (1 - i2) ^ s
    hw1 = 0xF000 | (s << 10) | ((off >> 12) & 0x3FF)
    hw2 = 0xD000 | (j1 << 13) | (j2 << 11) | ((off >> 1) & 0x7FF)
    return hw1.to_bytes(2, "little") + hw2.to_bytes(2, "little")

# --bl FILEOFF:OLDHEX turns the BL at FILEOFF into a call to the app entry (header word +8).
entry = int.from_bytes(app[8:12], "little") & ~1
if app[:4] != b"YPAP":
    raise SystemExit("app blob has no YPAP header")
for spec in a.bl:
    off, old = spec.split(":")
    off = int(off, 16)
    new = thumb_bl(0xC00000 + off, entry)
    a.patch.append(f"{off:x}:{old}:{new.hex()}")
    print(f"hook: BL at file {off:#x} -> app entry {entry:#x} ({new.hex()})")

# --reply-ptr FILEOFF:OLDHEX points a reply-table entry at the app's reply stub (Thumb bit set).
reply = int.from_bytes(app[16:20], "little") if len(app) >= 20 else 0
for spec in a.reply_ptr:
    off, old = spec.split(":")
    if not reply & 1:
        raise SystemExit("app header has no Thumb reply stub")
    a.patch.append(f"{int(off, 16):x}:{old}:{reply.to_bytes(4, 'little').hex()}")
    print(f"hook: reply table entry at file {int(off, 16):#x} -> {reply:#x}")

name_ptr = int.from_bytes(app[12:16], "little")
for spec in a.name_ptr:
    off, old = spec.split(":")
    a.patch.append(f"{int(off, 16):x}:{old}:{name_ptr.to_bytes(4, 'little').hex()}")
    print(f"menu label at file {int(off, 16):#x} -> app name at {name_ptr:#x}")

for spec in a.patch:
    off, old, new = spec.split(":")
    off, old, new = int(off, 16), bytes.fromhex(old), bytes.fromhex(new)
    if len(old) != len(new):
        raise SystemExit(f"patch {spec}: old/new lengths differ")
    if stock[off:off + len(old)] != old:
        raise SystemExit(f"patch {spec}: stock bytes are {stock[off:off+len(old)].hex()}, expected {old.hex()}")
    img[off:off + len(new)] = new

def crc16(buf):                  # CRC16-CCITT, init 0xFFFF (same as the boot ROM's check_flash)
    c = 0xFFFF
    for b in buf:
        t = (c >> 8) ^ b
        t ^= t >> 4
        c = ((c << 8) ^ t ^ (t << 5) ^ (t << 12)) & 0xFFFF
    return c

# Keep the partition table's CRCs consistent (table at header+0x20, 16-byte entries, CRC at +12 for ver < 0x30).
pt = int.from_bytes(img[0x20:0x24], "little")
count, ver = int.from_bytes(img[pt:pt + 4], "little"), int.from_bytes(img[pt + 8:pt + 12], "little")
if img[:4] != b"HLKJ" or count > 15 or ver >= 0x30:
    raise SystemExit("unexpected image header / partition table")
for i in range(count):
    e = pt + 16 * (i + 1)
    name = bytes(img[e:e + 4]).decode("latin1")
    off, ln = int.from_bytes(img[e + 4:e + 8], "little"), int.from_bytes(img[e + 8:e + 12], "little")
    if name == "PSMP":
        continue
    old_crc, new_crc = int.from_bytes(img[e + 12:e + 14], "little"), crc16(img[off:off + ln])
    if old_crc != new_crc:
        img[e + 12:e + 14] = new_crc.to_bytes(2, "little")
        print(f"partition {name}: CRC {old_crc:#06x} -> {new_crc:#06x}")
boot_len = int.from_bytes(img[0x10:0x14], "little")
if img[0x60:0x60 + boot_len] != stock[0x60:0x60 + boot_len]:
    raise SystemExit("refusing to modify the bootloader")

open(a.out, "wb").write(img)
changed = [s for s in range(0, len(img), SECTOR) if img[s:s + SECTOR] != stock[s:s + SECTOR]]
print(f"wrote {a.out}  sha256 {hashlib.sha256(img).hexdigest()}")
print(f"app {len(app)} bytes at file {a.at:#x} (CPU {0xC00000 + a.at:#x})")
print("changed sectors:", " ".join(f"{s:#08x}" for s in changed))
