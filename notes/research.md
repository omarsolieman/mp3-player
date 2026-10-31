# YP3 firmware 2.0.40: services an app can use (offline RE, 2026-10-29)

Source: `firmware/stock_yp3_2.0.40.bin`, Ghidra copy `scratchpad/ghidra_research` plus raw objdump and byte checks.
Addresses are CPU addresses (flash file offset = addr - 0xC00000). Functions are listed **without** the Thumb bit; call
them with `addr|1`. Callable symbols are in `sdk/syms/research.txt`. Nothing here was tested on hardware.

Task ids (from `task_by_id` 0xD8A8B4): 2 = ViewTask, 3 = PreTask (presenter), 8 = MediaTask, 0xB = TransmitTask
(media replies go here and come back to the presenter). The key manager (`watch_key_*`) runs outside the view task.

Confidence levels: **high** = seen in decompilation and consistent with how the firmware uses it; **medium** = the
mechanism is clear but some part (units, side effects, thread safety) is inferred; **low** = guess.

---------------------------------------------------------------------------------------------------------------------

## 1. Playback control: FOUND (high), getters: FOUND (high), title: PARTLY (medium)

### How the stock music page does it
* View `page_music_play` (page 4) button-matrix taps → `view_send_to_pstr(4, grp 5, ctrl, ev 4)`.
* Presenter `page4_btnm_process` **0xD2CD38** (grp 5, event 4) switches on ctrl:
  * ctrl 0 = prev, ctrl 2 = next: both start a named soft timer (`keyprev`/`keynext`, callbacks 0xD2CAD8 / 0xD2CA3C).
    These send media cmd **4 (previous)** / **5 (next)** if the media status is play/pause; otherwise they only move the
    presenter index.
  * ctrl 1 = play/pause: reads `media_status` (0xD647AC). If idle (0/0x10) it sends cmd **0 (play)**, if playing
    (1/0x11) cmd **2 (pause)**, if paused (2/0x12) cmd **3 (resume)**. All through `audio_cmd_cur(cmd)` 0xD220E0.
  * ctrl 3/7 = speed +/-, then `audio_send_speed` 0xD22110 (cmd 7). ctrl 4 = A-B (cmd 9), ctrl 5 = loop mode,
    ctrl 6 = favourite. Events 5/6/8 on ctrl 0/2 = long press: seek ±5 s / fast-forward (cmd 10).
  * Back (grp 1, ev 0x15) stops the "keyprev/keynext" timers and goes back; audio keeps playing.

### The media command channel (what an app should call)
`void audio_send_media_cmd(const uint8_t req[16], uint8_t cmd)` **0xD22048** (high). It builds a 0x20-byte message
{u16 0x080B, u8 7, u16 0, payload at +8} and puts it on MediaTask's queue (`task_by_id(8)+0x28`, rtos send 0x816C1E,
wait forever). It touches no presenter state and queues are thread-safe, so **it can be called from the view task**.

Payload as MediaTask sees it (msg+8): `[0]=cmd, [1]=req[0], [5..8]=req[4..7], [9..12]=req[8..11], [13..16]=req[12..15]`.
For the music commands req is `{u8 playlist, pad[3], u32 index, u32 time_or_param, u32 param}`.

Media command numbers (MediaTask `_media_*_process` switch, 0xD62894 play state / 0xD60DFC idle, matching the log
strings "-play", "-stop", ... at 0xCD0728):

| cmd | meaning | notes |
|---|---|---|
| 0 | play | req = {playlist, index, resume_sec}. Path comes from the media DB (0xD60334). |
| 1 | stop | sent when leaving music / before alarm |
| 2 | pause | |
| 3 | resume | |
| 4 | previous | media picks the index itself (loop mode aware) |
| 5 | next | |
| 6 | timer report | internal (1 s position tick) |
| 7 | speed | param = speed step (-9..9) |
| 8 | EQ mode | param = 0 none, 1 pop, 2 rock, 3 jazz, 4 classical, 5 dance, 6 country (string at 0xC4AAE8) |
| 9 | A-B seek | |
| 10 | forward / rewind | param 1 = start, 0 = stop |
| 0xB | volume | re-reads the volume through the registered getter (see below) and applies it |
| 0xC.. | BT open/close, HFP | |
| 0x1D | "alarm play" family | req[0] = sub: 1 dict PCM, **2 alarm tone (TONE partition)**, 3 FM, 4 stop |

