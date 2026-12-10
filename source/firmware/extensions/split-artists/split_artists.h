/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef SPLIT_ARTISTS_H
#define SPLIT_ARTISTS_H

#include <stdint.h>

uint32_t split_artists_build_hook(uint32_t browser_arg, const void *next);
uint32_t split_artists_read_name_hook(uint32_t browser_arg, uint32_t index_arg, uint32_t out_arg,
                                      const void *next);
uint32_t split_artists_read_letter_hook(uint32_t browser_arg, uint32_t index_arg, uint32_t out_arg,
                                        const void *next);
uint32_t split_artists_filter_compare_hook(uint32_t entry_arg, uint32_t left, uint32_t left_units,
                                           uint32_t right, const void *next, uint32_t right_units);
uint32_t split_artists_destroy_tracks_hook(uint32_t track_data_arg, const void *next);
uint32_t split_artists_destroy_model_hook(uint32_t model_arg, const void *next);

void split_artists_reload_config(int reload_exceptions);
void split_artists_invalidate_all(int include_untracked);
void split_artists_unload(void);

#endif
