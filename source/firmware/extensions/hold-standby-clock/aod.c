/* SPDX-License-Identifier: GPL-3.0-only */

#include "aod.h"
#include "rv_ui.h"

#include <stddef.h>

struct aod_palette {
    rv_color bg;
    rv_color clock_fg;
    rv_color ampm_fg;
    rv_color title_fg;
    rv_color muted_fg;
    rv_color card_bg;
    rv_color card_border;
    rv_color bar_track;
    rv_color bar_fill;
    rv_color accent_fg;
};

static void palette_for(uint8_t style, uint8_t invert_aod, struct aod_palette *out) {
    (void)style;
    if (invert_aod) {
        /* High-contrast black-on-white palette for daylight / transflective LCD legibility.
         * Use non-grey RGB channels (R != G) that pack identically in RGB565 so appearance.rvx
         * Dark Mode fill_rect hooks never remap the white canvas back to black. */
        out->bg = RV_RGB(252, 253, 255);
        out->clock_fg = RV_RGB(12, 14, 18);
        out->ampm_fg = RV_RGB(74, 78, 86);
        out->title_fg = RV_RGB(16, 18, 22);
        out->muted_fg = RV_RGB(88, 92, 100);
        out->card_bg = RV_RGB(238, 241, 246);
        out->card_border = RV_RGB(196, 201, 210);
        out->bar_track = RV_RGB(208, 213, 220);
        out->bar_fill = RV_RGB(38, 42, 50);
        out->accent_fg = RV_RGB(28, 32, 40);
        return;
    }
    /* Clean low-glare silver/white monochrome palette on pure black for Always-On Display. */
    out->bg = RV_RGB(0, 0, 0);
    out->clock_fg = RV_RGB(212, 216, 222);
    out->ampm_fg = RV_RGB(154, 158, 166);
    out->title_fg = RV_RGB(198, 202, 208);
    out->muted_fg = RV_RGB(122, 126, 134);
    out->card_bg = RV_RGB(10, 11, 13);
    out->card_border = RV_RGB(34, 37, 42);
    out->bar_track = RV_RGB(30, 33, 38);
    out->bar_fill = RV_RGB(168, 174, 182);
    out->accent_fg = RV_RGB(178, 184, 192);
}

uint8_t aod_battery_percent(uint32_t raw_adc, int charging_state, const uint16_t table[15]) {
    if (!table)
        return 100u;
    if (raw_adc <= table[0])
        return (charging_state == 3) ? 0u : 0u;
    if (raw_adc >= table[14])
        return 100u;

    for (uint32_t i = 0; i < 14u; i++) {
        uint32_t lo = table[i];
        uint32_t hi = table[i + 1u];
        if (raw_adc < hi) {
            uint32_t span = (hi > lo) ? (hi - lo) : 1u;
            uint32_t frac = ((raw_adc - lo) * 100u + (span / 2u)) / span;
            uint32_t pct = (i * 100u + frac + 7u) / 14u;
            if (charging_state == 3 && pct >= 98u)
                pct = 100u;
            return (uint8_t)(pct > 100u ? 100u : pct);
        }
    }
    return 100u;
}

int aod_weekday(int year, int month, int day) {
    static const uint8_t t[12] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
    if (month < 1 || month > 12 || day < 1 || day > 31)
        return 0;
    if (month < 3)
        year -= 1;
    int w = (year + year / 4 - year / 100 + year / 400 + t[month - 1] + day) % 7;
    return w < 0 ? w + 7 : w;
}

void aod_format_time(uint8_t hour, uint8_t minute, int is_24h, char digits_out[8],
                     char ampm_out[4]) {
    uint8_t h = (hour < 24u) ? hour : 0u;
    uint8_t m = (minute < 60u) ? minute : 0u;
    uint32_t n = 0;

    if (is_24h) {
        digits_out[n++] = (char)('0' + (h / 10u));
        digits_out[n++] = (char)('0' + (h % 10u));
        ampm_out[0] = '\0';
    } else {
        uint8_t is_pm = (h >= 12u) ? 1u : 0u;
        uint8_t h12 = h % 12u;
        if (h12 == 0u)
            h12 = 12u;
        if (h12 >= 10u)
            digits_out[n++] = (char)('0' + (h12 / 10u));
        digits_out[n++] = (char)('0' + (h12 % 10u));
        ampm_out[0] = is_pm ? 'P' : 'A';
        ampm_out[1] = 'M';
        ampm_out[2] = '\0';
    }
    digits_out[n++] = ':';
    digits_out[n++] = (char)('0' + (m / 10u));
    digits_out[n++] = (char)('0' + (m % 10u));
    digits_out[n] = '\0';
}

