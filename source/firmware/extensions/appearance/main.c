/* SPDX-License-Identifier: GPL-3.0-only */

/* Appearance: a Settings row after Brightness opening a menu of Theme, Dark
 * Mode, Accent Color and Menu Covers. A look is a theme file's pack or the
 * Classic dark art from the `classic` asset streamed into the resident
 * bitmaps, plus the colour roles the draw hooks map the stock screens to; the
 * core's canvases follow through ui_set_colors. The settings hold the theme id,
 * the appearance and the accent; whatever cannot be put on the screen is
 * written back as what is. */

#include "accent_picker.h"
#include "catalog.h"
#include "crc.h"
#include "ext.h"
#include "assets.h"
#include "flat_cover.h"
#include "look.h"
#include "lz.h"
#include "menu_covers.h"
#include "rv_api.h"
#include "rv_libc.h"
#include "rv_menus.h"
#include "rv_sites.h"
#include "rv_ui.h"
#include "selection_bar.h"
#include "services.h"
#include "style.h"
#include "theme_picker.h"
#include "tint.h"
#include "ui_effects.h"
#include <stddef.h>

const struct rv_api *api;
rv_extension_handle self;

#define AMBIENT_ART_SERVICE_MAGIC 0x414d4231u /* "AMB1" */

struct ambient_art_service {
    uint32_t magic;
    int (*get_coverflow)(void);
    void (*toggle_coverflow)(void);
    int (*get_now_playing)(void);
    void (*toggle_now_playing)(void);
    void (*set_hosted)(int hosted);
    const char *(*get_style_label)(void);
    void (*cycle_style)(void);
};

static const struct ambient_art_service *ambient_service(void)
{
    if (!api || !RV_HAS(api, extension_service) || !api->extension_service)
        return NULL;
    const struct ambient_art_service *svc =
        (const struct ambient_art_service *)api->extension_service("ambient-art");
    return (svc && svc->magic == AMBIENT_ART_SERVICE_MAGIC) ? svc : NULL;
}

static const char *const motion_names[] = {"Off", "Stretch", "Spring"};

static int glass_theme(void)
{
    return !strcmp(look_active()->id, "ios26-glass");
}

void appearance_sync_glass(void)
{
    const struct ambient_art_service *amb = ambient_service();
    if (amb && amb->set_hosted)
        amb->set_hosted(glass_theme() ? 2 : 1);
}

static const struct rv_setting settings[] = {
    RV_SETTING_CHOICE(KEY_MOTION, "Scroll motion", 0, motion_names),
    RV_SETTING_BOOL(KEY_SMOOTH, "Smooth edges", 1),
    RV_SETTING_BOOL(KEY_DARK, "Dark Mode", 0),
    RV_SETTING_CHOICE(KEY_ACCENT, "Accent Color", ACCENT_DEFAULT, accent_labels),
    RV_SETTING_CHOICE(KEY_MENU_COVERS, "Menu Covers", COVERS_THEME, menu_covers_labels),
    RV_SETTING_CHOICE(KEY_FLAT_COVER, "Flat Covers", FLAT_COVERS_THEME, flat_cover_labels),
    RV_SETTING_CHOICE(KEY_ROUNDED_UI, "Rounded & Glass", ROUNDED_THEME, rounded_ui_labels),
    RV_SETTING_CHOICE(KEY_SPLIT_SCREEN, "Split Screen", SPLIT_THEME, split_screen_labels),
    RV_SETTING_BOOL(KEY_AVAILABLE, "Appearance", 1),
};

