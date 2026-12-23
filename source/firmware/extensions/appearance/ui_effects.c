/* SPDX-License-Identifier: GPL-3.0-only */

/* Modern UI effects for RevisionOS Appearance:
 *  - Rounded pill & translucent Liquid Glass selection bar (SelectionBar_Blit_call)
 *  - Rounded Cover Flow album art (core coverflow_set_rounded)
 *  - Classic 5G full-width menu mode without split screen (UI_ApplyInstanceLayout_call)
 *  - Native FreeType custom system fonts from /Revision/Fonts (GraphicsContext_SetFont_entry)
 */

#include "ui_effects.h"
#include "ext.h"
#include "osos-2.0.5.h"
#include "pixel.h"
#include "rv_libc.h"
#include "rv_sites.h"
#include "style.h"
#include <stddef.h>

const char *const rounded_ui_labels[4] = {"Theme", "Rounded", "Liquid Glass", "Off"};
const char *const split_screen_labels[3] = {"Theme", "On", "Off (5G Full)"};

static int rounded_choice = ROUNDED_THEME;
static int split_choice = SPLIT_THEME;
static char font_setting[48]; /* "", "stock", or family name */

static uint8_t sel_bound;
static uint8_t pbar_bound;
static uint8_t split_bound;
static uint8_t font_bound, text_bound;
static uint8_t fonts_scanned;
static uint8_t fonts_dir_loaded;
static uint8_t in_set_font;

/* Discovered FreeType font families from /Revision/Fonts/. */
#define MAX_CUSTOM_FONTS 16
static char custom_fonts[MAX_CUSTOM_FONTS][48];
static uint8_t custom_font_styles[MAX_CUSTOM_FONTS]; /* bitmask of registered FontFaceInfo_style */
static uint32_t custom_font_count;

/* Active resolved FreeType family name (empty = stock Helvetica). */
static char active_family[48];

/* Bounded per-family (family, size, style) -> FreeType font[2] cache. */
#define FONT_CACHE_SLOTS 24
#define FONT_CACHE_PER_FAMILY 8
struct font_cache_entry {
    char family[48];
    uint16_t size;
    uint8_t style;
    uint8_t valid;
    uint32_t stamp;
    uint32_t handle[2];
    uint32_t original[2];
};
static struct font_cache_entry font_cache[FONT_CACHE_SLOTS];
static uint32_t font_cache_stamp;
/* Quick reject for contexts that cannot reference an earlier family, plus
 * 1-slot fast-path for the most recently verified active face. */
static uint32_t stale_face_bits;
static uint32_t last_active_face;

static uint32_t face_bit(uint32_t face)
{
    return 1u << ((face >> 4) & 31u);
}

/* Printable ASCII + Latin-1 + Romanian + Central/Eastern European + Cyrillic +
 * Greek + common UI/music symbols to pre-rasterize immediately into each FreeType
 * face's glyph cache (RetailOS draws uncached glyphs blank once the file closes). */
static const char precache_glyphs[] =
    " !\"#$%&'()*+,-./0123456789:;<=>?@"
    "ABCDEFGHIJKLMNOPQRSTUVWXYZ[\\]^_`"
    "abcdefghijklmnopqrstuvwxyz{|}~"
    /* Latin-1 Supplement */
    "\xc2\xa0\xc2\xa1\xc2\xa3\xc2\xa5\xc2\xa9\xc2\xab\xc2\xae\xc2\xb0\xc2\xb7\xc2\xbb\xc2\xbf"
    "\xc3\x80\xc3\x81\xc3\x82\xc3\x83\xc3\x84\xc3\x85\xc3\x86\xc3\x87\xc3\x88\xc3\x89\xc3\x8a\xc3\x8b"
    "\xc3\x8c\xc3\x8d\xc3\x8e\xc3\x8f\xc3\x90\xc3\x91\xc3\x92\xc3\x93\xc3\x94\xc3\x95\xc3\x96\xc3\x98"
    "\xc3\x99\xc3\x9a\xc3\x9b\xc3\x9c\xc3\x9d\xc3\x9e\xc3\x9f"
    "\xc3\xa0\xc3\xa1\xc3\xa2\xc3\xa3\xc3\xa4\xc3\xa5\xc3\xa6\xc3\xa7\xc3\xa8\xc3\xa9\xc3\xaa\xc3\xab"
    "\xc3\xac\xc3\xad\xc3\xae\xc3\xaf\xc3\xb0\xc3\xb1\xc3\xb2\xc3\xb3\xc3\xb4\xc3\xb5\xc3\xb6\xc3\xb8"
    "\xc3\xb9\xc3\xba\xc3\xbb\xc3\xbc\xc3\xbd\xc3\xbe\xc3\xbf"
    /* Romanian (ăĂ, șȘ, țȚ, şŞ, ţŢ) + Polish/Czech/Slovak/Hungarian/Croatian/Turkish */
    "\xc4\x82\xc4\x83\xc4\x84\xc4\x85\xc4\x86\xc4\x87\xc4\x8c\xc4\x8d\xc4\x8e\xc4\x8f\xc4\x90\xc4\x91"
    "\xc4\x98\xc4\x99\xc4\x9a\xc4\x9b\xc4\x9e\xc4\x9f\xc4\xb0\xc4\xb1\xc5\x81\xc5\x82\xc5\x83\xc5\x84"
    "\xc5\x87\xc5\x88\xc5\x90\xc5\x91\xc5\x92\xc5\x93\xc5\x98\xc5\x99\xc5\x9a\xc5\x9b\xc5\x9e\xc5\x9f"
    "\xc5\xa0\xc5\xa1\xc5\xa2\xc5\xa3\xc5\xa4\xc5\xa5\xc5\xae\xc5\xaf\xc5\xb0\xc5\xb1\xc5\xb8\xc5\xb9"
    "\xc5\xba\xc5\xbb\xc5\xbc\xc5\xbd\xc5\xbe\xc8\x98\xc8\x99\xc8\x9a\xc8\x9b"
    /* Russian & common Cyrillic (Ё, А-Я, а-я, ё, Є, І, Ї, є, і, ї, Ґ, ґ) */
    "\xd0\x81\xd0\x84\xd0\x86\xd0\x87"
    "\xd0\x90\xd0\x91\xd0\x92\xd0\x93\xd0\x94\xd0\x95\xd0\x96\xd0\x97\xd0\x98\xd0\x99\xd0\x9a\xd0\x9b"
    "\xd0\x9c\xd0\x9d\xd0\x9e\xd0\x9f\xd0\xa0\xd0\xa1\xd0\xa2\xd0\xa3\xd0\xa4\xd0\xa5\xd0\xa6\xd0\xa7"
    "\xd0\xa8\xd0\xa9\xd0\xaa\xd0\xab\xd0\xac\xd0\xad\xd0\xae\xd0\xaf"
    "\xd0\xb0\xd0\xb1\xd0\xb2\xd0\xb3\xd0\xb4\xd0\xb5\xd0\xb6\xd0\xb7\xd0\xb8\xd0\xb9\xd0\xba\xd0\xbb"
    "\xd0\xbc\xd0\xbd\xd0\xbe\xd0\xbf\xd1\x80\xd1\x81\xd1\x82\xd1\x83\xd1\x84\xd1\x85\xd1\x86\xd1\x87"
    "\xd1\x88\xd1\x89\xd1\x8a\xd1\x8b\xd1\x8c\xd1\x8d\xd1\x8e\xd1\x8f"
    "\xd1\x91\xd1\x94\xd1\x96\xd1\x97\xd2\x90\xd2\x91"
    /* Common punctuation, dashes, quotes, currency, №, music symbols */
    "\xe2\x80\x93\xe2\x80\x94\xe2\x80\x98\xe2\x80\x99\xe2\x80\x9c\xe2\x80\x9d"
    "\xe2\x80\xa2\xe2\x80\xa6\xe2\x82\xac\xe2\x84\x96";

static void clear_font_cache(void)
{
    memset(font_cache, 0, sizeof font_cache);
    font_cache_stamp = 0;
    last_active_face = 0;
}

static int is_custom_helvetica(const char *fam)
{
    return fam && !strcmp(fam, "Helvetica");
}

static const char *display_family_name(const char *fam)
{
    if (is_custom_helvetica(fam))
        return "Helvetica Bold";
    return fam;
}

int ui_effects_glass_active(void)
{
    if (rounded_choice == ROUNDED_GLASS)
        return 1;
    if (rounded_choice == ROUNDED_THEME)
        return (style_flags() & RVT_FLAG_GLASS_UI) != 0;
    return 0;
}

int ui_effects_rounded_active(void)
{
    if (rounded_choice == ROUNDED_ON || rounded_choice == ROUNDED_GLASS)
        return 1;
    if (rounded_choice == ROUNDED_OFF)
        return 0;
    return (style_flags() & (RVT_FLAG_ROUNDED_UI | RVT_FLAG_GLASS_UI)) != 0;
}

int ui_effects_no_split_active(void)
{
    if (split_choice == SPLIT_OFF_5G)
        return 1;
    if (split_choice == SPLIT_ON)
        return 0;
    return (style_flags() & RVT_FLAG_NO_SPLIT_SCREEN) != 0;
}

int ui_effects_selection_hook_active(void)
{
    return sel_bound && ui_effects_rounded_active();
}

const char *ui_effects_rounded_caption(void)
{
    if (rounded_choice >= 0 && rounded_choice < 4)
        return rounded_ui_labels[rounded_choice];
    return "Theme";
}

