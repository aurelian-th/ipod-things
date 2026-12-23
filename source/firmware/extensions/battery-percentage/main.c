/* SPDX-License-Identifier: GPL-3.0-only */

/* Battery Percentage status bar extension.
 *
 * Adds Settings > Display & Theme > Battery Percentage with four modes:
 *   0: Off              (stock battery icon, zero draw overhead)
 *   1: Near Battery     ("73%" to the left of the battery icon, shifting Play/Lock icons left)
 *   2: Inside Battery   (crisp outlined digits inside the 26x13 icon; shifts near battery when charging)
 *   3: Only Percentage  (hides battery icon, renders "73%" + charging bolt in its place)
 *
 * Battery charge is read via Apple's Battery_ReadRawAdc (0x082b33c0) and mapped
 * through Battery_AdcTable (0x089d34da), cached for 5 seconds so UI draws never
 * stall on PMU I2C transactions. */

#include <stddef.h>
#include <stdint.h>

#include "battery_pct.h"
#include "osos-2.0.5.h"
#include "rv_api.h"
#include "rv_menus.h"
#include "rv_sites.h"
#include "rv_ui.h"

#define POLL_INTERVAL_US 5000000u
#define KEY_MODE 1

static const struct rv_api *api;
static rv_extension_handle self;
static int32_t current_mode = BAT_MODE_NEAR;
static uint8_t pct_cached = 100;
static uint32_t last_poll_us;
static uint8_t poll_valid;

static void refresh_battery_cache(uint32_t now)
{
    if (poll_valid && (now - last_poll_us) < POLL_INTERVAL_US)
        return;

    uint32_t raw = 0;
    if (Battery_ReadRawAdc(&raw) == 0 && raw <= 1023u) {
        uint32_t pct = battery_adc_to_percent(raw, Battery_AdcTable);
        int chg = Battery_GetChargingState();
        if (chg == 3 && pct >= 98u)
            pct = 100u;
        pct_cached = (uint8_t)pct;
    }
    last_poll_us = now;
    poll_valid = 1;
}

static int context_to_surface(uint32_t context, struct bp_surface *out, int32_t *ox, int32_t *oy)
{
    if (!context)
        return 0;
    const void *bmp = RV_FIELD(context, GraphicsContext_bitmap, const void *);
    if (!bmp)
        return 0;
    uint8_t *pixels = RV_FIELD(bmp, Bitmap_pixels, uint8_t *);
    int32_t stride = RV_FIELD(bmp, Bitmap_stride, int32_t);
    uint16_t fmt = RV_FIELD(bmp, Bitmap_format, uint16_t);
    uint16_t base_fmt = fmt & (uint16_t)~BMapFormat_ByteSwapped;
    int32_t bpp = (base_fmt == BMapFormat_RGB565) ? 2 :
                  (base_fmt == BMapFormat_BGRA8888) ? 4 : 0;
    const int32_t *bounds =
        (const int32_t *)((const uint8_t *)bmp + Bitmap_pixels + Surface_bounds);
    int32_t w = bounds[3];
    int32_t h = bounds[2];
    int32_t bx_off = bounds[1];
    int32_t by_off = bounds[0];
    if (w <= 0 || h <= 0) {
        bounds = (const int32_t *)((const uint8_t *)bmp + Bitmap_bounds);
        w = bounds[3] - bounds[1];
        h = bounds[2] - bounds[0];
        bx_off = 0;
        by_off = 0;
    }
    if (!pixels || stride <= 0 || bpp == 0 || w <= 0 || h <= 0)
        return 0;

    out->pixels = pixels;
    out->stride = stride;
    out->width = w;
    out->height = h;
    out->bpp = bpp;
    out->byte_swapped = (fmt & BMapFormat_ByteSwapped) != 0;
    *ox = RV_FIELD(context, GraphicsContext_origin_x, int32_t) + bx_off;
    *oy = RV_FIELD(context, GraphicsContext_origin_y, int32_t) + by_off;
    return 1;
}