static void setting_changed(uint16_t key)
{
    char id[RVT_ID_BYTES];
    if (look_busy())
        return;
    int dark = api->setting_int(self, KEY_DARK);
    unsigned accent = (unsigned)api->setting_int(self, KEY_ACCENT);
    const struct look *active = look_active();
    if (key == RV_SETTING_KEY_ALL || key == KEY_MOTION || key == KEY_SMOOTH)
        ui_effects_set_glass_options(api->setting_int(self, KEY_MOTION),
                                     api->setting_int(self, KEY_SMOOTH));
    switch (key) {
    case RV_SETTING_KEY_ALL: {
        /* At load, and after Reset All Settings emptied the store. */
        if (!api->setting_int(self, KEY_AVAILABLE) && !look_theming_off())
            api->setting_set_int(self, KEY_AVAILABLE, 1);
        menu_covers_set(api->setting_int(self, KEY_MENU_COVERS));
        flat_cover_set(api->setting_int(self, KEY_FLAT_COVER));
        ui_effects_set_rounded(api->setting_int(self, KEY_ROUNDED_UI));
        ui_effects_set_split(api->setting_int(self, KEY_SPLIT_SCREEN));
        {
            char font_val[48];
            memset(font_val, 0, sizeof font_val);
            api->setting_read(self, KEY_FONT, font_val, sizeof font_val - 1);
            ui_effects_set_font(font_val);
        }
        memset(id, 0, sizeof id);
        api->setting_read(self, KEY_THEME, id, sizeof id - 1);
        if (memcmp(id, active->id, RVT_ID_BYTES) || dark != active->dark || accent != active->accent)
            look_switch(id, dark, accent, PANE_THEME);
        else
            flat_cover_sync();
        const struct ambient_art_service *amb = ambient_service();
        if (amb && amb->set_hosted)
            amb->set_hosted(glass_theme() ? 2 : 1);
        break;
    }
    case KEY_DARK:
        /* The stored theme, not the active one: a theme whose file was
         * missing is tried again. */
        memset(id, 0, sizeof id);
        api->setting_read(self, KEY_THEME, id, sizeof id - 1);
        look_switch(id, dark, accent, PANE_DARK);
        break;
    case KEY_ACCENT:
        look_accent(accent);
        break;
    case KEY_MENU_COVERS:
        menu_covers_set(api->setting_int(self, KEY_MENU_COVERS));
        break;
    case KEY_FLAT_COVER:
        flat_cover_set(api->setting_int(self, KEY_FLAT_COVER));
        api->ui_redraw(self);
        break;
    case KEY_ROUNDED_UI:
        ui_effects_set_rounded(api->setting_int(self, KEY_ROUNDED_UI));
        selection_bar_apply();
        flat_cover_sync();
        api->ui_redraw(self);
        break;
    case KEY_SPLIT_SCREEN:
        ui_effects_set_split(api->setting_int(self, KEY_SPLIT_SCREEN));
        api->ui_redraw(self);
        break;
    default:
        break;
    }
    api->ui_refresh(self, "appearance");
}

static const char *theme_caption(const struct rv_context *ctx)
{
    (void)ctx;
    const struct look *active = look_active();
    const char *problem = look_problem(PANE_THEME);
    return problem ? problem : active->id[0] ? active->name : "Classic";
}

static const char *dark_caption(const struct rv_context *ctx)
{
    (void)ctx;
    const char *problem = look_problem(PANE_DARK), *note = look_appearance_note();
    if (problem)
        return problem;
    return note ? note : style_dark() ? "On" : "Off";
}

/* The row says Theme; the pane has room for the full phrase. */
static const char *accent_caption(const struct rv_context *ctx)
{
    (void)ctx;
    const char *problem = look_problem(PANE_ACCENT);
    if (problem)
        return problem;
    return style_accent() == ACCENT_DEFAULT ? "Theme Default" : accent_labels[style_accent()];
}

static const char *covers_caption(const struct rv_context *ctx)
{
    (void)ctx;
    int32_t c = api->setting_int(self, KEY_MENU_COVERS);
    if (c >= 0 && c < 3)
        return menu_covers_labels[c];
    return menu_covers_enabled() ? "On" : "Off";
}

static const char *flat_covers_caption(const struct rv_context *ctx)
{
    (void)ctx;
    int32_t c = api->setting_int(self, KEY_FLAT_COVER);
    if (c >= 0 && c < 3)
        return flat_cover_labels[c];
    return flat_cover_enabled() ? "On" : "Off";
}

