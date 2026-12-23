/* SPDX-License-Identifier: GPL-3.0-only */

/* Dispatcher self-test, compiled only with -DCORE_SELFTEST. Results land in
 * core_selftest for the emulator to read; nothing here is shown on screen.
 *
 * Two filters share Preferences_LoadFile_call (order after the core's own handler),
 * two share Settings_Property_slot (order, short-circuit, direct call after the first
 * unbind, restore after the last), one claims the call site AppendBorrowedBlock to show
 * patch and restore by peek, and an entry site proves the replay stub. Raw sites:
 * claim, refusals, patch and restore of GameManifest_InitReader_call, pool exhaustion
 * and reuse after two grace ticks. */

#ifdef CORE_SELFTEST
#include "loader/loader.h"
#include "osos-2.0.5.h"
#include "settings.h"
#include "hooks/sites.h"
#include "timer.h"

enum {
    EVENT_PREFERENCES_A = 0xa1,
    EVENT_PREFERENCES_B = 0xb1,
    EVENT_PROPERTY_A = 0xa2,
    EVENT_PROPERTY_B = 0xb2,
    EVENT_PROPERTY_B_SHORT = 0xb3,
    EVENT_RESET_MAIN_MENU = 0xe1,
};

struct core_selftest {
    uint32_t events[32];
    uint32_t count;
    uint32_t property_calls;
    uint32_t bind_results[8];
    uint32_t unbind_results[4];
    uint32_t boots;      /* core setting "boots" read at boot, then incremented and flushed */
    uint32_t set_result; /* 0 when the store accepted the write */
    /* Loader: heap used bytes sampled every third tick while hello_world is toggled
     * off and on (even samples: unloaded and settled, odd: reloaded), then the
     * hello_world record's live bytes, failure, bound hooks and conflict site. */
    uint32_t heap_used[10];
    uint32_t hello_world_live, hello_world_failure, hello_world_hooks, hello_world_conflict;
    uint32_t loader_stage;
    /* Raw sites, as core_raw_result: claim, second claim of the address, mismatch,
     * core site overlap (then the overlapped index), entry kind; then the bind
     * result, the claims that fit beside the retiring site, the claim past them
     * and the claim after two grace ticks. Words: original, bound, restored. */
    uint32_t raw_results[10];
    uint32_t raw_words[3];
} core_selftest;

enum { SETTING_BOOTS = 0x7e57 };

static void record(uint32_t event)
{
    if (core_selftest.count < 32)
        core_selftest.events[core_selftest.count] = event;
    core_selftest.count++;
}

static uint32_t preferences_a(uint32_t preferences, const struct core_next *next)
{
    record(EVENT_PREFERENCES_A);
    return core_next_call(next, preferences, 0, 0, 0);
}

static uint32_t preferences_b(uint32_t preferences, const struct core_next *next)
{
    record(EVENT_PREFERENCES_B);
    return core_next_call(next, preferences, 0, 0, 0);
}

static const struct core_hook property_a, property_b, append_hook;

static uint32_t property_a_handler(uint32_t model, uint32_t type, uint32_t property,
                                   uint32_t out, const struct core_next *next)
{
    uint32_t call = ++core_selftest.property_calls;
    record(EVENT_PROPERTY_A | (call << 8));
    uint32_t result = core_next_call(next, model, type, property, out);
    if (call == 6) {
        core_selftest.unbind_results[1] = core_hook_unbind(&property_a);
        core_selftest.unbind_results[2] = core_hook_unbind(&append_hook);
        core_grace_tick();
    }
    return result;
}

static uint32_t property_b_handler(uint32_t model, uint32_t type, uint32_t property,
                                   uint32_t out, const struct core_next *next)
{
    uint32_t call = core_selftest.property_calls;
    if (call == 2) {
        record(EVENT_PROPERTY_B_SHORT | (call << 8));
        return 0; /* short-circuit: Apple sees "no such property" once */
    }
    record(EVENT_PROPERTY_B | (call << 8));
    uint32_t result = core_next_call(next, model, type, property, out);
    if (call == 4)
        core_selftest.unbind_results[0] = core_hook_unbind(&property_b);
    return result;
}

static uint32_t append_handler(uint32_t list, uint32_t data, uint32_t bytes, uint32_t metadata,
                               const struct core_next *next)
{
    return core_next_call(next, list, data, bytes, metadata);
}

static uint32_t reset_main_menu(uint32_t model, const struct core_next *next)
{
    record(EVENT_RESET_MAIN_MENU);
    return core_next_call(next, model, 0, 0, 0);
}

static const struct core_hook preferences_hook_a = {
    CORE_SITE_Preferences_LoadFile_call, CORE_HOOK_FILTER, 20, preferences_a};
static const struct core_hook preferences_hook_b = {
    CORE_SITE_Preferences_LoadFile_call, CORE_HOOK_FILTER, 10, preferences_b};
static const struct core_hook property_a = {CORE_SITE_Settings_Property_slot, CORE_HOOK_FILTER,
                                            10, property_a_handler};
static const struct core_hook property_b = {CORE_SITE_Settings_Property_slot, CORE_HOOK_FILTER,
                                            20, property_b_handler};
static const struct core_hook append_hook = {
    CORE_SITE_ResourceBlockList_AppendBorrowedBlock_call, CORE_HOOK_REPLACE, 0, append_handler};
