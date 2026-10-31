# Album art / "Now Playing": what the firmware offers (offline RE, 2026-10-30)

Source: `firmware/stock_yp3_2.0.40.bin`, Ghidra (`bin/gq` decomp/xrefs) plus objdump. CPU addresses, functions
listed **without** the Thumb bit (call `addr|1`). Nothing here was run on hardware.
Confidence: **high** = seen in decompilation and consistent with stock use; **medium** = mechanism clear, a detail
inferred; **low** = guess.

## TL;DR
* The firmware has **two** JPEG decoders:
  1. **libjpeg 9** (`JPEG_LIB_VERSION` 90, struct 0x1B0). It is used **only by the Video player** (MJPEG AVI) and is
     hard-wired to the video context `*0x81CA30` (its memory manager and its RGB565 upsampler use that global).
     **Not reusable by an app.** (high)
  2. **A TJpgDec-style decoder ("JpegDec")** used by the **Pictures** viewer (page 22). `jd_prepare` 0xD34880 and
     `jd_decomp` 0xD34DF0 take a caller-owned JDEC, input callback, work pool and output callback, and use no
     globals in the paths an app would reach. **This is the decoder to reuse.** (medium-high)
* No ID3 APIC support anywhere. The media-DB scanner parses only TALB/TPE1 (ID3v2.2/2.3/2.4) and skips every
  other frame. **The app must find APIC itself** with FatFs. (high)
* LVGL has only the built-in image decoder: `lv_img_set_src("x.jpg")` does **not** work. Decode into a
  RAM `lv_img_dsc_t` (CF_TRUE_COLOR, 16-bit **swapped**). (high)
* Pictures stops music because entering page 22 sends media STOP unconditionally, and the viewer allocates
  ~58 KiB of FreeRTOS heap. A small app-side decode (~13-24 KiB total) while music plays is **probably safe**,
  but the free heap during playback has not been measured (medium).

## 1. libjpeg (Video player only): FOUND (high), not reusable

| libjpeg function | Addr | Evidence |
|---|---|---|
| jpeg_std_error | D3CBB4 | fills err mgr, `last_jpeg_message = 0x7E`, message table 0xC51470; only caller D36058 |
| jpeg_CreateDecompress | D366B2 | `if (version != 0x5A) ERREXIT(13, 0x5A, v)`; `if (size != 0x1B0) ERREXIT(0x16, 0x1B0, s)`; memset 0x1B0; global_state 200 |
| jinit_memory_mgr | D428C8 | |
| jpeg_get_small / get_large | D42970 | **bump allocator**: `p = ctx->arena(+0x7AA8) + ctx->used(+0x7AAC); used += n`; no free. jpeg_mem_init D4298E returns 0, jpeg_mem_term D42992 is empty |
| alloc_small (pool) | D42138 | calls D42970 |
| jpeg_read_header | D368E8 | called `(cinfo, TRUE)` |
| jpeg_start_decompress | D36A26 | global_state 0xCA/0xCB/0xCC -> 0xCD |
| jpeg_read_scanlines | D36AB6 | called `(cinfo, NULL, 1)`: scanline pointer is NULL, output goes straight into the video context |
| jpeg_finish_decompress | D36928 | |
| jpeg_destroy_decompress | D36674 (thunk D3674C) | |
| merged upsampler / RGB565 out | D3C348 | reads `*0x81CA30` (video ctx), writes RGB565 into the strip at ctx+0x7A98, every 40 lines calls the imgshow flush D33F54 |
| per-frame driver | D36058 | called only by the AVI chunk loop D36184 ("00dc" chunks) |

