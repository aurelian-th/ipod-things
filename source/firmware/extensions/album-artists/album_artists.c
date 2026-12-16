/* SPDX-License-Identifier: GPL-3.0-only */

/* Owned MediaBrowser and cloned Artists screen grouped by Album Artist
 * (TPE2) with Track Artist (TPE1) fallback, TSO2/TSOP sort-tag ordering,
 * jump letters, and album-artist subtitles on album drill-down. */

#include "album_artists.h"
#include "album_artist.h"
#include "album_artists_index.h"
#include "ext.h"
#include "osos-2.0.5.h"
#include "screen.h"
#include <stddef.h>
#include <stdint.h>

struct browser_context {
    void *browser, *track_data;
    /* Non-owning control block; model destruction clears this context. */
    void *model_reference;
};

struct artwork_model {
    uint8_t native[LibraryBrowser_bytes];
    /* Native artwork cache can outlive the screen that owns this browser. */
    void *owner_reference;
};

#define ARTWORK_MODEL_OWNERSHIP 0x80

static struct browser_context contexts[4];
static void *artwork_model_reference;
static unsigned custom_artwork_providers;
static const uint16_t unknown[] = {'U', 'n', 'k', 'n', 'o', 'w', 'n'};

_Static_assert(sizeof(struct artist_group) == 20, "Artist group layout");
_Static_assert(sizeof(struct artwork_model) == LibraryBrowser_bytes + 4, "Artwork model layout");

static void release_native(void *allocation)
{
    if (allocation)
        Heap_Free(allocation);
}

static struct browser_context *context_for(const void *browser)
{
    for (unsigned i = 0; i < 4; i++)
        if (browser && contexts[i].browser == browser)
            return &contexts[i];
    return NULL;
}

static int owns_model(const void *model)
{
    const struct browser_context *context =
        model ? context_for(RV_FIELD(model, LibraryBrowser_browser, void *)) : NULL;
    return context && context->model_reference &&
           LibraryModelRef_Get((void *)&context->model_reference) == model;
}

static int model_ref_unique(void *reference)
{
    const uint32_t *block = *(const uint32_t *const *)reference;
    return block && block[1] == 1;
}

static void *track_data_of(void *browser)
{
    void *owner = MediaBrowser_GetOwner(browser);
    return owner ? RV_FIELD(owner, MediaBrowser_track_data, void *) : NULL;
}

static uint32_t token_view(void *track_data, uint32_t token, const uint16_t **text)
{
    uint32_t bytes = 0;
    *text = NULL;
    if (!token || !track_data)
        return 0;
    void *raw = NULL;
    if (StringCache_GetTokenView((uint8_t *)track_data + TrackData_artist_cache, token, &raw,
                                 &bytes))
        return 0;
    *text = (const uint16_t *)raw;
    return bytes / 2;
}

static uint32_t resolved_artist_token(const void *record)
{
    void *td = RV_FIELD(record, MediaRecord_track_data, void *);
    const uint16_t *text;
    uint32_t token = album_artist_token(record);
    if (token && token_view(td, token, &text))
        return token;
    token = RV_FIELD(record, MediaRecord_artist_token, uint32_t);
    return token && token_view(td, token, &text) ? token : 0;
}

static uint32_t artist_name_view(void *track_data, uint32_t token, const uint16_t **text)
{
    uint32_t units = token_view(track_data, token, text);
    if (!units) {
        *text = unknown;
        units = sizeof(unknown) / sizeof(*unknown);
    }
    return units;
}

static int compare_artist_names(void *track_data, uint32_t a, uint32_t b)
{
    if (a == b)
        return 0;
    const uint16_t *left, *right;
    uint32_t left_units = artist_name_view(track_data, a, &left);
    uint32_t right_units = artist_name_view(track_data, b, &right);
    return SongText_CompareUtf16(NULL, left, left_units, right, right_units);
}

static uint32_t artist_sort_view(void *track_data, const void *record, const uint16_t **text)
{
    uint32_t token = album_artist_token(record);
    int has_album_artist = token && token_view(track_data, token, text);
    uint32_t sort_token = album_artist_sort_token(record, has_album_artist);
    uint32_t units = token_view(track_data, sort_token, text);
    if (units)
        return units;
    return artist_name_view(track_data, resolved_artist_token(record), text);
}

static int compare_track_artists(void *track_data, const struct album_artist_track *a,
                                 const struct album_artist_track *b)
{
    return compare_artist_names(track_data, a->token, b->token);
}

struct track_source {
    struct MediaList *list;
    void *order;
};

static void *source_entry(const struct track_source *source, uint32_t index)
{
    if (source->order) {
        void **entries = (void **)((uint8_t *)source->order + MediaOrder_entries);
        return entries[index];
    }
    return MediaList_GetEntryByOrderIndex(source->list, 6, 0, index);
}

