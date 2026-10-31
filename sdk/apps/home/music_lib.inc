/* Library and playlists for the Music app (included by music.c: shares its state and helpers).
 *
 * Screens (design canvas 6-9): Library (Favorites, your playlists, + New playlist, Browse), a playlist (Play,
 * Shuffle, songs, options), Add to playlist (a sheet from Now Playing's + button) and New playlist (name + keyboard).
 * Playlists: pl_store.c (.m3u on the card). Favorites: the firmware's own list (db_like kind 1, played natively as
 * playlist type 3). Our playlists play as type 0 (all songs) through the queue hook (music_queue.c): the worker
 * resolves the playlist's paths to media-DB indexes first.
 *
 * Everything that touches the card or the DB runs in the worker task (lib->op, JOB_LIB); the view only shows
 * results. lib data lives in the FreeRTOS heap while the app is open (not the 40 KiB LVGL pool). */

static void lib_bump(struct music *st, uint8_t op)
{
    if (st->lib) st->lib->op = op;
}

/* --- worker side ---------------------------------------------------------------------------------- */


/* File name without folder and extension, for list rows (the DB name may be cut or be a stale title). */
static void base_name(const char *path, char *out, uint32_t cap)
{
    const char *b = path;
    for (const char *q = path; *q; q++) if (*q == '\\' || *q == '/') b = q + 1;
    uint32_t n = 0, dot = 0;
    for (; b[n]; n++) if (b[n] == '.') dot = n;
    if (!dot) dot = n;
    uint32_t k = 0;
    for (; k < dot && k + 1 < cap; k++) out[k] = b[k];
    while (k && ((uint8_t)out[k] & 0xC0) == 0x80 && k == cap - 1) k--;
    out[k] = 0;
}

static void lib_list(struct lib *L)
{
    L->n = pl_list(L->names, PL_MAX);
    for (int i = 0; i < L->n; i++) L->counts[i] = (int16_t)pl_count(L->names[i]);
    L->fav_count = (int)db_like_count(1);
}

static void row_song(void *ctx, const char *path)
{
    struct lib *L = ctx;
    int r = L->total - L->first;
    if (r >= 0 && r < PL_ROWS) base_name(path, L->rows[r], LIST_CAP);
    L->total++;
}

static void lib_rows(struct lib *L)
{
    for (int r = 0; r < PL_ROWS; r++) L->rows[r][0] = 0;
    if (L->cur_fav) {
        char *buf = os_calloc(PL_ROWS, LIKE_REC + 1);
        L->total = (int)db_like_count(1);
        if (buf && L->first < L->total) {
            int got = db_like_names(1, L->first, buf, PL_ROWS);
            for (int r = 0; r < got && r < PL_ROWS; r++) {
                char *nm = buf + r * LIKE_REC;
                uint32_t k = 0;
                while (k < LIST_CAP - 1 && k < LIKE_REC && nm[k]) { L->rows[r][k] = nm[k]; k++; }
                while (k && ((uint8_t)L->rows[r][k] & 0xC0) == 0x80) k--;
                L->rows[r][k] = 0;
            }
        }
        if (buf) vPortFree(buf);
        return;
    }
    L->total = 0;
    pl_scan_file(L->cur, row_song, L);           /* streamed: no copy of the whole playlist on the heap */
}

/* Playlist paths -> media-DB indexes (playlist 0), in playlist order; songs no longer in the DB are dropped.
 * The playlist is streamed into path hashes (L->hash, pl_hashes), then one pass over db_audio.db matches them
 * (FNV-1a of the case-folded path; ~3 KiB of heap in all, as this runs while music plays). */
static void lib_resolve(struct lib *L, volatile const uint8_t *abort)
{
    char *rec = os_calloc(DB_CHUNK, DB_REC);
    uint16_t *found = os_calloc(PQ_MAX, sizeof(uint16_t));
    int n = 0;
    L->n_idx = 0;
    L->n_hash = 0;                               /* L->hash is ours now (the picker reloads it) */
    if (!rec || !found || (n = pl_hashes(L->cur, L->hash, PQ_MAX)) <= 0) goto out;
    for (int i = 0; i < n; i++) found[i] = 0xFFFF;
    uint32_t total = db_audio_count();
    for (uint32_t first = 0; first < total && !*abort; first += DB_CHUNK) {
        int got = db_audio_read_records(first, rec, DB_CHUNK);
        if (got <= 0) break;
        for (int r = 0; r < got; r++) {
            uint32_t h = pl_path_hash(rec + r * DB_REC);
            for (int i = 0; i < n; i++)
                if (L->hash[i] == h && found[i] == 0xFFFF) found[i] = (uint16_t)(first + r);
        }
    }
    for (int i = 0; i < n; i++)
        if (found[i] != 0xFFFF) {
            if (L->start_pos == (int16_t)i) L->start = L->n_idx;
            L->idx[L->n_idx++] = found[i];
        }
out:
    if (found) vPortFree(found);
    if (rec) vPortFree(rec);
}

static void lib_members(struct lib *L)
{
    uint32_t mask = 0;
    L->in_fav = L->song[0] && db_like_test(L->song, &mask) == 0 && (mask & 1);
    for (int i = 0; i < L->n; i++) L->in_pl[i] = L->song[0] && pl_has(L->names[i], L->song);
}

/* Adds the ticked songs (music.sel[] of list sel_pl) to op_name / Favorites, skipping ones already there.
 * The playlist is read once as path hashes (pl_hashes streams it), then each new song is one appended line:
 * no whole-file buffer, since this runs while music plays and the heap is tight then. */
static void lib_add_many(struct music *st)
{
    struct lib *L = st->lib;
    char path[STR_CAP];
    int n = 0;
    L->added = 0;
    if (!L->op_fav) { n = pl_hashes(L->op_name, L->hash, PQ_MAX); if (n < 0) n = 0; }
    for (int k = 0; k < st->sel_n; k++) {
        if (audio_get_path(st->sel_pl, st->sel[k], path) != 1 || !path[0]) continue;
        if (L->op_fav) {
            uint32_t mask = 0;
            if (db_like_test(path, &mask) == 0 && (mask & 1)) continue;
            if (db_like_modify(path, 1) == 0) L->added++;
            continue;
        }
        uint32_t h = pl_path_hash(path);
        bool dup = false;
        for (int i = 0; i < n && !dup; i++) dup = L->hash[i] == h;
        if (dup) continue;
        if (pl_append(L->op_name, path)) { L->added++; if (n < PQ_MAX) L->hash[n++] = h; }
    }
    L->n_hash = n;
}

