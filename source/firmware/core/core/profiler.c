/* SPDX-License-Identifier: GPL-3.0-only */

/* Phase 1 hardware telemetry profiler, live Layer 4 debug overlays (FPS bar and
 * memory usage bar), and the Performance and Developer Options Settings screens.
 *
 * When Telemetry Profiler, FPS Overlay Bar, and Memory Usage Bar are all Off,
 * no frame or artwork hooks are bound and runtime cost is zero. */

#include "profiler.h"
#include "artwork_cache.h"
#include "coverflow_fast.h"
#include "hooks/sites.h"
#include "loader/file.h"
#include "osos-2.0.5.h"
#include "perf_ui.h"
#include "power_gov.h"
#include "settings.h"
#include "storage.h"
#include "ui/format.h"
#include "ui/resources.h"
#include "ui/screens.h"
#include <stddef.h>
#include <stdint.h>

#define LOG_DIR "/Revision/Logs"
#define LOG_PATH "/Revision/Logs/perf.txt"
#define MAX_TASKS 32u
#define HIST_BUCKETS 8u
#define DEBUG_BAR_BYTES 5120u /* 320 x 8 RGB565 */

static const uint32_t hist_bounds_us[HIST_BUCKETS - 1] = {
    2000u, 4000u, 8000u, 12000u, 16000u, 24000u, 33000u,
};
static const char *const hist_labels[HIST_BUCKETS] = {
    "<2ms", "2-4ms", "4-8ms", "8-12ms", "12-16ms", "16-24ms", "24-33ms", ">=33ms",
};

struct perf_stats {
    uint32_t start_us;
    uint32_t ui_frames;
    uint32_t ui_last_start_us;
    uint32_t ui_work_sum_us;
    uint32_t ui_work_min_us;
    uint32_t ui_work_max_us;
    uint32_t ui_delta_sum_us;
    uint32_t ui_delta_min_us;
    uint32_t ui_delta_max_us;
    uint32_t ui_hist[HIST_BUCKETS];

    uint32_t cf_frames;
    uint32_t cf_work_sum_us;
    uint32_t cf_work_max_us;
    uint32_t cf_loads;
    uint32_t cf_load_sum_us;
    uint32_t cf_load_max_us;

    uint32_t art_loads;
    uint32_t art_sum_us;
    uint32_t art_max_us;

    uint32_t start_state_counts[4];
    uint32_t start_busy_ticks;
    uint32_t start_idle_ticks;
    uint32_t start_task_ticks[MAX_TASKS];
    uint32_t bl_off_events;
    uint32_t last_pwrcon0;
    uint32_t last_pwrcon1;
};

static struct perf_stats stats;
static uint8_t profiler_active;
static uint8_t debug_fps;
static uint8_t debug_mem;
static uint8_t ui_hook_bound;
static uint8_t display_hook_bound;
static uint8_t extra_hooks_bound;
static uint8_t flush_hooks_bound;

/* Lazily allocated Layer 4 surface for Apple's built-in FPS / Memory debug bar. */
static void *debug_layer;
static void *debug_surface;
static uint8_t *debug_pixels;
static uint8_t debug_visible;
static uint8_t debug_clear_pending;

static int last_flush_state; /* 0 none, 1 ok, -1 failed */
static uint32_t last_flush_frames;

static uint32_t task_run_ticks(uint32_t idx)
{
    return *(const volatile uint32_t *)(Kernel_TaskTable + idx * Kernel_TaskRecordBytes +
                                        KernelTask_run_ticks);
}

static uint32_t task_priority(uint32_t idx)
{
    return *(const volatile uint32_t *)(Kernel_TaskTable + idx * Kernel_TaskRecordBytes +
                                        KernelTask_priority);
}

static void profiler_reset(void)
{
    uint8_t *p = (uint8_t *)&stats;
    for (uint32_t i = 0; i < sizeof stats; i++)
        p[i] = 0;
    stats.start_us = Clock_GetMicroseconds();
    stats.ui_work_min_us = UINT32_MAX;
    stats.ui_delta_min_us = UINT32_MAX;
    for (uint32_t i = 0; i < 4; i++)
        stats.start_state_counts[i] = PowerMgmt_StateCounts[i];
    stats.start_busy_ticks = PowerMgmt_State[PowerMgmtState_busy_ticks / 4];
    stats.start_idle_ticks = PowerMgmt_State[PowerMgmtState_idle_ticks / 4];
    uint32_t max_tasks = Kernel_TaskMaxIndex;
    if (max_tasks > MAX_TASKS)
        max_tasks = MAX_TASKS;
    for (uint32_t i = 0; i < max_tasks; i++)
        stats.start_task_ticks[i] = task_run_ticks(i);
    stats.last_pwrcon0 = ClockRegisters[ClockRegisters_pwrcon0 / 4];
    stats.last_pwrcon1 = ClockRegisters[ClockRegisters_pwrcon1 / 4];
}

/* Layer 4 live debug bar management (runs on UITask_Main). */
static void debug_overlay_hide(void)
{
    if (!debug_layer || !debug_visible)
        return;
    Layer_Hide(debug_layer);
    debug_visible = 0;
}

