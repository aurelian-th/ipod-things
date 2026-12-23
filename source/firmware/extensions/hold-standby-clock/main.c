/* SPDX-License-Identifier: GPL-3.0-only */

#include <stddef.h>
#include <stdint.h>

#include "aod.h"
#include "osos-2.0.5.h"
#include "rv_api.h"
#include "rv_canvas.h"
#include "rv_media.h"
#include "rv_menus.h"
#include "rv_sites.h"
#include "rv_ui.h"

#ifndef __arm__
#undef RV_ARM
#define RV_ARM
#endif

/* RetailOS 2.0.5 PowerController FSM wake/user-activity event (0x16).
 * Transitions all active/standby states (0, 1, 2, 3, 4) back to awake,
 * popping standby_controller and restoring the display and backlight. */
#define POWER_EVENT_USER_ACTIVITY 22U

enum {
    KEY_STYLE = 1,
    KEY_24H = 2,
    KEY_SHOW_TRACK = 3,
    KEY_SHOW_ART = 4,
    KEY_SHOW_STATUS = 5,
    KEY_DISABLE_AUTOLOCK = 6,
    KEY_HOLD_STANDBY = 7,
    KEY_INVERT_AOD = 8,
    KEY_AUTO_NP = 9,
};

struct aod_runtime {
    struct aod_view_state view;
    void *last_record;
    uint32_t last_gen;
    uint32_t bat_ticks;
    uint8_t bat_valid;
    uint8_t art_loaded_dim;
    void *art_bmap;
};

static const struct rv_api *api;
static rv_extension_handle self;
static uint8_t hold_locked;

static uint8_t setting_style = AOD_STYLE_STOCK;
static uint8_t setting_hold_standby = 1u;
static uint8_t setting_invert_aod;
static uint8_t setting_24h;
static uint8_t setting_show_track = 1u;
static uint8_t setting_show_art = 1u;
static uint8_t setting_show_status = 1u;
static uint8_t setting_auto_lock = 1u;
static uint8_t setting_auto_np;

static struct aod_runtime *aod_rt;
static struct rv_timer *aod_timer;
static struct rv_timer *hold_watchdog;
static void *aod_controller;

/* Watchdog period while Hold is locked (ms); fast enough to catch RetailOS's
 * 5s idle Now Playing push immediately while costing only a few pointer checks. */
#define HOLD_WATCHDOG_MS 200u

static const char *const style_labels[AOD_STYLE_COUNT] = {
    "Stock",
    "Always-On",
    "Never",
};

static uint64_t read_u64_le(const void *base, size_t off) {
    const uint8_t *p = (const uint8_t *)base + off;
    uint64_t v = 0u;
    for (size_t i = 0u; i < 8u; i++)
        v |= (uint64_t)p[i] << (i * 8u);
    return v;
}

RV_ARM static uint32_t layout_id(const char *label) {
    uint32_t name[CppString_bytes / 4];
    CppString_Init(name, label);
    uint32_t id = ResourceName_GetId(name);
    CppString_Destroy(name);
    return id;
}

static uint32_t default_layout_for_overlay(uint32_t layout) {
    static uint32_t rating, scrub, shuffle;
    switch (layout) {
    case RES_NowPlaying_Screen_Volume:
        return RES_NowPlaying_Screen_Progress;
    case RES_NowPlaying_Screen_Video_Volume:
        return RES_NowPlaying_Screen_Video_Default;
    case RES_NowPlaying_Screen_Video_TVOut_Volume:
        return RES_NowPlaying_Screen_Video_TVOut_Default;
    case RES_NowPlaying_Screen_Progress:
        return 0;
    default:
        if (!layout)
            return 0;
        if (!rating)
            rating = layout_id("NowPlaying_Screen_Rating");
        if (!scrub)
            scrub = layout_id("NowPlaying_Screen_Scrub");
        if (!shuffle)
            shuffle = layout_id("NowPlaying_Screen_Shuffle");
        return (layout == rating || layout == scrub || layout == shuffle)
                   ? RES_NowPlaying_Screen_Progress
                   : 0;
    }
}

RV_ARM static int disk_mode_active(void) {
    return App && (RV_FIELD(App, App_disk_mode_requested, uint8_t) ||
                   RV_FIELD(App, App_in_disk_mode, uint8_t));
}

/* Clear Transition_Crossfade left behind when NowPlaying base transitions to or
 * from an overlay layout while buried under another screen. */
RV_ARM static void clear_volume_crossfade(void) {
    void *manager = UI_GetLayoutManager();
    if (manager &&
        RV_FIELD(manager, LayoutManager_saved_transition, uint16_t) == Transition_Crossfade) {
        RV_FIELD(manager, LayoutManager_saved_transition, uint16_t) = 0;
    }
}

/* NowPlayingController only processes GotoDefaultLayout while it is the top
 * screen on Navigator; reset temporary volume, seek and rating controls
 * before NowPlaying is buried by NowPlaying_Idle_Screen or restored on unlock. */
