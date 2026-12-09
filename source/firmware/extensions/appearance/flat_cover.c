/* SPDX-License-Identifier: GPL-3.0-only */

/* Now Playing draws its cover with GLES into a 320 by 240 RGB565 buffer: the
 * tilted, reflected artwork, then smoothed lines along its edges. A flat look
 * copies the artwork's pixels into the buffer instead, face on and unscaled
 * where the stock cover starts, and skips the edge lines. */

#include "flat_cover.h"
#include "ext.h"
#include "osos-2.0.5.h"
#include "rv_sites.h"
#include "rv_ui.h"
#include "rvt.h"
#include "style.h"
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
    return flat_cover_enabled();
}

static const struct rv_hook flat_cover_hooks[3] = {
    RV_HOOK_FILTER(RV_SITE_GLAlbumArtView_Draw_slot, flat_cover_view_draw),
    RV_HOOK_FILTER(RV_SITE_AlbumArt_RendererDraw_call, flat_cover_renderer_draw),
    RV_HOOK_FILTER(RV_SITE_AlbumArt_EdgeLines_call, flat_cover_edge_lines),
};

void flat_cover_sync(void)
{
    int want = choice == FLAT_COVERS_ON ||
               (choice == FLAT_COVERS_THEME && (style_flags() & RVT_FLAG_FLAT_NOW_PLAYING));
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
    for (int row = 0; row < ART_SIZE; row++, target += TARGET_WIDTH)
        for (int column = 0; column < ART_SIZE; column++)
            target[column] = *pixels++;
    return 0;
}

uint32_t flat_cover_edge_lines(uint32_t buffer, const void *next)
{
    return flat() ? 0 : api->hook_next(next, buffer, 0, 0, 0, 0, 0);
}
