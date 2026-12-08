/* SPDX-License-Identifier: GPL-3.0-only */
#include "pvz.h"

static void init(void)
{
    if (pvz_init() < 0) {
        eapp_log("pvz: failed to initialize assets");
        eapp_request_exit();
        return;
    }
    eapp_random_seed(eapp_ticks_ms() ^ 0x50565A31u);
}

static void shutdown(void)
{
    pvz_shutdown();
}

static void input(const struct eapp_input_event *event)
{
    pvz_on_button(event->button, event->type);
}

static void frame(const struct eapp_frame *frame)
{
    struct eapp_wheel wheel = eapp_read_wheel();
    pvz_on_wheel(&wheel);

    /* Fixed 30 Hz simulation with 60 Hz interpolated rendering; GameRuntime
     * paces frames at 30 Hz stock or 60 Hz when 60 FPS in Games is enabled. */
    uint32_t now = eapp_ticks_ms();
    pvz_update(now);

    if (frame->framebuffer.pixels)
        pvz_render(&frame->framebuffer);
}

const struct eapp eapp_application = {
    .package_id = "pvz",
    .init = init,
    .input = input,
    .frame = frame,
    .shutdown = shutdown,
    .handles_music_buttons = 1,
};
