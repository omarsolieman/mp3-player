import os
import struct

FIRMWARE_FILE = "jointbees_smtlink_stock_2m_work.bin"
BASE_ADDR = 0x00C00000

TARGETS = {
    "Password Input Create": 0x000CE422,
    "Password Input Button CB": 0x000CE455,
    "LVGL Textarea Update": 0x000D90F7
}

def find_push_lr(fw, start_idx):
    start_idx = start_idx & ~1
    # Scan backward for PUSH {..., LR} which marks the start of an ARM function
    for i in range(start_idx, max(0, start_idx - 2000), -2):
        if fw[i+1] == 0xB5:
            if fw[i] in [0x00, 0x10, 0x30, 0x70, 0xF0, 0x08, 0x18, 0x38, 0x78, 0xF8]:
                return i
    return -1

def main():
    print("=== CALCULATOR API SCOUT ===")
    if not os.path.exists(FIRMWARE_FILE):
        print(f"[-] Missing {FIRMWARE_FILE}!")
        return

    with open(FIRMWARE_FILE, "rb") as f:
        fw = bytearray(f.read())
        
    # 1. Dump Menu Dispatcher Assembly
    print("\n--- Scouting Menu Dispatcher ---")
    idx = 0x00056544
    print(f"[+] Dumping 128 bytes at 0x{idx:08X}:")
    for i in range(idx, idx + 128, 16):
        chunk = fw[i:i+16]
        print(f"  {i:08X}: " + " ".join(f"{b:02X}" for b in chunk))

    # 2. Dump String-Referenced Functions
    for name, str_offset in TARGETS.items():
        print(f"\n--- Scouting {name} ---")
        ptr_bytes = struct.pack("<I", BASE_ADDR + str_offset)
        idx = fw.find(ptr_bytes)
        
        if idx == -1:
            print("[-] String pointer not found.")
            continue
            
        func_start = find_push_lr(fw, idx)
        if func_start == -1:
            func_start = idx - 64 # Fallback
            
        print(f"[+] Function block at file offset: 0x{func_start:08X}")
        for i in range(func_start, func_start + 128, 16):
            chunk = fw[i:i+16]
            print(f"  {i:08X}: " + " ".join(f"{b:02X}" for b in chunk))

    print("\n[!] Please copy and paste this output to the AI!")

if __name__ == "__main__":
    main()