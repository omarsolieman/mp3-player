# FatFs in yp3_2.0.40: verified API for apps

Source: decompiled stock code (Ghidra copy of the yp3 project, 2026-10-29) plus raw disassembly of the
RAM-resident code. Addresses are CPU addresses; functions are listed without the Thumb bit.
Build: FatFs R0.13/R0.14 style, exFAT on, re-entrant, LFN on the heap, UTF-8 API, file lock table.

## Functions (all already in sdk/syms/firmware.txt)
| Function | Addr | Signature | Confidence | Evidence |
|---|---|---|---|---|
| f_open | D97264 | `FRESULT f_open(FIL*, const char *path, BYTE mode)` | high | NULL fp -> 9; `mode & 0x3f`; fills FIL fields; ~90 stock callers |
| f_close | D97734 | `FRESULT f_close(FIL*)` | high | f_sync, validate, dec_lock, `fp->obj.fs = 0` |
| f_read | D962F0 | `FRESULT f_read(FIL*, void*, UINT btr, UINT *br)` | high | `*br = 0` first; `flag & FA_READ` else 7; stock `f_read(fp, buf, 0x30, &n)` at D23000 |
| f_lseek | D966A6 | `FRESULT f_lseek(FIL*, FSIZE_t ofs)`, FSIZE_t = u64 in r2:r3 | high | prologue keeps r2/r3; stock D23000 passes `(r2,r3) = (idx*0x30, 0)` |
| f_opendir | D96A5E | `FRESULT f_opendir(DIR*, const char *path)` | high | not a folder -> 5 (FR_NO_PATH) |
| f_closedir | D96B3A | `FRESULT f_closedir(DIR*)` | high | |
| f_readdir | D96B68 | `FRESULT f_readdir(DIR*, FILINFO*)`; NULL rewinds; end = `fname[0]==0` | high | dir_read, get_fileinfo D95B98, dir_next; FR_NO_FILE mapped to OK |
| f_findfirst / f_findnext | D96C18 / D96BE8 | `(DIR*, FILINFO*, path, pattern)` / `(DIR*, FILINFO*)` | high | pattern stored at DIR+0x50; debug lister D1CD20 uses them |
| f_unlink (probably) | D96DC2 | `FRESULT f_unlink(const char*)` | medium | called by recursive delete D97138; not used by the app |

Internal: find_volume D95DC0 (auto-mounts lazily), get_ldnumber D94334, validate D94BAA,
unlock_fs D94B94, ff_req_grant D9793C -> RAM 0x80DB48, ff_rel_grant 0x80DB6E, put_utf D94454,
ff_oem2uni D979BC.

## Types and layouts
* **sizeof(FIL) = 0x254 (alloc 0x258/600).** f_open memsets `fp+0x54` for 0x200 bytes (buf, FF_FS_TINY=0).
  Fields: +0x00 obj.fs, +0x04 id, +0x10 **objsize (u64 file size)**, +0x2C lockid, +0x30 flag, +0x31 err,
  +0x38 fptr (u64), +0x40 clust, +0x44 sect, +0x48 dir_sect, +0x4C dir_ptr, +0x50 cltbl, +0x54 buf[512].
  Stock code allocates 600 bytes per FIL (os_calloc(1,600) at D44D96, os_malloc(600) at D1E474). high
* **sizeof(DIR) = 0x54 (0x58 aligned).** f_opendir uses +0x3C dir, +0x4B fn[11], +0x4C blk_ofs;
  findfirst stores the pattern at +0x50. D97138 keeps a DIR in a 92-byte stack slot. high
* **FILINFO = 0x120 bytes**: +0x00 fsize (u64, 0 for folders), +0x08 fdate, +0x0A ftime, +0x0C fattrib,
  +0x0D altname[13], **+0x1A fname[256]**. Evidence: D97138 does `os_malloc(0x120)` for one FILINFO, then
  `snprintf(buf, 0x101, "%s/%s", path, fno+0x1A)`; get_fileinfo writes fattrib at +0xC, the size at +0, and
  fname at +0x1A with a limit of 0xFF bytes. D1CD20 prints `fno+0x1A` and `fno+0xC`. high