struct group_sort_context {
    void *track_data;
    struct artist_group *rows;
    struct track_source source;
};

static int compare_group_order(void *opaque, const struct album_artist_track *a,
                               const struct album_artist_track *b)
{
    struct group_sort_context *context = opaque;
    if (context->source.order)
        return (a->order > b->order) - (a->order < b->order);
    const void *rec_a = RV_FIELD(source_entry(&context->source, a->order), MediaEntry_song_record,
                                 void *);
    const void *rec_b = RV_FIELD(source_entry(&context->source, b->order), MediaEntry_song_record,
                                 void *);
    const uint16_t *left, *right;
    uint32_t left_units = artist_sort_view(context->track_data, rec_a, &left);
    uint32_t right_units = artist_sort_view(context->track_data, rec_b, &right);
    int result = SongText_CompareUtf16(NULL, left, left_units, right, right_units);
    return result ? result
                  : compare_artist_names(context->track_data, context->rows[a->group_index].token,
                                         context->rows[b->group_index].token);
}

static uint16_t artist_letter(void *track_data, const void *record)
{
    const uint16_t *text;
    uint32_t units = artist_sort_view(track_data, record, &text);
    while (units && *text <= ' ') {
        text++;
        units--;
    }
    if (!units)
        return '#';
    for (uint16_t letter = 'A'; letter <= 'Z'; letter++)
        if (!SongText_CompareUtf16(NULL, text, 1, &letter, 1))
            return letter;
    return *text < 0x80 || (*text >= 0xd800 && *text <= 0xdfff) ? '#' : *text;
}

static uint32_t group_count(const void *browser)
{
    return (RV_FIELD(browser, MediaBrowser_artists + 4, uintptr_t) -
            RV_FIELD(browser, MediaBrowser_artists, uintptr_t)) /
           sizeof(struct artist_group);
}

static void clear_groups(void *browser)
{
    MediaBrowser_ClearArtists(browser);
    MediaBrowser_ClearAlbums(browser);
    MediaBrowser_ClearSongs(browser);
    /* Native clear retains vector capacity; release owned browser vectors too. */
    const uint32_t vectors[2] = {MediaBrowser_artists, MediaBrowser_albums};
    for (unsigned i = 0; i < 2; i++) {
        release_native(RV_FIELD(browser, vectors[i], void *));
        for (unsigned j = 0; j < 3; j++)
            RV_FIELD(browser, vectors[i] + j * 4, void *) = NULL;
    }
    RV_FIELD(browser, MediaBrowser_artist_count, uint32_t) = 0;
}

void album_artists_invalidate(void *track_data)
{
    for (unsigned i = 0; i < 4; i++) {
        struct browser_context *context = &contexts[i];
        if (!context->browser || context->track_data != track_data)
            continue;
        clear_groups(context->browser);
        RV_FIELD(context->browser, MediaBrowser_active_list, void *) = NULL;
        context->track_data = NULL;
    }
}

static void build_group_rows(void *browser, void *track_data, struct album_artist_track *tracks,
                             uint32_t used, struct artist_group *rows,
                             const struct track_source *source)
{
    uint32_t group = 0, last_album = 0, previous_token = 0;
    struct artist_group *row = NULL;
    for (uint32_t i = 0; i < used; i++) {
        struct album_artist_track track = tracks[i];
        if (!i || compare_artist_names(track_data, previous_token, track.token)) {
            row = &rows[group];
            *row = (struct artist_group){track.token, 0, NULL, 0, 0};
            tracks[group] = (struct album_artist_track){.group_index = group, .order = track.order};
            group++;
            last_album = 0;
        }
        previous_token = track.token;
        void *record = RV_FIELD(source_entry(source, track.order), MediaEntry_song_record, void *);
        uint32_t album = RV_FIELD(record, MediaRecord_album_token, uint32_t);
        if (!album || album == last_album)
            continue;
        last_album = album;
        row->albums++;
        if (row->artwork_count == 10)
            continue;
        uint32_t artwork = MediaBrowser_GetRecordArtworkId(MediaBrowser_GetOwner(browser), record);
        if (artwork && !row->artwork)
            row->artwork = Heap_AllocateZeroed(10 * sizeof(*row->artwork));
        if (artwork && row->artwork)
            row->artwork[row->artwork_count++] = artwork;
    }
}

