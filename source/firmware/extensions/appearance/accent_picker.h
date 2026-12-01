/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef APPEARANCE_ACCENT_PICKER_H
#define APPEARANCE_ACCENT_PICKER_H

#include "rv_ui.h"

void accent_draw(const struct rv_context *ctx, const struct rv_gfx *gfx, int width, int height);
int accent_input(const struct rv_context *ctx, const struct rv_input *input);
void accent_opened(const struct rv_context *ctx);
void accent_closed(const struct rv_context *ctx);
void accent_picker_unload(void);

#define ACCENT_PICKER_SCREEN                                                                    \
    RV_SCREEN_CANVAS("accent", "Accent Color", accent_draw, accent_input,                       \
                     .opened = accent_opened, .closed = accent_closed)

#endif