static uint32_t appearance_rows(const struct rv_context *ctx)
{
    (void)ctx;
    const struct ambient_art_service *amb = ambient_service();
    return (amb ? (amb->get_style_label ? 11u : 10u) : 8u) + (glass_theme() ? 2u : 0u);
}

static const char *appearance_row(const struct rv_context *ctx, uint32_t index,
                                  const char **detail)
{
    const struct ambient_art_service *amb = ambient_service();
    if (glass_theme() && index >= 4) {
        if (index == 4) {
            unsigned mode = api->setting_int(self, KEY_MOTION);
            *detail = motion_names[mode < 3 ? mode : 0];
            return "Scroll motion";
        }
        if (index == 5) {
            *detail = api->setting_int(self, KEY_SMOOTH) ? "On" : "Off";
            return "Smooth edges";
        }
        index -= 2;
    }
    switch (index) {
    case 0:
        *detail = theme_caption(ctx);
        return "Theme";
    case 1:
        *detail = dark_caption(ctx);
        return "Dark Mode";
    case 2:
        *detail = style_accent() == ACCENT_DEFAULT ? "" : accent_caption(ctx);
        return "Accent Color";
    case 3:
        *detail = ui_effects_rounded_caption();
        return "Rounded & Glass";
    case 4:
        *detail = ui_effects_split_caption();
        return "Split Screen";
    case 5:
        *detail = ui_effects_font_caption();
        return "System Font";
    case 6:
        *detail = covers_caption(ctx);
        return "Menu Covers";
    case 7:
        *detail = flat_covers_caption(ctx);
        return "Flat Covers";
    case 8:
        *detail = (amb && amb->get_coverflow && amb->get_coverflow()) ? "On" : "Off";
        return "Cover Glow";
    case 9:
        *detail = (amb && amb->get_now_playing && amb->get_now_playing()) ? "On" : "Off";
        return "Art Glow";
    case 10:
        *detail = (amb && amb->get_style_label) ? amb->get_style_label() : "";
        return "Glow Style";
    default:
        *detail = "";
        return "";
    }
}

static int appearance_select(const struct rv_context *ctx, uint32_t index)
{
    (void)ctx;
    const struct ambient_art_service *amb = ambient_service();
    if (glass_theme() && index >= 4) {
        if (index < 6) {
            unsigned key = index == 4 ? KEY_MOTION : KEY_SMOOTH;
            api->setting_set_int(self, key, (api->setting_int(self, key) + 1) % (index == 4 ? 3 : 2));
            api->ui_redraw(self);
            return 0;
        }
        index -= 2;
    }
    switch (index) {
    case 0:
        api->ui_push(self, "theme", NULL);
        break;
    case 1:
        api->setting_set_int(self, KEY_DARK, !api->setting_int(self, KEY_DARK));
        break;
    case 2:
        api->ui_push(self, "accent", NULL);
        break;
    case 3:
        api->ui_push(self, "rounded-ui", NULL);
        break;
    case 4:
        api->ui_push(self, "split-screen", NULL);
        break;
    case 5:
        api->ui_push(self, "font", NULL);
        break;
    case 6:
        api->ui_push(self, "menu-covers", NULL);
        break;
    case 7:
        api->ui_push(self, "flat-covers", NULL);
        break;
    case 8:
        if (amb && amb->toggle_coverflow) {
            amb->toggle_coverflow();
            api->ui_refresh(self, "appearance");
        }
        break;
    case 9:
        if (amb && amb->toggle_now_playing) {
            amb->toggle_now_playing();
            api->ui_refresh(self, "appearance");
        }
        break;
    case 10:
        if (amb && amb->cycle_style) {
            amb->cycle_style();
            api->ui_refresh(self, "appearance");
        }
        break;
    default:
        break;
    }
    return 0;
}

static void appearance_opened(const struct rv_context *ctx)
{
    (void)ctx;
    const struct ambient_art_service *amb = ambient_service();
    if (amb && amb->set_hosted)
        amb->set_hosted(glass_theme() ? 2 : 1);
    api->ui_refresh(self, "appearance");
}

