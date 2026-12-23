/* SPDX-License-Identifier: GPL-3.0-only */

#ifndef AMBIENT_ART_H
#define AMBIENT_ART_H

#include <stdint.h>

#define AMBIENT_FB_W 320u
#define AMBIENT_FB_H 240u
#define AMBIENT_LUT_LEVELS 64u

enum ambient_style {
    AMBIENT_STYLE_HALO = 0,
    AMBIENT_STYLE_FULL = 1,
    AMBIENT_STYLE_FROSTED = 2,
};

struct ambient_state {
    const uint16_t *last_pixels;
    uint32_t last_w;
    uint32_t last_h;
    uint32_t last_fp;
    uint16_t last_bg565;

    uint8_t extracted_rgb[3];
    uint8_t has_extracted;

    /* 8.8 fixed-point RGB for smooth crossfade across Cover Flow frames. */
    int32_t cur_r8;
    int32_t cur_g8;
    int32_t cur_b8;
    int32_t tgt_r8;
    int32_t tgt_g8;
    int32_t tgt_b8;
    uint8_t cur_valid;

    uint16_t lut_bg565;
    uint8_t lut_rgb[3];
    uint8_t lut_valid;
    uint16_t lut_lo[AMBIENT_LUT_LEVELS];
    uint16_t lut_hi[AMBIENT_LUT_LEVELS];
};

/* Initializes precomputed separable falloff profiles (idempotent). */
void ambient_init_tables(void);

/* Resets temporal state (e.g., on unload or mode switch). */
void ambient_reset_state(struct ambient_state *st);

/* Samples an 8x8 interior grid of an RGB565 cover and extracts a dominant
 * vibrant accent colour (or tasteful neutral tint for monochrome art). */
int ambient_extract_accent(const uint16_t *pixels, uint32_t w, uint32_t h, uint32_t stride_px,
                           uint8_t out_rgb[3]);

/* Computes the target peak glow RGB colour tuned for the active base RGB565
 * background (Dark Mode, Light Mode, or custom theme). */
void ambient_target_rgb(const uint8_t accent[3], uint16_t base_bg565, uint8_t out_rgb[3]);

/* Builds a 64-level dithered RGB565 gradient LUT from base_bg565 to glow_rgb. */
void ambient_build_lut(struct ambient_state *st, uint16_t base_bg565, const uint8_t glow_rgb[3]);

/* Renders the smooth crossfaded Cover Flow ambient glow into the 320x240 RGB565
 * framebuffer, fading cleanly back to base_bg565 at the reflection baseline. */
void ambient_paint_coverflow(struct ambient_state *st, uint16_t *fb, const uint16_t *center_pixels,
                             uint32_t tex_w, uint32_t tex_h, uint16_t base_bg565);

/* Extended Cover Flow painter supporting Halo, Full Screen, and Full + Frosted styles. */
void ambient_paint_coverflow_ex(struct ambient_state *st, uint16_t *fb,
                                const uint16_t *center_pixels, uint32_t tex_w, uint32_t tex_h,
                                uint16_t base_bg565, uint8_t style);

/* Renders the Now Playing radial ambient halo around the album art region into
 * the 320x240 RGB565 GL backbuffer, fading cleanly to base_bg565 before the
 * reflection baseline and right-hand metadata text. */
void ambient_paint_now_playing(struct ambient_state *st, uint16_t *fb, const uint16_t *art_pixels,
                               uint32_t art_w, uint32_t art_h, uint32_t art_stride_px,
                               uint16_t base_bg565);

/* Glass controls use a wider capsule around the speaker glyphs. */
void ambient_controls_glass(uint16_t *fb, uint16_t base, int volume);
void ambient_progress_glass(uint16_t *fb, uint16_t base_bg565);

/* Extended Now Playing painter supporting Halo, Full Screen, and Full + Frosted
 * (diffuse milky album-colour wash) styles. */
void ambient_paint_now_playing_ex(struct ambient_state *st, uint16_t *fb,
                                  const uint16_t *art_pixels, uint32_t art_w, uint32_t art_h,
                                  uint32_t art_stride_px, uint16_t base_bg565, uint8_t style);

#endif
