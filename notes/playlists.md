# Custom multi-playlist support: RE findings (offline, fw 2.0.40, not tested on hardware)
Addresses are CPU addresses (file offset + 0xC00000), functions listed WITHOUT the Thumb bit.

## 1. Track end / next / prev (all in MediaTask, id 8, 0xD62894 = play-state handler)
| Item | Evidence | Conf |
|---|---|---|
| Natural end | player event callback FUN_00D600E8 (passed to the player open at D601F8, event 0x201) calls `FUN_00D6007C()` = post cmd **5** to MediaTask queue (`D60D2C`, `task_by_id(8)+0x28`). So end-of-track == a "next" cmd. | high |
| Index choice | `D62894` case 5 (next) / case 4 (prev): `mode = D602F4()` -> `(*(*0x81CBA4))(3)`; `switch(mode & 0x3F)`. State is media_ctx 0x81CBB0: +0x10 type, +0x14 count, +0x18 index. | high |
| Next, mode 0 loop all | `idx+1 < count ? idx+1 : 0` | high |
| mode 1 shuffle | `ctx.idx = D60610(idx,count)` = LCG `D6596C` (x*A+A) mod count, retry while == idx (no seed visible) | high |
| mode 2 single | natural end: index unchanged (replays). Manual next only advances if flag `(mode&0xC0)==0x80`; the presenter (keynext D2CA3C) sets `pstr_audio[1] |= 0x80` (prev: 0x40) | high |
| mode 3 sequential | natural end at last track: idx=0 and `D62844()` (stop msg, `0x5A` path); otherwise idx+1. Manual (0x80) wraps | high |
| Then | `D60334(type, ctx.idx, buf)` fetches the path from the DB (BL at 0xD62AC2 prev, ~0xD62C3E next); `D601F8(path,3)` opens it; on open failure it re-posts cmd 5 (`D6007C`) up to count times (ctx+0x28) | high |
| Replies | `D60D94` -> TransmitTask (id 0xB) -> presenter updates pstr_audio +0x20 etc. | high |

**Narrowest hook, no flash patch needed:** the loop-mode/selection getter is a RAM function pointer **0x81CBA4** (registered at boot by `D21E20`, default `D22B31`; arg 3 = loop bits (pstr+1), 4 = artist idx (pstr+0x38), 5 = album idx (pstr+0x44), 8 = folder ctx 0x81BB14, 6/7 = pstr+0x18/+0x1C; others return -1). It is called in **MediaTask context** right before the index math, for arg 3 from `D602F4` at 0xD62A9C (prev) and the matching BL in case 5 (next); also `D61508/D6219C/D631A8` (BT/other states).
Install a wrapper `uint wrap(uint a)`: for a!=3 call the original. For a==3 and an active custom playlist: determine direction from the saved LR of D602F4 (naked asm: `*(sp+4)` -> 0xD62AA1 = prev, ~0xD62C05 = next), set `ctx=*(u32*)0x81CBB0; ctx[0x18/4]` so the firmware's own arithmetic lands on the wanted index, and return 0 (loop all):
* next, want W: set ctx.idx = W-1 (if W==0 set count-1). prev, want W: set ctx.idx = W+1 (if W+1==count set 0).
* Return the original value when no custom list is active. It must return u8 loop bits (low 2) | 0x40/0x80 flags.
* Alternative if a direction check is unwanted: patch the single BL to `D602F4` at each site (needs flash patch). Not recommended.
Natural end and keys both pass here, so one hook handles both. Reply to the UI carries ctx.idx, so the player UI shows the right index. Wrapper must be tiny and lock-free (MediaTask), read its next-index from a plain RAM variable the app updates. Confidence: medium-high (logic read from decompile; the stack-LR trick is untested).
Fallback with zero hooks: register `pstr_register_media_cb` (0x81CA20), on a reply with the new index send cmd 0 {0, wanted, 0} (audible gap, race).

