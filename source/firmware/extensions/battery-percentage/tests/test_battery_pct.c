/* SPDX-License-Identifier: GPL-3.0-only */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "../battery_pct.h"

/* Apple RetailOS 2.0.5 Battery_AdcTable at 0x089d34da. */
static const uint16_t apple_table[15] = {
    675, 721, 732, 750, 761, 769, 776, 784, 792, 801, 825, 847, 865, 877, 901,
};

static void test_adc_to_percent(void)
{
    assert(battery_adc_to_percent(0, apple_table) == 0);
    assert(battery_adc_to_percent(675, apple_table) == 0);
    assert(battery_adc_to_percent(901, apple_table) == 100);
    assert(battery_adc_to_percent(1023, apple_table) == 100);

    /* Monotonic across full 0..1023 ADC range. */
    uint32_t prev = 0;
    for (uint32_t raw = 0; raw <= 1023; raw++) {
        uint32_t p = battery_adc_to_percent(raw, apple_table);
        assert(p >= prev && p <= 100);
        prev = p;
    }

    /* QEMU default PMUBATT=844 falls cleanly around 78%. */
    uint32_t qemu_pct = battery_adc_to_percent(844, apple_table);
    assert(qemu_pct >= 75 && qemu_pct <= 82);
}

static void test_format_pct(void)
{
    char buf[6];
    assert(bp_format_pct(0, 1, buf) == 2 && strcmp(buf, "0%") == 0);
    assert(bp_format_pct(7, 0, buf) == 1 && strcmp(buf, "7") == 0);
    assert(bp_format_pct(78, 1, buf) == 3 && strcmp(buf, "78%") == 0);
    assert(bp_format_pct(100, 1, buf) == 4 && strcmp(buf, "100%") == 0);
    assert(bp_format_pct(100, 0, buf) == 3 && strcmp(buf, "100") == 0);
    assert(bp_format_pct(150, 1, buf) == 4 && strcmp(buf, "100%") == 0);
}

static void test_surface_draw_modes(void)
{
    uint16_t fb565[320 * 24];
    for (int i = 0; i < 320 * 24; i++)
        fb565[i] = 0xffffu; /* bright light status bar */

    struct bp_surface s = {
        .pixels = (uint8_t *)fb565,
        .stride = 320 * 2,
        .width = 320,
        .height = 24,
        .bpp = 2,
        .byte_swapped = 0,
    };

    assert(bp_pixel_luma(&s, 280, 10) >= 240);

    /* Near Battery: dark text drawn on light background. */
    bp_draw_5x9(&s, 260, 6, "78%", 0x14, 0x14, 0x14);
    int dark_pixels = 0;
    for (int y = 6; y < 15; y++)
        for (int x = 260; x < 285; x++)
            if (fb565[y * 320 + x] != 0xffffu)
                dark_pixels++;
    assert(dark_pixels > 25);

    /* Column clear erases stale percentage completely. */
    bp_fill_from_column(&s, 255, 289, 2, 18, 254);
    for (int y = 6; y < 15; y++)
        for (int x = 260; x < 285; x++)
            assert(fb565[y * 320 + x] == 0xffffu);

    /* Inside Battery: draws outlined white digits inside 26x13 green icon. */
    uint16_t green = bp_pack_rgb565(0x30, 0xc0, 0x40, 0);
    for (int y = 4; y < 17; y++)
        for (int x = 289; x < 315; x++)
            fb565[y * 320 + x] = green;
    bp_draw_inside_battery(&s, 289, 4, 26, 13, 100);
    int white_px = 0, outline_px = 0;
    for (int y = 4; y < 17; y++) {
        for (int x = 289; x < 315; x++) {
            uint16_t v = fb565[y * 320 + x];
            if (v == 0xffffu)
                white_px++;
            else if (v != green)
                outline_px++;
        }
    }
    assert(white_px >= 20 && outline_px >= 20);

    /* BGRA8888 surface + bolt rendering check. */
    uint8_t fb32[320 * 24 * 4];
    memset(fb32, 0x20, sizeof fb32);
    struct bp_surface s32 = {
        .pixels = fb32,
        .stride = 320 * 4,
        .width = 320,
        .height = 24,
        .bpp = 4,
        .byte_swapped = 0,
    };
    assert(bp_pixel_luma(&s32, 280, 10) < 64);
    bp_draw_5x9(&s32, 285, 6, "85%", 0xf2, 0xf2, 0xf2);
    bp_draw_bolt_4x7(&s32, 308, 7, 0x28, 0xb8, 0x38);
    assert(bp_pixel_luma(&s32, 309, 10) > 64);

    /* Only Percentage regression: two consecutive frames of "100%" + bolt
     * cleared from the right margin (bx + bw + 2) must not smear horizontal
     * lines from the '1' glyph across the percentage area. */
    for (int i = 0; i < 320 * 24; i++)
        fb565[i] = 0xffffu;
    int32_t bx = 289, by = 4, bw = 26, bh = 13;
    int32_t sample_x = bx + bw + 2;
    int32_t tw = bp_measure_5x9("100%");
    int32_t tx = bx + bw - tw - 6; /* 287 == bx - 2 */
    int32_t ty = by + (bh - 9) / 2;
    for (int frame = 0; frame < 2; frame++) {
        bp_fill_from_column(&s, tx - 1, bx + bw + 1, by, by + bh, sample_x);
        bp_draw_5x9(&s, tx, ty, "100%", 0x14, 0x14, 0x14);
        bp_draw_bolt_4x7(&s, tx + tw + 2, by + (bh - 7) / 2, 0x28, 0xb8, 0x38);
    }
    /* Row ty+1 between '1' and first '0' (x = tx + 4) must remain clean white. */
    assert(fb565[(ty + 1) * 320 + (tx + 4)] == 0xffffu);
    assert(fb565[(ty + 8) * 320 + (tx + 4)] == 0xffffu);
    /* Top and bottom rows of battery rect above/below 5x9 digits remain white. */
    for (int x = tx - 1; x < bx + bw + 1; x++) {
        assert(fb565[by * 320 + x] == 0xffffu);
        assert(fb565[(by + bh - 1) * 320 + x] == 0xffffu);
    }
}