static void debug_overlay_ensure(void)
{
    if (debug_layer) {
        if (!debug_visible) {
            Layer_Show(debug_layer);
            debug_visible = 1;
            debug_clear_pending = 1;
        }
        return;
    }
    void *display = Display_Get(0);
    if (!display)
        return;
    void *layer = Display_CreateLayer(display, 4);
    if (!layer)
        return;
    uint8_t cfg[64];
    for (uint32_t i = 0; i < sizeof cfg; i++)
        cfg[i] = 0;
    LayerConfig_Init(cfg);
    cfg[0] = 2; /* RGB565 */
    cfg[1] = 0;
    int32_t *rect = (int32_t *)(cfg + 4);
    rect[0] = 0;
    rect[1] = 232;
    rect[2] = 320;
    rect[3] = 8;
    int32_t *size = (int32_t *)(cfg + 20);
    size[0] = 320;
    size[1] = 8;
    *(uint32_t *)(cfg + 36) = 0;
    *(uint32_t *)(cfg + 40) = 0;
    cfg[45] = 0;
    *(uint16_t *)(cfg + 48) = 0;
    Layer_SetConfig(layer, cfg);
    Layer_AllocateSurfaces(layer, 1);
    void *surface = Layer_GetSurface(layer);
    if (!surface) {
        Layer_Destroy(layer);
        return;
    }
    uint8_t *pixels = (uint8_t *)Surface_GetPixels(surface, 4);
    if (!pixels) {
        Layer_Destroy(layer);
        return;
    }
    for (uint32_t i = 0; i < DEBUG_BAR_BYTES; i++)
        pixels[i] = 0xff;
    Layer_Show(layer);
    debug_layer = layer;
    debug_surface = surface;
    debug_pixels = pixels;
    debug_visible = 1;
    debug_clear_pending = 0;
}

static void debug_overlay_tick(void)
{
    if (!debug_fps && !debug_mem) {
        debug_overlay_hide();
        return;
    }
    /* Apple's late UI init clears UI_DebugMemoryBarEnabled back to 0 after
     * core_profiler_init() runs; re-apply persisted flags before drawing. */
    if (UI_DebugFpsOverlayEnabled != debug_fps) {
        UI_DebugFpsOverlayEnabled = debug_fps;
        debug_clear_pending = 1;
    }
    if (UI_DebugMemoryBarEnabled != debug_mem) {
        UI_DebugMemoryBarEnabled = debug_mem;
        debug_clear_pending = 1;
    }
    debug_overlay_ensure();
    if (!debug_pixels)
        return;
    if (debug_clear_pending) {
        for (uint32_t i = 0; i < DEBUG_BAR_BYTES; i++)
            debug_pixels[i] = 0xff;
        debug_clear_pending = 0;
    }
    if (UI_DrawDebugOverlay(debug_pixels, 320))
        Layer_Present(debug_layer, debug_surface);
}

/* Hook filters */

static uint32_t on_ui_animation_tick(uint32_t manager, uint32_t now_ms,
                                     const struct core_next *next)
{
    uint32_t t0 = profiler_active ? Clock_GetMicroseconds() : 0;
    uint32_t result = core_next_call(next, manager, now_ms, 0, 0);
    if (profiler_active) {
        uint32_t t1 = Clock_GetMicroseconds();
        uint32_t work = t1 - t0;
        if (stats.ui_frames > 0) {
            uint32_t delta = t0 - stats.ui_last_start_us;
            stats.ui_delta_sum_us += delta;
            if (delta < stats.ui_delta_min_us)
                stats.ui_delta_min_us = delta;
            if (delta > stats.ui_delta_max_us)
                stats.ui_delta_max_us = delta;
        }
        stats.ui_last_start_us = t0;
        stats.ui_frames++;
        stats.ui_work_sum_us += work;
        if (work < stats.ui_work_min_us)
            stats.ui_work_min_us = work;
        if (work > stats.ui_work_max_us)
            stats.ui_work_max_us = work;
        uint32_t bucket = HIST_BUCKETS - 1;
        for (uint32_t b = 0; b < HIST_BUCKETS - 1; b++) {
            if (work < hist_bounds_us[b]) {
                bucket = b;
                break;
            }
        }
        stats.ui_hist[bucket]++;
        if ((stats.ui_frames & 63u) == 0) {
            stats.last_pwrcon0 = ClockRegisters[ClockRegisters_pwrcon0 / 4];
            stats.last_pwrcon1 = ClockRegisters[ClockRegisters_pwrcon1 / 4];
        }
    }
    return result;
}

static uint32_t on_display_commit(uint32_t display, const struct core_next *next)
{
    if (!debug_fps && !debug_mem && debug_visible)
        debug_overlay_hide();
    else if ((debug_fps || debug_mem) && !debug_visible)
        debug_overlay_ensure();
    uint32_t result = core_next_call(next, display, 0, 0, 0);
    if (debug_fps || debug_mem)
        debug_overlay_tick();
    return result;
}

static uint32_t on_cf_render(uint32_t view, const struct core_next *next)
{
    if (!profiler_active)
        return core_next_call(next, view, 0, 0, 0);
    uint32_t t0 = Clock_GetMicroseconds();
    uint32_t result = core_next_call(next, view, 0, 0, 0);
    uint32_t dt = Clock_GetMicroseconds() - t0;
    stats.cf_frames++;
    stats.cf_work_sum_us += dt;
    if (dt > stats.cf_work_max_us)
        stats.cf_work_max_us = dt;
    return result;
}