RV_ARM static void reset_now_playing_overlay(void *ctrl) {
    if (!ctrl ||
        RV_FIELD(ctrl, 0, const void *) != (const void *)NowPlayingController_vtable) {
        return;
    }
    uint32_t fallback =
        default_layout_for_overlay(RV_FIELD(ctrl, NowPlayingController_layout, uint32_t));
    if (!fallback)
        return;
    RV_FIELD(ctrl, NowPlayingController_layout, uint32_t) = fallback;
    void *timer = RV_FIELD(ctrl, NowPlayingController_volume_timer, void *);
    if (timer)
        Timer_Stop(timer);
    clear_volume_crossfade();
}

RV_ARM static void *arm_power_get(void) { return PowerController_Get(); }

RV_ARM static void *arm_navigator_get(void) { return Navigator_Get(); }

RV_ARM static void *arm_navigator_top(void *navigator) {
    return navigator ? RV_FIELD(navigator, Navigator_top_controller, void *) : NULL;
}

RV_ARM static void arm_wake_and_pop(void *controller, void *standby) {
    reset_now_playing_overlay(RV_FIELD(standby, ScreenController_below, void *));
    clear_volume_crossfade();
    PowerController_PostEvent(controller, POWER_EVENT_USER_ACTIVITY);
    if (RV_FIELD(controller, PowerController_standby_controller, void *)) {
        RV_FIELD(controller, PowerController_standby_controller, void *) = NULL;
        Navigator_PopTop(0);
    }
}

RV_ARM static void *arm_push_stock_standby(void *navigator) {
    /* Full-screen canvas layouts must leave instantaneously even on cores whose
     * template TMLT still carries FullScreenImage_Template leave style 14. */
    void *manager = UI_GetLayoutManager();
    uint32_t transition =
        (manager && RV_FIELD(manager, LayoutManager_kind, uint8_t) == LayoutKind_FullScreen)
            ? Transition_Instant
            : Transition_Standard;

    void *registry = UI_GetControllerRegistry();
    void *screen =
        registry ? UI_CreateScreenController(registry, RES_NowPlaying_Idle_Screen,
                                             RES_NowPlaying_Idle_Layout, transition)
                 : NULL;
    if (screen)
        Navigator_Push(navigator, screen, 0);
    return screen;
}

RV_ARM static void arm_read_rtc(struct aod_view_state *st) {
    _Alignas(4) uint8_t dt[DateTime_bytes];
    for (size_t i = 0u; i < sizeof dt; i++)
        dt[i] = 0u;
    RTC_ReadDateTime((struct DateTime *)dt);
    st->second = RV_FIELD(dt, DateTime_second, uint8_t);
    st->minute = RV_FIELD(dt, DateTime_minute, uint8_t);
    st->hour = RV_FIELD(dt, DateTime_hour, uint8_t);
    st->day = RV_FIELD(dt, DateTime_day, uint8_t);
    st->month = RV_FIELD(dt, DateTime_month, uint8_t);
    st->year = RV_FIELD(dt, DateTime_year, uint16_t);
}

RV_ARM static void arm_read_battery(struct aod_view_state *st) {
    uint32_t raw = 0u;
    int chg = Battery_GetChargingState();
    st->charging = (chg > 0) ? 1u : 0u;
    if (Battery_ReadRawAdc(&raw) == 0 && raw <= 1023u)
        st->battery_pct = aod_battery_percent(raw, chg, Battery_AdcTable);
}

RV_ARM static void arm_copy_item_text(const struct MediaItem *item, uint32_t slot, char *dst,
                                      uint32_t cap) {
    dst[0] = '\0';
    _Alignas(4) uint8_t ns_raw[NativeString_bytes];
    struct NativeString *ns = (struct NativeString *)ns_raw;
    const char *s = rv_item_text(item, slot, ns);
    if (s)
        aod_copy_utf8(dst, cap, s);
    NativeString_Destroy(ns);
}

