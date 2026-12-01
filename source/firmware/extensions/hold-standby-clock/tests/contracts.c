/* SPDX-License-Identifier: GPL-3.0-only */
#include "../main.c"
#include <assert.h>
#include <stdio.h>
#include <string.h>

void *const NowPlayingController_vtable[1] = {NULL};

static int marker_system, marker_next, marker_vol_next, marker_bl_next,
    marker_standby_next, marker_disk_exit_next;
static int marker_registry, marker_volume_timer, marker_event;
_Alignas(16) static uint8_t fake_controller[PowerController_game_running + 4];
_Alignas(16) static uint8_t fake_app[App_in_disk_mode + 4];
_Alignas(16) static uint8_t fake_navigator_buf[4 + Navigator_top_controller + 8];
#define fake_navigator (fake_navigator_buf + 4)
_Alignas(16) static uint8_t fake_layout_manager[LayoutManager_saved_transition + 4];
_Alignas(16) static uint8_t fake_standby_buf[4 + ScreenController_below + 8];
#define fake_standby (fake_standby_buf + 4)
_Alignas(16) static uint8_t fake_now_playing[NowPlayingController_layout + 8];
_Alignas(16) static uint8_t fake_other_ctrl[NowPlayingController_layout + 8];
void *App = fake_app;
static void *standby_seen_in_bl_off;
static void *last_stopped_timer;
static int next_calls, vol_next_calls, bl_next_calls, standby_next_calls,
    disk_exit_next_calls;
static int create_calls, push_calls, post_event_calls, pop_top_calls,
    timer_stop_calls;
static int return_null_controller, return_null_registry, return_null_screen,
    return_null_navigator, return_null_layout_manager;
static int post_event_clears_standby = 1;
static uintptr_t last_system;
static uint32_t last_locked, last_screen_id, last_layout_id, last_transition,
    last_push_flags;
static uint32_t last_post_event, last_pop_flags;
static void *last_push_nav, *last_push_ctrl, *last_post_ctrl;

void *PowerController_Get(void) {
  return return_null_controller ? NULL : fake_controller;
}

void PowerController_PostEvent(void *controller, uint32_t event) {
  post_event_calls++;
  last_post_ctrl = controller;
  last_post_event = event;
  if (post_event_clears_standby && controller &&
      event == POWER_EVENT_USER_ACTIVITY) {
    RV_FIELD(controller, PowerController_standby_controller, void *) = NULL;
  }
}

void *UI_GetControllerRegistry(void) {
  return return_null_registry ? NULL : &marker_registry;
}

void *UI_GetLayoutManager(void) {
  return return_null_layout_manager ? NULL : fake_layout_manager;
}

void *UI_CreateScreenController(void *registry, uint32_t screen_id,
                                uint32_t layout_id, uint32_t transition) {
  assert(registry == &marker_registry);
  create_calls++;
  last_screen_id = screen_id;
  last_layout_id = layout_id;
  last_transition = transition;
  return return_null_screen ? NULL : fake_standby;
}

void *Navigator_Get(void) {
  return return_null_navigator ? NULL : fake_navigator;
}

void Navigator_Push(void *navigator, void *controller, uint32_t flags) {
  push_calls++;
  last_push_nav = navigator;
  last_push_ctrl = controller;
  last_push_flags = flags;
}

void Navigator_PopTop(uint32_t flags) {
  pop_top_calls++;
  last_pop_flags = flags;
}

void Timer_Stop(void *timer) {
  timer_stop_calls++;
  last_stopped_timer = timer;
}

static uint32_t stub_hook_next(const void *next, uintptr_t a, uintptr_t b,
                               uintptr_t c, uintptr_t d, uintptr_t e,
                               uintptr_t f) {
  (void)c;
  (void)d;
  (void)e;
  (void)f;
  if (next == &marker_vol_next) {
    vol_next_calls++;
    return 44;
  }
  if (next == &marker_bl_next) {
    assert((void *)a == fake_controller);
    bl_next_calls++;
    standby_seen_in_bl_off =
        RV_FIELD(fake_controller, PowerController_standby_controller, void *);
    return 11;
  }
  if (next == &marker_standby_next) {
    assert((void *)a == fake_controller);
    standby_next_calls++;
    return 22;
  }
  if (next == &marker_disk_exit_next) {
    disk_exit_next_calls++;
    return 33;
  }
  assert(next == &marker_next);
  next_calls++;
  last_system = a;
  last_locked = (uint32_t)b;
  return 77;
}

static const struct rv_api test_api = {
    .hook_next = stub_hook_next,
};

