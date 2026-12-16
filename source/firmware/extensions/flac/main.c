/* SPDX-License-Identifier: GPL-3.0-only */

/* FLAC Playback extension entry, hook declarations, dither setting, and unload. */

#include "flac_ext.h"
#include "osos-2.0.5.h"
#include "rv_libc.h"
#include "rv_menus.h"
#include "rv_sites.h"
#include "rv_ui.h"
#include <stddef.h>

const struct rv_api *flac_api;
rv_extension_handle flac_self;
volatile uint8_t flac_dither_shaped = 1;
struct flac_stats flac_diag;

enum {
    KEY_DITHER = 1,
};

static const char *const dither_labels[] = {
    "Noise-Shaped",
    "Flat TPDF",
};

static const struct rv_setting settings[] = {
    RV_SETTING_CHOICE(KEY_DITHER, "24-bit Dither", 0, dither_labels),
};

static const char *stats_text(const struct rv_context *ctx)
{
    static char buf[48];
    (void)ctx;
    if (!flac_diag.last_sr)
        return "Stream: Idle";
    rv_format(buf, sizeof buf, "Stream: %lu Hz / %lu-bit / %lux dec",
              (unsigned long)flac_diag.last_sr, (unsigned long)flac_diag.last_bps,
              (unsigned long)flac_diag.last_dec);
    return buf;
}

static const char *frames_text(const struct rv_context *ctx)
{
    static char buf[32];
    (void)ctx;
    rv_format(buf, sizeof buf, "Frames: %lu", (unsigned long)flac_diag.frames_decoded);
    return buf;
}

static const char *dither_caption(const struct rv_context *ctx)
{
    (void)ctx;
    return flac_dither_shaped ? dither_labels[0] : dither_labels[1];
}

static const struct rv_row settings_rows[] = {
    RV_ROW_SETTING("24-bit Dither", KEY_DITHER),
    RV_ROW_INFO("Last Stream", stats_text),
    RV_ROW_INFO("Frames Decoded", frames_text),
};

static const struct rv_menu_entry entries[] = {
    RV_MENU_ENTRY(RV_MENU_SETTINGS, RV_SETTINGS_SOUND_CHECK,
                  RV_ROW_PUSH("FLAC Playback", "settings"), .caption_text = dither_caption,
                  .bitmap = RV_BITMAP("settings-flac")),
};

static const struct rv_pane settings_panes[] = {
    {.caption = "Noise-shaped or flat TPDF dithering", .bitmap = RV_BITMAP("settings-flac")},
    {.caption = "Most recently decoded FLAC stream", .bitmap = RV_BITMAP("settings-flac")},
    {.caption = "Total FLAC audio frames decoded", .bitmap = RV_BITMAP("settings-flac")},
};

static const struct rv_screen screens[] = {
    RV_SCREEN_LIST("settings", "FLAC Playback", settings_rows, .list.panes = settings_panes,
                   .caption = "Lossless FLAC decoder", .bitmap = RV_BITMAP("settings-flac")),
};

static void setting_changed(uint16_t key)
{
    if (key == KEY_DITHER || key == RV_SETTING_KEY_ALL)
        flac_dither_shaped = flac_api->setting_int(flac_self, KEY_DITHER) == 0 ? 1u : 0u;
}

static RV_ARM void stop_player_arm(void)
{
    void *player = MediaPlayer_Instance;
    if (player) {
        MediaPlayer_Stop(player);
        MediaPlayer_ClearPreparedTrack(player);
    }
}

static void on_unload(void)
{
    if (flac_diag.opens || flac_decoder_was_used())
        stop_player_arm();
    flac_decoder_detach_for_unload();
}

static const struct rv_hook hooks[] = {
    /* MediaClassifier_LowercaseLimit_word: cmp r1, #3 -> cmp r1, #5 */
    RV_HOOK_WORD(RV_SITE_MediaClassifier_LowercaseLimit_word, 0xe3510005u),
    /* MediaClassifier_AiffBranch_word: beq 0x080872b0 (type 3 WAV) */
    RV_HOOK_WORD(RV_SITE_MediaClassifier_AiffBranch_word, 0x0affffebu),
    /* MediaClassifier_AifcLen_word: compare 3 chars so .aiff/.aifc remain AIFF */
    RV_HOOK_WORD(RV_SITE_MediaClassifier_AifcLen_word, 0xe3a02003u),
    /* MediaClassifier_AiffExt_word: "aiff" -> "flac" */
    RV_HOOK_WORD(RV_SITE_MediaClassifier_AiffExt_word, 0x63616c66u),
    RV_HOOK_FILTER(RV_SITE_WAVReader_Open_Parse_call, flac_on_wav_parse),
    RV_HOOK_FILTER(RV_SITE_PCMDecoder_Get_veneer, flac_on_pcm_decoder_get),
};

static const struct rv_descriptor extension = {
    .size = sizeof extension,
    RV_HOOKS(hooks),
    RV_SETTINGS(settings),
    RV_SCREENS(screens),
    RV_ENTRIES(entries),
    .setting_changed = setting_changed,
    .unload = on_unload,
};

const struct rv_descriptor *rv_module_entry(const struct rv_api *core, rv_extension_handle handle)
{
    flac_api = core;
    flac_self = handle;
    flac_reader_init();
    flac_decoder_init();
    return &extension;
}