RV_ARM static void *arm_load_art_bmap(uint64_t track_pid, int dim_aod) {
    if (!track_pid || disk_mode_active() || !api || !api->alloc || !api->free)
        return NULL;

    static const int16_t fmts[] = {
        (int16_t)ArtworkFormatId_1061, /* 55x55 exact match */
        (int16_t)ArtworkFormatId_1055, /* 128x128 Classic cover */
        (int16_t)ArtworkFormatId_1068, /* 128x128 alt */
        (int16_t)ArtworkFormatId_1050, /* 56x56 */
        (int16_t)ArtworkFormatId_1017, /* 56x56 */
        (int16_t)ArtworkFormatId_1060, /* 320x320 */
    };

    int32_t artlib = GameMetadata_ArtworkLibraryCreate();
    if (artlib < 0)
        return NULL;

    void *bmap = NULL;
    int32_t img = GameMetadata_ArtworkLibraryGetTrackImage(artlib, track_pid);
    if (img >= 0) {
        if (GameMetadata_ImageIsValid(img)) {
            for (size_t i = 0u; i < RV_COUNT(fmts); i++) {
                if (GameMetadata_ImageCountThumbs(img, fmts[i]) <= 0)
                    continue;
                int32_t thumb = GameMetadata_ImageGetThumbAt(img, fmts[i], 1, 0u);
                if (thumb < 0)
                    continue;
                const void *hdr = GameMetadata_ImageDataGetLoadedHeader(thumb);
                if (hdr != NULL) {
                    _Alignas(4) uint8_t fmt_raw[GameImageFormat_bytes];
                    for (size_t k = 0u; k < sizeof fmt_raw; k++)
                        fmt_raw[k] = 0u;
                    GameMetadata_ImageDataGetFormat((struct GameImageFormat *)fmt_raw, thumb);
                    uint32_t h = RV_FIELD(fmt_raw, GameImageFormat_height, uint32_t);
                    uint32_t w = RV_FIELD(fmt_raw, GameImageFormat_width, uint32_t);
                    uint32_t row_bytes = RV_FIELD(fmt_raw, GameImageFormat_row_bytes, uint32_t);
                    uint8_t pix_fmt = RV_FIELD(fmt_raw, GameImageFormat_pixel_format, uint8_t);
                    uint32_t byte_count = GameMetadata_ImageDataGetByteCount(thumb);
                    const uint16_t *px =
                        (const uint16_t *)GameMetadata_ImageDataGetPixels(thumb);
                    if (px && w > 0u && h > 0u && w <= 320u && h <= 320u &&
                        row_bytes >= w * 2u && (row_bytes & 1u) == 0u &&
                        byte_count >= h * row_bytes && pix_fmt <= 1u &&
                        *(const uint16_t *)hdr == BMapFormat_RGB565) {
                        bmap = api->alloc(self, RV_CANVAS_BMAP_BYTES(AOD_ART_SIZE, AOD_ART_SIZE));
                        if (bmap) {
                            uint16_t *dst_px = rv_canvas_bmap(bmap, AOD_ART_SIZE, AOD_ART_SIZE);
                            int dst_pitch = RV_CANVAS_BMAP_PITCH(AOD_ART_SIZE);
                            aod_rgb565_to_bw_bmap(dst_px, AOD_ART_SIZE, AOD_ART_SIZE, dst_pitch,
                                                  px, (int)w, (int)h, (int)row_bytes, dim_aod);
                        }
                    }
                }
                GameMetadata_ImageDataDestroy(thumb);
                if (bmap)
                    break;
            }
        }
        GameMetadata_ImageDestroy(img);
    }
    GameMetadata_ArtworkLibraryDestroy(artlib);
    return bmap;
}

static void free_aod_art(struct aod_runtime *rt) {
    if (rt && rt->art_bmap) {
        if (api && api->free)
            api->free(self, rt->art_bmap);
        rt->art_bmap = NULL;
    }
}

/* Poll current track state under MediaPlayer mutex; release lock before disk artwork I/O. */
RV_ARM static int arm_poll_media(struct aod_runtime *rt, int force_art) {
    struct aod_view_state *st = &rt->view;
    int dirty = 0;

    if (!MediaPlayer_Instance) {
        if (st->has_track || rt->last_record) {
            st->has_track = 0u;
            st->is_playing = 0u;
            st->is_paused = 0u;
            st->title[0] = '\0';
            st->artist[0] = '\0';
            rt->last_record = NULL;
            rt->last_gen = 0u;
            free_aod_art(rt);
            dirty = 1;
        }
        return dirty;
    }

    uint8_t playing = GameAudio_IsPlaying() ? 1u : 0u;
    uint8_t paused = (!playing && GameAudio_IsPaused()) ? 1u : 0u;
    if (st->is_playing != playing || st->is_paused != paused) {
        st->is_playing = playing;
        st->is_paused = paused;
        dirty = 1;
    }

    void *player = rv_player_lock();
    if (!player)
        return dirty;

    uint32_t pos_ms = MediaPlayer_GetPosition(player);
    _Alignas(4) uint8_t item_raw[MediaItem_bytes];
    struct MediaItem *item = (struct MediaItem *)item_raw;
    rv_player_current(player, item);
    int valid = rv_item_valid(item);
    uint64_t track_pid = 0u;
    int track_changed = 0;
    int need_art = 0;

    int dim_aod = st->style == AOD_STYLE_ALWAYS_ON && !st->invert_aod;

    if (valid) {
        void *rec = RV_FIELD(item, MediaItem_record, void *);
        uint32_t gen = RV_FIELD(item, MediaItem_generation, uint32_t);
        if (!st->has_track || rec != rt->last_record || gen != rt->last_gen) {
            track_changed = 1;
            rt->last_record = rec;
            rt->last_gen = gen;
            st->has_track = 1u;
            st->duration_ms = rv_item_value(item, MediaItem_duration_method);
            arm_copy_item_text(item, MediaItem_title_method, st->title, sizeof st->title);
            arm_copy_item_text(item, MediaItem_artist_method, st->artist, sizeof st->artist);
            if (!st->artist[0]) {
                arm_copy_item_text(item, MediaItem_display_artist_method, st->artist,
                                   sizeof st->artist);
            }
            dirty = 1;
        }
        need_art = st->show_art &&
                   (track_changed || force_art ||
                    (rt->art_bmap && rt->art_loaded_dim != (uint8_t)dim_aod));
        if (need_art && rec)
            track_pid = read_u64_le(rec, MediaRecord_persistent_id);
        if ((pos_ms / 1000u) != (st->elapsed_ms / 1000u) && (playing || track_changed)) {
            dirty = 1;
        }
        st->elapsed_ms = pos_ms;
    } else if (st->has_track) {
        st->has_track = 0u;
        st->elapsed_ms = 0u;
        st->duration_ms = 0u;
        st->title[0] = '\0';
        st->artist[0] = '\0';
        rt->last_record = NULL;
        rt->last_gen = 0u;
        free_aod_art(rt);
        dirty = 1;
    }

    MediaItem_Destroy(item);
    rv_player_unlock(player);

    if (need_art) {
        free_aod_art(rt);
        if (track_pid) {
            rt->art_bmap = arm_load_art_bmap(track_pid, dim_aod);
            rt->art_loaded_dim = (uint8_t)dim_aod;
        }
        dirty = 1;
    } else if (!st->show_art && rt->art_bmap) {
        free_aod_art(rt);
        dirty = 1;
    }
    return dirty;
}