static void build_group_jumps(void *track_data, const struct artist_group *rows,
                              const struct album_artist_track *tracks, uint32_t groups,
                              const uint32_t *native_jump, uint32_t *tokens, uint32_t *jump,
                              const struct track_source *source)
{
    jump[0] = 0;
    for (uint32_t i = 0; i < groups; i++) {
        tokens[i] = rows[tracks[i].group_index].token;
        void *record = RV_FIELD(source_entry(source, tracks[i].order), MediaEntry_song_record, void *);
        uint16_t letter = native_jump ? album_artist_jump_letter(native_jump, tracks[i].order)
                                      : artist_letter(track_data, record);
        if (!jump[0] || (uint16_t)jump[jump[0] * 2 - 1] != letter) {
            jump[jump[0] * 2 + 1] = letter;
            jump[jump[0] * 2 + 2] = i;
            jump[0]++;
        }
    }
    jump[jump[0] * 2 + 1] = 0;
    jump[jump[0] * 2 + 2] = UINT32_MAX;
}

static uint32_t collect_album_runs(void *browser, const struct track_source *source, uint32_t count,
                                   struct album_artist_track *tracks, uint32_t capacity)
{
    uint32_t used = 0, previous_artist = 0, previous_album = 0;
    for (uint32_t i = 0; i < count; i++) {
        struct MediaEntry *entry = source_entry(source, i);
        if (!entry)
            continue;
        void *record = RV_FIELD(entry, MediaEntry_song_record, void *);
        if (!record || !MediaBrowser_EvaluateEntryFilters(browser, entry, NULL))
            continue;
        uint32_t artist = resolved_artist_token(record);
        uint32_t album = RV_FIELD(record, MediaRecord_album_token, uint32_t);
        if (used && artist == previous_artist && album == previous_album)
            continue;
        if (tracks) {
            if (used == capacity)
                return 0;
            tracks[used] = (struct album_artist_track){.token = artist, .order = i};
        }
        previous_artist = artist;
        previous_album = album;
        used++;
    }
    return used;
}

static uint32_t build_groups(void *browser)
{
    if (RV_FIELD(browser, MediaBrowser_artist_tokens, void *))
        return group_count(browser);
    struct browser_context *context = context_for(browser);
    void *track_data = track_data_of(browser);
    context->track_data = track_data;
    struct MediaList *list = MediaBrowser_GetCurrentList(browser);
    if (!track_data || !list)
        return 0;
    void *root = RV_FIELD(list, MediaList_root, void *);
    if (!root)
        return 0;
    /* Core widens the root track count to 32 bits at MediaEntry_groups (core/memory/trackcount.c). */
    uint32_t count = RV_FIELD(root, MediaEntry_groups, uint32_t);
    if (!count)
        return 0;

    void *order = RV_FIELD(list, MediaList_order_index + AlbumArtist_order_mode * 4, void *);
    if (order && (RV_FIELD(order, MediaOrder_count, uint32_t) != count ||
                  RV_FIELD(order, MediaOrder_capacity, uint32_t) < count))
        order = NULL;
    const uint32_t *native_jump =
        order ? RV_FIELD(list, MediaList_jump_index + AlbumArtist_order_mode * 4, const uint32_t *)
              : NULL;
    if (!album_artist_valid_jumps(native_jump, count))
        native_jump = NULL;

    TrackData_AcquireStringCaches(track_data);
    struct track_source source = {list, order};
    uint32_t runs = collect_album_runs(browser, &source, count, NULL, 0);
    struct album_artist_track *tracks = runs ? Heap_AllocateZeroed(runs * sizeof(*tracks)) : NULL;
    uint32_t used = tracks ? collect_album_runs(browser, &source, count, tracks, runs) : 0;
    if (!used) {
        TrackData_ReleaseStringCaches(track_data);
        release_native(tracks);
        return 0;
    }
    album_artist_sort(tracks, used, compare_track_artists, track_data);
    uint32_t groups = 0;
    for (uint32_t i = 0; i < used; i++)
        if (!i || compare_artist_names(track_data, tracks[i - 1].token, tracks[i].token))
            groups++;

    struct artist_group *rows = groups ? Heap_AllocateZeroed(groups * sizeof(*rows)) : NULL;
    uint32_t *tokens = groups ? Heap_AllocateZeroed(groups * sizeof(*tokens)) : NULL;
    uint32_t *jump = groups ? Heap_AllocateZeroed((groups * 2 + 3) * sizeof(*jump)) : NULL;
    if (!rows || !tokens || !jump) {
        release_native(rows);
        release_native(tokens);
        release_native(jump);
        TrackData_ReleaseStringCaches(track_data);
        release_native(tracks);
        return 0;
    }
    build_group_rows(browser, track_data, tracks, used, rows, &source);
    struct group_sort_context sort = {track_data, rows, source};
    album_artist_sort(tracks, groups, compare_group_order, &sort);
    build_group_jumps(track_data, rows, tracks, groups, native_jump, tokens, jump, &source);
    album_artist_reorder(rows, tracks, groups);

    release_native(RV_FIELD(browser, MediaBrowser_artists, void *));
    RV_FIELD(browser, MediaBrowser_artists, struct artist_group *) = rows;
    RV_FIELD(browser, MediaBrowser_artists + 4, struct artist_group *) = rows + groups;
    RV_FIELD(browser, MediaBrowser_artists + 8, struct artist_group *) = rows + groups;
    RV_FIELD(browser, MediaBrowser_artist_tokens, uint32_t *) = tokens;
    RV_FIELD(browser, MediaBrowser_artist_jump, uint32_t *) = jump;
    RV_FIELD(browser, MediaBrowser_artist_count, uint32_t) = groups;
    TrackData_ReleaseStringCaches(track_data);
    release_native(tracks);
    return groups;
}

