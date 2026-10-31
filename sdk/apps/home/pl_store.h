/* Playlists for the Music app: standard M3U files in 0:/PLAYLIST/<name>.m3u, one song per line, written as
 * "../MUSIC/song.mp3" (relative to the PLAYLIST folder, so PC players open them too). Read back are also
 * "/MUSIC/x.mp3", "0:\MUSIC\x.mp3", "MUSIC\x.mp3" (relative) and #EXT lines (skipped). Songs are compared by
 * path, not by media-DB number, so a library rescan doesn't break a playlist.
 *
 * Every function that touches the card blocks on FatFs: call them from the Music app's worker task only. */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#define PL_DIR "0:/PLAYLIST"
#define PL_NAME_CAP 32                   /* playlist name, UTF-8 (file name without .m3u) */
#define PL_PATH_CAP 0x100
#define PL_FILE_CAP 16384                /* bigger files are read up to this (~150 songs) */
#define PL_MAX 12                        /* playlists listed */

/* --- pure helpers (no card access; sdk/apps/home/host/test_pl.c) */
/* An M3U line -> a media-DB style path "0:\dir\file" in out. False for comments/blank lines. */
bool pl_line_to_path(const char *line, uint32_t n, char *out, uint32_t cap);
/* "0:\dir\file" -> "../dir/file" in out. */
bool pl_path_to_line(const char *path, char *out, uint32_t cap);
/* Same file? Case-insensitive ASCII, '/' == '\', optional "0:" prefix. */
bool pl_same_path(const char *a, const char *b);
/* A usable playlist name (no path characters, not empty, fits). */
bool pl_name_ok(const char *name);
/* Hash of a path as pl_same_path sees it: equal paths, equal hashes. */
uint32_t pl_path_hash(const char *path);
/* Streaming M3U reader: feed the file in chunks of any size; song() gets each song's path. Lines longer than
 * a path are skipped. */
struct pl_scan {
    char line[PL_PATH_CAP + 16];
    uint32_t len;
    bool skip;
    /* optional: every line (path = its song, or NULL for #EXT / blank); song() is then not called */
    void (*raw)(void *ctx, const char *line, uint32_t n, const char *path);
};
void pl_scan_init(struct pl_scan *s);
void pl_scan_feed(struct pl_scan *s, const char *data, uint32_t n, void (*song)(void *ctx, const char *path), void *ctx);
void pl_scan_end(struct pl_scan *s, void (*song)(void *ctx, const char *path), void *ctx);

/* --- card access (worker task) */
/* Names of the playlists (without .m3u), sorted; returns how many (<= max). */
int pl_list(char (*names)[PL_NAME_CAP], int max);
/* Reads a playlist into buf (NUL-terminated); returns the byte count, -1 if it can't be read. */
int pl_read(const char *name, char *buf, uint32_t cap);
/* Iterates the songs of a buffer filled by pl_read: *pos starts at 0; false at the end. */
bool pl_next(const char *buf, uint32_t *pos, char *path, uint32_t cap);
int pl_count(const char *name);
bool pl_has(const char *name, const char *path);
bool pl_add(const char *name, const char *path);      /* appends; creates the playlist if needed */
bool pl_append(const char *name, const char *path);   /* pl_add without the "already there?" check */
/* pl_path_hash of each song in a playlist, streamed (512-byte buffer); count, -1 if it can't be read. */
int pl_hashes(const char *name, uint32_t *out, int max);
/* song() for each song of a playlist, the file streamed through 512 bytes; 0, or -1 if it can't be read. */
int pl_scan_file(const char *name, void (*song)(void *ctx, const char *path), void *ctx);
bool pl_remove(const char *name, const char *path);   /* rewrites the file without that song */
bool pl_create(const char *name);
bool pl_delete(const char *name);
bool pl_rename(const char *from, const char *to);
