/* Library / playlist state shared by music.c and music_lib.inc (see music_lib.inc). */
#pragma once

#define PL_ROWS 4
#define DB_CHUNK 2                               /* db_audio records per read (0x21E bytes each): ~1 KiB */
#define DB_REC 0x21E
#define LIKE_REC 0xFF

uint32_t db_audio_count(void);
int db_audio_read_records(uint32_t first, void *buf, uint32_t n);
uint32_t db_like_count(uint32_t kind);
int db_like_names(uint32_t kind, uint32_t first, char *buf, uint32_t n);
int db_like_test(const char *path, uint32_t *mask);
int db_like_modify(const char *path, int op);

enum { OP_NONE, OP_LIST, OP_ROWS, OP_RESOLVE, OP_MEMBERS, OP_TOGGLE, OP_CREATE, OP_DELETE, OP_ADD_MANY, OP_PICK_LOAD };
enum { FROM_LIBRARY, FROM_ADD };

struct lib {
    /* Library */
    char names[PL_MAX][PL_NAME_CAP];
    int16_t counts[PL_MAX];
    int n;
    int fav_count;
    /* the open playlist (fav: Favorites) */
    char cur[PL_NAME_CAP];
    bool cur_fav;
    int total;
    uint16_t first;
    char rows[PL_ROWS][LIST_CAP];
    /* playback: a playlist resolved to media-DB indexes */
    uint16_t idx[PQ_MAX];
    uint16_t n_idx, start;
    int16_t start_pos;                           /* playlist position to start at, -1 = first / shuffle */
    bool shuffle;
    /* Add to playlist: the current song */
    char song[PL_PATH_CAP];
    bool in_fav, in_pl[PL_MAX];
    /* the pending worker operation */
    volatile uint8_t op;
    uint8_t op_done;                             /* the last finished op, for the view */
    char op_name[PL_NAME_CAP];
    bool op_fav, op_add;
    bool ok;
    /* Batch add (design 11-13): the songs are music.sel[] of list music.sel_pl */
    int8_t op_idx;                               /* the Add sheet row being added to: -1 Favorites, else names[] */
    int16_t many_res[PL_MAX + 1];                /* per row (+1: Favorites first): -1 not yet, -2 adding, else added */
    int added;                                   /* OP_ADD_MANY: songs that were new */
    uint32_t hash[PQ_MAX];                       /* pl_path_hash of the target playlist's songs */
    int n_hash;                                  /* OP_PICK_LOAD: how many; -1 none loaded */
};

