/* SPDX-License-Identifier: GPL-3.0-only */

/* The stock screens draw in fixed colours, the light look's. Each draw passes
 * one of the core's colour sites, where the colour says what is being drawn:
 * light greys are surfaces, dark greys text, the stock blues accents, the
 * white palette entry highlighted text. The handlers map each to its role and
 * let the draw go on. The mapping is in functions of the colour and the
 * view's id, which the hooks wrap.
 *
 * Partly adapted from RepriseOS payload/dark_mode.c (01c89f6) by lgreitis and
 * Alex Ball (alexballvideos-netizen). */

#include "render.h"
#include "ui_effects.h"
#include "rv_libc.h"
#include "catalog.h"
#include "ext.h"
#include "osos-2.0.5.h"
#include "pixel.h"
#include "rv_sites.h"
#include "rv_ui.h"
#include "style.h"
#include "tint.h"
#include <stddef.h>

/* Set while a view that keeps its light artwork fills its background, so
 * the fill underneath stays stock too. */
static int stock_fill;

enum {
    SURFACE_LIGHT_MIN = 0xb0, /* greys from here up are surfaces */
    TEXT_DARK_MAX = 0x80,     /* greys to here are text */
    TEXT_WHITE_MIN = 0xf0,
    TEXT_LIGHT_REFERENCE = 0x20, /* the light look's text role; native black lies below it */
};

/* Which of a bar view's own label colours a draw passes. */
enum bar_slot { BAR_OTHER, BAR_LABEL, BAR_SELECTED };

static uint32_t view_id(uint32_t view)
{
    return RV_FIELD(view, View_id, uint32_t);
}

static int same_rgb(const uint8_t *color, const uint8_t *other)
{
    return color[0] == other[0] && color[1] == other[1] && color[2] == other[2];
}

static int grey(const uint8_t *color)
{
    return color[0] == color[1] && color[1] == color[2];
}

static const uint8_t *recolor(const uint8_t *color, const uint8_t *target, uint8_t *out)
{
    out[0] = target[0];
    out[1] = target[1];
    out[2] = target[2];
    out[3] = color[3];
    return out;
}

/* The role offset by the stock shade, so the stock gradations stay. */
static const uint8_t *shade(const uint8_t *color, const uint8_t *target, int offset, uint8_t *out)
{
    for (unsigned i = 0; i < 3; i++)
        out[i] = (uint8_t)clamp(target[i] + offset, 0, 255);
    out[3] = color[3];
    return out;
}

/* Views whose labels keep their stock colour: they sit on their own art. */
static int native_text(uint32_t view)
{
    switch (view) {
    case RES_Alarms_PickDate_Preivew_NumericDay:
    case RES_Settings_DateTime_NumericDay:
    case RES_Settings_DateTime_Preivew_NumericDay:
        return 1;
    case RES_Search_Input_Text:
        return !style_from_theme();
    default:
        return 0;
    }
}

/* A label's colour in view `view`. White text on the stock blue-grey pane
 * and on dark art takes the text role under a custom light background. */
static const uint8_t *map_text(const uint8_t *color, uint32_t view, uint8_t *mapped)
{
    if ((view == RES_Settings_DateTime_Preivew_NumericDay || view == RES_Settings_DateTime_NumericDay) && ui_effects_glass_active())
        return recolor(color, style_color(RVT_ROLE_TEXT), mapped);
    if (native_text(view))
        return color;
    const uint8_t *text = style_color(RVT_ROLE_TEXT);
    if ((view == RES_CoverFlow_Backside_AlbumTitle_Text ||
         view == RES_CoverFlow_Backside_AlbumArtist_Text) && ui_effects_glass_active())
        return recolor(color, text, mapped);
    const uint8_t *field = view == RES_Search_Input_Text ? tint_field_text_color() : NULL;
    const uint8_t *art = tint_contrast_text_color(view);
    if (art)
        return recolor(color, art, mapped);
    if (field && grey(color) && color[0] <= TEXT_DARK_MAX)
        return recolor(color, field, mapped);
    if (color == Palette_White)
        return recolor(color, style_color(RVT_ROLE_ON_ACCENT), mapped);
    if (same_rgb(color, style_stock_color(RVT_ROLE_ACCENT_FILL)))
        return recolor(color, style_color(RVT_ROLE_ACCENT_FILL), mapped);
    if (same_rgb(color, style_stock_color(RVT_ROLE_ACCENT_TEXT)))
        return recolor(color, style_color(RVT_ROLE_ACCENT_TEXT), mapped);
    if (grey(color) && color[0] <= TEXT_DARK_MAX)
        return shade(color, text,
                     color_dark(text) ? color[0] - TEXT_LIGHT_REFERENCE : -(color[0] / 2), mapped);
    if (grey(color) && color[0] >= TEXT_WHITE_MIN && style_from_theme() &&
        !color_dark(style_color(RVT_ROLE_BACKGROUND)))
        return recolor(color, text, mapped);
    return color;
}