static uint32_t on_cf_load_cover(uint32_t view, uint32_t cover, const struct core_next *next)
{
    if (!profiler_active)
        return core_next_call(next, view, cover, 0, 0);
    uint32_t t0 = Clock_GetMicroseconds();
    uint32_t result = core_next_call(next, view, cover, 0, 0);
    uint32_t dt = Clock_GetMicroseconds() - t0;
    stats.cf_loads++;
    stats.cf_load_sum_us += dt;
    if (dt > stats.cf_load_max_us)
        stats.cf_load_max_us = dt;
    return result;
}

static uint32_t on_thumb_reader_read(uint32_t reader, uint32_t bytes, uint32_t dst,
                                     const struct core_next *next)
{
    if (!profiler_active)
        return core_next_call(next, reader, bytes, dst, 0);
    uint32_t t0 = Clock_GetMicroseconds();
    uint32_t result = core_next_call(next, reader, bytes, dst, 0);
    uint32_t dt = Clock_GetMicroseconds() - t0;
    stats.art_loads++;
    stats.art_sum_us += dt;
    if (dt > stats.art_max_us)
        stats.art_max_us = dt;
    return result;
}

static uint32_t on_art_thumb_load(uint32_t view, uint32_t alloc, const struct core_next *next)
{
    if (!profiler_active)
        return core_next_call(next, view, alloc, 0, 0);
    uint32_t t0 = Clock_GetMicroseconds();
    uint32_t result = core_next_call(next, view, alloc, 0, 0);
    uint32_t dt = Clock_GetMicroseconds() - t0;
    stats.art_loads++;
    stats.art_sum_us += dt;
    if (dt > stats.art_max_us)
        stats.art_max_us = dt;
    return result;
}

static uint32_t on_backlight_off(uint32_t controller, const struct core_next *next)
{
    if (profiler_active)
        stats.bl_off_events++;
    return core_next_call(next, controller, 0, 0, 0);
}

static uint32_t on_flush_point(uint32_t arg, const struct core_next *next)
{
    if (profiler_active && stats.ui_frames > 0)
        core_profiler_flush();
    return core_next_call(next, arg, 0, 0, 0);
}

static const struct core_hook ui_hook = {
    CORE_SITE_UI_AnimationTick_call, CORE_HOOK_FILTER, 0, on_ui_animation_tick,
};

static const struct core_hook display_hook = {
    CORE_SITE_UI_DisplayCommit_call, CORE_HOOK_FILTER, 0, on_display_commit,
};

static const struct core_hook extra_hooks[] = {
    {CORE_SITE_CoverFlowView_RenderFrame_entry, CORE_HOOK_FILTER, 0, on_cf_render},
    {CORE_SITE_CoverFlowView_LoadCoverArtwork_entry, CORE_HOOK_FILTER, 0, on_cf_load_cover},
    {CORE_SITE_ThumbReader_ReadRaw_slot, CORE_HOOK_FILTER, -10, on_thumb_reader_read},
    {CORE_SITE_ArtworkThumb_Load_entry, CORE_HOOK_FILTER, -10, on_art_thumb_load},
    {CORE_SITE_PowerController_EnterBacklightOff_entry, CORE_HOOK_FILTER, 0, on_backlight_off},
};

static const struct core_hook flush_hooks[] = {
    {CORE_SITE_Sleep_Idle_call, CORE_HOOK_FILTER, 10, on_flush_point},
    {CORE_SITE_Sleep_Request_call, CORE_HOOK_FILTER, 10, on_flush_point},
    {CORE_SITE_Preferences_FlushIfDirty_call, CORE_HOOK_FILTER, 10, on_flush_point},
};

static void ensure_ui_hook(void)
{
    if (!ui_hook_bound) {
        core_hook_bind(&ui_hook);
        ui_hook_bound = 1;
    }
}

static void ensure_display_hook(void)
{
    if (!display_hook_bound) {
        core_hook_bind(&display_hook);
        display_hook_bound = 1;
    }
}

static void ensure_profiler_hooks(void)
{
    ensure_ui_hook();
    if (!extra_hooks_bound) {
        for (uint32_t i = 0; i < sizeof extra_hooks / sizeof extra_hooks[0]; i++)
            core_hook_bind(&extra_hooks[i]);
        extra_hooks_bound = 1;
    }
    if (!flush_hooks_bound) {
        for (uint32_t i = 0; i < sizeof flush_hooks / sizeof flush_hooks[0]; i++)
            core_hook_bind(&flush_hooks[i]);
        flush_hooks_bound = 1;
    }
}

/* Report formatting (/Revision/Logs/perf.txt) */

struct text_buf {
    char *p;
    char *end;
};

static void tb_str(struct text_buf *b, const char *s)
{
    b->p = core_put_text(b->p, b->end, s);
}

static void tb_u32(struct text_buf *b, uint32_t v)
{
    b->p = core_put_number(b->p, b->end, v);
}

