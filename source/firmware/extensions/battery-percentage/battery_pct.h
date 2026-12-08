/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef BATTERY_PCT_H
#define BATTERY_PCT_H

#include <stdint.h>

enum battery_pct_mode {
    BAT_MODE_OFF = 0,
    BAT_MODE_NEAR = 1,
    BAT_MODE_INSIDE = 2,
    BAT_MODE_ONLY = 3,
    BAT_MODE_COUNT = 4,
};

#define BAT_NEAR_RESERVE_PX 34

/* Pure surface descriptor mirroring Apple's Bitmap / Surface layout for host + target tests. */
struct bp_surface {
    uint8_t *pixels;
    int32_t stride;
    int32_t width;
    int32_t height;
    int32_t bpp;      /* 2 (RGB565) or 4 (BGRA8888) */
    int byte_swapped; /* non-zero if BMapFormat_ByteSwapped is set */
};

/* Interpolate raw 10-bit PCF50633 battery ADC (0..1023) to 0..100% using Apple's
 * 15-entry ascending Battery_AdcTable (0x089d34da). */
static inline uint32_t battery_adc_to_percent(uint32_t raw, const uint16_t table[15])
{
    if (raw <= table[0])
        return 0u;
    if (raw >= table[14])
        return 100u;

    for (uint32_t i = 0; i < 14u; i++) {
        uint32_t lo = table[i];
        uint32_t hi = table[i + 1u];
        if (raw < hi) {
            uint32_t span = hi > lo ? (hi - lo) : 1u;
            /* Segment i covers [i*100/14 .. (i+1)*100/14]. */
            uint32_t frac = ((raw - lo) * 100u + (span / 2u)) / span;
            uint32_t pct = (i * 100u + frac + 7u) / 14u;
            return pct > 100u ? 100u : pct;
        }
    }
    return 100u;
}

static inline uint32_t bp_format_pct(uint32_t pct, int with_sign, char out[6])
{
    if (pct > 100u)
        pct = 100u;
    uint32_t n = 0;
    if (pct >= 100u) {
        out[n++] = '1';
        out[n++] = '0';
        out[n++] = '0';
    } else if (pct >= 10u) {
        out[n++] = (char)('0' + (pct / 10u));
        out[n++] = (char)('0' + (pct % 10u));
    } else {
        out[n++] = (char)('0' + pct);
    }
    if (with_sign)
        out[n++] = '%';
    out[n] = '\0';
    return n;
}

static inline uint16_t bp_pack_rgb565(uint8_t r, uint8_t g, uint8_t b, int swap)
{
    uint16_t v = (uint16_t)(((uint16_t)(r & 0xf8u) << 8) | ((uint16_t)(g & 0xfcu) << 3) | (b >> 3));
    return swap ? (uint16_t)((v >> 8) | (v << 8)) : v;
}

static inline void bp_put_pixel(const struct bp_surface *s, int32_t x, int32_t y,
                                uint8_t r, uint8_t g, uint8_t b)
{
    if (!s || !s->pixels || x < 0 || y < 0 || x >= s->width || y >= s->height)
        return;
    uint8_t *row = s->pixels + y * s->stride;
    if (s->bpp == 2) {
        ((uint16_t *)row)[x] = bp_pack_rgb565(r, g, b, s->byte_swapped);
    } else if (s->bpp == 4) {
        uint8_t *p = row + x * 4;
        if (s->byte_swapped) {
            p[0] = 0xffu;
            p[1] = r;
            p[2] = g;
            p[3] = b;
        } else {
            p[0] = b;
            p[1] = g;
            p[2] = r;
            p[3] = 0xffu;
        }
    }
}

static inline uint32_t bp_pixel_luma(const struct bp_surface *s, int32_t x, int32_t y)
{
    if (!s || !s->pixels || x < 0 || y < 0 || x >= s->width || y >= s->height)
        return 220u;
    const uint8_t *row = s->pixels + y * s->stride;
    uint32_t r = 0, g = 0, b = 0;
    if (s->bpp == 2) {
        uint16_t v = ((const uint16_t *)row)[x];
        if (s->byte_swapped)
            v = (uint16_t)((v >> 8) | (v << 8));
        r = ((v >> 11) & 31u) * 8u;
        g = ((v >> 5) & 63u) * 4u;
        b = (v & 31u) * 8u;
    } else if (s->bpp == 4) {
        const uint8_t *p = row + x * 4;
        if (s->byte_swapped) {
            r = p[1];
            g = p[2];
            b = p[3];
        } else {
            b = p[0];
            g = p[1];
            r = p[2];
        }
    }
    return (r * 77u + g * 150u + b * 29u) >> 8;
}

