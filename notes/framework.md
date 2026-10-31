# YP3 (SL6801) firmware 2.0.40: memory map, page framework, app hook

Source: `firmware/stock_yp3_2.0.40.bin`. Everything was done offline with Ghidra (a scratch copy of the project, with extra
RAM blocks added: boot loader at 0x81FBC0, FIRM startup code at 0x804C00, .data/RAM code at 0x80CC40) plus Python byte checks.
Addresses are CPU addresses. Flash file offset = address - 0xC00000. Symbols are in `sdk/syms/firmware.txt`.

## 1. Memory map and boot chain

### Flash (2 MiB, XIP at 0xC00000..0xDFFFFF)
| File offset | What | Evidence |
|---|---|---|
| 0x000000-0x00005F | Boot header `HLKJ`: +4 load addr 0x81FBC0, +8 entry 0x820001, +0xC code offset 0x60, +0x10 code size 0xC8EC, **+0x14 CRC16 0x759D** of file[0x60:0x60+0xC8EC], +0x18 9, +0x1C 0x400, +0x20 0xD000 (partition table), +0x2C 1, **+0x5C CRC16 0x34DB of bytes 0x00..0x5B** | CRC-16/CCITT-FALSE (poly 0x1021, init 0xFFFF) of those ranges matches both stored values exactly |
| 0x000060-0x00C94B | Boot loader, runs from RAM 0x81FBC0 (file 0x4A0 = reset 0x820000). Vector table at file 0x60 | reset handler at 0x820000 matches; strings `boot--->...` |
| 0x00D000 | Partition table: u32 count=3, u32 3, u32 ver 0, then 16-byte entries {name[4], off, len, u16 crc16 at +12} | FIRM 0xE000/0x1B1F38/crc 0x7CCF, TONE 0x1C0000/0x2038/crc 0x9177, PSMP 0x1FC000/0x4000/0. FIRM and TONE CRCs match CRC-16/CCITT-FALSE |
| 0x00E000-0x00E02F | FIRM header: hdr_len 0x30, timestamp 0x83D9FB89, 0, 0, loadToRam 0x804C00, runFromRam 0x804C01, loadLength 0x1000, crc 0x8386 | field names come from the boot loader printf `firmware_header_len ...;timestamp ...;loadToRam ...;runFromRam ...;loadLength`. 0x8386 = CRC16 of file[0xE030:0xF030] |
| 0x00E030-0x00E42F | App vector table (XIP). SP 0x86A2B8. Also copied to RAM 0x800000 (0x400 bytes) by `firm_main` | |
| 0x00E430-0x00F42F | Startup code copied by the boot loader to RAM 0x804C00 (reset = 0x804C41) | `boot_load_firm` copies from FIRM+0x30+0x400 |
| 0x00F430-0x018A8D | small XIP code/data | |
| 0x018A8E-0x03946F | all zero (132 KiB padding) | |
| 0x039470-0x04714B | .data plus RAM-resident code image, copied to RAM 0x80CC40 (0xDCDC bytes) | `firm_copy_data` 0x80554C: flash_read(0x80CC40, 0xE030+0x2B440, 0x81A91C-0x80CC40) |
| 0x04714C-~0x118000 | rodata: strings (0xC48000..), language tables, fonts, images | |
| ~0x118000-0x1BFF37 | main Thumb code (presenter 0xD2xxxx, view 0xD4xxxx-0xD5xxxx, LVGL 0xD6xxxx-0xD7xxxx, FatFs 0xD94000-0xD9A000, libc 0xDBxxxx) | function density |
| 0x1C0000-0x1C2037 | TONE partition (prompt sounds, first entry `alarm1.mp3`) | |
| **0x1C2038-0x1FBFFF** | **0xFF, outside every partition** | no code literal or address computation hits 0x1C4000-0x1FBFFF / 0xDC4000-0xDFBFFF. A scan for constants in that range only found data bytes and instruction encodings (`and r0,r0,#0x1f`), no references from code. Firmware accesses flash only through the partition table (FIRM, TONE, PSMP) and the PSMP constant 0x1FF000. Confidence: high (not formally proven for computed addresses) |
| 0x1FC000-0x1FFFFF | PSMP key/value config store | |

