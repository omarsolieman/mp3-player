# Now Playing UI: fonts, stock icons, idle skip, lyrics (offline RE, 2026-10-30)

Source: `firmware/stock_yp3_2.0.40.bin` (Ghidra `bin/gq` + objdump + Python parsing of the image). CPU addresses;
functions without the Thumb bit. RAM objects in `.data` (0x80CC40..0x81A91B) are copied from file
0x39470 at boot, so their initial bytes are at file `addr - 0x80CC40 + 0x39470`. Nothing was run on hardware.
Confidence: **high** = decompiled and consistent; **medium** = mechanism clear, a detail inferred; **low** = guess.
Rendering scripts and PNGs: `scratchpad/icons/` (`rfont.py` fonts, `imgs.py` images).

## TL;DR
* **Text font for titles = `0x819AE4`** (RAM lv_font_t, vendor format, 15 px, 1 bpp): ASCII, Latin-1, a little
  Latin-Ext/IPA, Hebrew, **all 6763 GB2312 hanzi**, CJK punctuation. **No Arabic, no Cyrillic, no Greek, no kana.**
  The boot code sets it as the local text font of `lv_scr_act()` and `lv_layer_top()`, so every label that does
  not set a font inherits it. (high)
* **Arabic can't be drawn**: no font has U+06xx, and there is no Arabic shaping table (LV_USE_ARABIC_PERSIAN_CHARS=0).
  LV_USE_BIDI looks enabled (`bidi_buf != NULL` assert in lv_label.c), so Hebrew probably gets reordered. (high / medium)
* `lv_font_montserrat_16` 0xCD796C has ASCII + the **full 62-glyph LV_SYMBOL set** (play/pause/prev/next/volume/
  audio/loop/shuffle/list...). (high)
* The stock music page draws its controls with **icon fonts (PUA glyphs), not images**. The only music image is the
  vinyl background 0xCBC6A4 (128x160). (high)
* **Idle skip**: the stock page only moves `pstr_audio+0x20` (with wrap-around) and refreshes the labels. Nothing is
  sent to MediaTask. The next play (cmd 0) starts the new index. (high)
* **MediaTaskQue holds only 4 messages** (32 B each), and `audio_send_media_cmd` waits forever. Our freeze is
  most likely the view task blocking in that send, which deadlocks the presenter/view message chain. Send with
  timeout 0 instead (recipe in section 3). (queue depth: high; deadlock chain: medium)
* **Lyrics are supported**: `<song>.lrc` next to the audio file, looked up once per second and shown in the second
  (blue) label under the title. No ID3 USLT/SYLT. (high)

## 1. Fonts

### 1a. lv_font_montserrat_16 0xCD796C (high)
line_height 18, base_line 3, bpp 4, glyph dsc in the **LV_FONT_FMT_TXT_LARGE** layout (16 B: u32 bitmap_index,
u32 adv_w(1/16 px), u16 box_w, u16 box_h, i16 ofs_x, i16 ofs_y). Two cmaps:
* U+0020..U+007E (format0-full / range type 2)
* sparse list (62): B0 2022 F001 F008 F00B F00C F00D F011 F013 F015 F019 F01C F021 F026 F027 F028 F03E F043
  **F048** **F04B** **F04C** F04D **F051** F052 F053 F054 F067 F068 F06E F070 F071 **F074** F077 F078 **F079** F07B F093
  F095 F0C4 F0C5 F0C7 F0C9 F0E0 F0E7 F0EA F0F3 F11C F124 F15B F1EB F240-F244 F287 F293 F2ED F304 F55A F7C2 F8A2.
  That is exactly upstream LV_SYMBOL_*: PLAY, PAUSE, PREV, NEXT, STOP, AUDIO F001, VOLUME_MAX F028 / MID F027 /
  MUTE F026, LOOP F079, SHUFFLE F074, LIST F00B, REFRESH F021, BATTERY_*, etc.
  It is `LV_FONT_DEFAULT`: `lv_style_prop_get_default` 0xD786FA returns 0xCD796C for TEXT_FONT (0x1459).

### 1b. All fonts in the image
Vendor-format fonts (get_glyph_dsc 0xD48xxx in the view code): the descriptor lives in RAM, and some lv_font_t do
too. Their dsc is {+0 bitmap base, +4 glyph table (16 B: u32 bitmap ofs, u32 adv_w px, u16 w, u16 h, i16 ofs_x,
i16 ofs_y), +8 range {u32 first, u16 last, +8 u16 list*, +0x10 u16 count}, +0x13 bpp<<1, +0x14 one-entry cache}.
Lookup is a binary search over the sorted list. Bitmaps are packed continuously (no row padding), MSB first.

