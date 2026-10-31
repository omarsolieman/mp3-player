# Flashing the YP3 player from Linux

## Tools
- `tools/smartlink/upstream`: https://github.com/ilyakurdyukov/smartlink_flash at commit in `tools/smartlink/UPSTREAM_COMMIT` (read in full before building: plain libusb bulk-only SCSI, no network, writes only on explicit `write_flash`/`erase_flash`/`write_mem`/`exec`).
- Built with Zig's `cc` (no system gcc/make here) against the system `libusb-1.0.so.0` and the v1.0.29 `libusb.h`:
  - `tools/smartlink/bin/smtlink_dump`: device tool
  - `tools/smartlink/bin/fwhelper`: offline image checker (`fwhelper IMAGE scan`)
- `tools/flash.sh`: safe wrapper (backup twice + compare, writes only changed 4 KiB sectors, refuses sector 0 and the PSMP settings area, verifies by full readback).

## Upstream bug (found 2026-10-29)
`smtlink_dump write_flash <addr> <file_offset> <size> <file>` ignores `file_offset`: it always copies
from the start of the file (`mem[i + j]` without `src_offs`), and its CRC check compares against that same
wrong buffer, so it reports success. The first write of `hello_fw.bin` put sector 0 into 11 sectors;
the full readback in `flash.sh` caught it. `flash.sh` now extracts each sector to its own 4 KiB file and
passes offset 0. Bad readback kept in `backups/failed-write-20261029/`.

## Protocol (vendor SCSI over USB mass storage, CDB[0] = 0xC0)
CDB[1] = command, CDB[2..5] = length (LE), CDB[6..9] = address (LE).
`0` read id, `2` write 4 KiB page, `3` erase 4K, `7` read flash, `9` write RAM, `10` run RAM, `0x81` init (bootloader mode only), `0x82` CRC16 of a flash range, `0x83` reset.
The update mode is in the chip's **mask ROM**, entered by holding the boot key while plugging in USB, so a bad application image can always be rewritten. Only a broken sector 0 (HLKJ bootloader header) is likely to be dangerous, which is why the wrapper refuses it.

## Image layout (from `fwhelper scan`)
| File offset | What |
|---|---|
| 0x000000 | `HLKJ` header: load base 0x81FBC0, entry 0x820001, bootloader at 0x60 size 0xC8EC, CRC16 at +0x14 |
| 0x00D000 | partition table (3 entries, ver 0, CRC16 at entry+12) |
| 0x00E000 | FIRM, 0x1B1F38 bytes, CRC16 0x7CCF (stock) |
| 0x1C0000 | TONE, 0x2038 bytes |
| 0x1C4000-0x1FBFFF | unused (0xFF), outside every partition: app area |
| 0x1FC000 | PSMP settings (bt_addr, device_id, ...) |
CRC16 = CCITT, init 0xFFFF. `sdk/tools/mkimage.py` recomputes partition CRCs automatically.
All earlier hand-patched images in `upload/outputs` carry a stale FIRM CRC.

## Commands (run on this PC, in the mp3-player folder)
```
tools/flash.sh info
tools/flash.sh backup
tools/flash.sh verify firmware/stock_yp3_2.0.40.bin
tools/flash.sh write sdk/build/hello_fw.bin
tools/flash.sh restore firmware/stock_yp3_2.0.40.bin
```
Without the udev rule (`tools/99-smartlink.rules`) the wrapper calls `sudo` for each device access.