### Checksums: is anything verified at boot?
* **FIRM CRC is NOT verified on a normal boot.** `boot_main` (0x8204EC) checks for a PC update and then an SD update, and otherwise calls `boot_load_firm` (0x820470). That function reads the FIRM header with `boot_read_headers` (0x820DA8), copies 0x1000 bytes to 0x804C00 with `boot_flash_read`, prints the header and jumps to `runFromRam`. It never reads the CRC fields. The only CRC comparison in the boot loader (`crc cmp %x %x`) is in the SD updater `boot_sd_update` (0x827850), which checks `0:\update.up`. The app firmware has no CRC string or check either. This explains why the Tbook image booted with a stale FIRM CRC.
* The ROM (not in the dump) presumably checks the boot header CRC (+0x5C) and the boot loader CRC (+0x14). **Do not modify file 0x0000-0xC94B.**
* To stay consistent with updater tools anyway, recompute the FIRM CRC after patching. Compute CRC-16/CCITT-FALSE over file[0xE000 : 0xE000+0x1B1F38] and store it little-endian as a u16 at **file 0xD01C**, leaving 0xD01E-0xD01F at 00 00. The FIRM partition length doesn't change because app code at 0x1C4000 lies outside FIRM. Python:
  `binascii.crc_hqx(img[0xE000:0xE000+0x1B1F38], 0xFFFF)`.
* Unknown: the FIRM header CRC 0x8386 covers file 0xE030..0xF02F (vector table plus part of the RAM code), and no code checks it. Leave that range untouched.

### RAM (app firmware)
| Range | Use |
|---|---|
| 0x800000-0x8003FF | copy of vector table (+ boot copies headers to 0x81D9B4..) |
| 0x804C00-0x805BFF | startup code (from file 0xE430) |
| 0x80CC40-0x81A91B | .data + RAM functions (memset 0x8114A0, RTOS queue/mutex 0x80D91C, 0x80DB48, 0x816C1E, ...) |
| 0x81A91C-0x86A2B7 | .bss (zeroed by `firm_reset`), includes view ctx pointer 0x81CA78, presenter ctx 0x823939; initial MSP = 0x86A2B8 |
| 0x870000-0x875FFF | extra heap region passed to `heap_regions_init` 0xD85F80 (medium) |
| 0x81FBC0-0x82C4AB / SP 0x83BE90 | boot loader only (overwritten by app .bss after boot) |

No region of RAM is safe for an app to own statically, because .bss runs right up to the stack. **Patched code in flash has no .data/.bss**, so all state must be allocated on a heap:
* `lv_mem_alloc` 0xD77B8C / `lv_mem_free` 0xD77B20 (LVGL TLSF pool; the view pages use it for their state), or
* `os_malloc` 0xD1ABCC / `os_calloc` 0xD1AC00, freed with ROM `vPortFree` 0x9E3C (FreeRTOS heap in ROM: pvPortMalloc 0x9D50, xPortGetFreeHeapSize 0x9E88). Upstream lists ROM malloc 0xC70/free 0xC74, but the app firmware never calls those, so don't use them.
Use the FreeRTOS heap for large buffers (file data), and keep LVGL objects and small state in the LVGL pool.

## 2. Page framework (MVP: presenter task plus view task)

Two FreeRTOS tasks talk through queues:
* **PreTask (presenter, task id 3)** holds the logic. State is in `pstr_ctx` 0x823939 (packed bytes: +0xC current page, +0xD previous page, +0x59 back-stack depth, back stack of 5-byte entries at +0xE, max 14).
* **ViewTask (task id 2)** owns LVGL. The view context pointer is at `*(void**)0x81CA78`: ctx+0x30 is the lv_group, and **ctx+(0x24+page)*4 is the per-page state pointer** (page 0xC → ctx+0xC0).

Page ids are the same on both sides. For example `pstr_enter_page12` is id 0xC.

