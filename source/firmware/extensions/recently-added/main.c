/* SPDX-License-Identifier: GPL-3.0-only */
/* Recently Added extension for RevisionOS:
 * Walks RetailOS's live TrackData MediaRecord chain (works identically for
 * iTunes sync, Revision Manager Music sync, and Folder Sync), selects the top N
 * tracks by MediaRecord_date_added (falling back to date_modified), and plays
 * any chosen track directly in native Now Playing. Zero RAM when closed. */

#include "osos-2.0.5.h"
#include "rv_api.h"
#include "rv_libc.h"
#include "rv_media.h"
#include "rv_menus.h"
#include "rv_ui.h"
#include <stddef.h>
#include <stdint.h>

enum {
    KEY_LIMIT = 1,
};

#define MAX_RECENT_CAP 200u
#define TITLE_MAX 56
#define ARTIST_MAX 40

struct recent_item {
    void *record;
    struct MediaEntry *entry;
    uint32_t date_added;
    uint32_t album_token;
    uint16_t disc_num;
    uint16_t track_num;
    char title[TITLE_MAX];
    char artist[ARTIST_MAX];
};

struct recent_list {
    uint32_t count;
    uint32_t cap;
    struct recent_item items[];
};

static const struct rv_api *api;
static rv_extension_handle self;
static void *lib_ref;
static struct recent_list *list;

static const char *const limit_labels[] = {
    "25 Songs",
    "50 Songs",
    "100 Songs",
    "200 Songs",
};

static uint32_t configured_limit(void)
{
    int32_t idx = api->setting_int(self, KEY_LIMIT);
    switch (idx) {
    case 0:
        return 25u;
    case 1:
        return 50u;
    case 3:
        return 200u;
    default:
        return 100u;
    }
}

