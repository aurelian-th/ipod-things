/* SPDX-License-Identifier: GPL-3.0-only */

/* Replaces stock Music > Artists with a split-artist index built on demand
 * from TPE1 (mhod 4) string tokens, freeing temporary scan buffers immediately
 * and keeping zero overhead when disabled. */

#include "split_artists.h"
#include "ext.h"
#include "osos-2.0.5.h"
#include "parser.h"
#include <stddef.h>
#include <stdint.h>

enum {
    ARTIST_SLOT_COUNT = 4,
    ALBUM_ORDER_MODE = 6,
};

struct artist_group {
    uint32_t token, display_token;
    uint32_t *artwork;
    uint32_t artwork_count, albums;
};

struct split_name {
    uint32_t offset;
    uint16_t units;
    uint16_t jump_letter;
};

struct split_browser {
    void *browser;
    void *track_data;
    uint16_t *pool;
    struct split_name *names;
    uint32_t count;
};

struct artist_item {
    uint32_t offset;
    uint32_t hash;
    uint32_t last_album;
    uint32_t *artwork; /* Allocated with Heap_AllocateZeroed; ownership transfers to rows[i]. */
    uint32_t albums;
    uint16_t units;
    uint8_t artwork_count;
    uint8_t standalone;
};

struct builder {
    uint16_t *pool;
    uint32_t pool_used;
    uint32_t pool_cap;
    struct artist_item *items;
    uint32_t item_count;
    uint32_t item_cap;
    uint32_t *buckets;
    uint32_t bucket_cap;
};

_Static_assert(sizeof(struct artist_group) == 20, "Artist group layout");

static const uint16_t unknown[] = {'U', 'n', 'k', 'n', 'o', 'w', 'n'};
static struct split_browser slots[ARTIST_SLOT_COUNT];
static struct split_user_exceptions user_exceptions;
static struct split_config config;

/* Single-entry cache for consecutive filter-compare calls on the same album. */
static struct {
    const void *browser;
    uint32_t left;
    uint32_t left_units;
    uint32_t right;
    uint32_t right_units;
    uint32_t result;
    uint8_t valid;
} filter_cache;

static void *ext_alloc(void *ctx, uint32_t bytes)
{
    (void)ctx;
    return api->alloc(self, bytes ? bytes : 1u);
}

static void ext_free(void *ctx, void *ptr)
{
    (void)ctx;
    if (ptr)
        api->free(self, ptr);
}

static void release_native(void *ptr)
{
    if (ptr)
        Heap_Free(ptr);
}

static struct split_browser *slot_for(const void *browser)
{
    for (unsigned i = 0; i < ARTIST_SLOT_COUNT; i++)
        if (browser && slots[i].browser == browser)
            return &slots[i];
    return NULL;
}

static void free_slot_data(struct split_browser *slot)
{
    if (slot->pool)
        api->free(self, slot->pool);
    if (slot->names)
        api->free(self, slot->names);
    *slot = (struct split_browser){0};
}

static int browser_is_registered(const void *browser)
{
    void *const *registry = (void *const *)(uintptr_t)BrowserRegistry;
    for (unsigned i = 0; i < ARTIST_SLOT_COUNT; i++)
        if (browser && registry[i] == browser)
            return 1;
    return 0;
}

static void clear_browser_artists(void *browser)
{
    MediaBrowser_ClearArtists(browser);
    MediaBrowser_ClearAlbums(browser);
    MediaBrowser_ClearSongs(browser);
    /* Native Clear retains vector capacity; free backing vector buffers too. */
    const uint32_t vectors[2] = {MediaBrowser_artists, MediaBrowser_albums};
    for (unsigned i = 0; i < 2u; i++) {
        release_native(RV_FIELD(browser, vectors[i], void *));
        for (unsigned j = 0; j < 3u; j++)
            RV_FIELD(browser, vectors[i] + j * 4u, void *) = NULL;
    }
    RV_FIELD(browser, MediaBrowser_artist_count, uint32_t) = 0;
}