uint32_t album_artists_build_hook(uint32_t browser_arg, const void *next)
{
    void *browser = (void *)(uintptr_t)browser_arg;
    if (!context_for(browser))
        return api->hook_next(next, browser_arg, 0, 0, 0, 0, 0);
    return build_groups(browser);
}

uint32_t album_artists_read_name_hook(uint32_t browser_arg, uint32_t index_arg, uint32_t out_arg,
                                      const void *next)
{
    void *browser = (void *)(uintptr_t)browser_arg;
    if (!context_for(browser))
        return api->hook_next(next, browser_arg, index_arg, out_arg, 0, 0, 0);
    uint16_t *out = (uint16_t *)(uintptr_t)out_arg;
    int index = (int)index_arg;
    out[0] = 0;
    if (index < 0 || (uint32_t)index >= group_count(browser))
        return (uint32_t)-50;
    struct artist_group *rows = RV_FIELD(browser, MediaBrowser_artists, struct artist_group *);
    void *track_data = track_data_of(browser);
    TrackData_AcquireStringCaches(track_data);
    const uint16_t *text;
    uint32_t units = artist_name_view(track_data, rows[index].token, &text);
    if (units > 255)
        units = 255;
    if (units && text[units - 1] >= 0xd800 && text[units - 1] <= 0xdbff)
        units--;
    out[0] = (uint16_t)units;
    for (uint32_t i = 0; i < units; i++)
        out[i + 1] = text[i];
    TrackData_ReleaseStringCaches(track_data);
    return 0;
}

uint32_t album_artists_read_letter_hook(uint32_t browser_arg, uint32_t index_arg, uint32_t out_arg,
                                        const void *next)
{
    void *browser = (void *)(uintptr_t)browser_arg;
    if (!context_for(browser))
        return api->hook_next(next, browser_arg, index_arg, out_arg, 0, 0, 0);
    uint16_t *out = (uint16_t *)(uintptr_t)out_arg;
    int index = (int)index_arg;
    out[0] = 0;
    if (index < 0 || (uint32_t)index >= group_count(browser))
        return (uint32_t)-50;
    const uint32_t *jump = RV_FIELD(browser, MediaBrowser_artist_jump, const uint32_t *);
    out[0] = 1;
    out[1] = album_artist_jump_letter(jump, (uint32_t)index);
    return 0;
}

uint32_t album_artists_filter_compare_hook(uint32_t entry_arg, uint32_t left, uint32_t left_units,
                                           uint32_t right, const void *next, uint32_t right_units)
{
    void *browser = (uint8_t *)(uintptr_t)right - MediaBrowser_filter_text;
    if (!context_for(browser))
        return api->hook_next(next, 0, left, left_units, right, right_units, 0);
    int index = RV_FIELD(browser, MediaBrowser_selected_artist, int);
    if (index < 0)
        return 0;
    const void *entry = (const void *)(uintptr_t)entry_arg;
    const void *record = entry ? RV_FIELD(entry, MediaEntry_song_record, const void *) : NULL;
    if ((uint32_t)index >= group_count(browser) || !record)
        return 1;
    struct artist_group *rows = RV_FIELD(browser, MediaBrowser_artists, struct artist_group *);
    return compare_artist_names(track_data_of(browser), rows[index].token,
                                resolved_artist_token(record)) != 0;
}

enum {
    ALBUM_FLAG_COMPILATION = 1u,
    ALBUM_FLAG_PLACEHOLDER = 2u,
    ALBUM_ONLY_FLAGS = ALBUM_FLAG_COMPILATION | ALBUM_FLAG_PLACEHOLDER,
    MEDIA_FIELD_COMPILATION = 0x80000000u,
    KEY_NO_ARTIST = 0xffffffffu,
};

struct album_row {
    uint32_t token, artist, display_artist, artwork, tracks, flags;
};