const char *ui_effects_split_caption(void)
{
    if (split_choice >= 0 && split_choice < 3)
        return split_screen_labels[split_choice];
    return "Theme";
}

const char *ui_effects_font_caption(void)
{
    if (!font_setting[0])
        return active_family[0] ? display_family_name(active_family) : "Theme";
    if (!strcmp(font_setting, "stock"))
        return "Stock";
    return active_family[0] ? display_family_name(active_family) : "Stock";
}

/* --- Rounded Pill & Liquid Glass selection bar --- */

static inline uint16_t bswap16(uint16_t v)
{
    return (uint16_t)((v >> 8) | (v << 8));
}

static inline void unpack_565(uint16_t p, uint8_t *r, uint8_t *g, uint8_t *b)
{
    uint32_t r5 = (p >> 11) & 31u;
    uint32_t g6 = (p >> 5) & 63u;
    uint32_t b5 = p & 31u;
    *r = (uint8_t)((r5 << 3) | (r5 >> 2));
    *g = (uint8_t)((g6 << 2) | (g6 >> 4));
    *b = (uint8_t)((b5 << 3) | (b5 >> 2));
}

static inline uint16_t pack_565(uint32_t r, uint32_t g, uint32_t b)
{
    if (r > 255u)
        r = 255u;
    if (g > 255u)
        g = 255u;
    if (b > 255u)
        b = 255u;
    return (uint16_t)(((r & 0xf8u) << 8) | ((g & 0xfcu) << 3) | (b >> 3));
}

static int cached_inset_r = -1;
static int cached_insets[24];

static const int *get_corner_insets(int r)
{
    if (r > 24)
        r = 24;
    if (r == cached_inset_r)
        return cached_insets;
    for (int i = 0; i < r; i++) {
        int dy2 = 2 * (r - i) - 1;
        int rr4 = 4 * r * r;
        int dx2 = 0;
        while ((dx2 + 1) * (dx2 + 1) <= rr4 - dy2 * dy2)
            dx2++;
        cached_insets[i] = (2 * r - dx2) / 2;
    }
    cached_inset_r = r;
    return cached_insets;
}

/* Coalesce wheel movement. Text stays on its baseline while the capsule settles. */
static struct rv_timer *settle_timer;
static int32_t last_row = -1;
static uint8_t settle_phase;
static uint8_t motion_mode = 0, smooth_edges = 1;

int ui_effects_smooth_edges(void)
{
    return smooth_edges || !(style_flags() & RVT_FLAG_GLASS_UI);
}

static void settle_tick(void *arg)
{
    (void)arg;
    settle_timer = NULL;
    if (!settle_phase)
        return;
    settle_phase--;
    if (settle_phase) {
        settle_timer = api->timer_start(self, 48, 0, settle_tick, NULL);
        if (!settle_timer)
            settle_phase = 0;
    }
    api->ui_redraw(self);
}

static void stop_settle(void)
{
    if (settle_timer)
        api->timer_stop(self, settle_timer);
    settle_timer = NULL;
    settle_phase = 0;
    last_row = -1;
}

void ui_effects_set_glass_options(int motion, int smooth)
{
    stop_settle();
    motion_mode = motion >= 0 && motion <= 2 ? motion : 0;
    smooth_edges = smooth != 0;
}

static int settle_inset(int32_t row)
{
    if (!motion_mode)
        return 0;
    if (row != last_row) {
        if (last_row >= 0 && api->timer_start && api->timer_stop && api->ui_redraw) {
            if (settle_timer)
                api->timer_stop(self, settle_timer);
            settle_timer = api->timer_start(self, 96, 0, settle_tick, NULL);
            settle_phase = settle_timer ? 3 : 0;
        }
        last_row = row;
    }
    return settle_phase == 2 ? -2 : settle_phase == 1 ? 1 : 0;
}