/* Simulate 4 consecutive plug -> unplug cycles for every mode (Off, Near,
 * Inside, Only) verifying zero overlap on plug and zero leftover text on unplug. */
static void test_sequential_plug_unplug_cycles(void)
{
    uint16_t fb565[320 * 24];
    struct bp_surface s = {
        .pixels = (uint8_t *)fb565,
        .stride = 320 * 2,
        .width = 320,
        .height = 24,
        .bpp = 2,
        .byte_swapped = 0,
    };
    const int32_t bx = 289, by = 4, bw = 26, bh = 13;
    const int32_t sample_x = bx + bw + 2;
    const uint16_t bg = 0xffffu;
    const uint16_t green = bp_pack_rgb565(0x30, 0xc0, 0x40, 0);
    const uint16_t bolt_c = bp_pack_rgb565(0x28, 0xb8, 0x38, 0);

    for (int mode = BAT_MODE_OFF; mode < BAT_MODE_COUNT; mode++) {
        for (int i = 0; i < 320 * 24; i++)
            fb565[i] = bg;
        int32_t last_near_w = 0;
        int32_t last_only_x0 = 0;

        for (int step = 0; step < 8; step++) {
            int charging = (step % 2 == 0) ? 1 : 0; /* plug, unplug, plug, unplug... */
            int eff = (mode == BAT_MODE_INSIDE && charging) ? BAT_MODE_NEAR : mode;
            char text[6];
            bp_format_pct(78, 1, text);
            int32_t tw = bp_measure_5x9(text);

            /* Blit 1 (stock level fill) + Blit 2 (bolt overlay if charging). */
            if (eff != BAT_MODE_ONLY) {
                for (int y = by; y < by + bh; y++)
                    for (int x = bx; x < bx + bw; x++)
                        fb565[y * 320 + x] = green;
            }

            if (eff == BAT_MODE_ONLY) {
                int32_t bolt_w = charging ? 6 : 0;
                int32_t tx = bx + bw - tw - bolt_w;
                int32_t ty = by + (bh - 9) / 2;
                int32_t clear_x0 = (tx < bx ? tx : bx) - 1;
                int32_t eff_x0 = (last_only_x0 > 0 && last_only_x0 < clear_x0) ? last_only_x0 : clear_x0;
                bp_fill_from_column(&s, eff_x0, bx + bw + 1, by, by + bh, sample_x);
                last_only_x0 = clear_x0;
                bp_draw_5x9(&s, tx, ty, text, 0x14, 0x14, 0x14);
                if (charging)
                    bp_draw_bolt_4x7(&s, tx + tw + 2, by + (bh - 7) / 2, 0x28, 0xb8, 0x38);

                /* Verify bolt pixels present iff charging. */
                int bolt_px = 0;
                for (int y = by; y < by + bh; y++)
                    for (int x = bx; x < bx + bw; x++)
                        if (fb565[y * 320 + x] == bolt_c)
                            bolt_px++;
                assert(charging ? (bolt_px > 5) : (bolt_px == 0));
            } else if (eff == BAT_MODE_NEAR) {
                int32_t clear_w = tw + 4;
                if (last_near_w > clear_w)
                    clear_w = last_near_w;
                bp_fill_from_column(&s, bx - clear_w, bx, by, by + bh, sample_x);
                last_near_w = tw + 4;
                bp_draw_5x9(&s, bx - tw - 3, by + (bh - 9) / 2, text, 0x14, 0x14, 0x14);

                /* Near text must be drawn left of battery; zero inside digits! */
                int near_px = 0, inside_non_green = 0;
                for (int y = by; y < by + bh; y++) {
                    for (int x = bx - tw - 3; x < bx; x++)
                        if (fb565[y * 320 + x] != bg)
                            near_px++;
                    for (int x = bx; x < bx + bw; x++)
                        if (fb565[y * 320 + x] != green)
                            inside_non_green++;
                }
                assert(near_px > 20 && inside_non_green == 0);
            } else if (eff == BAT_MODE_INSIDE) {
                if (last_near_w > 0) {
                    bp_fill_from_column(&s, bx - last_near_w, bx, by, by + bh, sample_x);
                    last_near_w = 0;
                }
                bp_draw_inside_battery(&s, bx, by, bw, bh, 78);

                /* Left of battery must be 100% clean; inside digits must be drawn! */
                int leftover_near = 0, inside_white = 0;
                for (int y = by; y < by + bh; y++) {
                    for (int x = bx - 30; x < bx; x++)
                        if (fb565[y * 320 + x] != bg)
                            leftover_near++;
                    for (int x = bx; x < bx + bw; x++)
                        if (fb565[y * 320 + x] == bg)
                            inside_white++;
                }
                assert(leftover_near == 0 && inside_white >= 12);
            }
        }
    }
}

int main(void)
{
    test_adc_to_percent();
    test_format_pct();
    test_surface_draw_modes();
    test_sequential_plug_unplug_cycles();
    printf("battery-percentage host tests passed!\n");
    return 0;
}
