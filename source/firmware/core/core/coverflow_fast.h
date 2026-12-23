/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef CORE_COVERFLOW_FAST_H
#define CORE_COVERFLOW_FAST_H

#include "rv_api.h"
#include <stdint.h>

struct core_cf_fast_stats {
    uint32_t fast_frames;
    uint32_t fallback_frames;
    int32_t last_p0;
    int32_t last_p5;
    int32_t last_p11;
    int32_t last_p15;
    int32_t last_cz;
    int32_t last_cw;
};

void core_coverflow_fast_set_enabled(int enabled);
void core_coverflow_fast_get_stats(struct core_cf_fast_stats *out);
int core_coverflow_fast_set_bg_painter(rv_extension_handle owner, rv_coverflow_bg_fn painter);
void core_coverflow_fast_release_bg_painter(rv_extension_handle owner);
int core_coverflow_fast_set_rounded(rv_extension_handle owner, uint8_t radius_flags);
void core_coverflow_fast_release_rounded(rv_extension_handle owner);

#endif
