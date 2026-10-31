import os
import struct

FIRMWARE_FILE = "jointbees_smtlink_stock_2m_work.bin"
SECTOR_SIZE = 4096

# The exact memory address of the Dictionary App (Found in your scout dump!)
DICT_APP_VA = 0x00D4D329 

# Ebook Menu Struct Pointer
EBOOK_HANDLER_OFFSET = 0x053288

# Visual Patches
ALPHABET_OFFSET = 0x000CC6D6
ENTER_OFFSET = 0x000CC6F1
NEW_KEYPAD = b"789+456-123*0.C=\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00"
NEW_ENTER = b"Calc!\x00"

def main():
    print("=== THE NATIVE CALCULATOR HIJACKER ===")
    if not os.path.exists(FIRMWARE_FILE):
        print(f"[-] Missing {FIRMWARE_FILE}!")
        return

    with open(FIRMWARE_FILE, "rb") as f:
        fw = bytearray(f.read())

    changed_sectors = set()

    # 1. Hijack the Main Menu Ebook Button
    print("[+] Linking Ebook Menu Icon to Dictionary App...")
    fw[EBOOK_HANDLER_OFFSET : EBOOK_HANDLER_OFFSET+4] = struct.pack("<I", DICT_APP_VA)
    changed_sectors.add(EBOOK_HANDLER_OFFSET & ~(SECTOR_SIZE - 1))

    # 2. Apply Visual Patches (Convert Keyboard to Numpad)
    print("[+] Applying Calculator Numpad Visuals...")
    fw[ALPHABET_OFFSET : ALPHABET_OFFSET + len(NEW_KEYPAD)] = NEW_KEYPAD
    fw[ENTER_OFFSET : ENTER_OFFSET + len(NEW_ENTER)] = NEW_ENTER
    changed_sectors.add(ALPHABET_OFFSET & ~(SECTOR_SIZE - 1))

    # 3. Extract Sectors
    print("\n[+] Extracting sectors for safe flashing...")
    patches = []
    for sector_base in changed_sectors:
        sector_file = f"patch_sector_{sector_base:08x}.bin"
        with open(sector_file, "wb") as f:
            f.write(fw[sector_base : sector_base + SECTOR_SIZE])
        patches.append((sector_base, sector_file))
        print(f"    -> {sector_file}")

    # 4. Generate Flasher
    ps1_code = f"param([string]$DevicePath = '\\\\.\\E:', [string]$SmtExe = '..\\work\\smartlink_flash\\smtlink_winpt.exe')\n"
    ps1_code += "Write-Host '=== NATIVE CALCULATOR FLASHER ===' -ForegroundColor Cyan\n"
    ps1_code += "Write-Host '[!] IF IT FAILS, CHANGE E: TO YOUR MP3 PLAYER DRIVE LETTER IN THIS SCRIPT!' -ForegroundColor Red\n"
    
    for addr, file in patches:
        ps1_code += f"Write-Host '[+] Flashing {file}...' -ForegroundColor Yellow\n"
        ps1_code += f"$f = Join-Path -Path $PWD -ChildPath '{file}'\n"
        # 0x0 here ensures we read from the start of our 4KB patch file!
        ps1_code += f"& $SmtExe $DevicePath init write_flash 0x{addr:X} 0x0 4096 $f\n"
        
    ps1_code += "Write-Host '[+] Flash complete! Safely eject and test.' -ForegroundColor Green\n"

    with open("flash_calculator_native.ps1", "w") as f:
        f.write(ps1_code)
    print("\n[+] Created 'flash_calculator_native.ps1'.")

if __name__ == "__main__":
    main()