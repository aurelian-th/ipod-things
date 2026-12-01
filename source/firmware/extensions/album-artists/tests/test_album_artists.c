/* SPDX-License-Identifier: GPL-3.0-only */

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ext.h"
#include "osos-2.0.5.h"
#include "rv_api.h"
#ifndef __arm__
#undef RV_ARM
#define RV_ARM
#endif
#if UINTPTR_MAX > UINT32_MAX
#undef ITunesReader_owner
#define ITunesReader_owner (ITunesReader_file + (uint32_t)sizeof(void *))
#endif
#include "album_artist.h"

/* Host fake environment for album_artist.c and screen.c pure helpers. */
static int allocations;
_Alignas(void *) static uint8_t fake_owner[TrackData_artist_cache + 16];
_Alignas(void *) static uint8_t fake_reader[ITunesReader_owner + sizeof(void *)];
static uint8_t fake_file[16];
static uint64_t fake_pos;
static uint32_t invalidate_calls;
static uint32_t release_calls;
static uint32_t next_token_id = 100;

struct stub_string {
    uint16_t units[32];
    uint32_t len;
};
static struct stub_string stub_cache[64];

static void *host_alloc(rv_extension_handle h, uint32_t bytes)
{
    (void)h;
    allocations++;
    return malloc(bytes ? bytes : 1);
}

static void host_free(rv_extension_handle h, void *block)
{
    (void)h;
    if (block) {
        allocations--;
        free(block);
    }
}

struct mhod_blob {
    uint32_t mhod_type;
    const uint16_t *utf16;
    uint32_t units;
    uint32_t body_bytes;
};

static struct mhod_blob current_mhod;
static int skip_calls;

static uint32_t host_hook_next(const void *next, uint32_t a, uint32_t b, uint32_t c, uint32_t d,
                               uint32_t e, uint32_t f)
{
    (void)a;
    (void)b;
    (void)c;
    (void)d;
    (void)e;
    (void)f;
    if (!next)
        return 0;
    const char *tag = (const char *)next;
    if (!strcmp(tag, "skip_file") || !strcmp(tag, "skip_reader") || !strcmp(tag, "destroy")) {
        skip_calls++;
        return 0;
    }
    return 0;
}

static const struct rv_api host_api = {
    .alloc = host_alloc,
    .free = host_free,
    .hook_next = host_hook_next,
};
const struct rv_api *api = &host_api;
rv_extension_handle self = NULL;

void album_artists_invalidate(void *track_data)
{
    (void)track_data;
    invalidate_calls++;
}

int BufferedFile_GetPosition(void *file, uint64_t *position)
{
    assert(file == fake_file);
    *position = fake_pos;
    return 0;
}

int ITunesDB_ImportCachedString(void *reader, uint32_t encoding, uint32_t mhod_type, void *cache,
                                uint32_t *token, uint32_t glyph_field, int collect)
{
    (void)reader;
    (void)encoding;
    (void)cache;
    (void)glyph_field;
    (void)collect;
    assert(mhod_type == current_mhod.mhod_type);
    uint32_t idx = next_token_id++;
    uint32_t slot = idx % 64;
    stub_cache[slot].len = current_mhod.units;
    memcpy(stub_cache[slot].units, current_mhod.utf16, current_mhod.units * 2);
    *token = idx;
    fake_pos += 10;
    return 0;
}

int ITunesDB_SkipImportBytes(void *reader, int bytes)
{
    (void)reader;
    assert(bytes >= 0);
    fake_pos += (uint32_t)bytes;
    skip_calls++;
    return 0;
}

int StringCache_ReleaseToken(void *cache, uint32_t token)
{
    (void)cache;
    (void)token;
    release_calls++;
    return 0;
}

int StringCache_ReadToken(void *cache, uint32_t token, void *destination, uint32_t *bytes,
                          uint32_t maximum_bytes)
{
    (void)cache;
    uint32_t slot = token % 64;
    uint32_t want = stub_cache[slot].len * 2;
    if (want > maximum_bytes)
        want = maximum_bytes & ~1u;
    memcpy(destination, stub_cache[slot].units, want);
    *bytes = want;
    return 0;
}