static void choose_text_color(const struct bp_surface *s, int32_t sample_x, int32_t y_mid,
                              uint8_t *r, uint8_t *g, uint8_t *b)
{
    uint32_t luma = bp_pixel_luma(s, sample_x, y_mid);
    if (luma >= 128u) {
        *r = 0x14u;
        *g = 0x14u;
        *b = 0x14u;
    } else {
        *r = 0xf2u;
        *g = 0xf2u;
        *b = 0xf2u;
    }
}

static int32_t last_near_clear_w;
static int32_t last_only_clear_x0;

/* Tracks original View_bounds.{left,right} of live status-bar siblings so
 * Near Battery mode can shift PlayStatus/Lock left and trim Title Text cleanly,
 * then restore exact stock bounds in every other mode without touching stale
 * pointers (entries are matched only against live bar->child_items pointers). */
#define SIBLING_TRACK_MAX 24
struct sibling_track {
    void *view;
    int32_t orig_left;
    int32_t orig_right;
    int32_t applied_left;
    int32_t applied_right;
    uint8_t active;
};
static struct sibling_track tracked_siblings[SIBLING_TRACK_MAX];
static uint8_t tracked_next;
static uint8_t any_sibling_shifted;

/* Cached resident BMap addresses for status-bar battery icons so each blit
 * knows immediately whether Apple is drawing a charging/plug icon or a normal
 * level icon (zero lag on plug/unplug and immune to PMU poll delay). */
static struct {
    uint8_t ready;
    const uint8_t *white_0;
    const uint8_t *white_22;
    const uint8_t *white_plug;
    const uint8_t *white_charge;
    const uint8_t *black_0;
    const uint8_t *black_22;
    const uint8_t *black_plug;
    const uint8_t *black_charge;
} bat_bmaps;

static void init_bat_bmaps(void)
{
    if (bat_bmaps.ready)
        return;
    void *rs = UI_GetResourceService();
    if (!rs)
        return;
    bat_bmaps.white_0 = ResourceService_GetBitmap(rs, RES_StatusBarWhite_Battery_Image_0);
    bat_bmaps.white_22 = ResourceService_GetBitmap(rs, RES_StatusBarWhite_Battery_Image_22);
    bat_bmaps.white_plug = ResourceService_GetBitmap(rs, RES_StatusBarWhite_Battery_Image_Plug);
    bat_bmaps.white_charge = ResourceService_GetBitmap(rs, RES_StatusBarWhite_Battery_Image_Charge);
    bat_bmaps.black_0 = ResourceService_GetBitmap(rs, RES_StatusBarBlack_Battery_Image_0);
    bat_bmaps.black_22 = ResourceService_GetBitmap(rs, RES_StatusBarBlack_Battery_Image_22);
    bat_bmaps.black_plug = ResourceService_GetBitmap(rs, RES_StatusBarBlack_Battery_Image_Plug);
    bat_bmaps.black_charge = ResourceService_GetBitmap(rs, RES_StatusBarBlack_Battery_Image_Charge);
    bat_bmaps.ready = 1;
}

static int ptr_in_bmap(const uint8_t *p, const uint8_t *bmap)
{
    /* Bitmap_pixels points to BMap + BMap_payload (32/36) or after the palette
     * (<= 260 B); every status-bar battery BMap is >= 386 bytes. */
    return bmap && p >= bmap && p < bmap + 384;
}

/* Returns 1 if the blitted icon is Plug/Charge, 0 if a discharging level
 * (Image_0..22), or -1 if unrecognized. `source` in BitmapView_Blit_call is
 * a GraphicsContext*, whose GraphicsContext_bitmap->Bitmap_pixels points into
 * the resident BMap (still the same address even when appearance.rvx tints in place). */