Struct layout (short enums, 1-byte `boolean`, confirmed by the offsets the code uses):
+0x00 err, +0x04 mem, +0x10 is_decompressor (u8), +0x14 global_state, +0x18 src, +0x1C image_width,
+0x20 image_height, +0x24 num_components, +0x28 jpeg_color_space (u8), +0x29 out_color_space (u8),
+0x2C scale_num, +0x30 scale_denom, +0x38 output_gamma (double), +0x40 buffered_image, +0x41 raw_data_out,
**+0x42 dct_method** (video sets 1 = JDCT_IFAST), **+0x43 do_fancy_upsampling** (video sets 0),
+0x50 output_width, **+0x54 output_height**, +0x5C output_components, **+0x6C output_scanline**.
The video code sets nothing else (no scale_num/denom, no out_color_space).

Data source: inline memory source manager (alloc_small 0x1C bytes at cinfo+0x18), the buffer is an AVI chunk
already read with f_read into ctx+0x260 (max 0x7800). Callbacks: init D35F78, fill D35F14, skip D35F50,
resync = jpeg_resync_to_restart D3BC8C, term D35F76; error_exit D35F10, emit_message D35F12.

Memory: video init D35FD4 does `os_malloc` 0x1B0 (cinfo), 0xC4 (err), **0x9800 (libjpeg arena)**, 0x2800 (strip).
The video context itself is `os_calloc(1, 0x7AC8)` (D36360). The arena offset is reset to 0 per frame.
Total for video ~120 KiB of FreeRTOS heap including the lv_imgshow buffers (below). **Why not reusable:**
D42970 and D3C348 dereference `*0x81CA30`, which is NULL unless the video player is open, and output is fixed
to the 128-wide video strip. (high)

## 2. Pictures viewer and the "Music would be stopped" warning

### The picture decoder (TJpgDec-like, vendor-modified): FOUND (medium-high)
Picture task `_pic_proc_` (created in D34414, handle at `*0x81CA2C`, ctx 0x10C bytes) runs D34290:
`ext = get_ext(path)` (D899D4); `strcasecmp(ext, "bmp")` -> BmpDec (D339CC/D33A4C/D33A2C), otherwise **JpegDec**:

| Function | Addr | Signature (as used) | Notes |
|---|---|---|---|
| JpegDecInit | D34134 | `(path, flush_cb, line_cb)` | `os_calloc(1, 0x4180)` -> `*0x81CA28`; f_open(ctx+0x3E08); jd_prepare(ctx+0x4064, in=D340CC, pool=ctx+0x3000, 0xE00, dev=ctx, mode) |
| **jd_prepare** | **D34880** | `JRESULT jd_prepare(JDEC*, UINT (*in)(JDEC*,BYTE*,UINT), void *pool, UINT sz_pool, void *dev, int mode)` | memsets JDEC 0x118 but **keeps JDEC+0xB8/+0xBC**; parses SOI, SOF0 (and SOF2, partly), DHT, DQT, DRI, SOS, APP1 |
| **jd_decomp** | **D34DF0** | `JRESULT jd_decomp(JDEC*, int (*out)(JDEC*, void *bmp, JRECT*), BYTE scale)` | RGB565 output, calls `out` once per MCU block |
| alloc_pool | D3470E | bump alloc from JDEC+0x70 (ptr) / +0x74 (remaining), 4-byte aligned | |
| JpegDecDecoder | D34218 | computes layout (D344EE) then `jd_decomp(jd, D33F88, scale)` | stock out func D33F88 scales into ctx+0 (128x48 RGB565) |
| JpegDecRelease | D341F8 | f_close + vPortFree(ctx) | |
| stock input func | D340CC | f_read / f_lseek on ctx+0x3E08 via global `*0x81CA28` | **don't reuse**, write your own |

JRESULT values match TJpgDec: 0 OK, 1 INTR (out returned 0), 2 INP (input short), 3 MEM1 (pool too small),
4 MEM2, 5 PAR, 6 FMT1 (bad data), 7 FMT2, 8 FMT3 (unsupported: not baseline YCbCr/gray, bad sampling).
JRECT = `{u16 left, right, top, bottom}`.

