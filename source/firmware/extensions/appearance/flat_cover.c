/* SPDX-License-Identifier: GPL-3.0-only */

/* Now Playing draws its cover with GLES into a 320 by 240 RGB565 buffer: the
 * tilted, reflected artwork, then smoothed lines along its edges. A flat look
 * copies the artwork's pixels into the buffer instead, face on and unscaled
 * where the stock cover starts, and skips the edge lines. */

#include "flat_cover.h"
#include "ext.h"
#include "osos-2.0.5.h"
#include "rv_libc.h"
#include "rv_sites.h"
#include "rv_ui.h"
#include "rvt.h"
#include "style.h"
#include "ui_effects.h"
#include <stddef.h>

enum { TARGET_WIDTH = 320, ART_SIZE = 128, ART_STRIDE = ART_SIZE * 2, FLAT_X = 18, FLAT_Y = 38 };

#define FLAT_COVER_SERVICE_MAGIC 0x464c4331u /* "FLC1" */

struct flat_cover_service {
    uint32_t magic;
    int (*is_enabled)(void);
};

const char *const flat_cover_labels[3] = {"Theme", "On", "Off"};
static int choice;
static unsigned flat_bound;
static void *drawing_view; /* the album art view inside its draw, where the renderer is called */

static const struct flat_cover_service *flat_cover_ext_service(void)
{
    if (!api || !RV_HAS(api, extension_service) || !api->extension_service)
        return NULL;
    const struct flat_cover_service *svc =
        (const struct flat_cover_service *)api->extension_service("flat-cover");
    return (svc && svc->magic == FLAT_COVER_SERVICE_MAGIC) ? svc : NULL;
}

int flat_cover_enabled(void)
{
    if (choice == FLAT_COVERS_ON)
        return 1;
    if (choice == FLAT_COVERS_OFF)
        return 0;
    const struct flat_cover_service *svc = flat_cover_ext_service();
    if (svc && svc->is_enabled && !svc->is_enabled())
        return 0;
    return (style_flags() & RVT_FLAG_FLAT_NOW_PLAYING) != 0;
}

static int flat(void)
{
    return flat_cover_enabled() || ui_effects_rounded_active();
}

static const struct rv_hook flat_cover_hooks[3] = {
    RV_HOOK_FILTER(RV_SITE_GLAlbumArtView_Draw_slot, flat_cover_view_draw),
    RV_HOOK_FILTER(RV_SITE_AlbumArt_RendererDraw_call, flat_cover_renderer_draw),
    RV_HOOK_FILTER(RV_SITE_AlbumArt_EdgeLines_call, flat_cover_edge_lines),
};

void flat_cover_sync(void)
{
    int want = flat();
    if (want) {
        while (flat_bound < 3u && api->hook_bind(self, &flat_cover_hooks[flat_bound]) == RV_OK)
            flat_bound++;
        if (flat_bound == 3u)
            return;
    }
    while (flat_bound)
        api->hook_unbind(self, &flat_cover_hooks[--flat_bound]);
    drawing_view = NULL;
}

void flat_cover_set(int value)
{
    choice = (value >= FLAT_COVERS_THEME && value <= FLAT_COVERS_OFF) ? value : FLAT_COVERS_THEME;
    flat_cover_sync();
}

void flat_cover_unload(void)
{
    choice = FLAT_COVERS_THEME;
    while (flat_bound)
        api->hook_unbind(self, &flat_cover_hooks[--flat_bound]);
    drawing_view = NULL;
}

uint32_t flat_cover_view_draw(uint32_t view, uint32_t argument, uint32_t clip, const void *next)
{
    drawing_view = (void *)view;
    uint32_t result = api->hook_next(next, view, argument, clip, 0, 0, 0);
    drawing_view = NULL;
    return result;
}

/* The stock cover is a 128 by 128 RGB565 bitmap with packed rows; any other
 * image keeps the stock drawing. */
static int copyable(const uint8_t *image)
{
    const int32_t *bounds = (const int32_t *)(image + Bitmap_bounds);
    return RV_FIELD(image, Bitmap_format, uint16_t) == BMapFormat_RGB565 &&
           RV_FIELD(image, Bitmap_stride, uint32_t) == ART_STRIDE &&
           bounds[2] - bounds[0] == ART_SIZE && bounds[3] - bounds[1] == ART_SIZE;
}

