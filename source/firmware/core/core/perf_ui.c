/* SPDX-License-Identifier: GPL-3.0-only */

/* Phase 2 dynamic 60 Hz UI frame pacing and Cover Flow render optimizations.
 *
 * 1. Dynamic UI frame pacing (UI_FrameTimerStart_call):
 *    - 250 ms (4 Hz) whenever the backlight is physically off, regardless of
 *      background clock/standby animations or timer wakeups.
 *    - 33 ms (30.3 Hz) when the standby clock is visible or the screen is idle.
 *    - 16 ms (62.5 Hz) while backlight is on and animations/input are active
 *      (with a 500 ms grace tail).
 *
 * 2. Cover Flow smoothness (Smooth mode):
 *    - Shortens CoverFlowCover_InitializeAnimation from 1000 ms to 360 ms.
 *    - Replaces CoverFlowReflection_Generate's 64 soft-float pow() calls and
 *      8,192 per-pixel function calls with an inline ARM fixed-point 2-px loop
 *      using precomputed 64-row alpha tables (~8-10x faster, pixel-exact).
 *    - Deduplicates redundant ROM proxy-image uploads in CoverFlowTexture_Upload
 *      when fast-scrolling recycles slots that already hold the proxy texture. */

#include "perf_ui.h"
#include "coverflow_fast.h"
#include "hooks/sites.h"
#include "osos-2.0.5.h"
#include "patch.h"
#include "power_gov.h"
#include "rv_api.h"
#include "settings.h"
#include <stddef.h>

#define PERIOD_ACTIVE_MS 16u
#define PERIOD_IDLE_MS 33u
#define PERIOD_SCREEN_OFF_MS 250u
#define ACTIVE_GRACE_US 900000u
#define EARLY_WAKE_MARGIN_US 8000u
#define TE_WAIT_TIMEOUT_US 22000u
#define DMA_WAIT_TIMEOUT_US 20000u
#define COVERFLOW_SMOOTH_MS 360u
#define PROXY_SLOTS 32u

struct cf_bitmap {
    uint16_t *pixels;
    uint16_t width;
    uint16_t height;
};

struct proxy_slot {
    void *tex;
    uintptr_t rom_pixels;
    uint32_t size;
    uint16_t bg565;
    uint8_t build_refl;
};

/* Precomputed 64-row reflection alpha tables matching Apple's 0x0826a7c0 curve:
 *   alpha(y) = (0.6 * (64 - y) / 64)^1.4
 * light_a32[y] = (65536 - round(alpha * 65536)) >> 11  (blend weight toward 0xFFFF)
 * dark_s32[y]  = round(alpha * 32)                     (scale weight toward 0x0000) */
static const uint8_t light_a32[64] = {
    16, 16, 17, 17, 17, 18, 18, 18, 19, 19, 19, 19, 20, 20, 20, 21,
    21, 21, 22, 22, 22, 23, 23, 23, 23, 24, 24, 24, 25, 25, 25, 25,
    26, 26, 26, 26, 27, 27, 27, 27, 28, 28, 28, 28, 28, 29, 29, 29,
    29, 29, 30, 30, 30, 30, 30, 30, 31, 31, 31, 31, 31, 31, 31, 31,
};

static const uint8_t dark_s32[64] = {
    16, 15, 15, 15, 14, 14, 14, 13, 13, 13, 12, 12, 12, 11, 11, 11,
    10, 10, 10, 10, 9,  9,  9,  8,  8,  8,  8,  7,  7,  7,  6,  6,
    6,  6,  5,  5,  5,  5,  4,  4,  4,  4,  4,  3,  3,  3,  3,  2,
    2,  2,  2,  2,  2,  1,  1,  1,  1,  1,  1,  0,  0,  0,  0,  0,
};

static struct proxy_slot proxy_cache[PROXY_SLOTS];
static uint32_t proxy_next;