/* A fill's or clear's colour. */
static const uint8_t *map_fill(const uint8_t *color, uint8_t *mapped)
{
    const uint8_t *background = style_color(RVT_ROLE_BACKGROUND);
    if (stock_fill)
        return color;
    if (grey(color) && color[0] >= SURFACE_LIGHT_MIN)
        /* Lighter stock greys become darker surfaces; a dark role inverts that. */
        return shade(color, background,
                     color_dark(background) ? (255 - color[0]) / 4 : color[0] - 255, mapped);
    if (same_rgb(color, style_stock_color(RVT_ROLE_COVER_BORDER)))
        return recolor(color, style_color(RVT_ROLE_COVER_BORDER), mapped);
    if (same_rgb(color, style_stock_color(RVT_ROLE_ACCENT_FILL)))
        return recolor(color, style_color(RVT_ROLE_ACCENT_FILL), mapped);
    return color;
}

/* Views that keep their light artwork in every look, so their background
 * fill must stay stock too. */
static int stock_background(uint32_t view)
{
    switch (view) {
    case RES_NowPlaying_White_Background_View:
    case RES_NowPlaying_Idle_Template:
    case RES_NowPlaying_ChapterArt_BackgroundImage_View:
    case RES_RentalInfo_White_Background_View:
        return 1;
    default:
        return 0;
    }
}

/* Accents alone keep the stock clears and blends. */
static int background_themed(void)
{
    return style_dark() || style_from_theme();
}

/* A bar's label: the highlighted one sits on the selection-tinted thumb, so
 * it takes the on-accent colour; the others follow whatever contrasts with
 * the well art. */
static const uint8_t *map_bar_label(const uint8_t *color, enum bar_slot slot, unsigned well,
                                    uint8_t *mapped)
{
    const uint8_t *derived;
    if (slot == BAR_SELECTED)
        return recolor(color, style_color(RVT_ROLE_ON_ACCENT), mapped);
    if (slot == BAR_LABEL && (derived = tint_well_letter_color(well)))
        return recolor(color, derived, mapped);
    return color;
}

/* A calendar day number: the shown month's in black on the active cell, a
 * neighbouring month's in grey, the selected day's in white. */
static const uint8_t *map_calendar_day(const uint8_t *color, uint8_t *mapped)
{
    const uint8_t *themed;
    uint8_t mixed[4];
    if (color[0] == 255 && grey(color))
        themed = style_from_theme() ? style_color(RVT_ROLE_ON_ACCENT) : NULL;
    else
        themed = tint_calendar_text_color(color[0] ? CALENDAR_INACTIVE : CALENDAR_ACTIVE, mixed);
    return themed ? recolor(color, themed, mapped) : color;
}

/* (context, rgba, view): every label. */
static uint32_t text_color(uint32_t context, uint32_t rgba, uint32_t view, const void *next)
{
    uint8_t mapped[4];
    uint32_t id = view_id(view);
    const uint8_t *color = map_text((const uint8_t *)rgba, id, mapped);
    return api->hook_next(next, context, (uint32_t)color, view, 0, 0, 0);
}

static uint32_t cover_title, cover_artist;
static uint32_t cf_back_bg, cf_back_list_bg, cf_back_info_bg, cf_back_tracks;

RV_ARM static uint32_t cover_label_id(const char *label)
{
    uint32_t name[CppString_bytes / 4];
    CppString_Init(name, label);
    uint32_t id = ResourceName_GetId(name);
    CppString_Destroy(name);
    return id;
}

/* The marquee copies both halves through its own TextView context.
 * Intersect with fixed list edges so repeated draws never shrink the clip. */
