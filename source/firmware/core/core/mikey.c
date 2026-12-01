/* SPDX-License-Identifier: GPL-3.0-only */

/* Boot-time Mikey (I2C 0x39) headset remote initialization. HPhoneDetTask
 * snapshots the jack pin at startup and only posts S_MIKEY_ATTN on transitions,
 * so an inline remote plugged in before power-on stays uninitialized until
 * replugged. Calling Mikey_Init(), clearing any pending plug-change signal,
 * and arming S_MIKEY_ATTN 2 s later wakes MikeyTask to probe the remote. */

#include "mikey.h"
#include "osos-2.0.5.h"
#include "timer.h"
#include <stddef.h>
#include <stdint.h>

#define MIKEY_ATTN_DELAY_MS 2000u

static uint8_t started;

static void post_attention(void *arg)
{
    (void)arg;
    RTXC_SignalSemaphore(Sema_MikeyAttention);
}

void core_mikey_init(void)
{
    if (started)
        return;
    started = 1;
    Mikey_Init();
    RTXC_PendSemaphore(Sema_MikeyPlugChange);
    if (!core_timer_start(NULL, MIKEY_ATTN_DELAY_MS, 0, post_attention, NULL))
        RTXC_SignalSemaphore(Sema_MikeyAttention);
}