void *UI_GetResourceBank(void) { return NULL; }
void ResourceBank_SetResource(void *b, uint32_t t, uint32_t i, const void *d, uint32_t s)
{
    (void)b;
    (void)t;
    (void)i;
    (void)d;
    (void)s;
}
void *ResourceBank_GetResource(void *b, uint32_t t, uint32_t i, uint32_t *s)
{
    (void)b;
    (void)t;
    (void)i;
    *s = 0;
    return NULL;
}

#include "album_artist.c"
#include "album_artists_index.h"
#include "screen.c"

static int test_cmp(void *ctx, const struct album_artist_track *a,
                    const struct album_artist_track *b)
{
    (void)ctx;
    return (a->token > b->token) - (a->token < b->token);
}

static void put32_le(uint8_t *p, uint32_t v)
{
    for (int i = 0; i < 4; i++)
        p[i] = (uint8_t)(v >> (8 * i));
}

static void test_import_and_packing(void)
{
    _Alignas(void *) static uint8_t rec1[MediaRecord_persistent_id + 8];
    *(void **)(rec1 + MediaRecord_track_data) = fake_owner;
    put32_le(rec1 + MediaRecord_persistent_id, 0x11223344u);
    put32_le(rec1 + MediaRecord_persistent_id + 4, 0x55667788u);

    *(void **)(fake_reader + ITunesReader_file) = fake_file;
    *(void **)(fake_reader + ITunesReader_owner) = fake_owner;

    skip_calls = 0;
    album_artist_begin_import(fake_owner);
    current_reader = fake_reader;

    current_mhod = (struct mhod_blob){22, (const uint16_t[]){'F', 'o', 'o'}, 3, 24};
    fake_pos = 100;
    assert(import_mhod(fake_reader, rec1, 24, 22) == 0);

    current_mhod = (struct mhod_blob){29, (const uint16_t[]){'S', 'o', 'r', 't'}, 4, 24};
    fake_pos = 200;
    assert(import_mhod(fake_reader, rec1, 24, 29) == 0);

    current_mhod = (struct mhod_blob){23, (const uint16_t[]){'A', 'r', 't'}, 3, 20};
    fake_pos = 300;
    assert(import_mhod(fake_reader, rec1, 20, 23) == 0);

    /* Unhandled MHOD skips cleanly via hook_next. */
    assert(album_artist_skip_mhod_file(0x1234u, 16, 0, 1, "skip_file") == 0);
    assert(album_artist_skip_mhod_reader(0x5678u, 12, 0, 1, "skip_reader") == 0);
    assert(skip_calls == 5);

    album_artist_finish_import(0);
    assert(finalized == 1);
    assert(album_artist_token(rec1) == 100);
    assert(album_artist_sort_token(rec1, 1) == 101);
    assert(album_artist_sort_token(rec1, 0) == 102);

    uint16_t buf[16] = {0};
    assert(album_artist_read(rec1, buf, 16) == 3);
    assert(buf[0] == 'F' && buf[1] == 'o' && buf[2] == 'o');

    /* Duplicate persistent_id insertion across additional tracks exercises bucket compaction. */
    album_artist_begin_import(fake_owner);
    current_reader = fake_reader;
    for (uint32_t k = 0; k < 20; k++) {
        _Alignas(void *) uint8_t rec_extra[MediaRecord_persistent_id + 8];
        memset(rec_extra, 0, sizeof rec_extra);
        *(void **)(rec_extra + MediaRecord_track_data) = fake_owner;
        put32_le(rec_extra + MediaRecord_persistent_id, 0x1000u + k);
        put32_le(rec_extra + MediaRecord_persistent_id + 4, 0x2000u);
        current_mhod = (struct mhod_blob){22, (const uint16_t[]){'B', 'a', 'r'}, 3, 24};
        fake_pos = 100;
        assert(import_mhod(fake_reader, rec_extra, 24, 22) == 0);
    }
    album_artist_finish_import(0);

    /* Destroy releases all tokens and frees buckets cleanly. */
    album_artist_on_destroy(fake_owner);
    assert(allocations == 0);
    assert(release_calls >= 3);
    assert(invalidate_calls >= 1);
    assert(album_artist_token(rec1) == 0);

    /* Failed import cleans up with zero leaked allocations. */
    album_artist_begin_import(fake_owner);
    current_mhod = (struct mhod_blob){22, (const uint16_t[]){'X'}, 1, 24};
    fake_pos = 100;
    assert(import_mhod(fake_reader, rec1, 24, 22) == 0);
    album_artist_finish_import(1);
    assert(allocations == 0);
}