* **Names and paths are UTF-8 `char`** (FF_LFN_UNICODE = 2): put_utf D94454 emits 1-4 byte UTF-8 sequences
  (surrogate pairs too). fname holds up to 255 bytes plus NUL. A name that doesn't fit becomes "?" (exFAT) or
  falls back to the 8.3 name (FAT); such names can't be opened by name. 8.3 names are decoded with
  code page **936** (GBK, `ff_oem2uni(c, 0x3A8)`). FF_MAX_LFN = 255: the per-call work buffer is 0x460 =
  0x200 LFN WCHARs + 0x260 exFAT dirbuf. high
* fattrib bits: AM_RDO 1, AM_HID 2, AM_SYS 4, AM_DIR 0x10, AM_ARC 0x20 (get_fileinfo masks 0x37 / 0x3F). high

## Paths
* Drive prefix `"0:"`; get_ldnumber accepts one digit 0..1 (FF_VOLUMES = 2). Stock paths use both separators:
  `0:\DBROOT\db_audio.db`, `0:/dict/dict.txt`. Use absolute paths like `"0:/"`, `"0:/Books/a.txt"`.
* The card is mounted lazily by find_volume on the first call. No card / init failure -> FR_NOT_READY (3);
  no FAT/exFAT -> FR_NO_FILESYSTEM (13); volume not registered -> FR_NOT_ENABLED (12).

## Modes and return codes (standard values, confirmed in f_open / find_volume)
FA_READ 1, FA_WRITE 2, FA_OPEN_EXISTING 0, FA_CREATE_NEW 4 (-> FR_EXIST 8), FA_CREATE_ALWAYS 8,
FA_OPEN_ALWAYS 0x10, FA_OPEN_APPEND 0x30 (bit 0x20 seeks to the end).
FR_OK 0, DISK_ERR 1, INT_ERR 2, NOT_READY 3, NO_FILE 4, NO_PATH 5, INVALID_NAME 6, DENIED 7, EXIST 8,
INVALID_OBJECT 9, WRITE_PROTECTED 10, INVALID_DRIVE 11, NOT_ENABLED 12, NO_FILESYSTEM 13, TIMEOUT 15,
NOT_ENOUGH_CORE 17, TOO_MANY_OPEN_FILES 18. Each of these appears as a literal in the decompiled code.

## Threads, locking, memory
* **Re-entrant (FF_FS_REENTRANT = 1).** Every API call locks the volume mutex through ff_req_grant D9793C,
  which calls RAM 0x80DB48: `xSemaphoreTake(sobj, portMAX_DELAY)` (ROM 0xB372, timeout 0xFFFFFFFF). It
  unlocks through 0x80DB6E (ROM 0xB1C0, give). The mutex is held only inside one call, so calls from any task
  are serialized and FR_TIMEOUT doesn't happen in practice. A call can block while another task (DbsTask
  scan, MediaTask playback) is inside FatFs.
* **The stock view code never calls FatFs.** All callers are presenter/DB/media code (0xD1E..., 0xD23...,
  0xD33-0xD36, 0xD43-0xD44 ebook text module called from presenter D23590/D237B8, DB 0xD8D-0xD94).
  The Files app calls FatFs from ViewTask and relies on the mutex above. ViewTask's stack is 0x1000
  (task attr at D1B778; PreTask 0x800). The unit (bytes or words) wasn't confirmed. FatFs keeps its LFN
  buffers on the heap, so stack use per call is a few hundred bytes. confidence: medium-high
* Every f_open/f_opendir/f_readdir/f_unlink... call does `os_malloc(0x460)` on the FreeRTOS heap and frees it
  before returning. If that fails, the call returns FR_NOT_ENOUGH_CORE (17).
* FF_FS_LOCK = 20 (table of 20 x 16-byte entries, D97584). Open files and folders use entries, so always close.
  A remount clears the table, so pulling the card doesn't leak entries.

## Not established
* Whether dir_read skips "." / ".." in this build. Callers should filter them.
* Whether the SD driver has DMA or alignment constraints on f_read buffers. The app uses 4-byte-aligned
  lv_mem buffers in normal SRAM, as stock buffers are.
* The stock Ebook path crashes on the user's card during its media-DB scan. None of this relies on DB or
  ebook code.