static void tb_hex(struct text_buf *b, uint32_t v)
{
    static const char hex[] = "0123456789abcdef";
    tb_str(b, "0x");
    for (int i = 7; i >= 0 && b->p + 1 < b->end; i--)
        *b->p++ = hex[(v >> (i * 4)) & 15u];
    if (b->p < b->end)
        *b->p = 0;
}

static const char *const storage_mode_names[] = {"Auto", "Flash", "HDD"};
static const char *const power_profile_names[] = {"Balanced", "Performance", "Battery Saver"};

static uint32_t estimate_percentile_bucket(uint32_t pct)
{
    if (!stats.ui_frames)
        return 0;
    uint32_t target = (stats.ui_frames * pct + 99u) / 100u;
    uint32_t acc = 0;
    for (uint32_t b = 0; b < HIST_BUCKETS; b++) {
        acc += stats.ui_hist[b];
        if (acc >= target)
            return b;
    }
    return HIST_BUCKETS - 1;
}

int core_profiler_flush(void)
{
    if (!core_file_create_directory(LOG_DIR)) {
        last_flush_state = -1;
        return 0;
    }
    char *buf = Heap_AllocateZeroed(2048);
    if (!buf) {
        last_flush_state = -1;
        return 0;
    }
    struct text_buf b = {buf, buf + 2048};
    uint32_t elapsed_ms = (Clock_GetMicroseconds() - stats.start_us) / 1000u;
    int detected_flash = core_storage_is_flash(ATA_Identify);
    int effective_flash = core_storage_effective_is_flash(ATA_Identify);
    int32_t smode = core_settings_get_int(CORE_SETTINGS_OWNER_CORE, CORE_KEY_STORAGE_MODE,
                                          CORE_STORAGE_AUTO);
    int32_t pprof = core_settings_get_int(CORE_SETTINGS_OWNER_CORE, CORE_KEY_POWER_PROFILE,
                                          CORE_POWER_BALANCED);
    if (smode < 0 || smode > 2)
        smode = 0;
    if (pprof < 0 || pprof > 2)
        pprof = 0;

    tb_str(&b, "RevisionOS Phase 1 Performance Profile\n");
    tb_str(&b, "version="); tb_str(&b, CORE_VERSION); tb_str(&b, "\n");
    tb_str(&b, "storage_setting="); tb_str(&b, storage_mode_names[smode]);
    tb_str(&b, " detected="); tb_str(&b, detected_flash ? "Flash" : "HDD");
    tb_str(&b, " effective="); tb_str(&b, effective_flash ? "Flash" : "HDD"); tb_str(&b, "\n");
    tb_str(&b, "power_profile="); tb_str(&b, power_profile_names[pprof]);
    tb_str(&b, " elapsed_ms="); tb_u32(&b, elapsed_ms); tb_str(&b, "\n\n");

    tb_str(&b, "[ui_loop]\n");
    tb_str(&b, "frames="); tb_u32(&b, stats.ui_frames);
    if (stats.ui_frames > 0) {
        tb_str(&b, " work_avg_us="); tb_u32(&b, stats.ui_work_sum_us / stats.ui_frames);
        tb_str(&b, " work_min_us="); tb_u32(&b, stats.ui_work_min_us);
        tb_str(&b, " work_max_us="); tb_u32(&b, stats.ui_work_max_us);
        tb_str(&b, " p50="); tb_str(&b, hist_labels[estimate_percentile_bucket(50)]);
        tb_str(&b, " p95="); tb_str(&b, hist_labels[estimate_percentile_bucket(95)]);
    }
    tb_str(&b, "\n");
    if (stats.ui_frames > 1) {
        tb_str(&b, "delta_avg_us="); tb_u32(&b, stats.ui_delta_sum_us / (stats.ui_frames - 1));
        tb_str(&b, " delta_min_us="); tb_u32(&b, stats.ui_delta_min_us);
        tb_str(&b, " delta_max_us="); tb_u32(&b, stats.ui_delta_max_us);
        tb_str(&b, "\n");
    }
    tb_str(&b, "hist=");
    for (uint32_t i = 0; i < HIST_BUCKETS; i++) {
        if (i)
            tb_str(&b, " ");
        tb_str(&b, hist_labels[i]);
        tb_str(&b, ":");
        tb_u32(&b, stats.ui_hist[i]);
    }
    tb_str(&b, "\n\n[cover_flow_and_artwork]\n");
    {
        struct core_cf_fast_stats cfs;
        core_coverflow_fast_get_stats(&cfs);
        tb_str(&b, "cf_fast="); tb_u32(&b, cfs.fast_frames);
        tb_str(&b, " fallback="); tb_u32(&b, cfs.fallback_frames);
        tb_str(&b, " p0="); tb_hex(&b, (uint32_t)cfs.last_p0);
        tb_str(&b, " p5="); tb_hex(&b, (uint32_t)cfs.last_p5);
        tb_str(&b, " p11="); tb_hex(&b, (uint32_t)cfs.last_p11);
        tb_str(&b, " p15="); tb_hex(&b, (uint32_t)cfs.last_p15);
        tb_str(&b, " cz="); tb_hex(&b, (uint32_t)cfs.last_cz);
        tb_str(&b, " cw="); tb_hex(&b, (uint32_t)cfs.last_cw);
        tb_str(&b, "\n");
    }
    tb_str(&b, "cf_frames="); tb_u32(&b, stats.cf_frames);
    if (stats.cf_frames > 0) {
        tb_str(&b, " avg_us="); tb_u32(&b, stats.cf_work_sum_us / stats.cf_frames);
        tb_str(&b, " max_us="); tb_u32(&b, stats.cf_work_max_us);
    }
    tb_str(&b, "\ncf_cover_loads="); tb_u32(&b, stats.cf_loads);
    if (stats.cf_loads > 0) {
        tb_str(&b, " avg_us="); tb_u32(&b, stats.cf_load_sum_us / stats.cf_loads);
        tb_str(&b, " max_us="); tb_u32(&b, stats.cf_load_max_us);
    }
    tb_str(&b, "\nartwork_thumb_loads="); tb_u32(&b, stats.art_loads);
    if (stats.art_loads > 0) {
        tb_str(&b, " avg_us="); tb_u32(&b, stats.art_sum_us / stats.art_loads);
        tb_str(&b, " max_us="); tb_u32(&b, stats.art_max_us);
    }

    tb_str(&b, "\n\n[power_dvfs]\n");
    tb_str(&b, "pll_mhz="); tb_u32(&b, PowerMgmt_PllMhz);
    tb_str(&b, " cur_state="); tb_u32(&b, PowerMgmt_CurrentState);
    tb_str(&b, " flags="); tb_hex(&b, PowerMgmt_State[PowerMgmtState_flags / 4]);
    tb_str(&b, " bl_off="); tb_u32(&b, stats.bl_off_events); tb_str(&b, "\n");
    uint32_t dstate[4], total_ticks = 0;
    for (uint32_t i = 0; i < 4; i++) {
        dstate[i] = PowerMgmt_StateCounts[i] - stats.start_state_counts[i];
        total_ticks += dstate[i];
    }
    tb_str(&b, "state_ticks=");
    for (uint32_t i = 0; i < 4; i++) {
        if (i)
            tb_str(&b, " ");
        tb_str(&b, "S"); tb_u32(&b, i); tb_str(&b, ":"); tb_u32(&b, dstate[i]);
        if (total_ticks > 0) {
            tb_str(&b, "("); tb_u32(&b, (dstate[i] * 100u) / total_ticks); tb_str(&b, "%)");
        }
    }
    tb_str(&b, "\nwin_busy_ticks=");
    tb_u32(&b, PowerMgmt_State[PowerMgmtState_busy_ticks / 4]);
    tb_str(&b, " win_idle_ticks=");
    tb_u32(&b, PowerMgmt_State[PowerMgmtState_idle_ticks / 4]);
    tb_str(&b, "\npwrcon0="); tb_hex(&b, ClockRegisters[ClockRegisters_pwrcon0 / 4]);
    tb_str(&b, " pwrcon1="); tb_hex(&b, ClockRegisters[ClockRegisters_pwrcon1 / 4]);

    tb_str(&b, "\n\n[memory]\n");
    uint32_t heap_free = RV_FIELD(MainHeap, MainHeap_free_bytes, uint32_t);
    uint8_t *cache = BlockCache_Get();
    uint32_t bc_free = cache ? RV_FIELD(cache, BlockCache_free_count, uint32_t) : 0;
    uint32_t bc_total = cache ? RV_FIELD(cache, BlockCache_total_blocks, uint32_t) : 0;
    tb_str(&b, "main_heap_free_kb="); tb_u32(&b, heap_free / 1024u);
    tb_str(&b, " block_cache_free="); tb_u32(&b, bc_free);
    tb_str(&b, " block_cache_total="); tb_u32(&b, bc_total);

    struct core_artwork_cache_stats ac;
    core_artwork_cache_get_stats(&ac);
    tb_str(&b, "\n\n[artwork_cache]\n");
    tb_str(&b, "enabled="); tb_u32(&b, core_artwork_cache_enabled() ? 1u : 0u);
    tb_str(&b, " hits="); tb_u32(&b, ac.hits);
    tb_str(&b, " misses="); tb_u32(&b, ac.misses);
    tb_str(&b, " handle_hits="); tb_u32(&b, ac.handle_hits);
    tb_str(&b, " evictions="); tb_u32(&b, ac.evictions);
    tb_str(&b, "\nslots="); tb_u32(&b, ac.slots_used);
    tb_str(&b, " used_kb="); tb_u32(&b, ac.bytes_used / 1024u);
    tb_str(&b, " budget_kb="); tb_u32(&b, ac.budget_bytes / 1024u);
    tb_str(&b, " handles="); tb_u32(&b, ac.handles_open);
    tb_str(&b, " ui_period_ms="); tb_u32(&b, core_perf_ui_current_period_ms());

    tb_str(&b, "\n\n[tasks]\n");
    uint32_t max_tasks = Kernel_TaskMaxIndex;
    if (max_tasks > MAX_TASKS)
        max_tasks = MAX_TASKS;
    for (uint32_t i = 0; i < max_tasks; i++) {
        uint32_t ticks = task_run_ticks(i);
        if (!ticks)
            continue;
        tb_str(&b, "t"); tb_u32(&b, i);
        tb_str(&b, "(p"); tb_u32(&b, task_priority(i)); tb_str(&b, ")=");
        tb_u32(&b, ticks); tb_str(&b, " ");
    }
    tb_str(&b, "\n");

    uint32_t len = (uint32_t)(b.p - buf);
    int ok = 0;
    void *handle = NULL;
    if (core_file_open(LOG_PATH, CORE_FILE_WRITE, &handle)) {
        ok = core_file_write(handle, buf, len);
        core_file_close(handle);
    }
    Heap_Free(buf);
    last_flush_state = ok ? 1 : -1;
    last_flush_frames = stats.ui_frames;
    return ok;
}