/* Runs one lib operation (worker task). */
static void lib_work(struct music *st, uint8_t op)
{
    struct lib *L = st->lib;
    if (!L) return;
    L->ok = true;
    switch (op) {
    case OP_LIST: lib_list(L); break;
    case OP_ROWS: lib_rows(L); break;
    case OP_RESOLVE: lib_resolve(L, &st->job.abort); break;
    case OP_MEMBERS: lib_list(L); lib_members(L); break;
    case OP_TOGGLE:
        if (L->op_fav) L->ok = db_like_modify(L->song, L->op_add ? 1 : -1) == 0;
        else L->ok = L->op_add ? pl_add(L->op_name, L->song) : pl_remove(L->op_name, L->song);
        lib_list(L);
        lib_members(L);
        break;
    case OP_CREATE:
        L->ok = pl_create(L->op_name);
        if (L->ok && L->op_add && st->add_many) lib_add_many(st);          /* from the batch Add sheet */
        else if (L->ok && L->op_add && L->song[0]) pl_add(L->op_name, L->song);
        lib_list(L);
        lib_members(L);
        break;
    case OP_DELETE: L->ok = pl_delete(L->op_name); lib_list(L); break;
    case OP_ADD_MANY: lib_add_many(st); lib_list(L); break;
    case OP_PICK_LOAD:
        L->n_hash = st->pick_fav ? 0 : pl_hashes(st->pick_name, L->hash, PQ_MAX);
        if (L->n_hash < 0) L->n_hash = 0;
        break;
    default: break;
    }
    L->op_done = op;
}

/* --- view side ------------------------------------------------------------------------------------ */

static lv_obj_t *panel(lv_obj_t *root, lv_coord_t y, uint32_t bg, int radius)
{
    lv_obj_t *p = lv_obj_create(root);
    tb_style_box(p, bg, radius);
    lv_obj_set_size(p, TB_W, TB_H - y + (radius ? radius : 0));
    lv_obj_set_pos(p, 0, y);
    lv_obj_add_flag(p, LV_OBJ_FLAG_CLICKABLE);                  /* swallows taps meant for what is under it */
    lv_obj_add_flag(p, LV_OBJ_FLAG_HIDDEN);
    return p;
}

static lv_obj_t *icon_label(lv_obj_t *parent, const char *glyph, uint32_t color, lv_coord_t x, lv_coord_t y)
{
    lv_obj_t *l = lv_label_create(parent);
    if (tb_font_icons()) lv_obj_set_style_text_font(l, tb_font_icons(), LV_PART_MAIN);
    lv_obj_set_style_text_color(l, lv_color_hex(color), LV_PART_MAIN);
    lv_label_set_text(l, tb_font_icons() ? glyph : "");
    lv_obj_set_pos(l, x, y);
    return l;
}

