/* SPDX-License-Identifier: GPL-3.0-only */

/* Ambient Art: dynamic album-art ambient glow behind Cover Flow and around
 * Now Playing artwork in both Light Mode and Dark Mode.
 *
 * When Appearance (appearance.rvx) is loaded, the Cover Flow Glow and Now
 * Playing Glow toggles appear directly inside Settings > Display & Theme >
 * Appearance via the extension_service("ambient-art") interface. If Appearance
 * is disabled, a standalone Ambient Art menu appears under Display & Theme. */

#include "ambient.h"
#include "osos-2.0.5.h"
#include "rv_api.h"
#include "rv_libc.h"
#include "rv_menus.h"
#include "rv_sites.h"
#include "rv_ui.h"
#include <stddef.h>
#include <stdint.h>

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

enum {
    KEY_COVERFLOW = 1,
    KEY_NOW_PLAYING = 2,
    KEY_STANDALONE = 3,
    KEY_STYLE = 4,
};

static const char *const style_labels[3] = {"Halo", "Full Screen", "Full + Frosted"};

static const struct rv_api *api;
static rv_extension_handle self;

static uint8_t cf_enabled;
static uint8_t np_enabled;
static uint8_t glow_style;
static uint8_t glass_controls;
static uint8_t cf_bound;
static uint8_t np_bound;
static void *drawing_view;

static struct ambient_state cf_state;
static struct ambient_state np_state;

static int coverflow_bg_paint(uint16_t *fb, const uint16_t *center_pixels, uint32_t tex_w,
                              uint32_t tex_h, uint16_t base_bg565, int light_mode)
{
    (void)light_mode;
    if (!cf_enabled || !fb)
        return 0;
    ambient_paint_coverflow_ex(&cf_state, fb, center_pixels, tex_w, tex_h, base_bg565, glow_style);
    return 1;
}

static uint32_t on_album_art_draw(uint32_t view, uint32_t arg, uint32_t clip, const void *next)
{
    drawing_view = (void *)(uintptr_t)view;
    uint32_t result = api->hook_next(next, view, arg, clip, 0, 0, 0);
    drawing_view = NULL;
    return result;
}

RV_ARM static uint32_t np_layout_id(const char *label)
{
    uint32_t name[CppString_bytes / 4];
    CppString_Init(name, label);
    uint32_t id = ResourceName_GetId(name);
    CppString_Destroy(name);
    return id;
}

RV_ARM static int control_panel(void)
{
    static uint32_t rating_id, shuffle_id;
    void *nav = Navigator_Get();
    void *top = nav ? RV_FIELD(nav, Navigator_top_controller, void *) : NULL;
    if (!top || RV_FIELD(top, 0, const void *) != (const void *)NowPlayingController_vtable)
        return 0;
    uint32_t layout = RV_FIELD(top, NowPlayingController_layout, uint32_t);
    if (!glass_controls)
        return layout == RES_NowPlaying_Screen_Progress;
    if (layout == RES_NowPlaying_Screen_Volume)
        return 3;
    if (!shuffle_id)
        shuffle_id = np_layout_id("NowPlaying_Screen_Shuffle");
    if (layout == shuffle_id)
        return 0;
    if (!rating_id)
        rating_id = np_layout_id("NowPlaying_Screen_Rating");
    if (layout == rating_id)
        return 4;
    return 2;
}