/* UI: Performance and Developer Options screens */

static const struct rv_bitmap icon_optimize = {"optimize"};
static const struct rv_bitmap icon_developer = {"developer"};

static const char *storage_labels[3] = {"Auto (HDD)", "Flash", "HDD"};
static const char *flash_awake_labels[3] = {"Auto (Flash)", "Always On", "Off (Stock)"};
static const char *const optimize_labels[3] = {"Auto", "Performance", "Memory"};
static const char *const game_60fps_labels[2] = {"Off (Stock 30 Hz)", "On (Some run 2x)"};

static char detail_buf[32];

/* Performance screen */
static uint32_t perf_count(const struct rv_context *ctx)
{
    (void)ctx;
    return 7;
}

static const char *perf_row(const struct rv_context *ctx, uint32_t index, const char **detail)
{
    (void)ctx;
    switch (index) {
    case 0: {
        int32_t m = core_settings_get_int(CORE_SETTINGS_OWNER_CORE, CORE_KEY_STORAGE_MODE,
                                          CORE_STORAGE_AUTO);
        *detail = storage_labels[m >= 0 && m < 3 ? m : 0];
        return "Storage Mode";
    }
    case 1: {
        int32_t f = core_settings_get_int(CORE_SETTINGS_OWNER_CORE, CORE_KEY_FLASH_AWAKE,
                                          CORE_FLASH_AWAKE_AUTO);
        *detail = flash_awake_labels[f >= 0 && f < 3 ? f : 0];
        return "Keep Flash Awake";
    }
    case 2: {
        int32_t r = core_settings_get_int(CORE_SETTINGS_OWNER_CORE, CORE_KEY_UI_REFRESH,
                                          CORE_UI_REFRESH_SMOOTH);
        *detail = r == CORE_UI_REFRESH_STANDARD ? "Standard (30 Hz)" : "Smooth (60 Hz)";
        return "Animations";
    }
    case 3: {
        int32_t r = core_settings_get_int(CORE_SETTINGS_OWNER_CORE, CORE_KEY_UI_REFRESH,
                                          CORE_UI_REFRESH_SMOOTH);
        if (r == CORE_UI_REFRESH_STANDARD)
            *detail = "Off (30 Hz UI)";
        else
            *detail = core_perf_ui_game_60fps() ? "On (Experimental)" : "Off (30 Hz)";
        return "60 FPS in Games";
    }
    case 4:
        *detail = core_artwork_cache_enabled() ? "On (Auto RAM)" : "Off";
        return "Artwork Cache";
    case 5: {
        int32_t p = core_power_gov_profile();
        *detail = power_profile_names[p >= 0 && p < 3 ? p : 0];
        return "Power Profile";
    }
    case 6: {
        int32_t o = core_settings_get_int(CORE_SETTINGS_OWNER_CORE, CORE_KEY_OPTIMIZE,
                                          CORE_OPTIMIZE_AUTO);
        *detail = optimize_labels[o >= 0 && o < 3 ? o : 0];
        return "Optimize";
    }
    default:
        *detail = "";
        return "";
    }
}