static void clip_marquee(void *context, int cover_label)
{
    int32_t left = RV_FIELD(context, GraphicsContext_clip_left, int32_t);
    int32_t right = RV_FIELD(context, GraphicsContext_clip_right, int32_t);
    if (left < 0 || right > 320 || right - left < 48)
        return;
    int32_t edge = right <= 160 ? 160 : 320;
    int inset = cover_label || (edge == 320 && left >= 16 && right <= 304) ? 26 : 10;
    if (left < inset)
        RV_FIELD(context, GraphicsContext_clip_left, int32_t) = inset;
    if (right > edge - inset)
        RV_FIELD(context, GraphicsContext_clip_right, int32_t) = edge - inset;
}

static uint32_t marquee_color(uint32_t context, uint32_t rgba, uint32_t view, const void *next)
{
    ui_effects_refresh_text_font((void *)context);
    if (view && ui_effects_rounded_active()) {
        /* The album labels scroll independently of list selection. */
        uint32_t id = view_id(view);
        int cover_label = id && (id == cover_title || id == cover_artist);
        if (cover_label || (context == view + TextView_context &&
                            (RV_FIELD(view, View_flags, uint32_t) & ViewFlags_Highlighted)))
            clip_marquee((void *)context, cover_label);
    }
    return text_color(context, rgba, view, next);
}

/* The colour a fill or clear onto `surface` uses. On a coverage mask the
 * colour becomes coverage (255 minus its luminance): the white that clears a
 * text bitmap must stay white, or the whole rectangle reads as covered. */
static const uint8_t *fill_color(const void *surface, const uint8_t *color, uint8_t *mapped)
{
    if ((RV_FIELD(surface, Surface_format, uint16_t) & ~BMapFormat_ByteSwapped) <= BMapFormat_Mask8)
        return color;
    return map_fill(color, mapped);
}

/* (surface, rect, rgba, mode, clip): every fill and clear. */
static uint32_t fill_rect(uint32_t surface, uint32_t rect, uint32_t rgba, uint32_t mode,
                     const void *next, uint32_t clip)
{
    uint8_t mapped[4];
    const uint8_t *color = fill_color((const void *)surface, (const uint8_t *)rgba, mapped);
    return api->hook_next(next, surface, rect, (uint32_t)color, mode, clip, 0);
}

/* The fill rule for the background of view `id`, returning the rule it
 * replaces: a view drawn inside another's background gives it back. */
static int enter_background(uint32_t id)
{
    int outer = stock_fill;
    stock_fill = stock_background(id);
    return outer;
}

/* (context, rect, view): a view's background. */
static uint32_t background_fill(uint32_t context, uint32_t rect, uint32_t view, const void *next)
{
    uint32_t id = view_id(view);
    if (id && rect && ui_effects_glass_active()) {
        if (id == cf_back_bg) {
            const int32_t *r = (const int32_t *)(uintptr_t)rect;
            ui_effects_draw_glass_panel((void *)(uintptr_t)context, r[0], r[1], r[2], r[3], 18);
            return 0;
        }
        if (id == cf_back_list_bg || id == cf_back_info_bg || id == cf_back_tracks) {
            const int32_t *r = (const int32_t *)(uintptr_t)rect;
            ui_effects_fill_glass_interior((void *)(uintptr_t)context, r[0], r[1], r[2], r[3]);
            return 0;
        }
    }
    int outer = enter_background(id);
    uint32_t result = api->hook_next(next, context, rect, view, 0, 0, 0);
    stock_fill = outer;
    return result;
}

/* A channel as a 16.16 fraction of 255: c * 65536 / 255 is c * 257 plus one
 * for c = 255. */
static uint32_t fraction(uint8_t channel)
{
    return channel * 257u + ((channel + 1u) >> 8);
}

/* (red, green, blue, alpha) in 16.16: the GLES clear behind Cover Flow and album art. */
static uint32_t clear_color(uint32_t red, uint32_t green, uint32_t blue, uint32_t alpha,
                            const void *next)
{
    if (background_themed()) {
        const uint8_t *background = style_color(RVT_ROLE_BACKGROUND);
        red = fraction(background[0]);
        green = fraction(background[1]);
        blue = fraction(background[2]);
    }
    return api->hook_next(next, red, green, blue, alpha, 0, 0);
}