static uint32_t on_album_art_render(uint32_t renderer, const void *next)
{
    if (np_enabled && drawing_view) {
        const uint8_t *image = GLAlbumArtView_GetImage(drawing_view);
        void *buffer = NULL;
        if (image)
            GameGraphics_GetCurrentPixelBuffer(&buffer);
        if (image && buffer && RV_FIELD(image, Bitmap_format, uint16_t) == BMapFormat_RGB565) {
            const int32_t *bounds = (const int32_t *)(image + Bitmap_bounds);
            int32_t h = bounds[2] - bounds[0];
            int32_t w = bounds[3] - bounds[1];
            uint32_t stride_bytes = RV_FIELD(image, Bitmap_stride, uint32_t);
            const uint16_t *pixels = RV_FIELD(image, Bitmap_pixels, const uint16_t *);
            if (pixels && w >= 8 && h >= 8 && (stride_bytes & 1u) == 0 &&
                stride_bytes >= (uint32_t)w * 2u) {
                uint16_t *fb = (uint16_t *)buffer;
                /* Corner pixel already holds the exact glClear RGB565 colour
                 * for Light Mode, Dark Mode, or any active .rvt theme. */
                uint16_t base_bg565 = fb[AMBIENT_FB_W - 1u];
                ambient_paint_now_playing_ex(&np_state, fb, pixels, (uint32_t)w, (uint32_t)h,
                                             stride_bytes >> 1, base_bg565, glow_style);
                /* Glass controls belong to the theme even with Halo or Full Screen. */
                int panel = (glass_controls || glow_style == AMBIENT_STYLE_FROSTED)
                                ? control_panel() : 0;
                if (panel) {
                    /* Classic draws its reflection across the left end of the track.
                     * Composite after the cover but before the native controls. */
                    uint32_t result = api->hook_next(next, renderer, 0, 0, 0, 0, 0);
                    void *current = NULL;
                    GameGraphics_GetCurrentPixelBuffer(&current);
                    if (current == buffer) {
                        if (panel == 1)
                            ambient_progress_glass(fb, base_bg565);
                        else
                            ambient_controls_glass(fb, base_bg565, panel);
                    }
                    return result;
                }
            }
        }
    }
    return api->hook_next(next, renderer, 0, 0, 0, 0, 0);
}

/* Priority -10 ensures our ambient halo runs BEFORE both appearance.rvx's
 * flat cover copy (priority 0) and Apple's ArtworkRenderer_Draw so the album
 * art draws cleanly on top of the glow. */
static const struct rv_hook np_hooks[2] = {
    {.site = RV_SITE_GLAlbumArtView_Draw_slot,
     .handler = on_album_art_draw,
     .priority = -10,
     .mode = RV_HOOK_MODE_FILTER},
    {.site = RV_SITE_AlbumArt_RendererDraw_call,
     .handler = on_album_art_render,
     .priority = -10,
     .mode = RV_HOOK_MODE_FILTER},
};

static void sync_coverflow_binding(void)
{
    if (!api || !RV_HAS(api, coverflow_set_bg_painter) || !api->coverflow_set_bg_painter)
        return;
    if (cf_enabled && !cf_bound) {
        if (api->coverflow_set_bg_painter(self, coverflow_bg_paint) == RV_OK)
            cf_bound = 1;
    } else if (!cf_enabled && cf_bound) {
        api->coverflow_set_bg_painter(self, NULL);
        cf_bound = 0;
        ambient_reset_state(&cf_state);
    }
}

static void sync_now_playing_binding(void)
{
    if (np_enabled && !np_bound) {
        if (api->hook_bind(self, &np_hooks[0]) == RV_OK) {
            if (api->hook_bind(self, &np_hooks[1]) == RV_OK) {
                np_bound = 1;
            } else {
                api->hook_unbind(self, &np_hooks[0]);
            }
        }
    } else if (!np_enabled && np_bound) {
        api->hook_unbind(self, &np_hooks[1]);
        api->hook_unbind(self, &np_hooks[0]);
        np_bound = 0;
        drawing_view = NULL;
        ambient_reset_state(&np_state);
    }
}

static int svc_get_coverflow(void)
{
    return cf_enabled != 0;
}

static void svc_toggle_coverflow(void)
{
    api->setting_set_int(self, KEY_COVERFLOW, !cf_enabled);
}

static int svc_get_now_playing(void)
{
    return np_enabled != 0;
}

static void svc_toggle_now_playing(void)
{
    api->setting_set_int(self, KEY_NOW_PLAYING, !np_enabled);
}

static void svc_set_hosted(int hosted)
{
    glass_controls = hosted == 2;
    int want_standalone = hosted ? 0 : 1;
    if (api->setting_int(self, KEY_STANDALONE) != want_standalone)
        api->setting_set_int(self, KEY_STANDALONE, want_standalone);
}

