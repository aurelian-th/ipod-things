/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef HOLD_STANDBY_AOD_H
#define HOLD_STANDBY_AOD_H

#include <stddef.h>
#include <stdint.h>

#include "rv_api.h"

enum aod_lock_style {
    AOD_STYLE_STOCK = 0,
    AOD_STYLE_ALWAYS_ON = 1,
    AOD_STYLE_NEVER = 2,
    AOD_STYLE_COUNT = 3,
};

#define AOD_ART_SIZE 55
#define AOD_TITLE_MAX 96
#define AOD_ARTIST_MAX 96

struct aod_view_state {
    uint8_t style;
    uint8_t invert_aod;
    uint8_t is_24h;
    uint8_t show_track;
    uint8_t show_art;
    uint8_t show_status;
    uint8_t hold_locked;
    uint8_t charging;
    uint8_t battery_pct;
    uint8_t has_track;
    uint8_t is_playing;
    uint8_t is_paused;
    uint16_t year;
    uint8_t month;
    uint8_t day;
    uint8_t hour;
    uint8_t minute;
    uint8_t second;
    uint32_t elapsed_ms;
    uint32_t duration_ms;
    char title[AOD_TITLE_MAX];
    char artist[AOD_ARTIST_MAX];
};

/* Interpolate raw 10-bit PCF50633 battery ADC (0..1023) to 0..100%. */
uint8_t aod_battery_percent(uint32_t raw_adc, int charging_state, const uint16_t table[15]);

/* Day of week (0 = Sun .. 6 = Sat) using Tomohiko Sakamoto's algorithm. */
int aod_weekday(int year, int month, int day);

/* Format clock time into `digits_out` ("HH:MM" or "H:MM") and optional `ampm_out` ("AM"/"PM"). */
void aod_format_time(uint8_t hour, uint8_t minute, int is_24h, char digits_out[8], char ampm_out[4]);

/* Format date string (e.g. "Wed, Dec 16"). */
void aod_format_date(uint16_t year, uint8_t month, uint8_t day, char *out, size_t cap);

/* Format duration in seconds as "M:SS" or "H:MM:SS". */
void aod_format_duration(uint32_t seconds, char *out, size_t cap);

/* Safe UTF-8 string copy that never splits a multi-byte UTF-8 sequence. */
uint32_t aod_copy_utf8(char *out, uint32_t cap, const char *src);

/* Convert RGB565 source pixels into a crisp monochrome grayscale RGB565 BMap payload. */
void aod_rgb565_to_bw_bmap(uint16_t *dst_pixels, int dst_w, int dst_h, int dst_pitch,
                          const uint16_t *src_pixels, int src_w, int src_h, int src_stride_bytes,
                          int dim_aod);

/* Render the Minimal Dark / Always-On Display lock screen onto the 320x220 canvas. */
void aod_draw_screen(const struct rv_gfx *gfx, int width, int height,
                     const struct aod_view_state *st, const void *art_bmap);

#endif
