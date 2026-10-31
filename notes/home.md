# YP3 2.0.40: the stock home screen (page 1) and the `--home` replacement

Offline only: Ghidra (scratch copy of the project) + objdump of `firmware/stock_yp3_2.0.40.bin`.
Addresses are CPU addresses (file offset = address - 0xC00000). "msg" = presenter->view message:
+0 u16 page (reply-table index), +2 u16 type (= the ctrl group passed to `pstr_enter_page`), +4 u16 ctrl,
+6 u16 subtype, +12 u16 new page. View->presenter events come from `view_send_to_pstr(page, grp, ctrl, event)`.

## 1. View: `page_home_create` 0xD51494

* State block: `lv_mem_alloc(100)`, zeroed with `memset_ram`, stored at view ctx + 0x94 (= (0x24+1)*4) at the
  very end. Layout: +0x00..+0x28 the 11 icon objects (index = main-menu item), +0x2C..+0x54 the 11 labels,
  +0x58 the tabview, +0x5C / +0x60 the two page-indicator LEDs.
* UI (all on `lv_scr_act()`):
  * `lv_tabview_create(scr, LV_DIR_BOTTOM, 0)` sized hor_res x ver_res, two tabs (`0xD75B60(tv, 0)`, add tab), each
    with zero padding and the 128x160 background image `0xCC2208` as first child. The tab content has
    `LV_OBJ_FLAG_SCROLLABLE` cleared (0xD51718), so the tabs never scroll by touch.
  * Tab 0: items 0..8, tab 1: items 9..10. Each item: `lv_img` (29x29 indexed-8 icon from the table at
    0xC48664, `CLICKABLE` added, event cb 0xD5135C with filter 4 = `LV_EVENT_SHORT_CLICKED`) at the grid
    position from 0xC48690 ((9,16) (48,16) (87,16) / y 60 / y 104; tab 1 reuses the first two), and an
    `lv_label` with `lang_str(id)` (ids at 0xC486B4: item + 1), width 36, long mode 3 (circular scroll),
    centred, text colour 0 (black), `lv_obj_align_to(label, icon, LV_ALIGN_OUT_BOTTOM_MID, 0, 0)`. The font is
    not set (inherited from the screen).
    Items: 0 Music, 1 Ebook, 2 Video, 3 Pictures, 4 Recorder, 5 FM, 6 Alarm, 7 Folder, 8 Bluetooth,
    9 Settings, 10 Dictionary (English table 0xC535BC).
  * Two 6x6 `lv_led`s at (57,150) and (67,150), radius 3, white; `0xD5146E` turns the one of the active tab on
    (`0xD74B42`) and dims the other (brightness 0x50).
  * `lv_tabview_set_act(tv, view_ctx[+1], 0)`: **view ctx byte +1 remembers the home tab** across page changes
    (the view ctx outlives pages). `lv_group_focus_obj(tv)`.
* Callbacks: the same function 0xD5135C is registered on every icon (SHORT_CLICKED), on the tab content
  (SCROLL_END, ignored: it returns at once) and on the screen (GESTURE). It returns if the state slot is NULL.
  * SHORT_CLICKED: finds the target in state[0..10] and sends **`view_send_to_pstr(1, 2, i, 4)`**
    (0xD513B8: r0=1, r1=2, r2=index, r3=4).
  * GESTURE: `dir = 0xD672DC(lv_indev_get_act())` (= indev byte +0x40 >> 4, the gesture nibble). Bit 0 (LEFT)
    sends **`view_send_to_pstr(1, 2, 0, 0x14)`**, bit 1 (RIGHT) sends **`(1, 2, 0, 0x15)`**. Up/down are ignored.
    Note: `syms/lvgl.txt` maps `lv_indev_get_gesture_dir` to 0xD672E4 (low nibble); the stock home uses 0xD672DC.
  * Children get `LV_OBJ_FLAG_GESTURE_BUBBLE` from `lv_obj_constructor` 0xD688B6 (flags 0x2F76 with a parent),
    which is how gestures over the icons reach the screen.
* Paging between the two tabs is done by the presenter round trip below, not by LVGL scrolling.
* **Page 0x4F `expand_home`** (`0xD5113C`, reply 0xD51310, presenter 0xD30A94): a stripped copy (tabview with
  no tabs, the same gesture/scroll callbacks, 0x28-byte state at ctx+0x1CC, reads/writes ctx+1 too). Its
  presenter sends tap ctrl 0 to the recorder (0x18) and swipes back. No `pstr_enter_page(..., 0x4F)` call site
  with a constant target exists and `pstr_page1_process` never targets it, so it is unreachable from home in
  this firmware.

## 2. Messages: page-1 reply and presenter