static const char *svc_get_style_label(void)
{
    return style_labels[glow_style < 3u ? glow_style : 0u];
}

static void svc_cycle_style(void)
{
    uint32_t next = (glow_style + 1u) % 3u;
    api->setting_set_int(self, KEY_STYLE, (int32_t)next);
}

static const struct ambient_art_service service = {
    .magic = AMBIENT_ART_SERVICE_MAGIC,
    .get_coverflow = svc_get_coverflow,
    .toggle_coverflow = svc_toggle_coverflow,
    .get_now_playing = svc_get_now_playing,
    .toggle_now_playing = svc_toggle_now_playing,
    .set_hosted = svc_set_hosted,
    .get_style_label = svc_get_style_label,
    .cycle_style = svc_cycle_style,
};

static const struct rv_setting settings[] = {
    RV_SETTING_BOOL(KEY_COVERFLOW, "Cover Flow Glow", 1),
    RV_SETTING_BOOL(KEY_NOW_PLAYING, "Now Playing Glow", 1),
    RV_SETTING_CHOICE(KEY_STYLE, "Glow Style", AMBIENT_STYLE_FROSTED, style_labels),
    RV_SETTING_BOOL(KEY_STANDALONE, "Ambient Art", 1),
};

static void setting_changed(uint16_t key)
{
    if (key == RV_SETTING_KEY_ALL || key == KEY_COVERFLOW) {
        cf_enabled = api->setting_int(self, KEY_COVERFLOW) != 0;
        sync_coverflow_binding();
    }
    if (key == RV_SETTING_KEY_ALL || key == KEY_NOW_PLAYING) {
        np_enabled = api->setting_int(self, KEY_NOW_PLAYING) != 0;
        sync_now_playing_binding();
    }
    if (key == RV_SETTING_KEY_ALL || key == KEY_STYLE) {
        int32_t s = api->setting_int(self, KEY_STYLE);
        glow_style = (s >= 0 && s < 3) ? (uint8_t)s : AMBIENT_STYLE_FROSTED;
    }
    if (key == RV_SETTING_KEY_ALL && RV_HAS(api, extension_service) && api->extension_service) {
        /* Appearance can load before this module. The first field of
         * main_service points to look_state.active.id. Read it once at
         * startup, then follow set_hosted notifications on theme changes. */
        const void *service = api->extension_service("appearance");
        const char *id = NULL;
        if (service)
            memcpy(&id, service, sizeof id);
        svc_set_hosted(id && !strcmp(id, "ios26-glass") ? 2 : service != NULL);
    }
    if (key == KEY_COVERFLOW || key == KEY_NOW_PLAYING || key == KEY_STYLE)
        api->ui_redraw(self);
}

static const struct rv_row standalone_rows[] = {
    RV_ROW_SETTING("Cover Flow Glow", KEY_COVERFLOW),
    RV_ROW_SETTING("Now Playing Glow", KEY_NOW_PLAYING),
    RV_ROW_SETTING("Glow Style", KEY_STYLE),
};

static const struct rv_screen screens[] = {
    RV_SCREEN_LIST("ambient", "Ambient Art", standalone_rows,
                   .caption = "Album art background glow",
                   .bitmap = RV_BITMAP("settings-ambient-art")),
};

static const struct rv_menu_entry entries[] = {
    RV_MENU_ENTRY(RV_MENU_SETTINGS, RV_SETTINGS_BRIGHTNESS,
                  RV_ROW_PUSH("Ambient Art", "ambient"),
                  .caption = "Album art background glow",
                  .bitmap = RV_BITMAP("settings-ambient-art"), .shown_by = KEY_STANDALONE),
};

static void unload(void)
{
    cf_enabled = 0;
    np_enabled = 0;
    sync_coverflow_binding();
    sync_now_playing_binding();
}

static const struct rv_descriptor extension = {
    .size = sizeof extension,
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
    ambient_init_tables();
    return &extension;
}
