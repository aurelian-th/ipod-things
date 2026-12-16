/* SPDX-License-Identifier: GPL-3.0-only */

/* Cover Grid: a row in Music and on the main menu that opens the grid on
 * Cover Flow's library query, music-only album groups sorted by artist. */

#include "geometry.h"
#include "shared.h"
#include "osos-2.0.5.h"
#include "rv_api.h"
#include "rv_menus.h"
#include "rv_ui.h"
#include <stddef.h>

static const struct rv_api *api;
static rv_extension_handle self;

/* The grid reopens on the last album while it exists; the screen module
 * unloads after the grid closes, so the selection lives here. */
static struct grid_link link;

static void release(void)
{
    if (link.reference)
        LibraryModelRef_Release(&link.reference);
    link.reference = NULL;
}

static void open_grid(const struct rv_context *ctx)
{
    void *menu = ctx->controller;
    /* Cover Flow's handler raises the artwork preview first; the query returns
     * the album count, 0 for a library without music. */
    RV_FIELD(menu, MainMediaMenu_preview_kind, uint8_t) = 1;
    if (!MusicMenu_ConfigureLibraryBrowser(menu, MediaKind_Music, 0, 1, LibraryGrouping_Albums,
                                           LibrarySort_Artist, 0))
        return;
    release();
    void *model = LibraryBrowser_Create(0);
    if (!model)
        return;
    LibraryModelRef_Init(&link.reference, model, 0);
    if (link.selected >= grid_album_count(model))
        link.selected = link.top = 0;
    link.scale = api->setting_int(self, KEY_SCALE);
    struct grid_layout layout = grid_layout_for(link.scale);
    link.top = grid_top_row_for(&layout, link.top, link.selected);
    if (api->ui_push(self, "grid", &link) != RV_OK)
        release();
}

static const char *const scale_labels[GRID_SCALE_COUNT] = {
    "Large (3x2)",
    "Medium (4x3)",
    "Small (5x4)",
};

static const struct rv_screen screens[] = {
    RV_SCREEN_CHOICE("grid-size", "Cover Grid Size", KEY_SCALE, scale_labels,
                     .caption = "Album grid density",
                     .bitmap = RV_BITMAP("settings-cover-grid")),
};

static const struct rv_menu_entry entries[] = {
    RV_MENU_ENTRY(RV_MENU_MUSIC, RV_MUSIC_COVER_FLOW, RV_ROW_ACTION("Cover Grid", open_grid),
                  .shown_by = KEY_IN_MUSIC),
    RV_MENU_ENTRY(RV_MENU_MAIN, RV_MAIN_COVER_FLOW, RV_ROW_ACTION("Cover Grid", open_grid),
                  .shown_by = KEY_IN_MAIN, .preview = RV_PREVIEW_MUSIC),
    RV_MENU_ENTRY(RV_MENU_SETTINGS, RV_SETTINGS_BACKLIGHT,
                  RV_ROW_PUSH("Cover Grid Size", "grid-size"),
                  .caption = "Album grid density",
                  .bitmap = RV_BITMAP("settings-cover-grid")),
};

static const struct rv_setting settings[] = {
    RV_SETTING_BOOL(KEY_IN_MUSIC, "Cover Grid in Music", 1),
    RV_SETTING_BOOL(KEY_IN_MAIN, "Cover Grid in Main Menu", 0),
    RV_SETTING_CHOICE(KEY_SCALE, "Cover Grid Size", GRID_SCALE_MEDIUM, scale_labels),
};

static const struct rv_descriptor extension = {
    .size = sizeof extension,
    .unload = release,
    RV_SETTINGS(settings),
    RV_SCREENS(screens),
    RV_ENTRIES(entries),
};

const struct rv_descriptor *rv_module_entry(const struct rv_api *core, rv_extension_handle handle)
{
    api = core;
    self = handle;
    return &extension;
}