### Entering a page
`pstr_enter_page(from, grp, ctrl, to)` 0xD319B0 is a big switch on `to` that calls `pstr_enter_pageN(from, grp, ctrl)` and then pushes the back page (`pstr_backpage_push` 0xD318B4). There is no pointer table on the presenter side; the switch compiles to a TBH table.
Each `pstr_enter_pageN` fills a message {+0 from page, +2 ..., +6 2, +0xA 2, +0xC new page id}, puts it in the view ring with `pstr_view_ring_write` 0xD316A8, and notifies the view with `pstr_send_msg_to_view` 0xD3172C (queue cmd 0x20B). It then sends data messages (labels, index, selection) for that page.

On the view side, `view_page_msg_analysis` 0xD47CA4 dispatches each message on `msg->page` (u16 at +0) through the **code-pointer table at 0xD47D8C** (0x50 entries for pages 1..0x50, `ldr pc,[r1,r3,lsl#2]`). Each entry is a stub `pop {r4-r6,lr}; b page_X_event_reply`. Note that **a page change is handled by the reply of the page being left**: a type-1/sub-2 message makes that reply call `view_page_create(msg+0xC)`.

`view_page_create(page)` 0xD47940:
1. `view_clean_all_objs` 0xD477C8 deletes the previous page's objects and `lv_mem_free`s ctx+(0x24+old)*4.
2. A switch calls `page_X_create()`, which returns 0 on success.
3. It stores the page id in ctx and calls `view_icon_create` (status bar on the top layer).

Map of page ids to view create functions (presenter `pstr_enter_pageN` uses the same N):
1 home 0xD51494 · 2 music_menu 0xD53218 · 3 music_song 0xD5446C · 4 music_play 0xD536D8 · 5 music_set 0xD53F5C · 6 music_artist 0xD51F20 · 7 music_album 0xD51A4C · 8 music_speed 0xD54960 · 9 music_loop 0xD528B0 · 0xA music_mark 0xD52DD0 · 0xB music_eq 0xD52400 · **0xC ebook_list 0xD4E044** · **0xD ebook_read 0xD4EADC** · 0xE ebook_set · 0xF ebook_time · 0x10 ebook_bg · 0x11 ebook_input · 0x12 ebook_mark · 0x13 video_list · 0x14 video_play · 0x15 pict_list · 0x16 pict_play · 0x17 record_time · 0x18 record_menu · 0x19 record_work · 0x1A fm_play · 0x1B fm_set · 0x1C fm_band · 0x1D fm_preset · 0x1E alarm_menu · 0x1F alarm_time · 0x20 alarm_cycle · 0x21 alarm_play · 0x22 folder_list · 0x23 bt_menu · 0x28 set_menu · 0x29 set_lang · 0x2A date_time · 0x2B set_date · 0x2C set_time · 0x2D set_bright · 0x2E set_offscr · 0x2F set_offscr_time · 0x30 set_idleshut · 0x31 set_idleshut_time · 0x33 device_info · 0x37 dict_input · 0x38 dict_play · 0x3C lang_option · 0x44 scrsaver_time · 0x4A pass_input · 0x4B pass_menu · 0x4C set_timershut · 0x4D storage_info · 0x4E set_speaker · 0x4F expand_home · 0x50 set_timershut_time.
The names come from `__func__` strings near each function. They are high confidence for home and ebook, medium for the rest.

### Events from view to presenter
LVGL event callbacks in the view call `view_send_to_pstr(page, grp, ctrl, event)` 0xD47330. This posts {+2 type 6, +8 page, +0xA grp, +0xC ctrl, +0xE 1, +0x14 event} to PreTask. The presenter ignores the event unless `page == pstr_ctx.cur_page`. Event 4 = LV_EVENT_SHORT_CLICKED. Events 0x14/0x15 mean "back", and 0x16/0x17 mean page down/up.

