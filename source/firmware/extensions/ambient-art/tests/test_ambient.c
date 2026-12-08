/* SPDX-License-Identifier: GPL-3.0-only */

#include "ambient.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b)
{
    return (uint16_t)(((r & 0xf8u) << 8) | ((g & 0xfcu) << 3) | (b >> 3));
}

static void unpack(uint16_t p, uint8_t *r, uint8_t *g, uint8_t *b)
{
    uint32_t r5 = (p >> 11) & 31u;
    uint32_t g6 = (p >> 5) & 63u;
    uint32_t b5 = p & 31u;
    *r = (uint8_t)((r5 << 3) | (r5 >> 2));
    *g = (uint8_t)((g6 << 2) | (g6 >> 4));
    *b = (uint8_t)((b5 << 3) | (b5 >> 2));
}

static void fill_art(uint16_t *art, uint32_t w, uint32_t h, uint16_t color)
{
    for (uint32_t i = 0; i < w * h; i++)
        art[i] = color;
}

static void test_extract_vivid_and_monochrome(void)
{
    uint16_t art[64 * 64];
    uint8_t out[3];

    /* Vivid crimson cover */
    fill_art(art, 64, 64, rgb565(220, 30, 40));
    assert(ambient_extract_accent(art, 64, 64, 64, out) == 1);
    assert(out[0] > 190 && out[1] < 50 && out[2] < 60);

    /* Monochrome greyscale cover falls back cleanly with slight cool slate tint */
    fill_art(art, 64, 64, rgb565(120, 120, 120));
    assert(ambient_extract_accent(art, 64, 64, 64, out) == 1);
    assert(out[2] >= out[0]);

    /* Pure black cover falls back to subtle slate */
    fill_art(art, 64, 64, 0x0000);
    assert(ambient_extract_accent(art, 64, 64, 64, out) == 1);
    assert(out[2] > out[0] && out[2] > 60);
}

static void test_dark_and_light_target_tuning(void)
{
    uint8_t red[3] = {220, 30, 40};
    uint8_t dark_out[3], light_out[3];

    /* Dark Mode: visible controlled glow (~108 peak) over black */
    ambient_target_rgb(red, 0x0000, dark_out);
    assert(dark_out[0] >= 95 && dark_out[0] <= 120);
    assert(dark_out[0] > dark_out[1] * 2);

    /* Light Mode: soft pastel wash preserving dark-text contrast */
    ambient_target_rgb(red, 0xffff, light_out);
    assert(light_out[0] >= 225);
    assert(light_out[1] >= 145 && light_out[1] < 200);
    assert(light_out[0] > light_out[1] + 50);
}

static void test_coverflow_glow_and_reflection_baseline(void)
{
    uint16_t fb[AMBIENT_FB_W * AMBIENT_FB_H];
    uint16_t blue_art[128 * 128];
    uint16_t red_art[128 * 128];
    struct ambient_state st;

    memset(&st, 0, sizeof st);
    fill_art(blue_art, 128, 128, rgb565(20, 90, 230));
    fill_art(red_art, 128, 128, rgb565(230, 30, 30));

    /* Dark Mode Cover Flow */
    ambient_paint_coverflow(&st, fb, blue_art, 128, 128, 0x0000);
    uint8_t r, g, b;
    unpack(fb[80 * AMBIENT_FB_W + 160], &r, &g, &b);
    assert(b > 70 && b > r * 2);

    /* Reflection zone (y >= 140) MUST be exact base_bg565 (0x0000) */
    for (uint32_t y = 140; y < AMBIENT_FB_H; y++)
        for (uint32_t x = 0; x < AMBIENT_FB_W; x++)
            assert(fb[y * AMBIENT_FB_W + x] == 0x0000);

    /* Crossfade from blue to red over 20 frames */
    for (int f = 0; f < 20; f++)
        ambient_paint_coverflow(&st, fb, red_art, 128, 128, 0x0000);
    unpack(fb[80 * AMBIENT_FB_W + 160], &r, &g, &b);
    assert(r > 70 && r > b * 2);

    /* Light Mode Cover Flow */
    ambient_paint_coverflow(&st, fb, red_art, 128, 128, 0xffff);
    unpack(fb[80 * AMBIENT_FB_W + 160], &r, &g, &b);
    assert(r >= 225 && g < 215 && r > g + 30);
    for (uint32_t y = 140; y < AMBIENT_FB_H; y++)
        for (uint32_t x = 0; x < AMBIENT_FB_W; x++)
            assert(fb[y * AMBIENT_FB_W + x] == 0xffff);
}

static void test_now_playing_halo_bounds(void)
{
    uint16_t fb[AMBIENT_FB_W * AMBIENT_FB_H];
    uint16_t green_art[128 * 128];
    struct ambient_state st;

    memset(&st, 0, sizeof st);
    fill_art(green_art, 128, 128, rgb565(20, 210, 80));

    /* Dark Mode Now Playing */
    for (uint32_t i = 0; i < AMBIENT_FB_W * AMBIENT_FB_H; i++)
        fb[i] = 0x0000;
    ambient_paint_now_playing(&st, fb, green_art, 128, 128, 128, 0x0000);

    uint8_t r, g, b;
    unpack(fb[94 * AMBIENT_FB_W + 82], &r, &g, &b);
    assert(g > 70 && g > r * 2);

    /* Right-hand metadata area (x >= 220) and reflection zone (y >= 172) stay untouched */
    for (uint32_t y = 0; y < AMBIENT_FB_H; y++)
        for (uint32_t x = 220; x < AMBIENT_FB_W; x++)
            assert(fb[y * AMBIENT_FB_W + x] == 0x0000);
    for (uint32_t y = 172; y < AMBIENT_FB_H; y++)
        for (uint32_t x = 0; x < AMBIENT_FB_W; x++)
            assert(fb[y * AMBIENT_FB_W + x] == 0x0000);

    /* Light Mode Now Playing */
    for (uint32_t i = 0; i < AMBIENT_FB_W * AMBIENT_FB_H; i++)
        fb[i] = 0xffff;
    ambient_paint_now_playing(&st, fb, green_art, 128, 128, 128, 0xffff);
    unpack(fb[94 * AMBIENT_FB_W + 88], &r, &g, &b);
    assert(g >= 220 && r < 200 && g > r + 40);
    assert(fb[10 * AMBIENT_FB_W + 88] == 0xffff);
    assert(fb[175 * AMBIENT_FB_W + 88] == 0xffff);
    assert(fb[94 * AMBIENT_FB_W + 250] == 0xffff);
}

int main(void)
{
    test_extract_vivid_and_monochrome();
    test_dark_and_light_target_tuning();
    test_coverflow_glow_and_reflection_baseline();
    test_now_playing_halo_bounds();
    puts("ambient-art host tests passed");
    return 0;
}
