# Ebook Trampoline — Summary & Next Steps

## Overview
- Goal: Add a minimal trampoline that runs when the `Ebook` menu entry is selected.
- Approach: Place a tiny Thumb trampoline in a free 4 KiB flash sector and update a single menu pointer to jump to it.
- Safety: Only two sectors modified (trampoline sector + menu/label sector). Original bytes backed up.

## What we did
- Extracted strings and located `Ebook` at file offset `0x0005432c` (see `outputs/strings_extracted.txt`).
- Identified pointer-base used by firmware: `0x00c01588` (used to compute virtual addresses).
- Mapped label/menu candidates and found the relevant label entry (label index 14) that corresponds to the `Ebook` UI entry.
- Verified a free sector at file offset `0x001C4000` (all `0xFF`) for trampoline placement.
- Wrote a tiny Thumb trampoline (two bytes: `BX LR`) into sector `0x001C4000`.
- Replaced the 4-byte handler pointer at file offset `0x00054038` with the trampoline pointer (virtual address | 1 for Thumb).
- Produced patches, backup, and metadata files in `outputs/`.

## Artifacts created
- Patched full image: [outputs/jointbees_trampoline_ebook.bin](outputs/jointbees_trampoline_ebook.bin)
- Trampoline sector (4 KiB): [outputs/patch_sector_001c4000.bin](outputs/patch_sector_001c4000.bin)
- Label-table sector (4 KiB) with modified pointer: [outputs/patch_sector_00054000.bin](outputs/patch_sector_00054000.bin)
- Backup of original 4 bytes at `0x00054038`: [outputs/backup_label_0x00054038.bin](outputs/backup_label_0x00054038.bin)
- Metadata JSON: [outputs/ebook_trampoline_patch.json](outputs/ebook_trampoline_patch.json)
- Script used to create these artifacts: [scripts/write_trampoline_patch.py](scripts/write_trampoline_patch.py)

## Patch details (from metadata)
- Pointer base: `0x00c01588`
- Trampoline file offset: `0x001C4000`
- Trampoline virtual address: `ptr_base + 0x001C4000` (see metadata for exact hex)
- Label pointer file offset updated: `0x00054038`
- New label pointer written: (trampoline_virtual | 1) — stored in `ebook_trampoline_patch.json`.

## How to flash (brief)
1. Back up your current device firmware image (dump full flash) before flashing anything.
2. Prefer flashing the two 4 KiB sectors only (safer than overwriting entire image):

```powershell
# Example using vendor tool (replace with your flasher commands):
flash_tool write-sector 0x001C4000 patch_sector_001c4000.bin
flash_tool write-sector 0x00054000 patch_sector_00054000.bin
```

3. Reboot device and test the `Ebook` menu entry.

## How to revert
- Restore the original 4 bytes at `0x00054038` using `outputs/backup_label_0x00054038.bin` (write back into the sector). If needed, erase the trampoline sector (fill with 0xFF) or restore from a full backup.

Example revert commands:

```powershell
# restore label pointer only
flash_tool write-bytes 0x00054038 backup_label_0x00054038.bin
# optionally erase trampoline sector (fill with 0xFF) or restore backup sector
flash_tool erase-sector 0x001C4000
```

## Remaining / Recommended next work
- Replace the noop trampoline with a small custom app that shows a message or performs a safe demonstrator action.
- Implement a safe, non-destructive handler that calls the original handler after logging (if desired). That requires locating and preserving the original handler pointer and jump sequence.
- Add checksums/CRC verification for the patched sectors and test on an emulator or safe hardware first.
- Document exact flashing commands for your specific flasher and include verification steps (readback + compare).
- Expand the mapping work to fully verify all label→handler correlations for other menu entries.

## Assumptions & Notes
- Thumb functions require the low-bit set in pointers — we set LSB=1 when writing the handler pointer.
- We used a single small BX LR trampoline for maximum safety (immediate return). Replace with more functionality only after testing.
- All file offsets above are file offsets into the 2 MiB firmware image (`outputs/jointbees_smtlink_stock_2m_work.bin`).


If you want, I can:
- Replace the noop trampoline with a demonstrator that shows a message (and then returns).
- Produce a small `restore_patch.ps1` script that reverts the single modified pointer automatically.
- Generate exact, device-specific flashing commands if you provide the flasher tool name/version. 
