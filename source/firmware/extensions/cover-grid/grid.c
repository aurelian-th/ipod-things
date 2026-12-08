/* SPDX-License-Identifier: GPL-3.0-only */

/* The grid canvas: covers from Cover Flow's artwork session downscaled into a
 * cache of the visible cells, the selected one lifted over its neighbours, a
 * caption strip on the Now Playing status bar's art, the stock scrollbar while
 * the grid scrolls, and Center opening a Cover Flow-style album track popup
 * modal over the dimmed grid. */

#include "geometry.h"
#include "scale.h"
#include "shared.h"
#include "osos-2.0.5.h"
#include "rv_api.h"
#include "rv_canvas.h"
#include "rv_libc.h"
#include "rv_media.h"
#include "rv_ui.h"
#include <stddef.h>

enum {
    CACHE_SLOTS = GRID_VISIBLE_COVERS,
    PLACEHOLDER = CACHE_SLOTS, /* Cover Flow's no-artwork cover, after the album slots */
    /* Downscales per draw; covers loaded beyond it follow with the next. */
    SCALES_PER_DRAW = 4,
    /* Rows of the lifted cover filtered per blit. */
    LIFT_STRIP = 8,
    /* Pixels the lifted cover's edge and shadow reach beyond it. */
    DECOR = GRID_EDGE + GRID_SHADOW + 1,
    /* The hairline inside each cover's edge: the text colour at 15 %, so a cover
     * stays distinct from a background of its own tone. */
    HAIRLINE_ALPHA = 38,
    /* An empty tile: the background 11 % toward the text. */
    TILE_WEIGHT = 28,
    CAPTION_INSET = 8,
    /* The bar's art is this tall; the grid shows GRID_CAPTION of it and the
     * rest falls below the screen. The caption is centred on the whole of it,
     * as the stock bar's title is. */
    CAPTION_ART_ROWS = 24,
    SCROLLBAR_HOLD_MS = 1500,
    SCROLLBAR_FADE_MS = 500,
    SCROLLBAR_TICK_MS = 50,
    MARQUEE_TICK_MS = 40,
    MARQUEE_HOLD_TICKS = 25,
    MARQUEE_GAP = 40,
    IDLE_MS = 1000,
    /* After the session starts or the grid scrolls, cells still showing the
     * placeholder are checked this often, this many times, for a cover the
     * session holds without having reported it. */
    POLL_MS = 100,
    POLL_TICKS = 30,
};

static const uint8_t shadow_alpha[GRID_SHADOW] = {72, 38, 14};
#define SHADOW 0x000000u
#define CAPTION_INK 0xffffffffu /* the status bar's title on its black art */

/* A downscaled cover as a BMap, keyed by artwork id (0: empty); the slots are
 * replaced least recently drawn first. Variable-sized bmap payload follows. */
struct cover_slot {
    uint32_t artwork, used;
    uint32_t bmap[];
};

/* One song inside the album popup modal; allocated only while the modal is open. */
struct modal_track {
    struct MediaEntry *entry;
    uint32_t duration_ms;
    uint16_t disc_num;
    uint16_t track_num;
    char title[64];
};

struct album_modal {
    char album[96];
    char artist[96];
    int count;
    int selected;
    int top;
    struct modal_track tracks[];
};

static const struct rv_api *api;
static rv_extension_handle self;

static struct {
    struct grid_link *link;
    struct grid_layout layout;
    uint32_t slot_bytes;
    uint8_t *cache;
    void *session; /* Cover Flow's artwork session: its worker reads covers from disk */
    struct album_modal *modal; /* NULL when popup modal is closed */
    uint32_t clock;
    rv_color hairline; /* the text colour baked into the cache */
    int width, height; /* the canvas, and the covers' area above the caption */
    uint32_t late;     /* visible cells whose cover loaded beyond a draw's budget */
    uint32_t waiting;  /* visible cells drawn with the placeholder for want of a cover */
    uint8_t placeholder_ready, drawn, poll_ticks;
    uint8_t covered, idle_ticks; /* Now Playing is above the grid */
    struct rv_timer *late_timer, *scrollbar_timer, *marquee_timer, *idle_timer, *poll_timer;
    uint32_t scrollbar_ms; /* since the last scroll */
    uint8_t scrollbar_alpha;
    char caption[256];
    int caption_width; /* -1 until measured */
    int marquee_offset, marquee_hold;
} grid;

static struct cover_slot *slot_at(unsigned int i)
{
    return (struct cover_slot *)(grid.cache + i * grid.slot_bytes);
}

static void *model(void)
{
    return grid.link->reference ? LibraryModelRef_Get(&grid.link->reference) : NULL;
}

static int count(void)
{
    return grid_album_count(model());
}

static uint32_t artwork_of(int index)
{
    uint8_t *browser = grid_browser(model());
    if (!browser || index < 0 || index >= count())
        return 0;
    const uint8_t *albums = RV_FIELD(browser, MediaBrowser_albums, const uint8_t *);
    return RV_FIELD(albums + index * AlbumGroup_bytes, AlbumGroup_artwork, uint32_t);
}

static const uint8_t *stock_bitmap(uint32_t id)
{
    return ResourceService_GetBitmap(UI_GetResourceService(), id);
}

static int bmap_height(const uint8_t *bmap)
{
    const int32_t *bounds = (const int32_t *)(bmap + BMap_bounds);
    return bounds[2] - bounds[0];
}

static int meets(const struct rv_rect *clip, int x, int y, int width, int height)
{
    return width > 0 && height > 0 && x < clip->x + clip->width && x + width > clip->x &&
           y < clip->y + clip->height && y + height > clip->y;
}

static void invalidate(int x, int y, int width, int height)
{
    struct rv_rect rect = {(int16_t)x, (int16_t)y, (int16_t)width, (int16_t)height};
    api->ui_invalidate_rect(self, &rect);
}

/* Redraws one visible cover, or with `lifted` the area it covers when
 * selected, edge and shadow included. */
static void invalidate_cover(int index, int lifted)
{
    int x, y;
    if (!grid_cell_for(&grid.layout, index, grid.link->top, &x, &y))
        return;
    if (!grid.width) {
        api->ui_invalidate(self);
        return;
    }
    if (!lifted) {
        invalidate(x, y, grid.layout.cover, grid.layout.cover);
        return;
    }
    grid_lift_origin_for(&grid.layout, x, y, grid.width, grid.height, &x, &y);
    invalidate(x - DECOR, y - DECOR, grid.layout.lift_size + 2 * DECOR,
               grid.layout.lift_size + 2 * DECOR);
}