static void stop_aod_timer(void) {
    if (aod_timer && api && api->timer_stop)
        api->timer_stop(self, aod_timer);
    aod_timer = NULL;
}

static int should_hold_standby_active(void) {
    return hold_locked && setting_hold_standby && setting_style != AOD_STYLE_NEVER;
}

static void stop_hold_watchdog(void) {
    if (hold_watchdog && api && api->timer_stop)
        api->timer_stop(self, hold_watchdog);
    hold_watchdog = NULL;
}

static void on_hold_watchdog(void *arg);

static void start_hold_watchdog(void) {
    if (!should_hold_standby_active() || hold_watchdog || !api || !api->timer_start)
        return;
    hold_watchdog = api->timer_start(self, HOLD_WATCHDOG_MS, 1, on_hold_watchdog, NULL);
}

static int can_push_hold_standby(void *controller) {
    return should_hold_standby_active() && controller && !disk_mode_active() &&
           !RV_FIELD(controller, PowerController_sleeping, uint8_t) &&
           !RV_FIELD(controller, PowerController_game_running, uint8_t) &&
           !RV_FIELD(controller, PowerController_standby_controller, void *);
}

static int push_hold_standby(void *controller) {
    if (!can_push_hold_standby(controller))
        return 0;

    void *navigator = arm_navigator_get();
    if (!navigator)
        return 0;
    void *top = arm_navigator_top(navigator);
    if (!top && (hold_watchdog || setting_style != AOD_STYLE_STOCK))
        return 0;
    if (aod_controller && top == aod_controller) {
        RV_FIELD(controller, PowerController_standby_controller, void *) = top;
        return 1;
    }
    reset_now_playing_overlay(top);

    if (setting_style != AOD_STYLE_STOCK && api && api->ui_push) {
        if (api->ui_push(self, "aod-lock", NULL) == RV_OK) {
            void *new_top = arm_navigator_top(navigator);
            if (new_top) {
                aod_controller = new_top;
                RV_FIELD(controller, PowerController_standby_controller, void *) = new_top;
                return 1;
            }
        }
        return 0;
    }

    void *screen = arm_push_stock_standby(navigator);
    if (screen) {
        RV_FIELD(controller, PowerController_standby_controller, void *) = screen;
        return 1;
    }
    return 0;
}

/* Restore a dismissed standby screen after an async hardware wake (such as
 * headphone insertion or inline remote transport) while Hold remains locked. */
static void on_hold_watchdog(void *arg) {
    (void)arg;
    if (!should_hold_standby_active()) {
        stop_hold_watchdog();
        return;
    }
    if (disk_mode_active()) {
        stop_aod_timer();
        void *ctrl = arm_power_get();
        if (ctrl && aod_controller &&
            RV_FIELD(ctrl, PowerController_standby_controller, void *) == aod_controller) {
            RV_FIELD(ctrl, PowerController_standby_controller, void *) = NULL;
        }
        void *nav = arm_navigator_get();
        if (aod_controller && nav && arm_navigator_top(nav) == aod_controller && api && api->ui_pop)
            api->ui_pop(self);
        return;
    }
    void *controller = arm_power_get();
    if (!controller || RV_FIELD(controller, PowerController_sleeping, uint8_t) ||
        RV_FIELD(controller, PowerController_game_running, uint8_t)) {
        return;
    }
    void *standby = RV_FIELD(controller, PowerController_standby_controller, void *);
    if (standby) {
        /* While Hold is locked, the wheel cannot push new menus. If RetailOS's
         * 5-second idle timer pushed Now Playing (any vtable) on top of standby,
         * pop every screen above standby so the clock stays visible and unlock
         * returns cleanly to the screen that was open before Hold was engaged. */
        void *navigator = arm_navigator_get();
        void *top = arm_navigator_top(navigator);
        if (top && top != standby) {
            void *cur = top;
            int found = 0;
            for (int depth = 0; depth < 4 && cur; depth++) {
                if (cur == standby) {
                    found = 1;
                    break;
                }
                cur = RV_FIELD(cur, ScreenController_below, void *);
            }
            if (found) {
                for (int pops = 0; pops < 4; pops++) {
                    void *t = arm_navigator_top(navigator);
                    if (!t || t == standby)
                        break;
                    Navigator_PopTop(0);
                }
            }
        }
        return;
    }
    push_hold_standby(controller);
}