void aod_format_date(uint16_t year, uint8_t month, uint8_t day, char *out, size_t cap) {
    static const char *const days[7] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    static const char *const months[12] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                           "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    if (!out || cap == 0u)
        return;
    if (month < 1u || month > 12u || day < 1u || day > 31u || year < 1970u) {
        out[0] = '\0';
        return;
    }
    int wd = aod_weekday((int)year, (int)month, (int)day);
    const char *wname = days[wd];
    const char *mname = months[month - 1u];
    char buf[20];
    size_t n = 0;
    for (size_t i = 0; wname[i] && n + 1u < sizeof buf; i++)
        buf[n++] = wname[i];
    if (n + 2u < sizeof buf) {
        buf[n++] = ',';
        buf[n++] = ' ';
    }
    for (size_t i = 0; mname[i] && n + 1u < sizeof buf; i++)
        buf[n++] = mname[i];
    if (n + 1u < sizeof buf)
        buf[n++] = ' ';
    if (day >= 10u && n + 1u < sizeof buf)
        buf[n++] = (char)('0' + (day / 10u));
    if (n + 1u < sizeof buf)
        buf[n++] = (char)('0' + (day % 10u));
    buf[n] = '\0';
    aod_copy_utf8(out, (uint32_t)cap, buf);
}

void aod_format_duration(uint32_t seconds, char *out, size_t cap) {
    if (!out || cap == 0u)
        return;
    uint32_t hours = seconds / 3600u;
    uint32_t mins = (seconds % 3600u) / 60u;
    uint32_t secs = seconds % 60u;
    char buf[16];
    size_t n = 0;

    if (hours > 0u) {
        if (hours >= 10u)
            buf[n++] = (char)('0' + ((hours / 10u) % 10u));
        buf[n++] = (char)('0' + (hours % 10u));
        buf[n++] = ':';
        buf[n++] = (char)('0' + (mins / 10u));
        buf[n++] = (char)('0' + (mins % 10u));
    } else {
        if (mins >= 10u)
            buf[n++] = (char)('0' + (mins / 10u));
        buf[n++] = (char)('0' + (mins % 10u));
    }
    buf[n++] = ':';
    buf[n++] = (char)('0' + (secs / 10u));
    buf[n++] = (char)('0' + (secs % 10u));
    buf[n] = '\0';
    aod_copy_utf8(out, (uint32_t)cap, buf);
}

uint32_t aod_copy_utf8(char *out, uint32_t cap, const char *src) {
    if (!out || cap == 0u)
        return 0u;
    if (!src) {
        out[0] = '\0';
        return 0u;
    }
    uint32_t n = 0u;
    while (src[n] && n + 1u < cap)
        n++;
    /* Never leave a truncated multi-byte UTF-8 sequence at the end. */
    while (n > 0u && (((uint8_t)src[n - 1u] & 0xc0u) == 0x80u)) {
        n--;
    }
    if (n > 0u && ((uint8_t)src[n - 1u] >= 0xc0u)) {
        uint8_t lead = (uint8_t)src[n - 1u];
        uint32_t seq_len = (lead >= 0xf0u) ? 4u : (lead >= 0xe0u) ? 3u : 2u;
        uint32_t avail = 0u;
        while (src[n - 1u + avail] && avail < seq_len && (n - 1u + avail) < cap - 1u)
            avail++;
        if (avail < seq_len)
            n--;
    } else if (src[n] != '\0') {
        /* If src[n] is a continuation byte, the lead byte was within the copy. */
        uint32_t start = n;
        while (start > 0u && (((uint8_t)src[start] & 0xc0u) == 0x80u))
            start--;
        if (((uint8_t)src[start] & 0xc0u) == 0xc0u) {
            uint8_t lead = (uint8_t)src[start];
            uint32_t seq_len = (lead >= 0xf0u) ? 4u : (lead >= 0xe0u) ? 3u : 2u;
            if (n - start < seq_len)
                n = start;
        }
    }
    for (uint32_t i = 0u; i < n; i++)
        out[i] = src[i];
    out[n] = '\0';
    return n;
}