JDEC layout (offsets from code; TJpgDec R0.01-style, 32-bit):
+0x00 dctr, +0x04 dptr, +0x08 inbuf (0x200 from pool), +0x0D scale, +0x0E msx, +0x0F msy, +0x10 qtid[3],
+0x13 ncomp, **+0x1C width (u16)**, **+0x1E height (u16)**, +0x1A nrst, +0x20.. huff tables, +0x50 qttbl[4],
+0x68 workbuf, +0x6C mcubuf, +0x70 pool, +0x74 sz_pool, +0x78 infunc, **+0x7C device**,
vendor: +0x80 max scale shift (4, or 3 for 1x1 sampling), +0x84 progressive flag (SOF2), +0xA8/+0xAC/+0xB0/+0xB4
EXIF-thumbnail state (only with mode 0), **+0xB8..+0x117 a vendor "strip writer" block** (+0xB8 buffer ptr,
+0xBC flush fn, +0x100 strip count, +0x114 strip index...). Allocate **0x120 bytes** for a JDEC.

Why the vendor block is harmless for an app: jd_decomp calls hooks D34666 / D34692 / D346CE on that block,
but they only do work when JDEC+0x100 (strip count) > 0 or JDEC+0xFC >= 40. jd_prepare zeroes both and only the
stock output function D33F88 writes +0xFC. So with your own `out` callback the hooks are no-ops. To be extra safe,
before jd_prepare set JDEC+0xB8 = a valid scratch pointer and JDEC+0xBC = a function that just returns
(D344D4 would memset 0x2800 bytes at +0xB8 if it ever fired). (medium-high)

`mode` (6th arg, on the stack): 0 = look for an EXIF thumbnail in APP1 (needs an input func that implements the
vendor "probe"/"seek" modes at JDEC+0xA8/+0xAC); **1 = ignore EXIF, decode the main image**. Apps pass **1**.

Pool size: stock uses **0xE00 (3584 B)**. Worst case baseline 4:2:0 needs about 512 inbuf + ~1.1 KiB Huffman +
512 quant + 576 workbuf + 768 mcubuf = ~3.4 KiB. Use **0x1000** to be safe. (medium)

Scale: `scale` 0..3 = 1/1, 1/2, 1/4, 1/8 (standard). The vendor code also handles scale > JDEC+0x80 by skipping
MCU rows/cols (low, untested). Output pixel: `u16 = (R&0xF8)<<8 | (G&0xFC)<<3 | B>>3`, **not byte-swapped**
(high: mask 0xFFFFF800 at D359B4). LVGL here is `LV_COLOR_16_SWAP=1`, so swap each pixel (`p = p>>8 | p<<8`) when
copying into an `lv_img_dsc_t` (medium-high; if colours look wrong on the device, drop the swap).
Possible issue at scale 0 with 4:2:0: workbuf is n*128+64 = 576 B but a 16x16 RGB888 MCU is 768 B. Stock uses
scale 0 for small pictures, so the vendor may have handled it, but **prefer scale >= 1** for album art (low).
Progressive JPEG: SOF2 is accepted but SOS with Ss != 0 returns 8 (FMT3); treat progressive as unsupported.

### Memory the stock Pictures page takes (FreeRTOS heap, os_malloc)
* `lv_imgshow_init(40)` 0xD81EB4: ctx 0x30 + **4 strips of (hor_res*40+4)*2 = 4 x 10,248 B (~40 KiB)**.
* pic task handle 0x10C + task stack 0x400 (D34414, `OAL task create` D1AE94).
* JpegDec ctx **0x4180 (16.4 KiB)**: 0x3000 output strip (128x48 RGB565), 0xE00 pool, FIL 0x254, JDEC, misc.
* BmpDec instead of JpegDec for .bmp.
Total ~58 KiB. Video adds ~120 KiB.

### The warning and what happens before decoding
* String: lang id **0x8C** (en table 0xC535BC + 0x230 -> 0xC59B07 "Music would be stopped if you open the
  picture, continue?"). **No `lang_str(0x8C)` immediate call was found** in 0xD1A000-0xDC0000 (searched for
  `movs rX,#0x8C`/table offset 0x230). The dialog is probably unused or reached through an id table. (medium)
