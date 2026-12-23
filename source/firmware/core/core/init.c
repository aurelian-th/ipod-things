/* SPDX-License-Identifier: GPL-3.0-only */

/* Boot sequence. core_boot runs from the install-time call when Apple initialises
 * resource overrides, in the UI task after the other tasks were started and before
 * the data volume is readable: it writes the entry sites and binds the core's
 * handlers. core_preferences_init runs when Apple loads its preferences file, the
 * first point where the disk can be read: the store, the memory rules, the grace
 * timer and the extensions follow in that order. */

#include "loader/loader.h"
#include "ui/about.h"
#include "ui/info.h"
#include "ui/extensions.h"
#include "ui/menus.h"
#include "ui/settings_menu.h"
#include "memory/memory.h"
#include "artwork_cache.h"
#include "osos-2.0.5.h"
#include "patch.h"
#include "perf_ui.h"
#include "power_gov.h"
#include "profiler.h"
#include "ui/screens.h"
#include "settings.h"
#include "storage.h"
#include "recovery.h"
#include "hooks/sites.h"
#include "mikey.h"
#include "timer.h"

void core_artwork_bind(void);
void core_games_bind(void);
void core_selftest_boot(void);
void core_selftest_preferences(void);

static uint32_t core_preferences_init(void *preferences, const struct core_next *next)
{
    uint32_t result = core_next_call(next, (uint32_t)preferences, 0, 0, 0);
    core_settings_load();
    core_recovery_prepare();
    core_memory_bind();
    core_artwork_bind();
    core_timer_init();
    core_mikey_init();
    core_storage_init();
    core_perf_ui_init();
    core_artwork_cache_init();
    core_profiler_init();
    core_settings_menu_register();
    core_profiler_register();
    core_info_register();
    core_extensions_register();
    core_loader_boot();
    /* Keep the stock 216 MHz boot clock through extension loading, theme LZ/CRC,
     * and the first menu/font draw so cold boot is not throttled to 108/36 MHz. */
    core_power_gov_init();
    PowerMgmt_Boost(4000u);
#ifdef CORE_SELFTEST
    core_selftest_preferences();
#endif
    return result;
}

static const struct core_hook preferences_hook = {
    CORE_SITE_Preferences_LoadFile_call, CORE_HOOK_FILTER, 0, core_preferences_init};

PATCH_ARM void core_boot(void *bank)
{
    ResourceBank_InitOverrides(bank);
    core_sites_init();
    core_hook_bind(&preferences_hook);
    core_games_bind();
    core_settings_bind();
    core_screens_init(bank);
    core_about_init(bank);
    core_menus_init(bank);
    core_settings_menu_init(bank);
#ifdef CORE_SELFTEST
    core_selftest_boot();
#endif
}
