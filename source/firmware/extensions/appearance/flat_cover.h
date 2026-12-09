/* SPDX-License-Identifier: GPL-3.0-only */

#ifndef FLAT_COVER_H
#define FLAT_COVER_H
#include <stdint.h>

enum { FLAT_COVERS_THEME = 0, FLAT_COVERS_ON = 1, FLAT_COVERS_OFF = 2 };

extern const char *const flat_cover_labels[3];
void flat_cover_set(int choice);
int flat_cover_enabled(void);
void flat_cover_sync(void);
void flat_cover_unload(void);

/* The Now Playing cover drawn face on, when enabled or requested by the theme. */
uint32_t flat_cover_view_draw(uint32_t view, uint32_t argument, uint32_t clip, const void *next);
uint32_t flat_cover_renderer_draw(uint32_t renderer, const void *next);
uint32_t flat_cover_edge_lines(uint32_t buffer, const void *next);

#endif