static int perf_select(const struct rv_context *ctx, uint32_t index)
{
    (void)ctx;
    if (index == 2) {
        int32_t r = core_settings_get_int(CORE_SETTINGS_OWNER_CORE, CORE_KEY_UI_REFRESH,
                                          CORE_UI_REFRESH_SMOOTH);
        int32_t next_mode = r == CORE_UI_REFRESH_STANDARD ? CORE_UI_REFRESH_SMOOTH
                                                          : CORE_UI_REFRESH_STANDARD;
        core_settings_set_int(CORE_SETTINGS_OWNER_CORE, CORE_KEY_UI_REFRESH, next_mode);
        core_perf_ui_apply_mode(next_mode);
        struct core_screen *perf = core_screens_find(NULL, "core.performance");
        if (perf)
            core_screens_refresh(perf);
        return 0;
    }
    if (index == 3) {
        int next_en = !core_perf_ui_game_60fps();
        core_settings_set_int(CORE_SETTINGS_OWNER_CORE, CORE_KEY_GAME_60FPS, next_en);
        core_perf_ui_set_game_60fps(next_en);
        struct core_screen *perf = core_screens_find(NULL, "core.performance");
        if (perf)
            core_screens_refresh(perf);
        return 0;
    }
    if (index == 4) {
        int next_en = !core_artwork_cache_enabled();
        core_settings_set_int(CORE_SETTINGS_OWNER_CORE, CORE_KEY_ARTWORK_CACHE, next_en);
        core_artwork_cache_set_enabled(next_en);
        struct core_screen *perf = core_screens_find(NULL, "core.performance");
        if (perf)
            core_screens_refresh(perf);
        return 0;
    }
    const char *target = index == 0 ? "core.storage_mode"
                         : index == 1 ? "core.flash_awake"
                         : index == 5 ? "core.power_profile"
                         : index == 6 ? "core.optimize"
                                      : NULL;
    if (!target)
        return 0;
    struct core_screen *s = core_screens_find(NULL, target);
    if (s)
        core_screens_push(s, core_screens_caller, NULL);
    return 0;
}