static lv_obj_t *tile_icon(lv_obj_t *parent, lv_coord_t x, lv_coord_t y, lv_coord_t size, uint32_t color, const char *glyph)
{
    lv_obj_t *t = lv_obj_create(parent);
    tb_style_box(t, color, size / 4);
    lv_obj_clear_flag(t, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(t, size, size);
    lv_obj_set_pos(t, x, y);
    lv_obj_t *g = icon_label(t, glyph, 0xffffff, 0, 0);
    lv_obj_center(g);
    return t;
}

static lv_obj_t *header(lv_obj_t *p, const char *caption, lv_event_cb_t back, intptr_t ud)
{
    button(p, 0, 0, 26, HEADER_H, 0, 0, back, ud, NULL, ICON_BACK, COL_TEXT);
    lv_obj_t *h = small_label(p, 24, 2, TB_W - 48, TEXT_CENTER, COL_DIM);
    yp3_style_num(h, LETTER_SPACE, 1, LV_PART_MAIN);
    lv_label_set_text(h, caption);
    return h;
}

/* A row: rounded box, optional coloured icon tile, a name, a small right-aligned value. user_data -> cb. */
static lv_obj_t *row(lv_obj_t *p, lv_coord_t y, lv_coord_t h, uint32_t tile, const char *glyph, lv_event_cb_t cb,
                     intptr_t ud, lv_obj_t **name, lv_obj_t **value)
{
    lv_obj_t *r = lv_obj_create(p);
    tb_style_box(r, 0x1a2234, 5);
    lv_obj_set_style_bg_color(r, lv_color_hex(0x2f3b57), LV_PART_MAIN | LV_STATE_PRESSED);
    lv_obj_set_size(r, TB_W - 8, h);
    lv_obj_set_pos(r, 4, y);
    lv_obj_add_flag(r, LV_OBJ_FLAG_CLICKABLE);
    if (cb) lv_obj_add_event_cb(r, cb, LV_EVENT_CLICKED, (void *)ud);
    lv_coord_t x = 4;
    if (glyph) { tile_icon(r, 3, (h - 13) / 2, 13, tile, glyph); x = 20; }
    if (name) {
        *name = lv_label_create(r);
        lv_obj_set_style_text_font(*name, tb_font_small(), LV_PART_MAIN);
        lv_obj_set_style_text_color(*name, lv_color_hex(COL_TEXT), LV_PART_MAIN);
        lv_label_set_long_mode(*name, LABEL_DOT);
        lv_obj_set_width(*name, TB_W - 8 - x - 22);
        lv_obj_set_pos(*name, x, (h - 14) / 2);
    }
    if (value) *value = small_label(r, TB_W - 8 - 24, (h - 14) / 2, 21, TEXT_RIGHT, COL_DIM);
    return r;
}

/* Arabic-aware text for a label that has no scroll slot: shaped (one line, clipped) or plain. */
static void set_name(struct music *st, lv_obj_t *l, const char *t)
{
    if (music_has_cyrillic(t)) { music_translit(t, st->lat, sizeof(st->lat)); t = st->lat; }
    if (st->font_ar && music_ar_has(t)) {
        music_ar_shape(t, st->shaped, sizeof(st->shaped));
        lv_obj_set_style_text_font(l, st->font_ar, LV_PART_MAIN);
        lv_obj_set_style_text_align(l, TEXT_RIGHT, LV_PART_MAIN);
        lv_label_set_text(l, st->shaped);
    } else {
        lv_obj_set_style_text_font(l, is_ascii(t) ? tb_font_small() : VENDOR_FONT, LV_PART_MAIN);
        lv_obj_set_style_text_align(l, TEXT_LEFT, LV_PART_MAIN);
        lv_label_set_text(l, t);
    }
}

static bool lib_ensure(struct music *st)
{
    if (!st->lib) st->lib = os_calloc(1, sizeof(struct lib));
    return st->lib != NULL;
}

/* Library ------------------------------------------------------------------------------------------ */

#define LIB_LIST_Y (HEADER_H + 2)
#define LIB_ROW_H 17
#define LIB_ROW_GAP 19

static void lib_fill(struct music *st);
static bool lib_panel_build(struct music *st);
static bool pl_panel_build(struct music *st);
static bool add_panel_build(struct music *st);
static bool new_panel_build(struct music *st);

/* The four screens below exist only while open (built by *_build, deleted by drop()): the LVGL pool is too
 * small to keep them all next to Now Playing. Their child pointers are only valid while the panel is set. */
static void close_panel(struct music *st, lv_obj_t *p)
{
    if (p == st->lib_panel) drop(st, &st->lib_panel);
    else if (p == st->pl_panel) drop(st, &st->pl_panel);
    else if (p == st->add_panel) drop(st, &st->add_panel);
    else if (p == st->new_panel) drop(st, &st->new_panel);
}

static void lib_open(struct music *st);
static void add_open(struct music *st);
static void go_library(struct music *st) { lib_open(st); }
static void add_many_reopen(struct music *st);
static void go_add(struct music *st)                     /* back to the Add sheet it came from */
{
    if (st->add_many) add_many_reopen(st);
    else add_open(st);
}

/* Back / close: closes the panel the pressed button sits on; a playlist goes back to the Library, New playlist
 * to where it was opened from. */
static void lib_back_cb(lv_event_t *e)
{
    struct music *st = tb_state();
    if (!st) return;
    lv_obj_t *p = lv_obj_get_parent(lv_event_get_target(e));
    if (p == st->pl_panel) swap(st, &st->pl_panel, go_library, 0);
    else if (p == st->new_panel) swap(st, &st->new_panel, st->new_add ? go_add : go_library, 0);
    else close_panel(st, p);
}

static void lib_open(struct music *st)
{
    if (!lib_ensure(st) || !lib_panel_build(st)) return;
    lv_obj_clean(st->lib_scroll);
    lv_obj_t *cap = small_label(st->lib_scroll, 6, 0, 80, TEXT_LEFT, COL_FAINT);
    lv_label_set_text(cap, "...");
    show(st->lib_panel, true);
    lib_bump(st, OP_LIST);
}

static void open_playlist(struct music *st, int i);
static void open_new(struct music *st, bool add);
static void go_playlist(struct music *st) { open_playlist(st, st->after_arg); }
static void go_new(struct music *st) { open_new(st, st->after_arg != 0); }
static void go_songs(struct music *st) { set_list_view(st, true); }

/* One library screen at a time: the next one is built after the current one is deleted. */
static void lib_row_cb(lv_event_t *e)
{
    struct music *st = tb_state();
    if (!st || !st->lib) return;
    intptr_t i = (intptr_t)lv_event_get_user_data(e);
    if (i == -2) swap(st, &st->lib_panel, go_new, 0);
    else swap(st, &st->lib_panel, go_playlist, (int)i);          /* -1 = Favorites */
}

static void browse_cb(lv_event_t *e)
{
    struct music *st = tb_state();
    if (!st) return;
    if ((intptr_t)lv_event_get_user_data(e) == 0) {           /* All songs: our song list */
        swap(st, &st->lib_panel, go_songs, 0);
    } else view_send_to_pstr(1, 2, 0, 4);                     /* Artists / Albums / Folders: the stock library */
}

/* Builds the Library list from lib (after OP_LIST): PLAYLISTS (Favorites, yours, + New), BROWSE. */
static void lib_fill(struct music *st)
{
    struct lib *L = st->lib;
    if (!st->lib_panel) return;
    lv_obj_t *s = st->lib_scroll;
    lv_obj_t *nm, *val;
    lv_coord_t y = 0;
    lv_obj_clean(s);
    lv_obj_t *cap = small_label(s, 6, y, 80, TEXT_LEFT, COL_FAINT);
    lv_label_set_text(cap, "PLAYLISTS");
    y += 14;
    row(s, y, LIB_ROW_H, 0xe5484d, ICON_HEART, lib_row_cb, -1, &nm, &val);
    lv_label_set_text(nm, "Favorites");
    lv_label_set_text_fmt(val, "%d", L->fav_count);
    y += LIB_ROW_GAP;
    static const uint32_t colors[4] = { 0x3b82f6, 0x8b5cf6, 0x0d9488, 0xea580c };
    for (int i = 0; i < L->n && mem_ok(MEM_ROW); i++) {
        row(s, y, LIB_ROW_H, colors[i & 3], ICON_MUSIC, lib_row_cb, i, &nm, &val);
        set_name(st, nm, L->names[i]);
        if (L->counts[i] >= 0) lv_label_set_text_fmt(val, "%d", L->counts[i]);
        y += LIB_ROW_GAP;
    }
    lv_obj_t *nw = row(s, y, LIB_ROW_H, 0, NULL, lib_row_cb, -2, &nm, NULL);
    lv_obj_set_style_bg_opa(nw, 0, LV_PART_MAIN);
    lv_obj_set_style_border_width(nw, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(nw, lv_color_hex(0x2f3b57), LV_PART_MAIN);
    lv_obj_set_style_text_color(nm, lv_color_hex(COL_ACCENT), LV_PART_MAIN);
    lv_label_set_text(nm, "+  New playlist");
    y += LIB_ROW_GAP + 3;
    cap = small_label(s, 6, y, 80, TEXT_LEFT, COL_FAINT);
    lv_label_set_text(cap, "BROWSE");
    y += 14;
    static const char *const browse[4] = { "All songs", "Artists", "Albums", "Folders" };
    for (int i = 0; i < 4; i++) {
        lv_obj_t *b = tb_button(s, browse[i], 0x1a2234, (TB_W - 12) / 2, 17, NULL);
        lv_obj_set_style_text_font(b, tb_font_small(), LV_PART_MAIN);
        lv_obj_set_pos(b, 4 + (i & 1) * ((TB_W - 12) / 2 + 4), y + (i / 2) * 20);
        lv_obj_add_event_cb(b, browse_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    }
}

/* Playlist ----------------------------------------------------------------------------------------- */

static void pl_fill(struct music *st)
{
    struct lib *L = st->lib;
    if (!st->pl_panel) return;
    set_name(st, st->pl_title, L->cur_fav ? "Favorites" : L->cur);
    lv_label_set_text_fmt(st->pl_sub, "%d songs", L->total);
    for (int r = 0; r < PL_ROWS; r++) {
        lv_obj_t *box = lv_obj_get_parent(st->pl_row[r]);
        bool here = L->first + r < L->total;
        show(box, here);
        if (!here) continue;
        lv_label_set_text_fmt(st->pl_num[r], "%d", L->first + r + 1);
        set_name(st, st->pl_row[r], L->rows[r][0] ? L->rows[r] : "...");
    }
    show(st->pl_more, !L->cur_fav);
}

static void open_playlist(struct music *st, int i)
{
    struct lib *L = st->lib;
    if (!pl_panel_build(st)) return;
    L->cur_fav = i < 0;
    if (i >= 0) { uint32_t k = 0; while (L->names[i][k]) { L->cur[k] = L->names[i][k]; k++; } L->cur[k] = 0; }
    L->first = 0;
    L->total = L->cur_fav ? L->fav_count : (i >= 0 ? L->counts[i] : 0);
    for (int r = 0; r < PL_ROWS; r++) L->rows[r][0] = 0;
    pl_fill(st);
    show(st->pl_menu, false);
    show(st->pl_panel, true);
    lib_bump(st, OP_ROWS);
}

static void pl_page_cb(lv_event_t *e)
{
    struct music *st = tb_state();
    if (!st || !st->lib) return;
    struct lib *L = st->lib;
    int d = (int)(intptr_t)lv_event_get_user_data(e);
    if (d < 0 && L->first >= PL_ROWS) L->first -= PL_ROWS;
    else if (d > 0 && L->first + PL_ROWS < L->total) L->first += PL_ROWS;
    else return;
    for (int r = 0; r < PL_ROWS; r++) L->rows[r][0] = 0;
    pl_fill(st);
    lib_bump(st, OP_ROWS);
}

static void pl_status(struct music *st, const char *t)
{
    if (st->pl_panel) lv_label_set_text(st->pl_sub, t);
}

/* Play from position pos (-1: from the start, or shuffled when shuffle). Favorites play natively (type 3). */
static void pl_play(struct music *st, int pos, bool shuffle)
{
    struct lib *L = st->lib;
    if (L->cur_fav) {
        pq_stop();
        uint32_t i = pos >= 0 ? (uint32_t)pos : 0;
        if (shuffle) { PSTR_AUDIO->loop = 1; i = tb_random() % (L->total ? L->total : 1); }
        PSTR_AUDIO->playlist = 3;
        media_send(0, 3, i, 0);
        drop(st, &st->pl_panel);
        drop(st, &st->lib_panel);
        return;
    }
    L->start_pos = (int16_t)(pos >= 0 ? pos : 0);
    L->start = 0;
    L->shuffle = shuffle;
    pl_status(st, "Preparing...");
    lib_bump(st, OP_RESOLVE);
}

/* After OP_RESOLVE: start the queue and play its first song. */
static void pl_resolved(struct music *st)
{
    struct lib *L = st->lib;
    if (!L->n_idx) { pl_status(st, "No songs found"); return; }
    uint16_t start = L->shuffle ? (uint16_t)(tb_random() % L->n_idx) : L->start;
    if (!pq_start(L->idx, L->n_idx, start, L->shuffle)) { pl_status(st, "Out of memory"); return; }
    PSTR_AUDIO->playlist = 0;
    media_send(0, 0, L->idx[start], 0);
    sysx_log("music: playlist '%s' %u songs, start %u (track %u)%s", L->cur, (unsigned)L->n_idx, (unsigned)start,
             (unsigned)L->idx[start], L->shuffle ? " shuffled" : "");
    drop(st, &st->pl_panel);
    drop(st, &st->lib_panel);
}

static void pl_play_cb(lv_event_t *e)
{
    struct music *st = tb_state();
    if (st && st->lib) pl_play(st, -1, (intptr_t)lv_event_get_user_data(e) != 0);
}

static void pl_row_cb(lv_event_t *e)
{
    struct music *st = tb_state();
    if (st && st->lib) pl_play(st, st->lib->first + (int)(intptr_t)lv_event_get_user_data(e), false);
}

static void pl_more_cb(lv_event_t *e)
{
    struct music *st = tb_state();
    (void)e;
    if (st && st->pl_panel) show(st->pl_menu, lv_obj_has_flag(st->pl_menu, LV_OBJ_FLAG_HIDDEN));
}

static void go_library_wait(struct music *st)          /* the Library, filled when the pending op is done */
{
    if (!lib_panel_build(st)) return;
    lv_obj_clean(st->lib_scroll);
    lv_label_set_text(small_label(st->lib_scroll, 6, 0, 80, TEXT_LEFT, COL_FAINT), "...");
    show(st->lib_panel, true);
}

static void pl_delete_cb(lv_event_t *e)
{
    struct music *st = tb_state();
    (void)e;
    if (!st || !st->lib || st->lib->cur_fav) return;
    struct lib *L = st->lib;
    uint32_t k = 0;
    while (L->cur[k]) { L->op_name[k] = L->cur[k]; k++; }
    L->op_name[k] = 0;
    swap(st, &st->pl_panel, go_library_wait, 0);
    lib_bump(st, OP_DELETE);
}

/* Add to playlist ---------------------------------------------------------------------------------- */

static void add_fill(struct music *st);

/* Tick / untick: user_data -1 = Favorites, else the playlist index. */
static void add_toggle_cb(lv_event_t *e)
{
    struct music *st = tb_state();
    if (!st || !st->lib || st->lib->op) return;
    struct lib *L = st->lib;
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (st->add_many) {                          /* batch: add all ticked songs to this list */
        if (sel_busy(st) || !st->sel_n) return;
        L->op_fav = i < 0;
        if (i >= 0) { uint32_t k = 0; while (L->names[i][k]) { L->op_name[k] = L->names[i][k]; k++; } L->op_name[k] = 0; }
        L->op_idx = (int8_t)i;
        L->many_res[i + 1] = -2;
        lib_bump(st, OP_ADD_MANY);
        add_fill(st);
        return;
    }
    L->op_fav = i < 0;
    L->op_add = i < 0 ? !L->in_fav : !L->in_pl[i];
    if (i >= 0) { uint32_t k = 0; while (L->names[i][k]) { L->op_name[k] = L->names[i][k]; k++; } L->op_name[k] = 0; }
    lib_bump(st, OP_TOGGLE);
}

static void add_new_cb(lv_event_t *e)
{
    struct music *st = tb_state();
    (void)e;
    if (st) swap(st, &st->add_panel, go_new, 1);
}

static void add_fill(struct music *st)
{
    struct lib *L = st->lib;
    if (!st->add_panel) return;
    lv_obj_t *s = st->add_list, *nm;
    lv_obj_clean(s);
    lv_coord_t y = 0;
    for (int i = -1; i < L->n && mem_ok(MEM_ROW); i++) {
        bool on = i < 0 ? L->in_fav : L->in_pl[i];
        lv_obj_t *r = row(s, y, LIB_ROW_H, i < 0 ? 0xe5484d : 0x3b82f6, i < 0 ? ICON_HEART : ICON_MUSIC, add_toggle_cb, i,
                          &nm, NULL);
        set_name(st, nm, i < 0 ? "Favorites" : L->names[i]);
        if (st->add_many) {                      /* "Add" / "..." / "Added n" instead of a tick box */
            int16_t res = L->many_res[i + 1];
            lv_obj_set_width(nm, TB_W - 8 - 20 - 46);
            lv_obj_t *v = small_label(r, TB_W - 8 - 46, (LIB_ROW_H - 14) / 2, 42, TEXT_RIGHT, res >= 0 ? COL_ACCENT : COL_DIM);
            if (res == -2) lv_label_set_text(v, "...");
            else if (res >= 0) lv_label_set_text_fmt(v, "Added %d", res);
            else lv_label_set_text(v, "Add");
            if (res >= 0) lv_obj_set_style_bg_color(r, lv_color_hex(0x16302a), LV_PART_MAIN);
            y += LIB_ROW_GAP;
            continue;
        }
        lv_obj_t *box = lv_obj_create(r);
        tb_style_box(box, on ? COL_ACCENT : 0x1a2234, 3);
        lv_obj_set_style_border_width(box, 1, LV_PART_MAIN);
        lv_obj_set_style_border_color(box, lv_color_hex(on ? COL_ACCENT : 0x3a4560), LV_PART_MAIN);
        lv_obj_clear_flag(box, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_size(box, 11, 11);
        lv_obj_set_pos(box, TB_W - 8 - 16, (LIB_ROW_H - 11) / 2);
        if (on) lv_obj_center(icon_label(box, ICON_CHECK, COL_BG_BOTTOM, 0, 0));
        y += LIB_ROW_GAP;
    }
    lv_obj_t *nw = row(s, y, LIB_ROW_H, 0, NULL, add_new_cb, 0, &nm, NULL);
    lv_obj_set_style_bg_opa(nw, 0, LV_PART_MAIN);
    lv_obj_set_style_border_width(nw, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(nw, lv_color_hex(0x2f3b57), LV_PART_MAIN);
    lv_obj_set_style_text_color(nm, lv_color_hex(COL_ACCENT), LV_PART_MAIN);
    lv_label_set_text(nm, "+  New playlist");
}

/* The Add sheet's title and the song line under it: one song (the playing one) or a batch. */
static void add_titles(struct music *st)
{
    if (st->add_many) {
        lv_label_set_text_fmt(st->add_title, st->sel_n == 1 ? "Add %d song to" : "Add %d songs to", st->sel_n);
        lv_label_set_text(st->add_song, "");
        return;
    }
    lv_label_set_text(st->add_title, "Add to playlist");
    const char *t = st->job.tags.title[0] ? st->job.tags.title : st->job.title_ok ? st->job.title : "";
    set_name(st, st->add_song, t);               /* the source text: the title label holds shaped (visual) Arabic */
}

static void add_open(struct music *st)
{
    if (!st->job.path_ok || !lib_ensure(st)) return;          /* no current song file */
    if (!add_panel_build(st)) return;
    struct lib *L = st->lib;
    uint32_t k = 0;
    while (st->job.path[k] && k + 1 < PL_PATH_CAP) { L->song[k] = st->job.path[k]; k++; }
    L->song[k] = 0;
    st->add_many = false;
    add_titles(st);
    lv_obj_clean(st->add_list);
    show(st->add_panel, true);
    lib_bump(st, OP_MEMBERS);
}

/* The batch sheet again (back from New playlist), keeping its "Added n" results. */
static void add_many_reopen(struct music *st)
{
    if (!st->sel_n || !st->lib || !add_panel_build(st)) return;
    add_titles(st);
    lv_obj_clean(st->add_list);
    show(st->add_panel, true);
    lib_bump(st, OP_LIST);
}

/* Batch: the ticked songs (or one held song) -> the Add sheet in batch mode (design 12). */
static void add_many_open(struct music *st)
{
    if (!st->sel_n || !lib_ensure(st) || !add_panel_build(st)) return;
    sysx_log("music: batch add sheet, %d song(s)", st->sel_n);
    st->add_many = true;
    for (int k = 0; k <= PL_MAX; k++) st->lib->many_res[k] = -1;
    add_titles(st);
    lv_obj_clean(st->add_list);
    show(st->add_panel, true);
    lib_bump(st, OP_LIST);
}

static void add_open_cb(lv_event_t *e)
{
    struct music *st = tb_state();
    (void)e;
    if (st) add_open(st);
}

/* New playlist: name + keyboard ------------------------------------------------------------------- */

#define KB_CAP (PL_NAME_CAP - 1)
static const char *const kb_letters[] = {
    "q", "w", "e", "r", "t", "y", "u", "i", "o", "p", "\n",
    "a", "s", "d", "f", "g", "h", "j", "k", "l", "\n",
    "z", "x", "c", "v", "b", "n", "m", "\n",
    "123", " ", "<", "Save", "",
};
static const char *const kb_digits[] = {
    "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "\n",
    "-", "_", "(", ")", "&", "!", "'", ".", ",", "\n",
    "+", "#", "@", "=", "%", "~", "\n",
    "abc", " ", "<", "Save", "",
};

static void new_show(struct music *st)
{
    if (st->new_panel) lv_label_set_text(st->new_name, st->new_buf[0] ? st->new_buf : " ");
}

static void open_new(struct music *st, bool add)
{
    if (!lib_ensure(st) || !new_panel_build(st)) return;
    st->kb_digits = false;
    st->new_add = add;
    st->new_len = 0;
    st->new_buf[0] = 0;
    new_show(st);
    show(st->new_panel, true);
}

static void go_add_wait(struct music *st)              /* the Add sheet, filled when OP_CREATE is done */
{
    if ((!st->add_many && !st->job.path_ok) || !add_panel_build(st)) return;
    add_titles(st);
    lv_obj_clean(st->add_list);
    show(st->add_panel, true);
}

static void new_save(struct music *st)
{
    struct lib *L = st->lib;
    if (!L || L->op || !pl_name_ok(st->new_buf)) return;
    for (uint32_t k = 0; k <= st->new_len; k++) L->op_name[k] = st->new_buf[k];
    L->op_add = st->new_add;
    swap(st, &st->new_panel, st->new_add ? go_add_wait : go_library_wait, 0);
    lib_bump(st, OP_CREATE);
}

static void kb_switch_cb(lv_timer_t *t)
{
    struct music *st = tb_state();
    lv_timer_del(t);
    if (!st) return;
    st->kb_timer = NULL;
    if (st->new_panel) lv_btnmatrix_set_map(st->new_kb, (const char **)(st->kb_digits ? kb_digits : kb_letters));
}

static void kb_cb(lv_event_t *e)
{
    struct music *st = tb_state();
    lv_obj_t *m = lv_event_get_target(e);
    uint16_t id = lv_btnmatrix_get_selected_btn(m);
    if (!st || id == 0xFFFF) return;
    const char *k = lv_btnmatrix_get_btn_text(m, id);
    if (!k) return;
    if (k[0] == 'S' && k[1] == 'a') { new_save(st); return; }
    if ((k[0] == '1' && k[1] == '2') || (k[0] == 'a' && k[1] == 'b')) {
        st->kb_digits = !st->kb_digits;                 /* switch maps outside the matrix's own event */
        if (!st->kb_timer) st->kb_timer = lv_timer_create(kb_switch_cb, 0, NULL);
        return;
    }
    if (k[0] == '<') {
        if (st->new_len) {
            st->new_len--;
            while (st->new_len && ((uint8_t)st->new_buf[st->new_len] & 0xC0) == 0x80) st->new_len--;
        }
    } else if (st->new_len < KB_CAP) {
        char c = k[0];
        if (st->new_len == 0 && c >= 'a' && c <= 'z') c -= 32;   /* Capitalize the first letter */
        st->new_buf[st->new_len++] = c;
    }
    st->new_buf[st->new_len] = 0;
    new_show(st);
}

static void chip_cb(lv_event_t *e)
{
    struct music *st = tb_state();
    if (!st) return;
    const char *t = lv_label_get_text(lv_obj_get_child(lv_event_get_target(e), 0));
    st->new_len = 0;
    while (t[st->new_len] && st->new_len < KB_CAP) { st->new_buf[st->new_len] = t[st->new_len]; st->new_len++; }
    st->new_buf[st->new_len] = 0;
    new_show(st);
}

/* Batch add (design 11-13) ------------------------------------------------------------------------- */

#define PICK_TARGET (-3)                         /* op_idx of an OP_ADD_MANY from the picker (13) */

static bool name_eq(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}

static void copy_name(char *to, const char *from)
{
    uint32_t k = 0;
    while (from[k] && k + 1 < PL_NAME_CAP) { to[k] = from[k]; k++; }
    to[k] = 0;
}

/* Select mode on/off: the list is rebuilt (rows with tick boxes, the bottom bar) once the old one is deleted. */
static void sel_enter(struct music *st)
{
    sysx_log("music: select mode");
    st->sel_mode = true;
    st->pick = false;
    st->sel_n = 0;
    st->sel_pl = PSTR_AUDIO->playlist;
    set_list_view(st, false);
    then(st, go_songs);
}

static void go_pick_back(struct music *st)            /* the picker closed: its playlist again */
{
    struct lib *L = st->lib;
    if (!L) return;
    if (st->pick_fav) { open_playlist(st, -1); return; }
    for (int i = 0; i < L->n; i++) if (name_eq(L->names[i], st->pick_name)) { open_playlist(st, i); return; }
    lib_open(st);
}

static void sel_leave(struct music *st)
{
    sysx_log("music: select mode off");
    bool pick = st->pick;
    st->sel_mode = st->pick = false;
    st->sel_n = 0;
    set_list_view(st, false);
    then(st, pick ? go_pick_back : go_songs);
}

/* Right-column tick button: start select mode; in it, tick the whole page (or untick it if all are ticked). */
static void sel_page_cb(lv_event_t *e)
{
    struct music *st = tb_state();
    (void)e;
    if (!st || sel_busy(st)) return;
    if (!st->sel_mode) { sel_enter(st); return; }
    uint32_t c = list_total(st);
    bool all = true;
    for (uint32_t r = 0; r < LIST_ROWS && st->list_first + r < c; r++)
        if (!(st->pick && (st->list_in >> r & 1)) && sel_find(st, st->list_first + r) < 0) all = false;
    for (uint32_t r = 0; r < LIST_ROWS && st->list_first + r < c; r++) {
        uint32_t i = st->list_first + r;
        int k = sel_find(st, i);
        if (st->pick && (st->list_in >> r & 1)) continue;
        if (all && k >= 0) st->sel[k] = st->sel[--st->sel_n];
        else if (!all && k < 0 && st->sel_n < SEL_MAX) st->sel[st->sel_n++] = (uint16_t)i;
    }
    list_recolor(st);
    list_heading(st);
}

/* Bottom bar: "Add to playlist" opens the batch Add sheet; in the picker "Add n" adds to its playlist. */
static void sel_go_cb(lv_event_t *e)
{
    struct music *st = tb_state();
    (void)e;
    if (!st || !st->sel_n || sel_busy(st)) return;
    if (!st->pick) { add_many_open(st); return; }
    if (!lib_ensure(st)) return;
    struct lib *L = st->lib;
    L->op_fav = st->pick_fav;
    copy_name(L->op_name, st->pick_name);
    L->op_idx = PICK_TARGET;
    lib_bump(st, OP_ADD_MANY);
    if (st->sel_label) lv_label_set_text(st->sel_label, "Adding...");
}

static void go_pick(struct music *st)
{
    sysx_log("music: picker for '%s'", st->pick_name);
    st->sel_mode = st->pick = true;
    st->sel_n = 0;
    st->sel_pl = 0;                              /* the picker lists all songs */
    st->list_first = 0;
    st->pick_count = 0;
    st->list_in = 0;
    set_list_view(st, true);
    if (!st->list_view) st->sel_mode = st->pick = false;   /* no memory for it: stays on Now Playing */
}

/* Playlist screen "+": pick songs from the library to add to this playlist (design 13). */
static void pl_add_songs_cb(lv_event_t *e)
{
    struct music *st = tb_state();
    (void)e;
    if (!st || !st->lib || st->lib->op) return;
    struct lib *L = st->lib;
    st->pick_fav = L->cur_fav;
    copy_name(st->pick_name, L->cur_fav ? "Favorites" : L->cur);
    L->n_hash = 0;
    lib_bump(st, OP_PICK_LOAD);
    swap(st, &st->pl_panel, go_pick, 0);
}

/* --- polling and building ------------------------------------------------------------------------ */

/* After a lib op finished (view task). */
static void lib_done(struct music *st, uint8_t op)
{
    struct lib *L = st->lib;
    if (!L) return;
    switch (op) {
    case OP_LIST: lib_fill(st); break;               /* the fill functions do nothing for a closed screen */
    case OP_ROWS: pl_fill(st); break;
    case OP_RESOLVE: pl_resolved(st); break;
    case OP_DELETE: lib_fill(st); break;
    case OP_CREATE:
        if (st->add_many && L->op_add)           /* batch: the new list's row shows how many were added */
            for (int i = 0; i < L->n; i++)
                if (name_eq(L->names[i], L->op_name)) L->many_res[i + 1] = (int16_t)L->added;
        add_fill(st);
        lib_fill(st);
        break;
    case OP_MEMBERS: case OP_TOGGLE:
        add_fill(st);
        lib_fill(st);
        break;
    case OP_ADD_MANY:
        sysx_log("music: batch add to '%s' done, %d new", L->op_fav ? "Favorites" : L->op_name, L->added);
        if (L->op_idx == PICK_TARGET) { sel_leave(st); break; }   /* the picker (13): back to the playlist */
        L->many_res[L->op_idx + 1] = (int16_t)L->added;
        add_fill(st);
        lib_fill(st);
        break;
    case OP_PICK_LOAD:
        st->list_want = true;                    /* reload the page: now with "already in" ticks */
        break;
    default: break;
    }
}

static bool lib_panel_build(struct music *st)
{
    if (st->lib_panel) return true;
    if (!mem_ok(MEM_PANEL)) { low_mem(st); return false; }
    lv_obj_t *root = st->root;
    st->lib_panel = panel(root, 0, COL_BG_BOTTOM, 0);
    header(st->lib_panel, "LIBRARY", lib_back_cb, 0);
    st->lib_scroll = lv_obj_create(st->lib_panel);
    tb_style_box(st->lib_scroll, COL_BG_BOTTOM, 0);
    lv_obj_add_flag(st->lib_scroll, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(st->lib_scroll, LV_DIR_VER);
    lv_obj_set_size(st->lib_scroll, TB_W, TB_H - LIB_LIST_Y);
    lv_obj_set_pos(st->lib_scroll, 0, LIB_LIST_Y);

    return true;
}

static bool pl_panel_build(struct music *st)
{
    if (st->pl_panel) return true;
    if (!mem_ok(MEM_PANEL)) { low_mem(st); return false; }
    lv_obj_t *root = st->root;
    st->pl_panel = panel(root, 0, COL_BG_BOTTOM, 0);
    yp3_style_color(st->pl_panel, LV_STYLE_BG_GRAD_COLOR, lv_color_hex(COL_BG_BOTTOM), LV_PART_MAIN);
    yp3_style_num(st->pl_panel, LV_STYLE_BG_GRAD_DIR, GRAD_VER, LV_PART_MAIN);
    lv_obj_set_style_bg_color(st->pl_panel, lv_color_hex(0x1d2a4a), LV_PART_MAIN);
    header(st->pl_panel, "", lib_back_cb, 0);
    st->pl_more = lv_obj_get_parent(button(st->pl_panel, 78, 0, 24, HEADER_H, 0, 4, pl_more_cb, 0, NULL, ICON_MORE, COL_DIM));
    button(st->pl_panel, 54, 0, 24, HEADER_H, 0, 4, pl_add_songs_cb, 0, NULL, ICON_PLUS, COL_ACCENT);   /* add songs (13) */
    tile_icon(st->pl_panel, 6, 19, 22, 0x3b82f6, ICON_MUSIC);
    st->pl_title = lv_label_create(st->pl_panel);
    lv_obj_set_style_text_font(st->pl_title, &lv_font_montserrat_16, LV_PART_MAIN);
    lv_label_set_long_mode(st->pl_title, LABEL_DOT);
    lv_obj_set_width(st->pl_title, TB_W - 36);
    lv_obj_set_pos(st->pl_title, 32, 17);
    st->pl_sub = small_label(st->pl_panel, 32, 33, TB_W - 36, TEXT_LEFT, COL_DIM);
    lv_obj_t *play = tb_button(st->pl_panel, "Play", COL_ACCENT, 58, 17, NULL);
    lv_obj_set_style_radius(play, 9, LV_PART_MAIN);
    lv_obj_set_style_text_font(play, tb_font_small(), LV_PART_MAIN);
    lv_obj_set_style_text_color(play, lv_color_hex(COL_BG_BOTTOM), LV_PART_MAIN);
    lv_obj_set_pos(play, 4, 49);
    lv_obj_add_event_cb(play, pl_play_cb, LV_EVENT_CLICKED, (void *)0);
    lv_obj_t *shuf = tb_button(st->pl_panel, "Shuffle", 0x1c2436, 58, 17, NULL);
    lv_obj_set_style_radius(shuf, 9, LV_PART_MAIN);
    lv_obj_set_style_text_font(shuf, tb_font_small(), LV_PART_MAIN);
    lv_obj_set_pos(shuf, TB_W - 4 - 58, 49);
    lv_obj_add_event_cb(shuf, pl_play_cb, LV_EVENT_CLICKED, (void *)1);
    for (int r = 0; r < PL_ROWS; r++) {
        lv_obj_t *box = lv_obj_create(st->pl_panel);
        tb_style_box(box, 0x1a2234, 5);
        lv_obj_set_style_bg_color(box, lv_color_hex(0x2f3b57), LV_PART_MAIN | LV_STATE_PRESSED);
        lv_obj_set_size(box, TB_W - 26, 19);
        lv_obj_set_pos(box, 4, 70 + r * 22);
        lv_obj_add_flag(box, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(box, pl_row_cb, LV_EVENT_CLICKED, (void *)(intptr_t)r);
        st->pl_num[r] = small_label(box, 2, 2, 16, TEXT_RIGHT, COL_FAINT);
        st->pl_row[r] = lv_label_create(box);
        lv_obj_set_style_text_color(st->pl_row[r], lv_color_hex(COL_TEXT), LV_PART_MAIN);
        lv_label_set_long_mode(st->pl_row[r], LABEL_CLIP);
        lv_obj_set_width(st->pl_row[r], TB_W - 26 - 24);
        lv_obj_set_pos(st->pl_row[r], 21, 2);
    }
    button(st->pl_panel, TB_W - 20, 70, 20, 42, 0, 6, pl_page_cb, -1, NULL, ICON_UP, COL_DIM);
    button(st->pl_panel, TB_W - 20, 114, 20, 42, 0, 6, pl_page_cb, 1, NULL, ICON_DOWN, COL_DIM);
    st->pl_menu = lv_obj_create(st->pl_panel);                  /* "..." options: delete */
    tb_style_box(st->pl_menu, COL_PANEL, 6);
    lv_obj_set_size(st->pl_menu, 70, 24);
    lv_obj_set_pos(st->pl_menu, TB_W - 74, 16);
    lv_obj_t *del = tb_button(st->pl_menu, "Delete", 0xc0392b, 62, 17, NULL);
    lv_obj_set_style_text_font(del, tb_font_small(), LV_PART_MAIN);
    lv_obj_set_pos(del, 4, 3);
    lv_obj_add_event_cb(del, pl_delete_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_add_flag(st->pl_menu, LV_OBJ_FLAG_HIDDEN);

    return true;
}

static bool add_panel_build(struct music *st)
{
    if (st->add_panel) return true;
    if (!mem_ok(MEM_PANEL)) { low_mem(st); return false; }
    lv_obj_t *root = st->root;
    st->add_panel = panel(root, 44, COL_PANEL, 10);
    lv_obj_t *hd = lv_obj_create(st->add_panel);
    tb_style_box(hd, 0x3a4560, 2);
    lv_obj_set_size(hd, 20, 3);
    lv_obj_set_pos(hd, (TB_W - 20) / 2, 4);
    button(st->add_panel, TB_W - 24, 2, 22, 16, 0, 4, lib_back_cb, 0, NULL, ICON_TIMES, COL_DIM);
    lv_obj_t *at = lv_label_create(st->add_panel);
    lv_obj_set_style_text_font(at, &lv_font_montserrat_16, LV_PART_MAIN);
    lv_obj_set_style_text_color(at, lv_color_hex(COL_TEXT), LV_PART_MAIN);
    lv_label_set_text(at, "Add to playlist");
    st->add_title = at;
    lv_obj_set_pos(at, 6, 8);
    st->add_song = small_label(st->add_panel, 6, 25, TB_W - 12, TEXT_LEFT, COL_DIM);
    lv_label_set_long_mode(st->add_song, LABEL_DOT);
    st->add_list = lv_obj_create(st->add_panel);
    tb_style_box(st->add_list, COL_PANEL, 0);
    lv_obj_add_flag(st->add_list, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(st->add_list, LV_DIR_VER);
    lv_obj_set_size(st->add_list, TB_W, TB_H - 44 - 40);
    lv_obj_set_pos(st->add_list, 0, 40);

    return true;
}

static bool new_panel_build(struct music *st)
{
    if (st->new_panel) return true;
    if (!mem_ok(MEM_PANEL)) { low_mem(st); return false; }
    lv_obj_t *root = st->root;
    st->new_panel = panel(root, 0, COL_BG_BOTTOM, 0);
    header(st->new_panel, "NEW PLAYLIST", lib_back_cb, 0);
    lv_obj_t *field = lv_obj_create(st->new_panel);
    tb_style_box(field, 0x1a2234, 5);
    lv_obj_set_style_border_width(field, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(field, lv_color_hex(COL_ACCENT), LV_PART_MAIN);
    lv_obj_set_size(field, TB_W - 8, 20);
    lv_obj_set_pos(field, 4, 17);
    lv_obj_clear_flag(field, LV_OBJ_FLAG_CLICKABLE);
    st->new_name = lv_label_create(field);
    lv_obj_set_style_text_font(st->new_name, &lv_font_montserrat_16, LV_PART_MAIN);
    lv_obj_set_style_text_color(st->new_name, lv_color_hex(COL_TEXT), LV_PART_MAIN);
    lv_label_set_long_mode(st->new_name, LABEL_CLIP);
    lv_obj_set_width(st->new_name, TB_W - 14);
    lv_obj_set_pos(st->new_name, 4, 1);
    static const char *const chips[3] = { "Gym", "Chill", "Arabic" };
    for (int i = 0; i < 3; i++) {
        lv_obj_t *c = tb_button(st->new_panel, chips[i], 0x1c2436, 38, 14, NULL);
        lv_obj_set_style_radius(c, 7, LV_PART_MAIN);
        lv_obj_set_style_text_font(c, tb_font_small(), LV_PART_MAIN);
        lv_obj_set_style_text_color(c, lv_color_hex(COL_DIM), LV_PART_MAIN);
        lv_obj_set_pos(c, 4 + i * 41, 40);
        lv_obj_add_event_cb(c, chip_cb, LV_EVENT_CLICKED, NULL);
    }
    st->new_kb = lv_btnmatrix_create(st->new_panel);
    lv_btnmatrix_set_map(st->new_kb, (const char **)kb_letters);
    lv_obj_set_size(st->new_kb, TB_W - 4, TB_H - 58 - 2);
    lv_obj_set_pos(st->new_kb, 2, 58);
    tb_style_keypad(st->new_kb);
    yp3_style_num(st->new_kb, LV_STYLE_PAD_ROW, 2, LV_PART_MAIN);
    yp3_style_num(st->new_kb, LV_STYLE_PAD_COLUMN, 1, LV_PART_MAIN);
    lv_obj_set_style_text_font(st->new_kb, tb_font_small(), LV_PART_ITEMS);
    lv_obj_add_event_cb(st->new_kb, kb_cb, LV_EVENT_VALUE_CHANGED, NULL);
    return true;
}