static void stop_timer(struct rv_timer **timer)
{
    if (*timer)
        api->timer_stop(self, *timer);
    *timer = NULL;
}

/* Artwork session */

static void late_fired(void *arg);
static void poll_start(void);

/* The session reports each cover its worker finishes through slot 2 of this
 * listener's vtable, on the UI task; the other slots are never called. The
 * redraw waits for the late-cell timer: an invalidation made while a frame
 * renders is lost. */
static void cover_loaded(void *listener, void *item, int index)
{
    (void)listener;
    (void)item;
    int cell = index - grid.link->top * grid.layout.columns;
    if (cell < 0 || cell >= grid.layout.visible_covers)
        return;
    grid.late |= 1u << cell;
    if (!grid.late_timer)
        grid.late_timer = api->timer_start(self, 1, 0, late_fired, NULL);
}

static const uintptr_t listener_vtable[3] = {0, 0, (uintptr_t)cover_loaded};
static const uintptr_t *const listener = listener_vtable;

/* Cover Flow's activation: listen, choose the 128 px format, follow the
 * current music query, centre on the first visible album (the window reaches
 * a few albums behind its centre and well past the visible rows ahead), then
 * start the worker. */
static void start_session(void)
{
    void *block = api->alloc(self, ArtworkSession_bytes);
    if (!block)
        return;
    grid.session = ArtworkSession_Construct(block, "CoverGrid");
    ArtworkSession_Attach(grid.session, (void *)&listener);
    ArtworkSession_SetFormat(grid.session, ArtworkFormat_Cover128);
    ArtworkSession_BindQuery(grid.session);
    ArtworkSession_Center(grid.session, 1, grid.link->top * grid.layout.columns);
    ArtworkSession_Start(grid.session);
    poll_start();
}

static void release_session(void)
{
    if (grid.session) {
        ArtworkSession_Stop(grid.session);
        ArtworkSession_Destroy(grid.session);
        api->free(self, grid.session);
    }
    grid.session = NULL;
}

/* The session's 128 px RGB565 pixels for an album once its worker has loaded
 * them; never waits. */
static const uint8_t *session_cover(int index)
{
    uint32_t image[10];
    uint8_t found = 0;
    if (!grid.session || index < 0)
        return NULL;
    PlaybackArtwork_GetImage(grid.session, image, index, &found, ArtworkFormat_Cover128);
    return found ? (const uint8_t *)image[0] : NULL;
}

/* Cover Flow's placeholder cover's pixels and row bytes, or NULL when the
 * resource is not the 128 px RGB565 bitmap expected. */
static const uint8_t *placeholder_source(uint32_t *row_bytes)
{
    const uint8_t *bmap = stock_bitmap(RES_CoverFlow_Proxy_Image);
    if (!bmap || *(const uint16_t *)(bmap + BMap_format) != BMapFormat_RGB565)
        return NULL;
    const int32_t *bounds = (const int32_t *)(bmap + BMap_bounds);
    *row_bytes = *(const uint16_t *)(bmap + BMap_stride);
    if (bounds[2] - bounds[0] != SCALE_SOURCE || bounds[3] - bounds[1] != SCALE_SOURCE ||
        *row_bytes < SCALE_SOURCE * 2)
        return NULL;
    return bmap + BMap_payload;
}

/* Cache */

static void release_cache(void)
{
    api->free(self, grid.cache);
    grid.cache = NULL;
    grid.late = 0;
    grid.waiting = 0;
}

static void empty_cache(void)
{
    for (unsigned int i = 0; i <= (unsigned int)grid.layout.visible_covers; i++)
        slot_at(i)->artwork = 0;
    grid.placeholder_ready = 0;
    grid.clock = 0;
}

/* `color` at alpha/255 over an RGB565 pixel. */
static uint16_t blend565(uint16_t pixel, rv_color color, uint32_t alpha)
{
    uint32_t r = (pixel >> 11) << 3 | pixel >> 13;
    uint32_t g = (pixel >> 5 & 0x3f) << 2 | (pixel >> 9 & 3);
    uint32_t b = (pixel & 0x1f) << 3 | (pixel >> 2 & 7);
    uint32_t over = 255 - alpha;
    r = (r * over + (color >> 16 & 0xff) * alpha + 127) / 255;
    g = (g * over + (color >> 8 & 0xff) * alpha + 127) / 255;
    b = (b * over + (color & 0xff) * alpha + 127) / 255;
    return (uint16_t)((r >> 3) << 11 | (g >> 2) << 5 | b >> 3);
}

/* A whole cover at grid size into a slot, with the hairline inside its edge. */
static void downscale(struct cover_slot *slot, const uint8_t *pixels, uint32_t row_bytes)
{
    int side = grid.layout.cover;
    int pitch = RV_CANVAS_BMAP_PITCH(side);
    int last = side - 1;
    uint16_t *out = rv_canvas_bmap(slot->bmap, side, side);
    struct scale scale;
    scale_init(&scale, side);
    for (int y = 0; y < side; y++)
        scale_row(out + y * pitch, &scale, pixels, row_bytes, y, 0, side);
    for (int i = 0; i < side; i++) {
        out[i] = blend565(out[i], grid.hairline, HAIRLINE_ALPHA);
        out[last * pitch + i] = blend565(out[last * pitch + i], grid.hairline, HAIRLINE_ALPHA);
    }
    for (int y = 1; y < last; y++) {
        out[y * pitch] = blend565(out[y * pitch], grid.hairline, HAIRLINE_ALPHA);
        out[y * pitch + last] = blend565(out[y * pitch + last], grid.hairline, HAIRLINE_ALPHA);
    }
}

static struct cover_slot *placeholder(void)
{
    if (!grid.cache)
        return NULL;
    struct cover_slot *slot = slot_at((unsigned int)grid.layout.visible_covers);
    if (!grid.placeholder_ready) {
        uint32_t row_bytes;
        const uint8_t *pixels = placeholder_source(&row_bytes);
        if (!pixels)
            return NULL;
        downscale(slot, pixels, row_bytes);
        grid.placeholder_ready = 1;
    }
    return slot;
}

