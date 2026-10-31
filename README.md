# YP3 MP3 player: reverse engineering + app SDK

Player: Smartlink SL6801 ("Jointbees YP3"), firmware `yp3_2.0.40`, Cortex-M4F, FreeRTOS, LVGL v8.0.2,
2 MiB SPI flash mapped at 0xC00000. Update mode (USB 301a:2800) is in mask ROM.

| Folder | What |
|---|---|
| `firmware/` | read-only images: `stock_yp3_2.0.40.bin` (original dump), `device_before_sdk_20261029.bin` (player as found today) |
| `sdk/` | app SDK: `include/yp3.h`, symbol maps in `syms/`, `build.py`, example `apps/hello` |
| `tools/flash.sh` | backup / verify / write / restore over USB (wraps `smartlink/bin/smtlink_dump`) |
| `notes/` | `framework.md` (memory map, pages, hook), `lvgl.md` (LVGL API + struct layouts), `flashing.md` |
| `ghidra/` | Ghidra 12.2 project (`yp3.gpr`); `bin/gq` queries it from the shell, `.mcp.json` exposes it as the `ghidra` MCP server |
| `upload/` | earlier work copied from the NAS share (untrusted hints; its pointer-base assumption 0xC01588 is wrong) |

## Make an app
1. Copy `sdk/apps/hello` to `sdk/apps/<name>` and edit `main.c` (plain LVGL 8.0 C, see `yp3.h` for what exists).
2. `python3 sdk/build.py apps/<name>` -> `sdk/build/<name>_fw.bin` (stock firmware + app at file 0x30000,
   inside an unused zero block of FIRM, + the Alarm page hook).
3. Player in update mode (off, hold the boot key, plug USB), then `tools/flash.sh write sdk/build/<name>_fw.bin`.
4. On the player: main menu -> Alarm (item 6) opens the app. Back returns to the menu.
   Alarm was chosen because its presenter opens the page without card or media-database checks
   (stock Ebook crashes on this player's card). The page's reply-table entry is replaced too, so
   the presenter's alarm updates go to `sdk/lib/runtime.c` instead of stock code.

Rules for app code: no writable globals (keep state in `yp3_page_begin()` memory), keep stack use small,
build UI on `lv_scr_act()`, leave with `yp3_exit_to_menu()`, call only functions listed in `sdk/syms/`.
Go back to the original firmware any time with `tools/flash.sh restore firmware/stock_yp3_2.0.40.bin`.
