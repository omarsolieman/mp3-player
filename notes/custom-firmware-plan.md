# Plan: a firmware with only what we need

Status 2026-10-29: stock yp3_2.0.40 + our Toolbox (Alarm entry, app blob in the FIRM zero block).
This file compares ways to go further and lays out a staged path. Nothing here is started yet.

## What the stock image is made of (from notes/framework.md)
| Part | Where | Can we drop/replace it? |
|---|---|---|
| Mask ROM: boot, USB update mode, libc, FreeRTOS port (pvPortMalloc...) | chip, 0x0 | no, and no need: it is the safety net |
| HLKJ bootloader (copied to RAM 0x81FBC0) | file 0x60-0xC94B | keep as is (ROM checks its CRC; never touch) |
| FIRM: startup, drivers, FreeRTOS tasks, FatFs, BT stack, audio decoders, LVGL 8.0.2, the UI (presenter + view pages) | 0xE000-0x1BFF38 | everything above the drivers is replaceable |
| Resources (fonts, images, strings, 6 languages) | inside FIRM rodata ~0xC4714C-0xD18000 | largely droppable |
| TONE (prompt sounds) | 0x1C0000 | keep |
| PSMP settings | 0x1FC000 | keep |

Constraint that shapes everything: code runs in place (XIP) at fixed addresses, and we have no
source. We can't "remove" stock code and reuse its space for free; we can only stop calling it, and
reuse areas that are provably unused (like the 130 KiB zero block we use now).

## Options
### A. Keep extending stock (what we do now)
Hook pages, add apps in free space. Cheap, safe, and everything stock keeps working (music, BT audio,
FM, recorder). Limits: one hook per replaced page, 130 KiB of app space, apps live inside the stock
page system.

### B. Shell replacement (recommended next level)
Keep the stock drivers, tasks and services (audio, BT, FatFs, power, USB), but replace the UI:
* replace the home page create (page 1, `page_home_create` 0xD51494, case at file 0x1479B8) with our
  own launcher, which lists our apps **and** the stock features we want to keep (Music, BT, Settings),
  opening them through `pstr_enter_page` messages
* drop menu entries we don't want (Ebook is broken on this card anyway, Dictionary, Video, FM...)
* reuse playback, volume, brightness and clock through the presenter instead of re-implementing them
  (depends on the research agent's findings: notes/research.md)
Result: it feels like our own firmware, while the hard parts (codecs, Bluetooth, charging) stay stock.
More app space: resource areas of dropped features (e.g. dictionary data, video icons, 5 of the 6
languages) can be reused once proven unreferenced by the code we keep.

### C. Full custom firmware
Our own image in the FIRM partition, started by the stock bootloader (same FIRM header format), using
the ROM functions plus re-implemented or lifted drivers: LCD controller, touch, SD/FatFs, audio
DAC/I2S + an MP3 decoder (e.g. minimp3/helix), battery/charging, USB mass storage, and Bluetooth
(the hardest: the stock BT stack and radio calibration would have to be reused as a blob or dropped).
Full control and source for everything, but months of work and real brick-risk during bring-up
(recoverable through the ROM update mode, but every test is a flash cycle).

## Staged path (each stage is shippable)
1. **Now:** Toolbox apps (games, tools, file browser/reader) on the Alarm hook. Prove the SD-card API.
2. **Research:** playback/volume control, clock, brightness, battery, key events, settings storage
   (in progress, notes/research.md).
3. **Shell:** our launcher replaces the stock home page; stock Music/BT/Settings reachable from it;
   unwanted entries gone; menu labels ours. Keep the stock Alarm page reachable or retire it.
4. **Space:** map which resources are only used by dropped features; reclaim them for apps.
5. **Deep features** as research allows: music player UI of our own on top of the stock audio engine,
   BT controls, persistent app data (high scores, notes) in a file on the SD card.
6. **Optional, much later:** stand-alone firmware (option C), only if B hits a hard wall.

## Rules that keep it safe
* Never write sector 0 / the bootloader; never write PSMP from the PC; flash only through
  tools/flash.sh (backup + sector diff + full readback).
* Verify every hook from the decompiled code and a stock baseline before flashing
  (see memory: re-before-flashing).
