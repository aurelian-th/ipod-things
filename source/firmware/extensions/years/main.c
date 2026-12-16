/* SPDX-License-Identifier: GPL-3.0-only */
/* Years extension for RevisionOS:
 * Walks RetailOS's live TrackData MediaRecord chain, groups music tracks by
 * release year (newest first, Unknown Year last), opens a year's songs sorted
 * alphabetically (case-insensitive), and plays any chosen song in native
 * Now Playing. Zero permanent RAM when closed. */

#include "osos-2.0.5.h"
#include "rv_api.h"
#include "rv_libc.h"
#include "rv_media.h"
#include "rv_menus.h"
#include "rv_ui.h"
#include <stddef.h>
#include <stdint.h>

#define MAX_YEARS_CAP 200u
#define MAX_SONGS_CAP 500u
#define TITLE_MAX 56

struct year_bucket {
    uint16_t year; /* 0 = Unknown Year */
    uint32_t count;
};

struct year_list {
    uint32_t count;
    uint32_t cap;
    struct year_bucket items[];
};

struct song_item {
    void *record;
    struct MediaEntry *entry;
    char title[TITLE_MAX];
};

struct song_list {
    uint32_t count;
    uint32_t cap;
    struct song_item items[];
};

static const struct rv_api *api;
static rv_extension_handle self;
static void *lib_ref;
static void *cached_td;
static struct year_list *years;
static struct song_list *songs;
static uint16_t active_year;
static char row_label_buf[24];
static char row_detail_buf[20];
static char songs_title_buf[24];

static int ci_strcmp(const char *a, const char *b)
{
    while (*a && *b) {
        unsigned char ca = (unsigned char)*a++;
        unsigned char cb = (unsigned char)*b++;
        if (ca >= 'A' && ca <= 'Z')
            ca = (unsigned char)(ca + ('a' - 'A'));
        if (cb >= 'A' && cb <= 'Z')
            cb = (unsigned char)(cb + ('a' - 'A'));
        if (ca != cb)
            return (int)ca - (int)cb;
    }
    return (int)(unsigned char)*a - (int)(unsigned char)*b;
}

/* Descending by year; 0 (Unknown Year) always sorts last. */
static int year_comes_before(uint16_t a, uint16_t b)
{
    if (a == b)
        return 0;
    if (a == 0)
        return 0;
    if (b == 0)
        return 1;
    return a > b;
}

static void add_year_hit(struct year_list *yl, uint16_t year)
{
    for (uint32_t i = 0; i < yl->count; i++) {
        if (yl->items[i].year == year) {
            yl->items[i].count++;
            return;
        }
    }
    if (yl->count >= yl->cap)
        return;
    uint32_t pos = yl->count++;
    while (pos > 0 && year_comes_before(year, yl->items[pos - 1u].year)) {
        yl->items[pos] = yl->items[pos - 1u];
        pos--;
    }
    yl->items[pos].year = year;
    yl->items[pos].count = 1u;
}

static void insert_song_sorted(struct song_list *sl, const struct song_item *cand)
{
    if (sl->count == sl->cap && ci_strcmp(cand->title, sl->items[sl->count - 1u].title) >= 0)
        return;
    uint32_t pos = sl->count;
    if (pos == sl->cap)
        pos = sl->cap - 1u;
    else
        sl->count++;
    while (pos > 0 && ci_strcmp(cand->title, sl->items[pos - 1u].title) < 0) {
        sl->items[pos] = sl->items[pos - 1u];
        pos--;
    }
    sl->items[pos] = *cand;
}

static char *put_u32(char *out, const char *end, uint32_t val)
{
    char tmp[12];
    int n = 0;
    do {
        tmp[n++] = (char)('0' + (val % 10u));
        val /= 10u;
    } while (val && n < (int)sizeof tmp);
    while (n > 0 && out + 1 < end)
        *out++ = tmp[--n];
    *out = 0;
    return out;
}

