/* SPDX-License-Identifier: GPL-3.0-only */
/* Starred Songs extension for RevisionOS:
 * Walks RetailOS's live TrackData MediaRecord chain, keeps only starred songs
 * (rating >= 1 star), sorts descending by star rating (5..1) and alphabetically
 * (case-insensitive) within each rating, and plays any chosen song in native
 * Now Playing. Zero permanent RAM when closed. */

#include "osos-2.0.5.h"
#include "rv_api.h"
#include "rv_libc.h"
#include "rv_media.h"
#include "rv_menus.h"
#include "rv_ui.h"
#include <stddef.h>
#include <stdint.h>

enum {
    KEY_MIN_STARS = 1,
};

#define MAX_STARRED_CAP 500u
#define TITLE_MAX 56

struct starred_item {
    void *record;
    struct MediaEntry *entry;
    uint8_t stars; /* 1..5 */
    char title[TITLE_MAX];
};

struct starred_list {
    uint32_t count;
    uint32_t cap;
    struct starred_item items[];
};

static const struct rv_api *api;
static rv_extension_handle self;
static void *lib_ref;
static struct starred_list *list;

static const char *const filter_labels[4] = {
    "All Starred (1-5)",
    "3+ Stars",
    "4+ Stars",
    "5 Stars Only",
};

static const char *const star_labels[6] = {
    "",
    "1 Star",
    "2 Stars",
    "3 Stars",
    "4 Stars",
    "5 Stars",
};

static uint8_t min_stars_setting(void)
{
    switch (api->setting_int(self, KEY_MIN_STARS)) {
    case 1:
        return 3u;
    case 2:
        return 4u;
    case 3:
        return 5u;
    default:
        return 1u;
    }
}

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

/* Higher star rating first; alphabetical by title within the same star rating. */
static int comes_before(const struct starred_item *a, const struct starred_item *b)
{
    if (a->stars != b->stars)
        return a->stars > b->stars;
    return ci_strcmp(a->title, b->title) < 0;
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

static void insert_sorted(struct starred_list *sl, const struct starred_item *cand)
{
    if (sl->count == sl->cap && !comes_before(cand, &sl->items[sl->count - 1u]))
        return;

    uint32_t pos = sl->count;
    if (pos == sl->cap)
        pos = sl->cap - 1u;
    else
        sl->count++;

    while (pos > 0 && comes_before(cand, &sl->items[pos - 1u])) {
        sl->items[pos] = sl->items[pos - 1u];
        pos--;
    }
    sl->items[pos] = *cand;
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

RV_ARM static int build_starred_list(void *menu_controller)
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

    uint32_t bytes = (uint32_t)sizeof(struct starred_list) +
                     MAX_STARRED_CAP * (uint32_t)sizeof(struct starred_item);
    list = api->alloc(self, bytes);
    if (!list) {
        release_list();
        return 0;
    }
    list->count = 0;
    list->cap = MAX_STARRED_CAP;

    uint8_t min_stars = min_stars_setting();
    TrackData_AcquireStringCaches(td);
    _Alignas(4) uint8_t item_buf[MediaItem_bytes];
    struct MediaItem *item = (struct MediaItem *)item_buf;

    void *rec = RV_FIELD(td, TrackData_first_record, void *);
    for (uint32_t steps = 0; rec && steps < 100000u; steps++) {
        if (RV_FIELD(rec, MediaRecord_track_data, const void *) != td)
            break;
        if (is_music_record(rec, td)) {
            MediaItem_InitFromRecord(item, rec, 0);
            if (rv_item_valid(item)) {
                int32_t raw_rating = MediaItem_GetRating(item);
                uint8_t stars = (raw_rating >= 20) ? (uint8_t)(raw_rating / 20) : 0u;
                if (stars > 5u)
                    stars = 5u;
                if (stars >= min_stars) {
                    struct starred_item cand;
                    cand.record = rec;
                    cand.entry = RV_FIELD(rec, MediaRecord_entries, struct MediaEntry *);
                    cand.stars = stars;
                    copy_item_text(item, MediaItem_title_method, cand.title, TITLE_MAX);
                    if (!cand.title[0])
                        memcpy(cand.title, "Unknown Track", 14);
                    insert_sorted(list, &cand);
                }
            }
            MediaItem_Destroy(item);
        }
        rec = RV_FIELD(rec, MediaRecord_next, void *);
    }
    TrackData_ReleaseStringCaches(td);
    return 1;
}

RV_ARM static void play_starred_index(const struct rv_context *ctx, uint32_t index)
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

static void open_starred(const struct rv_context *ctx)
{
    if (!ctx || !ctx->controller)
        return;
    if (!build_starred_list(ctx->controller))
        return;
    if (api->ui_push(self, "starred-list", NULL) != RV_OK)
        release_list();
}

static uint32_t starred_rows(const struct rv_context *ctx)
{
    (void)ctx;
    return (!list || list->count == 0) ? 1u : list->count;
}

static const char *starred_row(const struct rv_context *ctx, uint32_t index, const char **detail)
{
    (void)ctx;
    if (!list || list->count == 0) {
        *detail = "";
        return "No starred songs";
    }
    uint8_t s = list->items[index].stars;
    *detail = s <= 5u ? star_labels[s] : "";
    return list->items[index].title;
}

static int starred_select(const struct rv_context *ctx, uint32_t index)
{
    if (list && index < list->count)
        play_starred_index(ctx, index);
    return 0;
}

static void starred_closed(const struct rv_context *ctx)
{
    (void)ctx;
    release_list();
}

static const struct rv_setting settings[] = {
    RV_SETTING_CHOICE(KEY_MIN_STARS, "Starred Songs Filter", 0, filter_labels),
};

static const struct rv_screen screens[] = {
    RV_SCREEN_DYNAMIC_LIST("starred-list", "Starred Songs", starred_rows, starred_row,
                           starred_select, .closed = starred_closed),
    RV_SCREEN_CHOICE("starred-filter", "Starred Songs", KEY_MIN_STARS, filter_labels,
                     .caption = "Minimum star rating shown",
                     .bitmap = RV_BITMAP("settings-starred")),
};

static const struct rv_menu_entry entries[] = {
    RV_MENU_ENTRY(RV_MENU_MUSIC, RV_MUSIC_PLAYLISTS, RV_ROW_ACTION("Starred Songs", open_starred)),
    RV_MENU_ENTRY(RV_MENU_SETTINGS, RV_SETTINGS_SOUND_CHECK,
                  RV_ROW_PUSH("Starred Songs", "starred-filter"),
                  .caption = "Minimum star rating shown",
                  .bitmap = RV_BITMAP("settings-starred")),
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
