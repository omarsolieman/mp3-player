import os
import struct

FIRMWARE_FILE = "jointbees_smtlink_stock_2m_work.bin"
BASE_ADDR = 0x00C00000
SECTOR_SIZE = 4096

# Visual Patches
ALPHABET_OFFSET = 0x000CC6D6
ENTER_OFFSET = 0x000CC6F1
NEW_KEYPAD = b"789+456-123*0.C=\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00"
NEW_ENTER = b"Calc!\x00"

def is_thumb_ptr(val):
    # Validates if a number is a function pointer in this ARM chip
    return 0x00C00000 <= val <= 0x00E00000 and (val % 2 == 1)

def main():
    print("=== ULTIMATE CALCULATOR HIJACKER V3 ===")
    if not os.path.exists(FIRMWARE_FILE):
        print(f"[-] Missing {FIRMWARE_FILE}!")
        return

    with open(FIRMWARE_FILE, "rb") as f:
        fw = bytearray(f.read())

    changed_sectors = set()

    # 1. Apply Visual Patches
    print("[+] Applying Calculator Visuals...")
    fw[ALPHABET_OFFSET : ALPHABET_OFFSET + len(NEW_KEYPAD)] = NEW_KEYPAD
    fw[ENTER_OFFSET : ENTER_OFFSET + len(NEW_ENTER)] = NEW_ENTER
    changed_sectors.add(ALPHABET_OFFSET & ~(SECTOR_SIZE - 1))

    # 2. Dictionary Address
    dict_va = (BASE_ADDR + 0x0014D328) | 1 # The exact address we found earlier
    dict_va_bytes = struct.pack("<I", dict_va)

    # 3. Find Ebook Menu Struct
    # "Ebook" is located at file offset 0x0005432C
    ebook_str_va = BASE_ADDR + 0x0005432C
    ebook_str_bytes = struct.pack("<I", ebook_str_va)
    
    idx = 0
    found_handler = False
    while True:
        idx = fw.find(ebook_str_bytes, idx)
        if idx == -1: break
        
        print(f"\n[+] Found 'Ebook' string pointer at file offset 0x{idx:08X}")
        
        # The App Handler is exactly 4 bytes after the string pointer
        handler_offset = idx + 4
        current_handler_val = struct.unpack("<I", fw[handler_offset : handler_offset+4])[0]
        
        if is_thumb_ptr(current_handler_val):
            print(f"    -> Menu Handler Found: 0x{current_handler_val:08X}")
            print(f"    -> Overwriting with Dictionary App: 0x{dict_va:08X}")
            fw[handler_offset : handler_offset+4] = dict_va_bytes
            changed_sectors.add(handler_offset & ~(SECTOR_SIZE - 1))
            found_handler = True
            
        idx += 4

    if not found_handler:
        print("[-] Could not find the Ebook Menu Struct. Aborting.")
        return

    # Extract modified sectors
    print("\n[+] Extracting modified 4KB sectors for safe flashing...")
    patches = []
    for sector_base in changed_sectors:
        sector_file = f"patch_sector_{sector_base:08x}.bin"
        with open(sector_file, "wb") as f:
            f.write(fw[sector_base : sector_base + SECTOR_SIZE])
        patches.append((sector_base, sector_file))
        print(f"    -> Saved {sector_file}")

    # Generate PowerShell Script
    ps1_code = f"""param(
  [string]$DevicePath = "\\\\.\\E:",
  [string]$SmtExe = "..\\work\\smartlink_flash\\smtlink_winpt.exe"
)
Write-Host "=== ULTIMATE CALCULATOR FLASHER V3 ===" -ForegroundColor Cyan
Write-Host "[!] IF YOU GET 'GetLastError=2', EDIT THIS SCRIPT AND CHANGE 'E:' TO YOUR DRIVE LETTER!" -ForegroundColor Red
"""
    for addr, file in patches:
        ps1_code += f"Write-Host '[+] Flashing {file}...' -ForegroundColor Yellow\n"
        ps1_code += f"$f = Join-Path -Path $PWD -ChildPath '{file}'\n"
        ps1_code += f"& $SmtExe $DevicePath init write_flash 0x{addr:X} 0x0 4096 $f\n"
    
    ps1_code += "Write-Host '[+] Flash complete! Safely eject and test.' -ForegroundColor Green\n"

    with open("flash_calculator_v3.ps1", "w") as f:
        f.write(ps1_code)
    print("\n[+] Created 'flash_calculator_v3.ps1'. Run it!")

if __name__ == "__main__":
    main()