### View reply (`page_home_event_reply`, reply-table entry 0 = stub 0xD47ECD -> 0xD5196C)
Returns (log only) when the state slot is NULL, then dispatches on msg+2:
| type | sub | action |
|---|---|---|
| 1 | 2 | `view_page_create(msg+12)` if 1..0x50 (0xD51824) |
| 1 | 4 | log only |
| 2 | 2 | `view_page_create(msg+12)` if state[msg+4] != NULL (0xD51888) |
| 2 | 4 | **switch tab**: act = 0xD759F4(tv) (tab_act, u16 +0x2A), ctx[1] = act ? 0 : 1, 0xD75A04(tv, ctx[1], 0) (set_act), LEDs |
| 3 | 3 | log only (checks state[msg+4+11]) |
| other | | log only |

### Who sends page-1 messages
* Leaving home: `pstr_enter_pageN(from=1, grp, ctrl)` writes {+0 from, +2 grp, +6 sub 2, +12 new page}; a
  page change is executed by the reply of the page being left. Every call site that leaves page 1 found here
  uses grp 2: `pstr_page1_process` (0xD247B4) and the DB-scan-finished callbacks `page1_ebook_build_cb`
  0xD24344, 0xD242E8, 0xD243A0, 0xD243FC, 0xD24260 (`pstr_enter_page(1, 2, ...)`). Type 1 is what other pages
  use for their Back events (e.g. Alarm), and stock home handles it the same way.
* Swipe answer: `pstr_page1_process` 0xD24458 sends {+0 1, +2 2, +4 0, +6 4, +0xA 4} (type 2 / sub 4).
* System page changes use grp 0xD (USB-mode popup answer 0xD31EDC, alarm ring 0xD33150 -> 0x21,
  0xD31E08/0xD31DC0 -> 0x19 record_work, 0xD2B07C/0xD2B0E8 -> 0x45/0x46, 0xD23E78 -> 0x22, ...). The dispatcher
  `view_page_msg_analysis` 0xD47CA4 handles type 0xD (0xD47B58: sub 2 -> `view_page_create`) and type 0xE
  (0xD471DC, popup 0x3A) itself, before it indexes the reply table, and all `sub == 5` messages
  (status icons: case 0 battery 0xD47440, case 1 SD-card label for pages 1/0x4F, case 2 Bluetooth 0xD4736C).
  Tips (`pstr_tip`, page 0x48), volume (page 0x49), screen clock (0x48 type 0xF) and the USB-mode popup (0x3A)
  go to their own fixed reply entries. **None of these reach the page-1 reply.**

### Presenter `pstr_page1_process` 0xD24458
Accepts only msg type 6 (view event) for the current page, grp 2, +0xE == 1.
* event 4: if `pstr_ctx+0x66 == 'Z'` (set by a swipe) it clears the flag, deletes the "busy_pro" stimer and
  **swallows the tap**. Otherwise a TBH on ctrl: 0 Music, 1 Ebook, 2 Video, 3 Pictures, 4 Recorder, 7 Folder,
  10 Dictionary run SD/DB checks (tips 0x2F, 0xC5, 0x9A + DB scan, 0x30-0x33/0x35 "none found") before
  `pstr_enter_page(1, 2, ctrl, target)`; 5 FM (tip 0xC2, FM init) -> 0x1A; 6 Alarm -> 0x1E, 8 BT -> 0x23,
  9 Settings -> 0x28 directly.
* event 0x14/0x15: sets ctx+0x66 = 'Z', `stimer_set("busy_pro", 0xD24249, 4)` + start (the timer callback just
  clears the flag), sends the type 2 / sub 4 message. The direction is not passed on: both swipes toggle.
  The swallow exists because icons keep the press (PRESS_LOCK), so the release after a swipe that started on an
  icon still produces SHORT_CLICKED.
* `pstr_sys_msg_process` 0xD32A7C also routes msg type 0x10 (+10 == 0x11, +12 == -1) to it; it ignores those
  (type != 6).

### `pstr_enter_page1` 0xD24910
Sends {+0 from, +2 grp, +4 ctrl, +6 2, +0xA 2, +0xC 1} to the page being left, clears ctx+0x66, deletes
"busy_pro", and runs a deferred Bluetooth action if ctx+0x6B == 'Z'. Nothing else is sent to page 1 (no labels,
no now-playing, no focus data): the home view is static apart from the tab byte.

### What a replacement must keep
* Page changes for type 1 and type 2 with sub 2 (otherwise taps and back navigation dead-lock on home).
* Type 2 / sub 4 (tab toggle) if it sends swipe events; everything else can be ignored, exactly as stock does.
* A non-NULL page slot (stock reply returns early on NULL; the framework `lv_mem_free`s it on page leave).
* Taps must be `view_send_to_pstr(1, 2, item, 4)`, so the presenter keeps its checks, tips and DB scans.