static void *track_data_of(void *browser)
{
    void *owner = MediaBrowser_GetOwner(browser);
    return owner ? RV_FIELD(owner, MediaBrowser_track_data, void *) : NULL;
}

static uint32_t artist_view(void *track_data, const void *record, const uint16_t **text)
{
    *text = unknown;
    uint32_t token = RV_FIELD(record, MediaRecord_artist_token, uint32_t);
    if (!token || !track_data)
        return (uint32_t)(sizeof unknown / sizeof unknown[0]);
    void *raw = NULL;
    uint32_t bytes = 0;
    if (StringCache_GetTokenView((uint8_t *)track_data + TrackData_artist_cache, token, &raw,
                                 &bytes) ||
        !raw || bytes < 2u)
        return (uint32_t)(sizeof unknown / sizeof unknown[0]);
    *text = (const uint16_t *)raw;
    return bytes / 2u;
}

static uint32_t fold_hash(const uint16_t *text, uint32_t units)
{
    uint32_t h = 2166136261u;
    for (uint32_t i = 0; i < units; i++) {
        uint16_t c = text[i];
        if (c >= 'A' && c <= 'Z')
            c = (uint16_t)(c + 32u);
        else if ((c >= 0x00c0u && c <= 0x00d6u) || (c >= 0x00d8u && c <= 0x00deu))
            c = (uint16_t)(c + 32u);
        h ^= c;
        h *= 16777619u;
    }
    return h ? h : 1u;
}

static void copy_u16(uint16_t *dst, const uint16_t *src, uint32_t count)
{
    for (uint32_t i = 0; i < count; i++)
        dst[i] = src[i];
}

static void builder_destroy(struct builder *b, int free_untransferred_artwork)
{
    if (free_untransferred_artwork && b->items) {
        for (uint32_t i = 0; i < b->item_count; i++)
            release_native(b->items[i].artwork);
    }
    if (b->pool)
        api->free(self, b->pool);
    if (b->items)
        api->free(self, b->items);
    if (b->buckets)
        api->free(self, b->buckets);
    *b = (struct builder){0};
}

static int builder_init(struct builder *b)
{
    *b = (struct builder){0};
    b->pool_cap = 1024u;
    b->item_cap = 64u;
    b->bucket_cap = 128u;
    b->pool = api->alloc(self, b->pool_cap * (uint32_t)sizeof(*b->pool));
    b->items = api->alloc(self, b->item_cap * (uint32_t)sizeof(*b->items));
    b->buckets = api->alloc(self, b->bucket_cap * (uint32_t)sizeof(*b->buckets));
    if (!b->pool || !b->items || !b->buckets) {
        builder_destroy(b, 0);
        return 0;
    }
    return 1;
}

static int builder_grow_pool(struct builder *b, uint32_t need_units)
{
    uint32_t new_cap = b->pool_cap;
    while (new_cap < need_units) {
        if (new_cap > UINT32_MAX / 2u)
            return 0;
        new_cap *= 2u;
    }
    uint16_t *next_pool = api->alloc(self, new_cap * (uint32_t)sizeof(*next_pool));
    if (!next_pool)
        return 0;
    copy_u16(next_pool, b->pool, b->pool_used);
    api->free(self, b->pool);
    b->pool = next_pool;
    b->pool_cap = new_cap;
    return 1;
}

static int builder_grow_items(struct builder *b)
{
    if (b->item_cap > UINT32_MAX / 2u)
        return 0;
    uint32_t new_cap = b->item_cap * 2u;
    struct artist_item *next_items = api->alloc(self, new_cap * (uint32_t)sizeof(*next_items));
    if (!next_items)
        return 0;
    for (uint32_t i = 0; i < b->item_count; i++)
        next_items[i] = b->items[i];
    api->free(self, b->items);
    b->items = next_items;
    b->item_cap = new_cap;
    return 1;
}