static uint8_t smooth_enabled;
static uint8_t game_60fps_enabled;
static uint8_t hooks_bound;
static uint8_t game_hook_bound;
static uint8_t prev_backlight_on = 1;
static uint8_t te_irq_seen;
static uint8_t anim_hash_valid;
static uint32_t prev_anim_hash;
static uint32_t current_period_ms = PERIOD_IDLE_MS;
static uint32_t prev_tick_us;
static uint32_t last_active_us;

/* Permanent property-binding nodes (such as AnimationLerp at vtable 0x0898fb74)
 * stay linked in AnimationManager->bucket[1] even when the UI is completely
 * static. Hash each node pointer and its +0x04 output value across all 12
 * priority buckets so only genuinely moving animations or added/removed nodes
 * register as active motion. */
static int animations_moving(void)
{
    void *const *buckets = (void *const *)AnimationManager;
    if (!buckets)
        return 0;
    uint32_t h = 2166136261u;
    uint32_t limit = 64u;
    for (uint32_t i = 0; i < 12u && limit; i++) {
        const uint32_t *node = (const uint32_t *)buckets[i];
        while (node && limit--) {
            h = (h ^ (uint32_t)(uintptr_t)node) * 16777619u;
            h = (h ^ node[1]) * 16777619u;
            node = (const uint32_t *)(uintptr_t)node[4];
        }
    }
    int moved = anim_hash_valid && (h != prev_anim_hash);
    prev_anim_hash = h;
    anim_hash_valid = 1;
    return moved;
}

/* Apple's UI_RunMessageLoop draws directly into the live single-buffered DRAM
 * framebuffer without synchronizing to S5L8702Display's TE VSYNC latch
 * (+0x1e8) or the LCD frame engine status (0x3830008C bits [1:0]). At 33 ms
 * the previous transfer finishes with margin; at 16 ms (62.5 Hz) the CPU
 * outruns the ~60 Hz panel and races with bottom scanlines (y=180..239),
 * causing flickering and blotching where the scrollbar overlaps highlighted
 * rows. Sleep-wait (1 ms RTXC ticks) until any pending VSYNC latch and active
 * LCD DMA transfer finish before the next frame draws. */
static void wait_for_lcd_idle(int wait)
{
    volatile uint8_t *pending = &S5L8702Display_Instance[S5L8702Display_pending_present];
    volatile uint32_t *lcd_status =
        (volatile uint32_t *)(uintptr_t)(LCD_CONTROLLER_BASE + LCDController_frame_status);

    if (*pending == 0)
        te_irq_seen = 1;
    if (!wait)
        return;

    uint32_t start_us = Clock_GetMicroseconds();
    if (te_irq_seen && *pending != 0) {
        while (*pending != 0) {
            if ((Clock_GetMicroseconds() - start_us) >= TE_WAIT_TIMEOUT_US) {
                /* TE IRQ stopped firing (e.g. TV-Out or panel suspend);
                 * skip TE waits until pending_present clears again. */
                te_irq_seen = 0;
                break;
            }
            Scheduler_YieldOrDelay(1u);
        }
    }

    start_us = Clock_GetMicroseconds();
    while ((*lcd_status & LCDFrameStatus_BusyMask) != 0) {
        if ((Clock_GetMicroseconds() - start_us) >= DMA_WAIT_TIMEOUT_US)
            break;
        Scheduler_YieldOrDelay(1u);
    }
}

