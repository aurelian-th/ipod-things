/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ALBUM_ARTISTS_H
#define ALBUM_ARTISTS_H

#include "rv_api.h"
#include <stdint.h>

struct MediaEntry;

void album_artists_invalidate(void *track_data);
int album_artists_release_artwork(void);
void album_artists_open(const struct rv_context *ctx);
void album_artists_unload(void);

uint32_t album_artists_build_hook(uint32_t browser, const void *next);
uint32_t album_artists_read_name_hook(uint32_t browser, uint32_t index, uint32_t out,
                                      const void *next);
uint32_t album_artists_read_letter_hook(uint32_t browser, uint32_t index, uint32_t out,
                                        const void *next);
uint32_t album_artists_filter_compare_hook(uint32_t entry, uint32_t left, uint32_t left_units,
                                           uint32_t right, const void *next, uint32_t right_units);
RV_ARM int album_artists_album_group(void *browser, void *callback, uint32_t field_low,
                                     uint32_t field_high, uint32_t index, struct MediaEntry *entry,
                                     void *record, int first);
uint32_t album_artists_album_build_hook(uint32_t browser, uint32_t unused, uint32_t field_low,
                                        uint32_t field_high, const void *next, uint32_t callback);
uint32_t album_artists_album_filter_compare_hook(uint32_t entry, uint32_t left, uint32_t left_units,
                                                 uint32_t right, const void *next,
                                                 uint32_t right_units);
uint32_t album_artists_order_mode_hook(uint32_t browser, const void *next);
uint32_t album_artists_album_subtitle_hook(uint32_t model, uint32_t index, uint32_t out,
                                           const void *next);
uint32_t album_artists_select_artwork_hook(uint32_t selection, uint32_t category, const void *next);
uint32_t album_artists_create_artwork_hook(uint32_t kind, uint32_t selector, const void *next);
uint32_t album_artists_destroy_model_hook(uint32_t model, const void *next);

#endif