/* (pixel, background, weight): the album art reflection fading to the background. */
static uint32_t reflection_blend(uint32_t pixel, uint32_t background, uint32_t weight,
                                 const void *next)
{
    if (background_themed())
        background = rgb565_pack(style_color(RVT_ROLE_BACKGROUND));
    return api->hook_next(next, pixel, background, weight, 0, 0, 0);
}

/* (context, rgba, view): a bitmap view's mask colour. Tinted masks take their
 * tint, or the on-accent colour while highlighted. */
static uint32_t bitmap_color(uint32_t context, uint32_t rgba, uint32_t view, const void *next)
{
    const uint8_t *tinted = tint_mask_color((const void *)view);
    return api->hook_next(next, context, tinted ? (uint32_t)tinted : rgba, view, 0, 0, 0);
}

/* Which of the view's two label colour fields `color` is, by address. */
static enum bar_slot bar_slot(uint32_t rgba, uint32_t view, uint32_t label, uint32_t selected)
{
    return rgba == view + selected ? BAR_SELECTED : rgba == view + label ? BAR_LABEL : BAR_OTHER;
}

/* (context, rgba, view): the keyboard's key letters, on black well slices. */
static uint32_t keyboard_color(uint32_t context, uint32_t rgba, uint32_t view, const void *next)
{
    uint8_t mapped[4];
    enum bar_slot slot =
        bar_slot(rgba, view, KeyboardView_letter_color, KeyboardView_selected_letter_color);
    const uint8_t *color = (ui_effects_glass_active() && slot == BAR_LABEL)
                               ? recolor((const uint8_t *)rgba, style_color(RVT_ROLE_TEXT), mapped)
                               : map_bar_label((const uint8_t *)rgba, slot, WELL_BLACK, mapped);
    return api->hook_next(next, context, (uint32_t)color, view, 0, 0, 0);
}

/* (context, rgba, view): an option bar's segment labels. */
static uint32_t option_bar_color(uint32_t context, uint32_t rgba, uint32_t view, const void *next)
{
    uint8_t mapped[4];
    const uint8_t *color = (const uint8_t *)rgba;
    unsigned well = RV_FIELD(view, OptionBarView_style, uint8_t);
    enum bar_slot slot = bar_slot(rgba, view, OptionBarView_label_color,
                                  OptionBarView_selected_label_color);
    if (ui_effects_glass_active() && slot == BAR_LABEL)
        color = recolor(color, style_color(RVT_ROLE_TEXT), mapped);
    else if (well < WELL_NOW_PLAYING || (well == WELL_NOW_PLAYING && style_from_theme()))
        color = map_bar_label(color, slot, well, mapped);
    return api->hook_next(next, context, (uint32_t)color, view, 0, 0, 0);
}

/* (context, rgba): a calendar day number. */
static uint32_t calendar_day_color(uint32_t context, uint32_t rgba, const void *next)
{
    uint8_t mapped[4];
    const uint8_t *color = map_calendar_day((const uint8_t *)rgba, mapped);
    return api->hook_next(next, context, (uint32_t)color, 0, 0, 0, 0);
}

/* (context, rgba): the calendar's weekday names. */
static uint32_t calendar_header_color(uint32_t context, uint32_t rgba, const void *next)
{
    uint8_t mapped[4], mixed[4];
    const uint8_t *color = (const uint8_t *)rgba;
    const uint8_t *themed = tint_calendar_text_color(CALENDAR_HEADER, mixed);
    if (themed)
        color = recolor(color, themed, mapped);
    return api->hook_next(next, context, (uint32_t)color, 0, 0, 0, 0);
}

/* (context, source, source_rect, rect, alpha, flags, view): a bitmap view's or
 * a menu row icon's blit, with the view the site pushes. */
