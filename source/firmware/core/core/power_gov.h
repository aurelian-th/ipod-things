/* SPDX-License-Identifier: GPL-3.0-only */

#ifndef CORE_POWER_GOV_H
#define CORE_POWER_GOV_H
#include <stdint.h>

/* Phase 4 S5L8702 DVFS power governor:
 * - Balanced: drops idle backlight-on floor from 216 MHz @ 1200 mV to
 *   108 MHz @ 1100 mV (State 1), with instant 216 MHz boost on UI input,
 *   animations, Cover Flow, audio/disk bursts, and games.
 * - Performance: keeps stock Apple 216 MHz @ 1200 mV backlight-on lock.
 * - Battery Saver: releases the backlight-on floor completely (36 / 18 MHz @
 *   1100 mV on static screens) while boosting immediately on interaction. */
void core_power_gov_init(void);
void core_power_gov_apply(int32_t profile);
void core_power_gov_boost(void);
int32_t core_power_gov_profile(void);
uint32_t core_power_gov_cpu_mhz(void);

#endif