/* Profiler Status text page (note: system font avoids '+', ';', '>', '_') */
static char p_state[64];
static char p_ui[64];
static char p_cf[64];
static char p_art[64];
static char p_mem[64];
static char p_log[64];

static const char *const status_paragraphs[] = {
    p_state,
    p_ui,
    p_cf,
    p_art,
    p_mem,
    p_log,
};

static void format_status_page(void)
{
    struct text_buf b;
    b.p = p_state; b.end = p_state + sizeof p_state;
    tb_str(&b, "Profiler: ");
    tb_str(&b, profiler_active ? "Running" : "Stopped");
    tb_str(&b, ", ");
    tb_str(&b, core_storage_effective_is_flash(ATA_Identify) ? "Flash" : "HDD");
    tb_str(&b, ", ");
    tb_u32(&b, core_power_gov_cpu_mhz());
    tb_str(&b, " MHz, ");
    tb_u32(&b, core_perf_ui_current_period_ms());
    tb_str(&b, " ms");

    b.p = p_ui; b.end = p_ui + sizeof p_ui;
    tb_str(&b, "UI frames: "); tb_u32(&b, stats.ui_frames);
    if (stats.ui_frames > 0) {
        tb_str(&b, ", avg "); tb_u32(&b, stats.ui_work_sum_us / stats.ui_frames);
        tb_str(&b, " us, max "); tb_u32(&b, stats.ui_work_max_us); tb_str(&b, " us");
    }

    b.p = p_cf; b.end = p_cf + sizeof p_cf;
    tb_str(&b, "Cover Flow: "); tb_u32(&b, stats.cf_frames);
    tb_str(&b, " frames, Artwork loads: "); tb_u32(&b, stats.art_loads);

    struct core_artwork_cache_stats ac;
    core_artwork_cache_get_stats(&ac);
    b.p = p_art; b.end = p_art + sizeof p_art;
    tb_str(&b, "Art cache: "); tb_u32(&b, ac.hits);
    tb_str(&b, " hits, "); tb_u32(&b, ac.misses);
    tb_str(&b, " miss, "); tb_u32(&b, ac.bytes_used / 1024u);
    tb_str(&b, " KB");

    b.p = p_mem; b.end = p_mem + sizeof p_mem;
    uint32_t heap_kb = RV_FIELD(MainHeap, MainHeap_free_bytes, uint32_t) / 1024u;
    uint8_t *cache = BlockCache_Get();
    uint32_t bc_free = cache ? RV_FIELD(cache, BlockCache_free_count, uint32_t) : 0;
    uint32_t bc_total = cache ? RV_FIELD(cache, BlockCache_total_blocks, uint32_t) : 0;
    tb_str(&b, "Heap free: "); tb_u32(&b, heap_kb);
    tb_str(&b, " KB, Cache: "); tb_u32(&b, bc_free);
    tb_str(&b, "/"); tb_u32(&b, bc_total);

    b.p = p_log; b.end = p_log + sizeof p_log;
    if (last_flush_state == 1) {
        tb_str(&b, "Saved /Revision/Logs/perf.txt (");
        tb_u32(&b, last_flush_frames);
        tb_str(&b, " frames)");
    } else if (last_flush_state == -1) {
        tb_str(&b, "Last save to /Revision/Logs/perf.txt failed");
    } else {
        tb_str(&b, "Log file: /Revision/Logs/perf.txt");
    }
}

/* Developer Options screen */
static uint32_t dev_count(const struct rv_context *ctx)
{
    (void)ctx;
    return 5;
}

static const char *dev_row(const struct rv_context *ctx, uint32_t index, const char **detail)
{
    (void)ctx;
    switch (index) {
    case 0:
        *detail = profiler_active ? "On" : "Off";
        return "Telemetry Profiler";
    case 1:
        if (last_flush_state == 1) {
            struct text_buf b = {detail_buf, detail_buf + sizeof detail_buf};
            tb_str(&b, "Saved (");
            tb_u32(&b, last_flush_frames);
            tb_str(&b, ")");
            *detail = detail_buf;
        } else if (last_flush_state == -1) {
            *detail = "Failed";
        } else {
            *detail = "Write perf.txt";
        }
        return "Save Perf Log Now";
    case 2:
        *detail = "View live stats";
        return "Profiler Status";
    case 3:
        *detail = debug_fps ? "On" : "Off";
        return "FPS Overlay Bar";
    case 4:
        *detail = debug_mem ? "On" : "Off";
        return "Memory Usage Bar";
    default:
        *detail = "";
        return "";
    }
}

static void apply_debug_overlays(void)
{
    UI_DebugFpsOverlayEnabled = debug_fps;
    UI_DebugMemoryBarEnabled = debug_mem;
    debug_clear_pending = 1;
    if (debug_fps || debug_mem)
        ensure_display_hook();
    else
        debug_overlay_hide();
}