uint32_t flat_cover_renderer_draw(uint32_t renderer, const void *next)
{
    if (!flat() || !drawing_view)
        return api->hook_next(next, renderer, 0, 0, 0, 0, 0);
    const uint8_t *image = GLAlbumArtView_GetImage(drawing_view);
    void *buffer = NULL;
    if (image)
        GameGraphics_GetCurrentPixelBuffer(&buffer);
    if (!image || !buffer || !copyable(image))
        return api->hook_next(next, renderer, 0, 0, 0, 0, 0);
    const uint16_t *pixels = RV_FIELD(image, Bitmap_pixels, const uint16_t *);
    uint16_t *target = (uint16_t *)buffer + FLAT_Y * TARGET_WIDTH + FLAT_X;
    int rounded = ui_effects_rounded_active();
    int glass = ui_effects_glass_active();
    int smooth = ui_effects_smooth_edges();
    if (!rounded) {
        for (int row = 0; row < ART_SIZE; row++, target += TARGET_WIDTH)
            for (int column = 0; column < ART_SIZE; column++)
                target[column] = *pixels++;
        return 0;
    }

    /* 12 px rounded corners with anti-aliased corner rim and optional Liquid Glass border.
     * Bulk-copy interior spans with memcpy instead of checking per-pixel edges 16,384 times. */
    static const uint8_t corner_in[12] = {9, 7, 5, 4, 3, 2, 2, 1, 1, 1, 0, 0};
    for (int row = 0; row < ART_SIZE; row++, target += TARGET_WIDTH, pixels += ART_SIZE) {
        int inset = 0;
        if (row < 12)
            inset = corner_in[row];
        else if (row >= ART_SIZE - 12)
            inset = corner_in[ART_SIZE - 1 - row];
        int x0 = inset;
        int x1 = ART_SIZE - inset;
        if (row == 0 || row + 1 == ART_SIZE) {
            for (int col = x0; col < x1; col++) {
                uint16_t px = pixels[col];
                if (glass && smooth) {
                    uint32_t r = ((px >> 11) & 31u) << 3;
                    uint32_t g = ((px >> 5) & 63u) << 2;
                    uint32_t b = (px & 31u) << 3;
                    uint32_t boost = (row == 0) ? 140u : 80u;
                    r += ((255u - r) * boost) >> 8;
                    g += ((255u - g) * boost) >> 8;
                    b += ((255u - b) * boost) >> 8;
                    target[col] = (uint16_t)(((r & 0xf8u) << 8) | ((g & 0xfcu) << 3) | (b >> 3));
                } else {
                    target[col] = px;
                }
            }
            continue;
        }
        int mid_count = x1 - x0 - 2;
        if (mid_count > 0)
            memcpy(target + x0 + 1, pixels + x0 + 1, (size_t)mid_count * 2u);
        for (int side = 0; side < 2; side++) {
            int col = side == 0 ? x0 : x1 - 1;
            uint16_t px = pixels[col];
            if (glass && smooth) {
                uint32_t r = ((px >> 11) & 31u) << 3;
                uint32_t g = ((px >> 5) & 63u) << 2;
                uint32_t b = (px & 31u) << 3;
                uint32_t boost = (row < ART_SIZE / 2 || side == 0) ? 140u : 80u;
                r += ((255u - r) * boost) >> 8;
                g += ((255u - g) * boost) >> 8;
                b += ((255u - b) * boost) >> 8;
                target[col] = (uint16_t)(((r & 0xf8u) << 8) | ((g & 0xfcu) << 3) | (b >> 3));
            } else if (smooth && inset > 0) {
                target[col] = (uint16_t)(((px & 0xf7deu) + (target[col] & 0xf7deu)) >> 1);
            } else {
                target[col] = px;
            }
        }
    }
    return 0;
}

uint32_t flat_cover_edge_lines(uint32_t buffer, const void *next)
{
    return flat() ? 0 : api->hook_next(next, buffer, 0, 0, 0, 0, 0);
}
