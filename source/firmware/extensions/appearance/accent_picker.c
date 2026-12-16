/* SPDX-License-Identifier: GPL-3.0-only */

/* Settings > Accent Color: scrollable color-circle palette across all accents
 * with a live selection bar preview and active indicator dot. Allocates one
 * transient 54x54 RGB565 BMap buffer while open and frees it on close. */

#include "accent_picker.h"
#include "ext.h"
#include "look.h"
#include "rv_canvas.h"
#include "rv_libc.h"
#include "style.h"
#include <stddef.h>
#include <stdint.h>

enum {
    CIRCLE_SIZE = 54,
    CIRCLE_GAP = 1,
    VISIBLE_CIRCLES = 5,
    SWATCH_R2 = 38 * 38,     /* radius ~19px in half-pixel coords */
    EDGE_R2 = 36 * 36,       /* 1px subtle border on swatch edge */
    DOT_R2 = 9 * 9,          /* active center dot radius ~4.5px */
    RING_INNER_R2 = 45 * 45, /* 2.5px selection ring at radius 22.5..25 */
    RING_OUTER_R2 = 50 * 50,
};

static unsigned cursor, scroll;
static void *circle_bmap;

static void sync_scroll(void)
{
    if (cursor >= ACCENTS)
        cursor = ACCENTS - 1;
    if (cursor < scroll)
        scroll = cursor;
    else if (cursor >= scroll + VISIBLE_CIRCLES)
        scroll = cursor - VISIBLE_CIRCLES + 1;
    if (scroll + VISIBLE_CIRCLES > ACCENTS)
        scroll = ACCENTS - VISIBLE_CIRCLES;
}

static uint16_t to_rgb565(rv_color c)
{
    uint32_t r = (c >> 16) & 0xffu;
    uint32_t g = (c >> 8) & 0xffu;
    uint32_t b = c & 0xffu;
    return (uint16_t)(((r & 0xf8u) << 8) | ((g & 0xfcu) << 3) | (b >> 3));
}

static void render_circle(uint16_t *pixels, rv_color bg, rv_color ring, rv_color swatch,
                          rv_color edge, rv_color dot, int focused, int active)
{
    uint16_t p_bg = to_rgb565(bg);
    uint16_t p_ring = to_rgb565(ring);
    uint16_t p_swatch = to_rgb565(swatch);
    uint16_t p_edge = to_rgb565(edge);
    uint16_t p_dot = to_rgb565(dot);
    int pitch = RV_CANVAS_BMAP_PITCH(CIRCLE_SIZE);

    for (int y = 0; y < CIRCLE_SIZE; y++) {
        int dy = 2 * y + 1 - CIRCLE_SIZE;
        uint16_t *row = pixels + y * pitch;
        for (int x = 0; x < CIRCLE_SIZE; x++) {
            int dx = 2 * x + 1 - CIRCLE_SIZE;
            int d2 = dx * dx + dy * dy;
            uint16_t px = p_bg;
            if (focused && d2 >= RING_INNER_R2 && d2 <= RING_OUTER_R2)
                px = p_ring;
            else if (d2 <= DOT_R2 && active)
                px = p_dot;
            else if (d2 <= EDGE_R2)
                px = p_swatch;
            else if (d2 <= SWATCH_R2)
                px = p_edge;
            row[x] = px;
        }
    }
}

void accent_opened(const struct rv_context *ctx)
{
    (void)ctx;
    cursor = style_accent();
    scroll = 0;
    sync_scroll();
    look_switcher_hold(1);
    if (!circle_bmap)
        circle_bmap = api->alloc(self, RV_CANVAS_BMAP_BYTES(CIRCLE_SIZE, CIRCLE_SIZE));
}

void accent_closed(const struct rv_context *ctx)
{
    (void)ctx;
    accent_picker_unload();
}

void accent_picker_unload(void)
{
    look_switcher_hold(0);
    if (circle_bmap) {
        api->free(self, circle_bmap);
        circle_bmap = NULL;
    }
}

static rv_color rgba_to_color(const uint8_t c[4])
{
    return RV_RGB(c[0], c[1], c[2]);
}

/* Pixel chevron (7x11) drawn with fills so scroll arrows never depend on
 * whether '<' / '>' exist in Apple's pre-cached Helvetica glyph table. */
static void draw_chevron(const struct rv_gfx *g, int cx, int cy, int dir, rv_color c)
{
    for (int dy = -5; dy <= 5; dy++) {
        int d = dy < 0 ? -dy : dy;
        int x = dir < 0 ? cx - 3 + d : cx + 1 - d;
        struct rv_rect r = {(int16_t)x, (int16_t)(cy + dy), 2, 1};
        g->fill(&r, c);
    }
}