static int builder_rehash(struct builder *b, uint32_t new_cap)
{
    uint32_t *next_buckets = api->alloc(self, new_cap * (uint32_t)sizeof(*next_buckets));
    if (!next_buckets)
        return 0;
    uint32_t mask = new_cap - 1u;
    for (uint32_t i = 0; i < b->item_count; i++) {
        uint32_t slot = b->items[i].hash & mask;
        while (next_buckets[slot])
            slot = (slot + 1u) & mask;
        next_buckets[slot] = i + 1u;
    }
    api->free(self, b->buckets);
    b->buckets = next_buckets;
    b->bucket_cap = new_cap;
    return 1;
}

static int intern_artist(struct builder *b, const uint16_t *text, struct split_span span,
                         int is_standalone, uint32_t *out_idx)
{
    uint32_t hash = fold_hash(text + span.start, span.len);
    uint32_t mask = b->bucket_cap - 1u;
    uint32_t slot = hash & mask;
    while (b->buckets[slot]) {
        uint32_t idx = b->buckets[slot] - 1u;
        struct artist_item *existing = &b->items[idx];
        if (existing->hash == hash &&
            !SongText_CompareUtf16(NULL, b->pool + existing->offset, existing->units,
                                   text + span.start, span.len)) {
            if (is_standalone && !existing->standalone) {
                if (span.len == existing->units)
                    copy_u16(b->pool + existing->offset, text + span.start, span.len);
                existing->standalone = 1u;
            }
            *out_idx = idx;
            return 1;
        }
        slot = (slot + 1u) & mask;
    }

    if ((b->item_count + 1u) * 2u > b->bucket_cap) {
        if (b->bucket_cap > UINT32_MAX / 2u || !builder_rehash(b, b->bucket_cap * 2u))
            return 0;
        mask = b->bucket_cap - 1u;
        slot = hash & mask;
        while (b->buckets[slot])
            slot = (slot + 1u) & mask;
    }
    if (b->item_count >= b->item_cap && !builder_grow_items(b))
        return 0;
    if (b->pool_used + span.len > b->pool_cap && !builder_grow_pool(b, b->pool_used + span.len))
        return 0;

    uint32_t new_idx = b->item_count++;
    copy_u16(b->pool + b->pool_used, text + span.start, span.len);
    b->items[new_idx] = (struct artist_item){
        .offset = b->pool_used,
        .hash = hash,
        .units = span.len,
        .standalone = (uint8_t)(is_standalone ? 1u : 0u),
    };
    b->pool_used += span.len;
    b->buckets[slot] = new_idx + 1u;
    *out_idx = new_idx;
    return 1;
}

static int compare_items(const struct builder *b, uint32_t a, uint32_t c)
{
    const struct artist_item *ia = &b->items[a];
    const struct artist_item *ic = &b->items[c];
    const uint16_t *sa, *sc;
    uint32_t la, lc;
    split_sort_view(b->pool + ia->offset, ia->units, &sa, &la);
    split_sort_view(b->pool + ic->offset, ic->units, &sc, &lc);
    int r = SongText_CompareUtf16(NULL, sa, la, sc, lc);
    if (r)
        return r;
    r = SongText_CompareUtf16(NULL, b->pool + ia->offset, ia->units, b->pool + ic->offset,
                              ic->units);
    if (r)
        return r;
    return (a > c) - (a < c);
}

static void sift_order(const struct builder *b, uint32_t *order, uint32_t root, uint32_t count)
{
    while (root < count / 2u) {
        uint32_t child = root * 2u + 1u;
        if (child + 1u < count && compare_items(b, order[child], order[child + 1u]) < 0)
            child++;
        if (compare_items(b, order[root], order[child]) >= 0)
            break;
        uint32_t swap = order[root];
        order[root] = order[child];
        order[child] = swap;
        root = child;
    }
}

