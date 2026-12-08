/* SPDX-License-Identifier: GPL-3.0-only */

/* Fast fixed-point album-art accent extractor and separable elliptical ambient
 * glow renderer for Cover Flow and Now Playing (320x240 RGB565). */

#include "ambient.h"
#include <stddef.h>

#ifdef __arm__
#define AMBIENT_ARM __attribute__((target("arm"), noinline))
#else
#define AMBIENT_ARM
#endif

/* Cover Flow glow vertical fade ends right at the reflection baseline so
 * Apple's pre-baked RGB565 reflections blend seamlessly into base_bg565. */
#define CF_GLOW_END_Y 140u

/* Now Playing album art occupies ~x=14..148, y=32..166 (centered ~82, 99).
 * The halo blooms softly around the top, left, and right edges of the cover
 * and fades cleanly back to base_bg565 before the reflection baseline. */
#define NP_X0 0u
#define NP_X1 220u
#define NP_Y0 16u
#define NP_Y1 172u

static uint8_t tables_ready;
static uint8_t cf_gx[AMBIENT_FB_W];
static uint8_t cf_gy[CF_GLOW_END_Y];
static uint8_t np_gx[NP_X1 - NP_X0];
static uint8_t np_gy[NP_Y1 - NP_Y0];

static inline uint32_t smooth_quad(uint32_t dist, uint32_t radius)
{
    if (dist >= radius || !radius)
        return 0u;
    /* Smooth cubic-like falloff: (1 - (d/r)^2)^2 in 0..255. */
    uint32_t q = (dist * 256u) / radius;
    uint32_t t = 256u - ((q * q) >> 8);
    uint32_t v = (t * t) >> 8;
    return v > 255u ? 255u : v;
}

void ambient_init_tables(void)
{
    if (tables_ready)
        return;

    /* Cover Flow horizontal: wide stage glow peaking behind center (x=160),
     * gently tapering toward the left/right edges while staying visible behind
     * adjacent tilted covers. */
    for (uint32_t x = 0; x < AMBIENT_FB_W; x++) {
        uint32_t d = x > 160u ? x - 160u : 160u - x;
        uint32_t fall = smooth_quad(d, 210u);
        uint32_t v = 42u + ((fall * 213u) >> 8);
        cf_gx[x] = (uint8_t)(v > 255u ? 255u : v);
    }

    /* Cover Flow vertical: rises from status bar to peak behind covers (y=80),
     * then tapers smoothly to exact 0 at CF_GLOW_END_Y (reflection baseline). */
    for (uint32_t y = 0; y < CF_GLOW_END_Y; y++) {
        uint32_t v;
        if (y <= 80u) {
            uint32_t d = 80u - y;
            uint32_t fall = smooth_quad(d, 104u);
            v = 72u + ((fall * 183u) >> 8);
        } else {
            uint32_t d = y - 80u;
            v = smooth_quad(d, CF_GLOW_END_Y - 80u);
        }
        cf_gy[y] = (uint8_t)(v > 255u ? 255u : v);
    }

    /* Now Playing horizontal halo centered at x=88, fading to exact 0 at x=220. */
    for (uint32_t x = NP_X0; x < NP_X1; x++) {
        uint32_t d = x > 88u ? x - 88u : 88u - x;
        uint32_t r = x > 88u ? (NP_X1 - 88u) : 112u;
        np_gx[x - NP_X0] = (uint8_t)smooth_quad(d, r);
    }

    /* Now Playing vertical halo centered at y=94, fading to exact 0 at y=16 and y=172. */
    for (uint32_t y = NP_Y0; y < NP_Y1; y++) {
        uint32_t d = y > 94u ? y - 94u : 94u - y;
        uint32_t r = y > 94u ? (NP_Y1 - 94u) : (94u - NP_Y0);
        np_gy[y - NP_Y0] = (uint8_t)smooth_quad(d, r);
    }

    tables_ready = 1;
}

