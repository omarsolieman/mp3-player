import os
import struct

FIRMWARE_FILE = "jointbees_smtlink_stock_2m_work.bin"
SECTOR_FILE = "patch_sector_00054000.bin"

# 0x00C56545 is the exact Thumb pointer for the Dictionary App Handler
DICT_HANDLER_BYTES = b"\x45\x65\xC5\x00"
EBOOK_PTR_OFFSET = 0x38 # 0x54038 - 0x54000

def main():
    print("=== PHASE 1: UI HIJACKER ===")
    
    # 1. Patch the menu sector
    if os.path.exists(SECTOR_FILE):
        with open(SECTOR_FILE, "rb") as f:
            data = bytearray(f.read())
        
        # Overwrite the Ebook handler with the Dictionary handler
        data[EBOOK_PTR_OFFSET : EBOOK_PTR_OFFSET+4] = DICT_HANDLER_BYTES
        
        with open(SECTOR_FILE, "wb") as f:
            f.write(data)
        print(f"[+] Patched {SECTOR_FILE} successfully!")
        print("[+] The 'Ebook' menu will now launch the Dictionary Keyboard UI.")
    else:
        print(f"[-] Error: {SECTOR_FILE} not found. Please place it in the same folder.")
    
    # 2. Scout the target for Phase 2 (Math Injection)
    if os.path.exists(FIRMWARE_FILE):
        print("\n[+] Scouting target function for Math Injection (Phase 2)...")
        with open(FIRMWARE_FILE, "rb") as f:
            fw = f.read()
            
        # We need the exact address of the Dictionary's Button Matrix Callback
        # String offset for "page_dict_input_btnm_process" is 0x000CC668
        targets = {
            "Button Callback": 0x000CC668,
            "Textarea Set API": 0x000D90F7
        }
        
        for name, offset in targets.items():
            target_va = 0x00C00000 + offset
            ptr_bytes = struct.pack("<I", target_va)
            idx = fw.find(ptr_bytes)
            
            if idx != -1:
                print(f"\n[+] Found {name} Pointer at file offset 0x{idx:08X}")
                start = max(0, idx - 48)
                end = min(len(fw), idx + 16)
                dump = ""
                for i in range(start, end, 16):
                    chunk = fw[i:i+16]
                    dump += f"  {i:08X}: " + " ".join(f"{b:02X}" for b in chunk) + "\n"
                print(dump)
            else:
                print(f"\n[-] {name} Pointer not found directly.")
                
        print("\n[+] Please copy this entire output to the AI so it can write the Calculator Math Parser!")
    else:
        print(f"[-] Firmware {FIRMWARE_FILE} not found, skipping scouting.")

if __name__ == "__main__":
    main()