static void sort_order(const struct builder *b, uint32_t *order, uint32_t count)
{
    for (uint32_t i = count / 2u; i; i--)
        sift_order(b, order, i - 1u, count);
    for (uint32_t i = count; i > 1u; i--) {
        uint32_t swap = order[0];
        order[0] = order[i - 1u];
        order[i - 1u] = swap;
        sift_order(b, order, 0u, i - 1u);
    }
}

static uint16_t compute_jump_letter(const uint16_t *text, uint32_t units)
{
    while (units && *text <= ' ') {
        text++;
        units--;
    }
    if (!units)
        return '#';
    uint16_t c = *text;
    if (c >= 'A' && c <= 'Z')
        return c;
    if (c >= 'a' && c <= 'z')
        return (uint16_t)(c - 32u);
    if (c < 0x80u || (c >= 0xd800u && c <= 0xdfffu))
        return '#';
    for (uint16_t letter = 'A'; letter <= 'Z'; letter++)
        if (!SongText_CompareUtf16(NULL, text, 1u, &letter, 1u))
            return letter;
    return c;
}

static uint32_t group_count(const void *browser)
{
    return (RV_FIELD(browser, MediaBrowser_artists + 4u, uintptr_t) -
            RV_FIELD(browser, MediaBrowser_artists, uintptr_t)) /
           sizeof(struct artist_group);
}

static void *source_entry(struct MediaList *list, void *order, uint32_t index)
{
    if (order) {
        void **entries = (void **)((uint8_t *)order + MediaOrder_entries);
        return entries[index];
    }
    return MediaList_GetEntryByOrderIndex(list, ALBUM_ORDER_MODE, 0u, index);
}

static struct split_browser *alloc_slot_for(void *browser)
{
    struct split_browser *existing = slot_for(browser);
    if (existing) {
        free_slot_data(existing);
        return existing;
    }
    for (unsigned i = 0; i < ARTIST_SLOT_COUNT; i++) {
        if (!slots[i].browser || !browser_is_registered(slots[i].browser)) {
            free_slot_data(&slots[i]);
            return &slots[i];
        }
    }
    return NULL;
}