_Static_assert(sizeof(struct album_row) == AlbumGroup_bytes, "Album group layout");

static uint32_t *album_row_index;
static uint32_t album_row_index_slots, album_row_index_used;
static int album_regrouped;

static void drop_album_row_index(void)
{
    if (album_row_index)
        api->free(self, album_row_index);
    album_row_index = NULL;
    album_row_index_slots = 0;
    album_row_index_used = 0;
}

static uint8_t record_album_flags(const void *record)
{
    return (uint8_t)(((RV_FIELD(record, MediaRecord_flags_15, uint8_t) & 2u) >> 1) |
                     ((RV_FIELD(record, MediaRecord_flags_8f, uint8_t) >> 7) << 1));
}

static int album_only(uint8_t flags)
{
    return (flags & ALBUM_ONLY_FLAGS) || !album_artist_imported();
}

static uint32_t album_key_artist(const void *record, uint8_t flags)
{
    if (album_only(flags))
        return 0;
    uint32_t artist = resolved_artist_token(record);
    return artist ? artist : KEY_NO_ARTIST;
}

static uint32_t album_row_key(const struct album_row *row)
{
    if (album_only((uint8_t)row->flags))
        return 0;
    return row->artist ? row->artist : KEY_NO_ARTIST;
}

static int album_row_matches(const struct album_row *row, uint32_t album, uint32_t artist)
{
    return row->token == album && album_row_key(row) == artist;
}

static uint32_t album_slot_of(uint32_t album, uint32_t artist)
{
    return ((album * 0x9e3779b1u) ^ (artist * 0x85ebca6bu)) & (album_row_index_slots - 1);
}

static struct album_row *find_album_row(struct album_row *rows, uint32_t album, uint32_t artist)
{
    if (!album_row_index)
        return NULL;
    for (uint32_t slot = album_slot_of(album, artist);;
         slot = (slot + 1) & (album_row_index_slots - 1)) {
        uint32_t entry = album_row_index[slot];
        if (!entry)
            return NULL;
        if (album_row_matches(&rows[entry - 1], album, artist))
            return &rows[entry - 1];
    }
}

static void put_album_row(uint32_t row, uint32_t album, uint32_t artist)
{
    uint32_t slot = album_slot_of(album, artist);
    while (album_row_index[slot])
        slot = (slot + 1) & (album_row_index_slots - 1);
    album_row_index[slot] = row + 1;
    album_row_index_used++;
}

static void index_album_row(struct album_row *rows, uint32_t count)
{
    if (count * 4 > album_row_index_slots * 3) {
        uint32_t slots = 64;
        while (count * 4 > slots * 3)
            slots *= 2;
        drop_album_row_index();
        uint32_t *grown = api->alloc(self, slots * sizeof(*grown));
        if (!grown)
            return;
        for (uint32_t i = 0; i < slots; i++)
            grown[i] = 0;
        album_row_index = grown;
        album_row_index_slots = slots;
        for (uint32_t i = 0; i + 1 < count; i++)
            put_album_row(i, rows[i].token, album_row_key(&rows[i]));
    }
    put_album_row(count - 1, rows[count - 1].token, album_row_key(&rows[count - 1]));
}

RV_ARM int album_artists_album_group(void *browser, void *callback, uint32_t field_low,
                                     uint32_t field_high, uint32_t index, struct MediaEntry *entry,
                                     void *record, int first)
{
    if (!album_artist_imported())
        return MediaBrowser_AccumulateAlbumGroup(browser, callback, field_low, field_high, index,
                                                 entry, record, first);
    struct album_row *begin = RV_FIELD(browser, MediaBrowser_albums, struct album_row *);
    struct album_row *end = RV_FIELD(browser, MediaBrowser_albums_end, struct album_row *);
    if (first) {
        if (begin != end)
            return 0;
        drop_album_row_index();
        album_regrouped = 0;
    }
    uint8_t flags = record_album_flags(record);
    if (field_low == MEDIA_FIELD_COMPILATION && !field_high && !(flags & ALBUM_FLAG_COMPILATION))
        return 0;
    uint32_t album = RV_FIELD(record, MediaRecord_album_token, uint32_t);
    if (!album)
        return 1;
    uint32_t artist = album_key_artist(record, flags);
    struct album_row *row = (begin != end && album_row_matches(&end[-1], album, artist))
                                ? &end[-1]
                                : find_album_row(begin, album, artist);
    if (row ? row != &end[-1] : (begin != end && end[-1].token == album))
        album_regrouped = 1;
    if (!row) {
        struct album_row added = {
            .token = album,
            .artist = resolved_artist_token(record),
            .display_artist = 0,
            .artwork = MediaBrowser_GetRecordArtworkId(MediaBrowser_GetOwner(browser), record),
            .tracks = 0,
            .flags = flags,
        };
        AlbumGroupVector_Append((uint8_t *)browser + MediaBrowser_albums, &added);
        begin = RV_FIELD(browser, MediaBrowser_albums, struct album_row *);
        end = RV_FIELD(browser, MediaBrowser_albums_end, struct album_row *);
        if (begin == end)
            return 1;
        index_album_row(begin, (uint32_t)(end - begin));
        row = &end[-1];
    }
    row->tracks++;
    return 1;
}