* What the firmware **does** (high): entering page 22 (`pstr_enter_page` D319B0 case 0x16 -> **D27558**) runs
  `audio_cmd_cur(1)` (= media **STOP**) **unconditionally**, then `os_sleep(100)`, then D273E4:
  `lv_imgshow_init(40)` + `pic_init(path)` D34414. Next/prev in the viewer (D27448) frees and re-creates the
  decoder each time. No audio buffer is handed to the decoder: the decoders allocate their own heap blocks.
  So the stop is a **heap / SD-bandwidth precaution**, not a shared buffer. Most likely reason: the MP3 player's
  buffers plus ~58 KiB of viewer buffers don't fit in the FreeRTOS heap together (inferred, medium).
* Video (D26C2C, page 20) instead sends a message to the view task (D233DC) and opens its own A/V player.

### Is a small decode during playback safe?
Probably yes if it is small and uses its own buffers (medium):
| Item | Bytes |
|---|---|
| JDEC | 0x120 (288) |
| pool | 0x1000 (4096) |
| FIL | 600 |
| FatFs per-call work buffer (transient, inside each f_open/f_read...) | 0x460 (1120) |
| RGB565 image 64x64 / 80x80 / 96x96 | 8,192 / 12,800 / 18,432 |
| **Total** | **~14 KiB (64x64) to ~24 KiB (96x96)** |
That is 25-40 % of what Pictures needs. Use `os_malloc` (checks `xPortGetFreeHeapSize` first and returns NULL
instead of failing hard) and check every result. Put the image in the FreeRTOS heap, **not** in the 40 KiB LVGL
pool (LVGL's out-of-memory path is an infinite loop). Unknown: actual free heap while MP3 plays (measure with
`xPortGetFreeHeapSize` 0x9E88 on the device and refuse to decode below e.g. 32 KiB).

## 3. ID3 / album art in the stock firmware: NO APIC (high)
* Strings searched in the whole image: no "APIC", "PIC", "image/jpeg", "covr", "METADATA_BLOCK".
  "ID3"/"TIT2"/"TALB"/"TPE1" at 0xDC0400 are the bytes of an embedded MP3 (tone data), not a parser.
* The only tag parser is in the DB scanner:
  `id3_read(FIL*, out)` **D91714**: f_lseek 0, reads the 10-byte header, syncsafe tag size; v2.2 -> D91458
  (frame ids "TAL"/"TP1"), v2.3/2.4 -> D915B4 (literals "TALB"/"TPE1" at D9170C). D915B4 reads 10-byte frame
  headers, copies at most 0x100 bytes of TALB (out+0, len at +0x104) and TPE1 (out+0x108, len at +0x20C), and
  **f_lseeks over every other frame** (APIC included). It stops when both are found. It treats v2.4 frame
  sizes as plain 32-bit (not syncsafe) and ignores text encodings. Not useful for APIC.
* The music page (page 4) shows only the name (`page4_set_view_song_name` D2C48C -> `audio_get_title`), no art.
* So the app parses ID3v2 itself: FatFs `f_open` D97264, `f_read` D962F0, `f_lseek` D966A6 (u64 offset in r2:r3),
  `f_close` D97734 (all high, see `fatfs.md`).