/* The album's slot, downscaling its cover while `budget` remains once the
 * session has it; NULL draws the placeholder, with `late` set when the cover
 * is there but the budget was spent. */
static struct cover_slot *cover(int index, int *budget, int *late)
{
    uint32_t artwork = artwork_of(index);
    if (!grid.cache || !artwork)
        return NULL;
    struct cover_slot *victim = slot_at(0);
    for (unsigned int i = 0; i < (unsigned int)grid.layout.visible_covers; i++) {
        struct cover_slot *slot = slot_at(i);
        if (slot->artwork == artwork) {
            slot->used = ++grid.clock;
            return slot;
        }
        if (!slot->artwork || (victim->artwork && slot->used < victim->used))
            victim = slot;
    }
    const uint8_t *pixels = session_cover(index);
    if (!pixels)
        return NULL;
    if (*budget <= 0) {
        *late = 1;
        return NULL;
    }
    (*budget)--;
    downscale(victim, pixels, SCALE_SOURCE * 2);
    victim->artwork = artwork;
    victim->used = ++grid.clock;
    return victim;
}

/* Timers */

/* Covers loaded beyond a draw's budget, and covers the session reported,
 * are redrawn from here, outside any frame. While the popup modal is open,
 * hold pending invalidations so covers do not paint over the dimmed scrim. */
static void late_fired(void *arg)
{
    (void)arg;
    grid.late_timer = NULL;
    if (grid.modal)
        return;
    uint32_t late = grid.late;
    grid.late = 0;
    for (int cell = 0; late; cell++, late >>= 1)
        if (late & 1) {
            int index = grid.link->top * grid.layout.columns + cell;
            invalidate_cover(index, index == grid.link->selected);
        }
}

/* The session reports covers its worker reads from disk; cells still on the
 * placeholder are checked for a while after a start or a scroll in case a
 * cover turned up without a report. */
static void poll_tick(void *arg)
{
    (void)arg;
    if (grid.modal)
        return;
    uint32_t waiting = grid.waiting;
    for (int cell = 0; waiting; cell++, waiting >>= 1) {
        int index = grid.link->top * grid.layout.columns + cell;
        if ((waiting & 1) && session_cover(index)) {
            grid.waiting &= ~(1u << cell);
            invalidate_cover(index, index == grid.link->selected);
        }
    }
    if (!grid.waiting || !--grid.poll_ticks)
        stop_timer(&grid.poll_timer);
}

static void poll_start(void)
{
    grid.poll_ticks = POLL_TICKS;
    if (!grid.poll_timer)
        grid.poll_timer = api->timer_start(self, POLL_MS, 1, poll_tick, NULL);
}

/* Like the stock lists, the scrollbar shows when the grid scrolls, holds for
 * 1.5 s after the last scroll, then fades out over 0.5 s. */
static uint32_t scrollbar_alpha(void)
{
    if (!grid.scrollbar_timer)
        return 0;
    if (grid.scrollbar_ms < SCROLLBAR_HOLD_MS)
        return 255;
    if (grid.scrollbar_ms >= SCROLLBAR_HOLD_MS + SCROLLBAR_FADE_MS)
        return 0;
    return 255 - (grid.scrollbar_ms - SCROLLBAR_HOLD_MS) * 255 / SCROLLBAR_FADE_MS;
}

static void scrollbar_tick(void *arg)
{
    (void)arg;
    grid.scrollbar_ms += SCROLLBAR_TICK_MS;
    uint32_t alpha = scrollbar_alpha();
    if (alpha == grid.scrollbar_alpha)
        return;
    const uint8_t *art = stock_bitmap(RES_System_ScrollbarCenter_Image);
    int width = art ? ((const int32_t *)(art + BMap_bounds))[3] : 0;
    invalidate(grid.width - width, 0, width, grid.height);
    if (!alpha)
        stop_timer(&grid.scrollbar_timer);
}

static void scrollbar_show(void)
{
    grid.scrollbar_ms = 0;
    if (!grid.scrollbar_timer)
        grid.scrollbar_timer = api->timer_start(self, SCROLLBAR_TICK_MS, 1, scrollbar_tick, NULL);
}

/* A caption too long for the strip scrolls across it after a pause and
 * starts over after a gap; one that fits stands still. */
static void marquee_tick(void *arg)
{
    (void)arg;
    if (grid.marquee_hold) {
        grid.marquee_hold--;
        return;
    }
    if (++grid.marquee_offset >= grid.caption_width + MARQUEE_GAP) {
        grid.marquee_offset = 0;
        grid.marquee_hold = MARQUEE_HOLD_TICKS;
    }
    invalidate(0, grid.height, grid.width, GRID_CAPTION);
}

/* While an album's songs cover the grid, its covers are worth keeping for a
 * moment in case the list is left at once, and not worth keeping after that.
 * The core tells a screen when it is pushed and when it closed, but not when
 * another screen covers or uncovers it, so a draw stands in for the latter:
 * the first tick absorbs the frames of the push transition, and a draw in any
 * tick after it means the grid is on top again. Input means the same and is
 * the surer signal, since a grid nobody touches never draws. */
static void idle_tick(void *arg)
{
    (void)arg;
    if (!grid.covered || !grid.idle_ticks++) {
        grid.drawn = 0;
        return;
    }
    if (grid.drawn) {
        grid.covered = 0;
        stop_timer(&grid.idle_timer);
        return;
    }
    release_cache();
    release_session();
    stop_timer(&grid.poll_timer);
    stop_timer(&grid.idle_timer);
}

/* Caption */

/* The album's name, as the stock Albums list shows it. */
static void album_name(void *browser, int index, struct NativeString *out)
{
    struct {
        uint16_t units;
        uint16_t text[255];
    } name;
    name.units = 0;
    MediaBrowser_ReadAlbumName(browser, index, &name.units);
    NativeString_AssignUtf16(out, name.text, name.units < 255 ? name.units : 255);
}

static uint32_t append(uint32_t length, const char *text)
{
    if (!text || length + 1 >= sizeof grid.caption)
        return length;
    return length + rv_copy_utf8(grid.caption + length, sizeof grid.caption - length, text);
}

/* Album and artist read like the stock Albums list: the name, then its
 * subtitle, joined by a dash (the title font has no middle dot). */