static uint32_t on_selection_bar_blit(uint32_t dst_ctx, uint32_t src_ctx, uint32_t src_rect,
                                      uint32_t dst_rect, const void *next, uint32_t alpha,
                                      uint32_t flags)
{
    if (!ui_effects_rounded_active() || !dst_ctx || !dst_rect)
        return api->hook_next(next, dst_ctx, src_ctx, src_rect, dst_rect, alpha, flags);

    const uint8_t *bmp = RV_FIELD(dst_ctx, GraphicsContext_bitmap, const uint8_t *);
    if (!bmp)
        return api->hook_next(next, dst_ctx, src_ctx, src_rect, dst_rect, alpha, flags);

    uint16_t raw_fmt = RV_FIELD(bmp, Bitmap_format, uint16_t);
    int swapped = (raw_fmt & BMapFormat_ByteSwapped) != 0;
    uint16_t base_fmt = (uint16_t)(raw_fmt & ~BMapFormat_ByteSwapped);
    int is_565 = (base_fmt == BMapFormat_RGB565);
    int is_8888 = (base_fmt == BMapFormat_BGRA8888);
    if (!is_565 && !is_8888)
        return api->hook_next(next, dst_ctx, src_ctx, src_rect, dst_rect, alpha, flags);

    uint8_t *pixels = RV_FIELD(bmp, Bitmap_pixels, uint8_t *);
    uint32_t stride = RV_FIELD(bmp, Bitmap_stride, uint32_t);
    if (!pixels || (is_565 && (stride & 1u)) || (is_8888 && (stride & 3u)))
        return api->hook_next(next, dst_ctx, src_ctx, src_rect, dst_rect, alpha, flags);

    const int32_t *dr = (const int32_t *)(uintptr_t)dst_rect;
    const int32_t *bb = (const int32_t *)(bmp + Bitmap_bounds);
    int32_t ox = RV_FIELD(dst_ctx, GraphicsContext_origin_x, int32_t);
    int32_t oy = RV_FIELD(dst_ctx, GraphicsContext_origin_y, int32_t);

    /* Pill rect in destination bitmap coordinates (Rect = top, left, bottom, right).
     * 2 px horizontal inset keeps the first letter and right chevron cleanly inside the rim.
     * Standard 24 px rows shift +1 px down so cap-height centers optically inside the pill. */
    int32_t row_h = dr[2] - dr[0];
    int32_t py0 = dr[0] + oy + (row_h >= 22 ? 2 : 1);
    int32_t px0 = dr[1] + ox + 2;
    int32_t py1 = dr[2] + oy - (row_h >= 22 ? 0 : 1);
    int32_t px1 = dr[3] + ox - 2;
    if ((style_flags() & RVT_FLAG_GLASS_UI) && ui_effects_glass_active()) {
        int delta = settle_inset(py0);
        if (motion_mode == 2) {
            py0 += delta;
            py1 += delta;
        }
        px0 += delta;
        px1 -= delta;
    }
    int32_t pill_w = px1 - px0;
    int32_t pill_h = py1 - py0;
    if (pill_w < 16 || pill_h < 8)
        return api->hook_next(next, dst_ctx, src_ctx, src_rect, dst_rect, alpha, flags);

    int32_t ct = RV_FIELD(dst_ctx, GraphicsContext_clip_top, int32_t);
    int32_t cl = RV_FIELD(dst_ctx, GraphicsContext_clip_left, int32_t);
    int32_t cb = RV_FIELD(dst_ctx, GraphicsContext_clip_bottom, int32_t);
    int32_t cr = RV_FIELD(dst_ctx, GraphicsContext_clip_right, int32_t);

    int32_t y0 = py0, x0 = px0, y1 = py1, x1 = px1;
    if (y0 < bb[0]) y0 = bb[0];
    if (x0 < bb[1]) x0 = bb[1];
    if (y1 > bb[2]) y1 = bb[2];
    if (x1 > bb[3]) x1 = bb[3];
    if (cb > ct && cr > cl) {
        if (y0 < ct) y0 = ct;
        if (x0 < cl) x0 = cl;
        if (y1 > cb) y1 = cb;
        if (x1 > cr) x1 = cr;
    }
    if (y0 >= y1 || x0 >= x1)
        return 0;

    int glass = ui_effects_glass_active();
    int r = glass ? (pill_h / 2)
                  : (pill_h >= 18 ? 6 : (pill_h / 2 - 1));
    if (r > 12)
        r = 12;
    if (r < 2)
        r = 2;
    const int *insets = get_corner_insets(r);

    uint8_t bar[3][4];
    if (!style_selection_bar(bar)) {
        /* Stock Classic light blue fallback when no custom theme/accent is active. */
        bar[0][0] = 0x16; bar[0][1] = 0x8a; bar[0][2] = 0xef; bar[0][3] = 255;
        bar[1][0] = 0x00; bar[1][1] = 0x5c; bar[1][2] = 0xd6; bar[1][3] = 255;
        bar[2][0] = 0x7a; bar[2][1] = 0xc4; bar[2][2] = 0xff; bar[2][3] = 255;
    }

    uint32_t inv_h = (uint32_t)(65536 / (pill_h > 1 ? pill_h - 1 : 1));
    int half_h = pill_h > 1 ? pill_h / 2 : 1;
    uint32_t inv_half = (uint32_t)(65536 / half_h);
    const uint8_t *theme_bg = style_color(RVT_ROLE_BACKGROUND);
    uint32_t bg_r_scaled = ((uint32_t)theme_bg[0] * 54u) >> 8;
    uint32_t bg_g_scaled = ((uint32_t)theme_bg[1] * 54u) >> 8;
    uint32_t bg_b_scaled = ((uint32_t)theme_bg[2] * 54u) >> 8;

    for (int32_t y = y0; y < y1; y++) {
        int32_t ly = y - py0;
        int inset = 0;
        if (ly < r)
            inset = insets[ly];
        else if (ly >= pill_h - r)
            inset = insets[pill_h - 1 - ly];

        int32_t rx0 = px0 + inset;
        int32_t rx1 = px1 - inset;
        int32_t cx0 = x0 > rx0 ? x0 : rx0;
        int32_t cx1 = x1 < rx1 ? x1 : rx1;
        if (cx0 >= cx1)
            continue;

        int is_top_edge = (ly == 0);
        int is_bot_edge = (ly == pill_h - 1);
        uint8_t *row_ptr = pixels + (uint32_t)(y - bb[0]) * stride;

        if (glass) {
            /* Precompute scanline glass fill + top/bot/side rim colors once per row.
             * Avoids per-pixel RGB565 unpack/repack and software divisions on ARM926. */
            uint32_t sheen = (ly < half_h)
                                 ? ((((uint32_t)(half_h - ly) * 72u) * inv_half) >> 16)
                                 : 0u;
            uint32_t reflection = (((uint32_t)(pill_h - ly) * 24u) * inv_h) >> 16;
            uint32_t light = 37u + reflection + (sheen >> 1);
            uint32_t fr = light + bg_r_scaled;
            uint32_t fg = light + 4u + bg_g_scaled;
            uint32_t fb = light + 9u + bg_b_scaled;
            if (is_top_edge || is_bot_edge) {
                uint32_t boost = is_top_edge ? 132u : 72u;
                fr += ((255u - fr) * boost) >> 8;
                fg += ((255u - fg) * boost) >> 8;
                fb += ((255u - fb) * boost) >> 8;
            }
            uint32_t l_rim_r = fr + (((255u - fr) * 132u) >> 8);
            uint32_t l_rim_g = fg + (((255u - fg) * 132u) >> 8);
            uint32_t l_rim_b = fb + (((255u - fb) * 132u) >> 8);
            uint32_t r_rim_r = fr + (((255u - fr) * 72u) >> 8);
            uint32_t r_rim_g = fg + (((255u - fg) * 72u) >> 8);
            uint32_t r_rim_b = fb + (((255u - fb) * 72u) >> 8);

            if (is_565) {
                uint16_t *line = (uint16_t *)row_ptr;
                uint16_t fill_out = pack_565(fr, fg, fb);
                if (swapped)
                    fill_out = bswap16(fill_out);

                int32_t mid0 = cx0;
                int32_t mid1 = cx1;
                if (mid0 == rx0) {
                    uint32_t rr = l_rim_r, rg = l_rim_g, rb = l_rim_b;
                    if (inset && smooth_edges) {
                        uint16_t bg565 = swapped ? bswap16(line[mid0 - bb[1]]) : line[mid0 - bb[1]];
                        uint8_t br, bg, bb_c;
                        unpack_565(bg565, &br, &bg, &bb_c);
                        rr = (rr + br) >> 1;
                        rg = (rg + bg) >> 1;
                        rb = (rb + bb_c) >> 1;
                    }
                    uint16_t p0 = pack_565(rr, rg, rb);
                    line[mid0 - bb[1]] = swapped ? bswap16(p0) : p0;
                    mid0++;
                }
                if (mid1 > mid0 && mid1 == rx1) {
                    mid1--;
                    uint32_t rr = r_rim_r, rg = r_rim_g, rb = r_rim_b;
                    if (inset && smooth_edges) {
                        uint16_t bg565 = swapped ? bswap16(line[mid1 - bb[1]]) : line[mid1 - bb[1]];
                        uint8_t br, bg, bb_c;
                        unpack_565(bg565, &br, &bg, &bb_c);
                        rr = (rr + br) >> 1;
                        rg = (rg + bg) >> 1;
                        rb = (rb + bb_c) >> 1;
                    }
                    uint16_t p1 = pack_565(rr, rg, rb);
                    line[mid1 - bb[1]] = swapped ? bswap16(p1) : p1;
                }
                for (int32_t x = mid0; x < mid1; x++)
                    line[x - bb[1]] = fill_out;
            } else {
                for (int32_t x = cx0; x < cx1; x++) {
                    uint32_t rr = fr, rg = fg, rb = fb;
                    if (x == rx0) {
                        rr = l_rim_r; rg = l_rim_g; rb = l_rim_b;
                    } else if (x + 1 == rx1) {
                        rr = r_rim_r; rg = r_rim_g; rb = r_rim_b;
                    }
                    uint8_t *p = row_ptr + (uint32_t)(x - bb[1]) * 4u;
                    if ((x == rx0 || x + 1 == rx1) && inset && smooth_edges) {
                        uint8_t br = swapped ? p[1] : p[2];
                        uint8_t bg = swapped ? p[2] : p[1];
                        uint8_t bb_c = swapped ? p[3] : p[0];
                        rr = (rr + br) >> 1;
                        rg = (rg + bg) >> 1;
                        rb = (rb + bb_c) >> 1;
                    }
                    if (swapped) {
                        p[0] = 0xff; p[1] = (uint8_t)rr; p[2] = (uint8_t)rg; p[3] = (uint8_t)rb;
                    } else {
                        p[0] = (uint8_t)rb; p[1] = (uint8_t)rg; p[2] = (uint8_t)rr; p[3] = 0xff;
                    }
                }
            }
            continue;
        }

        uint32_t t = (uint32_t)ly * inv_h;
        uint32_t row_r = (uint32_t)((int32_t)bar[0][0] + ((((int32_t)bar[1][0] - (int32_t)bar[0][0]) * (int32_t)t) >> 16));
        uint32_t row_g = (uint32_t)((int32_t)bar[0][1] + ((((int32_t)bar[1][1] - (int32_t)bar[0][1]) * (int32_t)t) >> 16));
        uint32_t row_b = (uint32_t)((int32_t)bar[0][2] + ((((int32_t)bar[1][2] - (int32_t)bar[0][2]) * (int32_t)t) >> 16));
        if (is_top_edge) {
            row_r = bar[2][0]; row_g = bar[2][1]; row_b = bar[2][2];
        }

        if (is_565) {
            uint16_t *line = (uint16_t *)row_ptr;
            uint16_t fill_out = pack_565(row_r, row_g, row_b);
            if (swapped)
                fill_out = bswap16(fill_out);
            int32_t mid0 = cx0;
            int32_t mid1 = cx1;
            if (inset > 0 && mid0 == rx0) {
                uint16_t bg565 = swapped ? bswap16(line[mid0 - bb[1]]) : line[mid0 - bb[1]];
                uint8_t br, bg, bb_c;
                unpack_565(bg565, &br, &bg, &bb_c);
                uint16_t p0 = pack_565((row_r + br) >> 1, (row_g + bg) >> 1, (row_b + bb_c) >> 1);
                line[mid0 - bb[1]] = swapped ? bswap16(p0) : p0;
                mid0++;
            }
            if (inset > 0 && mid1 > mid0 && mid1 == rx1) {
                mid1--;
                uint16_t bg565 = swapped ? bswap16(line[mid1 - bb[1]]) : line[mid1 - bb[1]];
                uint8_t br, bg, bb_c;
                unpack_565(bg565, &br, &bg, &bb_c);
                uint16_t p1 = pack_565((row_r + br) >> 1, (row_g + bg) >> 1, (row_b + bb_c) >> 1);
                line[mid1 - bb[1]] = swapped ? bswap16(p1) : p1;
            }
            for (int32_t x = mid0; x < mid1; x++)
                line[x - bb[1]] = fill_out;
        } else {
            for (int32_t x = cx0; x < cx1; x++) {
                uint32_t fr = row_r, fg = row_g, fb = row_b;
                uint8_t *p = row_ptr + (uint32_t)(x - bb[1]) * 4u;
                if (inset > 0 && (x == rx0 || x + 1 == rx1)) {
                    uint8_t br = swapped ? p[1] : p[2];
                    uint8_t bg = swapped ? p[2] : p[1];
                    uint8_t bb_c = swapped ? p[3] : p[0];
                    fr = (fr + br) >> 1;
                    fg = (fg + bg) >> 1;
                    fb = (fb + bb_c) >> 1;
                }
                if (swapped) {
                    p[0] = 0xff; p[1] = (uint8_t)fr; p[2] = (uint8_t)fg; p[3] = (uint8_t)fb;
                } else {
                    p[0] = (uint8_t)fb; p[1] = (uint8_t)fg; p[2] = (uint8_t)fr; p[3] = 0xff;
                }
            }
        }
    }
    return 0;
}

/* --- Classic 5G Full-Width Menu (No Split Screen) --- */

static uint32_t on_apply_instance_resources(uint32_t mgr, uint32_t screen, uint32_t view,
                                            uint32_t inst, const void *next,
                                            uint32_t res_type, uint32_t flag)
{
    if (!ui_effects_no_split_active() || !inst || res_type != Resource_VLyt)
        return api->hook_next(next, mgr, screen, view, inst, res_type, flag);

    /* Split-screen menus shrink StatusBarWhite and SettingsList to 160 px via
     * two VLyt overrides (RES_StatusBarWhite_Split_VLyt and RES_SettingsList_Split_VLyt).
     * Swapping temporarily to Apple's full-width counterparts widens both to 320 px
     * and parks the divider shadow off-screen at x=320 while keeping live toggle clean. */
    uint32_t *vlyt_id = (uint32_t *)((uint8_t *)(uintptr_t)inst + LayoutInstance_id);
    uint32_t saved = *vlyt_id;
    uint32_t full = saved;
    if (saved == RES_StatusBarWhite_Split_VLyt)
        full = RES_StatusBarWhite_Full_VLyt;
    else if (saved == RES_SettingsList_Split_VLyt)
        full = RES_SettingsList_Full_VLyt;

    if (full != saved)
        *vlyt_id = full;
    uint32_t ret = api->hook_next(next, mgr, screen, view, inst, res_type, flag);
    if (full != saved)
        *vlyt_id = saved;
    return ret;
}