## 4. Current track path / title / artist
| Function | Addr | Signature | Confidence |
|---|---|---|---|
| audio_get_path | D22444 | `int audio_get_path(u8 playlist, u32 index, char *buf /*>=0x100*/)` -> 1 ok, 0 fail; copies up to 0xFF bytes with a bounded strcpy (DBF71C) | high |
| audio_get_title | D222E0 | `int audio_get_title(u8 playlist, u32 index, char *buf, int n)` -> number of records (1) or 0/-1; copies exactly **0xFF bytes per record** (no NUL guarantee: use a zeroed 0x100 buffer, n = 1) | high |
| db_audio_read_records | D8CC34 | `int (u32 first, void *buf, u32 n)`; record = **0x21E bytes**: +0x000 path[0xFF], +0x0FF name[0xFF], +0x1FE 16-byte field, +0x20E 16-byte field (album / artist, order not verified). Returns count, -1 if DB not open or index > 5000. Playlist 0 (all songs) only | medium |
| db_audio_read_names | D8CC78 | same, but copies only the name (rec+0xFF, 0xFF bytes) | high |
| playlist / index getters | D22634 / D2257C | from research.md | high |

* Both getters switch on the playlist type (0 all, 1 artist, 2 album, 3 favourites, 4 records, 5 folder) and
  call a DB reader. Every DB reader takes the **DB mutex** (`xSemaphoreTake(dbctx+0x5C, portMAX_DELAY)` via RAM
  0x80DB48, give 0x80DB6E; dbctx = `*0x81D864`), then opens `0:\DBROOT\db_audio.db` (or the playlist's DB) into a
  FIL **inside the DB context** (+0x60), seeks `index*0x21E`, reads, closes, and releases the mutex.
  So they are serialized against the DB task and against each other, and FatFs has its own volume mutex.
  **Calling them from the view task is safe** apart from blocking: if the DB task holds the mutex (card scan),
  the view task waits (UI freezes) until it is released. (medium-high)
* Stack: audio_get_path keeps ~0x250 B of locals, plus the DB reader and f_open (~0x100) -> about 1 KiB. Fine for
  the ViewTask (stack 0x1000).
* No per-track artist getter exists. The presenter's "artist" helpers (D2213C/D22B84) return the **artist list
  entry** (16 bytes) for playlist type 1, not the current song's artist. Get artist/title from the file's ID3
  tags (full length, correct encoding) and fall back to `audio_get_title` (the DB "name", probably the file name).
* Path format: the same DB path (`D60334` -> MediaTask) is passed straight to the player's open (D601F8 ->
  D5DA88), and the DB is built from a FatFs directory walk, so it is a FatFs path with the `0:` drive prefix
  (stock paths use `0:\...`; FatFs accepts both separators). **Usable with f_open** (medium-high; check the
  return code anyway).
* The MediaTask keeps the path only on its stack (sp+0x20 in D62894), so there is no global "current path".