static uint32_t view_blit(uint32_t context, uint32_t source, uint32_t source_rect, uint32_t rect,
                          const void *next, uint32_t alpha, uint32_t flags, uint32_t view)
{
    /* Only suppress the full-width header bitmap in music playback.
     * Menu and split-pane headers still need an opaque backing. */
    if (rect && ui_effects_glass_active()) {
        const int32_t *r = (const int32_t *)rect;
        if (source_rect && view) {
            const int32_t *sr = (const int32_t *)source_rect;
            if (r[2] - r[0] == 80 && sr[3] - sr[1] == 9 && sr[2] - sr[0] == 80) {
                /* System_Overlay_Middle_Image is tiled in 9 px slices; draw one
                 * true 23 px semicircular glass pill on the first slice. */
                if (r[1] == 0) {
                    const int32_t *vb = (const int32_t *)((const uint8_t *)(uintptr_t)view + View_bounds);
                    int32_t vw = vb[3] - vb[1];
                    if (vw >= 100 && vw <= 304)
                        ui_effects_draw_glass_panel((void *)(uintptr_t)context, 12, 0, 58, vw, 23);
                }
                return 0;
            }
            if (r[2] - r[0] == 37 && sr[3] - sr[1] == 8 && sr[2] - sr[0] == 37) {
                /* NowPlaying_Overlay_Image is tiled in 8 px slices across the bottom
                 * of Video Player; draw one floating translucent Liquid Glass pill
                 * directly over the hardware YUV video layer on the first slice. */
                if (r[1] == 0) {
                    const int32_t *vb = (const int32_t *)((const uint8_t *)(uintptr_t)view + View_bounds);
                    int32_t vw = vb[3] - vb[1];
                    if (vw >= 120 && vw <= 320)
                        ui_effects_draw_video_glass_pill((void *)(uintptr_t)context, 2, 8, 35, vw - 8, 16);
                }
                return 0;
            }
        }
        if (r[3] - r[1] == 320 && (r[2] - r[0] == 20 || r[2] - r[0] == 24) &&
            r[0] + RV_FIELD(context, GraphicsContext_origin_y, int32_t) == 0) {
            void *nav = Navigator_Get();
            void *top = nav ? RV_FIELD(nav, Navigator_top_controller, void *) : NULL;
            if (top && RV_FIELD(top, 0, const void *) == (const void *)NowPlayingController_vtable)
                return 0;
        }
    }
    tint_highlight_begin((const void *)view, (const void *)source);
    uint32_t result = api->hook_next7(next, context, source, source_rect, rect, alpha, flags, view);
    tint_highlight_end();
    return result;
}

/* Game and album thumbnails share the 55 px menu row image slot. Keep
 * the backing pixels for just the four corners, including on partial draws. */
struct icon_mask {
    uint8_t *pixels;
    unsigned stride, step;
    uint8_t saved[4 * 17 * 4];
};

static void icon_corners(struct icon_mask *mask, int restore)
{
    static const uint8_t inset[] = {6, 4, 3, 2, 1, 1};
    unsigned n = 0;
    for (unsigned y = 0; y < sizeof inset; y++) {
        for (unsigned side = 0; side < 4; side++) {
            unsigned row = side & 2 ? 54 - y : y;
            unsigned x = side & 1 ? 55 - inset[y] : 0;
            uint8_t *p = mask->pixels + row * mask->stride + x * mask->step;
            unsigned bytes = inset[y] * mask->step;
            if (restore)
                memcpy(p, mask->saved + n, bytes);
            else
                memcpy(mask->saved + n, p, bytes);
            n += bytes;
        }
    }
}

static int icon_capture(struct icon_mask *mask, const void *context, const int32_t *rect)
{
    if (!context || !rect || rect[2] - rect[0] != 55 || rect[3] - rect[1] != 55 ||
        !ui_effects_rounded_active())
        return 0;
    const uint8_t *bitmap = RV_FIELD(context, GraphicsContext_bitmap, const uint8_t *);
    if (!bitmap)
        return 0;
    unsigned format = RV_FIELD(bitmap, Bitmap_format, uint16_t) & ~BMapFormat_ByteSwapped;
    if (format != BMapFormat_RGB565 && format != BMapFormat_BGRA8888)
        return 0;
    const int32_t *bounds = (const int32_t *)(bitmap + Bitmap_bounds);
    int x = rect[1] + RV_FIELD(context, GraphicsContext_origin_x, int32_t);
    int y = rect[0] + RV_FIELD(context, GraphicsContext_origin_y, int32_t);
    if (x < bounds[1] || y < bounds[0] || x + 55 > bounds[3] || y + 55 > bounds[2])
        return 0;
    uint8_t *pixels = RV_FIELD(bitmap, Bitmap_pixels, uint8_t *);
    mask->step = format == BMapFormat_RGB565 ? 2 : 4;
    mask->stride = RV_FIELD(bitmap, Bitmap_stride, uint32_t);
    if (!pixels || mask->stride < (unsigned)(x + 55 - bounds[1]) * mask->step)
        return 0;
    mask->pixels = pixels + (y - bounds[0]) * mask->stride + (x - bounds[1]) * mask->step;
    icon_corners(mask, 0);
    return 1;
}