static uint32_t build_groups(void *browser)
{
    struct split_browser *slot = slot_for(browser);
    if (slot && RV_FIELD(browser, MediaBrowser_artist_tokens, void *))
        return group_count(browser);

    void *track_data = track_data_of(browser);
    struct MediaList *list = MediaBrowser_GetCurrentList(browser);
    if (!track_data || !list)
        return 0;
    void *root = RV_FIELD(list, MediaList_root, void *);
    if (!root)
        return 0;
    uint32_t count = RV_FIELD(root, MediaEntry_groups, uint32_t);
    if (!count)
        return 0;

    void *order_cache = RV_FIELD(list, MediaList_order_index + ALBUM_ORDER_MODE * 4u, void *);
    if (order_cache && (RV_FIELD(order_cache, MediaOrder_count, uint32_t) != count ||
                        RV_FIELD(order_cache, MediaOrder_capacity, uint32_t) < count))
        order_cache = NULL;

    struct builder b;
    if (!builder_init(&b))
        return 0;

    void *owner = MediaBrowser_GetOwner(browser);
    TrackData_AcquireStringCaches(track_data);

    int ok = 1;
    struct split_span spans[SPLIT_MAX_SPANS];
    uint32_t prev_artist_token = 0;
    uint32_t prev_album_token = 0;
    uint32_t prev_nspans = 0;
    uint32_t prev_items[SPLIT_MAX_SPANS];
    int has_prev = 0;

    for (uint32_t i = 0; i < count && ok; i++) {
        struct MediaEntry *entry = source_entry(list, order_cache, i);
        if (!entry)
            continue;
        void *record = RV_FIELD(entry, MediaEntry_song_record, void *);
        if (!record || !MediaBrowser_EvaluateEntryFilters(browser, entry, NULL))
            continue;

        uint32_t artist_tok = RV_FIELD(record, MediaRecord_artist_token, uint32_t);
        uint32_t album = RV_FIELD(record, MediaRecord_album_token, uint32_t);

        /* In ALBUM_ORDER_MODE, consecutive tracks on the same album share both
         * artist_token and album_token; skip re-splitting and re-interning. */
        if (has_prev && artist_tok == prev_artist_token) {
            if (album == prev_album_token)
                continue;
            prev_album_token = album;
            for (uint32_t s = 0; s < prev_nspans; s++) {
                struct artist_item *item = &b.items[prev_items[s]];
                if (album && album != item->last_album) {
                    item->last_album = album;
                    item->albums++;
                    if (item->artwork_count < 10u) {
                        uint32_t art_id = MediaBrowser_GetRecordArtworkId(owner, record);
                        if (art_id && !item->artwork)
                            item->artwork = Heap_AllocateZeroed(10u * sizeof(*item->artwork));
                        if (art_id && item->artwork)
                            item->artwork[item->artwork_count++] = art_id;
                    }
                }
            }
            continue;
        }

        const uint16_t *text = NULL;
        uint32_t units = artist_view(track_data, record, &text);
        uint32_t nspans = split_artist_utf16(text, units, &config, spans, SPLIT_MAX_SPANS);
        if (!nspans) {
            text = unknown;
            units = (uint32_t)(sizeof unknown / sizeof unknown[0]);
            spans[0] = (struct split_span){0u, (uint16_t)units};
            nspans = 1u;
        }

        int standalone = (nspans == 1u);
        for (uint32_t s = 0; s < nspans; s++) {
            uint32_t idx = 0;
            if (!intern_artist(&b, text, spans[s], standalone, &idx)) {
                ok = 0;
                break;
            }
            prev_items[s] = idx;
            struct artist_item *item = &b.items[idx];
            if (album && album != item->last_album) {
                item->last_album = album;
                item->albums++;
                if (item->artwork_count < 10u) {
                    uint32_t art_id = MediaBrowser_GetRecordArtworkId(owner, record);
                    if (art_id && !item->artwork)
                        item->artwork = Heap_AllocateZeroed(10u * sizeof(*item->artwork));
                    if (art_id && item->artwork)
                        item->artwork[item->artwork_count++] = art_id;
                }
            }
        }
        if (ok) {
            prev_artist_token = artist_tok;
            prev_album_token = album;
            prev_nspans = nspans;
            has_prev = 1;
        }
    }

    uint32_t groups = b.item_count;
    if (!ok || !groups) {
        TrackData_ReleaseStringCaches(track_data);
        builder_destroy(&b, 1);
        clear_browser_artists(browser);
        return 0;
    }

    uint32_t *order = api->alloc(self, groups * (uint32_t)sizeof(*order));
    uint16_t *res_pool = api->alloc(self, b.pool_used * (uint32_t)sizeof(*res_pool));
    struct split_name *res_names = api->alloc(self, groups * (uint32_t)sizeof(*res_names));
    struct artist_group *rows = Heap_AllocateZeroed(groups * sizeof(*rows));
    uint32_t *tokens = Heap_AllocateZeroed(groups * sizeof(*tokens));
    uint32_t *jump = Heap_AllocateZeroed((groups * 2u + 3u) * sizeof(*jump));

    if (!order || !res_pool || !res_names || !rows || !tokens || !jump) {
        TrackData_ReleaseStringCaches(track_data);
        if (order)
            api->free(self, order);
        if (res_pool)
            api->free(self, res_pool);
        if (res_names)
            api->free(self, res_names);
        release_native(rows);
        release_native(tokens);
        release_native(jump);
        builder_destroy(&b, 1);
        return 0;
    }

    for (uint32_t i = 0; i < groups; i++)
        order[i] = i;
    sort_order(&b, order, groups);

    uint32_t pool_cursor = 0;
    jump[0] = 0;
    for (uint32_t i = 0; i < groups; i++) {
        struct artist_item *item = &b.items[order[i]];
        copy_u16(res_pool + pool_cursor, b.pool + item->offset, item->units);
        const uint16_t *sort_ptr = NULL;
        uint32_t sort_units = 0;
        split_sort_view(res_pool + pool_cursor, item->units, &sort_ptr, &sort_units);
        uint16_t letter = compute_jump_letter(sort_ptr, sort_units);

        res_names[i] = (struct split_name){
            .offset = pool_cursor,
            .units = item->units,
            .jump_letter = letter,
        };
        pool_cursor += item->units;

        rows[i] = (struct artist_group){
            .token = i + 1u,
            .artwork = item->artwork,
            .artwork_count = item->artwork_count,
            .albums = item->albums,
        };
        item->artwork = NULL; /* Transferred cleanly to native artist_group row. */
        tokens[i] = i + 1u;

        if (!jump[0] || (uint16_t)jump[jump[0] * 2u - 1u] != letter) {
            jump[jump[0] * 2u + 1u] = letter;
            jump[jump[0] * 2u + 2u] = i;
            jump[0]++;
        }
    }
    jump[jump[0] * 2u + 1u] = 0;
    jump[jump[0] * 2u + 2u] = UINT32_MAX;

    TrackData_ReleaseStringCaches(track_data);
    api->free(self, order);
    builder_destroy(&b, 0);

    slot = alloc_slot_for(browser);
    if (!slot) {
        api->free(self, res_pool);
        api->free(self, res_names);
        for (uint32_t i = 0; i < groups; i++)
            release_native(rows[i].artwork);
        release_native(rows);
        release_native(tokens);
        release_native(jump);
        return 0;
    }

    clear_browser_artists(browser);
    RV_FIELD(browser, MediaBrowser_artists, struct artist_group *) = rows;
    RV_FIELD(browser, MediaBrowser_artists + 4u, struct artist_group *) = rows + groups;
    RV_FIELD(browser, MediaBrowser_artists + 8u, struct artist_group *) = rows + groups;
    RV_FIELD(browser, MediaBrowser_artist_tokens, uint32_t *) = tokens;
    RV_FIELD(browser, MediaBrowser_artist_jump, uint32_t *) = jump;
    RV_FIELD(browser, MediaBrowser_artist_count, uint32_t) = groups;

    *slot = (struct split_browser){
        .browser = browser,
        .track_data = track_data,
        .pool = res_pool,
        .names = res_names,
        .count = groups,
    };
    return groups;
}