static void update_caption(void)
{
    _Alignas(uint32_t) uint8_t storage[NativeString_bytes];
    struct NativeString *string = (struct NativeString *)storage;
    void *library = model();
    int selected = grid.link->selected;
    uint32_t length = 0;
    grid.caption[0] = 0;
    if (library && selected < count()) {
        NativeString_InitEmpty(string);
        album_name(grid_browser(library), selected, string);
        length = append(length, NativeString_GetUtf8(string));
        NativeString_Destroy(string);
        NativeString_InitEmpty(string);
        LibraryBrowser_CopyAlbumArtistSubtitle(library, selected, string);
        const char *artist = NativeString_GetUtf8(string);
        if (artist && *artist) {
            length = append(length, " - ");
            append(length, artist);
        }
        NativeString_Destroy(string);
    }
    grid.caption_width = -1;
    grid.marquee_offset = 0;
    grid.marquee_hold = MARQUEE_HOLD_TICKS;
    stop_timer(&grid.marquee_timer);
    if (grid.width)
        invalidate(0, grid.height, grid.width, GRID_CAPTION);
}

/* Drawing */

static void fill(const struct rv_gfx *g, int x, int y, int width, int height, rv_color color)
{
    struct rv_rect rect = {(int16_t)x, (int16_t)y, (int16_t)width, (int16_t)height};
    if (width > 0 && height > 0)
        g->fill(&rect, color);
}

/* A rectangle's outline `thickness` px wide, inside it. */
static void frame(const struct rv_gfx *g, int x, int y, int width, int height, int thickness,
                  rv_color color)
{
    fill(g, x, y, width, thickness, color);
    fill(g, x, y + height - thickness, width, thickness, color);
    fill(g, x, y + thickness, thickness, height - 2 * thickness, color);
    fill(g, x + width - thickness, y + thickness, thickness, height - 2 * thickness, color);
}

/* Background in the margins and gaps around the covers; the covers and the
 * caption paint the rest. */
static void draw_gaps(const struct rv_gfx *g, const struct rv_rect *clip, rv_color background)
{
    int width = grid.width, height = grid.height;
    if (meets(clip, 0, 0, width, GRID_MARGIN))
        fill(g, 0, 0, width, GRID_MARGIN, background);
    for (int column = 0; column <= grid.layout.columns; column++) {
        int x = column ? GRID_MARGIN + column * grid.layout.pitch - GRID_GAP : 0;
        int gap = !column ? GRID_MARGIN : column == grid.layout.columns ? width - x : GRID_GAP;
        if (meets(clip, x, GRID_MARGIN, gap, height - GRID_MARGIN))
            fill(g, x, GRID_MARGIN, gap, height - GRID_MARGIN, background);
    }
    for (int row = 0; row < grid.layout.visible_rows; row++) {
        int y = GRID_MARGIN + row * grid.layout.pitch + grid.layout.cover;
        int gap = height - y < GRID_GAP ? height - y : GRID_GAP;
        if (meets(clip, 0, y, width, gap))
            fill(g, 0, y, width, gap, background);
    }
}

/* The selected cover, lifted over its neighbours: its shadow, its edge in the
 * selection colour, then its art box-filtered strip by strip from the
 * session's 128 px cover or Cover Flow's placeholder. */
static void draw_lifted(const struct rv_gfx *g, const struct rv_rect *clip, int x, int y,
                        rv_color tile)
{
    int lift_size = grid.layout.lift_size;
    int edge = lift_size + 2 * GRID_EDGE;
    grid_lift_origin_for(&grid.layout, x, y, grid.width, grid.height, &x, &y);
    if (!meets(clip, x - DECOR, y - DECOR, lift_size + 2 * DECOR, lift_size + 2 * DECOR))
        return;
    for (int d = GRID_SHADOW; d >= 1; d--)
        frame(g, x - GRID_EDGE - d, y - GRID_EDGE - d + 1, edge + 2 * d, edge + 2 * d, 1,
              (rv_color)shadow_alpha[d - 1] << 24 | SHADOW);
    frame(g, x - GRID_EDGE, y - GRID_EDGE, edge, edge, GRID_EDGE, g->color(RV_COLOR_HIGHLIGHT));
    uint32_t row_bytes = SCALE_SOURCE * 2;
    const uint8_t *source = session_cover(grid.link->selected);
    if (!source)
        source = placeholder_source(&row_bytes);
    if (!source) {
        fill(g, x, y, lift_size, lift_size, tile);
        return;
    }
    int pitch = RV_CANVAS_BMAP_PITCH(lift_size);
    uint32_t strip[RV_CANVAS_BMAP_BYTES(GRID_MAX_LIFT_SIZE, LIFT_STRIP) / 4];
    uint16_t *pixels = rv_canvas_bmap(strip, lift_size, LIFT_STRIP);
    struct scale scale;
    scale_init(&scale, lift_size);
    for (int first = 0; first < lift_size; first += LIFT_STRIP) {
        int rows = lift_size - first < LIFT_STRIP ? lift_size - first : LIFT_STRIP;
        if (!meets(clip, x, y + first, lift_size, rows))
            continue;
        for (int row = 0; row < rows; row++)
            scale_row(pixels + row * pitch, &scale, source, row_bytes, first + row, 0, lift_size);
        g->bmap_part(x, y + first, strip, rows, 0);
    }
}

/* Caps and a tiled centre, flush with the right edge over the covers. */
static void draw_scrollbar(const struct rv_gfx *g, const struct rv_rect *clip, int albums)
{
    uint32_t alpha = scrollbar_alpha();
    grid.scrollbar_alpha = (uint8_t)alpha;
    if (!alpha)
        return;
    const uint8_t *top = stock_bitmap(RES_System_ScrollbarTop_Image);
    const uint8_t *centre = stock_bitmap(RES_System_ScrollbarCenter_Image);
    const uint8_t *bottom = stock_bitmap(RES_System_ScrollbarBottom_Image);
    if (!top || !centre || !bottom)
        return;
    int width = ((const int32_t *)(centre + BMap_bounds))[3];
    int top_rows = bmap_height(top), centre_rows = bmap_height(centre),
        bottom_rows = bmap_height(bottom);
    int y0, y1;
    if (!grid_scrollbar_span_for(&grid.layout, albums, grid.link->top, grid.height,
                                 top_rows + bottom_rows - 3, &y0, &y1))
        return;
    int x = grid.width - width;
    if (!meets(clip, x, y0, width, y1 - y0))
        return;
    int end = y1 - bottom_rows;
    g->bmap_blend(x, y0, top, top_rows, (uint8_t)alpha);
    for (int y = y0 + top_rows; y < end; y += centre_rows)
        g->bmap_blend(x, y, centre, end - y < centre_rows ? end - y : centre_rows, (uint8_t)alpha);
    g->bmap_blend(x, end, bottom, bottom_rows, (uint8_t)alpha);
}