### Main menu and the Ebook path
* The main menu is **page 1**: view `page_home_create` 0xD51494, presenter `pstr_page1_process` 0xD24458. The labels come from `lang_str(id)` 0xD44DEC; id 1 = Music, 2 = Ebook, 3 = Video, 4 = Pictures, 5 = Recorder, 0x31 = "No Ebooks Detected". The tables are at 0xD44E34: en 0xC535BC, zh, fr, de, it 0xC53C6C, es.
* A tap sends grp 2, event 4, ctrl = item index. `pstr_page1_process` uses a TBH on ctrl (table at 0xD244C4) to choose the target page: 0 music→2, **1 ebook→0xC**, 2→0x13, 3→0x15, 4→0x18, 5→0x1A, 6→0x1E, 7 folder, 8→0x23, 9→0x28, 10→0x37.
* **Ebook (ctrl 1, code at 0xD24574)** runs these checks in order:
  1. `0xD21B68` card present? If not, tip 0x2F "No Memory Device Detected".
  2. `0xD65664(0)`. If it fails, tip 0xC5 "SD card error".
  3. `0xD5E79C` and `0xD5E630` check for a DB scan in progress and show tip 0x9A.
  4. **`bl pstr_ebook_para_init` at 0xD245BC** returns the ebook count. If the count is 0, it shows tip 0x31 "No Ebooks Detected".
  5. Otherwise `movs r3,#0xC` at 0xD245C4 → `pstr_enter_page(1, 2, 1, 0xC)`.
* So **the Ebook entry opens page 12 (0xC) = ebook list**; the reader is page 13 (0xD). The view creates the list with `page_ebook_list_create` 0xD4E044, called at **0xD479FC** inside `view_page_create`. Its back button calls `view_send_to_pstr(0xC, 1, 0, 0x15)`, and then `pstr_page12_process` calls `pstr_go_back` 0xD31E40, which pops the back stack to page 1.

## 3. Recommended hook: replace the ebook-list *view* with our app

The idea: keep the whole presenter path. Tapping Ebook still enters page 0xC, and back navigation still works. Only the view's create call for page 0xC is swapped, so our code runs **in ViewTask, where LVGL calls are safe**.

### Patch A (required): file 0x1479FC, 4 bytes
```
0xD479FC  old: 06 F0 22 FB   bl 0xD4E044 (page_ebook_list_create)
          new: 7C F0 00 FB   bl 0xDC4000 (app_create, our code at file 0x1C4000)
```
Put the app image at file 0x1C4000 (XIP 0xDC4000). The bytes at the entry address must be Thumb code; BL needs no Thumb bit. If the entry moves, recompute the encoding. Undo by writing back `06 F0 22 FB`.

### Contract for `int app_create(void)`
* It is called from `view_page_create` in ViewTask, right after `view_clean_all_objs`. The incoming registers carry nothing useful, so treat it as having no arguments. Normal AAPCS: preserve r4-r11, keep stack use small (allocate buffers on the heap).
* **Return 0** on success. Any other value makes the view log an error and return -1, which leaves an empty page.
* Build the UI as children of the active screen: `lv_disp_get_scr_act(lv_disp_get_default())` (0xD667DC, 0xD7629C). Don't load a new screen, because the framework only cleans the active one. The status bar (`view_icon_create`) is drawn on the top layer afterwards, about ver_res/7 high.
* **Mandatory:** store a zeroed block of at least 0x50 bytes from `lv_mem_alloc` in the page slot: `*(void**)(*(uint8_t**)0x81CA78 + 0xC0) = p;`.
  * The stock page-0xC reply `page_ebook_list_event_reply` 0xD4E440 returns early when that slot is NULL. It would then also ignore the presenter's "change page" message, and **Back would stop working**.
  * With a zeroed block, the reply skips the ebook label/selection messages (it checks the zero object pointers) and still handles page changes.
  * The framework `lv_mem_free`s the block when the page is left. Put your own state after offset 0x50 in the same allocation.
