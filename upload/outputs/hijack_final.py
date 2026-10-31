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
    return 0x00C00000 <= val <= 0x00E00000 and (val % 2 == 1)

def main():
    print("=== THE FINAL CALCULATOR HIJACKER ===")
    if not os.path.exists(FIRMWARE_FILE):
        print(f"[-] Missing {FIRMWARE_FILE}!")
        return

    with open(FIRMWARE_FILE, "rb") as f:
        fw = bytearray(f.read())

    changed_sectors = set()

    # 1. Apply Visual Patches
    print("[+] Applying Calculator Numpad Visuals...")
    fw[ALPHABET_OFFSET : ALPHABET_OFFSET + len(NEW_KEYPAD)] = NEW_KEYPAD
    fw[ENTER_OFFSET : ENTER_OFFSET + len(NEW_ENTER)] = NEW_ENTER
    changed_sectors.add(ALPHABET_OFFSET & ~(SECTOR_SIZE - 1))

    # 2. Rename Ebook -> Tbook
    print("[+] Renaming 'Ebook' to 'Tbook'...")
    fw[0x0005432C : 0x0005432C + 5] = b"Tbook"
    changed_sectors.add(0x0005432C & ~(SECTOR_SIZE - 1))

    # 3. Securely Locate Dictionary App Pointer
    print("[+] Hunting for Dictionary App Handler...")
    dict_str_ptr = struct.pack("<I", BASE_ADDR + 0x00054376)
    idx = 0
    dict_handler_ptr = None
    while True:
        idx = fw.find(dict_str_ptr, idx)
        if idx == -1: break
        
        # The pointer is 4 bytes after the string in the menu struct
        val = struct.unpack("<I", fw[idx+4 : idx+8])[0]
        if is_thumb_ptr(val):
            dict_handler_ptr = fw[idx+4 : idx+8]
            dict_va = val
            break
        idx += 4

    if not dict_handler_ptr:
        print("[-] Could not find Dictionary handler.")
        return

    print(f"    -> Found Dictionary App at 0x{dict_va:08X}")

    # 4. Inject 8-Byte ARM Trampoline
    print("[+] Injecting ARM Bypass Hook...")
    target_func = 0x001243A0
    
    # LDR R3, [PC, #0]   (00 4B)
    # BX R3              (18 47)
    # .word DICT_PTR
    hook = bytearray([0x00, 0x4B, 0x18, 0x47]) + dict_handler_ptr
    fw[target_func : target_func + len(hook)] = hook
    changed_sectors.add(target_func & ~(SECTOR_SIZE - 1))
    
    print(f"    -> Successfully injected Hook at 0x{target_func:08X}")

    # 5. Extract Sectors
    print("\n[+] Extracting sectors for flashing...")
    patches = []
    for sector_base in changed_sectors:
        sector_file = f"patch_sector_{sector_base:08x}.bin"
        with open(sector_file, "wb") as f:
            f.write(fw[sector_base : sector_base + SECTOR_SIZE])
        patches.append((sector_base, sector_file))
        print(f"    -> {sector_file}")

    # 6. Generate Flasher
    ps1_code = f"param([string]$DevicePath = '\\\\.\\E:', [string]$SmtExe = '..\\work\\smartlink_flash\\smtlink_winpt.exe')\n"
    ps1_code += "Write-Host '=== FINAL CALCULATOR FLASHER ===' -ForegroundColor Cyan\n"
    for addr, file in patches:
        ps1_code += f"Write-Host '[+] Flashing {file}...' -ForegroundColor Yellow\n"
        ps1_code += f"$f = Join-Path -Path $PWD -ChildPath '{file}'\n"
        ps1_code += f"& $SmtExe $DevicePath init write_flash 0x{addr:X} 0x0 4096 $f\n"
    ps1_code += "Write-Host '[+] Flash complete! Safely eject and test.' -ForegroundColor Green\n"

    with open("flash_calculator_final.ps1", "w") as f:
        f.write(ps1_code)
    print("\n[+] Created 'flash_calculator_final.ps1'. Check your Drive Letter and Run it!")

if __name__ == "__main__":
    main()