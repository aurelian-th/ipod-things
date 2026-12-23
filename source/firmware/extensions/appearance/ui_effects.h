/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef UI_EFFECTS_H
#define UI_EFFECTS_H

#include "rv_api.h"
#include "rv_ui.h"
#include <stdint.h>

enum rounded_ui_choice {
    ROUNDED_THEME = 0,
    ROUNDED_ON = 1,
    ROUNDED_GLASS = 2,
    ROUNDED_OFF = 3,
};

enum split_screen_choice {
    SPLIT_THEME = 0,
    SPLIT_ON = 1,
    SPLIT_OFF_5G = 2,
};

extern const char *const rounded_ui_labels[4];
extern const char *const split_screen_labels[3];

int ui_effects_smooth_edges(void);
void ui_effects_set_glass_options(int motion, int smooth);
void ui_effects_set_rounded(int choice);
void ui_effects_set_split(int choice);
void ui_effects_set_font(const char *setting_val);

int ui_effects_rounded_active(void);
void ui_effects_refresh_text_font(void *context);
int ui_effects_glass_active(void);
void ui_effects_draw_glass_panel(void *ctx, int32_t top, int32_t left, int32_t bottom,
                                 int32_t right, int32_t radius);
void ui_effects_draw_video_glass_pill(void *ctx, int32_t top, int32_t left, int32_t bottom,
                                      int32_t right, int32_t radius);
void ui_effects_fill_glass_interior(void *ctx, int32_t top, int32_t left, int32_t bottom,
                                    int32_t right);
int ui_effects_no_split_active(void);
int ui_effects_selection_hook_active(void);

const char *ui_effects_rounded_caption(void);
const char *ui_effects_split_caption(void);
const char *ui_effects_font_caption(void);

void ui_effects_rescan_fonts(void);
void ui_effects_sync(void);
void ui_effects_unload(void);

/* Font picker screen callbacks (Settings > Appearance > System Font). */
uint32_t font_picker_count(const struct rv_context *ctx);
const char *font_picker_row(const struct rv_context *ctx, uint32_t index, const char **detail);
int font_picker_select(const struct rv_context *ctx, uint32_t index);
void font_picker_opened(const struct rv_context *ctx);

#define FONT_PICKER_SCREEN                                                                     \
    RV_SCREEN_DYNAMIC_LIST("font", "System Font", font_picker_count, font_picker_row,          \
                           font_picker_select, .opened = font_picker_opened,                   \
                           .caption = "TrueType fonts from /Revision/Fonts",                   \
                           .bitmap = RV_BITMAP("settings-appearance"))

#endif
