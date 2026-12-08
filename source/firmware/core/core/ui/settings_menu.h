/* SPDX-License-Identifier: GPL-3.0-only */

#ifndef CORE_SETTINGS_MENU_H
#define CORE_SETTINGS_MENU_H
#include <stdint.h>

/* Dedicated anchor for the six top-level Settings category rows. */
#define CORE_SETTINGS_ROOT_ANCHOR 0x0ffffff0u

struct core_next;

void core_settings_menu_init(void *resource_bank);
void core_settings_menu_register(void);

int core_settings_menu_active(void);
int core_settings_menu_owns_screen(uint32_t screen_id);
int core_settings_menu_serves_row(uint32_t screen_id, uint32_t after);
int core_settings_menu_property(uint32_t type, uint32_t id, uint32_t out);
void core_settings_menu_left(void *controller);

/* Intercepts stock Settings rows (on root) and category sentinel rows (on
 * category screens) inside menus.c:append_rows. Returns 1 when handled. */
int core_settings_menu_append(uint32_t list, uint32_t id, uint32_t bytes, uint32_t metadata,
                              const struct core_next *next,
                              void (*emit_matching)(uint32_t list, uint32_t bytes,
                                                    uint32_t metadata, const struct core_next *next,
                                                    int (*match)(uint32_t after, void *ctx),
                                                    void *ctx));

#endif