/* The status bar's art with the caption on it, centred when it fits. */
static void draw_caption(const struct rv_gfx *g, const struct rv_rect *clip, rv_color background)
{
    int y = grid.height, width = grid.width;
    if (!meets(clip, 0, y, width, GRID_CAPTION))
        return;
    /* The bar's art is translucent at its edges, as it is over the Now Playing
     * background, so the strip is painted before it or the covers show
     * through. */
    fill(g, 0, y, width, GRID_CAPTION, background);
    const uint8_t *bar = stock_bitmap(RES_StatusBarBlack_Background_Image);
    if (bar)
        g->bmap_part(0, y, bar, GRID_CAPTION, 0);
    if (!grid.caption[0])
        return;
    if (grid.caption_width < 0)
        grid.caption_width = g->measure(RV_FONT_TITLE, grid.caption);
    int text_y = y + (CAPTION_ART_ROWS - g->line_height(RV_FONT_TITLE)) / 2;
    if (grid.caption_width <= width - 2 * CAPTION_INSET) {
        stop_timer(&grid.marquee_timer);
        g->text((width - grid.caption_width) / 2, text_y, RV_FONT_TITLE, CAPTION_INK, grid.caption);
        return;
    }
    int x = CAPTION_INSET - grid.marquee_offset;
    g->text(x, text_y, RV_FONT_TITLE, CAPTION_INK, grid.caption);
    if (x + grid.caption_width + MARQUEE_GAP < width)
        g->text(x + grid.caption_width + MARQUEE_GAP, text_y, RV_FONT_TITLE, CAPTION_INK,
                grid.caption);
    if (!grid.modal && !grid.marquee_timer)
        grid.marquee_timer = api->timer_start(self, MARQUEE_TICK_MS, 1, marquee_tick, NULL);
}

/* Modal helpers */

static uint32_t format_uint(char *out, uint32_t cap, uint32_t value)
{
    char tmp[12];
    uint32_t digits = 0;
    do {
        tmp[digits++] = (char)('0' + (value % 10u));
        value /= 10u;
    } while (value && digits < sizeof tmp);
    uint32_t n = 0;
    while (digits && n + 1 < cap)
        out[n++] = tmp[--digits];
    if (cap)
        out[n] = '\0';
    return n;
}

static void draw_truncated_text(const struct rv_gfx *g, int x, int y, int max_w, uint8_t font,
                                rv_color color, const char *utf8)
{
    if (!utf8 || !*utf8 || max_w <= 0)
        return;
    if (g->measure(font, utf8) <= max_w) {
        g->text(x, y, font, color, utf8);
        return;
    }
    char buf[128];
    uint32_t len = rv_copy_utf8(buf, sizeof buf - 3, utf8);
    int ellipsis_w = g->measure(font, "...");
    if (ellipsis_w >= max_w)
        return;
    while (len > 0) {
        /* Step back one full UTF-8 codepoint. */
        len--;
        while (len > 0 && ((uint8_t)buf[len] & 0xc0u) == 0x80u)
            len--;
        buf[len] = '\0';
        if (g->measure(font, buf) + ellipsis_w <= max_w)
            break;
    }
    buf[len] = '.';
    buf[len + 1] = '.';
    buf[len + 2] = '.';
    buf[len + 3] = '\0';
    g->text(x, y, font, color, buf);
}

static int clip_inside(const struct rv_rect *clip, int x, int y, int w, int h)
{
    return clip->x >= x && clip->y >= y && clip->x + clip->width <= x + w &&
           clip->y + clip->height <= y + h;
}

