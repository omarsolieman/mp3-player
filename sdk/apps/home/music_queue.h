/* Playlist playback for the Music app: a queue of media-DB indexes (playlist 0, "all songs") that MediaTask
 * follows on next / previous / track end, also after the app is closed. See music_queue.c and
 * notes/playlists.md section 1. */
#pragma once
#include <stdint.h>
#include <stdbool.h>

#define PQ_MAX 400                       /* songs in a playing playlist */

/* Starts following idx[0..n) from position pos (shuffle: random order inside the playlist). Installs the hook
 * on first use. Returns false when out of memory. Call from the view task, before the play command. */
bool pq_start(const uint16_t *idx, uint16_t n, uint16_t pos, bool shuffle);
void pq_stop(void);                      /* back to the firmware's own order (the hook stays, passing through) */
bool pq_active(void);