static void cleanup_aod_runtime(void) {
    stop_aod_timer();
    if (aod_rt) {
        free_aod_art(aod_rt);
        if (api && api->free)
            api->free(self, aod_rt);
        aod_rt = NULL;
    }
    aod_controller = NULL;
}

static int refresh_aod_snapshot(struct aod_runtime *rt, int force_all) {
    if (!rt)
        return 0;

    int dirty = force_all ? 1 : 0;
    struct aod_view_state *st = &rt->view;
    uint8_t prev_hour = st->hour;
    uint8_t prev_min = st->minute;
    uint8_t prev_day = st->day;
    uint8_t prev_pct = st->battery_pct;
    uint8_t prev_chg = st->charging;

    st->style = setting_style;
    st->invert_aod = setting_invert_aod;
    st->is_24h = setting_24h;
    st->show_track = setting_show_track;
    st->show_art = setting_show_art;
    st->show_status = setting_show_status;
    st->hold_locked = hold_locked;

    arm_read_rtc(st);
    if (st->hour != prev_hour || st->minute != prev_min || st->day != prev_day)
        dirty = 1;

    if (st->show_status) {
        if (!rt->bat_valid || (rt->bat_ticks % 5u) == 0u) {
            arm_read_battery(st);
            rt->bat_valid = 1u;
            if (st->battery_pct != prev_pct || st->charging != prev_chg)
                dirty = 1;
        }
        rt->bat_ticks++;
    }

    if (st->show_track) {
        if (arm_poll_media(rt, force_all))
            dirty = 1;
    } else if (rt->art_bmap || st->has_track) {
        st->has_track = 0u;
        rt->last_record = NULL;
        rt->last_gen = 0u;
        free_aod_art(rt);
        dirty = 1;
    }
    return dirty;
}

static void on_aod_tick(void *arg) {
    (void)arg;
    if (disk_mode_active()) {
        stop_hold_watchdog();
        stop_aod_timer();
        if (aod_controller && api && api->ui_pop)
            api->ui_pop(self);
        return;
    }
    if (!aod_rt) {
        stop_aod_timer();
        return;
    }
    void *nav = arm_navigator_get();
    if (aod_controller && nav && arm_navigator_top(nav) != aod_controller)
        return;
    if (refresh_aod_snapshot(aod_rt, 0) && api && api->ui_invalidate)
        api->ui_invalidate(self);
}

static void aod_draw(const struct rv_context *ctx, const struct rv_gfx *gfx, int width,
                     int height) {
    (void)ctx;
    if (!aod_rt) {
        struct rv_rect full = {0, 0, (int16_t)width, (int16_t)height};
        gfx->fill(&full, RV_RGB(0, 0, 0));
        return;
    }
    aod_draw_screen(gfx, width, height, &aod_rt->view, aod_rt->art_bmap);
}

static int aod_input(const struct rv_context *ctx, const struct rv_input *in) {
    (void)ctx;
    if (!in)
        return 1;
    if (in->kind == RV_INPUT_HOLD) {
        if (in->delta == 0 && api && api->ui_pop)
            api->ui_pop(self);
        return 1;
    }
    /* Allow Menu as a safety exit only if Hold is already unlocked. */
    if (!hold_locked && in->kind == RV_INPUT_RELEASE && in->button == RV_BUTTON_MENU)
        return 0;
    return 1;
}

static void aod_opened(const struct rv_context *ctx) {
    cleanup_aod_runtime();
    aod_controller = ctx ? ctx->controller : NULL;
    if (!api || !api->alloc)
        return;
    aod_rt = api->alloc(self, sizeof *aod_rt);
    if (!aod_rt)
        return;
    aod_rt->view.battery_pct = 100u;
    refresh_aod_snapshot(aod_rt, 1);
    if (api->timer_start)
        aod_timer = api->timer_start(self, 1000u, 1, on_aod_tick, NULL);
}

static void aod_closed(const struct rv_context *ctx) {
    void *ctrl = ctx ? ctx->controller : NULL;
    void *pc = arm_power_get();
    if (pc && ctrl && RV_FIELD(pc, PowerController_standby_controller, void *) == ctrl)
        RV_FIELD(pc, PowerController_standby_controller, void *) = NULL;
    cleanup_aod_runtime();
}

