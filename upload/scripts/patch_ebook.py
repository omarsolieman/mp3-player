from pathlib import Path
import json

# 1. Setup Paths
fw_path = Path('../outputs/jointbees_smtlink_stock_2m_work.bin')
out_dir = Path('../outputs')
assert fw_path.exists(), f"Firmware not found at {fw_path}"

# Load firmware into a mutable bytearray
b = bytearray(fw_path.read_bytes())

# 2. Define Architecture Rules & Offsets
ptr_base = 0x00c01588
trampoline_file_off = 0x001C4000
label_ptr_file_off = 0x00054038
sector_size = 4096

# 3. Build a tiny Thumb trampoline: BX LR (returns immediately)
trampoline_code = bytes([0x70, 0x47])  # 0x4770 little-endian -> BX LR
# Pad to exact SPI Flash sector size (4KB) with 0xFF (empty flash state)
trampoline_sector = trampoline_code + b'\xff' * (sector_size - len(trampoline_code))

# Backup original pointer bytes
orig_label_bytes = bytes(b[label_ptr_file_off:label_ptr_file_off+4])

# Compute trampoline virtual address and pointer value (Thumb => low bit = 1)
trampoline_virtual = ptr_base + trampoline_file_off
new_label_ptr = (trampoline_virtual | 1) & 0xFFFFFFFF
new_label_bytes = new_label_ptr.to_bytes(4, 'little')

# 4. Apply patches in-memory
b[trampoline_file_off:trampoline_file_off+sector_size] = trampoline_sector
b[label_ptr_file_off:label_ptr_file_off+4] = new_label_bytes

# 5. Write out the patched full image
patched_fw = out_dir / 'jointbees_trampoline_ebook.bin'
patched_fw.write_bytes(bytes(b))

# 6. Write out specific 4K sector patch files
sec1 = out_dir / f'patch_sector_{trampoline_file_off:08x}.bin'
sec1.write_bytes(trampoline_sector)

# Calculate the sector start for the label pointer (0x00054038 resides in sector 0x00054000)
label_sector_start = 0x00054000
sec2 = out_dir / f'patch_sector_{label_sector_start:08x}.bin'
sec2.write_bytes(bytes(b[label_sector_start:label_sector_start+sector_size]))

# Write backup and metadata
backup_lbl = out_dir / 'backup_label_0x00054038.bin'
backup_lbl.write_bytes(orig_label_bytes)

meta = {
    'ptr_base': hex(ptr_base),
    'trampoline_file_off': hex(trampoline_file_off),
    'trampoline_virtual': hex(trampoline_virtual),
    'trampoline_thumb_ptr': hex(new_label_ptr),
    'label_ptr_file_off': hex(label_ptr_file_off),
    'original_label_bytes': orig_label_bytes.hex(),
    'new_label_bytes': new_label_bytes.hex(),
    'patched_fw': str(patched_fw.name),
    'sector_patch_files': [sec1.name, sec2.name],
}

(out_dir / 'ebook_trampoline_patch.json').write_text(json.dumps(meta, indent=2))

print(f"✅ Wrote patched firmware to {patched_fw.name}")
print(f"✅ Wrote sector patches: {sec1.name}, {sec2.name}")
print(f"✅ Wrote backup: {backup_lbl.name}")
print("✅ Wrote metadata: ebook_trampoline_patch.json")