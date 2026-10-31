import struct
import os

FIRMWARE_FILE = "jointbees_smtlink_stock_2m_work.bin"

# String offsets from your dump
TARGETS = {
    "lv_disp_get_scr_act": 0x000d1df6,
    "lv_obj_add_event_cb": 0x000d1f39,
    "lv_label_set_text":   0x000d8e6e,
    "btnm->button_areas":  0x000d8ba7,
    "lv_obj_del":          0x000d23e1,
    "page_dict_input":     0x000cc651 
}

def main():
    print("=== FIRMWARE AUTO-REVERSER ===")
    if not os.path.exists(FIRMWARE_FILE):
        print(f"[-] Missing {FIRMWARE_FILE}! Please run this in the outputs folder.")
        return

    with open(FIRMWARE_FILE, "rb") as f:
        fw = f.read()

    for name, str_offset in TARGETS.items():
        print(f"\nScanning for '{name}' (String offset: 0x{str_offset:08X})...")
        found = False
        
        # Brute-force the base address from 0x00000000 up to 0x10000000
        for base_mb in range(0, 0x100):
            base = base_mb * 0x100000
            va = base + str_offset
            ptr_bytes = struct.pack("<I", va)
            
            # Find all occurrences of this pointer
            idx = fw.find(ptr_bytes)
            while idx != -1:
                print(f"  [+] FOUND Pointer 0x{va:08X} at file offset 0x{idx:08X} (Base: 0x{base:08X})")
                
                # Dump 32 bytes before and 16 bytes after to get the raw ARM assembly
                start = max(0, idx - 32)
                end = min(len(fw), idx + 16)
                dump = ""
                for i in range(start, end, 16):
                    chunk = fw[i:i+16]
                    dump += f"    {i:08X}: " + " ".join(f"{b:02X}" for b in chunk) + "\n"
                print(dump)
                found = True
                
                # Search for next occurrence
                idx = fw.find(ptr_bytes, idx + 4)
                
        if not found:
            print("  [-] Not found as a direct literal pointer.")

if __name__ == "__main__":
    main()