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
    start_idx = start_idx & ~1
    for i in range(start_idx, max(0, start_idx - 4000), -2):
        if fw[i+1] == 0xB5:
            if fw[i] in [0x00, 0x10, 0x30, 0x70, 0xF0, 0x08, 0x18, 0x38, 0x78, 0xF8]:
                return i
    return -1

def main():
    print("=== THE SAFE CALCULATOR HIJACKER ===")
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

    # 2. Find Dictionary App
    dict_idx = fw.find(struct.pack("<I", BASE_ADDR + 0x000CC651)) # page_dict_input_create
    dict_func = find_push_lr(fw, dict_idx)
    if dict_func == -1:
        print("[-] Could not find Dictionary App.")
        return
    dict_va = (BASE_ADDR + dict_func) | 1
    print(f"[+] Found Dictionary App at 0x{dict_va:08X}")

    # 3. Hook the "Device Information" App instead
    print("[+] Hunting for 'Device Information' App Handler...")
    device_info_idx = fw.find(struct.pack("<I", BASE_ADDR + 0x000CE290)) # page_device_info_create
    if device_info_idx == -1:
        print("[-] Could not find Device Info app.")
        return
        
    target_func = find_push_lr(fw, device_info_idx)
    if target_func == -1:
        print("[-] Could not find Device Info start.")
        return

    print(f"    -> Hooking 'Device Info' at file offset 0x{target_func:08X}")

    # Alignment-safe ARM Thumb Hook
    hook = bytearray()
    if target_func % 4 != 0:
        hook += b"\x00\xBF" # NOP to align to 4-byte boundary
        
    hook += b"\x00\x4B" # LDR R3, [PC, #0]
    hook += b"\x18\x47" # BX R3
    hook += struct.pack("<I", dict_va) # Pointer to Dictionary App

    fw[target_func : target_func + len(hook)] = hook
    changed_sectors.add(target_func & ~(SECTOR_SIZE - 1))

    # 4. Extract Sectors
    print("\n[+] Extracting sectors for flashing...")
    patches = []
    for sector_base in changed_sectors:
        sector_file = f"patch_sector_{sector_base:08x}.bin"
        with open(sector_file, "wb") as f:
            f.write(fw[sector_base : sector_base + SECTOR_SIZE])
        patches.append((sector_base, sector_file))
        print(f"    -> {sector_file}")

    # 5. Generate Flasher
    ps1_code = f"param([string]$DevicePath = '\\\\.\\E:', [string]$SmtExe = '..\\work\\smartlink_flash\\smtlink_winpt.exe')\n"
    ps1_code += "Write-Host '=== SAFE CALCULATOR FLASHER ===' -ForegroundColor Cyan\n"
    for addr, file in patches:
        ps1_code += f"Write-Host '[+] Flashing {file}...' -ForegroundColor Yellow\n"
        ps1_code += f"$f = Join-Path -Path $PWD -ChildPath '{file}'\n"
        ps1_code += f"& $SmtExe $DevicePath init write_flash 0x{addr:X} 0x0 4096 $f\n"
    ps1_code += "Write-Host '[+] Flash complete! Safely eject and test.' -ForegroundColor Green\n"

    with open("flash_calculator_safe.ps1", "w") as f:
        f.write(ps1_code)
    print("\n[+] Created 'flash_calculator_safe.ps1'.")

if __name__ == "__main__":
    main()