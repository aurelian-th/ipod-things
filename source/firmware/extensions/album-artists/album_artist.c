/* SPDX-License-Identifier: GPL-3.0-only */

/* Compact side table capturing TPE2 (Album Artist), TSO2 (Sort Album Artist),
 * and TSOP (Sort Artist) string cache tokens during iTunesDB import. Each
 * 256-bucket chain stores only the bytes varying from its base row. */

#include "album_artist.h"
#include "album_artists.h"
#include "ext.h"
#include "osos-2.0.5.h"
#include <stddef.h>
#include <stdint.h>

enum {
    ID_LOW,
    ID_HIGH,
    COL_ALBUM_ARTIST,
    COL_SORT_ALBUM_ARTIST,
    COL_SORT_ARTIST,
    COLUMN_COUNT,
    BUCKET_COUNT = 256,
    MHOD_ALBUM_ARTIST = 22,
    MHOD_SORT_ARTIST = 23,
    MHOD_SORT_ALBUM_ARTIST = 29,
};

struct artist_row {
    uint32_t values[COLUMN_COUNT];
};

struct packed_rows {
    uint32_t base[COLUMN_COUNT];
    uint8_t offsets[COLUMN_COUNT + 1];
    uint8_t data[];
};

struct bucket {
    union {
        struct artist_row *rows;
        struct packed_rows *packed;
    };

    uint32_t count, capacity; /* Nonempty buckets with zero capacity are packed. */
};

static struct bucket *buckets;
static void *owner, *string_cache, *current_reader;
static int finalized;
static uint32_t last_index;

static void release_token(uint32_t token)
{
    if (token)
        StringCache_ReleaseToken(string_cache, token);
}

static uint32_t value_at(const struct bucket *bucket, uint32_t index, unsigned column)
{
    if (bucket->capacity)
        return bucket->rows[index].values[column];
    const struct packed_rows *packed = bucket->packed;
    const uint8_t *row = packed->data + index * packed->offsets[COLUMN_COUNT];
    unsigned begin = packed->offsets[column], end = packed->offsets[column + 1];
    uint32_t value = packed->base[column];
    for (unsigned i = begin; i < end; i++)
        value ^= (uint32_t)row[i] << (8 * (i - begin));
    return value;
}

static void clear_table(void)
{
    if (owner)
        album_artists_invalidate(owner);
    if (buckets) {
        for (unsigned i = 0; i < BUCKET_COUNT; i++) {
            struct bucket *b = &buckets[i];
            for (uint32_t row = 0; row < b->count; row++)
                for (unsigned col = COL_ALBUM_ARTIST; col < COLUMN_COUNT; col++)
                    release_token(value_at(b, row, col));
            if (b->capacity)
                api->free(self, b->rows);
            else if (b->count)
                api->free(self, b->packed);
        }
        api->free(self, buckets);
        buckets = NULL;
    }
    owner = string_cache = NULL;
    finalized = 0;
    last_index = 0;
}

static const uint32_t *persistent_id(const void *record)
{
    return (const uint32_t *)((const uint8_t *)record + MediaRecord_persistent_id);
}

static struct bucket *bucket_for(const uint32_t *id)
{
    uint32_t hash = id[0] ^ (id[1] * 0x9e3779b9u);
    hash = (hash ^ (hash >> 16)) * 0x7feb352du;
    return &buckets[hash >> 24];
}

static uint32_t find_row(const struct bucket *b, const uint32_t *id, int *found)
{
    uint32_t low = 0, high = b->count;
    while (low < high) {
        uint32_t mid = low + (high - low) / 2;
        uint32_t hi = value_at(b, mid, ID_HIGH);
        if (hi < id[1] || (hi == id[1] && value_at(b, mid, ID_LOW) < id[0]))
            low = mid + 1;
        else
            high = mid;
    }
    *found = low < b->count && value_at(b, low, ID_HIGH) == id[1] &&
             value_at(b, low, ID_LOW) == id[0];
    return low;
}

static struct artist_row *insert_row(struct bucket *b, uint32_t at, const uint32_t *id)
{
    if (b->count == b->capacity) {
        uint32_t extra = b->capacity < 32 ? (b->capacity ? b->capacity : 4) : 32;
        if (b->capacity > UINT32_MAX / sizeof(*b->rows) - extra)
            return NULL;
        struct artist_row *rows = api->alloc(self, (b->capacity + extra) * sizeof(*rows));
        if (!rows)
            return NULL;
        for (uint32_t i = 0; i < b->count; i++)
            rows[i + (i >= at)] = b->rows[i];
        if (b->rows)
            api->free(self, b->rows);
        b->rows = rows;
        b->capacity += extra;
    } else {
        for (uint32_t i = b->count; i > at; i--)
            b->rows[i] = b->rows[i - 1];
    }
    b->count++;
    b->rows[at] = (struct artist_row){{id[0], id[1], 0, 0, 0}};
    return &b->rows[at];
}