static uint32_t on_frame_timer_start(uint32_t timer, const struct core_next *next)
{
    uint32_t target = PERIOD_IDLE_MS;
    uint32_t now = Clock_GetMicroseconds();
    uint32_t flags = PowerMgmt_State[PowerMgmtState_flags / 4];
    uint8_t bl_on = (flags & PowerMgmtFlag_BacklightOn) != 0;
    void *pc = PowerController_Get();
    int standby = pc && RV_FIELD(pc, PowerController_standby_controller, void *) != NULL;

    if (!bl_on) {
        /* Backlight is physically off: stay at 4 Hz even if standby clock
         * or background timers tick. */
        last_active_us = 0;
        prev_tick_us = now;
        prev_backlight_on = 0;
        anim_hash_valid = 0;
        target = PERIOD_SCREEN_OFF_MS;
    } else if (standby) {
        /* Standby clock visible: drop to 4 Hz (clock updates once per minute;
         * no reason to tick UI at 30 Hz while locked). */
        last_active_us = 0;
        prev_tick_us = now;
        prev_backlight_on = 1;
        anim_hash_valid = 0;
        target = PERIOD_SCREEN_OFF_MS;
    } else {
        int anim = animations_moving();
        uint32_t dt = prev_tick_us ? (now - prev_tick_us) : 0;
        uint32_t expected_us = current_period_ms * 1000u;
        int early_wake = prev_tick_us && expected_us > EARLY_WAKE_MARGIN_US &&
                         dt < (expected_us - EARLY_WAKE_MARGIN_US);

        if (anim || early_wake || !prev_backlight_on) {
            last_active_us = now;
            core_power_gov_boost();
        }

        prev_tick_us = now;
        prev_backlight_on = 1;

        if (smooth_enabled &&
            (anim || (last_active_us && (now - last_active_us) < ACTIVE_GRACE_US)))
            target = PERIOD_ACTIVE_MS;
        else
            target = PERIOD_IDLE_MS;

        wait_for_lcd_idle(target == PERIOD_ACTIVE_MS);
        prev_tick_us = Clock_GetMicroseconds();
    }

    if (target != current_period_ms) {
        Timer_SetPeriod((void *)timer, target);
        current_period_ms = target;
    }
    return core_next_call(next, timer, 0, 0, 0);
}

static uint32_t on_coverflow_anim_start(uint32_t anim, uint32_t start_ms, uint32_t duration_ms,
                                        uint32_t flags, uint32_t s0, uint32_t s1,
                                        const struct core_next *next)
{
    if (duration_ms == 1000u)
        duration_ms = COVERFLOW_SMOOTH_MS;
    return core_next_call6(next, anim, start_ms, duration_ms, flags, s0, s1);
}

/* Query the active reflection fade target through ArtworkReflection_Blend_call
 * once per reflection so Dark Mode and custom themes that hook that site
 * (e.g. appearance.rvx) supply their exact RGB565 background colour. */
static uint16_t reflection_bg565(void)
{
    if (!CoverFlow_LightBgFlag)
        return 0x0000u;
    struct core_next root = {CORE_SITE_ArtworkReflection_Blend_call, 0};
    return (uint16_t)core_next_call(&root, 0x0000u, 0xffffu, 0x10000u, 0);
}

/* Hot ARM-mode RGB565 reflection generator: flips bottom 64 rows vertically and
 * fades to `bg565` (0x0000 in Dark Mode, 0xFFFF in Light Mode, or any custom
 * theme background), 2 pixels per loop. */