## 5. LVGL image decoders: only the built-in one (high)
`lv_img_decoder_create` D704F0 has exactly one caller, `_lv_img_decoder_init` D7053C (built-in decoder).
No sjpg/PNG decoder, and no `lv_fs` driver registration was found (lv_fs_open D77700 exists; "unknown driver
letter" path). So `lv_img_set_src` with a JPEG path or a JPEG buffer won't work. Use a RAM descriptor:
```c
lv_img_dsc_t *d = ...;            // in the page state block (lv_mem) or os_malloc
d->header.cf = LV_IMG_CF_TRUE_COLOR; d->header.w = W; d->header.h = H;
d->data_size = W*H*2; d->data = pixels;  // pixels from os_malloc, byte-swapped RGB565
lv_img_set_src(img, d);           // lv_img_set_src 0xD7D240
```
Free the pixel buffer only after the lv_img is deleted (page leave), or call `lv_img_cache_invalidate_src`
first if that symbol is found (it is not in the maps yet).
`lv_imgshow_*` (D81EB4/D81F98) is the vendor strip renderer for full-screen pictures; an app doesn't need it.

## Recommended call sequence (app in ViewTask)
```c
// 0. Is something loaded?
u8  pl  = audio_get_playlist();            // 0xD22634
u32 idx = audio_get_index();               // 0xD2257C
char *path = os_calloc(1, 0x100);          // 0xD1AC00
if (!audio_get_path(pl, idx, path)) goto no_art;   // 0xD22444; may block during a DB scan

// 1. Find the APIC frame (own code)
FIL *fp = os_calloc(1, 600);
if (f_open(fp, path, FA_READ)) goto no_art;        // 0xD97264
//  read 10-byte header "ID3", ver = h[3], flags = h[5], size = syncsafe(h[6..9]);
//  skip extended header if flags&0x40; loop frames while pos < 10+size:
//    v2.3: id[4], size u32 BE; v2.4: size syncsafe; v2.2: id[3], size u24 BE ("PIC", fmt "JPG")
//    TIT2 / TPE1 -> title/artist (enc byte 0 = latin1, 1 = UTF-16+BOM, 2 = UTF-16BE, 3 = UTF-8)
//    APIC: enc, mime\0, pic_type, description (\0 or \0\0 for UTF-16), then image data
//  skip frames with f_lseek(fp, pos)        // 0xD966A6, u64 offset
//  ignore tags with the unsynchronisation flag (h[5]&0x80) for APIC (rare), or de-unsync on the fly
//  check the first two image bytes are FF D8 (PNG -> no art)

// 2. Decode with the firmware's JpegDec
JDEC *jd = os_calloc(1, 0x120);
void *pool = os_malloc(0x1000);
jd->(+0xB8) = scratch; jd->(+0xBC) = ret_fn;      // defensive, see section 2
struct dev { FIL *fp; u32 end; u16 *px; int W, H, shift; } dev;  // device = &dev
f_lseek(fp, apic_data_offset);
int r = jd_prepare(jd, my_in, pool, 0x1000, &dev, 1);   // 0xD34880, mode 1 = no EXIF thumbnail
//   my_in(jd, buf, n): dev = *(void**)((u8*)jd+0x7C); buf ? f_read(...) : f_lseek(fp, fptr+n); return bytes
u16 w = *(u16*)((u8*)jd+0x1C), h = *(u16*)((u8*)jd+0x1E);
int s = 0; while (s < 3 && (w >> s) > TARGET*2) s++;   // pick 1/2,1/4,1/8; prefer s >= 1
r = jd_decomp(jd, my_out, s);                          // 0xD34DF0
//   my_out(jd, bmp, rect): nearest-neighbour copy of the RGB565 block into dev.px (W x H),
//   byte-swap each pixel, return 1 (0 aborts). Optionally os_sleep(1) (0xD1ACA4) every few rows
f_close(fp); vPortFree(pool); vPortFree(jd); vPortFree(fp);      // 0xD97734, 0x9E3C

// 3. Show it
lv_img_set_src(img, &dsc);   // CF_TRUE_COLOR, W x H
```
Optional: cache decoded art as a raw RGB565 file (e.g. `0:/.art/<hash>.bin`) so the next view is one f_read.

## Risks
1. **Heap during playback** (medium): unknown free FreeRTOS heap while MP3 plays. Measure
   `xPortGetFreeHeapSize()` (0x9E88) on the device first; keep the total under ~24 KiB; free everything on exit.
2. **UI freeze / audio stutter** (medium): the decode runs in ViewTask and blocks LVGL. A 500x500 baseline cover at
   1/8 still Huffman-decodes all data (est. 0.1-0.5 s on the M4, not measured). If ViewTask outranks MediaTask
   (priority unknown) audio may glitch: yield with `os_sleep(1)` from the input callback every few KiB. Large
   (1000x1000+, 300 KiB+) covers: consider a size cap.
3. **DB mutex blocking** (medium): `audio_get_path` waits forever while the DB task holds the DB mutex (card scan).
   Call it once per track change, not every frame. With no card/DB it returns 0.
4. **Vendor JDEC hooks** (medium): reusing jd_prepare/jd_decomp relies on the strip hooks staying idle (JDEC+0x100
   and +0xFC zero). A wrong JDEC size (< 0x118) or writing those fields would make D344D4 memset 0x2800 bytes at
   JDEC+0xB8. Allocate 0x120 and set +0xB8/+0xBC defensively.
5. **Format coverage** (high): baseline only, YCbCr 4:4:4/4:2:2/4:2:0 or grayscale; progressive, arithmetic,
   CMYK -> error 8. PNG covers need a fallback icon. Scale 0 with 4:2:0 may overflow workbuf (low): use scale >= 1.
6. **Colour order** (medium-high): decoder outputs unswapped RGB565, LVGL wants swapped. Verify on device.
7. **Path**: if the DB path ever lacks the `0:` prefix, prepend it before f_open (medium).
8. Never call the libjpeg functions (D36058 family): they dereference the video context `*0x81CA30` (NULL outside
   the video player) and would crash.

## New symbols (not yet in sdk/syms; candidates for research.txt)
```
jd_prepare        0x00D34880 medium-high JRESULT jd_prepare(JDEC*,in_fn,pool,sz,dev,int mode/*1=no EXIF thumb*/); JDEC>=0x118
jd_decomp         0x00D34DF0 medium-high JRESULT jd_decomp(JDEC*,out_fn,u8 scale 0..3); RGB565 unswapped
jd_alloc_pool     0x00D3470E high  internal bump alloc
os_sleep_ms       0x00D1ACA4 medium ms -> ticks, then ROM vTaskDelay 0xA500
db_audio_read_records 0x00D8CC34 medium int(first, buf[0x21E*n], n); DB mutex; playlist 0
db_audio_read_names   0x00D8CC78 high   int(first, buf[0xFF*n], n)
id3_read_album_artist 0x00D91714 high   DB scanner: TALB/TPE1 only, no APIC (reference only)
```

## Implemented (2026-10-30): `sdk/apps/home/music.c` + `music_art.c`
* Now Playing app (TB_APP 05 "Music"): remote for MediaTask (`audio_cmd_cur`, `audio_play_from`), state from
  `pstr_audio` every 250 ms, title from `audio_get_title`, volume via `vol_step` + cmd 0xB + `volume_nv_save`.
* Cover: own ID3v2.2/2.3/2.4 APIC/PIC parser (front cover preferred), `jd_prepare(mode 1)` + `jd_decomp(scale>=1)`,
  nearest-neighbour into a 64x64 byte-swapped RGB565 `lv_img_dsc_t` (CF 4) on the FreeRTOS heap; skipped below
  40 KiB free heap. LVGL here has no image cache (`_lv_img_cache_open` 0xD6FC10 re-opens every time), so the
  buffer is reused per track and freed in close().
* Emulated (Unicorn, real firmware decoder + device build, FatFs/heap stubbed): baseline JPEG cover in ID3v2.3/2.4
  decodes correctly; progressive JPEG gives a blurry DC-only image (vendor partial SOF2 support); PNG cover and
  no tag return false. Not yet run on the device: heap during playback, decode time, colour order on the LCD.

## Device result 1 (2026-10-30) and the task watchdog
First device build (DB lookups + decode in the view task): art showed once, then **freeze followed by a reset**.
Cause: the firmware has a **task watchdog** (refresh 0xD664CC: up to 8 registered tasks must each check in, or
`/dev/wdog` is not written; register 0xD66484-ish table at 0x81CD88). Blocking ViewTask on the DB mutex, FatFs and
the JPEG decode while MediaTask streams from the same card starves its check-in -> reset. The stock Pictures
viewer decodes in its own task for this reason. Fix: `music.c` runs path/title/cover in a worker
(`os_task_create` 0xD1AE94, prio 1, stack 0x600 words; `os_task_delete` 0xD1AF50 waits for the function to
return, so the view task only deletes a worker whose done flag is set, or after setting abort in close()).
Also: `pstr_audio.count` (+0x24) is 0 after boot until the stock music page picks a playlist (0xD226EC), so it
can't gate the controls; prev/next only need media_status play/pause.
Rule for every app: **no blocking FatFs/DB work in ViewTask** (the Files app freeze is probably the same issue).
