# Jointbees / SMTLINK MP3 Player Dump Notes

- Device mode found: bootloader
- Windows device: `\\.\E:`
- USB ID: `VID_301A&PID_2800`
- Inquiry: `SMTLINK DEVICE 2.00`
- Serial: `20201111000001`
- Likely chip family: SL6801 / Jointbees YP3
- Firmware version string found: `yp3_2.0.40`
- Flash ID command returned: `0x14851485`

## Stock Backup

- File: `jointbees_smtlink_stock_2m.bin`
- Size: `2,097,152` bytes
- SHA-256: `4A067944F63F888EFF0E1AB999954DE3426AE33ADC1CF69218CE2153C8CA39B8`
- Verification: a second 2 MiB read matched the original SHA-256 exactly.

## Working Read Commands

From this workspace:

```powershell
.\work\smartlink_flash\smtlink_winpt.exe '\\.\E:' inquiry init flash_id
.\work\smartlink_flash\smtlink_winpt.exe '\\.\E:' init read_flash 0 2M outputs\jointbees_smtlink_stock_2m.bin
```

## Working Verify / Write Helper

The Windows helper also supports sector CRC checks and 4 KiB-aware flash writes:

```powershell
.\work\smartlink_flash\smtlink_winpt.exe '\\.\E:' init check_flash 0x59000
.\work\smartlink_flash\smtlink_winpt.exe '\\.\E:' init write_flash <flash_addr> <file_offset> <size> <patched_file>
```

The helper reads the existing 4 KiB sector, applies the requested patch, erases only if a changed bit needs to go from `0` to `1`, writes the full 4 KiB page, then verifies the device CRC.

For a first mod, prefer same-length UI string changes inside one 4 KiB sector. Avoid changing code, block sizes, pointers, compression formats, or anything before the firmware can be restored reliably.

## Early Findings

- The firmware contains multilingual UI strings.
- English UI strings begin around `0x59300` to `0x59d00`.
- Example offsets:
  - `yp3_2.0.40`: `0x4f450`
  - `Musica`: `0x54325`
  - `Ebook`: `0x5432c`
  - `Bluetooth`: `0x5435f`
  - `Factory Settings`: `0x59415`
  - `Please turn on bluetooth`: `0x59cbc`

Do not flash modified firmware until a specific patch has been tested against this backup.
