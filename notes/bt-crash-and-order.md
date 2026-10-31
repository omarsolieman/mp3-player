# Bluetooth pause crash and playlist order (investigation 2026-10-30, read-only, nothing flashed)

Evidence: `MUSIC.LOG` on the card (read-only), db_audio.db, PLAYLIST/*.m3u, decompiler (a copy of the Ghidra
project, since the main one was locked) and a Unicorn harness that runs the firmware's own MediaTask code
(scratchpad `emu/hook_emu.py`). Note: the fork session "Reverse-engineer touchscreen MP3 player firmware (fork)"
reached the same order fix independently and already edited `music_queue.c` / rebuilt `home_fw.bin` at 22:37.
The player is still running the 21:42 build flashed at 21:55 (the old two-site hook).

## MediaTask state map (dispatcher 0xD6392C, status byte 0x81CBB0)
| status | handler | next site (ret) | prev site (ret) |
|---|---|---|---|
| 0 idle | 0xD60DFC | - | - |
| 1 play (speaker) | 0xD62894 | 0xD62C00 (0xD62C05) | 0xD62A9C (0xD62AA1) |
| 2 pause (speaker) | 0xD61508 | 0xD61832 (0xD61837) | 0xD61702 (0xD61707) |
| 0x10 BT ready | 0xD61C2C | - | - |
| 0x11 BT play | 0xD631A8 | 0xD63500 (0xD63505) | 0xD63372 (0xD63377) |
| 0x12 BT pause | 0xD6219C | 0xD624A0 (0xD624A5) | 0xD62374 (0xD62379) |

All four handlers call D602F4 (getter(3) through 0x81CBA4) and then run the same mode-0 arithmetic on
0x81CBB0 +0x14/+0x18 (struct literal checked in each: 0x81CBB0). The other getter users (D602E0 arg 2,
D602B8 args 6/7, D601D0/D601E4 args 0/1, D60334 args 4/5/8) are tail calls with arg != 3, so the hook passes
them through. 0xD1C6AE/0xD1C6CC (AVRCP/key handler) call D602F4 only to test for loop-one.
Speaker pause + resume while a BT headset is connected (0xD61508 case 3, ctx[1]==1) goes stop -> status 0x10
-> cmd 0 to itself -> BT play. That is the "state 2 -> 0 -> 1" (heap 142 KiB, then 46 KiB) in the log.

## Bug 2: playlist order (root cause found, fix emulated)
**Cause A, main cause: the hook only knew the play-state pair.** `pq_hook` recognised only 0xD62AA1/0xD62C05. Next/prev
or a track end in pause, BT play or BT pause got the stock index+1. On the next recognised call
`MEDIA_INDEX != idx[pos]`, so the hook switched itself off **for good**, and from then on the firmware played
DB order. DB order is alphabetical by file name across all folders (russian/01, nvrtawy/01, russian/02, ...),
so the playlist "falls apart" into other folders' songs.
* Log: `state 1 -> 2` then `skip 1 from 8` -> `track 8 -> 9` (Arabic: 8, 11, 13, 16, ...; 9 is nvrtawy/04).
* Log (BT): Russian = DB [0, 2, 4, 7, 12, 15, 18, 23, 26, 48]; natural end in BT play `track 0 -> 1`
  (DB 1 = nvrtawy/01 Zeshan B), twice (sessions at 467 s and 127 s).
* Emulation (firmware code at all 8 sites, queue = Russian):
  old hook: `0->2` (play), then pause-next `2->3`, BT `3->4->5`, and `active=0` from then on.
  four-site hook (current `music_queue.c`): `0->2->4->7->12->15->18`, prev `18->15->12->7->4`, still active.

**Cause B: multi-step skips jump in DB order.** `send_skip` (music.c ~954) sends cmd 0 with
`t = index + n` for batched taps (n != ±1), and while idle it moves `pstr_audio.index` by n. Both are DB indexes,
so the hook then sees a foreign index and switches off. Not in this log (all playlist skips were ±1), but it will
happen with fast double taps.

**Cause C: Favorites shuffle leaves the global mode on Shuffle.** `pl_play` (music_lib.inc ~461) sets
`PSTR_AUDIO->loop = 1` for shuffled Favorites and never restores it. `pq_hook` treats `mode == 1` as shuffle, so
every later playlist plays shuffled until the play mode is changed back by hand.

(lib_resolve keeps file order correctly: checked against the m3u files and the DB.)

### Proposed fix (order)
1. Done by the fork session (verify before flashing): `ret_prev[]`/`ret_next[]` with all four pairs, emulated
   above. Optional: in pause/BT-pause, mode 3 wraps in stock code; the hook's "stop at the end" then wraps too
   (harmless).
2. In `music_queue.c` add `int pq_step(int n)` (moves `pos` by n within the queue, wraps, returns the DB index,
   -1 if inactive). In `send_skip`, when `pq_active()`: use `pq_step(n)` for the cmd-0 target (and the idle index
   move), and show the queue position in `skip_cb`.
3. Favorites shuffle: save the loop byte and restore it when a playlist starts (or have `pq_start` honour only
   its own `shuffle` flag and ignore global mode 1 for playlists, which is simpler).
4. Make the deactivation less final: keep it for "played elsewhere", but have the song-list play
   (music.c ~1235) and Favorites call `pq_stop()` explicitly. Then a resync (find `MEDIA_INDEX` in `idx[]`)
   becomes safe instead of switching off.

## Bug 1: crash on Bluetooth pause (root cause NOT proven; the hook is ruled out)
Log facts:
* Two BT crashes (heap ~46 KiB while playing over BT, vs ~63 KiB on the speaker). Both came after a **natural
  track change in BT play** (`track 0 -> 1` at 550.0 s and 290.0 s). At 291.2 s `play/pause tap, state 1` was
  logged, but no `state 1 -> 2` followed. So MediaTask never reported the pause, and the player reset (the log
  flushes every 2 s). The first crash shows no tap. A headset (AVRCP) pause would not log a tap.
* Pause/resume over BT **before** a track change worked (474.9 s `1 -> 2`, 476.3 s `2 -> 1`).
* Two more crashes were on the speaker, within ~1 s of a track start (`playlist 'Russian' ... state 0 -> 1`
  with no `track 17 -> 0`; `track 16 -> 2`). So "crash shortly after MediaTask opens a track" happens without BT
  too.

Hook ruled out:
* At the BT sites the old hook returns the getter's value unchanged and does not touch 0x81CBB0. Emulated: it
  runs through the stub, then `pq_hook`, then the firmware without a fault. The BT pause path (0xD631A8 case 2 ->
  0xD6052C -> crab cmd 0x101 via 0xD888F4) never calls the getter. `play_cb` sends the same 32-byte message as
  stock `audio_cmd_cur(2)`, with timeout 0.

Leading hypotheses (in order):
1. **Heap exhaustion/fragmentation in BT.** BT play leaves ~46 KiB. A BT track change frees the decoder and A2DP
   buffers and allocates them again, while our worker (JOB_INFO: path, ID3, JPEG pool 4 KiB, .lrc) allocates at
   the same moment. `music_art_decode` only needs 40 KiB free to start. A failed os_malloc only prints
   "[oal_mem]" on the UART. The fork session has started adding heap guards to JOB_INFO.
2. **A MediaTask / player-task deadlock (stock risk).** The player event callback (0xD600E8) posts cmd 5 (track
   end) and cmd 6 (position) to MediaTask's 4-slot queue with an **infinite wait** (0xD60D2C, timeout
   0xFFFFFFFF). Meanwhile, MediaTask's pause takes the player lock and runs a command in the player task
   (0xD888F4 -> 0xD8841C/0xD88C54). With the queue full, both wait forever, and the task watchdog resets the
   player.
3. A stock BT bug (pausing right after the A2DP stream restarts).

### Proposed next step (no flash needed to start)
* A/B test on the device, after a fresh boot (before a playlist is played, the hook is not installed):
  (a) the **stock** music page (home screen keeps the stock tap) over BT: let a track end, then pause.
  (b) our Music app, "all songs", over BT: same.
  (c) our app with a playlist: same. If (a) crashes, it is a stock bug. If only (b)/(c) crash, it is our heap use.
* If it is ours: skip cover art and .lrc in BT (`media_status() & 0x10`) or below ~60 KiB free, start JOB_INFO
  ~1.5 s after a track change instead of at once, and log `xPortGetFreeHeapSize` once more right before the tap's
  media_send. All of this goes in the app, not the boot path. Build, emulate, then flash.
