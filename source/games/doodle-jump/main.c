/* SPDX-License-Identifier: GPL-3.0-only */
#include "doodle.h"

static void init(void)
{
    if (doodle_init() < 0) {
        eapp_log("doodlejump: failed to initialize assets");
        eapp_request_exit();
        return;
    }
    eapp_random_seed(eapp_ticks_ms() ^ 0x444A4950u);
}

static void shutdown(void)
{
    doodle_shutdown();
}

static void input(const struct eapp_input_event *event)
{
    doodle_on_button(event->button, event->type);
}

static void frame(const struct eapp_frame *frame)
{
    struct eapp_wheel wheel = eapp_read_wheel();
    doodle_on_wheel(&wheel);

    /* Delta-timed update; GameRuntime paces frames at 30 Hz stock or 60 Hz when
     * Settings > Performance > 60 FPS in Games is enabled. */
    uint32_t now = eapp_ticks_ms();
    doodle_update(now);

    if (frame->framebuffer.pixels)
        doodle_render(&frame->framebuffer);
}

const struct eapp eapp_application = {
    .package_id = "doodlejump",
    .init = init,
    .input = input,
    .frame = frame,
    .shutdown = shutdown,
    .handles_music_buttons = 1,
};

