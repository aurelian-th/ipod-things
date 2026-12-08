/* SPDX-License-Identifier: GPL-3.0-only */

/* Phase 4 S5L8702 DVFS power governor.
 *
 * Apple's PowerMgmt_Evaluate (0x220029ac in IRAM) already transitions to
 * State 0 (216 MHz @ 1200 mV) whenever HighSpeed flags (0x46), boost_ms > 0,
 * or hardware activity predicates are set, and otherwise follows auto_state
 * (0..3: 216 / 108 / 36 / 18 MHz). At 0x22002a40..0x22002a4c, however, it
 * unconditionally overrides r0 = 0 (mov r0, #0 = 0xe3a00000) whenever
 * PowerMgmtFlag_BacklightOn (0x20) is set, pinning the CPU at 216 MHz @ 1200 mV
 * even on 100% idle screens.
 *
 * Patching that single IRAM word lets Balanced cap idle backlight-on screens
 * at State 1 (108 MHz @ 1100 mV) and Battery Saver release the floor entirely
 * (36 / 18 MHz @ 1100 mV), while core_power_gov_boost() invokes
 * PowerMgmt_Boost() immediately on UI input, animations, and display wake so
 * there is zero ramp-up stutter. If the previous boot panicked in core
 * (recovery owner == 0), init rolls back to stock Performance automatically. */

#include "power_gov.h"
#include "hooks/sites.h"
#include "osos-2.0.5.h"
#include "recovery.h"
#include "settings.h"
#include <stddef.h>

#define ARM_MOV_R0_1 0xe3a00001u /* State 1 floor: 108 MHz @ 1100 mV */
#define ARM_NOP 0xe1a00000u      /* No backlight floor: auto_state (36/18 MHz) */

#define BOOST_BALANCED_MS 600u
#define BOOST_BATTERY_SAVER_MS 400u

static struct core_hook floor_hook = {
    CORE_SITE_PowerMgmt_BacklightFloor_word,
    CORE_HOOK_REPLACE,
    0,
    NULL,
};

static int32_t current_profile = CORE_POWER_PERFORMANCE;
static uint8_t hook_bound;

static uint32_t word_for_profile(int32_t profile)
{
    if (profile == CORE_POWER_BALANCED)
        return ARM_MOV_R0_1;
    if (profile == CORE_POWER_BATTERY_SAVER)
        return ARM_NOP;
    return 0; /* stock Performance: unbind hook to keep mov r0, #0 */
}

void core_power_gov_apply(int32_t profile)
{
    if (profile < CORE_POWER_BALANCED || profile > CORE_POWER_BATTERY_SAVER)
        profile = CORE_POWER_BALANCED;

    uint32_t want = word_for_profile(profile);
    if (hook_bound) {
        core_hook_unbind(&floor_hook);
        hook_bound = 0;
    }
    if (want) {
        floor_hook.handler = (void *)(uintptr_t)want;
        if (core_hook_bind(&floor_hook) == CORE_HOOK_OK)
            hook_bound = 1;
        else
            profile = CORE_POWER_PERFORMANCE;
    }
    current_profile = profile;
    PowerMgmt_Evaluate();
}

void core_power_gov_boost(void)
{
    if (current_profile == CORE_POWER_PERFORMANCE)
        return;
    uint32_t ms = current_profile == CORE_POWER_BATTERY_SAVER ? BOOST_BATTERY_SAVER_MS
                                                              : BOOST_BALANCED_MS;
    PowerMgmt_Boost(ms);
}

int32_t core_power_gov_profile(void)
{
    return current_profile;
}

uint32_t core_power_gov_cpu_mhz(void)
{
    uint32_t state = PowerMgmt_CurrentState;
    if (state > 3u)
        state = 0;
    uint32_t div = PowerMgmt_SpeedTable[state][0];
    uint32_t pll = PowerMgmt_PllMhz;
    if (!div || !pll)
        return 216u;
    return pll / div;
}

void core_power_gov_init(void)
{
    int32_t profile = core_settings_get_int(CORE_SETTINGS_OWNER_CORE, CORE_KEY_POWER_PROFILE,
                                            CORE_POWER_BALANCED);
    /* IRAM crash-recovery failsafe: if the previous boot panicked in core
     * (not an extension), revert custom DVFS to stock Performance. */
    if (core_recovery_valid() && core_recovery_owner() == 0 &&
        profile != CORE_POWER_PERFORMANCE) {
        profile = CORE_POWER_PERFORMANCE;
        core_settings_set_int(CORE_SETTINGS_OWNER_CORE, CORE_KEY_POWER_PROFILE, profile);
    }
    core_power_gov_apply(profile);
}
