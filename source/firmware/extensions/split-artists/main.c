/* SPDX-License-Identifier: GPL-3.0-only */

/* Split Artists: splits multi-artist TPE1 strings in Music > Artists on ;,
 * feat./ft./with, and configurable delimiters (&, /, ,, x) while preserving
 * configured band names. */

#include "ext.h"
#include "rv_menus.h"
#include "rv_sites.h"
#include "rv_ui.h"
#include "split_artists.h"
#include <stddef.h>

const struct rv_api *api;
rv_extension_handle self;

static const struct rv_setting settings[] = {
    RV_SETTING_BOOL(KEY_SPLIT_SEMI, "Split on ;", 1),
    RV_SETTING_BOOL(KEY_SPLIT_FEAT, "Split on feat.", 1),
    RV_SETTING_BOOL(KEY_SPLIT_AMP, "Split on &", 1),
    RV_SETTING_BOOL(KEY_SPLIT_SLASH, "Split on /", 1),
    RV_SETTING_BOOL(KEY_SPLIT_COMMA, "Split on ,", 0),
    RV_SETTING_BOOL(KEY_SPLIT_X, "Split on x", 0),
};

static const char *const about_paragraphs[] = {
    "Splits artist names on configurable delimiters: ';', feature tags (feat., feat, ft., ft, "
    "featuring, with, including parenthesized forms), '&', '/', ',', and ' x '.",
    "Names like R&B and The xx stay intact, alongside built-in bands like AC/DC and Simon & "
    "Garfunkel.",
    "Add extra band names (one UTF-8 line each) to /Revision/Data/Extensions/split-artists/"
    "exceptions.txt.",
};

static const struct rv_row main_rows[] = {
    RV_ROW_SETTING("Split on ;", KEY_SPLIT_SEMI),
    RV_ROW_SETTING("Split on feat.", KEY_SPLIT_FEAT),
    RV_ROW_SETTING("Split on &", KEY_SPLIT_AMP),
    RV_ROW_SETTING("Split on /", KEY_SPLIT_SLASH),
    RV_ROW_SETTING("Split on ,", KEY_SPLIT_COMMA),
    RV_ROW_SETTING("Split on x", KEY_SPLIT_X),
    RV_ROW_PUSH("About", "about"),
};

static void on_settings_opened(const struct rv_context *ctx)
{
    (void)ctx;
    split_artists_reload_config(1);
}

static const struct rv_screen screens[] = {
    RV_SCREEN_LIST("split-artists", "Split Artists", main_rows, .opened = on_settings_opened,
                   .caption = "Multi-artist splitting",
                   .bitmap = RV_BITMAP("settings-split-artists")),
    RV_SCREEN_TEXT("about", "About", about_paragraphs),
};

static const struct rv_menu_entry entries[] = {
    RV_MENU_ENTRY(RV_MENU_SETTINGS, RV_SETTINGS_MUSIC_MENU,
                  RV_ROW_PUSH("Split Artists", "split-artists"),
                  .caption = "Multi-artist splitting",
                  .bitmap = RV_BITMAP("settings-split-artists")),
};

/* Bind after priority-0 album-artists hooks so Album Artists owns its cloned
 * browser while Split Artists handles Music > Artists and Main > Artists. */
static const struct rv_hook hooks[] = {
    RV_HOOK_FILTER_AT(RV_SITE_TrackData_DestroyStorage_call, split_artists_destroy_tracks_hook, 5),
    RV_HOOK_FILTER_AT(RV_SITE_LibraryBrowser_Destroy_entry, split_artists_destroy_model_hook, 5),
    RV_HOOK_FILTER_AT(RV_SITE_MediaBrowser_BuildArtists_08106808_call, split_artists_build_hook, 5),
    RV_HOOK_FILTER_AT(RV_SITE_MediaBrowser_BuildArtists_08130e48_tail, split_artists_build_hook, 5),
    RV_HOOK_FILTER_AT(RV_SITE_MediaBrowser_BuildArtists_08133bac_call, split_artists_build_hook, 5),
    RV_HOOK_FILTER_AT(RV_SITE_MediaBrowser_ReadArtistName_entry, split_artists_read_name_hook, 5),
    RV_HOOK_FILTER_AT(RV_SITE_MediaBrowser_ReadArtistJumpLabel_entry, split_artists_read_letter_hook,
                      5),
    RV_HOOK_FILTER_AT(RV_SITE_MediaBrowser_ArtistFilterCompare_call,
                      split_artists_filter_compare_hook, 5),
};

static void on_setting_changed(uint16_t key)
{
    int first_load = (key == RV_SETTING_KEY_ALL);
    split_artists_reload_config(first_load);
    split_artists_invalidate_all(first_load);
}

static void on_unload(void)
{
    split_artists_unload();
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
    api = core;
    self = handle;
    return &extension;
}
