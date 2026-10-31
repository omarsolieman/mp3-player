import os

NEW_FW = "jointbees_calc_visuals.bin"
SECTOR_OFFSET = 0x000CC000
SECTOR_SIZE = 4096
SECTOR_FILE = "patch_sector_000cc000.bin"

def main():
    print("=== PREPARING FLASH ===")
    
    # 1. Extract the 4 KiB sector
    if os.path.exists(NEW_FW):
        with open(NEW_FW, "rb") as f:
            f.seek(SECTOR_OFFSET)
            sector_data = f.read(SECTOR_SIZE)
            
        with open(SECTOR_FILE, "wb") as f:
            f.write(sector_data)
            
        print(f"[+] Successfully extracted {SECTOR_FILE} (4 KiB).")
        print("[+] This is much safer to flash than the entire 2MB firmware!")
    else:
        print(f"[-] Error: {NEW_FW} not found. Did you run Phase 2?")

    # 2. Investigate the flashing tool
    print("\n=== FLASHER TOOL INVESTIGATION ===")
    print("Reading your existing flash scripts to build a custom 1-click flasher...\n")
    
    for ps1_file in ["flash_example_commands.ps1", "flash_smtlink_apply.ps1"]:
        if os.path.exists(ps1_file):
            print(f"--- Contents of {ps1_file} ---")
            with open(ps1_file, "r", encoding="utf-8", errors="ignore") as f:
                print(f.read().strip())
            print("-" * 40)
        else:
            print(f"[-] Could not find {ps1_file}")
            
    print("\n[!] Please copy and paste this entire output back to me!")

if __name__ == "__main__":
    main()