static char *put_str(char *out, const char *end, const char *s)
{
    while (*s && out + 1 < end)
        *out++ = *s++;
    *out = 0;
    return out;
}

static void format_year(char *buf, uint32_t cap, uint16_t year)
{
    if (year == 0)
        put_str(buf, buf + cap, "Unknown Year");
    else
        put_u32(buf, buf + cap, year);
}

static int is_music_record(const void *rec, const void *td)
{
    if (!rec || RV_FIELD(rec, MediaRecord_track_data, const void *) != td)
        return 0;
    uint32_t k = RV_FIELD(rec, MediaRecord_media_kind, uint32_t);
    uint32_t excl = MediaKind_Movie | MediaKind_MusicVideo | MediaKind_TVShow | MediaKind_Rental;
    return (k == 0u || (k & MediaKind_Music) != 0u) && (k & excl) == 0u &&
           RV_FIELD(rec, MediaRecord_entries, void *) != NULL;
}

RV_ARM static void release_songs(void)
{
    if (songs) {
        api->free(self, songs);
        songs = NULL;
    }
}

RV_ARM static void release_all(void)
{
    release_songs();
    if (years) {
        api->free(self, years);
        years = NULL;
    }
    cached_td = NULL;
    if (lib_ref) {
        LibraryModelRef_Release(&lib_ref);
        lib_ref = NULL;
    }
}

RV_ARM static void copy_item_text(const struct MediaItem *item, uint32_t slot, char *dst,
                                  uint32_t cap)
{
    dst[0] = 0;
    _Alignas(4) uint8_t ns_raw[NativeString_bytes];
    struct NativeString *ns = (struct NativeString *)ns_raw;
    const char *s = rv_item_text(item, slot, ns);
    if (s)
        rv_copy_utf8(dst, cap, s);
    NativeString_Destroy(ns);
}

RV_ARM static int build_years_list(void *menu_controller)
{
    release_all();

    if (!MusicMenu_ConfigureLibraryBrowser(menu_controller, MediaKind_Music, 0, 1,
                                           LibraryGrouping_Albums, LibrarySort_Artist, 0))
        return 0;

    void *model = LibraryBrowser_Create(0);
    if (!model)
        return 0;
    LibraryModelRef_Init(&lib_ref, model, 0);

    void *browser = RV_FIELD(model, LibraryBrowser_browser, void *);
    void *owner = browser ? MediaBrowser_GetOwner(browser) : NULL;
    void *td = owner ? RV_FIELD(owner, MediaBrowser_track_data, void *) : NULL;
    if (!td || RV_FIELD(td, TrackData_magic, uint32_t) != TrackData_MagicValue) {
        release_all();
        return 0;
    }

    uint32_t bytes = (uint32_t)sizeof(struct year_list) +
                     MAX_YEARS_CAP * (uint32_t)sizeof(struct year_bucket);
    years = api->alloc(self, bytes);
    if (!years) {
        release_all();
        return 0;
    }
    years->count = 0;
    years->cap = MAX_YEARS_CAP;
    cached_td = td;

    _Alignas(4) uint8_t item_buf[MediaItem_bytes];
    struct MediaItem *item = (struct MediaItem *)item_buf;

    void *rec = RV_FIELD(td, TrackData_first_record, void *);
    for (uint32_t steps = 0; rec && steps < 100000u; steps++) {
        if (RV_FIELD(rec, MediaRecord_track_data, const void *) != td)
            break;
        if (is_music_record(rec, td)) {
            MediaItem_InitFromRecord(item, rec, 0);
            if (rv_item_valid(item)) {
                uint16_t yr = (uint16_t)(rv_item_value(item, MediaItem_year_method) & 0xffffu);
                add_year_hit(years, yr);
            }
            MediaItem_Destroy(item);
        }
        rec = RV_FIELD(rec, MediaRecord_next, void *);
    }
    return 1;
}

