import os

FIRMWARE_FILE = "jointbees_smtlink_stock_2m_work.bin"
OUTPUT_FILE = "jointbees_calc_visuals.bin"

# String offsets from the dump
ALPHABET_OFFSET = 0x000CC6D6
ENTER_OFFSET = 0x000CC6F1

# New Calculator Layout (padded with null bytes to erase the rest of the alphabet)
# Original: a b c d e f g h i j k l m n o p q r s t u v w x y z
NEW_KEYPAD = b"789+456-123*0.C=\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00"
NEW_ENTER = b"Calc!\x00"

def main():
    print("=== PHASE 2: UI VISUAL TRANSFORMATION ===")
    
    if not os.path.exists(FIRMWARE_FILE):
        print(f"[-] Error: {FIRMWARE_FILE} not found.")
        return

    with open(FIRMWARE_FILE, "rb") as f:
        fw = bytearray(f.read())
        
    print("[+] Patching keyboard layout strings...")
    
    # Overwrite the strings
    fw[ALPHABET_OFFSET : ALPHABET_OFFSET + len(NEW_KEYPAD)] = NEW_KEYPAD
    fw[ENTER_OFFSET : ENTER_OFFSET + len(NEW_ENTER)] = NEW_ENTER
    
    with open(OUTPUT_FILE, "wb") as f:
        f.write(fw)
        
    print(f"[+] Success! Saved as {OUTPUT_FILE}")
    print(f"[+] Flash this new firmware (or just sector 0x000CC000) to see your new Calculator Keypad!")
    
    # Write the C Hook Blueprint
    c_code = """
// --- CALCULATOR MATH PARSER HOOK ---
// This is the C code that replaces the Dictionary's "Calc!" button callback

#include <stdlib.h>

// LVGL 8 API Pointers (Found by our Python script!)
#define LV_TEXTAREA_SET_TEXT ((void (*)(void*, const char*))0x00CD90F7)
// Note: We would also need the pointer to LV_TEXTAREA_GET_TEXT and the active 'ta' object

void custom_calc_enter_callback(void* event) {
    // 1. Get the math string from the text area
    // const char* math_str = LV_TEXTAREA_GET_TEXT(ta_object);
    
    // 2. Parse the math (e.g. "12+5")
    // int result = parse_and_calculate(math_str);
    
    // 3. Convert result to string and update screen
    // char result_str[32];
    // itoa(result, result_str, 10);
    // LV_TEXTAREA_SET_TEXT(ta_object, result_str);
}
"""
    with open("calculator_hook.c", "w") as f:
        f.write(c_code)
    print("[+] Wrote 'calculator_hook.c' blueprint to disk.")

if __name__ == "__main__":
    main()