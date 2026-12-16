/* SPDX-License-Identifier: GPL-3.0-only */

/* Settings > RevisionOS info: centered RevisionOS "R" logo (matching the
 * centered Apple logo on Legal), version, and scrollable credits / GPL-3.0.
 * The system font has no "+", ";", ">" or "_", so the text avoids them. */

#include "ui/info.h"
#include "osos-2.0.5.h"
#include "rv_api.h"
#include "ui/menus.h"
#include "ui/screens.h"
#include <stddef.h>
#include <stdint.h>

static char heading[56];
static int scroll_lines;

static void format_version(void)
{
    char *out = heading, *end = heading + sizeof heading - 3;
    int build = 0;
    for (const char *c = "RevisionOS " CORE_VERSION; *c && out < end; c++) {
        if (*c == '+' && !build) {
            *out++ = ' ';
            *out++ = '(';
            build = 1;
        } else {
            *out++ = *c;
        }
    }
    if (build)
        *out++ = ')';
    *out = 0;
}

/* 21x28 2-bit-per-pixel RevisionOS "R" logo from installer/src-tauri/icons/icon.png
 * (0 = transparent, 1 = fg text color, 2 = accent color center dot). */
#define LOGO_W 21
#define LOGO_H 28
#define LOGO_STRIDE 6
static const uint8_t revision_logo[LOGO_H * LOGO_STRIDE] = {
    0x00, 0x40, 0x55, 0x05, 0x00, 0x00,
    0x00, 0x54, 0x55, 0x55, 0x00, 0x00,
    0x00, 0x55, 0x55, 0x55, 0x01, 0x00,
    0x40, 0x55, 0x55, 0x55, 0x05, 0x00,
    0x50, 0x55, 0x55, 0x55, 0x15, 0x00,
    0x54, 0x55, 0x00, 0x54, 0x55, 0x00,
    0x54, 0x05, 0x00, 0x50, 0x55, 0x00,
    0x55, 0x05, 0x00, 0x40, 0x55, 0x00,
    0x55, 0x01, 0xaa, 0x00, 0x55, 0x01,
    0x55, 0x01, 0xaa, 0x02, 0x55, 0x01,
    0x55, 0x01, 0xaa, 0x02, 0x55, 0x01,
    0x55, 0x01, 0xaa, 0x02, 0x55, 0x01,
    0x55, 0x01, 0xa8, 0x00, 0x55, 0x01,
    0x55, 0x05, 0x00, 0x40, 0x55, 0x00,
    0x55, 0x05, 0x00, 0x50, 0x55, 0x00,
    0x55, 0x55, 0x00, 0x54, 0x15, 0x00,
    0x55, 0x55, 0x55, 0x55, 0x15, 0x00,
    0x55, 0x55, 0x55, 0x55, 0x05, 0x00,
    0x55, 0x55, 0x55, 0x55, 0x01, 0x00,
    0x55, 0x55, 0x55, 0x55, 0x00, 0x00,
    0x55, 0x01, 0x55, 0x55, 0x01, 0x00,
    0x55, 0x01, 0x40, 0x55, 0x01, 0x00,
    0x55, 0x01, 0x00, 0x55, 0x05, 0x00,
    0x55, 0x01, 0x00, 0x54, 0x05, 0x00,
    0x55, 0x01, 0x00, 0x54, 0x15, 0x00,
    0x55, 0x01, 0x00, 0x50, 0x55, 0x00,
    0x55, 0x01, 0x00, 0x50, 0x55, 0x00,
    0x55, 0x01, 0x00, 0x40, 0x55, 0x01,
};

static void draw_revision_logo(const struct rv_gfx *g, int cx, int top_y, rv_color fg)
{
    int x0 = cx - LOGO_W / 2;
    for (int y = 0; y < LOGO_H; y++) {
        const uint8_t *row = revision_logo + y * LOGO_STRIDE;
        int x = 0;
        while (x < LOGO_W) {
            uint8_t v = (row[x >> 2] >> ((x & 3) * 2)) & 3u;
            if (v == 0) {
                x++;
                continue;
            }
            int start = x;
            while (x < LOGO_W && (((row[x >> 2] >> ((x & 3) * 2)) & 3u) != 0))
                x++;
            struct rv_rect r = {(int16_t)(x0 + start), (int16_t)(top_y + y),
                                (int16_t)(x - start), 1};
            g->fill(&r, fg);
        }
    }
}

