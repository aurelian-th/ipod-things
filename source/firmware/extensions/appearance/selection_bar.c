/* SPDX-License-Identifier: GPL-3.0-only */

/* The selection bar's drawer has two renderers for its cached bitmap: the
 * stock one blends fixed colours, the other a highlight line and a gradient
 * from the RAM colour words, behind a branch the stock firmware never takes.
 * In Apple's binary SelectionBar_RamHighlight (0x089d4eec) aliases
 * SelectionBar_RamGradient[1] (0x089d4ee8 + 4), so writing the bright top
 * highlight there clobbered the darker bottom gradient stop. We keep
 * SelectionBar_RamGradient[0..1] intact and redirect
 * SelectionBar_Highlight_literal to our own highlight_color word, falling
 * back cleanly if an older core lacks RV_SITE_SelectionBar_Highlight_literal. */

#include "selection_bar.h"
#include "ext.h"
#include "osos-2.0.5.h"
#include "rv_libc.h"
#include "rv_sites.h"
#include "rv_ui.h"
#include "style.h"
#include "ui_effects.h"

static uint8_t stock_gradient[2][4]; /* 0x089d4ee8..0x089d4eef as the firmware had them */
static uint8_t highlight_color[4];   /* top 1 px highlight line via SelectionBar_Highlight_literal */
static int saved, custom, custom_highlight; /* stock words kept; branch and highlight literal bound */
/* `b` to the RAM-colour renderer, in place of the stock `beq` there. */
static const struct rv_hook ram_colors = RV_HOOK_WORD(RV_SITE_SelectionBar_StyleBranch_word, 0xea000138);
static const struct rv_hook ram_highlight =
    RV_HOOK_POINTER(RV_SITE_SelectionBar_Highlight_literal, highlight_color);

static void redraw(void)
{
    int32_t *bounds = (int32_t *)(SelectionGradient_Bitmap + Bitmap_bounds);
    for (unsigned i = 0; i < 4; i++)
        bounds[i] = 0;
}

/* The Now Playing status icons are drawn once and kept; the model redraws
 * them when told their resources changed. */
static void redraw_play_state(void)
{
    void *service = UI_FindServiceById(Service_NowPlaying);
    if (!service)
        return;
    void *(*interface)(void *, uint32_t) =
        RV_FIELD(RV_FIELD(service, 0, void **), Service_interface_method, void *);
    void *model = interface(service, Interface_Model);
    if (!model)
        return;
    Model_Notify(model, Resource_Draw, Property_PlayStateWhite);
    Model_Notify(model, Resource_Draw, Property_PlayStateBlack);
}

void selection_bar_apply(void)
{
    uint8_t colors[3][4];
    if (!saved) {
        memcpy(stock_gradient, SelectionBar_RamGradient, sizeof stock_gradient);
        saved = 1;
    }
    /* When ui_effects owns SelectionBar_Blit_call (0x082639b4), do not bind ram_colors:
     * its branch at 0x08263704 jumps to 0x08263bec, bypassing SelectionBar_Blit_call. */
    if (!ui_effects_selection_hook_active() && style_selection_bar(colors)) {
        memcpy(SelectionBar_RamGradient[0], colors[0], 4);
        memcpy(SelectionBar_RamGradient[1], colors[1], 4);
        memcpy(highlight_color, colors[2], 4);
        if (!custom)
            custom = api->hook_bind(self, &ram_colors) == RV_OK;
        if (custom && !custom_highlight)
            custom_highlight = api->hook_bind(self, &ram_highlight) == RV_OK;
        redraw();
    } else {
        selection_bar_restore();
    }
    redraw_play_state();
}

void selection_bar_restore(void)
{
    if (saved)
        memcpy(SelectionBar_RamGradient, stock_gradient, sizeof stock_gradient);
    if (custom_highlight)
        api->hook_unbind(self, &ram_highlight);
    if (custom)
        api->hook_unbind(self, &ram_colors);
    custom_highlight = 0;
    custom = 0;
    redraw();
}