Easy wrappers that already exist:
* `audio_cmd_cur(cmd)` **0xD220E0** (high): fills req from the presenter audio state (playlist, index, time) and sends.
  `audio_cmd_cur(2)` = pause, `(3)` = resume, `(4)` = prev, `(5)` = next, `(1)` = stop.
* `audio_play_from(sec)` **0xD24C0C** (high): cmd 0 with the current playlist/index, starting at `sec`.
* `audio_send_empty_cmd(cmd)` 0xD220B0 (high): cmd with an all-zero req.

**Do not** try `view_send_to_pstr(4, 5, ctrl, 4)` from an app page: the presenter routes view events by its *current*
page (`pstr_ctx+0xC`, see 0xD32A7C case 6), so the event would go to the hooked page's handler (alarm menu) instead.

Caveats: play/next only make sense when a playlist exists (music DB built, card present). The presenter state 0x81BAC8
is restored from NV "music" at boot, so `audio_play_from(0)` resumes the last song. Next/prev from idle (status 0) are
ignored by MediaTask (only the presenter's index would move, and that only happens in the page-4 code, not here).

### Getters (all plain loads; safe from any task)
* `media_status()` **0xD647AC** → u8 at 0x81CBB0: 0 idle, 1 speaker play, 2 speaker pause, 0x10 BT ready,
  0x11 BT play, 0x12 BT pause, 0x21/0x22 record, 0x31/0x32 phone/record play, 0x50 alarm/tone/dict play
  (mask `& 0xEF` to ignore the BT bit, like the firmware does).
* Media context **0x81CBB0** (data): +0 status, +4 player ("crab") handle, +0x10 playlist type, +0x14 track count,
  +0x18 current index.
* Presenter audio state **0x81BAC8** (`pstr_audio`, data):
  +0 u8 playlist type (0 all, 1 artist, 2 album, 3 favourites, 4 records, 5 folder), +1 loop-mode bits (low 2),
  **+4 u32 current position (s)**, **+8 u32 duration (s)**, +0xC i32 speed, +0x14 u8 favourite, +0x16 u8 A-B state,
  **+0x20 u32 index**, +0x24 u32 track count.
  The presenter's generic media-reply handler (0xD32C10..0xD32C46, inside 0xD32A7C) updates +4/+8/+0x20 on every
  timer report and next/prev **regardless of the current page**, so these stay live while an app page is shown.
  Getter functions: position 0xD225E8, index 0xD2257C, playlist 0xD22634, count 0xD22628, A-B 0xD2261C.
* Play state for a UI: `(media_status() & 0xEF) == 1` → playing (that is what `page4_set_view_play_icon` 0xD2C62C uses).
* **Title**: `int audio_get_title(playlist, index, char *buf /*>=0xFF*/, int n=1)` **0xD222E0** returns 1 on success
  (used by `page4_set_view_song_name` 0xD2C48C). Path: `audio_get_path(playlist, index, buf)` 0xD22444. Both query the
  media database directly in the calling task. The firmware only calls them from the presenter; calling from the view
  task is probably fine while no DB scan runs, but it is **not verified thread-safe** (medium). Alternative: register a
  media callback (below) and read the title from the presenter side.
* Media callback: `pstr_register_media_cb(fn)` 0xD326F8 stores a pointer at **0x81CA20**; the presenter calls
  `fn(msg+8)` for each media reply (cmd byte, status, index, total, time…). Pages replace it on entry; 0xD32714 clears
  it. An app could install its own (runs in PreTask: no LVGL) and must restore the old value.

### Volume
* Volumes live in the system context **0x81BA80** (data): +0x28 output type, **+0x2C speaker/headphone volume**,
  +0x30 Bluetooth volume, +0x38 phone volume (all u32, 0..100, step 5; defaults 100/90/60/60).
* `int vol_step(int key)` **0xD1F598** (high): key 0x20 = +5, 0x36 = -5 on the volume that matches the current output
  (speaker / BT / phone), returns the new value. It does not apply it.
* Apply: MediaTask cmd 0xB reads the volume through the getter **0xD21DC4** (registered at 0x81CBA0; returns
  `volume | type<<16`) and calls the player. So: `vol_step(0x20); audio_send_empty_cmd(0xB);` or write +0x2C then send 0xB.
  Handled in play, pause, idle and alarm states (0xD62894 case 0xB, 0xD61508, 0xD60DFC, 0xD6392C).
* Persist: `volume_nv_save()` **0xD21B98** writes NV "audio_volume" (4 × u32); `volume_nv_read()` 0xD21C08.
* The stock Vol± keys instead do `vol_step` + `send_task_msg(8, {0, status, type, vol})` (0xD1F838), and the presenter
  shows the volume bar overlay (`pstr_key_set_view_volume` 0xD241D4, view page 0x49). An app that wants that overlay can
  inject the key instead (section 7).

## 2. Simple sound output: PARTLY (tone: high; raw PCM: medium; no beep/key-click found)

* **No beep/key-click/tone generator** exists: no such strings, no buzzer device. Keys make no sound.
* **TONE partition (file 0x1C0000, len 0x2038)**: directory of `{u32 size, char name[]\0}` entries ended by a u32 0,
  data blobs start at partition+0x400 and are concatenated. It holds one entry: `alarm1.mp3`, 0x1C38 bytes
  (ID3 title "Standard (Ring Tone)"). Read by `tone_lookup(?, index, &off, &len)` **0xD8B38C** (looks up partition
  "TONE" through 0x805428 and walks the directory by index) via the tone stream object `tone_stream_new` 0xD8B45C
  (read method 0xD8B424, open 0xD8B3F0). The player engine uses it when its URL is NULL (0xD86D88: "-start play tone").
* **Play the tone (high)**: `req = {2,0,0,0, idx=0, tone_index (u32 at req+8), 0}`; `audio_send_media_cmd(req, 0x1D)`.
  This is exactly `pstr_enter_page33` (alarm ringing, 0xD2A5E0): it first sends cmd 1 (stop) via `audio_cmd_cur(1)`,
  then `{2,…}` cmd 0x1D. MediaTask idle state creates a type-4 player (MP3 from TONE, volume 100) and sets status 0x50.
  **Stop**: `audio_alarm_stop()` **0xD2A4EC** (cmd 0x1D sub 4). Only index 0 exists; whether it loops until stopped is
  not verified (the alarm page always stops it explicitly). To ship other sounds you would have to rewrite the TONE
  partition (keep the format, recompute the partition CRC at 0xD000 table) – flash patch, not runtime.
* **Raw PCM to the speaker (medium, best option for a metronome)**: the audio driver is a normal device:
  `h = dev_open("/dev/audio0", 0, &cfg)` 0xD830C8, `dev_write(h, buf, frames, 0)` 0xD83182 (blocking, count in
  *frames*), `dev_close(&h)` 0xD83138. `cfg` = `{u32 channels, u32 bytes_per_sample, u32 rate, u32 period_frames,
  u32 periods (2), u32 0, u32 0, u32 0, void *cb, void *user}` (0x28 bytes). The firmware's own self-test
  `audio_loopback_test` **0xD1CDAC** uses ch 2, 2 bytes, 16000 Hz, 128-frame periods: records 32 KB from
  `/dev/audio1` then plays it to `/dev/audio0`. The media player's PCM sink 0xD881C4 opens it the same way.
  Caveats: `dev_open` returns the existing handle if the device is already open (flag bit at node-4), so only use it while
  `media_status()==0`; the speaker amplifier may need `pa_set(1)` **0xD64800** (sends PA on/off 0x55/0xAA, medium);
  blocking writes must run outside the view task (or write small chunks from an lv_timer). Not tried.
* Dict "PCM" playback (cmd 0x1D sub 1, 11025 Hz, used by the dictionary page, 0xD2EE30): a pipeline "nullpcm → spkr"
  with two parameters taken from 0x81BC54. What those parameters are (buffer/offset) was **not resolved** (low).

## 3. Real-time clock: FOUND (high)

* Struct `rtc_time_t` (10 bytes): `+0 u16 year (2-digit, 26 = 2026)`, `+2 u8 month (1-12)`, `+3 u8 day`,
  `+4 u16 weekday`, `+6 u8 hour`, `+7 u8 minute`, `+8 u8 second`. Proven by the set-date/time presenters
  (0xD2DA0C writes +0/+2/+3, 0xD2DC3C writes +6/+7/+8), the log format "20%02d-%02d-%02d week %d", and
  `get_fattime` 0xD5E00C (`(year+20)<<25`).
* **Getter (use this)**: `void clock_get(rtc_time_t *out)` **0xD5DFF8**: copies the RAM clock cache at **0x8234B6**.
  No locking, no device access; already used by the view (status bar `view_icon_create` 0xD47554), so view-safe.
  The cache is ticked every second in software (0xD5E0C8) and re-read from `/dev/rtc` every minute (0xD5DDBC).
* **Setter**: `void rtc_set(rtc_time_t t)` **0xD5E048**, struct passed **by value in r0,r1,r2**
  (`rtc_set(w0, w1, (u16)w2)`). It writes `/dev/rtc` (handle at 0x81CB60) and refreshes the cache. The settings pages
  call it from the presenter; calling from the view is a device write plus a cache refresh (medium).
* Presenter init (0xD32878) sets 2022-09-01 08:00 when the year reads 0.
* RTC alarms: `app_register_alarm0/1` strings (0xCCF328) and the debug shell `alarm0/alarm1 add` – not traced.

## 4. Brightness, backlight, screen-off timer, battery: FOUND (high / medium)

* **Brightness**: stored at `pstr_ctx+2` (0x82393B, 10..100 %). Getter `pstr_get_bright()` **0xD32534**.
  Setter `pstr_set_bright(pct)` **0xD324FC** (10..100): stores it, applies it, and writes NV "bright" (id 4).
  To change the panel without saving: `backlight_set(pct)` **0xD5FF98** → PWM ch3 ioctl (48 kHz, duty pct*480).
  `backlight_set(0)` should turn the light off (not tried).
* **Screen-off (backlight) timer**: settings in `pstr_ctx+3` (enable) / `+4` (seconds, 10..100), NV "offscr" (id 5).
  `backlight_timer_cfg(enable, seconds)` **0xD1FB08** (medium) (re)arms the named soft timer `"backlight"`
  (period seconds*10 ticks, plus the screen-clock delay if enabled). When it fires (0xD21980) the screen turns off unless
  the current page is "busy" (alarm ringing 0x21, FM 0x1A, ebook autoplay 0xD, playing video 0x14) – an app page on 0x1E
  is not in that list.
  **Keep the screen on from an app**: call `stimer_start("backlight")` (0xD65810, name pointer 0xC4B47C) from an
  lv_timer more often than the timeout, or `backlight_timer_cfg(0,0)` and restore with the pstr_ctx values on exit.
  Named soft timers: `stimer_set(name, cb, period)` 0xD65708, `stimer_start(name)` 0xD65810 (restart),
  `stimer_del(name)` 0xD65768, `stimer_state(name)` 0xD658C8; 15 slots, unsynchronised (benign for restart).
* **Battery**: `bat_percent()` **0xD655C8** → u8 at 0x8234C5 (0-100; the status bar paints red below 11 and animates
  when charging below 97). Struct 0x8234C2: +3 percent, +6 u16 voltage (saved as NV "voltage"). `usb_status()`
  **0xD663B0** → u8 at 0x81CD78: 0/1 = no USB, 2-5 = USB/charging states (5 = charge-only screen). View-safe loads.

## 5. Settings storage (PSMP, file 0x1FC000, 16 KiB): FOUND (high), app use PARTLY (medium risk)

### Record format (append-only log, verified by parsing the image)
```
+0  55 AA          magic (code checks u16 0xAA55)
+2  u8  status     0xFF = live, 0xFE = superseded (a 1-byte program clears bit 0 when a newer copy is written)
+3  u32 checksum   running checksum over the data (0xD8CA20), exact algorithm not identified (not plain CRC32)
+7  u16 value_len
+9  u16 key_slot   small integer per distinct name (bitmap of 0x41 bytes => < 520 keys)
+11 u8  name_len
+12 name (no NUL), then value
```
Records run across the four 4 KiB sectors. The stock image holds 360 records, 15 live (bt_addr, device_id,
freq_drift, bt_name, language, fm, btlinknum, btlinkinfo, btrlk, profile, bt_info, record, music, audio_volume,
voltage); ~0x2D71 bytes used. When full, a journaled compaction (0xD8C06C; 12-byte footer at the end of the partition,
steps reported through a callback) copies the live records and erases.

### API
* Generic, by name: `int psm_get(const char *name, void *buf, unsigned len)` **0xD8B114** → >0 bytes read, <0 error
  (-0x17 bad args, -0x1D too small). `int psm_set(const char *name, const void *buf, unsigned len)` **0xD8B128** → 0
  ok; len must be < 0xFFFF and < half the store's sector/partition size (ctx+0x3C>>1). Both take the store's RW lock
  (0xD1AE6C / 0xD1ADF2), so they are task-safe. Writes are copied and handed to a "psm save" task
  (0xD8B970 / "call save task"), i.e. asynchronous.
* Typed wrappers by id (used everywhere): `int nv_item_read(id, nv_req_t *r)` **0xD64B58** (0 = ok) with
  `nv_req_t {u32 0; union {u32 value; void *buf}; u32 len}` – scalar ids return the value inline at +4, blob ids fill
  `buf`; `int nv_item_write(id, 0, value_or_ptr, len)` **0xD649B0** (scalar ids ignore len).
  Ids: 1 batlevel, 2 usb_status, 3 language, 4 bright, 5 offscr, 6 scr_clock, 7 idleshut, 8 voltage, 9 profile,
  0xA record, 0xB music, 0xC bt_info, 0xD alarm, 0xE btrlk, 0xF authorization_code, 0x10 authorization_code_length,
  0x11 ebook, 0x12 freq_drift, 0x13 bt_name, 0x14 bt_addr, 0x15 pass, 0x16 fm, 0x17 restore_factory,
  0x18 audio_volume, 0x19 speaker_ctr.

### Can an app store high scores there?
Yes, technically: `psm_set("hiscore", buf, 32)` with a **new name** creates a new key; nothing enumerates or rejects
unknown names. Risk assessment: **medium**.
* Each save appends ~12+name+len bytes; compaction is designed to be power-safe, but a bug or brown-out during
  compaction could damage *all* settings, including `bt_addr`, `device_id` and the `authorization_code` that the
  firmware checks against `bt_addr` (0xD8B1F4). Losing those could break Bluetooth pairing or the licence check.
* Keep blobs tiny (< 64 bytes), write rarely (on exit, only if changed), never reuse a stock name, and never write
  while the battery is low. Prefer a file on the SD card (FatFs is available) for anything frequent or large.
* "restore_factory" behaviour on unknown keys was not checked.

## 6. Bluetooth data: NOT FOUND (no SPP, no BLE)

The stack ("spark_bt", 0xD08000-0xD0E000 strings) is Bluetooth Classic only: HCI, L2CAP (`spark_bt_l2cap_entry`),
SDP (server + client, UUID16/32/128 parsing), RFCOMM (`spark_bt_rfcomm_entry`, full DLCI state machine),
**A2DP source** (player streams to headphones/speakers), **AVRCP target** (headphones' buttons control the player:
"-avrcp btn"), **HFP hands-free** (AT subset: +CIND, +CIEV, +CMER, +CHUP, +CHLD; phone calls via SCO, mSBC/CVSD).
* No strings or code for SPP (UUID 0x1101), GATT/ATT/SMP, LE advertising or any other data profile were found
  (0 hits for gatt/att_/smp_/hci_le/advertis).
* RFCOMM is generic underneath (HFP registers an RFCOMM service + SDP record: "hands-free add rfcomm service",
  "add sdp service record"), so an SPP server is *possible*: register an SDP record for UUID 0x1101 with an RFCOMM
  channel and an RFCOMM service callback, then send UIH frames. That needs reversing the internal service-registration
  ABI (layer ids, callback structs) of spark_bt – estimated several days, plus the phone side (Android SPP app; iOS does
  not allow SPP). BLE is out: whether the radio even supports LE is unknown and there is no LE host code.
* The only data path to a phone today is HFP (AT indicators, call state) – not usable for messages.

## 7. Hardware keys: FOUND (medium)

* Physical keys are read by the key manager `key_manager_process(u32 key|event<<16)` **0xD1FC14** (state machine on
  `sys_ctx+0`: work / backlight-off / pv-sync / sleep-wait / sleep / wake-up / power-off). Key ids: **0x20 Vol+,
  0x36 Vol-, 0x37 on/off (power short), 0x47 power**; synthetic ids 0x80 (activity/wake), 0x82 (RTC alarm),
  0x83 (USB). Events seen in the Vol± branch (0xD20B4A): 0x10 press (log only), 0x30 short release (step volume),
  0x40 long start, 0x60 long-press repeat (step volume); the other values (long release) were not pinned down.
  Which of 0x37/0x47 is the "onoff" key and which the "power" key was not resolved.
* Keys are **not delivered to pages**. The key manager handles them globally: power → backlight off/on or power off;
  Vol± → `vol_step` and a type-3 message to the presenter, which applies the volume (MediaTask 0xB) and shows the volume
  bar overlay. Touch goes through LVGL only. No LVGL keypad/encoder input device was found.
* **Volume-key hook (high)**: before the normal handling, 0xD1FC78 calls `(*(fn*)0x81BAC4)(key, event)` for keys 0x20
  and 0x36. Set with `vol_key_hook_set(fn)` **0xD21B8C**. The stock hook is **0xD315E0** (restarts the screen-clock timer
  on press). An app can install `void hook(u8 key, u8 event)` to use Vol± as game buttons. Notes: it runs in the key
  manager's task (no LVGL there; set a flag and poll it from an lv_timer), it cannot suppress the volume change (restore
  the volume afterwards if needed), and it must chain to / restore 0xD315E1 on exit.
* Inject a key: `key_inject(key, event)` **0xD21B74** calls the key manager synchronously in the caller's task (the
  presenter does this for 0x80/0x82/0x83). E.g. `key_inject(0x20, 0x30)` = Vol+ short release (volume +5 with overlay).
  Medium: not reentrancy-safe against the real key task.

---------------------------------------------------------------------------------------------------------------------

## Things that are deliberately not in research.txt
* Volume-key/presenter internals beyond what is listed, the alarm scheduling (`app_register_alarm1`), the debug UART
  shell (commands `audio`, `alarm0/1`, `rfcomm`, `l2cap`, `transmit` at 0xC4A1B2..), the PSM compaction internals.
* 0xD60D94 (`media_reply`) sends to TransmitTask; apps should not need it.