static void pack_bucket(struct bucket *b)
{
    uint32_t used = 0, varying[COLUMN_COUNT];
    for (unsigned c = 0; c < COLUMN_COUNT; c++)
        varying[c] = 0;
    for (uint32_t j = 0; j < b->count; j++) {
        struct artist_row *row = &b->rows[j];
        if (!(row->values[COL_ALBUM_ARTIST] | row->values[COL_SORT_ALBUM_ARTIST] |
              row->values[COL_SORT_ARTIST]))
            continue;
        b->rows[used++] = *row;
        for (unsigned c = 0; c < COLUMN_COUNT; c++)
            varying[c] |= row->values[c] ^ b->rows[0].values[c];
    }
    b->count = used;
    if (!used) {
        api->free(self, b->rows);
        b->rows = NULL;
        b->capacity = 0;
        return;
    }
    uint8_t offsets[COLUMN_COUNT + 1] = {0};
    for (unsigned c = 0; c < COLUMN_COUNT; c++) {
        offsets[c + 1] = offsets[c];
        for (uint32_t v = varying[c]; v; v >>= 8)
            offsets[c + 1]++;
    }
    uint32_t stride = offsets[COLUMN_COUNT];
    uint32_t available = b->capacity * sizeof(*b->rows);
    if (available < sizeof(struct packed_rows) ||
        (stride && used > (available - sizeof(struct packed_rows)) / stride))
        return;
    struct packed_rows *packed = api->alloc(self, sizeof(*packed) + used * stride);
    if (!packed)
        return; /* Keep sorted import rows usable under memory pressure. */
    for (unsigned c = 0; c < COLUMN_COUNT; c++)
        packed->base[c] = b->rows[0].values[c];
    for (unsigned c = 0; c <= COLUMN_COUNT; c++)
        packed->offsets[c] = offsets[c];
    uint8_t *out = packed->data;
    for (uint32_t j = 0; j < used; j++)
        for (unsigned c = 0; c < COLUMN_COUNT; c++) {
            uint32_t delta = b->rows[j].values[c] ^ packed->base[c];
            for (unsigned k = offsets[c]; k < offsets[c + 1]; k++, delta >>= 8)
                *out++ = (uint8_t)delta;
        }
    api->free(self, b->rows);
    b->packed = packed;
    b->capacity = 0;
}

static void compact(void)
{
    if (!buckets)
        return;
    for (unsigned i = 0; i < BUCKET_COUNT; i++)
        if (buckets[i].capacity)
            pack_bucket(&buckets[i]);
    finalized = 1;
}

static uint32_t record_token(const void *record, unsigned column)
{
    if (!record || !buckets || RV_FIELD(record, MediaRecord_track_data, void *) != owner)
        return 0;
    const uint32_t *id = persistent_id(record);
    struct bucket *b = bucket_for(id);
    uint32_t cached = last_index;
    if (cached < b->count && value_at(b, cached, ID_HIGH) == id[1] &&
        value_at(b, cached, ID_LOW) == id[0])
        return value_at(b, cached, column);
    int found;
    uint32_t at = find_row(b, id, &found);
    if (!found)
        return 0;
    last_index = at;
    return value_at(b, at, column);
}

