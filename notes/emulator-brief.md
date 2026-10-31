# Chip emulator: brief for a separate session (to start from the desktop app)

Goal: run the REAL firmware (`firmware/stock_yp3_2.0.40.bin`, and our `sdk/build-home/home_fw.bin`) on an emulated
SL6801 (Cortex-M4F, FreeRTOS, LVGL 8.0.2, 128x160 RGB565 LCD, touch, microSD/FatFs) so apps can be tested without a
USB flash cycle. Not a PC rebuild of the apps (the user rejected that).

First steps (offline): read README.md, notes/*.md, sdk/syms/*.txt and tools/smartlink/upstream (README, smtlink_dump.c,
payload/sl6801_sys.h); write notes/emulator-plan.md comparing QEMU (custom armv7m machine), Renode and Unicorn
(hand-written NVIC/SysTick/PendSV), pick one, and stage it: boot path (mask ROM -> HLKJ bootloader RAM 0x81FBC0 -> FIRM
XIP 0xC00000), FreeRTOS tick/PendSV/SVC, LCD (or hook LVGL flush_cb), touch (LVGL indev read_cb), SD (diskio/SDIO),
audio dev_write, RTC, task watchdog (0xD664CC, /dev/wdog). Keep the firmware binary unmodified; prefer high-level hooks
where register maps are unknown.

Needs the user + player: mask ROM dump, never taken yet (ROM functions: printf 0x2B0, memcpy 0xB2A, memset 0xBAA,
pvPortMalloc 0x9D50, vPortFree 0x9E3C, xTaskCreate 0x8A30, vTaskDelay 0xA500). In update mode, from mp3-player/:
`sudo tools/smartlink/bin/smtlink_dump --wait 5 init read_mem 0 0x10000 backups/rom_0000_64k.bin`
(read_mem loads a tiny RAM payload; flash is never written). Optional: a live RAM snapshot in card-reader mode.
Rules: never write flash or run USB commands without the user; the user types sudo passwords themselves.