| lv_font_t | Kind | line_h | bpp | Glyphs | Used by / notes |
|---|---|---|---|---|---|
| **0x819AE4** (RAM) | vendor | 15 | 1 | 7019: U+0009..U+FFE5 (ASCII, Latin-1, some Latin-Ext/IPA, Hebrew 05D0-05EA, 6763 GB2312 hanzi, CJK/fullwidth punct.) | **UI text**: screen + top-layer default, music title/lyric labels, 19 code refs |
| 0x819AAC (RAM) | vendor | 26 | 1 | `.0-9` + F048 F051 F067 F068 | 1 ref (0xD4FE98) |
| 0x819B34 (RAM) | vendor | 11 | 4 | F0C7 (floppy) | 0xD462B0 |
| 0x819B6C (RAM) | vendor | 14 | 4 | **675 FontAwesome 4 glyphs F000..F2E0** (full FA set) | 0xD4634C; good source of any extra icon |
| 0x819BA4 (RAM) | vendor | 30 | 4 | F01D play-circle, F28C pause-circle (26x26) | 0xD56BFC |
| 0xC5B490 | vendor | 23 | 4 | `/0-9:CELMOW` | 0xD58128 |
| 0xC5B8D8 | vendor | 23 | 4 | F048 prev, F051 next (14x20), F067 +, F068 - | 0xD4FE8C |
| 0xCA3214 | vendor | 13 | 4 | 24 FA glyphs: F001 F008 F00C F013 F01D F028 F02D F02E F04A-F04E F095 F09B F0C7 F0C9 F115 F130 F131 F1C5 F21D F260 F28C F294 | 33 refs (list/menu icons). **Not** a text font (notes/lvgl.md is wrong on this) |
| 0xC5B560 | fmt_txt | 16 | 1 | E620 speaker, E68F headphones, E694 phone | |
| 0xC5B678 | fmt_txt | 17 | 4 | E661 play 11x17, E838 pause 10x13 | |
| 0xCA4964 / 0xCAAE78 | fmt_txt | 61 | 4 | E612 big battery, E61C mic, E629 alarm clock, E79A USB (two copies) | |
| 0xCA7570 | fmt_txt | 19 | 4 | E672-E674 BT headset states | |
| **0xCA7828** | fmt_txt | 24 | 4 | **E601 pause-in-circle, E68C play-in-circle (24x24)** | music play button |
| 0xCA7D0C | fmt_txt | 48 | 4 | E733 power | |
| **0xCA7F00** | fmt_txt | 19 | 4 | **E682 prev-in-circle, E807 next-in-circle (20x19)** | music prev/next buttons |
| **0xCA9728** | fmt_txt | 16 | 4 | 48: E601-E60C, E610-E626, E647 E64C E65D E65F E661 E6A7 E6EA E708 E75E E838 E901 E952 E955 | music button-matrix (speed, A-B, loop, favourite), status bar |
| 0xCBBAF4 / 0xCBC1A0 | fmt_txt | 12 / 21 | 4 | `-./0-9:` | yp3_font_digits_12/_21 |

### 1c. What the stock music page uses, and what an app should use
`page_music_play_create` 0xD536D8 (view page 4, state block 0x38 B at view ctx+0xA0):
* Title label: `lv_label_set_long_mode(3 = circular scroll)`, width hor_res-10, aligned TOP_MID +20,
  **`lv_obj_set_style_text_font(lbl, 0x819AE4, 0)`**.
* Lyric line: same font, `lv_palette_main(5)` (blue) text, width hor_res-2, TOP_MID +42.
* Index "1/253", times "00:00:21" / "00:03:25", and the bar use the inherited font (also 0x819AE4).
* At boot `FUN_00D48244` (called from 0xD1B5D0) sets text_font 0x819AE4 on `lv_scr_act()` and `lv_layer_top()`,
  then calls `lv_theme_default_init(disp, palette_main(5), palette_main(0), dark=1, font=NULL)` 0xD4967C and
  stores the theme in `disp->theme` (+8). So a theme **is** installed for objects created after boot
  (notes/lvgl.md says "no theme": medium-confidence correction).