void accent_draw(const struct rv_context *ctx, const struct rv_gfx *g, int width, int height)
{
    (void)ctx;
    rv_color bg = g->color(RV_COLOR_BACKGROUND);
    rv_color fg = g->color(RV_COLOR_TEXT);
    rv_color dim = g->color(RV_COLOR_DIM);
    struct rv_rect full = {0, 0, (int16_t)width, (int16_t)height};
    g->fill(&full, bg);

    unsigned active = style_accent();
    const uint8_t *cur_sw = style_accent_swatch(cursor);
    const uint8_t *cur_on = style_accent_on_swatch(cursor);
    rv_color preview = rgba_to_color(cur_sw);
    rv_color on_preview = rgba_to_color(cur_on);
    int flat = style_flags() & RVT_FLAG_FLAT_SELECTION;

    /* Live selection bar preview across the top. */
    int bar_x = 16, bar_y = 14, bar_w = width - 32, bar_h = RV_GFX_ROW_HEIGHT + 1;
    struct rv_rect row = {(int16_t)bar_x, (int16_t)bar_y, (int16_t)bar_w, 1};
    g->fill(&row, g->mix(preview, 0xffffffffu, flat ? 0 : 140));
    for (int dy = 1; dy < bar_h; dy++) {
        uint8_t weight = flat ? 0 : (uint8_t)(64 * (bar_h - 1 - dy) / (bar_h - 2));
        row.y = (int16_t)(bar_y + dy);
        g->fill(&row, g->mix(preview, 0xffffffffu, weight));
    }
    struct rv_rect bar_text = {(int16_t)(bar_x + 10), (int16_t)bar_y, (int16_t)(bar_w - 20),
                               (int16_t)bar_h};
    const char *label = cursor == ACCENT_DEFAULT ? "Theme Default" : accent_labels[cursor];
    g->text_in(&bar_text, RV_FONT_TEXT, on_preview, label, RV_ALIGN_LEFT);
    g->text_in(&bar_text, RV_FONT_TEXT, on_preview, cursor == active ? "Active" : "Select",
               RV_ALIGN_RIGHT);

    /* Center 5-circle scrollable palette strip. */
    int lh = g->line_height(RV_FONT_TEXT);
    int bar_bottom = bar_y + bar_h;
    int footer_y = height - lh - 10;
    int strip_w = VISIBLE_CIRCLES * CIRCLE_SIZE + (VISIBLE_CIRCLES - 1) * CIRCLE_GAP;
    int start_x = (width - strip_w) / 2;
    int circle_y = bar_bottom + ((footer_y - 18 - bar_bottom) - CIRCLE_SIZE) / 2;
    if (circle_y < bar_bottom + 8)
        circle_y = bar_bottom + 8;

    if (scroll > 0)
        draw_chevron(g, start_x / 2, circle_y + CIRCLE_SIZE / 2, -1, dim);
    if (scroll + VISIBLE_CIRCLES < ACCENTS)
        draw_chevron(g, width - start_x / 2, circle_y + CIRCLE_SIZE / 2, 1, dim);

    for (unsigned slot = 0; slot < VISIBLE_CIRCLES; slot++) {
        unsigned idx = scroll + slot;
        rv_color sw = rgba_to_color(style_accent_swatch(idx));
        rv_color on_sw = rgba_to_color(style_accent_on_swatch(idx));
        rv_color edge = g->mix(sw, fg, 56);
        int x = start_x + (int)slot * (CIRCLE_SIZE + CIRCLE_GAP);
        int is_focused = idx == cursor;
        int is_active = idx == active;
        if (circle_bmap) {
            uint16_t *pixels = rv_canvas_bmap(circle_bmap, CIRCLE_SIZE, CIRCLE_SIZE);
            render_circle(pixels, bg, fg, sw, edge, on_sw, is_focused, is_active);
            g->bmap(x, circle_y, circle_bmap);
        } else {
            struct rv_rect box = {(int16_t)(x + 9), (int16_t)(circle_y + 9), 36, 36};
            if (is_focused) {
                struct rv_rect ring = {(int16_t)(x + 4), (int16_t)(circle_y + 4), 46, 46};
                g->fill(&ring, fg);
                struct rv_rect gap = {(int16_t)(x + 6), (int16_t)(circle_y + 6), 42, 42};
                g->fill(&gap, bg);
            }
            g->fill(&box, sw);
            if (is_active) {
                struct rv_rect dot = {(int16_t)(x + 24), (int16_t)(circle_y + 24), 6, 6};
                g->fill(&dot, on_sw);
            }
        }
    }

    /* Pagination dots for all accents below the circles. */
    int dot_step = 12;
    int dots_w = (ACCENTS - 1) * dot_step + 6;
    int dots_x = (width - dots_w) / 2;
    int dots_y = circle_y + CIRCLE_SIZE + 12;
    rv_color dot_muted = g->mix(bg, fg, 64);
    for (unsigned i = 0; i < ACCENTS; i++) {
        int size = (i == cursor || i == active) ? 6 : 4;
        int off = (6 - size) / 2;
        rv_color dc = i == cursor ? preview : i == active ? fg : dot_muted;
        struct rv_rect dr = {(int16_t)(dots_x + (int)i * dot_step + off),
                             (int16_t)(dots_y + off), (int16_t)size, (int16_t)size};
        g->fill(&dr, dc);
    }

    struct rv_rect foot = {8, (int16_t)footer_y, (int16_t)(width - 16), (int16_t)lh};
    g->text_in(&foot, RV_FONT_TEXT, dim, "Scroll to browse  Select to apply", RV_ALIGN_CENTER);
}

static void move_cursor(int delta)
{
    int next = (int)cursor + delta;
    if (next < 0)
        next = 0;
    else if (next >= ACCENTS)
        next = ACCENTS - 1;
    if ((unsigned)next == cursor)
        return;
    cursor = (unsigned)next;
    sync_scroll();
    api->ui_invalidate(self);
}

int accent_input(const struct rv_context *ctx, const struct rv_input *in)
{
    (void)ctx;
    switch (in->kind) {
    case RV_INPUT_WHEEL:
        move_cursor(in->delta);
        return 1;
    case RV_INPUT_PRESS:
        if (in->button == RV_BUTTON_PREVIOUS) {
            move_cursor(-1);
            return 1;
        }
        if (in->button == RV_BUTTON_NEXT) {
            move_cursor(1);
            return 1;
        }
        return in->button == RV_BUTTON_CENTER;
    case RV_INPUT_RELEASE:
        if (in->button != RV_BUTTON_CENTER)
            return 0;
        look_accent(cursor);
        api->pane_refresh(self);
        api->ui_invalidate(self);
        return 1;
    default:
        return 0;
    }
}
