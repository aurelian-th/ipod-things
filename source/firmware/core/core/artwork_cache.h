/* SPDX-License-Identifier: GPL-3.0-only */

#ifndef CORE_ARTWORK_CACHE_H
#define CORE_ARTWORK_CACHE_H
#include <stdint.h>

struct core_artwork_cache_stats {
    uint32_t hits;
    uint32_t misses;
    uint32_t handle_hits;
    uint32_t evictions;
    uint32_t slots_used;
    uint32_t bytes_used;
    uint32_t budget_bytes;
    uint32_t handles_open;
};

/* Phase 2 open .ithmb FileHandle pool and dynamic RAM LRU cover cache. */
void core_artwork_cache_init(void);
void core_artwork_cache_set_enabled(int enabled);
int core_artwork_cache_enabled(void);

/* Closes open .ithmb handles (safe for sleep) or evicts RAM cache + handles
 * (required before .eapp game launch and USB Disk Mode entry). */
void core_artwork_cache_close_handles(void);
void core_artwork_cache_evict_all(void);

void core_artwork_cache_get_stats(struct core_artwork_cache_stats *out);

#endif