void ambient_reset_state(struct ambient_state *st)
{
    if (!st)
        return;
    st->last_pixels = NULL;
    st->last_w = 0;
    st->last_h = 0;
    st->last_fp = 0;
    st->has_extracted = 0;
    st->cur_valid = 0;
    st->lut_valid = 0;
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

static inline uint16_t pack_565_dither(int32_t r, int32_t g, int32_t b, int32_t bias)
{
    int32_t rr = r + bias;
    int32_t gg = g + (bias >> 1);
    int32_t bb = b + bias;
    if (rr < 0)
        rr = 0;
    else if (rr > 255)
        rr = 255;
    if (gg < 0)
        gg = 0;
    else if (gg > 255)
        gg = 255;
    if (bb < 0)
        bb = 0;
    else if (bb > 255)
        bb = 255;
    return (uint16_t)((((uint32_t)rr & 0xf8u) << 8) | (((uint32_t)gg & 0xfcu) << 3) |
                      ((uint32_t)bb >> 3));
}

static uint32_t tex_fingerprint(const uint16_t *pixels, uint32_t w, uint32_t h, uint32_t stride_px)
{
    uint32_t x1 = w >> 2, x2 = w >> 1, x3 = w - 1u - (w >> 2);
    uint32_t y1 = h >> 2, y2 = h >> 1, y3 = h - 1u - (h >> 2);
    uint32_t hval = 2166136261u;
    uint16_t s[5] = {
        pixels[y1 * stride_px + x1], pixels[y1 * stride_px + x3], pixels[y2 * stride_px + x2],
        pixels[y3 * stride_px + x1], pixels[y3 * stride_px + x3],
    };
    for (uint32_t i = 0; i < 5u; i++)
        hval = (hval ^ s[i]) * 16777619u;
    return hval;
}

int ambient_extract_accent(const uint16_t *pixels, uint32_t w, uint32_t h, uint32_t stride_px,
                           uint8_t out_rgb[3])
{
    if (!pixels || !out_rgb || w < 8u || h < 8u || stride_px < w)
        return 0;

    uint32_t x0 = w >> 3;
    uint32_t y0 = h >> 3;
    uint32_t span_x = w - (x0 << 1);
    uint32_t span_y = h - (y0 << 1);

    uint32_t vib_r = 0, vib_g = 0, vib_b = 0, vib_w = 0;
    uint32_t avg_r = 0, avg_g = 0, avg_b = 0, avg_n = 0;

    for (uint32_t gy = 0; gy < 8u; gy++) {
        uint32_t py = y0 + (gy * span_y) / 8u;
        const uint16_t *row = pixels + py * stride_px;
        for (uint32_t gx = 0; gx < 8u; gx++) {
            uint32_t px = x0 + (gx * span_x) / 8u;
            uint8_t r, g, b;
            unpack_565(row[px], &r, &g, &b);

            uint32_t hi = r > g ? (r > b ? r : b) : (g > b ? g : b);
            uint32_t lo = r < g ? (r < b ? r : b) : (g < b ? g : b);
            uint32_t chroma = hi - lo;

            if (hi >= 16u) {
                avg_r += r;
                avg_g += g;
                avg_b += b;
                avg_n++;
            }

            if (hi >= 22u && lo <= 236u && chroma >= 22u) {
                /* Quadratic chroma weighting favours vivid cover accents over muddy greys. */
                uint32_t wt = (chroma * chroma) >> 5;
                if (wt == 0u)
                    wt = 1u;
                vib_r += (uint32_t)r * wt;
                vib_g += (uint32_t)g * wt;
                vib_b += (uint32_t)b * wt;
                vib_w += wt;
            }
        }
    }

    if (vib_w >= 64u) {
        out_rgb[0] = (uint8_t)(vib_r / vib_w);
        out_rgb[1] = (uint8_t)(vib_g / vib_w);
        out_rgb[2] = (uint8_t)(vib_b / vib_w);
    } else if (avg_n > 0u) {
        uint32_t r = avg_r / avg_n;
        uint32_t g = avg_g / avg_n;
        uint32_t b = avg_b / avg_n;
        /* Monochrome / B&W album art: add a subtle cool slate hint so the glow
         * reads cleanly instead of flat muddy grey. */
        uint32_t hi = r > g ? (r > b ? r : b) : (g > b ? g : b);
        uint32_t lo = r < g ? (r < b ? r : b) : (g < b ? g : b);
        if (hi - lo < 18u) {
            r = (r * 3u + 68u) >> 2;
            g = (g * 3u + 88u) >> 2;
            b = (b * 3u + 114u) >> 2;
        }
        out_rgb[0] = (uint8_t)(r > 255u ? 255u : r);
        out_rgb[1] = (uint8_t)(g > 255u ? 255u : g);
        out_rgb[2] = (uint8_t)(b > 255u ? 255u : b);
    } else {
        out_rgb[0] = 68u;
        out_rgb[1] = 88u;
        out_rgb[2] = 114u;
    }
    return 1;
}

static inline int32_t clamp255(int32_t v)
{
    return v < 0 ? 0 : (v > 255 ? 255 : v);
}

void ambient_target_rgb(const uint8_t accent[3], uint16_t base_bg565, uint8_t out_rgb[3])
{
    uint8_t bg_r, bg_g, bg_b;
    unpack_565(base_bg565, &bg_r, &bg_g, &bg_b);
    uint32_t bg_luma = (54u * bg_r + 183u * bg_g + 19u * bg_b) >> 8;
    int is_dark = bg_luma < 128u;

    int32_t r = accent[0];
    int32_t g = accent[1];
    int32_t b = accent[2];

    /* Slight saturation lift (+25% away from luminance) for clean hue presence. */
    int32_t luma = (54 * r + 183 * g + 19 * b) >> 8;
    r = clamp255(luma + (((r - luma) * 5) >> 2));
    g = clamp255(luma + (((g - luma) * 5) >> 2));
    b = clamp255(luma + (((b - luma) * 5) >> 2));

    int32_t hi = r > g ? (r > b ? r : b) : (g > b ? g : b);
    if (hi < 1)
        hi = 1;

    if (is_dark) {
        /* Rich cinema ambient glow over dark backgrounds: normalize peak to
         * ~108 so the hue is vivid on the 16-bit LCD while white text stays crisp. */
        const int32_t dark_peak = 108;
        int32_t gr = (r * dark_peak) / hi;
        int32_t gg = (g * dark_peak) / hi;
        int32_t gb = (b * dark_peak) / hi;
        out_rgb[0] = (uint8_t)clamp255((int32_t)bg_r + gr);
        out_rgb[1] = (uint8_t)clamp255((int32_t)bg_g + gg);
        out_rgb[2] = (uint8_t)clamp255((int32_t)bg_b + gb);
    } else {
        /* Airy pastel wash over light backgrounds: normalize accent to ~212,
         * then blend 42% into base_bg so dark UI text remains high-contrast. */
        const int32_t light_norm = 212;
        int32_t ar = (r * light_norm) / hi;
        int32_t ag = (g * light_norm) / hi;
        int32_t ab = (b * light_norm) / hi;
        out_rgb[0] = (uint8_t)clamp255(((int32_t)bg_r * 148 + ar * 108) >> 8);
        out_rgb[1] = (uint8_t)clamp255(((int32_t)bg_g * 148 + ag * 108) >> 8);
        out_rgb[2] = (uint8_t)clamp255(((int32_t)bg_b * 148 + ab * 108) >> 8);
    }
}

void ambient_build_lut(struct ambient_state *st, uint16_t base_bg565, const uint8_t glow_rgb[3])
{
    if (st->lut_valid && st->lut_bg565 == base_bg565 && st->lut_rgb[0] == glow_rgb[0] &&
        st->lut_rgb[1] == glow_rgb[1] && st->lut_rgb[2] == glow_rgb[2])
        return;

    uint8_t bg_r, bg_g, bg_b;
    unpack_565(base_bg565, &bg_r, &bg_g, &bg_b);

    st->lut_lo[0] = base_bg565;
    st->lut_hi[0] = base_bg565;
    for (uint32_t i = 1u; i < AMBIENT_LUT_LEVELS; i++) {
        int32_t r = (int32_t)bg_r + (((int32_t)glow_rgb[0] - (int32_t)bg_r) * (int32_t)i) / 63;
        int32_t g = (int32_t)bg_g + (((int32_t)glow_rgb[1] - (int32_t)bg_g) * (int32_t)i) / 63;
        int32_t b = (int32_t)bg_b + (((int32_t)glow_rgb[2] - (int32_t)bg_b) * (int32_t)i) / 63;
        st->lut_lo[i] = pack_565_dither(r, g, b, 2);
        st->lut_hi[i] = pack_565_dither(r, g, b, 6);
    }

    st->lut_bg565 = base_bg565;
    st->lut_rgb[0] = glow_rgb[0];
    st->lut_rgb[1] = glow_rgb[1];
    st->lut_rgb[2] = glow_rgb[2];
    st->lut_valid = 1;
}

AMBIENT_ARM static void fill_flat_rows(uint16_t *fb, uint32_t y_start, uint32_t y_end,
                                       uint16_t bg565)
{
    uint32_t fill32 = (uint32_t)bg565 | ((uint32_t)bg565 << 16);
    uint32_t *p = (uint32_t *)(fb + y_start * AMBIENT_FB_W);
    uint32_t *end = (uint32_t *)(fb + y_end * AMBIENT_FB_W);
    while (p + 8 <= end) {
        p[0] = fill32;
        p[1] = fill32;
        p[2] = fill32;
        p[3] = fill32;
        p[4] = fill32;
        p[5] = fill32;
        p[6] = fill32;
        p[7] = fill32;
        p += 8;
    }
    while (p < end)
        *p++ = fill32;
}

AMBIENT_ARM static void paint_coverflow_rows(uint16_t *fb, const uint16_t *lut_lo,
                                             const uint16_t *lut_hi)
{
    for (uint32_t y = 0; y < CF_GLOW_END_Y; y++) {
        uint32_t gy = cf_gy[y];
        uint32_t *dst = (uint32_t *)(fb + y * AMBIENT_FB_W);
        const uint16_t *even_lut = (y & 1u) ? lut_hi : lut_lo;
        const uint16_t *odd_lut = (y & 1u) ? lut_lo : lut_hi;
        const uint8_t *gx = cf_gx;

        for (uint32_t x = 0; x < AMBIENT_FB_W; x += 2u) {
            uint32_t i0 = (gy * gx[x]) >> 10;
            uint32_t i1 = (gy * gx[x + 1u]) >> 10;
            if (i0 > 63u)
                i0 = 63u;
            if (i1 > 63u)
                i1 = 63u;
            *dst++ = (uint32_t)even_lut[i0] | ((uint32_t)odd_lut[i1] << 16);
        }
    }
}

AMBIENT_ARM static void paint_now_playing_region(uint16_t *fb, const uint16_t *lut_lo,
                                                 const uint16_t *lut_hi)
{
    for (uint32_t y = NP_Y0; y < NP_Y1; y++) {
        uint32_t gy = np_gy[y - NP_Y0];
        if (!gy)
            continue;
        uint32_t *dst = (uint32_t *)(fb + y * AMBIENT_FB_W + NP_X0);
        const uint16_t *even_lut = (y & 1u) ? lut_hi : lut_lo;
        const uint16_t *odd_lut = (y & 1u) ? lut_lo : lut_hi;
        const uint8_t *gx = np_gx;

        for (uint32_t x = 0; x < (NP_X1 - NP_X0); x += 2u) {
            uint32_t i0 = (gy * gx[x]) >> 10;
            uint32_t i1 = (gy * gx[x + 1u]) >> 10;
            if (i0 > 63u)
                i0 = 63u;
            if (i1 > 63u)
                i1 = 63u;
            *dst++ = (uint32_t)even_lut[i0] | ((uint32_t)odd_lut[i1] << 16);
        }
    }
}

static void step_channel(int32_t *cur, int32_t tgt)
{
    int32_t diff = tgt - *cur;
    if (diff > -8 && diff < 8) {
        *cur = tgt;
    } else {
        int32_t delta = diff / 5;
        if (delta == 0)
            delta = diff > 0 ? 1 : -1;
        *cur += delta;
    }
}

void ambient_paint_coverflow(struct ambient_state *st, uint16_t *fb, const uint16_t *center_pixels,
                             uint32_t tex_w, uint32_t tex_h, uint16_t base_bg565)
{
    if (!st || !fb)
        return;
    ambient_init_tables();

    int bg_changed = !st->cur_valid || st->last_bg565 != base_bg565;

    if (center_pixels && tex_w >= 8u && tex_h >= 8u) {
        uint32_t fp = tex_fingerprint(center_pixels, tex_w, tex_h, tex_w);
        if (!st->has_extracted || st->last_pixels != center_pixels || st->last_w != tex_w ||
            st->last_h != tex_h || st->last_fp != fp) {
            if (ambient_extract_accent(center_pixels, tex_w, tex_h, tex_w, st->extracted_rgb)) {
                st->last_pixels = center_pixels;
                st->last_w = tex_w;
                st->last_h = tex_h;
                st->last_fp = fp;
                st->has_extracted = 1;
            }
        }
    }

    if (!st->has_extracted) {
        fill_flat_rows(fb, 0u, AMBIENT_FB_H, base_bg565);
        return;
    }

    uint8_t target[3];
    ambient_target_rgb(st->extracted_rgb, base_bg565, target);
    st->tgt_r8 = (int32_t)target[0] << 8;
    st->tgt_g8 = (int32_t)target[1] << 8;
    st->tgt_b8 = (int32_t)target[2] << 8;

    if (bg_changed) {
        st->cur_r8 = st->tgt_r8;
        st->cur_g8 = st->tgt_g8;
        st->cur_b8 = st->tgt_b8;
        st->cur_valid = 1;
        st->last_bg565 = base_bg565;
    } else {
        step_channel(&st->cur_r8, st->tgt_r8);
        step_channel(&st->cur_g8, st->tgt_g8);
        step_channel(&st->cur_b8, st->tgt_b8);
    }

    uint8_t cur_rgb[3] = {
        (uint8_t)(st->cur_r8 >> 8),
        (uint8_t)(st->cur_g8 >> 8),
        (uint8_t)(st->cur_b8 >> 8),
    };
    ambient_build_lut(st, base_bg565, cur_rgb);

    paint_coverflow_rows(fb, st->lut_lo, st->lut_hi);
    fill_flat_rows(fb, CF_GLOW_END_Y, AMBIENT_FB_H, base_bg565);
}

void ambient_paint_now_playing(struct ambient_state *st, uint16_t *fb, const uint16_t *art_pixels,
                               uint32_t art_w, uint32_t art_h, uint32_t art_stride_px,
                               uint16_t base_bg565)
{
    if (!st || !fb || !art_pixels || art_w < 8u || art_h < 8u || art_stride_px < art_w)
        return;
    ambient_init_tables();

    uint32_t fp = tex_fingerprint(art_pixels, art_w, art_h, art_stride_px);
    if (!st->has_extracted || st->last_pixels != art_pixels || st->last_w != art_w ||
        st->last_h != art_h || st->last_fp != fp) {
        if (!ambient_extract_accent(art_pixels, art_w, art_h, art_stride_px, st->extracted_rgb))
            return;
        st->last_pixels = art_pixels;
        st->last_w = art_w;
        st->last_h = art_h;
        st->last_fp = fp;
        st->has_extracted = 1;
    }

    uint8_t glow_rgb[3];
    ambient_target_rgb(st->extracted_rgb, base_bg565, glow_rgb);
    ambient_build_lut(st, base_bg565, glow_rgb);
    paint_now_playing_region(fb, st->lut_lo, st->lut_hi);
}