static uint32_t row_blit(uint32_t context, uint32_t source, uint32_t source_rect, uint32_t rect,
                         const void *next, uint32_t alpha, uint32_t flags, uint32_t view)
{
    struct icon_mask mask;
    int rounded = icon_capture(&mask, (const void *)context, (const int32_t *)rect);
    uint32_t result = view_blit(context, source, source_rect, rect, next, alpha, flags, view);
    if (rounded)
        icon_corners(&mask, 1);
    return result;
}

/* The same for a calendar day cell's marker, with the cell pushed. */
static uint32_t marker_blit(uint32_t context, uint32_t source, uint32_t source_rect, uint32_t rect,
                            const void *next, uint32_t alpha, uint32_t flags, uint32_t cell)
{
    tint_marker_highlight_begin((const void *)cell, (const void *)source);
    uint32_t result = api->hook_next7(next, context, source, source_rect, rect, alpha, flags, cell);
    tint_highlight_end();
    return result;
}

static const struct rv_hook themed_hooks[] = {
    RV_HOOK_FILTER(RV_SITE_TextView_DrawColor_call, text_color),
    RV_HOOK_FILTER(RV_SITE_MarqueeTextView_DrawColor_call, marquee_color),
    RV_HOOK_FILTER(RV_SITE_GraphicsContext_FillRect_call, fill_rect),
    RV_HOOK_FILTER(RV_SITE_GraphicsContext_ClearRect_call, fill_rect),
    RV_HOOK_FILTER(RV_SITE_View_BackgroundFill_call, background_fill),
    RV_HOOK_FILTER(RV_SITE_CoverFlow_ClearColor_call, clear_color),
    RV_HOOK_FILTER(RV_SITE_AlbumArt_ClearColor_call, clear_color),
    RV_HOOK_FILTER(RV_SITE_ArtworkReflection_Blend_call, reflection_blend),
    RV_HOOK_FILTER(RV_SITE_BitmapView_DrawColor_call, bitmap_color),
    RV_HOOK_FILTER(RV_SITE_KeyboardView_DrawColor_call, keyboard_color),
    RV_HOOK_FILTER(RV_SITE_OptionBarView_DrawColor_call, option_bar_color),
    RV_HOOK_FILTER(RV_SITE_CalendarDayCell_DrawColor_call, calendar_day_color),
    RV_HOOK_FILTER(RV_SITE_CalendarView_DrawColor_call, calendar_header_color),
    RV_HOOK_FILTER(RV_SITE_BitmapView_Blit_call, view_blit),
    RV_HOOK_FILTER(RV_SITE_BitmapView_TileBlit_call, view_blit),
    RV_HOOK_FILTER(RV_SITE_MenuRowBitmapView_Blit_call, row_blit),
    RV_HOOK_FILTER(RV_SITE_MenuRowBitmapView_TileBlit_call, row_blit),
    RV_HOOK_FILTER(RV_SITE_CalendarDayCell_TopMarkerBlit_call, marker_blit),
    RV_HOOK_FILTER(RV_SITE_CalendarDayCell_BottomMarkerBlit_call, marker_blit),
};
#define THEMED_HOOKS (sizeof themed_hooks / sizeof *themed_hooks)

static unsigned bound; /* how many of themed_hooks are bound, from the first */

int render_bind(int on)
{
    if (on) {
        if (!bound) {
            cover_title = cover_label_id("CoverFlow_AlbumTitle_Text");
            cover_artist = cover_label_id("CoverFlow_AlbumArtist_Text");
            cf_back_bg = cover_label_id("CoverFlow_Backside_Background");
            cf_back_list_bg = cover_label_id("CoverFlow_Backside_List_Background");
            cf_back_info_bg = cover_label_id("CoverFlow_Backside_AlbumInfo_Background");
            cf_back_tracks = cover_label_id("CoverFlow_Backside_Tracks_List");
        }
        while (bound < THEMED_HOOKS && api->hook_bind(self, &themed_hooks[bound]) == RV_OK)
            bound++;
        if (bound == THEMED_HOOKS)
            return 1;
    }
    while (bound)
        api->hook_unbind(self, &themed_hooks[--bound]);
    return !on;
}