void aod_rgb565_to_bw_bmap(uint16_t *dst_pixels, int dst_w, int dst_h, int dst_pitch,
                          const uint16_t *src_pixels, int src_w, int src_h, int src_stride_bytes,
                          int dim_aod) {
    if (!dst_pixels || !src_pixels || dst_w <= 0 || dst_h <= 0 || src_w <= 0 || src_h <= 0)
        return;
    if (dst_pitch < dst_w || src_stride_bytes < src_w * 2)
        return;

    static const uint8_t corner_in[4] = {3, 2, 1, 1};
    int src_stride_px = src_stride_bytes / 2;
    /* dim_aod: 1 = dim dark AOD, 0 = bright/inverted light card */
    uint16_t corner_px = dim_aod ? 0x0841u : 0xef9eu;
    uint16_t border_px = dim_aod ? 0x18c3u : 0xc65au;

    for (int y = 0; y < dst_h; y++) {
        int sy = (y * src_h) / dst_h;
        const uint16_t *srow = src_pixels + sy * src_stride_px;
        uint16_t *drow = dst_pixels + y * dst_pitch;

        int inset = 0;
        if (y < 4)
            inset = corner_in[y];
        else if (y >= dst_h - 4)
            inset = corner_in[dst_h - 1 - y];

        for (int x = 0; x < dst_w; x++) {
            if (x < inset || x >= dst_w - inset) {
                drow[x] = corner_px;
                continue;
            }
            if (y == 0 || y == dst_h - 1 || x == inset || x == dst_w - inset - 1) {
                drow[x] = border_px;
                continue;
            }
            int sx = (x * src_w) / dst_w;
            uint16_t px = srow[sx];
            uint32_t r5 = (px >> 11) & 31u;
            uint32_t g6 = (px >> 5) & 63u;
            uint32_t b5 = px & 31u;
            uint32_t r = (r5 << 3) | (r5 >> 2);
            uint32_t g = (g6 << 2) | (g6 >> 4);
            uint32_t b = (b5 << 3) | (b5 >> 2);
            uint32_t luma = (77u * r + 150u * g + 29u * b + 128u) >> 8;
            if (dim_aod)
                luma = (luma * 172u) >> 8;
            if (luma > 255u)
                luma = 255u;
            uint16_t gr5 = (uint16_t)(luma >> 3);
            uint16_t gg6 = (uint16_t)(luma >> 2);
            drow[x] = (uint16_t)((gr5 << 11) | (gg6 << 5) | gr5);
        }
    }
}