uint32_t split_artists_build_hook(uint32_t browser_arg, const void *next)
{
    (void)next;
    void *browser = (void *)(uintptr_t)browser_arg;
    return build_groups(browser);
}

uint32_t split_artists_read_name_hook(uint32_t browser_arg, uint32_t index_arg, uint32_t out_arg,
                                      const void *next)
{
    void *browser = (void *)(uintptr_t)browser_arg;
    struct split_browser *slot = slot_for(browser);
    if (!slot || !RV_FIELD(browser, MediaBrowser_artist_tokens, void *))
        return api->hook_next(next, browser_arg, index_arg, out_arg, 0u, 0u, 0u);

    uint16_t *out = (uint16_t *)(uintptr_t)out_arg;
    int index = (int)index_arg;
    if (out)
        out[0] = 0;
    if (!out || index < 0 || (uint32_t)index >= slot->count)
        return (uint32_t)-50;

    struct split_name name = slot->names[index];
    const uint16_t *text = slot->pool + name.offset;
    uint32_t units = name.units > 255u ? 255u : name.units;
    if (units && text[units - 1u] >= 0xd800u && text[units - 1u] <= 0xdbffu)
        units--;
    out[0] = (uint16_t)units;
    for (uint32_t i = 0; i < units; i++)
        out[i + 1u] = text[i];
    return 0;
}

