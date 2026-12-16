/* SPDX-License-Identifier: GPL-3.0-only */

/* Album Artists: groups artists by TPE2 with Track Artist fallback and
 * TSO2/TSOP sort ordering, matching Apple's native Artists browser. */

#include "album_artist.h"
#include "album_artists.h"
#include "ext.h"
#include "rv_menus.h"
#include "rv_sites.h"
#include "rv_ui.h"
#include "screen.h"
#include <stddef.h>

const struct rv_api *api;
rv_extension_handle self;

enum {
    KEY_IN_MUSIC = 1,
    KEY_IN_MAIN = 2,
};

static const struct rv_setting settings[] = {
    RV_SETTING_BOOL(KEY_IN_MUSIC, "Album Artists in Music", 1),
    RV_SETTING_BOOL(KEY_IN_MAIN, "Album Artists in Main Menu", 0),
};

static const struct rv_menu_entry entries[] = {
    RV_MENU_ENTRY(RV_MENU_MUSIC, RV_MUSIC_ARTISTS,
                  RV_ROW_ACTION("Album Artists", album_artists_open), .shown_by = KEY_IN_MUSIC),
    RV_MENU_ENTRY(RV_MENU_MAIN, RV_MAIN_ARTISTS,
                  RV_ROW_ACTION("Album Artists", album_artists_open), .shown_by = KEY_IN_MAIN,
                  .preview = RV_PREVIEW_MUSIC),
};

static const struct rv_hook hooks[] = {
    RV_HOOK_FILTER(RV_SITE_ITunesDB_ImportTrackDataset_call, album_artist_import_tracks),
    RV_HOOK_FILTER(RV_SITE_ITunesDB_SkipTrackMhodFile_call, album_artist_skip_mhod_file),
    RV_HOOK_FILTER(RV_SITE_ITunesDB_SkipTrackMhod_call, album_artist_skip_mhod_reader),
    RV_HOOK_FILTER(RV_SITE_TrackData_DestroyStorage_call, album_artist_destroy_tracks),
    RV_HOOK_FILTER(RV_SITE_MediaBrowser_BuildArtists_08106808_call, album_artists_build_hook),
    RV_HOOK_FILTER(RV_SITE_MediaBrowser_BuildArtists_08130e48_tail, album_artists_build_hook),
    RV_HOOK_FILTER(RV_SITE_MediaBrowser_BuildArtists_08133bac_call, album_artists_build_hook),
    RV_HOOK_FILTER(RV_SITE_MediaBrowser_ReadArtistName_entry, album_artists_read_name_hook),
    RV_HOOK_FILTER(RV_SITE_MediaBrowser_ReadArtistJumpLabel_entry, album_artists_read_letter_hook),
    RV_HOOK_FILTER(RV_SITE_MediaBrowser_ArtistFilterCompare_call,
                   album_artists_filter_compare_hook),
    RV_HOOK_POINTER(RV_SITE_AlbumGroup_literal, album_artists_album_group),
    RV_HOOK_POINTER(RV_SITE_AlbumGroup_Compilations_literal, album_artists_album_group),
    RV_HOOK_POINTER(RV_SITE_AlbumGroup_MergedAlbums_literal, album_artists_album_group),
    RV_HOOK_FILTER(RV_SITE_MediaBrowser_BuildGroupedValues_Albums_call,
                   album_artists_album_build_hook),
    RV_HOOK_FILTER(RV_SITE_MediaBrowser_BuildGroupedValues_Compilations_call,
                   album_artists_album_build_hook),
    RV_HOOK_FILTER(RV_SITE_MediaBrowser_BuildGroupedValues_MergedAlbums_call,
                   album_artists_album_build_hook),
    RV_HOOK_FILTER(RV_SITE_MediaBrowser_AlbumFilterCompare_call,
                   album_artists_album_filter_compare_hook),
    RV_HOOK_FILTER(RV_SITE_MediaBrowser_GetOrderMode_entry, album_artists_order_mode_hook),
    RV_HOOK_FILTER(RV_SITE_AlbumSubtitle_slot, album_artists_album_subtitle_hook),
    RV_HOOK_FILTER(RV_SITE_MediaListSelection_SelectArtworkSource_call,
                   album_artists_select_artwork_hook),
    RV_HOOK_FILTER(RV_SITE_AlbumArtworkProvider_Create_call, album_artists_create_artwork_hook),
    RV_HOOK_FILTER(RV_SITE_LibraryBrowser_Destroy_entry, album_artists_destroy_model_hook),
    RV_HOOK_FILTER_AT(RV_SITE_UI_LoadLayoutEvents_call, screen_load_layout_events, 0),
};

static void on_unload(void)
{
    album_artists_unload();
}

static const struct rv_descriptor extension = {
    .size = sizeof extension,
    RV_SETTINGS(settings),
    RV_ENTRIES(entries),
    RV_HOOKS(hooks),
    .unload = on_unload,
};

const struct rv_descriptor *rv_module_entry(const struct rv_api *core, rv_extension_handle handle)
{
    api = core;
    self = handle;
    return &extension;
}