static int detect_charging_bitmap(uint32_t view_id, uint32_t source)
{
    if (view_id == RES_StatusBarWhite_Battery_Image_Plug ||
        view_id == RES_StatusBarWhite_Battery_Image_Charge ||
        view_id == RES_StatusBarBlack_Battery_Image_Plug ||
        view_id == RES_StatusBarBlack_Battery_Image_Charge)
        return 1;
    if (!source)
        return -1;
    const void *src_bmp = RV_FIELD(source, GraphicsContext_bitmap, const void *);
    const uint8_t *src_pixels =
        src_bmp ? RV_FIELD(src_bmp, Bitmap_pixels, const uint8_t *) : NULL;
    if (!src_pixels)
        return -1;

    init_bat_bmaps();
    if (!bat_bmaps.ready)
        return -1;

    if (ptr_in_bmap(src_pixels, bat_bmaps.white_plug) ||
        ptr_in_bmap(src_pixels, bat_bmaps.white_charge) ||
        ptr_in_bmap(src_pixels, bat_bmaps.black_plug) ||
        ptr_in_bmap(src_pixels, bat_bmaps.black_charge))
        return 1;

    if ((bat_bmaps.white_0 && bat_bmaps.white_22 && src_pixels >= bat_bmaps.white_0 &&
         src_pixels < bat_bmaps.white_22 + 384) ||
        (bat_bmaps.black_0 && bat_bmaps.black_22 && src_pixels >= bat_bmaps.black_0 &&
         src_pixels < bat_bmaps.black_22 + 384))
        return 0;

    return -1;
}

/* Pick a guaranteed clean status-bar background column in the right margin
 * past the battery icon so column replication never samples glyphs or icons. */
static int32_t clean_status_sample_x(const struct bp_surface *s, int32_t bx, int32_t bw)
{
    if (bx + bw + 2 < s->width)
        return bx + bw + 2;
    if (bx + bw + 1 < s->width)
        return bx + bw + 1;
    return s->width > 1 ? (s->width - 1) : 0;
}

static struct sibling_track *find_or_alloc_track(void *v)
{
    for (uint32_t i = 0; i < SIBLING_TRACK_MAX; i++) {
        if (tracked_siblings[i].active && tracked_siblings[i].view == v)
            return &tracked_siblings[i];
    }
    for (uint32_t i = 0; i < SIBLING_TRACK_MAX; i++) {
        if (!tracked_siblings[i].active) {
            tracked_siblings[i].view = v;
            return &tracked_siblings[i];
        }
    }
    struct sibling_track *slot = &tracked_siblings[tracked_next % SIBLING_TRACK_MAX];
    tracked_next++;
    slot->view = v;
    slot->active = 0;
    return slot;
}

static int is_battery_view_id(uint32_t id)
{
    return (id >= RES_StatusBarWhite_Battery_Image_0 &&
            id <= RES_StatusBarBlack_Battery_Image_Charge) ||
           id == RES_StatusBarWhite_Battery;
}

/* Apple's status-bar battery container holds the level BitmapView (Image_0..22)
 * and the charging/plug overlay BitmapView (Image_Charge / Image_Plug) as
 * siblings. Checking the live view tree for a visible (View_flags & 0x1800 == 0x800)
 * charging/plug sibling gives exact, frame-synchronous charging state on Blit 1
 * with zero cache lag or sticky state across rapid plug/unplug cycles. */
static int container_has_visible_charge_overlay(uint32_t bat_child)
{
    uint8_t *stsp = RV_FIELD(bat_child, View_parent, uint8_t *);
    if (!stsp)
        return 0;
    uint32_t count = RV_FIELD(stsp, View_child_count, uint32_t);
    uint8_t *const *items = RV_FIELD(stsp, View_child_items, uint8_t *const *);
    if (!items || count == 0 || count > 32u)
        return 0;
    for (uint32_t i = 0; i < count; i++) {
        uint8_t *ch = items[i];
        if (!ch)
            continue;
        uint32_t flags = RV_FIELD(ch, View_flags, uint32_t);
        if ((flags & 0x1800u) != 0x800u)
            continue;
        uint32_t cid = RV_FIELD(ch, View_id, uint32_t) & 0x7fffffffu;
        if (!is_battery_view_id(cid))
            continue;
        uint32_t csrc = RV_FIELD(ch, BitmapView_context, uint32_t);
        if (detect_charging_bitmap(cid, csrc) == 1)
            return 1;
    }
    return 0;
}