/* Cover Flow-style centered track popup modal over the dimmed cover grid. */
static void draw_modal(const struct rv_gfx *g, const struct rv_rect *clip, int canvas_w,
                       int canvas_h, rv_color background, rv_color text, int interior_only)
{
    struct album_modal *m = grid.modal;
    struct modal_rect mr = modal_layout_for(canvas_w, canvas_h, m->count);
    rv_color dim = g->color(RV_COLOR_DIM);
    rv_color hi = g->color(RV_COLOR_HIGHLIGHT);
    rv_color hi_text = g->color(RV_COLOR_HIGHLIGHT_TEXT);
    rv_color border = g->mix(background, text, 96);
    rv_color header_bg = g->mix(background, text, 16);
    rv_color divider = g->mix(background, text, 52);
    rv_color row_sep = g->mix(background, text, 20);

    if (!interior_only) {
        /* Translucent backdrop scrim + drop shadow + crisp 1 px frame. */
        fill(g, 0, 0, canvas_w, canvas_h, 0x8c000000u);
        for (int d = GRID_SHADOW; d >= 1; d--)
            frame(g, mr.x - d, mr.y - d + 1, mr.w + 2 * d, mr.h + 2 * d, 1,
                  (rv_color)shadow_alpha[d - 1] << 24 | SHADOW);
        frame(g, mr.x, mr.y, mr.w, mr.h, 1, border);
    }

    /* Card interior and header. */
    fill(g, mr.x + 1, mr.y + 1, mr.w - 2, mr.h - 2, background);
    fill(g, mr.x + 1, mr.y + 1, mr.w - 2, MODAL_HEADER_H - 1, header_bg);
    fill(g, mr.x + 1, mr.y + MODAL_HEADER_H, mr.w - 2, 1, divider);

    int pad_x = 10;
    int title_y = mr.y + 4;
    int sub_y = mr.y + 21;
    draw_truncated_text(g, mr.x + pad_x, title_y, mr.w - 2 * pad_x, RV_FONT_TITLE, text, m->album);

    char count_buf[20];
    uint32_t cn = format_uint(count_buf, sizeof count_buf, (uint32_t)m->count);
    rv_copy_utf8(count_buf + cn, sizeof count_buf - cn, m->count == 1 ? " song" : " songs");
    int count_w = g->measure(RV_FONT_TEXT, count_buf);
    g->text(mr.x + mr.w - pad_x - count_w, sub_y, RV_FONT_TEXT, dim, count_buf);
    if (m->artist[0])
        draw_truncated_text(g, mr.x + pad_x, sub_y, mr.w - 2 * pad_x - count_w - 8, RV_FONT_TEXT,
                            dim, m->artist);

    if (m->count <= 0) {
        int empty_w = g->measure(RV_FONT_TEXT, "No songs");
        int ey = mr.list_y + (mr.list_h - g->line_height(RV_FONT_TEXT)) / 2;
        g->text(mr.x + (mr.w - empty_w) / 2, ey, RV_FONT_TEXT, dim, "No songs");
        return;
    }

    int has_sb = m->count > mr.visible_rows;
    int row_x = mr.x + 2;
    int row_w = mr.w - 4 - (has_sb ? MODAL_SCROLLBAR_W + 5 : 0);
    int font_h = g->line_height(RV_FONT_TEXT);
    int text_off_y = (MODAL_ROW_H - font_h) / 2;

    for (int r = 0; r < mr.visible_rows; r++) {
        int idx = m->top + r;
        if (idx >= m->count)
            break;
        int ry = mr.list_y + r * MODAL_ROW_H;
        if (!meets(clip, row_x, ry, row_w, MODAL_ROW_H))
            continue;
        int selected = idx == m->selected;
        if (selected)
            fill(g, row_x, ry, row_w, MODAL_ROW_H, hi);
        else if (r + 1 < mr.visible_rows && idx + 1 < m->count)
            fill(g, row_x + 6, ry + MODAL_ROW_H - 1, row_w - 12, 1, row_sep);

        const struct modal_track *t = &m->tracks[idx];
        rv_color row_fg = selected ? hi_text : text;
        rv_color dur_fg = selected ? hi_text : dim;

        char dur[12];
        modal_format_duration(t->duration_ms, dur);
        int dur_w = dur[0] ? g->measure(RV_FONT_TEXT, dur) : 0;
        if (dur[0])
            g->text(row_x + row_w - 8 - dur_w, ry + text_off_y, RV_FONT_TEXT, dur_fg, dur);

        char label[80];
        uint32_t num = t->track_num ? (uint32_t)t->track_num : (uint32_t)(idx + 1);
        uint32_t n = format_uint(label, sizeof label, num);
        n += rv_copy_utf8(label + n, sizeof label - n, ". ");
        rv_copy_utf8(label + n, sizeof label - n, t->title);

        int max_label_w = row_w - 16 - (dur_w ? dur_w + 8 : 0);
        draw_truncated_text(g, row_x + 8, ry + text_off_y, max_label_w, RV_FONT_TEXT, row_fg,
                            label);
    }

    if (has_sb) {
        int sb_x = mr.x + mr.w - MODAL_SCROLLBAR_W - 4;
        int sb_y = mr.list_y + 2;
        int sb_h = mr.list_h - 4;
        fill(g, sb_x, sb_y, MODAL_SCROLLBAR_W, sb_h, g->mix(background, text, 28));
        int thumb_h = sb_h * mr.visible_rows / m->count;
        if (thumb_h < 14)
            thumb_h = 14;
        if (thumb_h > sb_h)
            thumb_h = sb_h;
        int max_top = m->count - mr.visible_rows;
        int thumb_y = sb_y + (max_top > 0 ? (sb_h - thumb_h) * m->top / max_top : 0);
        fill(g, sb_x, thumb_y, MODAL_SCROLLBAR_W, thumb_h, g->mix(background, text, 110));
    }
}

static void draw(const struct rv_context *ctx, const struct rv_gfx *g, int width, int height)
{
    (void)ctx;
    const struct rv_rect *clip = g->clip();
    rv_color background = g->color(RV_COLOR_BACKGROUND), text = g->color(RV_COLOR_TEXT);
    rv_color tile = g->mix(background, text, TILE_WEIGHT);
    grid.width = width;
    grid.height = height - GRID_CAPTION;
    grid.drawn = 1;

    if (grid.modal) {
        struct modal_rect mr = modal_layout_for(width, height, grid.modal->count);
        if (clip_inside(clip, mr.x + 1, mr.y + 1, mr.w - 2, mr.h - 2)) {
            draw_modal(g, clip, width, height, background, text, 1);
            return;
        }
    }

    /* A theme that changed the text colour changes the baked hairlines. */
    if (grid.cache && grid.hairline != text)
        empty_cache();
    grid.hairline = text;
    if (!grid.cache &&
        (grid.cache = api->alloc(self, (uint32_t)(grid.layout.visible_covers + 1) * grid.slot_bytes)))
        empty_cache();
    if (!grid.session)
        start_session();

    draw_gaps(g, clip, background);
    int albums = count(), budget = SCALES_PER_DRAW;
    int lifted_x = -1, lifted_y = 0;
    uint32_t late = 0;
    int cover_side = grid.layout.cover;
    for (int row = 0; row < grid.layout.visible_rows; row++) {
        int y = GRID_MARGIN + row * grid.layout.pitch;
        int below = grid.height - y;
        if (below <= 0)
            break;
        int side = below < cover_side ? below : cover_side;
        for (int column = 0; column < grid.layout.columns; column++) {
            int index = (grid.link->top + row) * grid.layout.columns + column;
            int x = GRID_MARGIN + column * grid.layout.pitch;
            if (index == grid.link->selected && index < albums) {
                lifted_x = x;
                lifted_y = y;
                continue;
            }
            if (!meets(clip, x, y, cover_side, side))
                continue;
            if (index >= albums) {
                fill(g, x, y, cover_side, side, background);
                continue;
            }
            int pending = 0;
            uint32_t bit = 1u << (row * grid.layout.columns + column);
            struct cover_slot *slot = cover(index, &budget, &pending);
            if (pending)
                late |= bit;
            if (slot || pending || !artwork_of(index))
                grid.waiting &= ~bit;
            else
                grid.waiting |= bit;
            if (!slot)
                slot = placeholder();
            if (slot)
                g->bmap(x, y, slot->bmap);
            else
                fill(g, x, y, cover_side, side, tile);
        }
    }
    if (lifted_x >= 0)
        draw_lifted(g, clip, lifted_x, lifted_y, tile);
    draw_scrollbar(g, clip, albums);
    draw_caption(g, clip, background);
    if (grid.modal) {
        draw_modal(g, clip, width, height, background, text, 0);
        return;
    }
    grid.late |= late;
    if (grid.late && !grid.late_timer)
        grid.late_timer = api->timer_start(self, 1, 0, late_fired, NULL);
}

