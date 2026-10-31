# LVGL in stock_yp3_2.0.40.bin

Symbols: `sdk/syms/lvgl.txt` (419 entries: 387 high, 32 medium, 33 of them data objects).
Function addresses there are **without** the Thumb bit, so call `addr | 1`.
All of these names are also applied in a renamed Ghidra copy (scratch dir, not the shared project).

## Version: LVGL **v8.0.2**

- The source tree is `F:\VPN\spark2\src\gui8\lvgl\src\...` with the v8.0 layout (`core/ draw/ extra/ hal/ misc/ widgets/`, no `draw/sw/`).
- I compared log/assert strings against v8.0.0, 8.0.1, 8.0.2, 8.1.0, 8.2.0 and 8.3.0. Only v8.0.x strings are present, for example:
  - `Coudn't read the background image` (typo fixed in 8.1)
  - `No display created to so far...`
  - `couldn't allocate memory (%d bytes)`
  - `It seems lv_tick_inc() is not called.` (missing in 8.0.0)
- Line numbers passed to `_lv_log_add` (0xd77940) for 105 distinct log/assert sites: 62 match v8.0.2, 57 match v8.0.1 and 24 match v8.1.0.
  - Sites that only v8.0.2 matches: lv_txt.c 116/517, lv_flex.c 343, lv_obj.c 95.
  - The rest of the misses are `tlsf_assert`s and multi-line macros, not vendor changes.
- Vendor changes I saw:
  - `lv_init(uint8_t)` takes an argument and stores it at 0x8239af.
  - Extra `lv_imgshow_*` module.
  - Otherwise stock.
- Compiler: Keil/armcc (Windows paths).
  - The linker removed unused functions, so **only the APIs the stock UI uses exist** (see "Missing" below).
  - Small `static inline` helpers (`lv_obj_set_style_*`, `lv_style_set_*`) were emitted out of line, and some are shared.
  - Ghidra mis-splits tail-merged code (e.g. `lv_obj_add_state`/`clear_state`, `lv_btnmatrix_set_map`).

## lv_conf findings

| Setting | Value | Evidence |
|---|---|---|
| LV_COLOR_DEPTH | 16 | style color values are uint16 |
| LV_COLOR_16_SWAP | **1** | palette table at 0xcd7c3e: red = 0x06F2 (byte-swapped 0xF206); chroma key 0xE007 |
| LV_MEM_CUSTOM | 0 | built-in TLSF; `lv_mem_init` → pool **0x876000, size 0xA000 (40 KiB)** |
| LV_USE_USER_DATA | 1 | obj+0x10 user_data; class struct has user_data at +0xC |
| LV_DPI_DEF | 60 | class default sizes (btnmatrix 120x60, bar 120x6); drv default dpi 60 |
| lv_coord_t | int16 | |
| LV_USE_LOG | 1, level WARN | only level 2/3 calls; `_lv_log_add` at 0xd77940 |
| LV_USE_ASSERT_NULL / MALLOC | 1 | "Out of memory" asserts with an infinite loop |
| LV_USE_ASSERT_OBJ, LV_USE_ASSERT_STYLE | 0 | no "Incompatible object type"; lv_style_t is 8 bytes |
| LV_LABEL_TEXT_SELECTION | 1 | |
| LV_LABEL_LONG_TXT_HINT | 0 | lv_label_t is 0x40 |
| LV_USE_BIDI | 1 | `bidi_buf != NULL` assert |
| LV_USE_FLEX | 1 | grid not confirmed |
| Theme | **none** | `lv_disp_drv_register` never sets disp->theme, so widgets get **no default styling**; the stock UI styles everything itself |
| Resolution | runtime | vendor init 0xd8209c copies hor/ver from a board struct; drv default is 320x240. Use `lv_disp_get_hor_res(NULL)` / `ver_res`. Input is a **pointer** indev on `/dev/tp` (0xd44ef4) |

**Fonts:**
- Only one upstream font is compiled in: **lv_font_montserrat_16** @0xcd796c (ASCII plus 62 LV_SYMBOL glyphs).
- 12 further fmt_txt fonts are vendor icon/digit fonts (PUA 0xE6xx, or only "-./0-9:").
- The UI text font is a **vendor font** @0xca3214 (line height 13). Its callbacks are in app code (0xd4865a / 0xd48618) and its descriptor is in RAM (0x819afc). There are 7 similar vendor fonts at 0xc462dc … 0xc5b8d8.
- For non-ASCII text, use the vendor fonts.

**Widget classes present** (descriptor addresses in lvgl.txt):
- With a `*_create`: obj, label, btn, btnmatrix, textarea, keyboard, img, bar, dropdown (+list), roller (+roller_label), switch, led, tabview.
- Class only, no create function: arc, checkbox, line, slider, table, calendar, chart, colorwheel, meter, spinbox, tileview(+tile), win. Create these with `o = lv_obj_class_create_obj(&cls, parent); lv_obj_class_init_obj(o);`, but their setters are mostly gone.
- Not present: canvas, list, msgbox, imgbtn, span, spinner, animimg.

## How the key symbols were identified