static void sync_settings(void) {
    if (!api || !api->setting_int)
        return;
    int32_t style = api->setting_int(self, KEY_STYLE);
    if (style < AOD_STYLE_STOCK || style >= AOD_STYLE_COUNT)
        style = AOD_STYLE_STOCK;
    setting_style = (uint8_t)style;
    setting_hold_standby = api->setting_int(self, KEY_HOLD_STANDBY) ? 1u : 0u;
    setting_invert_aod = api->setting_int(self, KEY_INVERT_AOD) ? 1u : 0u;
    setting_24h = api->setting_int(self, KEY_24H) ? 1u : 0u;
    setting_show_track = api->setting_int(self, KEY_SHOW_TRACK) ? 1u : 0u;
    setting_show_art = api->setting_int(self, KEY_SHOW_ART) ? 1u : 0u;
    setting_show_status = api->setting_int(self, KEY_SHOW_STATUS) ? 1u : 0u;
    setting_auto_lock = api->setting_int(self, KEY_DISABLE_AUTOLOCK) ? 1u : 0u;
    setting_auto_np = api->setting_int(self, KEY_AUTO_NP) ? 1u : 0u;
}

static void on_setting_changed(uint16_t key) {
    sync_settings();
    if (!should_hold_standby_active())
        stop_hold_watchdog();
    if (aod_rt && (key == KEY_STYLE || key == KEY_INVERT_AOD || key == KEY_24H ||
                   key == KEY_SHOW_TRACK || key == KEY_SHOW_ART || key == KEY_SHOW_STATUS ||
                   key == RV_SETTING_KEY_ALL)) {
        refresh_aod_snapshot(aod_rt, 1);
        if (api && api->ui_invalidate)
            api->ui_invalidate(self);
    }
    if (api && RV_HAS(api, ui_refresh) && api->ui_refresh)
        api->ui_refresh(self, "standby-clock");
    if (api && RV_HAS(api, pane_refresh) && api->pane_refresh)
        api->pane_refresh(self);
}

static void on_unload(void) {
    hold_locked = 0;
    stop_hold_watchdog();
    void *pc = arm_power_get();
    if (pc && aod_controller &&
        RV_FIELD(pc, PowerController_standby_controller, void *) == aod_controller) {
        RV_FIELD(pc, PowerController_standby_controller, void *) = NULL;
    }
    cleanup_aod_runtime();
}

static uint32_t on_now_playing_volume_changed(uintptr_t controller, uintptr_t event,
                                              const void *next) {
    void *navigator = arm_navigator_get();
    if (navigator && arm_navigator_top(navigator) != (void *)controller) {
        /* Hardware volume already changed before model event 0x7f29; ignore the
         * UI layout switch while Now Playing is buried under the standby clock
         * or another screen so saved_transition and GotoVolumeLayout do not leak. */
        return 1;
    }
    return api->hook_next(next, controller, event, 0, 0, 0, 0);
}

static uint32_t on_hold_change(uintptr_t system, uint32_t locked, const void *next) {
    hold_locked = locked ? 1 : 0;
    uint32_t result = api->hook_next(next, system, locked, 0, 0, 0, 0);
    void *controller = arm_power_get();

    if (!locked) {
        /* Apple's Hold unlock posts event 17, which PowerController ignores in
         * playing states 2 (BL on) and 3 (BL off). Wake via event 22 so the
         * standby clock closes and the display/backlight return cleanly. */
        stop_hold_watchdog();
        stop_aod_timer();
        void *standby =
            controller ? RV_FIELD(controller, PowerController_standby_controller, void *) : NULL;
        if (standby)
            arm_wake_and_pop(controller, standby);
        return result;
    }

    if (!should_hold_standby_active() || disk_mode_active() || !controller ||
        RV_FIELD(controller, PowerController_sleeping, uint8_t) ||
        RV_FIELD(controller, PowerController_game_running, uint8_t)) {
        return result;
    }

    if (RV_FIELD(controller, PowerController_standby_controller, void *) ||
        push_hold_standby(controller)) {
        start_hold_watchdog();
    }
    return result;
}

static uint32_t on_power_filter_event(uintptr_t controller, uintptr_t event, const void *next) {
    void *ctrl = (void *)controller;
    if (hold_locked && setting_hold_standby && setting_style != AOD_STYLE_NEVER &&
        ctrl && event && !disk_mode_active() &&
        !RV_FIELD(ctrl, PowerController_sleeping, uint8_t) &&
        RV_FIELD(ctrl, PowerController_standby_controller, void *)) {
        uint32_t kind = RV_FIELD(event, InputEvent_kind, uint32_t);
        if (kind == InputEvent_ButtonDown || kind == InputEvent_ButtonPressAndHold ||
            kind == InputEvent_ButtonLongPressAndHold ||
            kind == InputEvent_ButtonDoubleClick ||
            kind == InputEvent_ButtonDoubleClickAndHold ||
            kind == InputEvent_ButtonTripleClick || kind == InputEvent_ButtonUp) {
            uint32_t key = (RV_FIELD(event, InputEvent_key, uint32_t) >> 16) & 0xffu;
            /* The power filter queues a wake asynchronously. Return unconsumed so
             * transport dispatch continues without queuing a pop of either clock. */
            if (key == UIKey_MikeyCenter || key == UIKey_MikeyVolumeDown ||
                key == UIKey_MikeyVolumeUp || key == UIKey_MikeyAll ||
                (key >= UIKey_RemotePlayPause && key <= UIKey_RemoteVolumeUp) ||
                (key >= UIKey_AudioPlayPause && key <= UIKey_AudioPrevious) ||
                key == UIKey_AudioPlay || key == UIKey_AudioPause ||
                key == UIKey_RemotePlay || key == UIKey_RemotePause)
                return 0;
        }
    }
    return api->hook_next(next, controller, event, 0, 0, 0, 0);
}