* LVGL events: register your own callbacks (`lv_obj_add_event_cb`). Use `lv_event_get_code` 0xD669EC and `lv_event_get_target` 0xD669E8 inside them. Delete any lv_timer you create, for example on LV_EVENT_DELETE of your root object. The objects themselves are deleted by the framework.
* **Return to the main menu:** from an event callback in the app, call `view_send_to_pstr(0xC, 1, 0, 0x15)` (0xD47330|1), exactly as the stock back button does. The presenter pops the back stack, enters page 1, and the view cleans the app up. Never call `view_page_create` yourself.
* Patch A alone keeps the stock gate: the app opens only when the card has at least one ebook in the DB. Otherwise the "No Ebooks Detected" tip appears.

### Patch B (optional): drop the "needs an ebook" gate, keep the SD and busy checks
```
0xD245BC  file 0x1245BC  old: FF F7 9C F9  (bl pstr_ebook_para_init)
                         new: 01 20 00 BF  (movs r0,#1 ; nop)
```
The following `subs r5,r0,#0; ble` then always enters page 0xC. `pstr_enter_page12` still runs its DB label queries for ebooks; with 0 ebooks they return 0 rows, and the dummy view state ignores the results. Not tested on hardware. Undo by restoring the bytes.
A more aggressive alternative skips every check: change the TBH entry for ctrl 1 at file 0x1244C6 from `58 00` to `80 00` (jumps to 0xD245C4). Not recommended, because the presenter's page-12 DB calls would then run even without a card.

### Patch C (optional): rename the menu label
Write a new NUL-terminated string in free flash (for example file 0x1FB000) and point the string id 2 entry of each language table at it: en file 0x1535C4, zh 0x152F14, fr 0x15391C, de 0x15326C, it 0x153C74, es 0x153FCC (each is the table base + 8, u32 LE, value = 0xC00000 + file offset). This avoids editing strings in place. The font must contain the glyphs.

### After patching
Recompute the FIRM CRC as described above (file 0xD01C). It isn't checked at boot, but this keeps the image consistent. Don't touch file 0x0-0xC94B or 0xE030-0xF02F.

### Minimal app skeleton (pseudo C; addresses use |1)
```c
typedef void* (*fn)();
#define SCR_ACT()  ((void*(*)(void*))0xD667DD)(((void*(*)(void))0xD7629D)())
#define LV_MALLOC(n) ((void*(*)(unsigned))0xD77B8D)(n)
#define MEMSET     ((void*(*)(void*,int,unsigned))0x0BAB)
#define TO_PSTR    ((void(*)(unsigned short,unsigned short,unsigned short,unsigned short))0xD47331)
static void on_exit_click(lv_event_t *e) {
    if (((unsigned char(*)(void*))0xD669ED)(e) == 4 /*SHORT_CLICKED*/) TO_PSTR(0xC, 1, 0, 0x15);
}
int app_create(void) {
    unsigned char *st = LV_MALLOC(0x50 + sizeof(my_state));
    if (!st) return -1;
    MEMSET(st, 0, 0x50 + sizeof(my_state));
    *(void**)(*(unsigned char**)0x81CA78 + 0xC0) = st;   /* required, see contract */
    void *scr = SCR_ACT();
    /* ... lv_label_create(scr) / lv_btn_create(scr) etc. (LVGL map: sdk/syms/lvgl_auto.txt) ...
       lv_obj_add_event_cb(exit_btn, on_exit_click, LV_EVENT_ALL, 0); */
    return 0;
}
```

## 4. Useful firmware services (see firmware.txt)
* **Log:** ROM `printf` 0x2B0 (UART), used by every module.
* **Memory:** `os_malloc` 0xD1ABCC, `os_calloc` 0xD1AC00, `vPortFree` 0x9E3C; LVGL `lv_mem_alloc` 0xD77B8C / `lv_mem_free` 0xD77B20.
* **libc:** ROM memcpy 0xB2A, memset 0xBAA, strlen 0xAA2, memcmp 0xC54, strcmp 0xAB2; `sprintf`-like 0xDBF644 (buf, fmt, ...), `strncpy` 0xDBF71C.
* **FatFs (exFAT build, 64-bit file sizes):**
  * f_open 0xD97264 (FIL*, "0:\\path", 1 = FA_READ), f_read 0xD962F0, f_lseek 0xD966A6 (u64 offset in r2:r3), f_close 0xD97734, f_write 0xD964AE.
  * Directories: f_opendir 0xD96A5E, f_readdir 0xD96B68, f_closedir 0xD96B3A, f_findfirst 0xD96C18 / f_findnext 0xD96BE8.
  * The volume is already mounted as "0:" (paths like `0:\DBROOT\...`, `0:/dict/dict.txt`). FIL is about 0x254 bytes (the dict code reserves 600 per FIL). FIL+0x10 = file size (u64), +0x30 flags, +0x38 fptr (u64).
  * Every FatFs call allocates a 0x460-byte work buffer on the FreeRTOS heap, so keep heap headroom.
  * The SD card is shared with the DB/media tasks. Only touch files while no scan is running; the main menu checks this through `0xD5E79C`/`0xD5E630`.