**For an app:** `lv_obj_set_style_text_font(label, (const lv_font_t *)0x819AE4, 0)` (0xD6CAE6), or just leave the
font unset on children of `lv_scr_act()`. At runtime the same pointer comes from the screen's local style
(`lv_obj_get_style_prop(lv_scr_act(), 0, 0x1459)`). The pointer is valid as soon as `.data` is copied, which is long
before any page runs. Expect CJK, Latin-1 and Hebrew; Arabic, Cyrillic and Greek come out blank. There is no
font file on flash or SD (no "font"/".ttf" strings, no loader), and the font is 1 bpp without anti-aliasing.
Helper: `0xD485E0(letter)` = `lv_font_get_glyph_width(&font_0x819AE4, letter, 0)`.

## 2. Stock music icons and images

### Icon glyphs on the music page (rendered; all verified visually)
| Control | Font | Glyph | Size | Shows |
|---|---|---|---|---|
| Play/pause button (lv_btn 40x26, BOTTOM_MID) | 0xCA7828 | E68C | 24x24 | play triangle in a circle (shown when **not** playing) |
| | 0xCA7828 | E601 | 24x24 | pause bars in a circle (shown while playing) |
| Prev (lv_btn 30x22, BOTTOM_LEFT) | 0xCA7F00 | E682 | 20x19 | prev in a circle |
| Next (lv_btn 30x22, BOTTOM_RIGHT) | 0xCA7F00 | E807 | 20x19 | next in a circle |
| btnmatrix map 0x819C5C [0] speed | 0xCA9728 | E61B "X" (1.0x); -9..+9 = E625 E617 E620 E621 E61E E61C E619 E61A E614 / E610 E616 E61F E611 E618 E615 E612 E61D E622 (prefixed `#1E90FF `, recolor) | ~20x13 | "X-9".."X9" speed badges |
| [1] A-B | 0xCA9728 | E623 (grey / `#1E90FF` A set / `#54FF9F` A-B active) | 19x13 | "AB" |
| [2] loop mode 0/1/2/3 | 0xCA9728 | E602 / E6A7 / E603 / E901 | 16x16 / 16x12 / 16x16 / 15x14 | repeat-all / shuffle / repeat-one ("1") / play-in-order arrows |
| [3] favourite | 0xCA9728 | E60B / `#FF0000 ` E60C | 16x15 | heart outline / filled heart |

The view's msg handler is 0xD53BD4 (type 5 = buttons; ctrl 1 = speed, 2 = A-B, 3 = loop, 4 = love, 5 = play icon).
Other useful glyphs: 0xCA9728 E64C/E65F (circle arrows 16x16), E65D (play-circle 16x16), E838 (pause-circle 16x16),
E708 (play 12x16), E60A (back triangle 12x16), E626 (battery 19x10), E952/E955 (`<` `>` 9x13);
0xC5B678 E661/E838 (small play/pause); 0x819BA4 F01D/F28C (26x26 play/pause circles); 0xC5B8D8 F048/F051
(14x20 solid prev/next); 0x819B6C FontAwesome F001 music note, F028/F027/F026 volume, F074 shuffle, F079 loop,
F03A list (14 px). montserrat_16 symbols work too.

### lv_img_dsc_t in the image (complete scan: header cf/w/h, data_size check, flash data pointer)
| Addr | CF | Size | Shows |
|---|---|---|---|
| **0xCBC6A4** | 10 (indexed 8) | 128x160 | **music page background**: black with a vinyl record (red label) in the top half (`lv_img_set_src`, centred) |
| 0xCC2208 | 10 | 128x160 | home background (pastel abstract) |
| 0xC5A16C | 10 | 88x19 | "Welcome" text |
| 0xCC1AB0 | 10 | 29x29 | clock (alarm) |
| 0xCC7614 / 0xCC7D6C / 0xCC84C4 / 0xCC8C1C / 0xCC9374 | 10 | 29x29 | Bluetooth / dictionary / ebook / FM / folder |
| **0xCC9ACC** | 10 | 29x29 | **music note on orange (home "Music" icon)** |
| 0xCCA224 / 0xCCA97C / 0xCCB0D4 / 0xCCB82C | 10 | 29x29 | photos / recorder / settings / video (blue play) |
No other image exists (no CF 4/5 or alpha-only images, none in `.data`). There is no album-art placeholder or volume
image: use 0xCC9ACC (scale it, or show it as is) or a font glyph.

## 3. Prev/next while idle, debounce, queue depth