## 2. Favourites (db_like.db, six lists, only list 0 is used)
* File `0:\DBROOT\db_like.db`: **6 lists x 0x400 slots x 0x1FE bytes** (path[0xFF] + name[0xFF]); counts in dbctx (`*0x81D864`) +0x30..+0x44 (list n at +0x30+4n; getter `D8D534(kind=n+1)`).
* API (all take the DB mutex): count `D8D534(k)`; paths `D8D568(k, first, buf[0x1FE*n], n)` (n<=0x400, first<=5000); names `D8D5BC(k, first, buf[0xFF*n], n)`; membership `D8D610(path, u32 *mask)` -> bit n set if in list n (this is `pstr_audio+0x14` = favourite flag, bit 0); modify **`D8D660(path, op)`**: op>0 adds to list op-1, op<0 removes from list (-op)-1, range -6..6 (`D913D4` -> `D90F58` add / `D90FF4` remove). Toggle UI code: `D227F8` (path from `D22444(type,idx)`, `op = fav ? -1 : +1`, then if type 3 refreshes count/index). 
* Type 3 = **kind 1 hard-coded**: `D8D534(1)` in D221CC, D22250, D22CA4, D60334, D62894 (case 4/5), D631A8, D5E810, D227F8; `D8D568(1,..)` in D60334/D22444.
  Lists 1..5 exist on flash but nothing in the UI selects them, so a custom playlist set could use kinds 2..6 for storage with our own add/remove (`D8D660(path, 2..6)`), cap 1024 tracks each (5 x 1024). Playing them still needs the index hook or type 3 patched.
* "Add to Playlist"/"Remove from Playlist" strings (0xC59A46/56) are only data-table references (no code xref). Not needed.
* Cleared (counts zeroed) when the card identity changes (see 5). Conf: high (add/remove/test), medium (is list 2..6 untouched by sorting code).

## 3. Artists / albums / folders (selection state is in pstr_audio; MediaTask reads it through getter 0x81CBA4)
| Thing | Functions | Notes |
|---|---|---|
| artist count / album count | `D8CBE4()` (dbctx+0x18) / `D8CC0C()` (dbctx+0x1C) | -1 if DB not open |
| artist entry i -> 16-byte key | `D8CD00(i, buf16, 1)` (wrapper `D2213C`) | 1 ok; i<=5000 |
| album entry i -> 16-byte key | `D8CCBC(i, buf16, 1)` (wrapper `D2214C`) | |
| tracks of artist / album | count `D8CD74(key)` / `D8CD44(key)`; record j `D8CE94(key, j, buf0x21E, 1)` / `D8CE44(key, j, buf, 1)` | record = same 0x21E layout; path at +0 |
| select | write artist index to **pstr_audio+0x38**, album index to **+0x44**, then `D226EC(type 1/2)` (sets type, zeroes +0x20, refreshes +0x24 count via D221CC). Play: `audio_send_media_cmd({type,0,0,..}, 0)` (cmd 0) | high; resume path D22CA4 re-resolves artist/album by name from NV |
| folders (type 5) | context = path string at **0x81BB14** (pstr_audio+0x4C). `D8D3C8(0x81BB14)` count; `D8D3F8(0x81BB14, i, buf0x204, 1)` entry i (db_fpl.db, 0x204-byte records, record 0 is a header; generated by `D8FA30`/`D900EC` if the stored header path differs). Browsing dirs: `D8D324(handle)` (`pstr_db_enter_dir_cb` D23E78; state at 0x81BCB8). Play folder item: `D23FE4(i)` (strcpy dir, type=5, then `D220E0(0)`) | medium |
| Getter used by MediaTask for type 1/2/5 | `D60334` cases 1,2,5 call getter(4)/(5)/(8) | high |
So an app can: list artists via D8CBE4/D8CD00 (name is in the 16-byte key; also records +0x1FE/+0x20E of db_audio rows hold album/artist strings), set +0x38/+0x44, call `D226EC`, `audio_play`. Type switch from an app page is not exercised by firmware; set via D226EC only.

