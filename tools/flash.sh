#!/usr/bin/env bash
# Safe wrapper around smtlink_dump for the YP3 (SL6801) player in bootloader mode (USB 301a:2800).
#
#   flash.sh info               inquiry + flash id (read-only)
#   flash.sh backup [OUT.bin]   read the 2 MiB flash twice, keep it only if both reads match
#   flash.sh verify IMAGE.bin   read the flash and compare it with IMAGE.bin
#   flash.sh write IMAGE.bin    back up, write only the 4 KiB sectors that differ, verify
#   flash.sh restore STOCK.bin  same as write, used to go back to stock
#
# Sector 0 (bootloader header) and the PSMP settings area (0x1FC000+) are never written
# unless --allow-boot / --allow-settings is given.
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
TOOL="${SMTLINK_TOOL:-$HERE/smartlink/bin/smtlink_dump}"   # SMTLINK_TOOL: the YP3 Sync container's own build
BACKUPS="$HERE/../backups"
SIZE=$((0x200000)) SECTOR=$((0x1000)) SETTINGS=$((0x1FC000))
ALLOW_BOOT=0 ALLOW_SETTINGS=0

args=()
for a in "$@"; do
  case "$a" in
    --allow-boot) ALLOW_BOOT=1 ;;
    --allow-settings) ALLOW_SETTINGS=1 ;;
    *) args+=("$a") ;;
  esac
done
set -- "${args[@]}"

die() { echo "error: $*" >&2; exit 1; }

# Run the tool as root unless a udev rule already gives this user access.
SUDO=""
if [ "$(id -u)" != 0 ]; then
  dev=$(grep -l '^301a$' /sys/bus/usb/devices/*/idVendor 2>/dev/null | while read -r f; do
          d=${f%/idVendor}; [ "$(cat "$d/idProduct")" = 2800 ] && echo "/dev/bus/usb/$(printf %03d "$(cat "$d/busnum")")/$(printf %03d "$(cat "$d/devnum")")"; done | head -1)
  [ -n "$dev" ] || die "player not found in bootloader mode (USB 301a:2800). Power it off, hold the boot key, plug in."
  if [ ! -w "$dev" ]; then
    [ -t 0 ] || die "no USB access to $dev and no terminal for sudo: install tools/99-smartlink.rules (the GUI's 'Allow USB access')"
    SUDO="sudo"
  fi
fi
smt() { $SUDO "$TOOL" --wait 5 init "$@"; }

sha() { sha256sum "$1" | cut -d' ' -f1; }

read_flash() {  # $1 = output file; reads twice and requires identical results
  local t1 t2; mkdir -p "$BACKUPS"; t1=$(mktemp -p "$BACKUPS" .read.XXXXXX) t2=$(mktemp -p "$BACKUPS" .read.XXXXXX)
  smt read_flash 0 2M "$t1" >&2
  smt read_flash 0 2M "$t2" >&2
  [ "$(stat -c %s "$t1")" = "$SIZE" ] || die "short read ($(stat -c %s "$t1") bytes)"
  [ "$(sha "$t1")" = "$(sha "$t2")" ] || die "two reads differ: USB link unreliable, not trusting it"
  mv "$t1" "$1"; rm -f "$t2"
  [ -n "$SUDO" ] && sudo chown "$(id -u):$(id -g)" "$1" 2>/dev/null || true
}

changed_sectors() {  # $1 = current, $2 = target -> list of sector offsets
  python3 -I - "$1" "$2" <<'EOF'
import sys
a, b = open(sys.argv[1], 'rb').read(), open(sys.argv[2], 'rb').read()
print(" ".join(str(s) for s in range(0, len(b), 0x1000) if a[s:s+0x1000] != b[s:s+0x1000]))
EOF
}

cmd=${1:-}; shift || true
case "$cmd" in
  info)
    smt inquiry flash_id
    ;;
  backup)
    mkdir -p "$BACKUPS"
    out=${1:-$BACKUPS/flash-$(date +%Y%m%d-%H%M%S).bin}
    read_flash "$out"
    echo "backup: $out  sha256 $(sha "$out")"
    ;;
  verify)
    img=${1:?image file}
    cur=$(mktemp -p "$BACKUPS" .cur.XXXXXX); read_flash "$cur"
    if cmp -s "$cur" "$img"; then echo "flash matches $img"; else
      echo "flash differs from $img in sectors:"; for s in $(changed_sectors "$cur" "$img"); do printf ' %#08x' "$s"; done; echo; rm -f "$cur"; exit 1; fi
    rm -f "$cur"
    ;;
  write|restore)
    img=${1:?image file}
    [ "$(stat -c %s "$img")" = "$SIZE" ] || die "$img is not a 2 MiB image"
    [ "$(head -c4 "$img")" = HLKJ ] || die "$img has no HLKJ header"
    mkdir -p "$BACKUPS"
    before=$BACKUPS/before-write-$(date +%Y%m%d-%H%M%S).bin
    read_flash "$before"
    echo "backup of current flash: $before"
    if [ $ALLOW_SETTINGS = 0 ]; then
      # Keep the player's own settings (PSMP): target = IMAGE with the settings area taken from the device.
      merged=$BACKUPS/.target-$(date +%Y%m%d-%H%M%S).bin
      { head -c $SETTINGS "$img"; tail -c +$((SETTINGS + 1)) "$before"; } > "$merged"
      img=$merged
    fi
    sectors=$(changed_sectors "$before" "$img")
    [ -n "$sectors" ] || { echo "flash already matches $img, nothing to do"; exit 0; }
    echo "sectors to write:"
    for s in $sectors; do
      printf '  %#08x\n' "$s"
      [ "$s" -eq 0 ] && [ $ALLOW_BOOT = 0 ] && die "sector 0 (bootloader header) would change; pass --allow-boot if you really mean it"
      [ "$s" -ge $SETTINGS ] && [ $ALLOW_SETTINGS = 0 ] && die "settings area (PSMP) would change; pass --allow-settings if you really mean it"
    done
    if [ -t 0 ]; then read -r -p "Type YES to write these sectors to the player: " ok
    else echo "CONFIRM: type YES to write these sectors to the player"; read -r ok || ok=""; fi   # GUI (tools/yp3_gui.py)
    ok=${ok%%[\\ ]*}   # tolerate a stray trailing backslash/space from remote keyboards
    [ "$ok" = YES ] || die "aborted, nothing written"
    for s in $sectors; do
      printf 'writing %#08x\n' "$s"
      # Upstream write_flash ignores its file_offset argument (it always reads from the start of the
      # file), so hand it a file holding just this sector and offset 0.
      one=$(mktemp -p "$BACKUPS" .sector.XXXXXX)
      dd if="$img" of="$one" bs=$SECTOR skip=$((s / SECTOR)) count=1 status=none
      [ "$(stat -c %s "$one")" = $SECTOR ] || die "could not extract sector $s"
      smt write_flash "$s" 0 $SECTOR "$one"
      rm -f "$one"
    done
    after=$(mktemp -p "$BACKUPS" .after.XXXXXX); read_flash "$after"
    if cmp -s "$after" "$img"; then echo "verified: flash now matches $img"; rm -f "$after"
    else echo "VERIFY FAILED: flash differs from $img. Restore with: $0 restore $before" >&2; exit 1; fi
    ;;
  *)
    sed -n '2,12p' "$0"; exit 1 ;;
esac
