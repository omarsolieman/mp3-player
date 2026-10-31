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

def find_push_lr(fw, start_idx):
    # Scan backwards to find the standard ARM Thumb function start: PUSH {..., LR}
    start_idx = start_idx & ~1
    for i in range(start_idx, max(0, start_idx - 4000), -2):
        if fw[i+1] == 0xB5: # B5 is the Thumb opcode for PUSH containing LR
            if fw[i] in [0x00, 0x10, 0x30, 0x70, 0xF0, 0x08, 0x18, 0x38, 0x78, 0xF8]:
                return i
    return -1

def find_func_by_string(fw, str_offset):
    ptr = struct.pack("<I", BASE_ADDR + str_offset)
    idx = fw.find(ptr)
    if idx == -1: return -1
    return find_push_lr(fw, idx)

def main():
    print("=== ULTIMATE CALCULATOR HIJACKER ===")
    
    if not os.path.exists(FIRMWARE_FILE):
        print(f"[-] Missing {FIRMWARE_FILE}!")
        return

    with open(FIRMWARE_FILE, "rb") as f:
        fw = bytearray(f.read())

    # 1. Apply Visual Patches (Convert Keyboard to Numpad)
    print("[+] Applying Calculator Visuals...")
    fw[ALPHABET_OFFSET : ALPHABET_OFFSET + len(NEW_KEYPAD)] = NEW_KEYPAD
    fw[ENTER_OFFSET : ENTER_OFFSET + len(NEW_ENTER)] = NEW_ENTER

    # 2. Find Dictionary App Entry Point
    dict_func = find_func_by_string(fw, 0x000CC651) # "page_dict_input_create"
    if dict_func == -1:
        print("[-] Could not find Dictionary App. Aborting.")
        return
        
    dict_va = (BASE_ADDR + dict_func) | 1 # | 1 for Thumb mode
    print(f"[+] Found Dictionary App at Virtual Address: 0x{dict_va:08X}")

    # 3. Hijack Ebook Apps & "No Ebook" Errors
    ebook_targets = {
        "Ebook List App": 0x000CC92C,
        "Ebook Read App": 0x000CCACB,
        "Ebook BG App": 0x000CC7A1,
        "No Ebooks Error (EN)": 0x000594C4,
        "No Ebooks Error (IT)": 0x00054619
    }

    changed_sectors = set()
    changed_sectors.add(ALPHABET_OFFSET & ~(SECTOR_SIZE - 1))

    print("[+] Injecting ARM Hooks into Ebook functions...")
    for name, str_offset in ebook_targets.items():
        target_func = find_func_by_string(fw, str_offset)
        if target_func != -1:
            print(f"    -> Hooked '{name}' at file offset 0x{target_func:08X}")
            
            # ARM Thumb Assembly to jump to our Dictionary App
            # LDR R0, [PC, #4]
            # BX R0
            # NOP
            # .word DICTIONARY_ADDRESS
            hook = bytearray([0x01, 0x48, 0x00, 0x47, 0x00, 0xBF])
            hook += struct.pack("<I", dict_va)
            
            # Overwrite the start of the Ebook function with our hook!
            fw[target_func : target_func+len(hook)] = hook
            changed_sectors.add(target_func & ~(SECTOR_SIZE - 1))

    # 4. Extract only the modified 4KB sectors
    print("\n[+] Extracting modified 4KB sectors for safe flashing...")
    patches = []
    for sector_base in changed_sectors:
        sector_file = f"patch_sector_{sector_base:08x}.bin"
        with open(sector_file, "wb") as f:
            f.write(fw[sector_base : sector_base + SECTOR_SIZE])
        patches.append((sector_base, sector_file))
        print(f"    -> Saved {sector_file}")

    # 5. Generate the PowerShell 1-Click Flasher
    ps1_code = f"""param(
  [string]$DevicePath = "\\\\.\\E:",
  [string]$SmtExe = "..\\work\\smartlink_flash\\smtlink_winpt.exe"
)
Write-Host "=== ULTIMATE CALCULATOR FLASHER ===" -ForegroundColor Cyan
"""
    for addr, file in patches:
        ps1_code += f"Write-Host '[+] Flashing {file}...' -ForegroundColor Yellow\n"
        ps1_code += f"& $SmtExe $DevicePath init write_flash 0x{addr:X} 0x{addr:X} 4096 $PWD\\{file}\n"
    
    ps1_code += "Write-Host '[+] Flash complete! Safely eject and test.' -ForegroundColor Green\n"

    with open("flash_calculator_ultimate.ps1", "w") as f:
        f.write(ps1_code)
    print("\n[+] Created 'flash_calculator_ultimate.ps1'. Run it to flash your device!")

if __name__ == "__main__":
    main()