static int32_t near_shift_px(uint8_t pct)
{
    char text[6];
    bp_format_pct(pct, 1, text);
    return bp_measure_5x9(text) + 5;
}

/* Adjusts or restores PlayStatus, Lock, and Title Text bounds inside the live
 * status bar containing `bat_child`. Battery draws before its siblings, so
 * updating View_bounds here takes effect in the very same frame. */
static void adjust_status_bar_siblings(uint32_t bat_child, int32_t shift)
{
    uint8_t *stsp = RV_FIELD(bat_child, View_parent, uint8_t *);
    if (!stsp)
        return;
    uint8_t *bar = RV_FIELD(stsp, View_parent, uint8_t *);
    if (!bar)
        return;
    uint32_t count = RV_FIELD(bar, View_child_count, uint32_t);
    uint8_t *const *items = RV_FIELD(bar, View_child_items, uint8_t *const *);
    if (!items || count == 0 || count > 16u)
        return;

    int has_status_icon = 0;
    for (uint32_t i = 0; i < count; i++) {
        uint8_t *sib = items[i];
        if (!sib || sib == stsp)
            continue;
        uint32_t sid = RV_FIELD(sib, View_id, uint32_t) & 0x7fffffffu;
        if (sid == RES_StatusBarWhite_PlayStatus || sid == RES_StatusBarWhite_Lock) {
            has_status_icon = 1;
            break;
        }
    }

    for (uint32_t i = 0; i < count; i++) {
        uint8_t *sib = items[i];
        if (!sib || sib == stsp)
            continue;
        uint32_t sid = RV_FIELD(sib, View_id, uint32_t) & 0x7fffffffu;
        int is_icon = (sid == RES_StatusBarWhite_PlayStatus || sid == RES_StatusBarWhite_Lock);
        int is_title = (sid == RES_StatusBarWhite_Text || sid == RES_StatusBar_Title_Text);
        if (!is_icon && !is_title)
            continue;

        int32_t *sb = (int32_t *)(sib + View_bounds);
        struct sibling_track *t = find_or_alloc_track(sib);
        if (!t->active || sb[1] != t->applied_left || sb[3] != t->applied_right) {
            t->orig_left = sb[1];
            t->orig_right = sb[3];
            t->active = 1;
        }

        int32_t new_left = t->orig_left;
        int32_t new_right = t->orig_right;
        if (shift > 0) {
            if (is_icon) {
                new_left = t->orig_left - shift;
                new_right = t->orig_right - shift;
            } else {
                /* Keep the midpoint of centered full-width titles (OK to disconnect,
                 * Do not disconnect, Volume Limit, Brightness) while leaving
                 * left-aligned titles (menus, Now Playing) anchored on the left. */
                int centered = (App && (RV_FIELD(App, App_in_disk_mode, uint8_t) ||
                                        RV_FIELD(App, App_disk_mode_requested, uint8_t))) ||
                               (sid == RES_StatusBar_Title_Text && !has_status_icon);
                if (centered && t->orig_right - t->orig_left >= 2 * shift + 40)
                    new_left += shift;
                int32_t max_right = t->orig_right - shift;
                if (max_right < t->orig_left + 40)
                    max_right = t->orig_left + 40;
                if (new_right > max_right)
                    new_right = max_right;
            }
            any_sibling_shifted = 1;
        }
        sb[1] = new_left;
        sb[3] = new_right;
        t->applied_left = new_left;
        t->applied_right = new_right;
    }
}

