import struct
import os

FIRMWARE_FILE = "jointbees_smtlink_stock_2m_work.bin"
# The base address you identified
POINTER_BASE = 0x00c01588

# The core LVGL strings we need to hook to build a calculator
TARGETS = {
    "lv_disp_get_scr_act": 0x000d1df6,
    "lv_obj_add_event_cb": 0x000d1f39,
    "lv_label_set_text":   0x000d8e6e,
    "lv_btnmatrix_create": 0x000d8b70, 
    "lv_obj_del":          0x000d23e1
}

def main():
    print("--- LVGL API Hunter ---")
    if not os.path.exists(FIRMWARE_FILE):
        print(f"Error: Could not find {FIRMWARE_FILE}. Run this in the outputs folder.")
        return

    with open(FIRMWARE_FILE, "rb") as f:
        fw = f.read()

    for name, offset in TARGETS.items():
        # Try the base address you found, plus a few standard ARM firmware bases just in case
        vas_to_try = [
            POINTER_BASE + offset,
            0x08000000 + offset, 
            0x00000000 + offset,
            0x10000000 + offset
        ]
        
        found = False
        for va in vas_to_try:
            ptr_bytes = struct.pack("<I", va)
            idx = fw.find(ptr_bytes)
            
            if idx != -1:
                print(f"\n[+] Found '{name}' (Pointer VA: 0x{va:08X}) at file offset 0x{idx:08X}")
                
                # Extract 80 bytes before the pointer (which contains the ARM instructions)
                # and 16 bytes after it
                start = max(0, idx - 80)
                end = min(len(fw), idx + 16)
                
                hex_dump = ""
                for i in range(start, end, 16):
                    chunk = fw[i:i+16]
                    hex_dump += f"  {i:08X}: " + " ".join(f"{b:02X}" for b in chunk) + "\n"
                
                print(hex_dump)
                found = True
                break
                
        if not found:
            print(f"\n[-] Could not find pointer for '{name}'")

if __name__ == "__main__":
    main()