RV_ARM static int build_songs_for_year(uint16_t target_year)
{
    release_songs();
    if (!cached_td || RV_FIELD(cached_td, TrackData_magic, uint32_t) != TrackData_MagicValue)
        return 0;

    uint32_t bytes = (uint32_t)sizeof(struct song_list) +
                     MAX_SONGS_CAP * (uint32_t)sizeof(struct song_item);
    songs = api->alloc(self, bytes);
    if (!songs)
        return 0;
    songs->count = 0;
    songs->cap = MAX_SONGS_CAP;
    active_year = target_year;

    TrackData_AcquireStringCaches(cached_td);
    _Alignas(4) uint8_t item_buf[MediaItem_bytes];
    struct MediaItem *item = (struct MediaItem *)item_buf;

    void *rec = RV_FIELD(cached_td, TrackData_first_record, void *);
    for (uint32_t steps = 0; rec && steps < 100000u; steps++) {
        if (RV_FIELD(rec, MediaRecord_track_data, const void *) != cached_td)
            break;
        if (is_music_record(rec, cached_td)) {
            MediaItem_InitFromRecord(item, rec, 0);
            if (rv_item_valid(item)) {
                uint16_t yr = (uint16_t)(rv_item_value(item, MediaItem_year_method) & 0xffffu);
                if (yr == target_year) {
                    struct song_item cand;
                    cand.record = rec;
                    cand.entry = RV_FIELD(rec, MediaRecord_entries, struct MediaEntry *);
                    copy_item_text(item, MediaItem_title_method, cand.title, TITLE_MAX);
                    if (!cand.title[0])
                        memcpy(cand.title, "Unknown Track", 14);
                    insert_song_sorted(songs, &cand);
                }
            }
            MediaItem_Destroy(item);
        }
        rec = RV_FIELD(rec, MediaRecord_next, void *);
    }
    TrackData_ReleaseStringCaches(cached_td);
    return 1;
}

RV_ARM static void play_song_index(const struct rv_context *ctx, uint32_t index)
{
    if (!songs || index >= songs->count)
        return;

    uint32_t added = 0;
    uint32_t play_at = 0;
    void *player = rv_player_lock();
    if (player) {
        ArtworkSession_Stop((uint8_t *)player + MediaPlayer_artwork_session);
        MediaPlayer_InitializePlaybackList(player, 0u, 3u);
        void *view = (uint8_t *)player + MediaPlayer_playback_view;
        struct MediaList *dst = RV_FIELD(view, MediaListView_list, struct MediaList *);
        struct MediaEntry *root = dst ? RV_FIELD(dst, MediaList_root, struct MediaEntry *) : NULL;
        if (MediaListView_IsValid(view) && dst && root) {
            void *td = RV_FIELD(dst, MediaList_track_data, void *);
            struct MediaEntry *tail = NULL;
            if (td)
                TrackData_AcquireStringCaches(td);
            for (uint32_t i = 0; i < songs->count; i++) {
                struct MediaEntry *src = songs->items[i].entry;
                if (!src)
                    continue;
                if (i == index)
                    play_at = added;
                struct MediaEntry *cursor[2] = {root, tail};
                struct MediaEntry *ins = MediaList_CopyEntryAtPosition(src, dst, cursor, 0u);
                if (ins) {
                    tail = ins;
                    added++;
                }
            }
            if (td)
                TrackData_ReleaseStringCaches(td);
            if (added > 0) {
                if (play_at >= added)
                    play_at = 0;
                MediaList_NotifyChanged(dst);
                MediaPlayer_ClearPreparedTrack(player);
                Audio_SetPlaybackSource(RV_FIELD(player, MediaPlayer_playback_source, void *));
                MediaPlayer_PlayIndex(player, (int)play_at, 0u, 0u, 0u);
                if (RV_FIELD(player, MediaPlayer_current_track, void *))
                    MediaPlayer_RebuildArtwork(player);
            }
        }
        rv_player_unlock(player);
    }

    if (added > 0) {
        if (App)
            App_SyncCurrentItem(App);
        if (NowPlayingModel_Instance)
            NowPlayingModel_RefreshCurrentItem(NowPlayingModel_Instance);
        void *np = ControllerRegistry_InvokeControllerFactory(
            UI_GetControllerRegistry(), "TMediaNowPlayingCntlr", "TMediaNowPlayingCntlr");
        if (np && ctx && ctx->controller) {
            void (*push)(void *, void *) =
                *(void **)((uint8_t *)*(void **)ctx->controller + ScreenController_push_method);
            push(ctx->controller, np);
        }
    }
}

