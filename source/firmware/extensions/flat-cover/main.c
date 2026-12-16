/* SPDX-License-Identifier: GPL-3.0-only */

/* Flat Album Cover: renders Now Playing album artwork face-on and unscaled
 * without 3D perspective tilt, edge lines, or reflection, controlled by an
 * On/Off toggle under Settings > Display & Theme.
 *
 * Hooks bind at priority 5 so ambient-art.rvx (priority -10) paints its
 * radial ambient glow onto the GL backbuffer first before the flat cover is
 * copied on top. */

#include "osos-2.0.5.h"
#include "rv_api.h"
#include "rv_menus.h"
#include "rv_sites.h"
#include "rv_ui.h"
#include <stddef.h>
#include <stdint.h>

enum {
    KEY_ENABLED = 1,
    TARGET_WIDTH = 320,
    ART_SIZE = 128,
    ART_STRIDE = ART_SIZE * 2,
    FLAT_X = 18,
    FLAT_Y = 38,
};

static const struct rv_api *api;
static rv_extension_handle self;
static uint8_t enabled;
static uint8_t bound;
static void *drawing_view;

#define FLAT_COVER_SERVICE_MAGIC 0x464c4331u /* "FLC1" */

struct flat_cover_service {
    uint32_t magic;
    int (*is_enabled)(void);
};

static int svc_is_enabled(void)
{
    return enabled ? 1 : 0;
}

static const struct flat_cover_service service = {
    .magic = FLAT_COVER_SERVICE_MAGIC,
    .is_enabled = svc_is_enabled,
};

static int copyable_cover(const uint8_t *image)
{
    const int32_t *bounds = (const int32_t *)(image + Bitmap_bounds);
    return RV_FIELD(image, Bitmap_format, uint16_t) == BMapFormat_RGB565 &&
           RV_FIELD(image, Bitmap_stride, uint32_t) == ART_STRIDE &&
           bounds[2] - bounds[0] == ART_SIZE && bounds[3] - bounds[1] == ART_SIZE;
}

static uint32_t on_album_art_draw(uint32_t view, uint32_t argument, uint32_t clip, const void *next)
{
    drawing_view = (void *)(uintptr_t)view;
    uint32_t result = api->hook_next(next, view, argument, clip, 0, 0, 0);
    drawing_view = NULL;
    return result;
}

static uint32_t on_album_art_render(uint32_t renderer, const void *next)
{
    if (!enabled || !drawing_view)
        return api->hook_next(next, renderer, 0, 0, 0, 0, 0);

    const uint8_t *image = GLAlbumArtView_GetImage(drawing_view);
    void *buffer = NULL;
    if (image)
        GameGraphics_GetCurrentPixelBuffer(&buffer);
    if (!image || !buffer || !copyable_cover(image))
        return api->hook_next(next, renderer, 0, 0, 0, 0, 0);

    const uint16_t *pixels = RV_FIELD(image, Bitmap_pixels, const uint16_t *);
    if (!pixels)
        return api->hook_next(next, renderer, 0, 0, 0, 0, 0);

    uint16_t *target = (uint16_t *)buffer + FLAT_Y * TARGET_WIDTH + FLAT_X;
    for (int row = 0; row < ART_SIZE; row++, target += TARGET_WIDTH)
        for (int col = 0; col < ART_SIZE; col++)
            target[col] = *pixels++;
    return 0;
}

static uint32_t on_album_art_edge_lines(uint32_t buffer, const void *next)
{
    return enabled ? 0 : api->hook_next(next, buffer, 0, 0, 0, 0, 0);
}

static const struct rv_hook art_hooks[3] = {
    {.site = RV_SITE_GLAlbumArtView_Draw_slot,
     .handler = on_album_art_draw,
     .priority = 5,
     .mode = RV_HOOK_MODE_FILTER},
    {.site = RV_SITE_AlbumArt_RendererDraw_call,
     .handler = on_album_art_render,
     .priority = 5,
     .mode = RV_HOOK_MODE_FILTER},
    {.site = RV_SITE_AlbumArt_EdgeLines_call,
     .handler = on_album_art_edge_lines,
     .priority = 5,
     .mode = RV_HOOK_MODE_FILTER},
};

static void sync_hooks(void)
{
    if (enabled && !bound) {
        unsigned n = 0;
        while (n < 3u && api->hook_bind(self, &art_hooks[n]) == RV_OK)
            n++;
        if (n == 3u) {
            bound = 1;
        } else {
            while (n--)
                api->hook_unbind(self, &art_hooks[n]);
        }
    } else if (!enabled && bound) {
        for (int i = 2; i >= 0; i--)
            api->hook_unbind(self, &art_hooks[i]);
        bound = 0;
        drawing_view = NULL;
    }
}

static const struct rv_setting settings[] = {
    RV_SETTING_BOOL(KEY_ENABLED, "Flat Album Cover", 1),
};

static void setting_changed(uint16_t key)
{
    if (key == RV_SETTING_KEY_ALL || key == KEY_ENABLED) {
        enabled = api->setting_int(self, KEY_ENABLED) != 0;
        sync_hooks();
        if (key == KEY_ENABLED)
            api->ui_redraw(self);
    }
}

static const struct rv_menu_entry entries[] = {
    RV_MENU_ENTRY(RV_MENU_SETTINGS, RV_SETTINGS_BACKLIGHT,
                  RV_ROW_SETTING("Flat Album Cover", KEY_ENABLED),
                  .caption = "Flat cover without reflection",
                  .bitmap = RV_BITMAP("settings-flat-cover")),
};

static void unload(void)
{
    enabled = 0;
    sync_hooks();
}

static const struct rv_descriptor extension = {
    .size = sizeof extension,
    RV_SETTINGS(settings),
    .unload = unload,
    .setting_changed = setting_changed,
    RV_ENTRIES(entries),
    .service = &service,
};

const struct rv_descriptor *rv_module_entry(const struct rv_api *core, rv_extension_handle handle)
{
    api = core;
    self = handle;
    return &extension;
}