/* Input and modal actions */

static void close_modal(int redraw)
{
    if (!grid.modal)
        return;
    api->free(self, grid.modal);
    grid.modal = NULL;
    if (redraw)
        api->ui_invalidate(self);
}

static void sort_modal_tracks(struct modal_track *tracks, int n)
{
    for (int i = 1; i < n; i++) {
        struct modal_track key = tracks[i];
        int j = i;
        while (j > 0 &&
               (tracks[j - 1].disc_num > key.disc_num ||
                (tracks[j - 1].disc_num == key.disc_num &&
                 tracks[j - 1].track_num > key.track_num))) {
            tracks[j] = tracks[j - 1];
            j--;
        }
        tracks[j] = key;
    }
}

static int is_music_record(const void *rec, const void *td)
{
    if (!rec || RV_FIELD(rec, MediaRecord_track_data, const void *) != td)
        return 0;
    uint32_t k = RV_FIELD(rec, MediaRecord_media_kind, uint32_t);
    uint32_t excl = MediaKind_Movie | MediaKind_MusicVideo | MediaKind_TVShow | MediaKind_Rental;
    return (k == 0u || (k & MediaKind_Music) != 0u) && (k & excl) == 0u &&
           RV_FIELD(rec, MediaRecord_entries, void *) != NULL;
}

static void open_modal(void)
{
    struct grid_link *link = grid.link;
    void *library = model();
    void *browser = grid_browser(library);
    if (!browser || link->selected < 0 || link->selected >= count())
        return;

    const uint8_t *albums = RV_FIELD(browser, MediaBrowser_albums, const uint8_t *);
    if (!albums)
        return;
    const uint8_t *ag = albums + link->selected * AlbumGroup_bytes;
    uint32_t target_album = RV_FIELD(ag, AlbumGroup_token, uint32_t);

    void *owner = MediaBrowser_GetOwner(browser);
    void *td = owner ? RV_FIELD(owner, MediaBrowser_track_data, void *) : NULL;
    if (!td || RV_FIELD(td, TrackData_magic, uint32_t) != TrackData_MagicValue)
        return;

    int matched = 0;
    void *rec = RV_FIELD(td, TrackData_first_record, void *);
    for (uint32_t steps = 0; rec && steps < 100000u && matched < MODAL_MAX_TRACKS; steps++) {
        if (!is_music_record(rec, td)) {
            if (RV_FIELD(rec, MediaRecord_track_data, const void *) != td)
                break;
            rec = RV_FIELD(rec, MediaRecord_next, void *);
            continue;
        }
        if (RV_FIELD(rec, MediaRecord_album_token, uint32_t) == target_album)
            matched++;
        rec = RV_FIELD(rec, MediaRecord_next, void *);
    }

    uint32_t bytes =
        (uint32_t)sizeof(struct album_modal) + (uint32_t)matched * sizeof(struct modal_track);
    struct album_modal *m = api->alloc(self, bytes);
    if (!m)
        return;
    memset(m, 0, bytes);

    _Alignas(uint32_t) uint8_t str_buf[NativeString_bytes];
    struct NativeString *str = (struct NativeString *)str_buf;
    NativeString_InitEmpty(str);
    album_name(browser, link->selected, str);
    const char *aname = NativeString_GetUtf8(str);
    rv_copy_utf8(m->album, sizeof m->album, (aname && *aname) ? aname : "Album");
    NativeString_Destroy(str);

    NativeString_InitEmpty(str);
    LibraryBrowser_CopyAlbumArtistSubtitle(library, link->selected, str);
    const char *artist = NativeString_GetUtf8(str);
    if (artist && *artist)
        rv_copy_utf8(m->artist, sizeof m->artist, artist);
    NativeString_Destroy(str);

    TrackData_AcquireStringCaches(td);
    _Alignas(uint32_t) uint8_t item_buf[MediaItem_bytes];
    struct MediaItem *item = (struct MediaItem *)item_buf;
    int k = 0;
    rec = RV_FIELD(td, TrackData_first_record, void *);
    for (uint32_t steps = 0; rec && steps < 100000u && k < matched; steps++) {
        if (!is_music_record(rec, td)) {
            if (RV_FIELD(rec, MediaRecord_track_data, const void *) != td)
                break;
            rec = RV_FIELD(rec, MediaRecord_next, void *);
            continue;
        }
        if (RV_FIELD(rec, MediaRecord_album_token, uint32_t) == target_album) {
            struct MediaEntry *entry = RV_FIELD(rec, MediaRecord_entries, struct MediaEntry *);
            if (entry && !(RV_FIELD(entry, MediaEntry_flags, uint32_t) & MediaEntryFlags_Group)) {
                struct modal_track *t = &m->tracks[k++];
                t->entry = entry;
                MediaItem_InitFromRecord(item, rec, 0);
                const char *title = rv_item_text(item, MediaItem_title_method, str);
                rv_copy_utf8(t->title, sizeof t->title, title ? title : "(Untitled)");
                NativeString_Destroy(str);
                t->duration_ms = rv_item_value(item, MediaItem_duration_method);
                t->disc_num = MediaItem_GetDiscNumber(item);
                t->track_num = MediaItem_GetTrackNumber(item);
                MediaItem_Destroy(item);
            }
        }
        rec = RV_FIELD(rec, MediaRecord_next, void *);
    }
    TrackData_ReleaseStringCaches(td);
    m->count = k;

    if (m->count > 1)
        sort_modal_tracks(m->tracks, m->count);

    close_modal(0);
    grid.modal = m;
    stop_timer(&grid.scrollbar_timer);
    stop_timer(&grid.marquee_timer);
    api->ui_invalidate(self);
}