### Stock behaviour (`page4_btnm_process` 0xD2CD38, grp 5 ev 4)
* ctrl 0 (prev) / ctrl 2 (next): `if (soft_timer_state("keyprev"/"keynext") != 2) { soft_timer_add(name, cb, 2); soft_timer_start(name); }`.
  A press while the timer is armed is **dropped** (only logged).
  Soft-timer API (15-slot table 0x81CBFC, 20 B {u8 state, name, cb, period, count}): add/reset 0xD65708(name, cb,
  period), start 0xD65810 (state 2), stop 0xD65848, delete 0xD65768, state 0xD658C8. **They are ticked by MgrTask
  (task id 9)**, whose 100 ms FreeRTOS timer (0xD5FA80) posts a tick message, and 0xD657A0 fires the callbacks.
  Period 2 = fires 100-200 ms after the **first** press. So the stock code does at most one skip per press window
  and runs the skip in **MgrTask**, never in ViewTask. (high)
* Callback `keynext` 0xD2CA3C (keyprev 0xD2CAD8 is the mirror):
  1. `FUN_00D22F38`: if speed (`pstr_audio+0xC`) != 0, clear it and send cmd 7. Clear A-B (+0x16=0, +0x18=0, +0x1C=0).
  2. `+0xC = 0`, `+4 = 0` (position), view updates (time labels, bar), `+0x1C = 0`.
  3. If `(media_ctx.status & 0xEF)` is 1 or 2 (play/pause): `audio_cmd_cur(5)` (prev: 4). If loop bits
     `(pstr_audio[1] & 0x3F) == 2`, set `pstr_audio[1] = (pstr_audio[1]&0x3F) | 0x80` (prev: 0x40).
  4. **Else (idle)**: `i = pstr_audio+0x20; n = pstr_audio+0x24;` next: `i+1 >= n ? 0 : i+1`; prev:
     `(u32)(i-1) >= n ? n-1 : i-1`; store +0x20; then refresh the title (0xD2C48C), index label (0xD2C3E8) and
     favourite (0xD22528: DB query, sets +0x14) and the love icon (0xD2C75C). **No media command.**
  5. Delete its own soft timer.
* The count used is the cached `pstr_audio+0x24`, not the DB (`FUN_00D221CC` is not needed).
* Back (grp 1, 0x15) deletes both timers.

### MediaTask queue (high)
Task descriptor built in 0xD5FD68: MediaTask prio 3, stack 0x800, queue "MediaTaskQue" item 0x20, total 0x80, so
`xQueueCreate(0x80/0x20 = **4**, 0x20)` (0xD8A6A0 -> 0xD9D554), 200 ms timer. `audio_send_media_cmd` 0xD22048 calls
`os_queue_send(&task->queue /*task+0x28*/, msg, 0xFFFFFFFF)` 0x816C1E (returns 0 on success, -1 on failure; the
timeout is in RTOS ticks), so **it blocks forever when 4 commands are pending**. Other queues: MgrTaskQue 4 x 32 B
(100 ms timer), the 36-byte presenter->view queue 8 deep (descriptor 0xD5FEE0, item 0x24, total 0x120).
Likely freeze chain (medium): ViewTask blocks in the send -> view queue fills -> presenter blocks in
`pstr_send_msg_to_view` (0xD3172C, wait forever) -> media replies stall -> MediaTask blocks -> nothing drains ->
watchdog. Calling page4_* presenter helpers (0xD2C48C etc.) **from ViewTask** is also a self-deadlock risk:
they post to the view's own queue with wait-forever.

### Recipe for an app running in ViewTask (medium-high)
```c
#define PA ((volatile uint8_t *)0x81BAC8)              /* pstr_audio */
#define PA32(o) (*(volatile uint32_t *)(PA + (o)))
static int media_send_nb(uint8_t cmd, uint8_t pl, uint32_t idx, uint32_t t, uint32_t p) {
    uint8_t m[32] = {0};                                 /* same layout as audio_send_media_cmd */
    m[0] = 0x0B; m[1] = 0x08; m[2] = 7; m[8] = cmd; m[9] = pl;
    memcpy(m + 13, &idx, 4); memcpy(m + 17, &t, 4); memcpy(m + 21, &p, 4);
    void *task = task_by_id(8);                          /* 0xD8A8B4 */
    return task ? os_queue_send((uint8_t *)task + 0x28, m, 0) : -1;   /* 0x816C1E, timeout 0 */
}
void app_skip(int next) {                                /* call at most once per >= 250 ms, coalesce presses */
    uint8_t st = media_status() & 0xEF;                  /* 0xD647AC */
    if (st == 1 || st == 2) {
        if ((PA[1] & 0x3F) == 2) PA[1] = (PA[1] & 0x3F) | (next ? 0x80 : 0x40);
        media_send_nb(next ? 5 : 4, PA[0], PA32(0x20), PA32(4), 0);   /* = audio_cmd_cur, non-blocking */
        return;                                          /* +0x20/+4/+8 update from the media reply */
    }
    uint32_t n = PA32(0x24), i = PA32(0x20);
    if (!n) return;
    i = next ? (i + 1 >= n ? 0 : i + 1) : (i - 1 >= n ? n - 1 : i - 1);
    PA32(0x20) = i; PA32(4) = 0;                         /* index, position */
    PA[0x16] = 0; PA32(0x18) = 0; PA32(0x1C) = 0;        /* A-B off (speed: leave, or send cmd 7 like stock) */
    /* refresh our own labels: audio_get_title(PA[0], i, buf, 1) (stock calls this DB path from MgrTask too) */
}
```
To start the selected track while idle: `media_send_nb(0, PA[0], PA32(0x20), 0, 0)` (cmd 0 = play from 0 s).
If the send returns -1, keep the request pending and retry from an lv_timer later. Never wait.
Resume stays consistent because NV "music" is saved from the presenter state at power-off (0xD64E64 from MgrTask;
struct mapping medium). The stock page re-reads everything from `pstr_audio` when it is entered.

