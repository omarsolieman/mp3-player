import os
import struct

FIRMWARE_FILE = "jointbees_smtlink_stock_2m_work.bin"

# We are searching for the pointer to the Main Menu's Ebook Button Callback
TARGETS = {
    "Ebook Button Callback": 0x00C4CA2C,  # String: "page1_ebook_build_cb"
    "No Ebooks Error": 0x00C594C4         # String: "No Ebooks Detected"
}

def main():
    print("=== MAIN MENU SCOUT ===")
    if not os.path.exists(FIRMWARE_FILE):
        print(f"[-] Missing {FIRMWARE_FILE}!")
        return

    with open(FIRMWARE_FILE, "rb") as f:
        fw = f.read()

    for name, ptr in TARGETS.items():
        print(f"\n--- Scanning for {name} ---")
        idx = 0
        found = False
        while True:
            idx = fw.find(struct.pack("<I", ptr), idx)
            if idx == -1: break
            
            print(f"[+] Found at file offset 0x{idx:08X}:")
            # Dump 128 bytes before and 16 bytes after to capture the ARM assembly
            start = max(0, idx - 128)
            end = min(len(fw), idx + 16)
            
            for i in range(start, end, 16):
                chunk = fw[i:i+16]
                print(f"  {i:08X}: " + " ".join(f"{b:02X}" for b in chunk))
                
            idx += 4
            found = True
            
        if not found:
            print("[-] Not found.")

    print("\n[!] Please copy and paste this output!")

if __name__ == "__main__":
    main()