/* --- Native FreeType Custom System Fonts --- */

static int starts_with(const char *s, const char *prefix)
{
    while (*prefix) {
        if (*s++ != *prefix++)
            return 0;
    }
    return 1;
}

static int is_stock_cjk_family(const char *fam)
{
    if (!fam || !fam[0])
        return 1;
    if (starts_with(fam, "CJK") || starts_with(fam, "Hei") ||
        starts_with(fam, "Osaka") || starts_with(fam, "Apple") ||
        starts_with(fam, "Hiragino"))
        return 1;
    return 0;
}

static int find_custom_family(const char *fam)
{
    for (uint32_t i = 0; i < custom_font_count; i++) {
        if (!strcmp(custom_fonts[i], fam))
            return (int)i;
    }
    return -1;
}

static int has_custom_family(const char *fam)
{
    return find_custom_family(fam) >= 0;
}

static int custom_family_has_bold(const char *fam)
{
    int idx = find_custom_family(fam);
    return idx >= 0 && (custom_font_styles[idx] & 1u) != 0u;
}

static void add_custom_family(const char *fam, uint8_t style)
{
    if (is_stock_cjk_family(fam))
        return;
    int idx = find_custom_family(fam);
    if (idx >= 0) {
        custom_font_styles[idx] |= (uint8_t)(style & 3u);
        return;
    }
    if (custom_font_count >= MAX_CUSTOM_FONTS)
        return;
    size_t n = strlen(fam);
    if (n >= sizeof custom_fonts[0])
        n = sizeof custom_fonts[0] - 1;
    memcpy(custom_fonts[custom_font_count], fam, n);
    custom_fonts[custom_font_count][n] = '\0';
    custom_font_styles[custom_font_count] = (uint8_t)(style & 3u);
    custom_font_count++;
}

RV_ARM static void collect_registered_fonts(void)
{
    custom_font_count = 0;
    void *vec = Fonts_Registry[1];
    if (!vec)
        return;
    int32_t count = RV_FIELD(vec, 4, int32_t);
    if (count <= 0 || count > 256)
        return;
    void **vtable = RV_FIELD(vec, 0, void **);
    int (*get_at)(void *, int32_t, void **) = RV_FIELD(vtable, 0x3c, void *);
    if (!get_at)
        return;
    for (int32_t i = 0; i < count; i++) {
        void *info = NULL;
        if (!get_at(vec, i, &info) || !info)
            continue;
        /* ROM fallback faces lack complete Latin coverage. Only offer files
         * registered from the user font directory on the data volume. */
        const char *path = RV_FIELD(info, FontFaceInfo_path, const char *);
        if (!path || (!starts_with(path, "0:Revision/Fonts:") &&
                      !starts_with(path, "0:/Revision/Fonts:")))
            continue;
        const char *fam = RV_FIELD(info, FontFaceInfo_family, const char *);
        uint8_t style = RV_FIELD(info, FontFaceInfo_style, uint8_t);
        add_custom_family(fam, style);
    }
}

RV_ARM static void load_font_dir_path(const char *path_str)
{
    uint8_t path_buf[64];
    memset(path_buf, 0, sizeof path_buf);
    NativePath_InitUtf8(path_buf, path_str);
    Fonts_LoadDirectory(FileVolume_Disk, path_buf);
    NativePath_Destroy((struct NativePath *)path_buf);
}

RV_ARM static int disk_mode_pending_or_active(void)
{
    return App && (RV_FIELD(App, App_disk_mode_requested, uint8_t) ||
                   RV_FIELD(App, App_in_disk_mode, uint8_t));
}

RV_ARM void ui_effects_rescan_fonts(void)
{
    /* Collect any faces already registered in Fonts_Registry before touching disk so
     * repeated picker opens or volume events never duplicate directory entries. */
    collect_registered_fonts();
    if (custom_font_count > 0) {
        fonts_dir_loaded = 1;
        fonts_scanned = 1;
        return;
    }
    if (!fonts_dir_loaded && !disk_mode_pending_or_active()) {
        load_font_dir_path("Revision/Fonts");
        collect_registered_fonts();
        if (custom_font_count == 0) {
            load_font_dir_path("/Revision/Fonts");
            collect_registered_fonts();
        }
        if (custom_font_count == 0) {
            load_font_dir_path("Revision:Fonts");
            collect_registered_fonts();
        }
        if (custom_font_count > 0)
            fonts_dir_loaded = 1;
    }
    fonts_scanned = 1;
}

static void pick_first_available(const char *a, const char *b)
{
    if (a && has_custom_family(a)) {
        size_t n = strlen(a);
        if (n >= sizeof active_family) n = sizeof active_family - 1;
        memcpy(active_family, a, n);
        active_family[n] = '\0';
    } else if (b && has_custom_family(b)) {
        size_t n = strlen(b);
        if (n >= sizeof active_family) n = sizeof active_family - 1;
        memcpy(active_family, b, n);
        active_family[n] = '\0';
    }
}

static void resolve_active_family(void)
{
    active_family[0] = '\0';

    if (!strcmp(font_setting, "stock"))
        return;

    uint32_t hint = (style_flags() & RVT_FONT_MASK) >> RVT_FONT_SHIFT;
    if (!font_setting[0] && hint == 0u)
        return; /* Stock theme with no font hint: avoid scanning /Revision/Fonts on boot. */

    if (!fonts_scanned)
        ui_effects_rescan_fonts();

    if (font_setting[0]) {
        if (has_custom_family(font_setting)) {
            size_t n = strlen(font_setting);
            if (n >= sizeof active_family) n = sizeof active_family - 1;
            memcpy(active_family, font_setting, n);
            active_family[n] = '\0';
        }
    } else {
        /* Follow theme's font preset hint (bits 8..11 of style_flags). */
        switch (hint) {
        case 1: /* sans (Flat iOS 7 / iOS 26 Glass) */
            pick_first_available("Lato", "Liberation Sans");
            break;
        case 2: /* serif (Caesar Veridis book-style serif) */
            pick_first_available("Liberation Serif", "DejaVu Serif");
            break;
        case 3: /* zune */
            pick_first_available("Lato", "DejaVu Sans");
            break;
        case 4: /* retro */
            pick_first_available("DejaVu Sans", "Liberation Sans");
            break;
        case 5: /* mono */
            pick_first_available("Liberation Mono", "DejaVu Sans Mono");
            break;
        default:
            break;
        }
    }
}

RV_ARM static int try_build_ft_face(uint32_t built[2], const char *family, uint32_t sz, uint8_t st)
{
    built[0] = 0;
    built[1] = 0;
    Fonts_ConstructFreeType(built, family, sz, st);
    void *ft_face = (void *)(uintptr_t)(built[0] & ~1u);
    if (!ft_face)
        return 0;
    void **vt = RV_FIELD(ft_face, 0, void **);
    if (!vt) {
        built[0] = 0;
        built[1] = 0;
        return 0;
    }
    int (*has_cache)(void *) = RV_FIELD(vt, FontFace_has_glyph_cache_method, void *);
    int (*ensure_open)(void *) = RV_FIELD(vt, FontFace_ensure_open_method, void *);
    void (*close_face)(void *) = RV_FIELD(vt, FontFace_close_method, void *);
    void *(*pending_cp)(void *) = RV_FIELD(vt, FontFace_pending_codepoints_method, void *);
    void (*cache_glyphs)(void *, uint32_t, uint32_t *) =
        RV_FIELD(vt, FontFace_cache_glyphs_method, void *);

    /* Fail open to stock glyphs if the face lacks any required cache method or cannot open. */
    if (!ensure_open || !pending_cp || !cache_glyphs || !ensure_open(ft_face)) {
        built[0] = 0;
        built[1] = 0;
        return 0;
    }

    int ok = 0;
    void *cp = pending_cp(ft_face);
    if (cp) {
        /* Large display/timer faces (>= ~26 px, used by Stopwatch and Voice Memos)
         * only need digits and punctuation; precaching 22 glyphs instead of 220+
         * eliminates the ~3 s freeze when pressing Play in Stopwatch and saves heap. */
        static const char precache_digits[] = "0123456789:.-/ AMPMapm";
        FontCodepointSet_AddUtf8(cp, sz >= 115u ? precache_digits : precache_glyphs);
        uint32_t cached = 0;
        cache_glyphs(ft_face, FontCacheMode_Permanent, &cached);
        ok = has_cache ? (has_cache(ft_face) != 0) : (cached > 0u);
    }

    /* Release the 3-slot FontFilePool file descriptor immediately; verify the glyph cache
     * remains resident after close() so we never substitute a face that renders blank text. */
    if (close_face)
        close_face(ft_face);
    if (ok && has_cache && !has_cache(ft_face))
        ok = 0;

    if (!ok) {
        built[0] = 0;
        built[1] = 0;
        return 0;
    }
    return 1;
}