/* Repaint horizontal band [x0, x1) x [y0, y1) by replicating the vertical status
 * bar gradient column at sample_x. Works across Light Mode, Dark Mode, and any .rvt theme. */
static inline void bp_fill_from_column(const struct bp_surface *s, int32_t x0, int32_t x1,
                                       int32_t y0, int32_t y1, int32_t sample_x)
{
    if (!s || !s->pixels)
        return;
    if (sample_x < 0)
        sample_x = 0;
    if (sample_x >= s->width)
        sample_x = s->width - 1;
    if (x0 < 0)
        x0 = 0;
    if (x1 > s->width)
        x1 = s->width;
    if (y0 < 0)
        y0 = 0;
    if (y1 > s->height)
        y1 = s->height;
    if (x0 >= x1 || y0 >= y1)
        return;

    for (int32_t y = y0; y < y1; y++) {
        uint8_t *row = s->pixels + y * s->stride;
        if (s->bpp == 2) {
            uint16_t *p = (uint16_t *)row;
            uint16_t c = p[sample_x];
            for (int32_t x = x0; x < x1; x++)
                p[x] = c;
        } else if (s->bpp == 4) {
            uint32_t *p = (uint32_t *)row;
            uint32_t c = p[sample_x];
            for (int32_t x = x0; x < x1; x++)
                p[x] = c;
        }
    }
}

/* Crisp 5x9 bold proportional status-bar glyphs for '0'-'9' and '%' (bit 4 = leftmost pixel). */
static inline const uint8_t *bp_glyph_5x9(char ch, int32_t *out_w)
{
    static const uint8_t digits[10][9] = {
        {0x0e, 0x1b, 0x1b, 0x1b, 0x1b, 0x1b, 0x1b, 0x1b, 0x0e}, /* 0 (w=5) */
        {0x0c, 0x1c, 0x0c, 0x0c, 0x0c, 0x0c, 0x0c, 0x0c, 0x1e}, /* 1 (w=4) */
        {0x0e, 0x1b, 0x03, 0x03, 0x06, 0x0c, 0x18, 0x18, 0x1f}, /* 2 */
        {0x0e, 0x1b, 0x03, 0x03, 0x0e, 0x03, 0x03, 0x1b, 0x0e}, /* 3 */
        {0x06, 0x0e, 0x16, 0x16, 0x1b, 0x1f, 0x06, 0x06, 0x06}, /* 4 */
        {0x1f, 0x18, 0x18, 0x1e, 0x03, 0x03, 0x03, 0x1b, 0x0e}, /* 5 */
        {0x0e, 0x1b, 0x18, 0x1e, 0x1b, 0x1b, 0x1b, 0x1b, 0x0e}, /* 6 */
        {0x1f, 0x1b, 0x03, 0x06, 0x06, 0x0c, 0x0c, 0x0c, 0x0c}, /* 7 */
        {0x0e, 0x1b, 0x1b, 0x1b, 0x0e, 0x1b, 0x1b, 0x1b, 0x0e}, /* 8 */
        {0x0e, 0x1b, 0x1b, 0x1b, 0x0f, 0x03, 0x03, 0x1b, 0x0e}, /* 9 */
    };
    static const uint8_t pct_glyph[9] = {
        0x19, 0x19, 0x02, 0x04, 0x04, 0x08, 0x13, 0x13, 0x00, /* % (w=5) */
    };
    if (ch >= '0' && ch <= '9') {
        *out_w = (ch == '1') ? 4 : 5;
        return digits[ch - '0'];
    }
    if (ch == '%') {
        *out_w = 5;
        return pct_glyph;
    }
    *out_w = 0;
    return 0;
}

static inline int32_t bp_measure_5x9(const char *str)
{
    int32_t w = 0;
    for (uint32_t i = 0; str[i]; i++) {
        int32_t gw = 0;
        bp_glyph_5x9(str[i], &gw);
        if (i > 0 && gw > 0)
            w += 1;
        w += gw;
    }
    return w;
}

static inline void bp_draw_5x9(const struct bp_surface *s, int32_t x, int32_t y,
                               const char *str, uint8_t r, uint8_t g, uint8_t b)
{
    int32_t cx = x;
    for (uint32_t i = 0; str[i]; i++) {
        int32_t gw = 0;
        const uint8_t *rows = bp_glyph_5x9(str[i], &gw);
        if (!rows)
            continue;
        for (int32_t ry = 0; ry < 9; ry++) {
            uint8_t bits = rows[ry];
            for (int32_t rx = 0; rx < gw; rx++) {
                if (bits & (0x10u >> rx))
                    bp_put_pixel(s, cx + rx, y + ry, r, g, b);
            }
        }
        cx += gw + 1;
    }
}