/* Priority 10 so appearance.rvx (priority 0) finishes any tinting first. */
static uint32_t on_bitmap_blit(uint32_t context, uint32_t source, uint32_t source_rect,
                               uint32_t rect_addr, const void *next, uint32_t alpha,
                               uint32_t flags, uint32_t view)
{
    if (!view || !rect_addr)
        return api->hook_next7(next, context, source, source_rect, rect_addr, alpha, flags, view);

    if (current_mode == BAT_MODE_OFF && !any_sibling_shifted)
        return api->hook_next7(next, context, source, source_rect, rect_addr, alpha, flags, view);

    uint32_t view_id = RV_FIELD(view, View_id, uint32_t) & 0x7fffffffu;
    if (!is_battery_view_id(view_id))
        return api->hook_next7(next, context, source, source_rect, rect_addr, alpha, flags, view);

    if (current_mode == BAT_MODE_OFF) {
        adjust_status_bar_siblings(view, 0);
        return api->hook_next7(next, context, source, source_rect, rect_addr, alpha, flags, view);
    }

    uint32_t now = Clock_GetMicroseconds();
    refresh_battery_cache(now);
    int bmp_chg = detect_charging_bitmap(view_id, source);
    int in_disk_mode = (App && RV_FIELD(App, App_in_disk_mode, uint8_t) != 0);
    int charging = (bmp_chg == 1) || in_disk_mode || container_has_visible_charge_overlay(view);

    /* When Inside Battery is selected and the iPod is plugged in or charging,
     * show the percentage next to the battery icon so Apple's bolt/plug stays
     * unobstructed while the percentage remains readable. */
    int effective_mode =
        (current_mode == BAT_MODE_INSIDE && charging) ? BAT_MODE_NEAR : current_mode;

    const int32_t *r = (const int32_t *)(uintptr_t)rect_addr;
    struct bp_surface surf;
    int32_t ox = 0, oy = 0;
    int has_surf = context_to_surface(context, &surf, &ox, &oy);

    int32_t bx = r[1] + ox;
    int32_t by = r[0] + oy;
    int32_t bw = r[3] - r[1];
    int32_t bh = r[2] - r[0];

    if (effective_mode == BAT_MODE_ONLY) {
        if (!has_surf) {
            adjust_status_bar_siblings(view, 0);
            return api->hook_next7(next, context, source, source_rect, rect_addr, alpha, flags,
                                   view);
        }

        char text[6];
        bp_format_pct(pct_cached, 1, text);
        int32_t tw = bp_measure_5x9(text);
        int32_t bolt_w = charging ? 6 : 0;
        int32_t total_w = tw + bolt_w;
        int32_t overflow = (total_w > bw) ? (total_w - bw + 2) : 0;
        adjust_status_bar_siblings(view, overflow);

        int32_t tx = bx + bw - total_w;
        int32_t ty = by + (bh - 9) / 2;
        int32_t sample_x = clean_status_sample_x(&surf, bx, bw);

        int32_t clear_x0 = (tx < bx ? tx : bx) - 1;
        int32_t eff_clear_x0 = clear_x0;
        if (last_only_clear_x0 > 0 && last_only_clear_x0 < eff_clear_x0)
            eff_clear_x0 = last_only_clear_x0;
        if (last_near_clear_w > 0 && bx - last_near_clear_w < eff_clear_x0) {
            eff_clear_x0 = bx - last_near_clear_w;
            last_near_clear_w = 0;
        }
        bp_fill_from_column(&surf, eff_clear_x0, bx + bw + 1, by, by + bh, sample_x);
        last_only_clear_x0 = clear_x0;

        uint8_t cr, cg, cb;
        choose_text_color(&surf, sample_x, by + bh / 2, &cr, &cg, &cb);
        bp_draw_5x9(&surf, tx, ty, text, cr, cg, cb);
        if (charging)
            bp_draw_bolt_4x7(&surf, tx + tw + 2, by + (bh - 7) / 2, 0x28, 0xb8, 0x38);
        return 0;
    }

    adjust_status_bar_siblings(view,
                               (effective_mode == BAT_MODE_NEAR) ? near_shift_px(pct_cached) : 0);

    /* Near Battery or Inside Battery: draw the stock battery icon first. */
    uint32_t res = api->hook_next7(next, context, source, source_rect, rect_addr, alpha, flags, view);
    if (!has_surf)
        return res;

    int32_t sample_x = clean_status_sample_x(&surf, bx, bw);
    last_only_clear_x0 = 0;

    if (effective_mode == BAT_MODE_NEAR) {
        char text[6];
        bp_format_pct(pct_cached, 1, text);
        int32_t tw = bp_measure_5x9(text);
        int32_t clear_w = tw + 4;
        if (last_near_clear_w > clear_w)
            clear_w = last_near_clear_w;
        bp_fill_from_column(&surf, bx - clear_w, bx, by, by + bh, sample_x);
        last_near_clear_w = tw + 4;

        int32_t tx = bx - tw - 3;
        int32_t ty = by + (bh - 9) / 2;

        uint8_t cr, cg, cb;
        choose_text_color(&surf, sample_x, by + bh / 2, &cr, &cg, &cb);
        bp_draw_5x9(&surf, tx, ty, text, cr, cg, cb);
    } else if (effective_mode == BAT_MODE_INSIDE) {
        if (last_near_clear_w > 0) {
            bp_fill_from_column(&surf, bx - last_near_clear_w, bx, by, by + bh, sample_x);
            last_near_clear_w = 0;
        }
        bp_draw_inside_battery(&surf, bx, by, bw, bh, pct_cached);
    }
    return res;
}