/* Newer date_added first; ties within the same sync batch keep album/disc/track order. */
static int comes_before(const struct recent_item *a, const struct recent_item *b)
{
    if (a->date_added != b->date_added)
        return a->date_added > b->date_added;
    if (a->album_token != b->album_token)
        return a->album_token < b->album_token;
    if (a->disc_num != b->disc_num)
        return a->disc_num < b->disc_num;
    return a->track_num < b->track_num;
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

static void insert_sorted(struct recent_list *rl, const struct recent_item *cand)
{
    if (rl->count == rl->cap && !comes_before(cand, &rl->items[rl->count - 1u]))
        return;

    uint32_t pos = rl->count;
    if (pos == rl->cap)
        pos = rl->cap - 1u;
    else
        rl->count++;

    while (pos > 0 && comes_before(cand, &rl->items[pos - 1u])) {
        rl->items[pos] = rl->items[pos - 1u];
        pos--;
    }
    rl->items[pos] = *cand;
}

RV_ARM static void release_list(void)
{
    if (list) {
        api->free(self, list);
        list = NULL;
    }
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

RV_ARM static int build_recent_list(void *menu_controller)
{
    release_list();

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
        release_list();
        return 0;
    }

    uint32_t cap = configured_limit();
    if (cap > MAX_RECENT_CAP)
        cap = MAX_RECENT_CAP;

    uint32_t bytes = (uint32_t)sizeof(struct recent_list) + cap * (uint32_t)sizeof(struct recent_item);
    list = api->alloc(self, bytes);
    if (!list) {
        release_list();
        return 0;
    }
    list->count = 0;
    list->cap = cap;

    void *rec = RV_FIELD(td, TrackData_first_record, void *);
    for (uint32_t steps = 0; rec && steps < 100000u; steps++) {
        if (RV_FIELD(rec, MediaRecord_track_data, const void *) != td)
            break;
        if (is_music_record(rec, td)) {
            uint32_t ts = RV_FIELD(rec, MediaRecord_date_added, uint32_t);
            if (ts == 0u)
                ts = RV_FIELD(rec, MediaRecord_date_modified, uint32_t);
            struct recent_item cand;
            cand.record = rec;
            cand.entry = RV_FIELD(rec, MediaRecord_entries, struct MediaEntry *);
            cand.date_added = ts;
            cand.album_token = RV_FIELD(rec, MediaRecord_album_token, uint32_t);
            cand.disc_num = RV_FIELD(rec, MediaRecord_disc_number, uint16_t);
            cand.track_num = RV_FIELD(rec, MediaRecord_track_number, uint16_t);
            cand.title[0] = 0;
            cand.artist[0] = 0;
            insert_sorted(list, &cand);
        }
        rec = RV_FIELD(rec, MediaRecord_next, void *);
    }

    /* Populate UTF-8 title and artist strings only for the selected top N tracks. */
    TrackData_AcquireStringCaches(td);
    _Alignas(4) uint8_t item_buf[MediaItem_bytes];
    struct MediaItem *item = (struct MediaItem *)item_buf;
    for (uint32_t i = 0; i < list->count; i++) {
        MediaItem_InitFromRecord(item, list->items[i].record, 0);
        if (rv_item_valid(item)) {
            copy_item_text(item, MediaItem_title_method, list->items[i].title, TITLE_MAX);
            copy_item_text(item, MediaItem_artist_method, list->items[i].artist, ARTIST_MAX);
            if (!list->items[i].artist[0])
                copy_item_text(item, MediaItem_display_artist_method, list->items[i].artist,
                               ARTIST_MAX);
        }
        if (!list->items[i].title[0])
            memcpy(list->items[i].title, "Unknown Track", 14);
        MediaItem_Destroy(item);
    }
    TrackData_ReleaseStringCaches(td);
    return 1;
}

RV_ARM static void play_recent_index(const struct rv_context *ctx, uint32_t index)
{
    if (!list || index >= list->count)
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
            for (uint32_t i = 0; i < list->count; i++) {
                struct MediaEntry *src = list->items[i].entry;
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

static void open_recent(const struct rv_context *ctx)
{
    if (!ctx || !ctx->controller)
        return;
    if (!build_recent_list(ctx->controller))
        return;
    if (api->ui_push(self, "recent-list", NULL) != RV_OK)
        release_list();
}

static uint32_t recent_rows(const struct rv_context *ctx)
{
    (void)ctx;
    return (!list || list->count == 0) ? 1u : list->count;
}

static const char *recent_row(const struct rv_context *ctx, uint32_t index, const char **detail)
{
    (void)ctx;
    if (!list || list->count == 0) {
        *detail = "";
        return "No songs in library";
    }
    *detail = list->items[index].artist;
    return list->items[index].title;
}

static int recent_select(const struct rv_context *ctx, uint32_t index)
{
    if (list && index < list->count)
        play_recent_index(ctx, index);
    return 0;
}

static void recent_closed(const struct rv_context *ctx)
{
    (void)ctx;
    release_list();
}

static const struct rv_setting settings[] = {
    RV_SETTING_CHOICE(KEY_LIMIT, "Recently Added Limit", 2, limit_labels),
};

static const struct rv_screen screens[] = {
    RV_SCREEN_DYNAMIC_LIST("recent-list", "Recently Added", recent_rows, recent_row, recent_select,
                           .closed = recent_closed),
    RV_SCREEN_CHOICE("recent-limit", "Recently Added", KEY_LIMIT, limit_labels,
                     .caption = "Number of newest songs shown",
                     .bitmap = RV_BITMAP("settings-recent")),
};

static const struct rv_menu_entry entries[] = {
    RV_MENU_ENTRY(RV_MENU_MUSIC, RV_MUSIC_PLAYLISTS, RV_ROW_ACTION("Recently Added", open_recent)),
    RV_MENU_ENTRY(RV_MENU_SETTINGS, RV_SETTINGS_SOUND_CHECK,
                  RV_ROW_PUSH("Recently Added", "recent-limit"),
                  .caption = "Number of newest songs shown",
                  .bitmap = RV_BITMAP("settings-recent")),
};

static void on_unload(void)
{
    release_list();
}

static const struct rv_descriptor extension = {
    .size = sizeof extension,
    .unload = on_unload,
    RV_SETTINGS(settings),
    RV_SCREENS(screens),
    RV_ENTRIES(entries),
};

const struct rv_descriptor *rv_module_entry(const struct rv_api *rv_api, rv_extension_handle handle)
{
    api = rv_api;
    self = handle;
    lib_ref = NULL;
    list = NULL;
    return &extension;
}