/* Tiny 4x7 charging bolt for Only Percentage mode when plugged in/charging. */
static inline void bp_draw_bolt_4x7(const struct bp_surface *s, int32_t x, int32_t y,
                                    uint8_t r, uint8_t g, uint8_t b)
{
    static const uint8_t bolt[7] = {0x02, 0x06, 0x0c, 0x0f, 0x06, 0x0c, 0x08};
    for (int32_t ry = 0; ry < 7; ry++) {
        for (int32_t rx = 0; rx < 4; rx++) {
            if (bolt[ry] & (0x08u >> rx))
                bp_put_pixel(s, x + rx, y + ry, r, g, b);
        }
    }
}

/* Crisp 3x5 / 4x5 compact digits for Inside Battery mode (fits "100" inside 22x9 interior). */
static inline const uint8_t *bp_glyph_compact(char ch, int32_t *out_w)
{
    static const uint8_t d[10][5] = {
        {0x0e, 0x0a, 0x0a, 0x0a, 0x0e}, /* 0 (w=3) */
        {0x0c, 0x04, 0x04, 0x04, 0x0e}, /* 1 (w=3) */
        {0x0e, 0x02, 0x0e, 0x08, 0x0e}, /* 2 */
        {0x0e, 0x02, 0x0e, 0x02, 0x0e}, /* 3 */
        {0x0a, 0x0a, 0x0e, 0x02, 0x02}, /* 4 */
        {0x0e, 0x08, 0x0e, 0x02, 0x0e}, /* 5 */
        {0x0e, 0x08, 0x0e, 0x0a, 0x0e}, /* 6 */
        {0x0e, 0x02, 0x02, 0x04, 0x04}, /* 7 */
        {0x0e, 0x0a, 0x0e, 0x0a, 0x0e}, /* 8 */
        {0x0e, 0x0a, 0x0e, 0x02, 0x0e}, /* 9 */
    };
    if (ch >= '0' && ch <= '9') {
        *out_w = 3;
        return d[ch - '0'];
    }
    *out_w = 0;
    return 0;
}

static inline void bp_draw_inside_battery(const struct bp_surface *s, int32_t bx, int32_t by,
                                          int32_t bw, int32_t bh, uint32_t pct)
{
    char text[6];
    uint32_t len = bp_format_pct(pct, 0, text);
    int32_t total_w = (int32_t)(len * 3u + (len > 1u ? (len - 1u) * 2u : 0u));
    /* Battery body excludes the 2 px right-hand terminal nub. */
    int32_t body_w = bw > 4 ? (bw - 2) : bw;
    int32_t x0 = bx + (body_w - total_w) / 2;
    int32_t y0 = by + (bh - 5) / 2;

    /* Pass 1: 1-pixel dark outline for crisp contrast on green/yellow/red/white fills. */
    int32_t cx = x0;
    for (uint32_t i = 0; i < len; i++) {
        int32_t gw = 0;
        const uint8_t *rows = bp_glyph_compact(text[i], &gw);
        if (!rows)
            continue;
        for (int32_t ry = 0; ry < 5; ry++) {
            for (int32_t rx = 0; rx < gw; rx++) {
                if (!(rows[ry] & (0x08u >> rx)))
                    continue;
                bp_put_pixel(s, cx + rx - 1, y0 + ry, 0x10, 0x10, 0x10);
                bp_put_pixel(s, cx + rx + 1, y0 + ry, 0x10, 0x10, 0x10);
                bp_put_pixel(s, cx + rx, y0 + ry - 1, 0x10, 0x10, 0x10);
                bp_put_pixel(s, cx + rx, y0 + ry + 1, 0x10, 0x10, 0x10);
            }
        }
        cx += gw + 2;
    }

    /* Pass 2: crisp bright white digits on top. */
    cx = x0;
    for (uint32_t i = 0; i < len; i++) {
        int32_t gw = 0;
        const uint8_t *rows = bp_glyph_compact(text[i], &gw);
        if (!rows)
            continue;
        for (int32_t ry = 0; ry < 5; ry++) {
            for (int32_t rx = 0; rx < gw; rx++) {
                if (rows[ry] & (0x08u >> rx))
                    bp_put_pixel(s, cx + rx, y0 + ry, 0xff, 0xff, 0xff);
            }
        }
        cx += gw + 2;
    }
}

#endif