static void match_album_jump_table(void *browser)
{
    struct album_row *begin = RV_FIELD(browser, MediaBrowser_albums, struct album_row *);
    uint32_t rows =
        (uint32_t)(RV_FIELD(browser, MediaBrowser_albums_end, struct album_row *) - begin);
    if (!album_regrouped && RV_FIELD(browser, MediaBrowser_album_count, uint32_t) == rows)
        return;
    RV_FIELD(browser, MediaBrowser_album_count, uint32_t) = rows;
    release_native(RV_FIELD(browser, MediaBrowser_album_jump, void *));
    RV_FIELD(browser, MediaBrowser_album_jump, void *) = NULL;
}

uint32_t album_artists_album_build_hook(uint32_t browser_arg, uint32_t unused, uint32_t field_low,
                                        uint32_t field_high, const void *next, uint32_t callback)
{
    void *browser = (void *)(uintptr_t)browser_arg;
    int built = RV_FIELD(browser, MediaBrowser_album_tokens, void *) != NULL;
    uint32_t result = api->hook_next(next, browser_arg, unused, field_low, field_high, callback, 0);
    drop_album_row_index();
    if (!result && !built && RV_FIELD(browser, MediaBrowser_album_tokens, void *)) {
        match_album_jump_table(browser);
        album_regrouped = 0;
    }
    return result;
}

uint32_t album_artists_album_filter_compare_hook(uint32_t entry_arg, uint32_t left,
                                                 uint32_t left_units, uint32_t right,
                                                 const void *next, uint32_t right_units)
{
    uint32_t result = api->hook_next(next, 0, left, left_units, right, right_units, 0);
    if (result || !album_artist_imported())
        return result;
    void *browser = (uint8_t *)(uintptr_t)right - MediaBrowser_album_filter_text;
    int selected = RV_FIELD(browser, MediaBrowser_selected_album, int);
    struct album_row *begin = RV_FIELD(browser, MediaBrowser_albums, struct album_row *);
    struct album_row *end = RV_FIELD(browser, MediaBrowser_albums_end, struct album_row *);
    const void *entry = (const void *)(uintptr_t)entry_arg;
    const void *record = entry ? RV_FIELD(entry, MediaEntry_song_record, const void *) : NULL;
    if (selected < 0 || selected >= end - begin || !record)
        return 0;
    const struct album_row *row = &begin[selected];
    uint32_t album = RV_FIELD(record, MediaRecord_album_token, uint32_t);
    uint8_t flags = record_album_flags(record);
    if (row->token != album || (flags & ALBUM_FLAG_PLACEHOLDER))
        return 0;
    return !album_row_matches(row, album, album_key_artist(record, flags));
}

uint32_t album_artists_order_mode_hook(uint32_t browser_arg, const void *next)
{
    uint32_t mode = api->hook_next(next, browser_arg, 0, 0, 0, 0, 0);
    if (!album_artist_imported() || (mode != 6 && mode != 9))
        return mode;
    void *browser = (void *)(uintptr_t)browser_arg;
    /* When browsing or playing a selected album from Cover Flow, Album Artists,
     * Artists, or Genres, Artist/Genre order (6/9) sorts by track artist before
     * disc/track number and pushes featured-artist tracks to the bottom. Switch
     * to Album order (7) so tracks stay in disc/track order. */
    if (RV_FIELD(browser, MediaBrowser_selected_album, int) >= 0)
        return 7;
    /* In Album Artists -> Artist -> All Songs, walk Album Artist order (0x2d)
     * when present so each album's featured tracks remain grouped in order. */
    if (mode == 6 && context_for(browser)) {
        struct MediaList *list = MediaBrowser_GetCurrentList(browser);
        void *root = list ? RV_FIELD(list, MediaList_root, void *) : NULL;
        uint32_t count = root ? RV_FIELD(root, MediaEntry_groups, uint32_t) : 0;
        void *order =
            list ? RV_FIELD(list, MediaList_order_index + AlbumArtist_order_mode * 4, void *)
                 : NULL;
        if (order && count && RV_FIELD(order, MediaOrder_count, uint32_t) == count &&
            RV_FIELD(order, MediaOrder_capacity, uint32_t) >= count)
            return AlbumArtist_order_mode;
    }
    return mode;
}