uint32_t split_artists_read_letter_hook(uint32_t browser_arg, uint32_t index_arg, uint32_t out_arg,
                                        const void *next)
{
    void *browser = (void *)(uintptr_t)browser_arg;
    struct split_browser *slot = slot_for(browser);
    if (!slot || !RV_FIELD(browser, MediaBrowser_artist_tokens, void *))
        return api->hook_next(next, browser_arg, index_arg, out_arg, 0u, 0u, 0u);

    uint16_t *out = (uint16_t *)(uintptr_t)out_arg;
    int index = (int)index_arg;
    if (out)
        out[0] = 0;
    if (!out || index < 0 || (uint32_t)index >= slot->count)
        return (uint32_t)-50;

    out[0] = 1u;
    out[1] = slot->names[index].jump_letter;
    return 0;
}

static uint16_t ascii_lower(uint16_t c)
{
    return (c >= 'A' && c <= 'Z') ? (uint16_t)(c + 32u) : c;
}

/* Fast ASCII case-insensitive substring pre-check. Returns 1 if target is
 * non-ASCII (fall back to full split) or if target appears in src. */
static int may_contain_target(const uint16_t *src, uint32_t src_len, const uint16_t *target,
                              uint32_t tgt_len)
{
    if (!tgt_len || src_len < tgt_len)
        return 0;
    for (uint32_t i = 0; i < tgt_len; i++)
        if (target[i] >= 0x80u)
            return 1;
    uint16_t first = ascii_lower(target[0]);
    uint32_t limit = src_len - tgt_len;
    for (uint32_t i = 0; i <= limit; i++) {
        if (ascii_lower(src[i]) != first)
            continue;
        uint32_t j = 1u;
        while (j < tgt_len && ascii_lower(src[i + j]) == ascii_lower(target[j]))
            j++;
        if (j == tgt_len)
            return 1;
    }
    return 0;
}

uint32_t split_artists_filter_compare_hook(uint32_t entry_arg, uint32_t left, uint32_t left_units,
                                           uint32_t right, const void *next, uint32_t right_units)
{
    (void)entry_arg;
    void *browser = (uint8_t *)(uintptr_t)right - MediaBrowser_filter_text;
    struct split_browser *slot = slot_for(browser);
    if (!slot || !RV_FIELD(browser, MediaBrowser_artist_tokens, void *))
        return api->hook_next(next, 0u, left, left_units, right, right_units, 0u);

    if (filter_cache.valid && filter_cache.browser == browser && filter_cache.left == left &&
        filter_cache.left_units == left_units && filter_cache.right == right &&
        filter_cache.right_units == right_units)
        return filter_cache.result;

    const uint16_t *src = (const uint16_t *)(uintptr_t)left;
    const uint16_t *target = (const uint16_t *)(uintptr_t)right;
    if (!src || !left_units) {
        src = unknown;
        left_units = (uint32_t)(sizeof unknown / sizeof unknown[0]);
    }

    uint32_t res = 1u;
    if (left_units < right_units) {
        res = 1u;
    } else if (left_units == right_units) {
        res = SongText_CompareUtf16(NULL, src, left_units, target, right_units) != 0;
    } else if (may_contain_target(src, left_units, target, right_units)) {
        struct split_span spans[SPLIT_MAX_SPANS];
        uint32_t nspans = split_artist_utf16(src, left_units, &config, spans, SPLIT_MAX_SPANS);
        if (!nspans) {
            res = SongText_CompareUtf16(NULL, src, left_units, target, right_units) != 0;
        } else {
            for (uint32_t i = 0; i < nspans; i++) {
                if (!SongText_CompareUtf16(NULL, src + spans[i].start, spans[i].len, target,
                                           right_units)) {
                    res = 0u;
                    break;
                }
            }
        }
    }

    filter_cache.browser = browser;
    filter_cache.left = left;
    filter_cache.left_units = left_units;
    filter_cache.right = right;
    filter_cache.right_units = right_units;
    filter_cache.result = res;
    filter_cache.valid = 1u;
    return res;
}