static const struct core_hook append_conflict = {
    CORE_SITE_ResourceBlockList_AppendBorrowedBlock_call, CORE_HOOK_FILTER, 0, append_handler};
static const struct core_hook reset_hook = {CORE_SITE_SettingsModel_ResetMainMenu_entry,
                                            CORE_HOOK_FILTER, 0, reset_main_menu};

void core_selftest_boot(void)
{
    /* a binds first with the higher priority value, so the expected order is b, a. */
    core_selftest.bind_results[0] = core_hook_bind(&preferences_hook_a);
    core_selftest.bind_results[1] = core_hook_bind(&preferences_hook_b);
    core_selftest.bind_results[2] = core_hook_bind(&reset_hook);
}

static uint32_t heap_used(void)
{
    return *(uint32_t *)((uint8_t *)MainHeap + MainHeap_used_bytes);
}

static struct rv_extension_record *hello_world(void)
{
    for (struct rv_extension_record *r = core_extensions; r; r = r->next)
        if (r->owner == core_settings_owner("hello_world"))
            return r;
    return 0;
}

/* Driven by the grace tick from the third one on: every third tick samples the
 * heap and toggles hello_world, so retired blocks had two ticks to be freed. Sample
 * 2k is taken with hello_world unloaded, 2k+1 with it loaded. */
void core_selftest_tick(void)
{
    struct rv_extension_record *r = hello_world();
    uint32_t stage = core_selftest.loader_stage;
    if (core_timer_ticks < 40 || stage / 3 >= 10)
        return;
    if (stage == 0 && r) {
        core_selftest.hello_world_live = r->live;
        core_selftest.hello_world_failure = r->failure;
        core_selftest.hello_world_hooks = r->hooks_bound;
        core_selftest.hello_world_conflict = r->conflict_site;
    }
    if (stage % 3 == 0) {
        uint32_t sample = stage / 3;
        core_selftest.heap_used[sample] = heap_used();
        core_loader_set_enabled("hello_world", sample % 2);
    }
    core_selftest.loader_stage++;
}

static uint32_t pass_through(uint32_t a, uint32_t b, uint32_t c, uint32_t d,
                             const struct core_next *next)
{
    return core_next_call(next, a, b, c, d);
}

static void raw_sites_test(void)
{
    uint32_t *results = core_selftest.raw_results;
    uint32_t address = SITE_GameManifest_InitReader_call, other = SITE_MediaList_OnTheGoAdd_call;
    uint32_t word = *(volatile uint32_t *)address, site, ignored, filled = 0;
    uint32_t owner = core_settings_owner("selftest");
    core_selftest.raw_words[0] = word;
    results[0] = core_raw_claim(owner, address, CORE_SITE_CALL, word, 4, &site);
    results[1] = core_raw_claim(owner + 1, address, CORE_SITE_CALL, word, 4, &ignored);
    results[2] = core_raw_claim(owner, other, CORE_SITE_CALL, *(volatile uint32_t *)other ^ 1, 4,
                                &ignored);
    results[3] = core_raw_claim(owner, SITE_Preferences_LoadFile_call, CORE_SITE_CALL,
                                *(volatile uint32_t *)SITE_Preferences_LoadFile_call, 1, &ignored);
    results[4] = ignored;
    results[5] = core_raw_claim(owner, other, CORE_SITE_ENTRY, *(volatile uint32_t *)other, 4,
                                &ignored);
    static struct core_hook hook = {0, CORE_HOOK_REPLACE, 0, pass_through};
    hook.site = (uint16_t)site;
    results[6] = core_hook_bind(&hook);
    core_selftest.raw_words[1] = *(volatile uint32_t *)address;
    core_raw_release(site); /* unbinds the hook */
    core_selftest.raw_words[2] = *(volatile uint32_t *)address;

    uint32_t claimed[CORE_RAW_SITES];
    uint32_t base = OSOS_RUNTIME_BASE + 0x100;
    for (uint32_t i = 0; i < CORE_RAW_SITES; i++, base += 0x100) {
        uint32_t result = core_raw_claim(owner, base, CORE_SITE_WORD, *(volatile uint32_t *)base,
                                         0, &claimed[filled]);
        if (result != CORE_RAW_OK) {
            results[8] = result;
            break;
        }
        filled++;
    }
    results[7] = filled;
    while (filled)
        core_raw_release(claimed[--filled]);
    core_grace_tick();
    core_grace_tick();
    results[9] = core_raw_claim(owner, address, CORE_SITE_CALL, word, 4, &site);
    core_raw_release(site);
}

void core_selftest_preferences(void)
{
    core_selftest.boots = core_settings_get_int(CORE_SETTINGS_OWNER_CORE, SETTING_BOOTS, 0);
    core_selftest.set_result =
        core_settings_set_int(CORE_SETTINGS_OWNER_CORE, SETTING_BOOTS, core_selftest.boots + 1);
    /* No explicit flush: the counter reaches disk only through a flush point. */
    core_selftest.bind_results[3] = core_hook_bind(&property_a);
    core_selftest.bind_results[4] = core_hook_bind(&property_b);
    core_selftest.bind_results[5] = core_hook_bind(&append_hook);
    core_selftest.bind_results[6] = core_hook_bind(&append_conflict);
    raw_sites_test();
}
#endif