## 3. Global behaviour (unchanged by a page-1 replacement)
* `view_page_create` 0xD47940 calls `view_icon_create` 0xD47554 after any successful create, with ctx+0 = page.
  For page 1 it adds, **on the active screen** (0xD44F7A = `lv_disp_get_scr_act`), so on top of a page built
  before it: Bluetooth label ctx+4 (TOP_RIGHT -40,0; also pages 0x23/0x4F), SD-card label ctx+0xC
  (TOP_RIGHT -25,1, if a card is present), label ctx+0x10 (TOP_LEFT 40,2, if 0xD21E68), clock ctx+0x18
  (TOP_LEFT 3,0, page 1 only, "%02d:%02d"), and the battery bar ctx+8 (most pages). Stock home content starts
  at y 16. `view_clean_all_objs` zeroes ctx+4/+0xC/+0x18 (not +0x10) and cleans the screen, top layer and
  (for most pages) the sys layer, removes the screen's event callbacks, and frees the old page's slot.
* Hardware keys (power/on-off, Vol+/-) are handled by the key manager task (`watch_key_*` 0xD1FC14) and
  `pstr_sys_msg_process` case 3 (volume popup page 0x49 via 0xD241D4, backlight, power-off) - no page-1 code.
  There is no keypad indev; the lv_group focus in `page_home_create` has no visible effect on touch.
* USB connect: case 10 -> USB-mode popup 0x3A (`pstr_show_usb_option` 0xD32314); its answer (grp 0xE,
  0xD31EDC) pops the back stack and changes page with grp 0xD (global). Low battery / power-off
  mbox (events of page 0x3D, `pstr_poweroff_mbox_process` 0xD31674), pages 0x45/0x46 and the screen clock
  (`pstr_show_screen_clock` 0xD322C0, page 0x48 type 0xF) are global too. The password page 0x4A was not traced.
* Boot: the presenter's `pstr_start_view` (cmd 0x20B / 6) -> view 0xD1B70A -> `view_page_create(page)`, so the
  first page-1 view at boot also goes through the hooked BL (only caller of 0xD51494: 0xD479B8).

## 4. Back navigation
`pstr_enter_page` 0xD319B0: from == to is a no-op; it then stores cur/prev page (ctx+0xC/+0xD) and pushes the
target's parent (`pstr_backpage_push` 0xD318B4, 5-byte entries, max 14) unless that is -1. Entering page 1
pushes nothing. `pstr_go_back(cur, grp, ctrl)` 0xD31E40 pops (`pstr_backpage_pop` returns 1 when the stack is
empty) and calls `pstr_enter_page`, i.e. `pstr_enter_page1(cur, grp, ctrl)` -> the left page's reply ->
`view_page_create(1)` -> page-1 create. So the home view is simply rebuilt from scratch each time; only view ctx
byte +1 (tab) survives.

## 5. The `--home` build (sdk)
`python3 -I sdk/build.py apps/dev_home --home --build-dir build-home`
| file offset | old | new | what |
|---|---|---|---|
| 0x1479B8 | `09 f0 6c fd` (bl 0xD51494) | BL to the app entry (dev_home: `d2 f6 f4 fb` -> 0xC1A1A4) | page 1 create |
| 0x147D8C | `cd 7e d4 00` (0xD47ECD) | app header word +16 (dev_home: `97 a3 c1 00` -> `yp3_home_reply_entry`) | page 1 reply |
| 0xD01C | FIRM CRC | recomputed by mkimage | |
The Alarm hooks and the "Alarm" label patch are not applied. build.py refuses `--home` unless the app's
reply stub is `yp3_home_reply_entry` (sdk/lib/reply.S -> sdk/lib/home.c), and refuses to build such an app
without `--home`. `sdk/lib/home.c` implements the table in section 2 (types 1/2 sub 2 -> page change with the
1..0x50 check; type 2 sub 4 -> weak `yp3_home_toggle()`; rest ignored). New symbols: `sdk/syms/home.txt`.

`apps/dev_home` (launcher + calc + 2048): page 0 = stock background, icons, labels and grid for Music, Video,
Pictures, Recorder, FM, Folder, Bluetooth, Settings (taps = `view_send_to_pstr(1, 2, item, 4)` on
SHORT_CLICKED) + an "Apps" tile; page 1 = TB_APP apps (opened inside page 1 like the Toolbox) + stock Alarm.
Swipes use the stock round trip; the page index lives in view ctx +1 like the stock tab. Dropped: Ebook
(crashes on this player), Dictionary. Status labels ctx+4/+0xC/+0x18 are hidden while an app is open.

### Only a device test can settle
* Boot runs our code: a crash in `app_main` boot-loops into the crash (recovery = mask-ROM update mode +
  `tools/flash.sh restore`).
* The inherited screen font for stock labels and black text on the stock background (expected identical to stock).
* LVGL gesture/click order and the presenter's tap swallowing with our layout; whether a label created while an
  app is open (card inserted, Bluetooth change) overlaps the app.
* ViewTask stack and LVGL pool headroom with page 0 + page 1 built at once (~35 objects, stock home ~30).