RV_ARM static void build_and_cache_ft_font(uint32_t built[2], const char *family, uint32_t sz,
                                           uint8_t st)
{
    if (try_build_ft_face(built, family, sz, st))
        return;
    /* Only fall back to regular when the family has no bold face registered;
     * bold-capable families and non-stock Helvetica fail safe to stock instead
     * of silently turning thin on a transient build failure. */
    if (st != 0u && !is_custom_helvetica(family) && !custom_family_has_bold(family))
        try_build_ft_face(built, family, sz, 0u);
}

static uint32_t select_font_cache_slot(const char *family)
{
    uint32_t fam_count = 0;
    uint32_t fam_oldest_idx = 0;
    uint32_t fam_oldest_stamp = 0xffffffffu;
    uint32_t free_idx = FONT_CACHE_SLOTS;
    uint32_t any_oldest_idx = 0;
    uint32_t any_oldest_stamp = 0xffffffffu;

    for (uint32_t i = 0; i < FONT_CACHE_SLOTS; i++) {
        if (!font_cache[i].valid) {
            if (free_idx == FONT_CACHE_SLOTS)
                free_idx = i;
            continue;
        }
        if (font_cache[i].stamp < any_oldest_stamp) {
            any_oldest_stamp = font_cache[i].stamp;
            any_oldest_idx = i;
        }
        if (!strcmp(font_cache[i].family, family)) {
            fam_count++;
            if (font_cache[i].stamp < fam_oldest_stamp) {
                fam_oldest_stamp = font_cache[i].stamp;
                fam_oldest_idx = i;
            }
        }
    }
    if (fam_count >= FONT_CACHE_PER_FAMILY)
        return fam_oldest_idx;
    if (free_idx < FONT_CACHE_SLOTS)
        return free_idx;
    return any_oldest_idx;
}

static uint32_t on_set_font(uint32_t ctx, uint32_t font_ptr, const void *next)
{
    if (in_set_font || !font_ptr || !active_family[0])
        return api->hook_next(next, ctx, font_ptr, 0, 0, 0, 0);

    const uint32_t *f = (const uint32_t *)(uintptr_t)font_ptr;
    const uint32_t *original = f;
    uint32_t raw_face = f[0] & ~1u;
    void *face = (void *)(uintptr_t)raw_face;
    if (!face)
        return api->hook_next(next, ctx, font_ptr, 0, 0, 0, 0);

    /* A split preview may replay the handle from the previous theme.
     * Reuse its requested metrics, but resolve the new family. */
    uint32_t sz = 0;
    uint8_t st = 0;
    for (uint32_t i = 0; i < FONT_CACHE_SLOTS; i++) {
        const struct font_cache_entry *entry = &font_cache[i];
        if (!entry->valid || (entry->handle[0] & ~1u) != raw_face)
            continue;
        if (!strcmp(entry->family, active_family))
            return api->hook_next(next, ctx, font_ptr, 0, 0, 0, 0);
        original = entry->original;
        sz = entry->size;
        st = entry->style;
        break;
    }
    if (!sz) {
        sz = RV_FIELD(face, FontFace_size, uint32_t);
        st = RV_FIELD(face, FontFace_style, uint8_t) & 3u;
    }
    if (is_custom_helvetica(active_family))
        st = (uint8_t)(st | 1u);
    if (sz < 6u || sz > 240u)
        return api->hook_next(next, ctx, font_ptr, 0, 0, 0, 0);
    if (sz < 24u) {
        int16_t asc = RV_FIELD(face, 0x52, int16_t);
        int16_t desc = RV_FIELD(face, 0x54, int16_t);
        int32_t px = (asc > 0 ? asc : 0) + (desc > 0 ? desc : 0);
        sz = (px >= 8 && px <= 48) ? (uint32_t)((px * 720) / 163) : (sz * 44u / 10u);
    }
    /* Scale down large timer/display fonts (>= ~26 px) so wider Lato digits
     * fit inside Stopwatch (both split-screen and full-screen) without clipping
     * the tenths/milliseconds off the right edge. */
    if (sz >= 115u)
        sz = (sz * 78u) / 100u;

    for (uint32_t i = 0; i < FONT_CACHE_SLOTS; i++) {
        if (font_cache[i].valid && font_cache[i].size == (uint16_t)sz &&
            font_cache[i].style == st && !strcmp(font_cache[i].family, active_family)) {
            font_cache[i].stamp = ++font_cache_stamp;
            if (font_cache[i].handle[0])
                return api->hook_next(next, ctx, (uint32_t)(uintptr_t)font_cache[i].handle, 0, 0, 0, 0);
            return api->hook_next(next, ctx, font_ptr, 0, 0, 0, 0);
        }
    }

    /* Never trigger synchronous FAT32 font reads while USB disk mode is pending/active;
     * RAM cache hits above continue normally, cache misses fall back to stock. */
    if (disk_mode_pending_or_active())
        return api->hook_next(next, ctx, font_ptr, 0, 0, 0, 0);

    uint32_t built[2];
    in_set_font = 1;
    build_and_cache_ft_font(built, active_family, sz, st);
    in_set_font = 0;

    uint32_t slot = select_font_cache_slot(active_family);
    size_t fn = strlen(active_family);
    if (fn >= sizeof font_cache[slot].family)
        fn = sizeof font_cache[slot].family - 1;
    memcpy(font_cache[slot].family, active_family, fn);
    font_cache[slot].family[fn] = '\0';
    font_cache[slot].size = (uint16_t)sz;
    font_cache[slot].style = st;
    font_cache[slot].stamp = ++font_cache_stamp;
    font_cache[slot].original[0] = original[0];
    font_cache[slot].original[1] = original[1];
    font_cache[slot].handle[0] = built[0];
    font_cache[slot].handle[1] = built[1];
    font_cache[slot].valid = 1;

    if (built[0])
        return api->hook_next(next, ctx, (uint32_t)(uintptr_t)font_cache[slot].handle, 0, 0, 0, 0);
    return api->hook_next(next, ctx, font_ptr, 0, 0, 0, 0);
}

/* A retained TextView can skip SetFont when its layout is reused. Resolve
 * the original Apple handle before layout, including on return to Classic. */
void ui_effects_refresh_text_font(void *context)
{
    if (!context || in_set_font)
        return;
    const uint32_t *font = (const uint32_t *)((uint8_t *)context + GraphicsContext_font);
    uint32_t face = font[0] & ~1u;
    if (!face)
        return;
    if (font_bound && face == last_active_face)
        return;
    if (!font_bound && !(stale_face_bits & face_bit(face)))
        return;
    for (unsigned i = 0; i < FONT_CACHE_SLOTS; i++) {
        const struct font_cache_entry *entry = &font_cache[i];
        if (entry->valid && (entry->handle[0] & ~1u) == face) {
            if (strcmp(entry->family, active_family))
                GraphicsContext_SetFont(context, entry->original);
            else if (font_bound)
                last_active_face = face;
            return;
        }
    }
    if (font_bound && active_family[0])
        GraphicsContext_SetFont(context, font);
}

static uint32_t on_text_draw(uint32_t view, uint32_t text, uint32_t arg, const void *next)
{
    if (view)
        ui_effects_refresh_text_font((uint8_t *)(uintptr_t)view + TextView_context);
    return api->hook_next(next, view, text, arg, 0, 0, 0);
}

/* Compute deterministic frosted glass surface color from the theme background
 * so repeated dirty-rect redraws (moving sliders, scrolling lists) never
 * re-blend over prior frames, preventing ghosting, brightening, and blurry text. */
static void glass_surface_rgb(int dark, uint32_t a, uint32_t tr, uint32_t tg, uint32_t tb,
                              uint8_t *or_, uint8_t *og_, uint8_t *ob_)
{
    const uint8_t *base = style_color(RVT_ROLE_BACKGROUND);
    uint32_t br = base[0], bg = base[1], bb = base[2];
    if (dark && br < 14u && bg < 14u && bb < 16u) {
        br = 12u; bg = 14u; bb = 18u;
    }
    uint32_t inv = 256u - a;
    *or_ = (uint8_t)((br * inv + tr * a) >> 8);
    *og_ = (uint8_t)((bg * inv + tg * a) >> 8);
    *ob_ = (uint8_t)((bb * inv + tb * a) >> 8);
}

/* Draw a frosted Liquid Glass rounded capsule/panel directly onto `ctx`'s
 * RGB565 or BGRA8888 surface (supports true semicircular radii up to 24 px).
 * Uses deterministic scanline fills (respecting clip rect) so moving sliders
 * and scrolling lists never accumulate alpha or ghost on partial redraws. */
