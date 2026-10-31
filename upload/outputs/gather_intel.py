import os

FILES_TO_DUMP = [
    "backup_label_0x00054038.bin",
    "ebook_trampoline_patch.json",
    "label_to_handler_correlations.txt",
    "handler_calls_566xx.txt",
    "ui_string_hits.txt",
    "menu_handler_map.json"
]

def main():
    print("=== GATHERING FIRMWARE INTEL ===")
    for filename in FILES_TO_DUMP:
        if not os.path.exists(filename):
            print(f"\n[-] Skipping {filename} (Not found)")
            continue
            
        print(f"\n=== {filename} ===")
        if filename.endswith(".bin"):
            with open(filename, "rb") as f:
                data = f.read()
                print("Original Pointer HEX: " + " ".join(f"{b:02X}" for b in data))
        else:
            with open(filename, "r", encoding="utf-8", errors="ignore") as f:
                lines = f.readlines()
                # Print up to 100 lines so we don't flood your console
                print("".join(lines[:100]).strip())
                if len(lines) > 100:
                    print(f"\n... (Truncated {len(lines) - 100} additional lines)")

if __name__ == "__main__":
    main()