uint32_t album_artists_album_subtitle_hook(uint32_t model_arg, uint32_t index_arg, uint32_t out_arg,
                                           const void *next)
{
    void *model = (void *)(uintptr_t)model_arg;
    void *browser = RV_FIELD(model, LibraryBrowser_browser, void *);
    if (!context_for(browser))
        return api->hook_next(next, model_arg, index_arg, out_arg, 0, 0, 0);
    int index = (int)index_arg;
    uint8_t *begin = RV_FIELD(browser, MediaBrowser_albums, uint8_t *);
    uint8_t *end = RV_FIELD(browser, MediaBrowser_albums_end, uint8_t *);
    if (index < 0 || (uint32_t)index >= (uint32_t)((end - begin) / AlbumGroup_bytes))
        return 0;
    void *track_data = track_data_of(browser);
    TrackData_AcquireStringCaches(track_data);
    const uint16_t *text;
    uint32_t artist = RV_FIELD(begin + (uint32_t)index * AlbumGroup_bytes, AlbumGroup_artist, uint32_t);
    uint32_t units = artist_name_view(track_data, artist, &text);
    NativeString_AssignUtf16((struct NativeString *)(uintptr_t)out_arg, text, (int)units);
    TrackData_ReleaseStringCaches(track_data);
    return 0;
}

int album_artists_release_artwork(void)
{
    if (custom_artwork_providers) {
        void *session = ListArtwork_GetSession();
        if (session) {
            void *previous = artwork_model_reference;
            artwork_model_reference = NULL;
            ArtworkSession_Stop(session);
            ListArtwork_SetSource(session, 0x2711);
            artwork_model_reference = previous;
        }
    }
    return !custom_artwork_providers;
}

uint32_t album_artists_select_artwork_hook(uint32_t selection_arg, uint32_t category,
                                           const void *next)
{
    void *selection = (void *)(uintptr_t)selection_arg;
    void *reference = (uint8_t *)selection + MediaListSelection_reference;
    void *model = LibraryModelRef_Get(reference);
    int custom = category == 3 && model && context_for(RV_FIELD(model, LibraryBrowser_browser, void *));
    if (custom || custom_artwork_providers)
        RV_FIELD(selection, MediaListSelection_artwork_category, uint8_t) = 0;
    if (!custom)
        album_artists_release_artwork();
    void *previous = artwork_model_reference;
    artwork_model_reference = custom ? reference : NULL;
    uint32_t result = api->hook_next(next, selection_arg, category, 0, 0, 0, 0);
    artwork_model_reference = previous;
    return result;
}

static void model_vtable_destroy(void *model)
{
    typedef void (*fn)(void *);
    void **vtable = *(void ***)model;
    ((fn)vtable[LibraryBrowser_destroy_method / 4])(model);
}

uint32_t album_artists_create_artwork_hook(uint32_t kind, uint32_t selector, const void *next)
{
    void *provider = (void *)(uintptr_t)api->hook_next(next, kind, selector, 0, 0, 0, 0);
    if (!provider || kind != 2 || selector != 0x2711 || !artwork_model_reference)
        return (uint32_t)(uintptr_t)provider;
    void *owner = LibraryModelRef_Get(artwork_model_reference);
    struct artwork_model *model = Runtime_OperatorNew(sizeof(*model));
    if (!model)
        return (uint32_t)(uintptr_t)provider;
    LibraryBrowser_InitBorrowed(model, 2, RV_FIELD(owner, LibraryBrowser_browser, void *));
    model->owner_reference = NULL;
    LibraryModelRef_Assign(&model->owner_reference, artwork_model_reference);
    RV_FIELD(model, LibraryBrowser_ownership, uint8_t) = ARTWORK_MODEL_OWNERSHIP;
    custom_artwork_providers++;
    void *original = RV_FIELD(provider, AlbumArtworkProvider_model, void *);
    RV_FIELD(provider, AlbumArtworkProvider_model, void *) = model;
    model_vtable_destroy(original);
    return (uint32_t)(uintptr_t)provider;
}

uint32_t album_artists_destroy_model_hook(uint32_t model_arg, const void *next)
{
    void *model = (void *)(uintptr_t)model_arg;
    if (RV_FIELD(model, LibraryBrowser_ownership, uint8_t) == ARTWORK_MODEL_OWNERSHIP) {
        custom_artwork_providers--;
        RV_FIELD(model, LibraryBrowser_ownership, uint8_t) = 3;
        LibraryModelRef_Release(&((struct artwork_model *)model)->owner_reference);
        return api->hook_next(next, model_arg, 0, 0, 0, 0, 0);
    }
    void *browser = RV_FIELD(model, LibraryBrowser_browser, void *);
    struct browser_context *context = context_for(browser);
    if (context && RV_FIELD(model, LibraryBrowser_ownership, uint8_t) == 2) {
        if (context->track_data)
            MediaBrowser_InvalidateEntryMatches(browser);
        clear_groups(browser);
        *context = (struct browser_context){0};
    }
    return api->hook_next(next, model_arg, 0, 0, 0, 0, 0);
}

