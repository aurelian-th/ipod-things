/* SPDX-License-Identifier: GPL-3.0-only */

#ifndef CORE_PERF_UI_H
#define CORE_PERF_UI_H
#include <stdint.h>

/* Phase 2 dynamic 60 Hz UI frame pacing, optional 60 FPS game timer unlock,
 * and Cover Flow animation tuning. */
void core_perf_ui_init(void);
void core_perf_ui_apply_mode(int32_t mode);
void core_perf_ui_set_game_60fps(int enabled);
int core_perf_ui_game_60fps(void);
uint32_t core_perf_ui_current_period_ms(void);

#endif