- **Class descriptors**: I scanned flash for 28-byte `lv_obj_class_t`, where the base chain ends at a class with base=0 and instance_size 0x24. I matched them by instance size, default w/h and editable/group bits (e.g. switch 24x14 = 4*DPI/10 x 4*DPI/17).
- **Create functions**: every `*_create` is a 20-byte `lv_obj_class_create_obj(&X_class, parent); lv_obj_class_init_obj()` with X_class in its literal pool.
- **Event getters**: these are 4-byte functions after `lv_event_send` / `event_send_core`. Their offsets match the struct layout used by `event_send_core`.
- **Position, size and style**:
  - `lv_obj_set_width`/`height` read local style 0x1001/0x1004 and call the out-of-line `lv_obj_set_style_width/height`.
  - `set_pos`, `set_size` and `align` are tiny compositions of those.
  - The style setter stubs are `mov r3,r2; mov r2,r1; movw r1,#PROP; b.w 0xd6c47c`, which pins `lv_obj_set_local_style_prop` = 0xd6c47c (its own assert line 477 = get_local_style is inlined).
  - Property IDs match upstream 8.0.2 exactly (e.g. WIDTH 0x1001, PAD_TOP 0x1010, BG_COLOR 0x20, TEXT_COLOR 0x457, TEXT_FONT 0x1459, LAYOUT 0x1069).
- **Tree**: `obj_del_core` sends event 0x21 (LV_EVENT_DELETE); `lv_obj_clean` = delete all children + `lv_obj_scroll_to(0,0)`.
- **Btnmatrix**: confirmed from `lv_keyboard_def_event_cb`, which calls get_selected_btn → get_btn_text → set_map/set_ctrl_map.
- **Textarea**: accessors confirmed by field offsets matching the 8.0.2 struct (pwd_mode bit2, one_line bit3 of +0x5c).
- **Tick**: `lv_tick_get` (0xd76470) is the irq-flag loop on `sys_time` 0x81ce04; `lv_tick_inc` is the add at 0xd76458. There is no direct caller in the image; it is probably called from an IRQ via a pointer.
- Event codes, object flags, states, `LV_ALIGN_*` and `LV_DIR_*` all equal upstream 8.0.2. The stock UI uses e.g. `lv_obj_align(label, 9 /*CENTER*/, 0, 0)` and `lv_obj_set_scroll_dir(o, 0xC /*VER*/)`.

## Struct layouts (32-bit pointers, int16 coords, **1-byte enums**)

### lv_obj_t (0x24)

| Offset | Field |
|---|---|
| 0x00 | class_p |
| 0x04 | parent |
| 0x08 | spec_attr |
| 0x0C | styles |
| 0x10 | user_data |
| 0x14 | coords x1,y1,x2,y2 (int16) |
| 0x1C | flags (u32) |
| 0x20 | state (u16) |
| 0x22 | bitfield: layout_inv:1, scr_layout_inv:1, skip_trans:1, style_cnt:6 at bit 3, h_layout, w_layout |

- `spec_attr` (0x1C): children 0, child_cnt 4, group_p 8, event_dsc 0xC, scroll 0x10/0x12, ext_click_pad 0x14, ext_draw_size 0x16, scroll bits 0x18/0x19, event_dsc_cnt (u8) 0x1A.
- `styles[]` entries are 8 bytes: `{lv_style_t *style; u32 selector:24, is_local:1, is_trans:1}`.

### Other structs

- **lv_event_t**:

  | Offset | Field |
  |---|---|
  | 0x00 | target |
  | 0x04 | current_target |
  | 0x08 | **code (uint8)** |
  | 0x0C | user_data |
  | 0x10 | param |
  | 0x14 | prev |
  | 0x18 | deleted:1 |

  The event dsc is 12 bytes: `{cb, user_data, filter(u8)}`.
- **lv_obj_class_t (0x1C)**: base 0, ctor 4, dtor 8, user_data 0xC, event_cb 0x10, width_def 0x14, height_def 0x16, editable:2 | group_def:2 | instance_size:16 at 0x18.
- **lv_disp_t (0x158)**: driver 0, refr_timer 4, theme 8, screens 0xC, act_scr 0x10, prev_scr 0x14, top_layer 0x1C, sys_layer 0x20, screen_cnt 0x24.
- **lv_disp_drv_t (0x38)**: hor_res 0, ver_res 2, draw_buf 4, flags/dpi at 8 (dpi = u16>>6), flush_cb 0xC.
- **lv_indev_drv_t (0x20)**: type (u8) 0, read_cb 4, …, disp 0x10, read_timer 0x14.
- **lv_timer_t**: period 0, last_run 4, cb 8, user_data 0xC, repeat_count 0x10, paused bit 0x14.
- **lv_anim_t**: 0x44 bytes (lv_anim_init: time 0x28=500, end 0x24=100, repeat_cnt 0x3C=1, path_cb 0x18).
- **lv_style_t**: 8 bytes, `lv_style_init` = memset 8.

### Widget structs