static void open_years(const struct rv_context *ctx)
{
    if (!ctx || !ctx->controller)
        return;
    if (!build_years_list(ctx->controller))
        return;
    if (api->ui_push(self, "years-list", NULL) != RV_OK)
        release_all();
}

static uint32_t years_rows(const struct rv_context *ctx)
{
    (void)ctx;
    return (!years || years->count == 0) ? 1u : years->count;
}

static const char *years_row(const struct rv_context *ctx, uint32_t index, const char **detail)
{
    (void)ctx;
    if (!years || years->count == 0) {
        *detail = "";
        return "No songs";
    }
    format_year(row_label_buf, sizeof row_label_buf, years->items[index].year);
    char *p = put_u32(row_detail_buf, row_detail_buf + sizeof row_detail_buf,
                      years->items[index].count);
    put_str(p, row_detail_buf + sizeof row_detail_buf,
            years->items[index].count == 1u ? " song" : " songs");
    *detail = row_detail_buf;
    return row_label_buf;
}

static int years_select(const struct rv_context *ctx, uint32_t index)
{
    (void)ctx;
    if (!years || index >= years->count)
        return 0;
    uint16_t yr = years->items[index].year;
    if (!build_songs_for_year(yr))
        return 0;
    format_year(songs_title_buf, sizeof songs_title_buf, yr);
    if (api->ui_push(self, "year-songs", songs_title_buf) != RV_OK)
        release_songs();
    return 0;
}

static void years_closed(const struct rv_context *ctx)
{
    (void)ctx;
    release_all();
}

static uint32_t songs_rows(const struct rv_context *ctx)
{
    (void)ctx;
    return (!songs || songs->count == 0) ? 1u : songs->count;
}

static const char *songs_row(const struct rv_context *ctx, uint32_t index, const char **detail)
{
    (void)ctx;
    *detail = "";
    if (!songs || songs->count == 0)
        return "No songs";
    return songs->items[index].title;
}

static int songs_select(const struct rv_context *ctx, uint32_t index)
{
    if (songs && index < songs->count)
        play_song_index(ctx, index);
    return 0;
}

static void songs_closed(const struct rv_context *ctx)
{
    (void)ctx;
    release_songs();
}

static const struct rv_screen screens[] = {
    RV_SCREEN_DYNAMIC_LIST("years-list", "Years", years_rows, years_row, years_select,
                           .closed = years_closed),
    RV_SCREEN_DYNAMIC_LIST("year-songs", "Year", songs_rows, songs_row, songs_select,
                           .closed = songs_closed),
};

static const struct rv_menu_entry entries[] = {
    RV_MENU_ENTRY(RV_MENU_MUSIC, RV_MUSIC_PLAYLISTS, RV_ROW_ACTION("Years", open_years)),
};

static void on_unload(void)
{
    release_all();
}

static const struct rv_descriptor extension = {
    .size = sizeof extension,
    .unload = on_unload,
    RV_SCREENS(screens),
    RV_ENTRIES(entries),
};

const struct rv_descriptor *rv_module_entry(const struct rv_api *rv_api, rv_extension_handle handle)
{
    api = rv_api;
    self = handle;
    lib_ref = NULL;
    cached_td = NULL;
    years = NULL;
    songs = NULL;
    active_year = 0;
    return &extension;
}