static int import_mhod(void *reader, void *record, uint32_t body_bytes, uint32_t mhod_type)
{
    /* Native skip treats negative lengths as relative seeks. */
    if (body_bytes > INT32_MAX)
        return -0xd0;
    if (!string_cache || finalized || body_bytes < 16)
        return ITunesDB_SkipImportBytes(reader, (int32_t)body_bytes);
    const uint32_t *id = persistent_id(record);

    void *file = RV_FIELD(reader, ITunesReader_file, void *);
    uint64_t start = 0, end = 0;
    if (BufferedFile_GetPosition(file, &start))
        return ITunesDB_SkipImportBytes(reader, (int32_t)body_bytes);

    uint32_t token = 0;
    int status = ITunesDB_ImportCachedString(reader, 1, mhod_type, string_cache, &token, 0, 1);
    int cursor_status = BufferedFile_GetPosition(file, &end);
    if (cursor_status || end < start || end - start > body_bytes) {
        release_token(token);
        return cursor_status ? cursor_status : -0xd0;
    }
    int trailing_status =
        ITunesDB_SkipImportBytes(reader, (int32_t)(body_bytes - (uint32_t)(end - start)));
    if (trailing_status) {
        release_token(token);
        return trailing_status;
    }
    if (status) {
        release_token(token);
        token = 0;
    }

    if (!buckets && token) {
        buckets = api->alloc(self, BUCKET_COUNT * sizeof(*buckets));
        if (buckets)
            for (unsigned i = 0; i < BUCKET_COUNT; i++) {
                buckets[i].rows = NULL;
                buckets[i].count = buckets[i].capacity = 0;
            }
    }
    if (!buckets) {
        release_token(token);
        return 0;
    }
    struct bucket *b = bucket_for(id);
    int found;
    uint32_t at = find_row(b, id, &found);
    if (!found && !token) {
        release_token(token);
        return 0;
    }
    struct artist_row *row = found ? &b->rows[at] : insert_row(b, at, id);
    if (!row) {
        release_token(token);
        return 0;
    }
    unsigned col = mhod_type == MHOD_SORT_ALBUM_ARTIST ? COL_SORT_ALBUM_ARTIST
                   : mhod_type == MHOD_SORT_ARTIST     ? COL_SORT_ARTIST
                                                       : COL_ALBUM_ARTIST;
    release_token(row->values[col]);
    row->values[col] = token;
    return 0;
}

static void album_artist_begin_import(void *track_data)
{
    clear_table();
    owner = track_data;
    string_cache = (uint8_t *)owner + TrackData_artist_cache;
}

static void album_artist_finish_import(int status)
{
    current_reader = NULL;
    if (status)
        clear_table();
    else
        compact();
}

static void album_artist_on_destroy(void *track_data)
{
    if (track_data == owner)
        clear_table();
}

uint32_t album_artist_import_tracks(uint32_t reader_arg, const void *next)
{
    void *reader = (void *)(uintptr_t)reader_arg;
    album_artist_begin_import(RV_FIELD(reader, ITunesReader_owner, void *));
    current_reader = reader;
    int status = (int)api->hook_next(next, reader_arg, 0, 0, 0, 0, 0);
    album_artist_finish_import(status);
    return (uint32_t)status;
}

uint32_t album_artist_skip_mhod_file(uint32_t file_arg, uint32_t body_bytes, uint32_t record_arg,
                                     uint32_t mhod_type, const void *next)
{
    if ((mhod_type == MHOD_ALBUM_ARTIST || mhod_type == MHOD_SORT_ALBUM_ARTIST) &&
        current_reader &&
        RV_FIELD(current_reader, ITunesReader_file, void *) == (void *)(uintptr_t)file_arg)
        return (uint32_t)import_mhod(current_reader, (void *)(uintptr_t)record_arg, body_bytes,
                                     mhod_type);
    return api->hook_next(next, file_arg, body_bytes, 0, 0, 0, 0);
}

uint32_t album_artist_skip_mhod_reader(uint32_t reader_arg, uint32_t body_bytes,
                                       uint32_t record_arg, uint32_t mhod_type, const void *next)
{
    if (mhod_type == MHOD_SORT_ARTIST && (void *)(uintptr_t)reader_arg == current_reader)
        return (uint32_t)import_mhod((void *)(uintptr_t)reader_arg,
                                     (void *)(uintptr_t)record_arg, body_bytes, mhod_type);
    return api->hook_next(next, reader_arg, body_bytes, 0, 0, 0, 0);
}

uint32_t album_artist_destroy_tracks(uint32_t track_data_arg, const void *next)
{
    album_artist_on_destroy((void *)(uintptr_t)track_data_arg);
    return api->hook_next(next, track_data_arg, 0, 0, 0, 0, 0);
}

void album_artist_unload(void)
{
    current_reader = NULL;
    clear_table();
}

int album_artist_imported(void)
{
    return owner != NULL && finalized;
}

uint32_t album_artist_token(const void *record)
{
    return record_token(record, COL_ALBUM_ARTIST);
}

uint32_t album_artist_sort_token(const void *record, int album_artist)
{
    return record_token(record, album_artist ? COL_SORT_ALBUM_ARTIST : COL_SORT_ARTIST);
}

uint32_t album_artist_read(const void *record, uint16_t *text, uint32_t max_units)
{
    uint32_t token = album_artist_token(record);
    if (!token || !max_units || max_units > INT32_MAX / 2)
        return 0;
    uint32_t bytes = 0;
    if (StringCache_ReadToken(string_cache, token, text, &bytes, max_units * 2))
        return 0;
    uint32_t units = bytes / 2;
    if (units && text[units - 1] >= 0xd800 && text[units - 1] <= 0xdbff)
        units--;
    return units;
}