## 4. Lyrics: FOUND (high for mechanism, medium for parser details)
* A "reader" plugin named **"lrc"** (descriptor at 0xC4A7FC, ctor 0xD1E748, read 0xD1E768) is registered with the
  player ("crab"). MediaTask reads it once per second.
* 0xD1E768: on the first call it builds the path with `FUN_00D89A10(audio_path, "lrc")` (same folder and base name,
  extension replaced), `f_stat`s it (0xD96C36) and parses it (`lrc_init` 0xD1E43C -> 0xD1E3E0: encoding from
  BOM/heuristic 0xD90726, count `[mm:ss...]` tags 0xD1E038 (several tags per line allowed), build a table of
  {u16 seconds, u16 file offset} 0xD1E114, sort 0xD1E218). After that, `FUN_00D1E324(sec+1)` finds an
  **exact-second** entry, re-reads that line (0x400 buffer, 0xD1E278), strips every `[...]` tag and converts it to
  UTF-8 (0xD1E4C6: pass-through for UTF-8/ANSI, converters 0xD90810 / 0xD904DA / 0xD9057A for UTF-16 etc.), max 0x80 B.
  Logs: "-lrc found/not found/lrc_init failed". Limits: u16 offsets (file < 64 KiB), 1-s resolution.
* The text travels in the media reply (+0x14) to the presenter's page-4 reply handler 0xD2CB78 (cases 0, 4/5, 6), then
  `page4_set_view_lyric` 0xD2C554 sends it to view label ctrl 2 (the blue line under the title). Without a lyric
  it sends "  " with a flag, and the view shows its default text.
* An app can read the current line from the media callback (`pstr_register_media_cb`: probably the same
reply struct the page-4 handler gets, `char *` at +0x14, medium) or
  parse the .lrc itself. No ID3 USLT/SYLT (no strings; the ID3 parser handles only TALB/TPE1).

## Implemented (2026-10-30, sdk/apps/home/music*.c), not yet run on the device
* Commands go through `media_send()` = the audio_send_media_cmd message (verified by disassembly at 0xD22048:
  {u16 0x080B, u8 7, [8] cmd, [9] playlist, [13] u32 index, [17] u32 time, [21] u32 param}) with timeout 0.
  Skips are batched (400 ms quiet, then one command; next batch after the index changes or 1.5 s); while idle
  only `pstr_audio` index/pos/A-B are written, like the stock keynext.
* Arabic: own font `music_font.c` (sdk/tools/gen_arabic_font.py: DejaVu Sans 13 px ASCII + Latin-1, Noto Sans
  Arabic 15 px presentation forms at PUA U+E000.., 4 bpp, firmware fmt_txt layout, lv_font_t + dsc in RAM because
  of the glyph cache pointer). `music_ar.c` shapes (joining forms, lam-alef, harakat dropped) and orders runs
  (simplified bidi); PUA code points are LTR for LVGL's own bidi, so it never reorders them. Emulated: the
  firmware's lv_font_get_glyph_dsc_fmt_txt 0xD75FDC / get_bitmap 0xD75FAC resolve ASCII, Latin-1 and PUA glyphs
  from it. Other text uses the vendor UI font 0x819AE4.
* Lyrics: own .lrc parser (same file the stock player uses), current line under the title, tap the cover for
  a 5-line view; host test sdk/apps/home/host/test_lrc.c.