- **label** (0x40): text 0x24, dot 0x28, dot_end 0x2C, sel_start 0x30, sel_end 0x34, offset 0x38, flags 0x3C (long_mode:3, static_txt bit3, recolor bit4, expand bit5, dot_tmp_alloc bit6).
- **btnmatrix** (0x38): map_p 0x24, button_areas 0x28, ctrl_bits 0x2C, btn_cnt (u16) 0x30, btn_id_sel (u16) 0x32, one_check 0x34.
- **textarea** (0x60): label 0x24, placeholder 0x28, pwd_tmp 0x2C, accepted_chars 0x30, max_length 0x34, pwd_show_time 0x38, cursor.valid_x 0x3C, cursor.pos 0x40, flags 0x5C.
- **keyboard** (0x40): btnmatrix + ta 0x38, mode (u8) 0x3C.
- **bar** (0x60): cur_value 0x24, min 0x28, max 0x2C, start 0x30.
- **roller**: option_cnt 0x24, sel_opt_id 0x26, mode 0x2A.

## Risks and gotchas for app development

1. **Short enums.**
   - armcc packs enums to 1 byte: event code at e+8, the event dsc filter, `lv_indev_type`, the label long_mode, etc.
   - Compile apps with `arm-none-eabi-gcc -fshort-enums`, or avoid enum types inside shared structs (use uint8_t).
   - Passing enums as arguments is unaffected.
2. **LV_COLOR_16_SWAP=1.** Build colors with LVGL 8.0.2 headers configured for 16-bit swapped, or pass pre-swapped RGB565 values. Using `lv_color_hex` from a non-swapped config gives wrong colors.
3. **Missing APIs** (removed by the linker). Workarounds:
   - **lv_scr_load / lv_disp_load_scr / lv_scr_load_anim**: none in the image. Do the 8.0.2 body yourself: `lv_obj_get_disp(scr)->act_scr (+0x10) = scr; lv_obj_invalidate(scr);`. The stock UI simply builds pages on `lv_scr_act()` and deletes them.
   - **lv_obj_center**: use `lv_obj_align(o, 9, 0, 0)`.
   - **lv_event_get_current_target**: read `e->current_target` at +4.
   - **lv_obj_get_user_data / set**: these are inline, at obj+0x10.
   - **Not found**: lv_obj_del_async, lv_label_get_long_mode (lv_label_set_text_static is present), lv_btnmatrix_set_selected_btn, lv_textarea_set_placeholder_text / set_password_mode, lv_keyboard_set_mode, lv_timer_set_period / pause, lv_group_focus_freeze.
   - Check lvgl.txt before assuming a function exists. Anything absent must be re-implemented in the app, linked from LVGL source (with matching lv_conf), or replaced by direct field access.
4. **No theme.** New objects are unstyled (transparent, no padding/border). Add your own styles; `lv_obj_add_style(obj, &style, selector)` and `lv_obj_set_local_style_prop(obj, prop, value, selector)` both work.
5. **Fonts.** Only montserrat_16 (ASCII) is upstream. For other scripts use the vendor fonts (e.g. 0xca3214). They depend on app-side font state in RAM (0x819afc…), so they may need the stock resources loaded.
6. **RAM-resident code.**
   - Part of LVGL (refresh/draw, e.g. `_lv_disp_refr_timer` 0x80e588) and libc helpers live in RAM: 0x811540 memset0, 0x8114a0 memset, 0x811224 memcpy.
   - The ROM supplies strlen 0xaa2, strcpy 0xa32 and strcmp 0xab2, plus printf 0x2b0.
   - Those RAM addresses are only valid after the boot copy.
7. **Memory.** The LVGL heap is only 40 KiB and shared with the stock UI (TLSF). `lv_mem_monitor` (0xd77b3c) reports usage. The `lv_mem_alloc` failure path in asserts is an infinite loop.
   Seen 2026-10-30: the playlists build created ~170 objects when Music opened (every screen up front) and the
   player rebooted on opening Music (assert loop, then the task watchdog). Music now builds the song list,
   play-mode menu and library screens on open, deletes them on close (deferred by a 0 ms timer, since LVGL 8.0
   keeps using an object during its own event), and checks `lv_mem_monitor` first (`mem_ok` in music.c).
   Pool expansion (apps/home/sysx.c, 2026-10-30): `lv_tlsf_add_pool` 0xD79228 (tlsf handle at RAM 0x81CFD0,
   mem 4-aligned, under ~64 KiB) adds a FreeRTOS-heap block; allocations spill into it once the first pool is full.
   `lv_mem_monitor` walks only the first pool; add `lv_tlsf_walk_pool(pool, 0xD77AE3, &mon)` for the second.
   Emulated (scratchpad pool_emu.py / sysx_emu.py). LVGL's print callback pointer is RAM 0x81CFC8 (0xD77930
   calls it with the formatted line); sysx hooks it to log to 0:/MUSIC.LOG. `lv_mem_monitor` calls memset at RAM
   0x8114A0 (a RAM copy: stub it in emulation).
8. **Confidence.** "medium" means the identity is inferred from position and behaviour but not uniquely pinned: the scroll snap getters, indev gesture vs scroll_dir, roller_set_selected and the extra-widget classes. Everything else was matched by decompilation.