static uint32_t on_enter_awake(uintptr_t controller, const void *next) {
    void *ctrl = (void *)controller;
    if (!hold_locked || !ctrl || disk_mode_active())
        return api->hook_next(next, controller, 0, 0, 0, 0, 0);

    void *standby = RV_FIELD(ctrl, PowerController_standby_controller, void *);
    if (!standby)
        return api->hook_next(next, controller, 0, 0, 0, 0, 0);

    /* Apple's awake entry (states 0, 2, 26, 28) pops standby_controller on
     * playback state changes (e.g. inline remote Play/Pause); hide standby
     * across the transition so Now Playing never flashes while Hold is locked. */
    RV_FIELD(ctrl, PowerController_standby_controller, void *) = NULL;
    uint32_t result = api->hook_next(next, controller, 0, 0, 0, 0, 0);
    RV_FIELD(ctrl, PowerController_standby_controller, void *) = standby;
    return result;
}

static uint32_t on_enter_backlight_off(uintptr_t controller, const void *next) {
    void *ctrl = (void *)controller;
    if (!hold_locked || !ctrl || disk_mode_active())
        return api->hook_next(next, controller, 0, 0, 0, 0, 0);

    void *standby = RV_FIELD(ctrl, PowerController_standby_controller, void *);
    if (!standby)
        return api->hook_next(next, controller, 0, 0, 0, 0, 0);

    /* Apple's state 1 entry pops standby_controller when leaving playback
     * standby; hide it across the transition so the standby clock stays up after
     * backlight off. */
    RV_FIELD(ctrl, PowerController_standby_controller, void *) = NULL;
    uint32_t result = api->hook_next(next, controller, 0, 0, 0, 0, 0);
    RV_FIELD(ctrl, PowerController_standby_controller, void *) = standby;
    return result;
}

static uint32_t on_enter_standby_clock(uintptr_t controller, const void *next) {
    void *ctrl = (void *)controller;
    if (disk_mode_active())
        return api->hook_next(next, controller, 0, 0, 0, 0, 0);
    if (setting_style == AOD_STYLE_NEVER) {
        /* Preserve the normal backlight timeout and release its CPU floor. */
        if (ctrl)
            PowerController_EnterBacklightOff(ctrl);
        return 0;
    }
    if (ctrl && RV_FIELD(ctrl, PowerController_standby_controller, void *)) {
        /* Standby is already up (e.g. from Hold); still turn off backlight and
         * release the CPU floor cleanly without popping standby. */
        PowerController_EnterBacklightOff(ctrl);
        return 0;
    }
    if (!hold_locked && !setting_auto_lock)
        return 0;
    if (setting_style == AOD_STYLE_ALWAYS_ON && ctrl && !disk_mode_active() &&
        !RV_FIELD(ctrl, PowerController_sleeping, uint8_t) &&
        !RV_FIELD(ctrl, PowerController_game_running, uint8_t) && api && api->ui_push) {
        void *navigator = arm_navigator_get();
        if (navigator) {
            reset_now_playing_overlay(arm_navigator_top(navigator));
            if (api->ui_push(self, "aod-lock", NULL) == RV_OK) {
                void *top = arm_navigator_top(navigator);
                if (top) {
                    aod_controller = top;
                    RV_FIELD(ctrl, PowerController_standby_controller, void *) = top;
                }
            }
            return 0;
        }
    }
    return api->hook_next(next, controller, 0, 0, 0, 0, 0);
}

static uint32_t on_disk_mode_exit(const void *next) {
    stop_hold_watchdog();
    void *controller = arm_power_get();
    if (controller)
        RV_FIELD(controller, PowerController_standby_controller, void *) = NULL;
    cleanup_aod_runtime();
    return api->hook_next(next, 0, 0, 0, 0, 0, 0);
}

static const char *standby_menu_caption(const struct rv_context *ctx) {
    (void)ctx;
    return style_labels[setting_style < AOD_STYLE_COUNT ? setting_style : AOD_STYLE_STOCK];
}

static const struct rv_setting settings[] = {
    RV_SETTING_CHOICE(KEY_STYLE, "Lock Style", AOD_STYLE_STOCK, style_labels),
    RV_SETTING_BOOL(KEY_HOLD_STANDBY, "Hold Standby", 1),
    RV_SETTING_BOOL(KEY_INVERT_AOD, "Invert AOD", 0),
    RV_SETTING_BOOL(KEY_24H, "24-Hour Clock", 0),
    RV_SETTING_BOOL(KEY_SHOW_TRACK, "Now Playing", 1),
    RV_SETTING_BOOL(KEY_SHOW_ART, "B&W Album Art", 1),
    RV_SETTING_BOOL(KEY_SHOW_STATUS, "Battery & Date", 1),
    RV_SETTING_BOOL(KEY_DISABLE_AUTOLOCK, "Auto-Lock", 1),
    RV_SETTING_BOOL(KEY_AUTO_NP, "Auto-Open Now Playing", 0),
};