static void play_modal_track(const struct rv_context *ctx)
{
    struct album_modal *m = grid.modal;
    if (!m || m->count <= 0 || m->selected < 0 || m->selected >= m->count) {
        close_modal(1);
        return;
    }

    uint32_t added = 0;
    uint32_t play_at = 0;
    void *player = rv_player_lock();
    if (player) {
        ArtworkSession_Stop((uint8_t *)player + MediaPlayer_artwork_session);
        MediaPlayer_InitializePlaybackList(player, 0u, 3u);
        void *view = (uint8_t *)player + MediaPlayer_playback_view;
        struct MediaList *dst = RV_FIELD(view, MediaListView_list, struct MediaList *);
        struct MediaEntry *root = dst ? RV_FIELD(dst, MediaList_root, struct MediaEntry *) : NULL;
        if (MediaListView_IsValid(view) && dst && root) {
            void *td = RV_FIELD(dst, MediaList_track_data, void *);
            struct MediaEntry *tail = NULL;
            if (td)
                TrackData_AcquireStringCaches(td);
            for (int i = 0; i < m->count; i++) {
                struct MediaEntry *src = m->tracks[i].entry;
                if (!src)
                    continue;
                if (i == m->selected)
                    play_at = added;
                struct MediaEntry *cursor[2] = {root, tail};
                struct MediaEntry *ins = MediaList_CopyEntryAtPosition(src, dst, cursor, 0u);
                if (ins) {
                    tail = ins;
                    added++;
                }
            }
            if (td)
                TrackData_ReleaseStringCaches(td);
            if (added > 0) {
                if (play_at >= added)
                    play_at = 0;
                MediaList_NotifyChanged(dst);
                MediaPlayer_ClearPreparedTrack(player);
                Audio_SetPlaybackSource(RV_FIELD(player, MediaPlayer_playback_source, void *));
                MediaPlayer_PlayIndex(player, (int)play_at, 0u, 0u, 0u);
                if (RV_FIELD(player, MediaPlayer_current_track, void *))
                    MediaPlayer_RebuildArtwork(player);
            }
        }
        rv_player_unlock(player);
    }

    if (added > 0) {
        if (App)
            App_SyncCurrentItem(App);
        if (NowPlayingModel_Instance)
            NowPlayingModel_RefreshCurrentItem(NowPlayingModel_Instance);
        close_modal(0);
        grid.drawn = 0;
        grid.covered = 1;
        grid.idle_ticks = 0;
        if (!grid.idle_timer)
            grid.idle_timer = api->timer_start(self, IDLE_MS, 1, idle_tick, NULL);
        void *np = ControllerRegistry_InvokeControllerFactory(
            UI_GetControllerRegistry(), "TMediaNowPlayingCntlr", "TMediaNowPlayingCntlr");
        if (np) {
            void (*push)(void *, void *) =
                *(void **)((uint8_t *)*(void **)ctx->controller + ScreenController_push_method);
            push(ctx->controller, np);
        } else {
            api->ui_invalidate(self);
        }
    } else {
        close_modal(1);
    }
}

static int input(const struct rv_context *ctx, const struct rv_input *in)
{
    struct grid_link *link = grid.link;
    /* Only the top screen is given input, so the grid is not covered. */
    if (grid.covered) {
        grid.covered = 0;
        stop_timer(&grid.idle_timer);
    }

    if (grid.modal) {
        struct album_modal *m = grid.modal;
        if (in->kind == RV_INPUT_WHEEL) {
            if (m->count <= 1)
                return 1;
            int next = grid_clamp(m->selected + in->delta, 0, m->count - 1);
            if (next == m->selected)
                return 1;
            m->selected = next;
            int vis = m->count < MODAL_MAX_ROWS ? m->count : MODAL_MAX_ROWS;
            m->top = modal_top_row(m->top, m->selected, m->count, vis);
            struct modal_rect mr = modal_layout_for(grid.width, grid.height + GRID_CAPTION, m->count);
            invalidate(mr.x + 1, mr.y + 1, mr.w - 2, mr.h - 2);
            return 1;
        }
        if (in->kind == RV_INPUT_PRESS)
            return in->button == RV_BUTTON_CENTER || in->button == RV_BUTTON_MENU;
        if (in->kind == RV_INPUT_RELEASE) {
            if (in->button == RV_BUTTON_MENU) {
                close_modal(1);
                return 1;
            }
            if (in->button == RV_BUTTON_CENTER) {
                play_modal_track(ctx);
                return 1;
            }
            return 0;
        }
        return in->kind == RV_INPUT_HOLD;
    }

    if (in->kind == RV_INPUT_WHEEL) {
        int albums = count();
        if (!albums)
            return 1;
        int next = grid_clamp(link->selected + in->delta, 0, albums - 1);
        if (next == link->selected)
            return 1;
        int previous = link->selected;
        link->selected = next;
        int top = grid_top_row_for(&grid.layout, link->top, next);
        if (top != link->top) {
            if (grid.session)
                ArtworkSession_Center(grid.session, 0, (top - link->top) * grid.layout.columns);
            link->top = top;
            grid.waiting = 0;
            scrollbar_show();
            poll_start();
            api->ui_invalidate(self);
        } else {
            /* Only the two lifted areas change. */
            invalidate_cover(previous, 1);
            invalidate_cover(next, 1);
        }
        update_caption();
        return 1;
    }
    if (in->kind == RV_INPUT_PRESS)
        return in->button == RV_BUTTON_CENTER;
    if (in->kind == RV_INPUT_RELEASE && in->button == RV_BUTTON_CENTER) {
        open_modal();
        return 1;
    }
    return in->kind == RV_INPUT_HOLD;
}

static void opened(const struct rv_context *ctx)
{
    memset(&grid, 0, sizeof grid);
    grid.link = ctx->arg;
    grid.layout = grid_layout_for(grid.link->scale);
    grid.slot_bytes =
        (uint32_t)offsetof(struct cover_slot, bmap) +
        (uint32_t)RV_CANVAS_BMAP_BYTES(grid.layout.cover, grid.layout.cover);
    grid.caption_width = -1;
    update_caption();
}

/* After the last draw of the slide-out. */
static void closed(const struct rv_context *ctx)
{
    (void)ctx;
    close_modal(0);
    stop_timer(&grid.late_timer);
    stop_timer(&grid.scrollbar_timer);
    stop_timer(&grid.marquee_timer);
    stop_timer(&grid.idle_timer);
    stop_timer(&grid.poll_timer);
    release_session();
    release_cache();
    if (grid.link->reference)
        LibraryModelRef_Release(&grid.link->reference);
    grid.link->reference = NULL;
}

static const struct rv_screen screens[] = {
    RV_SCREEN_CANVAS("grid", "Cover Grid", draw, input, .opened = opened, .closed = closed),
};

static const struct rv_descriptor module = {
    .size = sizeof module,
    RV_SCREENS(screens),
};

const struct rv_descriptor *rv_module_entry(const struct rv_api *core, rv_extension_handle handle)
{
    api = core;
    self = handle;
    return &module;
}
