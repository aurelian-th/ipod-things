/* SPDX-License-Identifier: GPL-3.0-only */

#ifndef CORE_ABOUT_H
#define CORE_ABOUT_H
#include <stdint.h>

/* Fixes Apple's About screen Previous-button slide direction and appends
 * Extensions count (Count page) and Extensions storage (Basic/ID page). */
void core_about_init(void *bank);

/* Answers SettingsModel property requests for our injected About views. */
int core_about_property(uint32_t type, uint32_t id, uint32_t out);

#endif