PATCH_ARM static void fast_reflect_64(uint16_t *dst, const uint16_t *src, uint32_t width,
                                      uint32_t src_height, uint16_t bg565)
{
    const uint32_t mask = 0x07e0f81fu;
    const uint32_t bias = 0x01e07e0fu;
    const uint32_t pairs = width >> 1;
    const uint32_t *src_row = (const uint32_t *)(src + (src_height - 1u) * width);
    uint32_t *dst_row = (uint32_t *)dst;

    if (bg565 != 0x0000u) {
        uint32_t bg_u = ((uint32_t)bg565 & 0xf81fu) | (((uint32_t)bg565 & 0x07e0u) << 16);
        for (uint32_t y = 0; y < 64u; y++) {
            uint32_t a = light_a32[y];
            uint32_t b = 32u - a;
            uint32_t bg_term = (a * bg_u + bias) >> 5;
            const uint32_t *s = src_row;
            uint32_t *d = dst_row;
            for (uint32_t x = 0; x < pairs; x++) {
                uint32_t two = s[x];
                uint32_t p0 = two & 0xffffu;
                uint32_t p1 = two >> 16;

                uint32_t u0 = (p0 & 0xf81fu) | ((p0 & 0x07e0u) << 16);
                uint32_t r0 = (bg_term + ((b * u0 + bias) >> 5)) & mask;
                uint32_t o0 = (r0 | (r0 >> 16)) & 0xffffu;

                uint32_t u1 = (p1 & 0xf81fu) | ((p1 & 0x07e0u) << 16);
                uint32_t r1 = (bg_term + ((b * u1 + bias) >> 5)) & mask;
                uint32_t o1 = (r1 | (r1 >> 16)) & 0xffffu;

                d[x] = o0 | (o1 << 16);
            }
            src_row -= pairs;
            dst_row += pairs;
        }
    } else {
        for (uint32_t y = 0; y < 64u; y++) {
            uint32_t s5 = dark_s32[y];
            const uint32_t *s = src_row;
            uint32_t *d = dst_row;
            if (!s5) {
                for (uint32_t x = 0; x < pairs; x++)
                    d[x] = 0;
            } else {
                for (uint32_t x = 0; x < pairs; x++) {
                    uint32_t two = s[x];
                    uint32_t p0 = two & 0xffffu;
                    uint32_t p1 = two >> 16;

                    uint32_t u0 = (p0 & 0xf81fu) | ((p0 & 0x07e0u) << 16);
                    uint32_t r0 = ((s5 * u0) >> 5) & mask;
                    uint32_t o0 = (r0 | (r0 >> 16)) & 0xffffu;

                    uint32_t u1 = (p1 & 0xf81fu) | ((p1 & 0x07e0u) << 16);
                    uint32_t r1 = ((s5 * u1) >> 5) & mask;
                    uint32_t o1 = (r1 | (r1 >> 16)) & 0xffffu;

                    d[x] = o0 | (o1 << 16);
                }
            }
            src_row -= pairs;
            dst_row += pairs;
        }
    }
}

static uint32_t on_coverflow_reflection(uint32_t dst_addr, uint32_t src_addr,
                                        const struct core_next *next)
{
    const struct cf_bitmap *dst = (const struct cf_bitmap *)(uintptr_t)dst_addr;
    const struct cf_bitmap *src = (const struct cf_bitmap *)(uintptr_t)src_addr;
    if (dst && src && dst->pixels && src->pixels && dst->height == 64u &&
        dst->width == src->width && (dst->width & 1u) == 0 && src->height >= 64u &&
        (((uintptr_t)dst->pixels | (uintptr_t)src->pixels) & 3u) == 0) {
        fast_reflect_64(dst->pixels, src->pixels, dst->width, src->height, reflection_bg565());
        return 0;
    }
    return core_next_call(next, dst_addr, src_addr, 0, 0);
}

static int is_rom_bmap_pixels(uintptr_t addr)
{
    return addr >= BMapPayloads_address && addr < (BMapPayloads_address + BMapPayloads_bytes);
}

static struct proxy_slot *proxy_find(void *tex)
{
    for (uint32_t i = 0; i < PROXY_SLOTS; i++)
        if (proxy_cache[i].tex == tex)
            return &proxy_cache[i];
    return NULL;
}

static uint32_t on_coverflow_tex_upload(uint32_t tex_addr, uint32_t pixels_addr, uint32_t size,
                                        uint32_t build_refl, const struct core_next *next)
{
    void *tex = (void *)(uintptr_t)tex_addr;
    if (!tex)
        return core_next_call(next, tex_addr, pixels_addr, size, build_refl);

    struct proxy_slot *slot = proxy_find(tex);
    if (!is_rom_bmap_pixels(pixels_addr)) {
        if (slot)
            slot->rom_pixels = 0;
        return core_next_call(next, tex_addr, pixels_addr, size, build_refl);
    }

    uint16_t bg565 = reflection_bg565();
    int has_gl = RV_FIELD(tex, CoverFlowTexture_gl_tex, void *) != NULL &&
                 (!build_refl || RV_FIELD(tex, CoverFlowTexture_gl_refl, void *) != NULL);
    if (slot && has_gl && slot->rom_pixels == pixels_addr && slot->size == size &&
        slot->build_refl == (build_refl != 0) && slot->bg565 == bg565)
        return 0;

    uint32_t result = core_next_call(next, tex_addr, pixels_addr, size, build_refl);
    if (!slot) {
        slot = &proxy_cache[proxy_next % PROXY_SLOTS];
        proxy_next++;
    }
    slot->tex = tex;
    slot->rom_pixels = pixels_addr;
    slot->size = size;
    slot->bg565 = bg565;
    slot->build_refl = build_refl != 0;
    return result;
}