static const struct rv_row standby_rows[] = {
    RV_ROW_SETTING("Lock Style", KEY_STYLE),
    RV_ROW_SETTING("Hold Standby", KEY_HOLD_STANDBY),
    RV_ROW_SETTING("Invert AOD", KEY_INVERT_AOD),
    RV_ROW_SETTING("24-Hour Clock", KEY_24H),
    RV_ROW_SETTING("Now Playing", KEY_SHOW_TRACK),
    RV_ROW_SETTING("B&W Album Art", KEY_SHOW_ART),
    RV_ROW_SETTING("Battery & Date", KEY_SHOW_STATUS),
    RV_ROW_SETTING("Auto-Lock", KEY_DISABLE_AUTOLOCK),
    RV_ROW_SETTING("Auto-Open Now Playing", KEY_AUTO_NP),
};

static const struct rv_pane standby_panes[] = {
    {.caption = "Choose Stock, Always-On, or Never for no clock",
     .bitmap = RV_BITMAP("settings-standby")},
    {.caption = "When Hold is on, always show standby",
     .bitmap = RV_BITMAP("settings-standby")},
    {.caption = "Switch between white on black and black on white",
     .bitmap = RV_BITMAP("settings-standby")},
    {.caption = "Show 24-hour time instead of AM/PM",
     .bitmap = RV_BITMAP("settings-standby")},
    {.caption = "Show playing song, artist, and progress",
     .bitmap = RV_BITMAP("settings-standby")},
    {.caption = "Show monochrome album cover while playing",
     .bitmap = RV_BITMAP("settings-standby")},
    {.caption = "Show date, battery level, and Hold badge",
     .bitmap = RV_BITMAP("settings-standby")},
    {.caption = "Show idle standby clock when Hold is off",
     .bitmap = RV_BITMAP("settings-standby")},
    {.caption = "Allow idle jump to Now Playing while Hold is locked",
     .bitmap = RV_BITMAP("settings-standby")},
};

static const struct rv_screen screens[] = {
    RV_SCREEN_LIST_PANES("standby-clock", "Standby Clock", standby_rows, standby_panes),
    RV_SCREEN_CANVAS("aod-lock", "", aod_draw, aod_input, .opened = aod_opened,
                     .closed = aod_closed),
};

static const struct rv_menu_entry entries[] = {
    RV_MENU_ENTRY(RV_MENU_SETTINGS, RV_SETTINGS_BACKLIGHT,
                  RV_ROW_PUSH("Standby Clock", "standby-clock"),
                  .caption_text = standby_menu_caption,
                  .bitmap = RV_BITMAP("settings-standby")),
};

/* The last row is appended before the context menu covers Now Playing.
 * Its overlay timer cannot restore the layout while the menu is on top. */
static uint32_t on_playback_menu(uintptr_t items, uintptr_t label, uintptr_t action,
                                 uintptr_t flags, const void *next) {
    reset_now_playing_overlay(arm_navigator_top(arm_navigator_get()));
    return api->hook_next(next, items, label, action, flags, 0, 0);
}

static const struct rv_hook hooks[] = {
    RV_HOOK_FILTER(RV_SITE_NowPlaying_CancelAppend_call, on_playback_menu),
    RV_HOOK_FILTER(RV_SITE_SystemUI_HandleHoldChange_call, on_hold_change),
    RV_HOOK_FILTER(RV_SITE_PowerController_FilterEvent_entry, on_power_filter_event),
    RV_HOOK_FILTER(RV_SITE_NowPlaying_VolumeChanged_call, on_now_playing_volume_changed),
    RV_HOOK_FILTER(RV_SITE_PowerController_EnterAwake_entry, on_enter_awake),
    RV_HOOK_FILTER(RV_SITE_PowerController_EnterBacklightOff_entry, on_enter_backlight_off),
    RV_HOOK_FILTER(RV_SITE_PowerController_EnterStandbyClock_entry, on_enter_standby_clock),
    RV_HOOK_FILTER(RV_SITE_DiskModeExit_PopToMainScreen_call, on_disk_mode_exit),
};

static const struct rv_descriptor extension = {
    .size = sizeof extension,
    RV_HOOKS(hooks),
    RV_SETTINGS(settings),
    RV_SCREENS(screens),
    RV_ENTRIES(entries),
    .setting_changed = on_setting_changed,
    .unload = on_unload,
};

const struct rv_descriptor *rv_module_entry(const struct rv_api *core,
                                            rv_extension_handle handle) {
    api = core;
    self = handle;
    hold_locked = 0;
    aod_rt = NULL;
    aod_timer = NULL;
    hold_watchdog = NULL;
    aod_controller = NULL;
    setting_style = AOD_STYLE_STOCK;
    setting_hold_standby = 1u;
    setting_invert_aod = 0u;
    setting_24h = 0u;
    setting_show_track = 1u;
    setting_show_art = 1u;
    setting_show_status = 1u;
    setting_auto_lock = 1u;
    setting_auto_np = 0u;
    return &extension;
}