void ui_effects_draw_glass_panel(void *ctx, int32_t top, int32_t left, int32_t bottom,
                                 int32_t right, int32_t radius)
{
    if (!ctx || bottom <= top + 8 || right <= left + 8)
        return;
    const uint8_t *bmp = RV_FIELD(ctx, GraphicsContext_bitmap, const uint8_t *);
    if (!bmp)
        return;
    uint16_t raw_fmt = RV_FIELD(bmp, Bitmap_format, uint16_t);
    int swapped = (raw_fmt & BMapFormat_ByteSwapped) != 0;
    uint16_t base_fmt = (uint16_t)(raw_fmt & ~BMapFormat_ByteSwapped);
    int is_565 = (base_fmt == BMapFormat_RGB565);
    int is_8888 = (base_fmt == BMapFormat_BGRA8888);
    if (!is_565 && !is_8888)
        return;
    uint8_t *pixels = RV_FIELD(bmp, Bitmap_pixels, uint8_t *);
    uint32_t stride = RV_FIELD(bmp, Bitmap_stride, uint32_t);
    if (!pixels || (is_565 && (stride & 1u)) || (is_8888 && (stride & 3u)))
        return;

    const int32_t *bb = (const int32_t *)(bmp + Bitmap_bounds);
    int32_t ox = RV_FIELD(ctx, GraphicsContext_origin_x, int32_t);
    int32_t oy = RV_FIELD(ctx, GraphicsContext_origin_y, int32_t);
    int32_t py0 = top + oy;
    int32_t px0 = left + ox;
    int32_t py1 = bottom + oy;
    int32_t px1 = right + ox;
    int32_t ph = py1 - py0;
    int32_t pw = px1 - px0;
    int32_t r = radius;
    if (r > ph / 2)
        r = ph / 2;
    if (r > pw / 2)
        r = pw / 2;
    if (r > 24)
        r = 24;

    const int *insets = get_corner_insets(r);

    int32_t ct = RV_FIELD(ctx, GraphicsContext_clip_top, int32_t);
    int32_t cl = RV_FIELD(ctx, GraphicsContext_clip_left, int32_t);
    int32_t cb = RV_FIELD(ctx, GraphicsContext_clip_bottom, int32_t);
    int32_t cr = RV_FIELD(ctx, GraphicsContext_clip_right, int32_t);

    int32_t cy0 = py0 < bb[0] ? bb[0] : py0;
    int32_t cy1 = py1 > bb[2] ? bb[2] : py1;
    int32_t clip_x0 = bb[1];
    int32_t clip_x1 = bb[3];
    if (cb > ct && cr > cl) {
        if (cy0 < ct) cy0 = ct;
        if (cy1 > cb) cy1 = cb;
        if (clip_x0 < cl) clip_x0 = cl;
        if (clip_x1 > cr) clip_x1 = cr;
    }
    if (cy0 >= cy1 || clip_x0 >= clip_x1)
        return;

    int dark = style_dark();
    uint32_t tint_r = dark ? 190u : 255u;
    uint32_t tint_g = dark ? 214u : 255u;
    uint32_t tint_b = dark ? 240u : 255u;
    uint32_t inv_ph = (uint32_t)(65536 / (ph > 1 ? ph : 1));

    for (int32_t y = cy0; y < cy1; y++) {
        int32_t row = y - py0;
        int inset = 0;
        if (row < r)
            inset = insets[row];
        else if (row >= ph - r)
            inset = insets[ph - 1 - row];
        int32_t rx0 = px0 + inset;
        int32_t rx1 = px1 - inset;
        int32_t cx0 = rx0 < clip_x0 ? clip_x0 : rx0;
        int32_t cx1 = rx1 > clip_x1 ? clip_x1 : rx1;
        if (cx0 >= cx1)
            continue;

        uint32_t sheen = (((uint32_t)(ph - 1 - row) * 18u) * inv_ph) >> 16;
        uint32_t fill_a = dark ? (36u + sheen) : (96u + sheen);
        uint32_t rim_a = dark ? (row < ph / 2 ? 128u : 68u) : (row < ph / 2 ? 210u : 120u);
        int is_top = (row == 0);
        int is_bot = (row + 1 == ph);
        int is_inner = (row == 1);

        uint8_t fr, fg, fb, rr, rg, rb;
        if (is_top || is_bot) {
            glass_surface_rgb(dark, rim_a, 255u, 255u, 255u, &fr, &fg, &fb);
        } else {
            glass_surface_rgb(dark, is_inner ? (fill_a + 20u) : fill_a,
                              tint_r, tint_g, tint_b, &fr, &fg, &fb);
        }
        glass_surface_rgb(dark, rim_a, 255u, 255u, 255u, &rr, &rg, &rb);

        uint8_t *row_ptr = pixels + (uint32_t)(y - bb[0]) * stride;
        if (is_565) {
            uint16_t *line = (uint16_t *)row_ptr;
            uint16_t fill_px = pack_565(fr, fg, fb);
            uint16_t rim_px = pack_565(rr, rg, rb);
            if (swapped) {
                fill_px = bswap16(fill_px);
                rim_px = bswap16(rim_px);
            }
            int32_t mid0 = cx0;
            int32_t mid1 = cx1;
            if (!is_top && !is_bot) {
                if (mid0 == rx0) {
                    line[mid0 - bb[1]] = rim_px;
                    mid0++;
                }
                if (mid1 > mid0 && mid1 == rx1) {
                    mid1--;
                    line[mid1 - bb[1]] = rim_px;
                }
            }
            for (int32_t x = mid0; x < mid1; x++)
                line[x - bb[1]] = fill_px;
        } else {
            uint8_t f0 = swapped ? 0xffu : fb;
            uint8_t f1 = swapped ? fr : fg;
            uint8_t f2 = swapped ? fg : fr;
            uint8_t f3 = swapped ? fb : 0xffu;
            uint8_t r0 = swapped ? 0xffu : rb;
            uint8_t r1 = swapped ? rr : rg;
            uint8_t r2 = swapped ? rg : rr;
            uint8_t r3 = swapped ? rb : 0xffu;
            for (int32_t x = cx0; x < cx1; x++) {
                uint8_t *p = row_ptr + (uint32_t)(x - bb[1]) * 4u;
                if (!is_top && !is_bot && (x == rx0 || x + 1 == rx1)) {
                    p[0] = r0; p[1] = r1; p[2] = r2; p[3] = r3;
                } else {
                    p[0] = f0; p[1] = f1; p[2] = f2; p[3] = f3;
                }
            }
        }
    }
}

/* Draw a floating translucent Liquid Glass capsule over hardware YUV video.
 * On BGRA8888 video overlay surfaces, pixels outside the rounded pill are
 * cleared to alpha=0 so live video shows cleanly around the rounded corners,
 * while interior pixels use true per-pixel translucency with a luminous rim. */
void ui_effects_draw_video_glass_pill(void *ctx, int32_t top, int32_t left, int32_t bottom,
                                      int32_t right, int32_t radius)
{
    if (!ctx || bottom <= top + 8 || right <= left + 8)
        return;
    const uint8_t *bmp = RV_FIELD(ctx, GraphicsContext_bitmap, const uint8_t *);
    if (!bmp)
        return;
    uint16_t raw_fmt = RV_FIELD(bmp, Bitmap_format, uint16_t);
    int swapped = (raw_fmt & BMapFormat_ByteSwapped) != 0;
    uint16_t base_fmt = (uint16_t)(raw_fmt & ~BMapFormat_ByteSwapped);
    if (base_fmt != BMapFormat_BGRA8888) {
        ui_effects_draw_glass_panel(ctx, top, left, bottom, right, radius);
        return;
    }
    uint8_t *pixels = RV_FIELD(bmp, Bitmap_pixels, uint8_t *);
    uint32_t stride = RV_FIELD(bmp, Bitmap_stride, uint32_t);
    if (!pixels || (stride & 3u))
        return;

    const int32_t *bb = (const int32_t *)(bmp + Bitmap_bounds);
    int32_t ox = RV_FIELD(ctx, GraphicsContext_origin_x, int32_t);
    int32_t oy = RV_FIELD(ctx, GraphicsContext_origin_y, int32_t);
    int32_t band_y0 = oy;
    int32_t band_y1 = oy + 37;
    int32_t band_x0 = ox;
    int32_t band_x1 = right + ox + (left > 0 ? left : 0);

    int32_t py0 = top + oy;
    int32_t px0 = left + ox;
    int32_t py1 = bottom + oy;
    int32_t px1 = right + ox;
    int32_t ph = py1 - py0;
    int32_t pw = px1 - px0;
    int32_t r = radius;
    if (r > ph / 2) r = ph / 2;
    if (r > pw / 2) r = pw / 2;
    if (r > 24) r = 24;
    const int *insets = get_corner_insets(r);

    int32_t ct = RV_FIELD(ctx, GraphicsContext_clip_top, int32_t);
    int32_t cl = RV_FIELD(ctx, GraphicsContext_clip_left, int32_t);
    int32_t cb = RV_FIELD(ctx, GraphicsContext_clip_bottom, int32_t);
    int32_t cr = RV_FIELD(ctx, GraphicsContext_clip_right, int32_t);

    int32_t cy0 = band_y0 < bb[0] ? bb[0] : band_y0;
    int32_t cy1 = band_y1 > bb[2] ? bb[2] : band_y1;
    int32_t cx0 = band_x0 < bb[1] ? bb[1] : band_x0;
    int32_t cx1 = band_x1 > bb[3] ? bb[3] : band_x1;
    if (cb > ct && cr > cl) {
        if (cy0 < ct) cy0 = ct;
        if (cy1 > cb) cy1 = cb;
        if (cx0 < cl) cx0 = cl;
        if (cx1 > cr) cx1 = cr;
    }
    if (cy0 >= cy1 || cx0 >= cx1)
        return;

    uint32_t inv_ph = (uint32_t)(65536 / (ph > 1 ? ph : 1));
    int half_h = ph > 1 ? ph / 2 : 1;

    for (int32_t y = cy0; y < cy1; y++) {
        uint8_t *row_ptr = pixels + (uint32_t)(y - bb[0]) * stride;
        if (y < py0 || y >= py1) {
            memset(row_ptr + (uint32_t)(cx0 - bb[1]) * 4u, 0, (size_t)(cx1 - cx0) * 4u);
            continue;
        }
        int32_t row = y - py0;
        int inset = 0;
        if (row < r)
            inset = insets[row];
        else if (row >= ph - r)
            inset = insets[ph - 1 - row];
        int32_t rx0 = px0 + inset;
        int32_t rx1 = px1 - inset;

        if (rx0 > cx0) {
            int32_t clear_end = rx0 < cx1 ? rx0 : cx1;
            memset(row_ptr + (uint32_t)(cx0 - bb[1]) * 4u, 0, (size_t)(clear_end - cx0) * 4u);
        }
        if (rx1 < cx1) {
            int32_t clear_start = rx1 > cx0 ? rx1 : cx0;
            memset(row_ptr + (uint32_t)(clear_start - bb[1]) * 4u, 0,
                   (size_t)(cx1 - clear_start) * 4u);
        }

        int32_t ix0 = rx0 > cx0 ? rx0 : cx0;
        int32_t ix1 = rx1 < cx1 ? rx1 : cx1;
        if (ix0 >= ix1)
            continue;

        uint32_t sheen = (row < half_h)
                             ? ((((uint32_t)(half_h - row) * 34u) * inv_ph) >> 15)
                             : 0u;
        int is_top = (row == 0);
        int is_bot = (row + 1 == ph);
        uint8_t fr, fg, fb, fa;
        if (is_top) {
            fr = 248u; fg = 252u; fb = 255u; fa = 212u;
        } else if (is_bot) {
            fr = 220u; fg = 234u; fb = 252u; fa = 112u;
        } else {
            uint32_t t = (row == 1) ? 20u : 0u;
            fr = (uint8_t)(22u + sheen + t);
            fg = (uint8_t)(30u + sheen + t);
            fb = (uint8_t)(44u + sheen + t);
            fa = (uint8_t)(166u + (sheen >> 1));
        }
        uint8_t rr = 244u, rg = 249u, rb = 255u;
        uint8_t ra = (row < half_h) ? 196u : 124u;

        uint8_t f0 = swapped ? fa : fb;
        uint8_t f1 = swapped ? fr : fg;
        uint8_t f2 = swapped ? fg : fr;
        uint8_t f3 = swapped ? fb : fa;
        uint8_t r0 = swapped ? ra : rb;
        uint8_t r1 = swapped ? rr : rg;
        uint8_t r2 = swapped ? rg : rr;
        uint8_t r3 = swapped ? rb : ra;

        for (int32_t x = ix0; x < ix1; x++) {
            uint8_t *p = row_ptr + (uint32_t)(x - bb[1]) * 4u;
            if (!is_top && !is_bot && (x == rx0 || x + 1 == rx1)) {
                p[0] = r0; p[1] = r1; p[2] = r2; p[3] = r3;
            } else {
                p[0] = f0; p[1] = f1; p[2] = f2; p[3] = f3;
            }
        }
    }
}