static void fill_rect(const struct rv_gfx *gfx, int x, int y, int w, int h, rv_color c) {
    if (w <= 0 || h <= 0)
        return;
    struct rv_rect r = {(int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h};
    gfx->fill(&r, c);
}

static void fill_rrect(const struct rv_gfx *gfx, int x, int y, int w, int h, int r, rv_color c) {
    static const uint8_t r2[2] = {1, 0};
    static const uint8_t r3[3] = {2, 1, 0};
    static const uint8_t r5[5] = {3, 2, 1, 1, 0};
    if (w <= 0 || h <= 0)
        return;
    if (r <= 1 || w < 2 * r || h < 2 * r) {
        fill_rect(gfx, x, y, w, h, c);
        return;
    }
    const uint8_t *insets = r3;
    if (r <= 2) {
        r = 2;
        insets = r2;
    } else if (r >= 5) {
        r = 5;
        insets = r5;
    } else {
        r = 3;
    }
    for (int i = 0; i < r; i++) {
        int in = insets[i];
        fill_rect(gfx, x + in, y + i, w - 2 * in, 1, c);
        fill_rect(gfx, x + in, y + h - 1 - i, w - 2 * in, 1, c);
    }
    fill_rect(gfx, x, y + r, w, h - 2 * r, c);
}

/* Crisp 28x52 rounded-stroke block digit geometry. */
enum {
    DIGIT_W = 28,
    DIGIT_H = 52,
    DIGIT_T = 7,
    DIGIT_GAP = 6,
    COLON_W = 10,
};

static void draw_digit(const struct rv_gfx *gfx, int x, int y, char ch, rv_color fg, rv_color bg) {
    const int w = DIGIT_W;
    const int h = DIGIT_H;
    const int t = DIGIT_T;
    const int mid_y = y + 22;

    switch (ch) {
    case '0':
        fill_rrect(gfx, x, y, w, h, 5, fg);
        fill_rrect(gfx, x + t, y + t, w - 2 * t, h - 2 * t, 2, bg);
        break;
    case '1':
        fill_rrect(gfx, x + 12, y, t, h, 2, fg);
        fill_rrect(gfx, x + 5, y + 3, 10, 6, 2, fg);
        fill_rrect(gfx, x + 8, y + 1, 9, 6, 2, fg);
        break;
    case '2':
        fill_rrect(gfx, x, y, w, t, 3, fg);
        fill_rrect(gfx, x + w - t, y, t, 29, 3, fg);
        fill_rrect(gfx, x, mid_y, w, t, 3, fg);
        fill_rrect(gfx, x, mid_y, t, h - 22, 3, fg);
        fill_rrect(gfx, x, y + h - t, w, t, 3, fg);
        break;
    case '3':
        fill_rrect(gfx, x, y, w, t, 3, fg);
        fill_rrect(gfx, x + 4, mid_y, w - 4, t, 3, fg);
        fill_rrect(gfx, x, y + h - t, w, t, 3, fg);
        fill_rrect(gfx, x + w - t, y, t, h, 3, fg);
        break;
    case '4':
        fill_rrect(gfx, x, y, t, 29, 3, fg);
        fill_rrect(gfx, x, mid_y, w, t, 3, fg);
        fill_rrect(gfx, x + w - t, y, t, h, 3, fg);
        break;
    case '5':
        fill_rrect(gfx, x, y, w, t, 3, fg);
        fill_rrect(gfx, x, y, t, 29, 3, fg);
        fill_rrect(gfx, x, mid_y, w, t, 3, fg);
        fill_rrect(gfx, x + w - t, mid_y, t, h - 22, 3, fg);
        fill_rrect(gfx, x, y + h - t, w, t, 3, fg);
        break;
    case '6':
        fill_rrect(gfx, x, y, w, h, 5, fg);
        fill_rrect(gfx, x + t, y + t, w - t, 15, 0, bg);
        fill_rrect(gfx, x + t, y + 29, w - 2 * t, 16, 2, bg);
        break;
    case '7':
        fill_rrect(gfx, x, y, w, t, 3, fg);
        fill_rrect(gfx, x + w - t, y, t, h, 3, fg);
        break;
    case '8':
        fill_rrect(gfx, x, y, w, h, 5, fg);
        fill_rrect(gfx, x + t, y + t, w - 2 * t, 15, 2, bg);
        fill_rrect(gfx, x + t, y + 29, w - 2 * t, 16, 2, bg);
        break;
    case '9':
        fill_rrect(gfx, x, y, w, h, 5, fg);
        fill_rrect(gfx, x + t, y + t, w - 2 * t, 15, 2, bg);
        fill_rrect(gfx, x, y + 29, w - t, 16, 0, bg);
        break;
    default:
        break;
    }
}

static int measure_clock_digits(const char *digits) {
    int total = 0;
    for (int i = 0; digits[i]; i++) {
        if (i > 0)
            total += DIGIT_GAP;
        total += (digits[i] == ':') ? COLON_W : DIGIT_W;
    }
    return total;
}

static void draw_clock_digits(const struct rv_gfx *gfx, int x, int y, const char *digits,
                              rv_color fg, rv_color bg) {
    int cx = x;
    for (int i = 0; digits[i]; i++) {
        if (digits[i] == ':') {
            fill_rrect(gfx, cx + 2, y + 14, 6, 6, 2, fg);
            fill_rrect(gfx, cx + 2, y + 32, 6, 6, 2, fg);
            cx += COLON_W + DIGIT_GAP;
        } else {
            draw_digit(gfx, cx, y, digits[i], fg, bg);
            cx += DIGIT_W + DIGIT_GAP;
        }
    }
}

/* Draw a crisp 9x11 padlock icon at (x, y). */
static void draw_padlock(const struct rv_gfx *gfx, int x, int y, rv_color fg, rv_color bg) {
    fill_rrect(gfx, x + 2, y, 5, 5, 2, fg);
    fill_rect(gfx, x + 3, y + 2, 3, 3, bg);
    fill_rrect(gfx, x, y + 4, 9, 7, 2, fg);
    fill_rect(gfx, x + 4, y + 6, 1, 3, bg);
}

/* Draw a 14x8 battery outline with proportional fill at (x, y). */
static void draw_battery_icon(const struct rv_gfx *gfx, int x, int y, uint8_t pct, int charging,
                              rv_color fg, rv_color bg, rv_color track) {
    fill_rrect(gfx, x, y, 13, 8, 2, fg);
    fill_rect(gfx, x + 1, y + 1, 11, 6, bg);
    fill_rect(gfx, x + 13, y + 2, 2, 4, fg);
    fill_rect(gfx, x + 2, y + 2, 9, 4, track);
    int fill_w = (int)((pct * 9u + 50u) / 100u);
    if (fill_w > 9)
        fill_w = 9;
    if (fill_w < 1 && pct > 0u)
        fill_w = 1;
    rv_color fill_col = charging ? RV_RGB(120, 210, 128) : fg;
    fill_rect(gfx, x + 2, y + 2, fill_w, 4, fill_col);
}

/* Draw a 9x9 play, pause, or stop glyph at (x, y). */
static void draw_play_state(const struct rv_gfx *gfx, int x, int y, uint8_t playing,
                            uint8_t paused, rv_color fg) {
    if (playing) {
        for (int col = 0; col < 5; col++) {
            int h = 9 - col * 2;
            fill_rect(gfx, x + col, y + col, 1, h, fg);
        }
    } else if (paused) {
        fill_rect(gfx, x + 1, y + 1, 2, 7, fg);
        fill_rect(gfx, x + 5, y + 1, 2, 7, fg);
    } else {
        fill_rect(gfx, x + 1, y + 1, 7, 7, fg);
    }
}

static void draw_ellipsized_text(const struct rv_gfx *gfx, int x, int y, int max_w, uint8_t font,
                                 rv_color color, const char *utf8) {
    if (!utf8 || !utf8[0] || max_w <= 0)
        return;
    if (gfx->measure(font, utf8) <= max_w) {
        gfx->text(x, y, font, color, utf8);
        return;
    }
    char buf[AOD_TITLE_MAX + 4];
    uint32_t len = aod_copy_utf8(buf, AOD_TITLE_MAX, utf8);
    while (len > 0u) {
        /* Step back one UTF-8 codepoint. */
        len--;
        while (len > 0u && (((uint8_t)buf[len] & 0xc0u) == 0x80u))
            len--;
        buf[len] = '.';
        buf[len + 1u] = '.';
        buf[len + 2u] = '.';
        buf[len + 3u] = '\0';
        if (gfx->measure(font, buf) <= max_w) {
            gfx->text(x, y, font, color, buf);
            return;
        }
    }
}

void aod_draw_screen(const struct rv_gfx *gfx, int width, int height,
                     const struct aod_view_state *st, const void *art_bmap) {
    if (!gfx || !st || width <= 0 || height <= 0)
        return;

    struct aod_palette pal;
    palette_for(st->style, st->invert_aod, &pal);

    fill_rect(gfx, 0, 0, width, height, pal.bg);

    /* 1. Top status strip: Date on left, Hold lock (when locked) + Battery % on right. */
    int top_pad = (height >= 236) ? 14 : 10;
    if (st->show_status) {
        char date_str[24];
        aod_format_date(st->year, st->month, st->day, date_str, sizeof date_str);
        if (date_str[0])
            gfx->text(18, top_pad, RV_FONT_TEXT, pal.muted_fg, date_str);

        char bat_str[8];
        uint32_t bn = 0;
        uint8_t pct = st->battery_pct;
        if (pct >= 100u) {
            bat_str[bn++] = '1';
            bat_str[bn++] = '0';
            bat_str[bn++] = '0';
        } else {
            if (pct >= 10u)
                bat_str[bn++] = (char)('0' + (pct / 10u));
            bat_str[bn++] = (char)('0' + (pct % 10u));
        }
        bat_str[bn++] = '%';
        bat_str[bn] = '\0';

        int bat_tw = gfx->measure(RV_FONT_TEXT, bat_str);
        int right_x = width - 18 - bat_tw;
        gfx->text(right_x, top_pad, RV_FONT_TEXT, pal.muted_fg, bat_str);
        draw_battery_icon(gfx, right_x - 20, top_pad + 3, pct, st->charging, pal.muted_fg, pal.bg,
                          pal.bar_track);
        if (st->hold_locked)
            draw_padlock(gfx, right_x - 35, top_pad + 1, pal.accent_fg, pal.bg);
    }

    /* 2. Large centered clock hero. */
    char digits[8];
    char ampm[4];
    aod_format_time(st->hour, st->minute, st->is_24h, digits, ampm);

    int track_visible = (st->show_track && st->has_track) ? 1 : 0;
    int digits_w = measure_clock_digits(digits);
    int ampm_w = ampm[0] ? (gfx->measure(RV_FONT_TITLE, ampm) + 8) : 0;
    int total_clock_w = digits_w + ampm_w;
    int clock_x = (width - total_clock_w) / 2;
    if (clock_x < 12)
        clock_x = 12;

    int clock_y = track_visible
                      ? (height >= 236 ? 50 : 42)
                      : (st->show_status ? (height >= 236 ? 86 : 74) : (height - DIGIT_H) / 2);
    draw_clock_digits(gfx, clock_x, clock_y, digits, pal.clock_fg, pal.bg);
    if (ampm[0])
        gfx->text(clock_x + digits_w + 8, clock_y + DIGIT_H - 17, RV_FONT_TITLE, pal.ampm_fg, ampm);

    if (!track_visible) {
        if (st->show_status && st->hold_locked) {
            struct rv_rect hint = {0, (int16_t)(clock_y + DIGIT_H + 18), (int16_t)width, 18};
            gfx->text_in(&hint, RV_FONT_TEXT, pal.muted_fg, "Hold Locked", RV_ALIGN_CENTER);
        }
        return;
    }

    /* 3. Now Playing card at the bottom half of the lock screen. */
    int card_x = 14;
    int card_h = (height >= 236) ? 88 : 84;
    int card_y = (height >= 236) ? 132 : 114;
    int card_w = width - 28;
    fill_rrect(gfx, card_x, card_y, card_w, card_h, 5, pal.card_border);
    fill_rrect(gfx, card_x + 1, card_y + 1, card_w - 2, card_h - 2, 5, pal.card_bg);

    int has_art = (st->show_art && art_bmap != NULL) ? 1 : 0;
    int text_x = card_x + 14;
    if (has_art) {
        int art_x = card_x + 12;
        int art_y = card_y + (card_h - AOD_ART_SIZE) / 2;
        gfx->bmap(art_x, art_y, art_bmap);
        text_x = art_x + AOD_ART_SIZE + 12;
    }
    int text_w = (card_x + card_w - 14) - text_x;

    /* Title row with play/pause glyph. */
    draw_play_state(gfx, text_x, card_y + 16, st->is_playing, st->is_paused, pal.accent_fg);
    const char *title = st->title[0] ? st->title : "Unknown Track";
    draw_ellipsized_text(gfx, text_x + 13, card_y + 12, text_w - 13, RV_FONT_TITLE, pal.title_fg,
                         title);

    /* Artist row. */
    const char *artist = st->artist[0] ? st->artist : "Unknown Artist";
    draw_ellipsized_text(gfx, text_x, card_y + 32, text_w, RV_FONT_TEXT, pal.muted_fg, artist);

    /* Progress bar + elapsed / total timestamps. */
    int bar_y = card_y + 54;
    fill_rrect(gfx, text_x, bar_y, text_w, 4, 2, pal.bar_track);
    if (st->duration_ms > 0u) {
        uint32_t clamped = (st->elapsed_ms > st->duration_ms) ? st->duration_ms : st->elapsed_ms;
        int fill_w = (int)(((uint64_t)clamped * (uint64_t)text_w) / st->duration_ms);
        if (fill_w > 0)
            fill_rrect(gfx, text_x, bar_y, fill_w, 4, 2, pal.bar_fill);
    }

    char elapsed_str[16];
    char dur_str[16];
    aod_format_duration(st->elapsed_ms / 1000u, elapsed_str, sizeof elapsed_str);
    aod_format_duration(st->duration_ms / 1000u, dur_str, sizeof dur_str);
    gfx->text(text_x, card_y + 62, RV_FONT_TEXT, pal.muted_fg, elapsed_str);
    int dur_w = gfx->measure(RV_FONT_TEXT, dur_str);
    gfx->text(text_x + text_w - dur_w, card_y + 62, RV_FONT_TEXT, pal.muted_fg, dur_str);
}
