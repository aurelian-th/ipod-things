/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ALBUM_ARTISTS_SCREEN_H
#define ALBUM_ARTISTS_SCREEN_H

#include <stdint.h>

enum {
    ALBUM_ARTISTS_SCREEN_ID = 0x0cf80000u,
    ALBUM_ARTISTS_LAYOUT_ID = 0x0cf80001u,
};

int screen_ensure(void);
uint32_t screen_load_layout_events(uint32_t layout, const void *next);

/* Pure block helpers shared with host tests. */
uint32_t screen_build_sorc(uint8_t out[24], uint32_t string_id);
uint32_t screen_rebind_vcvs(const uint8_t *vcvs, uint32_t bytes, uint32_t view_kind,
                            uint32_t sorc_id, uint8_t *out, uint32_t cap);
int screen_rewrite_slst(const uint8_t *slst, uint32_t bytes, uint32_t layout_id, uint8_t *out,
                        uint32_t cap);

#endif