uint32_t split_artists_destroy_tracks_hook(uint32_t track_data_arg, const void *next)
{
    void *track_data = (void *)(uintptr_t)track_data_arg;
    for (unsigned i = 0; i < ARTIST_SLOT_COUNT; i++)
        if (slots[i].browser && slots[i].track_data == track_data)
            free_slot_data(&slots[i]);
    return api->hook_next(next, track_data_arg, 0u, 0u, 0u, 0u, 0u);
}

uint32_t split_artists_destroy_model_hook(uint32_t model_arg, const void *next)
{
    void *model = (void *)(uintptr_t)model_arg;
    if (model && RV_FIELD(model, LibraryBrowser_ownership, uint8_t) == 2u) {
        void *browser = RV_FIELD(model, LibraryBrowser_browser, void *);
        struct split_browser *slot = slot_for(browser);
        if (slot)
            free_slot_data(slot);
    }
    return api->hook_next(next, model_arg, 0u, 0u, 0u, 0u, 0u);
}

static void load_exceptions_file(void)
{
    split_exceptions_free(&user_exceptions, ext_free, NULL);
    if (!RV_HAS(api, file_open) || !api->file_open || !api->file_read || !api->file_close)
        return;

    struct rv_file *file = NULL;
    if (api->file_open(self, "exceptions.txt", RV_FILE_READ, &file) != RV_OK || !file)
        return;

    uint8_t *buf = api->alloc(self, SPLIT_EXCEPTIONS_FILE_CAP);
    if (buf) {
        uint32_t total = 0, got = 0;
        while (total < SPLIT_EXCEPTIONS_FILE_CAP &&
               api->file_read(self, file, buf + total, SPLIT_EXCEPTIONS_FILE_CAP - total, &got) ==
                   RV_OK &&
               got > 0u) {
            total += got;
        }
        split_exceptions_parse_utf8(buf, total, &user_exceptions, ext_alloc, ext_free, NULL);
        api->free(self, buf);
    }
    api->file_close(self, file);
}

void split_artists_reload_config(int reload_exceptions)
{
    filter_cache.valid = 0;
    if (reload_exceptions)
        load_exceptions_file();
    config = (struct split_config){
        .split_semi = (uint8_t)(api->setting_int(self, KEY_SPLIT_SEMI) != 0),
        .split_feat = (uint8_t)(api->setting_int(self, KEY_SPLIT_FEAT) != 0),
        .split_amp = (uint8_t)(api->setting_int(self, KEY_SPLIT_AMP) != 0),
        .split_slash = (uint8_t)(api->setting_int(self, KEY_SPLIT_SLASH) != 0),
        .split_comma = (uint8_t)(api->setting_int(self, KEY_SPLIT_COMMA) != 0),
        .split_x = (uint8_t)(api->setting_int(self, KEY_SPLIT_X) != 0),
        .user_exceptions = &user_exceptions,
    };
}

void split_artists_invalidate_all(int include_untracked)
{
    void *const *registry = (void *const *)(uintptr_t)BrowserRegistry;
    for (unsigned i = 0; i < ARTIST_SLOT_COUNT; i++) {
        if (slots[i].browser) {
            if (browser_is_registered(slots[i].browser))
                clear_browser_artists(slots[i].browser);
            free_slot_data(&slots[i]);
        }
        if (include_untracked && registry[i] &&
            RV_FIELD(registry[i], MediaBrowser_artist_tokens, void *)) {
            clear_browser_artists(registry[i]);
        }
    }
}

void split_artists_unload(void)
{
    filter_cache.valid = 0;
    split_artists_invalidate_all(0);
    split_exceptions_free(&user_exceptions, ext_free, NULL);
}