## 4. Path -> index in playlist 0
* `D8CC34(first, buf, n)` -> n records of **0x21E** bytes from `0:\DBROOT\db_audio.db` at offset `idx*0x21E` (opens, seeks, reads, closes per call; limits first<=5000, n<=5000). Names only: `D8CC78` (0xFF each, from +0xFF). Count `D8CBBC()`.
* Cheapest: keep `{path, last known index}` in the playlist; verify with ONE read `D8CC34(idx,buf,1)` + `strcmp(buf,path)`. On mismatch scan in chunks of 6-16 records (the firmware's own debug loop at D5E810 reads 6, 0x1.3 KB); costs one file open per chunk, so use the biggest buffer you can afford (16 x 0x21E = 8.6 KB from os_malloc).  Cache full path list -> index in RAM once per DB version (cheap check: `D8CBBC()` count + nothing else; no mtime exposed).
* DB order = order of the directory walk performed by the DB server (FatFs directory order, not alphabetical; `db_sort.db` exists but the type-0 reader indexes db_audio directly). Not byte-verified. Treat the order as unstable: stable across boots, **not** across rebuilds.

## 5. DB rebuild
* DB server task (`D5E810`, command strings; `D8CA44` open/init). Per-DB dirty bits via `D8CAF8(mask)`: 1 audio, 8 video, 0x10 image, 0x20 ebook, 0x40 wave, 0x80 folder, 0x100 like, 0x200 tag (names from "-xxx dirty:" log). `D5E618()` = audio dirty (0x181 = audio+folder+like).
* Rebuild is **lazy, at Music entry**: `D24458` (music menu) -> if `D5E618() > 0` shows "updating" and starts the scan `D5E4CC(mask)`; else `D22688` loads the list. Setters: USB mass-storage/PC writes (usb_in events), card change, UI file delete (`pstr_db_delete_cb`), shell cmd `db_is_dirty`. Medium.
* On open (`D8DCB4`): header/version word 0x0100020E mismatch -> recreate missing db files (`D8D880`); card identity (`D921E8` = sectors<<9 + size) mismatch -> counts +0x14..+0x2C and the six like counts +0x30..+0x47 zeroed, db_folder0-7 and db_fpl deleted. So favourites vanish on a different/reformatted card.
* Conclusion: **indices into db_audio are not stable**. Custom playlists must store **paths** (store as `0:/dir/file.mp3`, same form as DB rows; paths are copied with 0xFF cap) and re-resolve to indices after any rebuild (detect via count change or failed strcmp).

## Recommended design
1. Storage: our own file (e.g. `0:/PLAYLISTS/NAME.m3u`-like, UTF-8 paths) or PSM key for tiny lists; never rely on db_like (6x1024 cap, wiped on card change).
2. Playback: type 0 + `audio_send_media_cmd` cmd 0 with the resolved index of the first song; keep a RAM array of resolved indices for the active playlist.
3. Next/prev/end: wrapper on the 0x81CBA4 getter (section 1) returning the next array entry; honour pstr_audio[1] loop bits in the wrapper (single: replay; shuffle: our own PRNG; sequential: stop after last via normal path by returning want = idx so D62844 is not needed, or call `audio_cmd_cur(1)`).
4. Restore the original pointer 0x81CBA4 (`D22B31`) on exit.
5. Browsing/starting artist/album/folder lists: section 3 calls from the ViewTask (mutexed, blocks while a scan runs).

## Implemented (2026-10-30): sdk/apps/home/pl_store.c, music_queue.c, music_lib.inc
* Correction: the media state is the struct AT 0x81CBB0 (MediaTask loads it as a literal into r5), not a pointer
  stored there: count 0x81CBC4, index 0x81CBC8, type 0x81CBC0.
* Playlists: .m3u files in 0:/PLAYLIST (lines "../MUSIC/x.mp3"; also reads "/x", "0:\x", relative). Host test
  sdk/apps/home/host/test_pl.c. f_unlink 0xD96DC2 / f_rename 0xD96ECC identified (FatFs order around f_mkdir).
* Playback: the worker resolves paths to db_audio indexes (hash + compare, one pass over the DB), pq_start() fills
  the queue, cmd 0 plays the first. Hook = a 20-byte Thumb stub in a FreeRTOS-heap block (ldr r1,=block; mov r2,sp;
  ldr r3,=pq_hook; bx r3) installed in 0x81CBA4; pq_hook steers next/prev/end by [sp+4] (0xD62C05 / 0xD62AA1) and
  deactivates when the playing index is not the queue's. Emulated with the firmware's own D602F4 + index code:
  next 7->30->2->7, prev wraps, "played elsewhere" falls back to the stock order. Not yet run on the device.
* Favorites: db_like kind 1 (count/names/test/modify), played natively as type 3.

## Batch add (design 11-13, built 2026-10-30)
* Song list select mode: right-column tick button (or hold a row = add just that song). Ticks are list indexes
  (`music.sel[]`, max 99) of list `sel_pl`; paths are looked up only when adding.
* OP_ADD_MANY (worker, `lib_add_many`): the target playlist is read once as path hashes by `pl_hashes` (streams
  the file through 512 bytes, `pl_scan_*`), then each new song is one `pl_append`. No whole-file buffer: it runs
  while music plays, when the heap is tight (~60 KiB free). Favorites: `db_like_test` / `db_like_modify`.
* Playlist screen "+" opens the picker (13): all songs (playlist 0), songs already in the list ticked grey
  (OP_PICK_LOAD loads the hashes; JOB_LIST marks rows in `list_in`).
* Fixed on the way: every job used to clear `job.path_ok`, so the + (Add sheet) did nothing after the song
  list had loaded a page.

## Crash log (sysx.c)
* 0:/MUSIC.LOG gets Music events (screens, skips, pause, track changes, batch adds, a 10 s "alive" line), at
  most every 2 s, plus LVGL errors at once. 0:/MUSIC.RUN exists while Music is open; found at the next open =
  "!!! CRASH" line. Full log (256 KiB) -> MUSIC.OLD. Emulated with a fake card (scratchpad sysx_emu3.py).

## Investigation 2026-10-31: playlist order breaks, crash on Bluetooth pause (fix built, sha 76a0ecbc)
* MediaTask calls D602F4 (loop-mode getter, our hook) from FOUR state handlers, each with a prev and a next
  site, same arithmetic on 0x81CBB0 (+0x14 count, +0x18 index):
  prev 0xD61702 / next 0xD61832 · prev 0xD62374 / next 0xD624A0 · prev 0xD62A9C / next 0xD62C00 (the only pair
  music_queue.c knows) · prev 0xD63372 / next 0xD63500. Return addresses = site + 5. 0xD1C6AE / 0xD1C6CC (key
  handler) only test for loop-one. Evidence: MUSIC.LOG, Russian playlist (DB 0,2,4,...) went 0 -> 1 on a
  natural track end after a Bluetooth pause/resume (that resume passes through state 0).
* Bluetooth: heap while playing ~46 KiB (wired ~63 KiB, idle ~160-175 KiB; BT takes ~100 KiB). Both BT
  crashes came 1-17 s after a track change, i.e. while our worker (JOB_INFO: ID3, JPEG, .lrc) allocates on the
  heap as MediaTask/BT re-allocate their decoder buffers (a resume on BT goes stop -> play: heap 142 KiB free in
  state 0, then 46 KiB). No LVGL error was logged. Likely heap exhaustion/fragmentation (os_malloc failure
  prints "[oal_mem]" on the UART only); not proven. The cover art of the track (300x300 baseline JPEG) is normal.
* The Music tick (and its "alive" log lines) stops while the screen is off.
* Fix: music_queue.c knows all eight return addresses (emulated: next/prev order, both wraps and "played
  elsewhere" in all four handlers, scratchpad queue_emu4.py). The worker reads a new track 2 s after it starts
  (INFO_DELAY_MS), decodes the cover only with >= 56 KiB heap free (tags always) and gives the 10 KiB cover buffer
  back when the heap is low; extra LVGL pool 12 -> 8 KiB; "loader start/done" lines in MUSIC.LOG.
* 2026-10-31, Library button crash on Bluetooth: the worker's playlist code took 16 KiB per playlist (pl_count,
  pl_has, lib_rows), 32 KiB to remove a song and ~23 KiB to resolve one for playing, on a ~46 KiB heap. All of
  it now streams the .m3u through 512 bytes (pl_scan_file; pl_remove writes <name>.tmp and swaps, keeping .bak
  until done; lib_resolve matches by path hash into L->hash, DB read 2 records at a time). Host test with a fake
  FatFs (scratchpad fsplay/): 22 KiB playlist, peak 1.4 KiB (count/has) and 2.5 KiB (remove). Build f800c529.
* Cover art: we already decode with the firmware's own Pictures JPEG decoder (jd_prepare/jd_decomp). On Bluetooth
  it is skipped (heap). Idea, not checked: the firmware has LVGL's file image path (lv_fs_open called from
  0xD6FD14 / 0xD70142); if a drive letter is registered, a pre-decoded 72x72 cover file on the card could be
  drawn without a RAM buffer.