static const struct rv_screen screens[] = {
    RV_SCREEN_DYNAMIC_LIST("appearance", "Appearance", appearance_rows, appearance_row,
                           appearance_select, .opened = appearance_opened,
                           .caption = "Make it your own",
                           .bitmap = RV_BITMAP("settings-appearance")),
    RV_SCREEN_CHOICE("menu-covers", "Menu Covers", KEY_MENU_COVERS, menu_covers_labels,
                     .caption = "Show artwork in main and music menus",
                     .bitmap = RV_BITMAP("settings-covers")),
    RV_SCREEN_CHOICE("flat-covers", "Flat Covers", KEY_FLAT_COVER, flat_cover_labels,
                     .caption = "Face-on Now Playing cover without reflection",
                     .bitmap = RV_BITMAP("settings-covers")),
    RV_SCREEN_CHOICE("rounded-ui", "Rounded & Glass", KEY_ROUNDED_UI, rounded_ui_labels,
                     .caption = "Rounded pills, glass highlights, and rounded covers",
                     .bitmap = RV_BITMAP("settings-appearance")),
    RV_SCREEN_CHOICE("split-screen", "Split Screen", KEY_SPLIT_SCREEN, split_screen_labels,
                     .caption = "Off removes right preview pane like 5th gen iPod",
                     .bitmap = RV_BITMAP("settings-appearance")),
    FONT_PICKER_SCREEN,
    THEME_PICKER_SCREEN,
    ACCENT_PICKER_SCREEN,
};

static const struct rv_menu_entry entries[] = {
    RV_MENU_ENTRY(RV_MENU_SETTINGS, RV_SETTINGS_BRIGHTNESS, RV_ROW_PUSH("Appearance", "appearance"),
                  .caption = "Make it your own", .bitmap = RV_BITMAP("settings-appearance"),
                  .shown_by = KEY_AVAILABLE),
};

/* No arguments: disk mode has ended and the volume, firmware file included,
 * is readable again. */
static uint32_t disk_mode_exit(const void *next)
{
    look_volume_changed();
    return api->hook_next(next, 0, 0, 0, 0, 0, 0);
}

/* The hooks that answer in every look; the draw hooks are bound while one is on. */
static const struct rv_hook hooks[] = {
    RV_HOOK_FILTER(RV_SITE_MediaArtworkProvider_GetSlotArtwork_entry, menu_covers_query),
    RV_HOOK_FILTER(RV_SITE_DiskModeExit_PopToMainScreen_call, disk_mode_exit),
};

static void unload(void)
{
    const struct ambient_art_service *amb = ambient_service();
    if (amb && amb->set_hosted)
        amb->set_hosted(0);
    accent_picker_unload();
    ui_effects_unload();
    look_unload();
}

static const struct main_service service = {
    .state = &look_state,
    .crc32_update = crc32_update,
    .catalog_count = catalog_count,
    .catalog_fingerprint = catalog_fingerprint,
    .catalog_data = catalog_data,
    .catalog_size = catalog_size,
    .catalog_crc = catalog_crc,
    .catalog_file_offset = catalog_file_offset,
    .catalog_layout = catalog_layout,
    .style_set = style_set,
    .style_reset = style_reset,
    .style_set_dark = style_set_dark,
    .style_set_accent = style_set_accent,
    .tint_refresh = tint_refresh,
    .tint_accent_art = tint_accent_art,
    .lz_decode = lz_decode,
    .assets_reserve = assets_reserve,
    .assets_commit = assets_commit,
    .assets_drop = assets_drop,
};

static const struct rv_descriptor extension = {
    .size = sizeof extension,
    RV_HOOKS(hooks),
    RV_SETTINGS(settings),
    .unload = unload,
    .setting_changed = setting_changed,
    RV_SCREENS(screens),
    RV_ENTRIES(entries),
    .service = &service,
};

const struct rv_descriptor *rv_module_entry(const struct rv_api *core, rv_extension_handle handle)
{
    api = core;
    self = handle;
    return &extension;
}
