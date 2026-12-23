/* SPDX-License-Identifier: GPL-3.0-only */
/* RevisionOS Folder Sync extension entry point, hooks, and Settings screen. */

#include "foldersync.h"
#include "dither565.h"
#include "rv_libc.h"
#include "rv_ui.h"

const struct rv_api *fs_api;
static rv_extension_handle fs_self;

struct fs_stats fs_stats = {
    .sync_rc = 1,
    .summary = "Restart or sync USB",
};

static const struct rv_hook hooks[] = {
    /* On-device iTunesDB sync before Apple loads the music database. */
    RV_HOOK_FILTER(RV_SITE_MediaBrowser_LoadDatabases_boot_call, fs_hook_libload_boot),
    RV_HOOK_FILTER(RV_SITE_MusicLoadingTask_LoadDatabases_call, fs_hook_libload_task),

    /* Tolerate missing /iPod_Control/Artwork/ArtworkDB so synthetic covers work. */
    RV_HOOK_WORD(RV_SITE_ArtworkLoad_DirStatBranch_word, 0xe1a00000u),
    RV_HOOK_WORD(RV_SITE_ArtworkLoad_DbStatBranch_word, 0xe1a00000u),
    RV_HOOK_WORD(RV_SITE_ArtworkLoad_NotFoundBranch_word, 0x0a000000u),

    /* 255-byte FLPT heap track locations and UTF-16->UTF-8 length fix. */
    RV_HOOK_FILTER(RV_SITE_TrackLocation_SetFromDb_entry, fs_hook_loc_db),
    RV_HOOK_FILTER(RV_SITE_TrackLocation_SetFromPath_entry, fs_hook_loc_set),
    RV_HOOK_FILTER(RV_SITE_TrackLocation_ToPath_entry, fs_hook_loc_path),

    /* FAT32 LFN non-ASCII sector-straddle fix. */
    RV_HOOK_FILTER(RV_SITE_FAT_LfnBatch_entry, fs_hook_lfn_batch),

    /* Lazy album art synthesis and virtual RGB565 stream serving. */
    RV_HOOK_FILTER(RV_SITE_ArtworkDatabase_FindById_entry, fs_hook_img_by_id),
    RV_HOOK_FILTER(RV_SITE_FindImageForTrack_entry, fs_hook_find_image),
    RV_HOOK_FILTER(RV_SITE_ArtworkThumb_Load_entry, fs_hook_thumb_load),
    RV_HOOK_FILTER(RV_SITE_Artwork_GetThumbLocation_entry, fs_hook_gtl),
    RV_HOOK_FILTER(RV_SITE_File_SeekLegacyHandle64_entry, fs_hook_seek),
    RV_HOOK_FILTER(RV_SITE_FileHandle_Read_entry, fs_hook_read),
    RV_HOOK_FILTER(RV_SITE_BitmapView_Blit_call, fs_hook_bitmap_blit),
};

static const struct rv_setting settings[] = {
    RV_SETTING_BOOL(FS_KEY_DITHER, "Blue-Noise Dither", 1),
};

static char row_buf[80];

static const char *status_caption(const struct rv_context *ctx)
{
    (void)ctx;
    return fs_stats.summary;
}

static const char *status_text(const struct rv_context *ctx)
{
    (void)ctx;
    rv_format(row_buf, sizeof row_buf, "Status: %s", fs_stats.summary);
    return row_buf;
}

static const char *tracks_text(const struct rv_context *ctx)
{
    (void)ctx;
    rv_format(row_buf, sizeof row_buf, "Tracks: %d synced / %d total",
              fs_stats.sync_last.flacs, fs_stats.sync_last.tracks);
    return row_buf;
}

static const char *albums_text(const struct rv_context *ctx)
{
    (void)ctx;
    rv_format(row_buf, sizeof row_buf, "Albums: %d (%d cached)",
              fs_stats.albums, fs_stats.art_made + fs_stats.art_kept);
    return row_buf;
}

static const char *playlists_text(const struct rv_context *ctx)
{
    (void)ctx;
    rv_format(row_buf, sizeof row_buf, "Playlists: %d",
              fs_stats.sync_last.playlists);
    return row_buf;
}

static const char *last_load_text(const struct rv_context *ctx)
{
    (void)ctx;
    if (fs_stats.last_load_kind == FS_LOAD_NONE)
        return "Last load: Not run";
    rv_format(row_buf, sizeof row_buf, "Last load: %s (%lu ms)",
              fs_load_kind_label(fs_stats.last_load_kind),
              (unsigned long)(fs_stats.last_sync_ms + fs_stats.last_art_ms +
                              fs_stats.last_db_ms));
    return row_buf;
}

static const char *load_timing_text(const struct rv_context *ctx)
{
    (void)ctx;
    if (fs_stats.last_load_kind == FS_LOAD_NONE)
        return "Timing: Not run";
    rv_format(row_buf, sizeof row_buf, "Sync %lu / Art %lu / DB %lu ms",
              (unsigned long)fs_stats.last_sync_ms,
              (unsigned long)fs_stats.last_art_ms,
              (unsigned long)fs_stats.last_db_ms);
    return row_buf;
}

static const struct rv_row settings_rows[] = {
    RV_ROW_INFO("Status", status_text),
    RV_ROW_INFO("Tracks", tracks_text),
    RV_ROW_INFO("Albums", albums_text),
    RV_ROW_INFO("Playlists", playlists_text),
    RV_ROW_INFO("Last load", last_load_text),
    RV_ROW_INFO("Timing", load_timing_text),
    RV_ROW_SETTING("Blue-Noise Dither", FS_KEY_DITHER),
};

static const struct rv_screen screens[] = {
    RV_SCREEN_LIST("settings", "Folder Sync", settings_rows, .layout = RV_LAYOUT_FULL),
};

static const struct rv_menu_entry entries[] = {
    RV_MENU_ENTRY(RV_MENU_SETTINGS, RV_SETTINGS_LEGAL,
                  RV_ROW_PUSH("Folder Sync", "settings"), .caption_text = status_caption,
                  .bitmap = RV_BITMAP("settings-foldersync")),
};

static void on_setting_changed(uint16_t key)
{
    if (key == FS_KEY_DITHER || key == RV_SETTING_KEY_ALL)
        dither565 = fs_api->setting_int(fs_self, FS_KEY_DITHER) ? 1u : 0u;
}

static void on_unload(void)
{
    fs_art_unload();
    fs_artdb_unload();
    fs_sync_unload();
}

static const struct rv_descriptor extension = {
    .size = sizeof extension,
    RV_HOOKS(hooks),
    RV_SETTINGS(settings),
    RV_SCREENS(screens),
    RV_ENTRIES(entries),
    .setting_changed = on_setting_changed,
    .unload = on_unload,
};

const struct rv_descriptor *rv_module_entry(const struct rv_api *core, rv_extension_handle handle)
{
    fs_api = core;
    fs_self = handle;
    dither565 = core->setting_int(handle, FS_KEY_DITHER) ? 1u : 0u;
    /* Load any existing covers.db immediately so artwork is available even if
     * enabled mid-session before the next library load. */
    fs_artdb_load();
    return &extension;
}