static const char *const credit_lines[] = {
    "Custom firmware for iPod classic",
    "github.com/aurelian-th/ipod-things",
    "",
    "Built on RevolaOS and derived from",
    "RepriseOS by lgreitis and contributors.",
    "",
    "Rockbox contributors: bootloader,",
    "USB helper, FLAC, Crossfeed, Channels,",
    "Compressor, 2048, and Dice.",
    "",
    "PodBox (Anthony Fletcher): iAP2 framing.",
    "wInd3x (q3k): BootROM DFU exploit.",
    "Cupertino Icons: MIT License.",
    "",
    "GPL-3.0-only. Provided as is.",
};
#define CREDIT_COUNT ((int)(sizeof credit_lines / sizeof credit_lines[0]))

static void info_opened(const struct rv_context *ctx)
{
    (void)ctx;
    scroll_lines = 0;
}

static void info_draw(const struct rv_context *ctx, const struct rv_gfx *g, int width, int height)
{
    (void)ctx;
    rv_color bg = g->color(RV_COLOR_BACKGROUND);
    rv_color fg = g->color(RV_COLOR_TEXT);
    rv_color dim = g->color(RV_COLOR_DIM);
    /* In Dark Mode, use 0xfffefeff (exact 0xFFFF white in RGB565) with R != B so
     * Appearance's FillRect grey-surface remapper does not turn the logo dark. */
    rv_color logo_fg = (((bg >> 16) & 0xffu) < 128u) ? 0xfffefeffu : fg;

    struct rv_rect full = {0, 0, (int16_t)width, (int16_t)height};
    g->fill(&full, bg);

    int lh = g->line_height(RV_FONT_TEXT);
    int y = 12 - scroll_lines * lh;

    if (y + LOGO_H > 0 && y < height)
        draw_revision_logo(g, width / 2, y, logo_fg);
    y += LOGO_H + 8;

    if (y + lh > 0 && y < height) {
        struct rv_rect r = {10, (int16_t)y, (int16_t)(width - 20), (int16_t)lh};
        g->text_in(&r, RV_FONT_TEXT, fg, heading, RV_ALIGN_CENTER);
    }
    y += lh + 8;

    for (int i = 0; i < CREDIT_COUNT; i++) {
        if (credit_lines[i][0] && y + lh > 0 && y < height) {
            struct rv_rect r = {14, (int16_t)y, (int16_t)(width - 28), (int16_t)lh};
            g->text_in(&r, RV_FONT_TEXT, dim, credit_lines[i], RV_ALIGN_CENTER);
        }
        y += credit_lines[i][0] ? lh : (lh / 2);
    }
}

static int info_input(const struct rv_context *ctx, const struct rv_input *in)
{
    (void)ctx;
    int max_scroll = CREDIT_COUNT;
    int delta = 0;
    if (in->kind == RV_INPUT_WHEEL)
        delta = in->delta > 0 ? 1 : -1;
    else if (in->kind == RV_INPUT_PRESS && in->button == RV_BUTTON_NEXT)
        delta = 1;
    else if (in->kind == RV_INPUT_PRESS && in->button == RV_BUTTON_PREVIOUS)
        delta = -1;
    if (delta == 0)
        return 0;
    int next = scroll_lines + delta;
    if (next < 0)
        next = 0;
    if (next > max_scroll)
        next = max_scroll;
    if (next != scroll_lines) {
        scroll_lines = next;
        core_screens_invalidate(NULL, NULL);
    }
    return 1;
}

static const struct rv_bitmap icon = {"info"};

static const struct rv_screen screen = {
    .id = "core.info",
    .title = "RevisionOS info",
    .kind = RV_SCREEN_KIND_CANVAS,
    .canvas = {info_draw, info_input},
    .opened = info_opened,
};

static const struct rv_menu_entry entry = {
    .menu = RV_MENU_SETTINGS, .after = RES_SettingsMenu_About_Item,
    .row = {.label = "RevisionOS info", .kind = RV_ROW_KIND_PUSH, .screen = "core.info"},
    .caption = heading + sizeof "RevisionOS",
    .bitmap = &icon,
};

void core_info_register(void)
{
    format_version();
    core_screens_register(NULL, 0, &screen, 1);
    core_menus_register(NULL, &entry, 1);
}
