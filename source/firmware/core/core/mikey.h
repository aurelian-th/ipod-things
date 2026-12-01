/* SPDX-License-Identifier: GPL-3.0-only */

#ifndef CORE_MIKEY_H
#define CORE_MIKEY_H

/* Initializes the Mikey (I2C 0x39) headset remote chip at boot and schedules
 * the attention wake so pre-plugged inline remotes work without replugging. */
void core_mikey_init(void);

#endif