static void setup_now_playing(uint32_t layout) {
  memset(fake_now_playing, 0, sizeof fake_now_playing);
  RV_FIELD(fake_now_playing, 0, const void *) = NowPlayingController_vtable;
  RV_FIELD(fake_now_playing, NowPlayingController_layout, uint32_t) = layout;
  RV_FIELD(fake_now_playing, NowPlayingController_volume_timer, void *) =
      &marker_volume_timer;
}

int main(void) {
  memset(fake_controller, 0, sizeof fake_controller);
  memset(fake_app, 0, sizeof fake_app);
  memset(fake_navigator_buf, 0, sizeof fake_navigator_buf);
  memset(fake_layout_manager, 0, sizeof fake_layout_manager);
  memset(fake_standby_buf, 0, sizeof fake_standby_buf);
  memset(fake_other_ctrl, 0, sizeof fake_other_ctrl);
  assert(rv_module_entry(&test_api, NULL) == &extension);

  /* Without Hold locked, EnterBacklightOff passes standby_controller through
   * untouched. */
  RV_FIELD(fake_controller, PowerController_standby_controller, void *) =
      fake_standby;
  assert(on_enter_backlight_off((uintptr_t)fake_controller, &marker_bl_next) ==
         11);
  assert(bl_next_calls == 1 && standby_seen_in_bl_off == fake_standby);

  /* Unlocking Hold when standby_controller is already NULL does not post wake
   * event. */
  RV_FIELD(fake_controller, PowerController_standby_controller, void *) = NULL;
  assert(on_hold_change((uintptr_t)&marker_system, 0, &marker_next) == 77);
  assert(next_calls == 1 && last_system == (uintptr_t)&marker_system &&
         last_locked == 0);
  assert(create_calls == 0 && push_calls == 0 && post_event_calls == 0 &&
         hold_locked == 0);

  /* Engaging Hold chains first, creates NowPlaying_Idle, records it, and pushes
   * it. */
  assert(on_hold_change((uintptr_t)&marker_system, 1, &marker_next) == 77);
  assert(next_calls == 2 && last_system == (uintptr_t)&marker_system &&
         last_locked == 1);
  assert(hold_locked == 1 && create_calls == 1 && push_calls == 1);
  assert(last_screen_id == RES_NowPlaying_Idle_Screen);
  assert(last_layout_id == RES_NowPlaying_Idle_Layout);
  assert(last_transition == Transition_Standard);
  assert(RV_FIELD(fake_controller, PowerController_standby_controller,
                  void *) == fake_standby);
  assert(last_push_nav == fake_navigator && last_push_ctrl == fake_standby);
  assert(last_push_flags == 0);

  /* While Hold is locked, EnterBacklightOff hides standby_controller during the
   * call and restores it. */
  assert(on_enter_backlight_off((uintptr_t)fake_controller, &marker_bl_next) ==
         11);
  assert(bl_next_calls == 2 && standby_seen_in_bl_off == NULL);
  assert(RV_FIELD(fake_controller, PowerController_standby_controller,
                  void *) == fake_standby);

  /* Duplicate EnterStandbyClock is skipped while standby_controller is already
   * present. */
  assert(on_enter_standby_clock((uintptr_t)fake_controller,
                                &marker_standby_next) == 0);
  assert(standby_next_calls == 0);

  /* Repeated Hold engage while standby_controller is active does not push a
   * second screen. */
  assert(on_hold_change((uintptr_t)&marker_system, 1, &marker_next) == 77);
  assert(create_calls == 1 && push_calls == 1);

  /* Unlocking Hold when Apple left standby_controller active (states 2/3) posts
   * wake event 22. */
  assert(on_hold_change((uintptr_t)&marker_system, 0, &marker_next) == 77);
  assert(hold_locked == 0);
  assert(post_event_calls == 1 && last_post_ctrl == fake_controller);
  assert(last_post_event == POWER_EVENT_USER_ACTIVITY);
  assert(pop_top_calls == 0);
  assert(RV_FIELD(fake_controller, PowerController_standby_controller,
                  void *) == NULL);
  assert(on_enter_standby_clock((uintptr_t)fake_controller,
                                &marker_standby_next) == 22);
  assert(standby_next_calls == 1);

  /* Fallback pops top screen directly if event 22 did not clear
   * standby_controller. */
  post_event_clears_standby = 0;
  RV_FIELD(fake_controller, PowerController_standby_controller, void *) =
      fake_standby;
  assert(on_hold_change((uintptr_t)&marker_system, 0, &marker_next) == 77);
  assert(post_event_calls == 2 && pop_top_calls == 1 && last_pop_flags == 0);
  assert(RV_FIELD(fake_controller, PowerController_standby_controller,
                  void *) == NULL);
  post_event_clears_standby = 1;

  /* Engaging Hold while NowPlayingController shows Volume, Video_Volume, or
   * Video_TVOut_Volume resets layout, stops volume_timer, and clears
   * Transition_Crossfade. */
  const struct {
    uint32_t volume_layout;
    uint32_t default_layout;
  } volume_cases[] = {
      {RES_NowPlaying_Screen_Volume, RES_NowPlaying_Screen_Progress},
      {RES_NowPlaying_Screen_Video_Volume, RES_NowPlaying_Screen_Video_Default},
      {RES_NowPlaying_Screen_Video_TVOut_Volume,
       RES_NowPlaying_Screen_Video_TVOut_Default},
  };
  for (size_t i = 0; i < sizeof volume_cases / sizeof volume_cases[0]; i++) {
    setup_now_playing(volume_cases[i].volume_layout);
    RV_FIELD(fake_navigator, Navigator_top_controller, void *) =
        fake_now_playing;
    RV_FIELD(fake_layout_manager, LayoutManager_saved_transition, uint16_t) =
        Transition_Crossfade;
    int prev_stops = timer_stop_calls;
    assert(on_hold_change((uintptr_t)&marker_system, 1, &marker_next) == 77);
    assert(RV_FIELD(fake_now_playing, NowPlayingController_layout, uint32_t) ==
           volume_cases[i].default_layout);
    assert(timer_stop_calls == prev_stops + 1 &&
           last_stopped_timer == &marker_volume_timer);
    assert(RV_FIELD(fake_layout_manager, LayoutManager_saved_transition,
                    uint16_t) == 0);
    RV_FIELD(fake_controller, PowerController_standby_controller, void *) = NULL;
  }

  /* Unlocking Hold resets a buried NowPlayingController stuck in a volume
   * layout and clears any leaked Transition_Crossfade. */
  setup_now_playing(RES_NowPlaying_Screen_Volume);
  RV_FIELD(fake_standby, ScreenController_below, void *) = fake_now_playing;
  RV_FIELD(fake_controller, PowerController_standby_controller, void *) =
      fake_standby;
  RV_FIELD(fake_layout_manager, LayoutManager_saved_transition, uint16_t) =
      Transition_Crossfade;
  int stops_before_unlock = timer_stop_calls;
  assert(on_hold_change((uintptr_t)&marker_system, 0, &marker_next) == 77);
  assert(RV_FIELD(fake_now_playing, NowPlayingController_layout, uint32_t) ==
         RES_NowPlaying_Screen_Progress);
  assert(timer_stop_calls == stops_before_unlock + 1);
  assert(RV_FIELD(fake_layout_manager, LayoutManager_saved_transition,
                  uint16_t) == 0);
  RV_FIELD(fake_standby, ScreenController_below, void *) = NULL;

  /* Engaging Hold over a non-NowPlaying controller does not touch its fields,
   * and LayoutKind_FullScreen requests Transition_Instant. */
  memset(fake_other_ctrl, 0x5a, sizeof fake_other_ctrl);
  RV_FIELD(fake_other_ctrl, 0, const void *) = NULL;
  RV_FIELD(fake_other_ctrl, NowPlayingController_layout, uint32_t) =
      RES_NowPlaying_Screen_Volume;
  RV_FIELD(fake_navigator, Navigator_top_controller, void *) = fake_other_ctrl;
  RV_FIELD(fake_layout_manager, LayoutManager_kind, uint8_t) =
      LayoutKind_FullScreen;
  int stops_before_other = timer_stop_calls;
  assert(on_hold_change((uintptr_t)&marker_system, 1, &marker_next) == 77);
  assert(RV_FIELD(fake_other_ctrl, NowPlayingController_layout, uint32_t) ==
         RES_NowPlaying_Screen_Volume);
  assert(timer_stop_calls == stops_before_other);
  assert(last_transition == Transition_Instant);
  RV_FIELD(fake_controller, PowerController_standby_controller, void *) = NULL;
  RV_FIELD(fake_layout_manager, LayoutManager_kind, uint8_t) = 0;

  /* NowPlaying_HandleVolumeChanged filter drops buried requests and chains when
   * NowPlayingController is on top. */
  RV_FIELD(fake_navigator, Navigator_top_controller, void *) = fake_standby;
  assert(on_now_playing_volume_changed((uintptr_t)fake_now_playing,
                                       (uintptr_t)&marker_event,
                                       &marker_vol_next) == 1);
  assert(vol_next_calls == 0);
  RV_FIELD(fake_navigator, Navigator_top_controller, void *) = fake_now_playing;
  assert(on_now_playing_volume_changed((uintptr_t)fake_now_playing,
                                       (uintptr_t)&marker_event,
                                       &marker_vol_next) == 44);
  assert(vol_next_calls == 1);

  /* Disk mode requested/active blocks pushing standby clock and stops
   * EnterBacklightOff hiding it. */
  int creates_before_guards = create_calls;
  int pushes_before_guards = push_calls;
  RV_FIELD(fake_app, App_disk_mode_requested, uint8_t) = 1;
  assert(on_hold_change((uintptr_t)&marker_system, 1, &marker_next) == 77);
  assert(create_calls == creates_before_guards &&
         push_calls == pushes_before_guards);
  RV_FIELD(fake_controller, PowerController_standby_controller, void *) =
      fake_standby;
  assert(on_enter_backlight_off((uintptr_t)fake_controller, &marker_bl_next) ==
         11);
  assert(bl_next_calls == 3 && standby_seen_in_bl_off == fake_standby);
  RV_FIELD(fake_app, App_disk_mode_requested, uint8_t) = 0;

  RV_FIELD(fake_app, App_in_disk_mode, uint8_t) = 1;
  RV_FIELD(fake_controller, PowerController_standby_controller, void *) = NULL;
  assert(on_hold_change((uintptr_t)&marker_system, 1, &marker_next) == 77);
  assert(create_calls == creates_before_guards &&
         push_calls == pushes_before_guards);
  RV_FIELD(fake_app, App_in_disk_mode, uint8_t) = 0;

  /* Disk mode exit clears any stale standby_controller before popping to main
   * screen. */
  RV_FIELD(fake_controller, PowerController_standby_controller, void *) =
      fake_standby;
  assert(on_disk_mode_exit(&marker_disk_exit_next) == 33);
  assert(disk_exit_next_calls == 1);
  assert(RV_FIELD(fake_controller, PowerController_standby_controller,
                  void *) == NULL);

  /* Running game, sleeping, or missing dependencies fail closed without
   * corrupting state or leaking a screen controller. */
  RV_FIELD(fake_controller, PowerController_game_running, uint8_t) = 1;
  assert(on_hold_change((uintptr_t)&marker_system, 1, &marker_next) == 77);
  assert(create_calls == creates_before_guards &&
         push_calls == pushes_before_guards);
  RV_FIELD(fake_controller, PowerController_game_running, uint8_t) = 0;

  RV_FIELD(fake_controller, PowerController_sleeping, uint8_t) = 1;
  assert(on_hold_change((uintptr_t)&marker_system, 1, &marker_next) == 77);
  assert(create_calls == creates_before_guards &&
         push_calls == pushes_before_guards);

  RV_FIELD(fake_controller, PowerController_sleeping, uint8_t) = 0;
  return_null_navigator = 1;
  assert(on_hold_change((uintptr_t)&marker_system, 1, &marker_next) == 77);
  assert(create_calls == creates_before_guards &&
         push_calls == pushes_before_guards);
  assert(RV_FIELD(fake_controller, PowerController_standby_controller,
                  void *) == NULL);
  return_null_navigator = 0;

  return_null_screen = 1;
  assert(on_hold_change((uintptr_t)&marker_system, 1, &marker_next) == 77);
  assert(create_calls == creates_before_guards + 1 &&
         push_calls == pushes_before_guards);
  return_null_screen = 0;

  return_null_registry = 1;
  assert(on_hold_change((uintptr_t)&marker_system, 1, &marker_next) == 77);
  assert(create_calls == creates_before_guards + 1 &&
         push_calls == pushes_before_guards);
  return_null_registry = 0;

  return_null_controller = 1;
  assert(on_hold_change((uintptr_t)&marker_system, 1, &marker_next) == 77);
  assert(create_calls == creates_before_guards + 1 &&
         push_calls == pushes_before_guards);
  return_null_controller = 0;

  return_null_layout_manager = 1;
  assert(on_hold_change((uintptr_t)&marker_system, 1, &marker_next) == 77);
  assert(last_transition == Transition_Standard);
  RV_FIELD(fake_controller, PowerController_standby_controller, void *) = NULL;
  return_null_layout_manager = 0;

  /* Unloading clears hold_locked. */
  hold_locked = 1;
  on_unload();
  assert(hold_locked == 0);

  puts("Hold Standby Clock contracts passed");
  return 0;
}