static int dev_select(const struct rv_context *ctx, uint32_t index)
{
    (void)ctx;
    switch (index) {
    case 0:
        if (profiler_active) {
            if (stats.ui_frames > 0)
                core_profiler_flush();
            profiler_active = 0;
        } else {
            profiler_reset();
            ensure_profiler_hooks();
            profiler_active = 1;
        }
        core_settings_set_int(CORE_SETTINGS_OWNER_CORE, CORE_KEY_PROFILER, profiler_active);
        break;
    case 1:
        core_profiler_flush();
        break;
    case 2: {
        format_status_page();
        struct core_screen *s = core_screens_find(NULL, "core.profiler_status");
        if (s)
            core_screens_push(s, core_screens_caller, NULL);
        return 0;
    }
    case 3:
        debug_fps = !debug_fps;
        core_settings_set_int(CORE_SETTINGS_OWNER_CORE, CORE_KEY_DEBUG_FPS, debug_fps);
        apply_debug_overlays();
        break;
    case 4:
        debug_mem = !debug_mem;
        core_settings_set_int(CORE_SETTINGS_OWNER_CORE, CORE_KEY_DEBUG_MEM, debug_mem);
        apply_debug_overlays();
        break;
    default:
        return 0;
    }
    struct core_screen *dev = core_screens_find(NULL, "core.developer");
    if (dev)
        core_screens_refresh(dev);
    return 0;
}

static const struct rv_screen screens[] = {
    {.id = "core.performance", .title = "Performance", .kind = RV_SCREEN_KIND_DYNAMIC_LIST,
     .dynamic = {.count = perf_count, .row = perf_row, .select = perf_select,
                 .detail = RV_DETAIL_BELOW_SUBMENU},
     .caption = "Speed, battery, and cache", .bitmap = &icon_optimize},
    {.id = "core.storage_mode", .title = "Storage Mode", .kind = RV_SCREEN_KIND_CHOICE,
     .choice = {.key = CORE_KEY_STORAGE_MODE, .labels = storage_labels, .count = 3},
     .caption = "Applies on restart", .bitmap = &icon_optimize},
    {.id = "core.flash_awake", .title = "Keep Flash Awake", .kind = RV_SCREEN_KIND_CHOICE,
     .choice = {.key = CORE_KEY_FLASH_AWAKE, .labels = flash_awake_labels, .count = 3},
     .caption = "Skips ATA power-cuts on flash", .bitmap = &icon_optimize},
    {.id = "core.game_60fps", .title = "60 FPS in Games", .kind = RV_SCREEN_KIND_CHOICE,
     .choice = {.key = CORE_KEY_GAME_60FPS, .labels = game_60fps_labels, .count = 2},
     .caption = "Some games may run at 2x speed", .bitmap = &icon_optimize},
    {.id = "core.power_profile", .title = "Power Profile", .kind = RV_SCREEN_KIND_CHOICE,
     .choice = {.key = CORE_KEY_POWER_PROFILE, .labels = power_profile_names, .count = 3},
     .caption = "Balanced saves battery when idle", .bitmap = &icon_optimize},
    {.id = "core.developer", .title = "Developer Options", .kind = RV_SCREEN_KIND_DYNAMIC_LIST,
     .dynamic = {.count = dev_count, .row = dev_row, .select = dev_select,
                 .detail = RV_DETAIL_BELOW_SUBMENU},
     .caption = "Diagnostics and overlays", .bitmap = &icon_developer},
    {.id = "core.profiler_status", .title = "Profiler Status", .kind = RV_SCREEN_KIND_TEXT,
     .text = {status_paragraphs, sizeof status_paragraphs / sizeof status_paragraphs[0]}},
};

void core_profiler_init(void)
{
    profiler_active =
        core_settings_get_int(CORE_SETTINGS_OWNER_CORE, CORE_KEY_PROFILER, 0) != 0;
    debug_fps =
        core_settings_get_int(CORE_SETTINGS_OWNER_CORE, CORE_KEY_DEBUG_FPS, 0) != 0;
    debug_mem =
        core_settings_get_int(CORE_SETTINGS_OWNER_CORE, CORE_KEY_DEBUG_MEM, 0) != 0;
    /* Clear legacy Apple UART PowerMgmt log flag if persisted (triggers uidiv/0 in PowerMgmt_RunTask). */
    if (core_settings_get_int(CORE_SETTINGS_OWNER_CORE, CORE_KEY_DEBUG_POWER_LOG, 0) != 0)
        core_settings_set_int(CORE_SETTINGS_OWNER_CORE, CORE_KEY_DEBUG_POWER_LOG, 0);

    if (profiler_active) {
        profiler_reset();
        ensure_profiler_hooks();
    }
    if (debug_fps || debug_mem)
        apply_debug_overlays();
}

void core_profiler_register(void)
{
    storage_labels[0] = core_storage_is_flash(ATA_Identify) ? "Auto (Flash)" : "Auto (HDD)";
    flash_awake_labels[0] =
        core_storage_effective_is_flash(ATA_Identify) ? "Auto (Flash)" : "Auto (HDD)";
    core_screens_register(NULL, 0, screens, sizeof screens / sizeof screens[0]);
}
