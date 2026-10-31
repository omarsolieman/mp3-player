# YP3 MP3 player: what we did (sessions of 2026-10-29 and 2026-10-30)

A record of the work with Claude Code on Omar's touchscreen MP3 player (Smartlink SL6801 "Jointbees YP3",
firmware yp3_2.0.40), in the order it happened. Technical detail lives in the other files in `notes/`;
this file is the story and the index.

## 1. Getting in (2026-10-29)
* Analysed the firmware image, set up Ghidra headless with an MCP server and a CLI (`bin/gq`).
* Built a safe Linux flasher on top of ilyakurdyukov/smartlink_flash: `tools/flash.sh` (double-read backups,
  sector diff, never sector 0 or the settings area, full readback). Found and worked around an upstream
  `write_flash` bug (file offset ignored). Update mode: power off, hold the boot key, plug USB.
* App SDK (`sdk/`): apps placed in a zero block of the FIRM partition (file 0x19000), symbols from RE, hooks into
  the firmware's page system. First tries hooked Ebook and froze; the cause was a stock Ebook crash on this card,
  so apps moved to the Alarm entry (notes/framework.md). Lesson kept: reason from the decompiler before flashing.
* Toolbox apps: Calculator, 2048, Snake, Minesweeper, Tic-tac-toe, Simon, Stopwatch, Timer, Units, Dice, Counter,
  Files (reader), Vault (passwords + TOTP 2FA, `tools/vault.py`).

## 2. Home screen and the Music app (2026-10-30)
* Vault TOTP looked wrong; on the device the codes were right. The PC used for comparison had the wrong timezone.
  Added a clock line to the TOTP screen to make that visible.
* Apps launcher as a tile grid; then the **home screen replacement** (`apps/home`, `build.py --home`).
* **Now Playing** app: remote for the stock audio engine, album art (ID3 APIC decoded with the firmware's own
  Pictures JPEG decoder), title/artist from ID3.
  * Freeze + reset: the firmware has a **task watchdog**; blocking the view task (DB, FatFs, JPEG) trips it.
    All slow work moved to a worker task (as the stock Pictures viewer does).
  * Fast skipping froze: MediaTask's queue holds 4 commands and the stock sender waits forever. Commands now go
    out with timeout 0 and skips are batched.
  * **Arabic**: the firmware has no Arabic font or shaping. Generated our own font (Noto Sans Arabic + DejaVu,
    firmware fmt_txt layout) and a shaper/bidi orderer; right-to-left scrolling done by us (the firmware starts
    LVGL with RTL off).
  * **Lyrics**: `.lrc` next to the song, timing offset adjustable and saved to `MUSIC.CFG`.
* **YP3 Player Tool** (`tools/yp3_gui.py`): device status, update-mode guide, firmware flashing, music/lyrics/vault
  sync, one-time USB permission.
* **UI redesign**: mockups first on a design canvas (https://claude.ai/artifact/M85VWZEmfAQYrPozTpKsNS, screens 1-5),
  approved, then built: icon-font home and Apps grids (Lato + Font Awesome turned into device fonts), new Now
  Playing, lyrics view, timing sheet. Then: play-mode menu (loop all / shuffle / loop one / in order, the same byte
  the stock Loop page writes), label/spacing fixes, a song list.
* Languages: the firmware's UI languages are English, Chinese, French, German, Italian, Spanish; there is no
  Arabic UI to keep.

## 3. Playlists (2026-10-30, built, not yet on the device)
* Mockups 6-10 (Library, Playlist, Add to playlist, New playlist, Now Playing with +), approved.
* Research (notes/playlists.md): the next song is chosen inside MediaTask after it asks a RAM function pointer
  (0x81CBA4) for the loop mode. Our hook there steers next / previous / track end through a playlist, also with the
  app closed. Emulated against the firmware's own code: correct order, wrap-around and fallback.
* Playlists are `.m3u` files in `PLAYLIST/` on the card; Favorites is the firmware's own list.

## 4. Open items
* Flash and test the playlists build. Artists / Albums / Folders browse still opens the stock library.
* Files app freeze (probably the watchdog again). Free-RAM readout. Apps loaded from the SD card into RAM
  (feasible: the playlist hook already runs code from RAM).
* Chip emulator for faster testing: separate session, brief in `notes/emulator-brief.md` (needs a ROM dump).

## Where things are
| What | Where |
|---|---|
| Firmware images, backups | `firmware/`, `backups/` |
| Flasher, GUI, vault tool | `tools/flash.sh`, `tools/yp3_gui.py`, `tools/vault.py` |
| SDK, symbols, apps | `sdk/` (`syms/*.txt`, `apps/home` = current build, `apps/toolbox` = Alarm build) |
| Font/icon generators | `sdk/tools/gen_*.py` |
| RE notes | `notes/*.md` (framework, lvgl, fatfs, research, home, album-art, now-playing-ui, playlists) |
| Design mockups | https://claude.ai/artifact/M85VWZEmfAQYrPozTpKsNS |
