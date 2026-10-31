#!/usr/bin/env python3
"""Build a YP3 app and a flashable firmware image.

    python3 sdk/build.py apps/hello            -> build/hello.elf, hello.bin, hello_fw.bin
    The app replaces the Alarm page (main menu item 6) unless --no-hook is given.

    python3 sdk/build.py apps/dev_home --home --build-dir build-home
    Home mode: the app replaces the stock home screen (page 1, main menu) instead. The Alarm page and
    its menu label stay stock. The app must use yp3_home_reply_entry as its reply stub (notes/home.md).
"""
import argparse, glob, os, subprocess, sys

SDK = os.path.dirname(os.path.abspath(__file__))
CROSS = os.environ.get("CROSS", os.path.expanduser("~/.local/opt/armgcc/bin/arm-none-eabi-"))
STOCK = os.path.join(SDK, "..", "firmware", "stock_yp3_2.0.40.bin")
# Hook (yp3_2.0.40, file offsets, from the decompiled view_page_create / view_page_msg_analysis):
ALARM_CREATE_CALL = 0x147A7C   # page 0x1E case: `bl 0xD4AD18` (alarm menu create)
ALARM_REPLY_ENTRY = 0x147E00   # reply table 0xD47D8C entry 0x1D: stub 0xD47FB5
ALARM_LABEL_EN = 0x535D8       # English string table (0xC535BC) id 7 "Alarm" -> 0xC59386
HOME_CREATE_CALL = 0x1479B8    # page 1 case: `bl 0xD51494` (page_home_create)
HOME_REPLY_ENTRY = 0x147D8C    # reply table 0xD47D8C entry 0 (page 1): stub 0xD47ECD -> 0xD5196C
CFLAGS = ["-fshort-enums", "-mcpu=cortex-m4", "-mthumb", "-mfpu=fpv4-sp-d16", "-mfloat-abi=hard",
          "-Os", "-ffreestanding", "-fno-builtin", "-nostdlib", "-fno-common", "-fno-pic",
          "-ffunction-sections", "-fdata-sections", "-Wall", "-Wextra", "-I" + os.path.join(SDK, "include")]

def run(cmd):
    print("+", " ".join(os.path.relpath(c, SDK) if c.startswith(SDK) else c for c in cmd))
    subprocess.run(cmd, check=True)

ap = argparse.ArgumentParser()
ap.add_argument("app", help="app directory, relative to sdk/ or absolute")
ap.add_argument("--hook", action="append", default=[], help="extra FILEOFF:OLDHEX:NEWHEX patch")
ap.add_argument("--no-hook", action="store_true", help="only place the app, don't hook the Alarm page")
ap.add_argument("--home", action="store_true", help="hook the home screen (page 1) instead of the Alarm page")
ap.add_argument("--stock", default=STOCK)
ap.add_argument("--at", default="0x19000", help="file offset for the app (4 KiB aligned)")
ap.add_argument("--build-dir", default="build", help="output folder under sdk/ (use your own when building in parallel)")
a = ap.parse_args()

app_dir = a.app if os.path.isabs(a.app) else os.path.join(SDK, a.app)
name = os.path.basename(os.path.normpath(app_dir))
build = os.path.join(SDK, a.build_dir); os.makedirs(build, exist_ok=True)
srcs = sorted(glob.glob(os.path.join(app_dir, "*.c")))
ZERO_BLOCK_END = 0x39470       # .data image starts here; the app must end before it
lib = sorted(glob.glob(os.path.join(SDK, "lib", "*.[cS]")))
if not srcs:
    sys.exit(f"no .c files in {app_dir}")

syms = os.path.join(build, "syms.S")
run([sys.executable, "-I", os.path.join(SDK, "tools", "gensyms.py"), os.path.join(SDK, "syms"), syms])
elf, binf, fw = (os.path.join(build, name + s) for s in (".elf", ".bin", "_fw.bin"))
at = int(a.at, 0)
run([CROSS + "gcc", *CFLAGS, "-nostdlib", "-T", os.path.join(SDK, "link.ld"), "-Wl,--gc-sections",
     f"-Wl,--defsym=APP_FLASH_BASE={0xC00000 + at:#x}",
     "-Wl,-Map=" + os.path.join(build, name + ".map"), *srcs, *lib, syms, "-o", elf, "-lgcc"])
run([CROSS + "size", elf])
run([CROSS + "objcopy", "-O", "binary", elf, binf])

# The reply stub decides which page an app can serve: the Alarm stub only handles type-1 page changes, so
# on page 1 it would drop the type-2 page changes that every home tap causes (the user could never leave
# home). A home app keeps its state in the page-1 slot, so it must not run on the Alarm page either.
syms_out = subprocess.run([CROSS + "nm", elf], check=True, capture_output=True, text=True).stdout
nm = {f[2]: int(f[0], 16) for f in (l.split() for l in syms_out.splitlines()) if len(f) == 3}
blob = open(binf, "rb").read()
reply = int.from_bytes(blob[16:20], "little") & ~1 if len(blob) >= 20 else None
home_stub = nm.get("yp3_home_reply_entry")
is_home_app = reply is not None and home_stub is not None and reply == home_stub & ~1
if a.home and a.no_hook:
    sys.exit("--home and --no-hook exclude each other")
if a.home and not is_home_app:
    sys.exit("--home needs an app whose header reply stub is yp3_home_reply_entry (see apps/dev_home)")
if not a.home and not a.no_hook and is_home_app:
    sys.exit("this is a home-screen app (reply stub yp3_home_reply_entry): build it with --home")

if a.no_hook:
    hooks = []
elif a.home:
    hooks = ["--bl", f"{HOME_CREATE_CALL:x}:09f06cfd",
             "--reply-ptr", f"{HOME_REPLY_ENTRY:x}:cd7ed400"]
else:
    hooks = ["--bl", f"{ALARM_CREATE_CALL:x}:03f04cf9",
             "--reply-ptr", f"{ALARM_REPLY_ENTRY:x}:b57fd400",
             "--name-ptr", f"{ALARM_LABEL_EN:x}:8693c500"]
run([sys.executable, "-I", os.path.join(SDK, "tools", "mkimage.py"), a.stock, binf, fw, "--at", hex(at),
     *[x for h in a.hook for x in ("--patch", h)], *hooks])