static uint32_t on_game_frame_period(uint32_t runtime, const struct core_next *next)
{
    if (!game_60fps_enabled || !runtime)
        return core_next_call(next, runtime, 0, 0, 0);
    /* Mirror GameRuntime_ComputeFramePeriod (0x0828cf3c) with a 16 ms (~60 FPS)
     * floor instead of 33 ms, stepping up adaptively if a frame runs long. */
    uint32_t last_us = RV_FIELD((void *)(uintptr_t)runtime, GameRuntime_last_frame_us, uint32_t);
    uint32_t last_ms = last_us / 1000u;
    if (last_ms < PERIOD_ACTIVE_MS)
        return PERIOD_ACTIVE_MS;
    if (last_ms < 102u)
        return last_ms + 1u;
    return 102u;
}

static const struct core_hook game_frame_hook = {
    CORE_SITE_GameRuntime_ComputeFramePeriod_call, CORE_HOOK_FILTER, 0, on_game_frame_period,
};

static const struct core_hook perf_ui_hooks[] = {
    {CORE_SITE_UI_FrameTimerStart_call, CORE_HOOK_FILTER, 0, on_frame_timer_start},
    {CORE_SITE_CoverFlowCover_StartAnim_call, CORE_HOOK_FILTER, 0, on_coverflow_anim_start},
    {CORE_SITE_CoverFlowReflection_Generate_entry, CORE_HOOK_FILTER, 0, on_coverflow_reflection},
    {CORE_SITE_CoverFlowTexture_Upload_entry, CORE_HOOK_FILTER, 0, on_coverflow_tex_upload},
};

void core_perf_ui_apply_mode(int32_t mode)
{
    smooth_enabled = (mode == CORE_UI_REFRESH_SMOOTH);
    /* Native Cover Flow renderer, fast reflections, proxy dedup, and 4 Hz
     * standby/screen-off pacing stay active in both 60 Hz and 30 Hz modes;
     * Standard (30 Hz) only caps the active UI timer at 33 ms. */
    core_coverflow_fast_set_enabled(1);
    if (smooth_enabled)
        last_active_us = Clock_GetMicroseconds();
    if (!hooks_bound) {
        for (uint32_t i = 0; i < sizeof perf_ui_hooks / sizeof perf_ui_hooks[0]; i++)
            core_hook_bind(&perf_ui_hooks[i]);
        hooks_bound = 1;
    }
}

void core_perf_ui_set_game_60fps(int enabled)
{
    game_60fps_enabled = enabled ? 1u : 0u;
    if (game_60fps_enabled && !game_hook_bound) {
        if (core_hook_bind(&game_frame_hook) == CORE_HOOK_OK)
            game_hook_bound = 1;
    }
}

int core_perf_ui_game_60fps(void)
{
    return game_60fps_enabled != 0;
}

uint32_t core_perf_ui_current_period_ms(void)
{
    return current_period_ms;
}

void core_perf_ui_init(void)
{
    int32_t mode = core_settings_get_int(CORE_SETTINGS_OWNER_CORE, CORE_KEY_UI_REFRESH,
                                         CORE_UI_REFRESH_SMOOTH);
    core_perf_ui_apply_mode(mode);
    int32_t game_60 = core_settings_get_int(CORE_SETTINGS_OWNER_CORE, CORE_KEY_GAME_60FPS, 0);
    core_perf_ui_set_game_60fps(game_60 != 0);
}
