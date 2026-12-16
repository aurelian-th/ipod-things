/* SPDX-License-Identifier: GPL-3.0-only */

#ifndef CORE_STORAGE_H
#define CORE_STORAGE_H
#include <stdint.h>

/* 1 for a flash adapter, 0 for a hard disk or when `identify` (the 256 words of
 * ATA IDENTIFY, ATA_Identify) is empty. */
int core_storage_is_flash(const uint16_t *identify);

/* Effective storage mode after applying CORE_KEY_STORAGE_MODE (Auto, Flash, HDD). */
int core_storage_effective_is_flash(const uint16_t *identify);

/* 1 when idle ATA bus power-cuts should be skipped (Auto on Flash, or Always On). */
int core_storage_keep_flash_awake(const uint16_t *identify);

/* Binds DiskIdleManager_SetPowerState_slot to prevent ATA bus power-cuts during
 * playback buffer refills on flash adapters while keeping sleep/Disk Mode intact. */
void core_storage_init(void);

/* Marks an active Sleep_Idle/Sleep_Request transition so Keep Flash Awake never
 * blocks DiskIdleManager_SetPowerState(1) before the SoC cuts ATA power. */
void core_storage_set_sleeping(int sleeping);

#endif