static const char *const mode_labels[BAT_MODE_COUNT] = {
    "Off",
    "Near Battery",
    "Inside Battery",
    "Only Percentage",
};

static const struct rv_setting settings[] = {
    RV_SETTING_CHOICE(KEY_MODE, "Battery Percentage", BAT_MODE_NEAR, mode_labels),
};

static const struct rv_screen screens[] = {
    RV_SCREEN_CHOICE("battery-mode", "Battery Percentage", KEY_MODE, mode_labels,
                     .caption = "Status bar battery readout",
                     .bitmap = RV_BITMAP("settings-battery")),
};

static const struct rv_menu_entry entries[] = {
    RV_MENU_ENTRY(RV_MENU_SETTINGS, RV_SETTINGS_BACKLIGHT,
                  RV_ROW_PUSH("Battery Percentage", "battery-mode"),
                  .caption = "Status bar battery readout",
                  .bitmap = RV_BITMAP("settings-battery")),
};

static const struct rv_hook hooks[] = {
    RV_HOOK_FILTER_AT(RV_SITE_BitmapView_Blit_call, on_bitmap_blit, 10),
    RV_HOOK_FILTER_AT(RV_SITE_MenuRowBitmapView_Blit_call, on_bitmap_blit, 10),
};

static void sync_mode(void)
{
    int32_t val = api->setting_int(self, KEY_MODE);
    if (val < BAT_MODE_OFF || val >= BAT_MODE_COUNT)
        val = BAT_MODE_NEAR;
    current_mode = val;
    poll_valid = 0; /* refresh reading immediately on load or mode switch */
    last_near_clear_w = 0;
    last_only_clear_x0 = 0;
}

static void on_setting(uint16_t key)
{
    if (!api)
        return;
    if (key != KEY_MODE && key != RV_SETTING_KEY_ALL)
        return;
    sync_mode();
    if (key == KEY_MODE && RV_HAS(api, ui_redraw))
        api->ui_redraw(self);
}

static void on_unload(void)
{
    current_mode = BAT_MODE_OFF;
    poll_valid = 0;
    last_near_clear_w = 0;
    last_only_clear_x0 = 0;
    bat_bmaps.ready = 0;
    any_sibling_shifted = 0;
    for (uint32_t i = 0; i < SIBLING_TRACK_MAX; i++)
        tracked_siblings[i].active = 0;
}

static const struct rv_descriptor extension = {
    .size = sizeof extension,
    RV_HOOKS(hooks),
    RV_SETTINGS(settings),
    RV_SCREENS(screens),
    .unload = on_unload,
    .setting_changed = on_setting,
    RV_ENTRIES(entries),
};

const struct rv_descriptor *rv_module_entry(const struct rv_api *core, rv_extension_handle handle)
{
    api = core;
    self = handle;
    current_mode = BAT_MODE_NEAR;
    poll_valid = 0;
    return &extension;
}