/* Fill the interior dirty rect of a Glass sub-panel (such as the Cover Flow
 * track list when scrolling) with the matching frosted card surface color so
 * previous scrolled rows are cleanly erased without blurring or ghosting. */
void ui_effects_fill_glass_interior(void *ctx, int32_t top, int32_t left, int32_t bottom,
                                    int32_t right)
{
    if (!ctx || bottom <= top || right <= left)
        return;
    const uint8_t *bmp = RV_FIELD(ctx, GraphicsContext_bitmap, const uint8_t *);
    if (!bmp)
        return;
    uint16_t raw_fmt = RV_FIELD(bmp, Bitmap_format, uint16_t);
    int swapped = (raw_fmt & BMapFormat_ByteSwapped) != 0;
    uint16_t base_fmt = (uint16_t)(raw_fmt & ~BMapFormat_ByteSwapped);
    int is_565 = (base_fmt == BMapFormat_RGB565);
    int is_8888 = (base_fmt == BMapFormat_BGRA8888);
    if (!is_565 && !is_8888)
        return;
    uint8_t *pixels = RV_FIELD(bmp, Bitmap_pixels, uint8_t *);
    uint32_t stride = RV_FIELD(bmp, Bitmap_stride, uint32_t);
    if (!pixels || (is_565 && (stride & 1u)) || (is_8888 && (stride & 3u)))
        return;

    const int32_t *bb = (const int32_t *)(bmp + Bitmap_bounds);
    int32_t ox = RV_FIELD(ctx, GraphicsContext_origin_x, int32_t);
    int32_t oy = RV_FIELD(ctx, GraphicsContext_origin_y, int32_t);
    int32_t y0 = top + oy;
    int32_t x0 = left + ox;
    int32_t y1 = bottom + oy;
    int32_t x1 = right + ox;

    int32_t ct = RV_FIELD(ctx, GraphicsContext_clip_top, int32_t);
    int32_t cl = RV_FIELD(ctx, GraphicsContext_clip_left, int32_t);
    int32_t cb = RV_FIELD(ctx, GraphicsContext_clip_bottom, int32_t);
    int32_t cr = RV_FIELD(ctx, GraphicsContext_clip_right, int32_t);
    if (y0 < bb[0]) y0 = bb[0];
    if (x0 < bb[1]) x0 = bb[1];
    if (y1 > bb[2]) y1 = bb[2];
    if (x1 > bb[3]) x1 = bb[3];
    if (cb > ct && cr > cl) {
        if (y0 < ct) y0 = ct;
        if (x0 < cl) x0 = cl;
        if (y1 > cb) y1 = cb;
        if (x1 > cr) x1 = cr;
    }
    if (y0 >= y1 || x0 >= x1)
        return;

    int dark = style_dark();
    uint8_t fr, fg, fb;
    glass_surface_rgb(dark, dark ? 44u : 104u, dark ? 190u : 255u, dark ? 214u : 255u,
                      dark ? 240u : 255u, &fr, &fg, &fb);

    if (is_565) {
        uint16_t px = pack_565(fr, fg, fb);
        if (swapped)
            px = bswap16(px);
        for (int32_t y = y0; y < y1; y++) {
            uint16_t *line = (uint16_t *)(pixels + (uint32_t)(y - bb[0]) * stride);
            for (int32_t x = x0; x < x1; x++)
                line[x - bb[1]] = px;
        }
    } else {
        uint8_t f0 = swapped ? 0xffu : fb;
        uint8_t f1 = swapped ? fr : fg;
        uint8_t f2 = swapped ? fg : fr;
        uint8_t f3 = swapped ? fb : 0xffu;
        for (int32_t y = y0; y < y1; y++) {
            uint8_t *row_ptr = pixels + (uint32_t)(y - bb[0]) * stride;
            for (int32_t x = x0; x < x1; x++) {
                uint8_t *p = row_ptr + (uint32_t)(x - bb[1]) * 4u;
                p[0] = f0; p[1] = f1; p[2] = f2; p[3] = f3;
            }
        }
    }
}

/* Round the moving right edge of partly filled Glass sliders (Brightness,
 * Volume Limit, Now Playing Progress/Volume). RetailOS clips a single full-length
 * fill rectangle, leaving a square right cut; sampling the empty track just to
 * the right of the fill restores an anti-aliased semicircular end cap. */