static void test_index_sorting_and_jumps(void)
{
    struct album_artist_track tracks[4] = {
        {.token = 30, .order = 2},
        {.token = 10, .order = 5},
        {.token = 10, .order = 1},
        {.token = 20, .order = 0},
    };
    album_artist_sort(tracks, 4, test_cmp, NULL);
    assert(tracks[0].token == 10 && tracks[0].order == 1);
    assert(tracks[1].token == 10 && tracks[1].order == 5);
    assert(tracks[2].token == 20 && tracks[3].token == 30);

    struct artist_group rows[3] = {
        {.token = 100, .albums = 1},
        {.token = 200, .albums = 2},
        {.token = 300, .albums = 3},
    };
    struct album_artist_track perm[3] = {
        {.group_index = 2, .order = 0},
        {.group_index = 0, .order = 1},
        {.group_index = 1, .order = 2},
    };
    album_artist_reorder(rows, perm, 3);
    assert(rows[0].token == 300 && rows[1].token == 100 && rows[2].token == 200);

    uint32_t valid_jump[] = {2, 'A', 0, 'M', 3, 0, UINT32_MAX};
    assert(album_artist_valid_jumps(valid_jump, 5) == 1);
    assert(album_artist_jump_letter(valid_jump, 0) == 'A');
    assert(album_artist_jump_letter(valid_jump, 2) == 'A');
    assert(album_artist_jump_letter(valid_jump, 3) == 'M');
    uint32_t bad_jump[] = {2, 'A', 0, 'M', 0, 0, UINT32_MAX};
    assert(album_artist_valid_jumps(bad_jump, 5) == 0);
}

static void test_screen_rebind(void)
{
    /* Single-view VCvs with option Resource_SORC = old_id inside RES_StatusBarWhite_Text. */
    uint8_t vcvs[64] = {0};
    struct block_writer w = {vcvs, 0, sizeof vcvs};
    write_word(&w, 1);
    uint32_t vb = write_block_begin(&w, RES_StatusBarWhite_Text);
    write_word(&w, 1);
    uint32_t ob = write_block_begin(&w, Resource_SORC);
    write_word(&w, 0x0dad9999u);
    write_block_end(&w, ob);
    write_block_end(&w, vb);

    uint8_t out[64] = {0};
    uint32_t out_bytes =
        screen_rebind_vcvs(vcvs, w.at, RES_StatusBarWhite_Text, SOURCE_ID, out, sizeof out);
    assert(out_bytes == w.at);
    const uint8_t *vdata = NULL, *odata = NULL;
    uint32_t vbytes = 0, vkind = 0, obytes = 0, okind = 0;
    assert(block_at(out, out_bytes, 0, &vdata, &vbytes, &vkind));
    assert(vkind == RES_StatusBarWhite_Text);
    assert(block_at(vdata, vbytes, 0, &odata, &obytes, &okind));
    assert(okind == Resource_SORC && obytes == 4 && word_at(odata, 0) == SOURCE_ID);

    uint8_t slst[20] = {0};
    put32_le(slst + 0, 1);
    put32_le(slst + 4, 8);
    put32_le(slst + 8, 0x11111111u);
    put32_le(slst + 12, RES_MediaLists_Artists_Screen_Default);
    uint8_t slst_out[20] = {0};
    assert(screen_rewrite_slst(slst, 16, ALBUM_ARTISTS_LAYOUT_ID, slst_out, sizeof slst_out));
    assert(word_at(slst_out, 12) == ALBUM_ARTISTS_LAYOUT_ID);
}

int main(void)
{
    test_import_and_packing();
    puts("PASS: album_artist import, lookup, compaction, destroy");
    test_index_sorting_and_jumps();
    puts("PASS: album_artists index sort, reorder, jump table");
    test_screen_rebind();
    puts("PASS: screen VCvs/SLst resource rebind");
    return 0;
}
