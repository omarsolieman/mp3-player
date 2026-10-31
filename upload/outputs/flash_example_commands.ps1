# Example PowerShell flash commands — replace `flash_tool` with your flasher
# Backup full flash first (device-specific):
# flash_tool read-full flash_backup.bin

# Write trampoline sector (replace with your tool's sector write syntax):
# flash_tool write-sector 0x001C4000 .\patch_sector_001c4000.bin

# Write label-table sector
# flash_tool write-sector 0x00054000 .\patch_sector_00054000.bin

# Verify by reading back the modified bytes
# flash_tool read-bytes 0x00054038 4 read_back.bin
# Compare:
# fc read_back.bin .\backup_label_0x00054038.bin