static void release_cached_selection(void)
{
    void *selection = MediaListSelection_GetInstance();
    if (!selection)
        return;
    void *reference = (uint8_t *)selection + MediaListSelection_reference;
    void *model = LibraryModelRef_Get(reference);
    if (!owns_model(model) || RV_FIELD(model, LibraryBrowser_ownership, uint8_t) != 2 ||
        !model_ref_unique(reference))
        return;
    void *stock = LibraryBrowser_Create(0);
    if (!stock)
        return;
    void *replacement = NULL;
    LibraryModelRef_Init(&replacement, stock, 0);
    MediaListSelection_SetList(selection, &replacement, 1, 0, 0);
    LibraryModelRef_Release(&replacement);
}

static void *media_browser_create(void **reference)
{
    if (!album_artists_release_artwork())
        return NULL;
    release_cached_selection();
    void **registry = (void **)(uintptr_t)BrowserRegistry;
    unsigned available = 0;
    for (unsigned i = 0; i < 4; i++)
        available += registry[i] == NULL;
    if (available < 2)
        return NULL;
    void *model = LibraryBrowser_Create(0);
    if (!model)
        return NULL;
    void *browser = NULL;
    if (MediaBrowser_CreateChild(RV_FIELD(model, LibraryBrowser_browser, void *), &browser) ||
        !browser) {
        model_vtable_destroy(model);
        return NULL;
    }
    RV_FIELD(model, LibraryBrowser_browser, void *) = browser;
    RV_FIELD(model, LibraryBrowser_ownership, uint8_t) = 2;
    LibraryModelRef_Init(reference, model, 0);
    return model;
}

static void *acquire_browser(void **reference)
{
    for (unsigned i = 0; i < 4; i++) {
        if (contexts[i].model_reference) {
            LibraryModelRef_Assign(reference, &contexts[i].model_reference);
            return LibraryModelRef_Get(reference);
        }
    }
    void *model = media_browser_create(reference);
    if (!model)
        return NULL;
    void *browser = RV_FIELD(model, LibraryBrowser_browser, void *);
    unsigned slot = RV_FIELD(browser, MediaBrowser_slot, uint8_t);
    if (slot >= 4) {
        LibraryModelRef_Release(reference);
        return NULL;
    }
    contexts[slot] = (struct browser_context){browser, track_data_of(browser), *reference};
    return model;
}

static void library_model_prepare_artists(void *model)
{
    typedef void (*void_fn)(void *);
    typedef void (*kinds_fn)(void *, uint32_t, uint32_t);
    void **vtable = *(void ***)model;
    ((void_fn)vtable[LibraryBrowser_reset_method / 4])(model);
    ((void_fn)vtable[LibraryBrowser_set_artists_sort_method / 4])(model);
    ((kinds_fn)vtable[LibraryBrowser_set_kinds_method / 4])(model, 0x11, 0);
}

static void controller_push(void *controller, void *screen)
{
    typedef void (*fn)(void *, void *);
    void **vtable = *(void ***)controller;
    ((fn)vtable[ScreenController_push_method / 4])(controller, screen);
}

void album_artists_open(const struct rv_context *ctx)
{
    if (!ctx || !ctx->controller || !screen_ensure())
        return;
    void *reference = NULL;
    void *model = acquire_browser(&reference);
    if (!model)
        return;
    if (!album_artists_release_artwork())
        goto done;
    void *browser = RV_FIELD(model, LibraryBrowser_browser, void *);
    library_model_prepare_artists(model);
    if (!build_groups(browser))
        goto done;
    void *screen = UI_CreateScreenController(UI_GetControllerRegistry(), ALBUM_ARTISTS_SCREEN_ID,
                                             ALBUM_ARTISTS_LAYOUT_ID, 2);
    if (!screen)
        goto done;
    LibraryModelRef_Assign((uint8_t *)screen + MediaListController_model, &reference);
    RV_FIELD(screen, MediaListController_use_selection_title, uint8_t) = 0;
    controller_push(ctx->controller, screen);
done:
    LibraryModelRef_Release(&reference);
}

void album_artists_unload(void)
{
    drop_album_row_index();
    album_artists_release_artwork();
    release_cached_selection();
    album_artist_unload();
}