static void round_slider_fill_end(void *view, void *ctx, const int32_t *bar)
{
    if (!view || !ctx || !bar || !ui_effects_glass_active())
        return;
    int32_t h = bar[2] - bar[0];
    int32_t w = bar[3] - bar[1];
    int bar_h, y_off;
    if (h >= 24 && w >= 16) {
        bar_h = 6;
        y_off = 8;
    } else if (h >= 7 && w >= 16) {
        bar_h = 7;
        y_off = 0;
    } else {
        return;
    }

    const void *const *vt = RV_FIELD(view, 0, const void *const *);
    if (!vt)
        return;
    int (*get_val)(void *) = (int (*)(void *))vt[ProgressBar_value_method / 4];
    if (!get_val)
        return;
    int val = get_val(view);
    int fw = ProgressBar_FillWidthForValue(view, val, bar);
    if (fw < 4 || fw >= w - 3)
        return;

    const uint8_t *bmp = RV_FIELD(ctx, GraphicsContext_bitmap, const uint8_t *);
    if (!bmp)
        return;
    uint16_t raw_fmt = RV_FIELD(bmp, Bitmap_format, uint16_t);
    int swapped = (raw_fmt & BMapFormat_ByteSwapped) != 0;
    uint16_t base_fmt = (uint16_t)(raw_fmt & ~BMapFormat_ByteSwapped);
    int is_565 = (base_fmt == BMapFormat_RGB565);
    int is_8888 = (base_fmt == BMapFormat_BGRA8888);
    if (!is_565 && !is_8888)
        return;
    uint8_t *pixels = RV_FIELD(bmp, Bitmap_pixels, uint8_t *);
    uint32_t stride = RV_FIELD(bmp, Bitmap_stride, uint32_t);
    if (!pixels || (is_565 && (stride & 1u)) || (is_8888 && (stride & 3u)))
        return;

    const int32_t *bb = (const int32_t *)(bmp + Bitmap_bounds);
    int32_t ox = RV_FIELD(ctx, GraphicsContext_origin_x, int32_t);
    int32_t oy = RV_FIELD(ctx, GraphicsContext_origin_y, int32_t);
    int32_t top = bar[0] + oy + y_off;
    int32_t rx = bar[1] + ox + fw;
    int32_t sample_x = rx + 2;
    if (top < bb[0] || top + bar_h > bb[2] || rx - 3 < bb[1] || sample_x >= bb[3])
        return;

    /* Fill coverage (0..255) for the 3 rightmost columns (rx-3, rx-2, rx-1). */
    static const uint8_t cov7[7][3] = {
        {224, 112, 0},
        {255, 255, 160},
        {255, 255, 255},
        {255, 255, 255},
        {255, 255, 255},
        {255, 255, 160},
        {224, 112, 0},
    };
    static const uint8_t cov6[6][3] = {
        {210, 88, 0},
        {255, 255, 152},
        {255, 255, 255},
        {255, 255, 255},
        {255, 255, 152},
        {210, 88, 0},
    };
    for (int row = 0; row < bar_h; row++) {
        const uint8_t *rcov = bar_h == 7 ? cov7[row] : cov6[row];
        if (rcov[0] == 255 && rcov[1] == 255 && rcov[2] == 255)
            continue;
        uint8_t *row_ptr = pixels + (uint32_t)(top + row - bb[0]) * stride;
        if (is_565) {
            uint16_t *line = (uint16_t *)row_ptr;
            uint16_t bg_raw = line[sample_x - bb[1]];
            uint16_t bg_p = swapped ? bswap16(bg_raw) : bg_raw;
            uint8_t br, bg, bb_c;
            unpack_565(bg_p, &br, &bg, &bb_c);
            for (int c = 0; c < 3; c++) {
                uint8_t a = rcov[c];
                if (a == 255)
                    continue;
                int32_t xi = rx - 3 + c - bb[1];
                if (a == 0) {
                    line[xi] = bg_raw;
                } else {
                    uint16_t fg_p = swapped ? bswap16(line[xi]) : line[xi];
                    uint8_t fr, fg, fb;
                    unpack_565(fg_p, &fr, &fg, &fb);
                    uint32_t r = ((uint32_t)fr * a + (uint32_t)br * (256u - a)) >> 8;
                    uint32_t g = ((uint32_t)fg * a + (uint32_t)bg * (256u - a)) >> 8;
                    uint32_t b = ((uint32_t)fb * a + (uint32_t)bb_c * (256u - a)) >> 8;
                    uint16_t out = pack_565(r, g, b);
                    line[xi] = swapped ? bswap16(out) : out;
                }
            }
        } else {
            const uint8_t *bg_p = row_ptr + (uint32_t)(sample_x - bb[1]) * 4u;
            for (int c = 0; c < 3; c++) {
                uint8_t a = rcov[c];
                if (a == 255)
                    continue;
                uint8_t *dst = row_ptr + (uint32_t)(rx - 3 + c - bb[1]) * 4u;
                if (a == 0) {
                    dst[0] = bg_p[0];
                    dst[1] = bg_p[1];
                    dst[2] = bg_p[2];
                    dst[3] = bg_p[3];
                } else {
                    for (int k = 0; k < 4; k++)
                        dst[k] = (uint8_t)(((uint32_t)dst[k] * a +
                                            (uint32_t)bg_p[k] * (256u - a)) >> 8);
                }
            }
        }
    }
}

static uint32_t on_progress_markers(uint32_t view, uint32_t ctx, uint32_t bar, const void *next)
{
    round_slider_fill_end((void *)(uintptr_t)view, (void *)(uintptr_t)ctx,
                          (const int32_t *)(uintptr_t)bar);
    return api->hook_next(next, view, ctx, bar, 0, 0, 0);
}

static const struct rv_hook text_hook =
    RV_HOOK_FILTER(RV_SITE_TextView_DrawString_entry, on_text_draw);

static const struct rv_hook sel_hook =
    RV_HOOK_FILTER(RV_SITE_SelectionBar_Blit_call, on_selection_bar_blit);
static const struct rv_hook pbar_hook =
    RV_HOOK_FILTER(RV_SITE_ProgressBar_DrawMarkers_slot, on_progress_markers);
static const struct rv_hook pbar8_hook =
    RV_HOOK_FILTER(RV_SITE_ProgressBarStyle8_DrawMarkers_slot, on_progress_markers);
static const struct rv_hook split_hook =
    RV_HOOK_FILTER(RV_SITE_UI_ApplyInstanceResources_entry, on_apply_instance_resources);
static const struct rv_hook font_hook =
    RV_HOOK_FILTER(RV_SITE_GraphicsContext_SetFont_entry, on_set_font);

void ui_effects_set_rounded(int choice)
{
    rounded_choice = (choice >= ROUNDED_THEME && choice <= ROUNDED_OFF) ? choice : ROUNDED_THEME;
    ui_effects_sync();
}

void ui_effects_set_split(int choice)
{
    split_choice = (choice >= SPLIT_THEME && choice <= SPLIT_OFF_5G) ? choice : SPLIT_THEME;
    ui_effects_sync();
}

void ui_effects_set_font(const char *setting_val)
{
    memset(font_setting, 0, sizeof font_setting);
    if (setting_val && setting_val[0]) {
        size_t n = strlen(setting_val);
        if (n >= sizeof font_setting)
            n = sizeof font_setting - 1;
        memcpy(font_setting, setting_val, n);
    }
    ui_effects_sync();
}

void ui_effects_sync(void)
{
    stop_settle();
    int want_round = ui_effects_rounded_active();
    int want_glass = ui_effects_glass_active();
    if (want_round && !sel_bound) {
        if (api->hook_bind(self, &sel_hook) == RV_OK)
            sel_bound = 1;
    } else if (!want_round && sel_bound) {
        api->hook_unbind(self, &sel_hook);
        sel_bound = 0;
    }

    if (want_glass && !pbar_bound) {
        if (api->hook_bind(self, &pbar_hook) == RV_OK) {
            if (api->hook_bind(self, &pbar8_hook) == RV_OK)
                pbar_bound = 1;
            else
                api->hook_unbind(self, &pbar_hook);
        }
    } else if (!want_glass && pbar_bound) {
        api->hook_unbind(self, &pbar8_hook);
        api->hook_unbind(self, &pbar_hook);
        pbar_bound = 0;
    }

    if (RV_HAS(api, coverflow_set_rounded) && api->coverflow_set_rounded) {
        uint8_t cf_r = want_glass ? (21u | 0x80u) : want_round ? 12u : 0u;
        api->coverflow_set_rounded(self, cf_r);
    }

    int want_no_split = ui_effects_no_split_active();
    if (want_no_split && !split_bound) {
        if (api->hook_bind(self, &split_hook) == RV_OK)
            split_bound = 1;
    } else if (!want_no_split && split_bound) {
        api->hook_unbind(self, &split_hook);
        split_bound = 0;
    }

    resolve_active_family();
    last_active_face = 0;
    stale_face_bits = 0;
    for (unsigned i = 0; i < FONT_CACHE_SLOTS; i++)
        if (font_cache[i].valid && strcmp(font_cache[i].family, active_family))
            stale_face_bits |= face_bit(font_cache[i].handle[0]);
    int want_font = active_family[0] != '\0';
    if ((want_font || stale_face_bits) && !text_bound)
        text_bound = api->hook_bind(self, &text_hook) == RV_OK;
    if (want_font && !font_bound) {
        if (api->hook_bind(self, &font_hook) == RV_OK)
            font_bound = 1;
    } else if (!want_font && font_bound) {
        api->hook_unbind(self, &font_hook);
        font_bound = 0;
    }
}

void ui_effects_unload(void)
{
    stop_settle();
    if (sel_bound) {
        api->hook_unbind(self, &sel_hook);
        sel_bound = 0;
    }
    if (pbar_bound) {
        api->hook_unbind(self, &pbar8_hook);
        api->hook_unbind(self, &pbar_hook);
        pbar_bound = 0;
    }
    if (split_bound) {
        api->hook_unbind(self, &split_hook);
        split_bound = 0;
    }
    if (text_bound) {
        api->hook_unbind(self, &text_hook);
        text_bound = 0;
    }
    if (font_bound) {
        api->hook_unbind(self, &font_hook);
        font_bound = 0;
    }
    if (RV_HAS(api, coverflow_set_rounded) && api->coverflow_set_rounded)
        api->coverflow_set_rounded(self, 0u);
    clear_font_cache();
    active_family[0] = '\0';
}

/* --- Font Picker Dynamic List Screen --- */

void font_picker_opened(const struct rv_context *ctx)
{
    (void)ctx;
    ui_effects_rescan_fonts();
    api->ui_refresh(self, "font");
}

uint32_t font_picker_count(const struct rv_context *ctx)
{
    (void)ctx;
    return 2u + custom_font_count;
}

const char *font_picker_row(const struct rv_context *ctx, uint32_t index, const char **detail)
{
    (void)ctx;
    if (index == 0u) {
        *detail = !font_setting[0] ? "Active" : "";
        return "Theme Default";
    }
    if (index == 1u) {
        *detail = !strcmp(font_setting, "stock") ? "Active" : "";
        return "Stock (Helvetica)";
    }
    uint32_t ci = index - 2u;
    if (ci < custom_font_count) {
        *detail = !strcmp(font_setting, custom_fonts[ci]) ? "Active" : "";
        return display_family_name(custom_fonts[ci]);
    }
    *detail = "";
    return "";
}

int font_picker_select(const struct rv_context *ctx, uint32_t index)
{
    (void)ctx;
    const char *val = "";
    if (index == 1u)
        val = "stock";
    else if (index >= 2u && (index - 2u) < custom_font_count)
        val = custom_fonts[index - 2u];
    api->setting_write(self, KEY_FONT, RV_SETTING_TYPE_STRING, val, (uint32_t)strlen(val));
    ui_effects_set_font(val);
    api->ui_refresh(self, "font");
    api->ui_refresh(self, "appearance");
    api->ui_redraw(self);
    return 0;
}