* **Delay:** ROM 0xB764 (ms; firmware thunk 0x80D580). It may block the view task, so prefer `lv_timer`s.
* **Tick:** use LVGL's `lv_tick_get` (see the LVGL map). The FreeRTOS tick API wasn't identified.
* **UI helpers:** `lang_str(id)` 0xD44DEC; `pstr_tip` 0xD32000 runs in the presenter context only, so don't call it from the view.
* **Input:** touch goes through LVGL. Hardware keys are turned into view/group events by the key task (`watch_key_*`), and ctx+0x30 is the lv_group for key navigation.
* **Audio:** a play API was not identified. The MediaTask/presenter path (`pstr_audio_*`, 0xD22444..) would need more work.

## 5. Open items / blockers
* The ROM is not in the dump, so the ROM-side checks of the boot header and boot loader CRCs are inferred, not seen.
* Whether XIP execution at 0xDC4000 works is inferred: the XIP window covers all 2 MiB and code already runs up to 0xDBFxxx. Test with a trivial `app_create` first.
* ViewTask stack size is unknown, so keep app_create shallow.
* Hardware Back/Home keys on page 0xC: the presenter handles keys globally (not fully traced). The on-screen exit via `view_send_to_pstr(0xC,1,0,0x15)` is the verified path.
* Ghidra analysis of the original project is sparse: most view/presenter functions are reached only through switch/TBB/`ldr pc` tables. The scratch copy used here adds RAM blocks and about 1,600 more functions. The original project was not modified.

## Verified on the device (2026-10-29): Alarm page hook
* Stock **Ebook crashes/restarts on this player even with untouched stock firmware** (after the
  "do not remove card ... scanning" media-DB scan), so the Ebook hook above is unusable here.
* Main menu (`pstr_page1_process` 0xD24458): items 0-4 and 7 (music, ebook, video, pictures, record,
  folder) run SD + media-DB checks and may start a scan first; items 6 (Alarm, page 0x1E),
  8 (BT, 0x23), 9 (Settings, 0x28) call `pstr_enter_page` directly.
* `view_page_create` TBB cases: page 0x1E = file 0x147A7C `bl 0xD4AD18`; 0x23 = 0x147A9A `bl 0xD4C244`;
  0x28 = 0x147AA0 `bl 0xD5A7D8`.
* `view_page_msg_analysis` 0xD47CA4 routes by msg+0 (page): `ldr pc, [0xD47D8C + (page-1)*4]` with
  {r4,r5,r6,lr} still pushed, r0 = msg. Entry 0x1D (file 0x147E00) = stub 0xD47FB5 -> reply 0xD4B184.
* Alarm page-change handler 0xD4AF2C: type 1 / sub 2 -> `view_page_create(msg+12)` if 1..0x50.
* Alarm Back (event cb 0xD4AC5C): `view_send_to_pstr(0x1E, 1, 0, 0x14)`. Alarm state slot ctx+0x108.
* SDK now hooks Alarm (BL + reply-table entry -> `sdk/lib`), app at file 0x30000 (zero block in FIRM).
  The hello app runs, taps and returns to the menu on the real device.
* The 0xDC4000 placement and the Ebook hook were never proven either way: every failure there was
  the stock Ebook crash.
