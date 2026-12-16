/* SPDX-License-Identifier: GPL-3.0-only */
/* Listening Stats & Last.fm Scrobbler (.scrobbler.log) + Year in Review (Wrapped).
 *
 * - Polls playback every 2 seconds via api->timer_start (scrub-proof threshold).
 * - Buffers committed plays in a 16-entry RAM ring and writes standard
 *   Audioscrobbler v1.1 TSV lines to /Revision/Data/Extensions/listening-stats/scrobbler.log
 *   and mirrors to /.scrobbler.log at the FAT32 root for Last.fm / ListenBrainz tools.
 * - Allocates struct ls_report (~54 KiB) ONLY while the Listening Stats UI is open
 *   and frees it immediately on close (zero permanent heap cost). */

#include "osos-2.0.5.h"
#include "rv_api.h"
#include "rv_canvas.h"
#include "rv_libc.h"
#include "rv_media.h"
#include "rv_menus.h"
#include "rv_sites.h"
#include "rv_ui.h"
#include "scrobble.h"
#include <stddef.h>
#include <stdint.h>

enum {
    KEY_ENABLED = 1,
    KEY_THRESHOLD = 2,
};

#define RING_CAP 16
#define LOG_FILE "scrobbler.log"
#define HEADER_TEXT "#AUDIOSCROBBLER/1.1\n#TZ/UNKNOWN\n#CLIENT/RevisionOS 1.80\n"

static const struct rv_api *api;
static rv_extension_handle self;
static struct rv_timer *poll_timer;

static struct ls_tracker tracker;
static struct ls_play pending[RING_CAP];
static uint32_t pending_count;

/* On-demand UI state (allocated on open, freed on close). */
static struct ls_report *ui_report;
static uint16_t selected_year; /* 0 = All Time, or year from ui_report->years */
static uint32_t open_depth;
static char detail_buf[4][32];
static uint32_t detail_slot;

static const char *const threshold_labels[] = {
    "25 pct",
    "50 pct (Default)",
    "75 pct",
    "90 pct",
    "30 Seconds",
};

static char *next_detail_buf(void)
{
    char *b = detail_buf[detail_slot & 3u];
    detail_slot++;
    return b;
}

/* All Apple OSOS calls are wrapped in RV_ARM so any Apple routine returning
 * via ARM-only `mov pc, lr` never drops back into Thumb code in ARM state. */
RV_ARM static uint32_t current_unix_utc(void)
{
    _Alignas(4) uint8_t dt[DateTime_bytes];
    memset(dt, 0, sizeof dt);
    RTC_ReadDateTime((struct DateTime *)dt);
    int16_t zone_min = 0;
    uint8_t dst_min = 0;
    RTC_GetZoneOffsets(&zone_min, &dst_min);
    uint16_t year = RV_FIELD(dt, DateTime_year, uint16_t);
    uint8_t month = RV_FIELD(dt, DateTime_month, uint8_t);
    uint8_t day = RV_FIELD(dt, DateTime_day, uint8_t);
    uint8_t hour = RV_FIELD(dt, DateTime_hour, uint8_t);
    uint8_t minute = RV_FIELD(dt, DateTime_minute, uint8_t);
    uint8_t second = RV_FIELD(dt, DateTime_second, uint8_t);
    return ls_datetime_to_unix(year, month, day, hour, minute, second,
                               (int32_t)zone_min + (int32_t)dst_min);
}

RV_ARM static void copy_item_text(const struct MediaItem *item, uint32_t method, char *dst,
                                  uint32_t cap)
{
    dst[0] = 0;
    _Alignas(4) uint8_t ns_raw[NativeString_bytes];
    struct NativeString *ns = (struct NativeString *)ns_raw;
    const char *s = rv_item_text(item, method, ns);
    if (s)
        rv_copy_utf8(dst, cap, s);
    NativeString_Destroy(ns);
}

RV_ARM static int arm_poll_playing_track(struct ls_track *tr, uint32_t *pos_ms_out)
{
    if (!GameAudio_IsPlaying())
        return 0;
    *pos_ms_out = GameAudio_GetPosition();
    void *player = rv_player_lock();
    if (!player)
        return 0;
    _Alignas(4) uint8_t item_raw[MediaItem_bytes];
    struct MediaItem *item = (struct MediaItem *)item_raw;
    rv_player_current(player, item);
    int valid = rv_item_valid(item);
    if (valid) {
        void *rec = RV_FIELD(item, MediaItem_record, void *);
        if (rec) {
            uint32_t lo = RV_FIELD(rec, MediaRecord_persistent_id, uint32_t);
            uint32_t hi = RV_FIELD(rec, MediaRecord_persistent_id + 4u, uint32_t);
            tr->id = ((uint64_t)hi << 32) | (uint64_t)lo;
        }
        uint32_t dur_ms = rv_item_value(item, MediaItem_duration_method);
        tr->duration_s = dur_ms / 1000u;
        tr->track_num = (uint16_t)rv_item_value(item, MediaItem_track_number_method);
        copy_item_text(item, MediaItem_title_method, tr->title, sizeof tr->title);
        copy_item_text(item, MediaItem_artist_method, tr->artist, sizeof tr->artist);
        if (!tr->artist[0])
            copy_item_text(item, MediaItem_display_artist_method, tr->artist, sizeof tr->artist);
        copy_item_text(item, MediaItem_album_method, tr->album, sizeof tr->album);
    }
    MediaItem_Destroy(item);
    rv_player_unlock(player);
    return valid && tr->title[0] != 0;
}

RV_ARM static int arm_disk_is_powered(void)
{
    uint32_t powered = 0;
    return Disk_GetPowerState(&powered) == 0 && powered != 0;
}

/* Appends `data` to the extension's scrobbler.log (creating header if new). */
static void append_ext_log(const char *data, uint32_t bytes)
{
    struct rv_file *f = NULL;
    int existed = 0;
    if (api->file_open(self, LOG_FILE, RV_FILE_READ, &f) == RV_OK) {
        uint8_t probe[1];
        uint32_t got = 0;
        if (api->file_read(self, f, probe, 1, &got) == RV_OK && got == 1)
            existed = 1;
        api->file_close(self, f);
        f = NULL;
    }

    if (api->file_open(self, LOG_FILE, RV_FILE_READ | RV_FILE_WRITE, &f) != RV_OK)
        return;

    /* Seek to EOF by scanning size in chunks if existed. */
    if (!existed) {
        api->file_write(self, f, HEADER_TEXT, (uint32_t)(sizeof(HEADER_TEXT) - 1));
    } else {
        uint8_t skip[256];
        uint32_t got = 0;
        uint32_t total = 0;
        while (api->file_read(self, f, skip, sizeof skip, &got) == RV_OK && got > 0)
            total += got;
        api->file_seek(self, f, total);
    }
    api->file_write(self, f, data, bytes);
    api->file_close(self, f);
}

/* Mirrors scrobble lines to /.scrobbler.log at the FAT32 root so Last.fm /
 * ListenBrainz / Rockbox scrobblers pick them up automatically. */
RV_ARM static void append_root_scrobbler(const char *data, uint32_t bytes)
{
    _Alignas(4) uint8_t fh[FileHandle_bytes];
    memset(fh, 0, sizeof fh);
    FileHandle_Open(fh, "/.scrobbler.log", 0 /* read/write */, 0, 512, 0, 0);
    if (FileHandle_IsOpen(fh)) {
        uint32_t sz = RV_FIELD(fh, FileHandle_size, uint32_t);
        uint32_t out_n = 0;
        if (sz == 0) {
            FileHandle_Write(fh, (uint32_t)(sizeof(HEADER_TEXT) - 1), HEADER_TEXT, &out_n, 0);
        } else {
            RV_FIELD(fh, FileHandle_position, uint32_t) = sz;
        }
        FileHandle_Write(fh, bytes, data, &out_n, 0);
    }
    /* Always close to unregister `fh` from Apple's open-handle tree even if open failed. */
    FileHandle_Close(fh);
}

static void flush_pending(int force_wake)
{
    if (pending_count == 0)
        return;
    if (!force_wake && !arm_disk_is_powered())
        return;
    char line[320];
    for (uint32_t i = 0; i < pending_count; i++) {
        uint32_t n = ls_format_scrobble_line(&pending[i], line, sizeof line);
        if (n > 0) {
            append_ext_log(line, n);
            append_root_scrobbler(line, n);
        }
    }
    pending_count = 0;
}

static void on_tick(void *arg)
{
    (void)arg;
    if (!api->setting_int(self, KEY_ENABLED))
        return;

    struct ls_track tr;
    memset(&tr, 0, sizeof tr);
    uint32_t pos_ms = 0;
    if (!arm_poll_playing_track(&tr, &pos_ms)) {
        if (pending_count > 0)
            flush_pending(0);
        return;
    }

    int32_t mode = api->setting_int(self, KEY_THRESHOLD);
    if (mode < 0 || mode > 4)
        mode = LS_THRESH_50_PCT;

    struct ls_play committed;
    if (ls_tracker_poll(&tracker, 1, &tr, pos_ms, current_unix_utc(),
                        (enum ls_threshold_mode)mode, &committed)) {
        if (pending_count >= RING_CAP)
            flush_pending(1);
        if (pending_count < RING_CAP)
            pending[pending_count++] = committed;
        if (pending_count >= 4)
            flush_pending(0);
    }
}

static uint32_t on_sleep_flush(uint32_t mode, const void *next)
{
    flush_pending(1);
    return api->hook_next(next, mode, 0, 0, 0, 0, 0);
}

static const struct rv_hook sleep_hooks[] = {
    RV_HOOK_FILTER(RV_SITE_Sleep_Idle_call, on_sleep_flush),
    RV_HOOK_FILTER(RV_SITE_Sleep_Request_call, on_sleep_flush),
};

/* ---------------- On-demand report loader ---------------- */

RV_ARM static void load_report(uint16_t year)
{
    if (!ui_report) {
        ui_report = api->alloc(self, sizeof *ui_report);
        if (!ui_report)
            return;
    }
    flush_pending(1);

    struct ls_parser parser;
    ls_parser_init(&parser, ui_report, year);

    uint8_t buf[512];
    /* Prefer /.scrobbler.log at root (picks up Rockbox history too); fall back
     * to extension data folder log if root file does not exist yet. */
    _Alignas(4) uint8_t fh[FileHandle_bytes];
    memset(fh, 0, sizeof fh);
    FileHandle_Open(fh, "/.scrobbler.log", 1 /* read_only */, 0, 512, 0, 0);
    int opened_root = FileHandle_IsOpen(fh) != 0;
    if (opened_root) {
        for (;;) {
            uint32_t got = 0;
            if (FileHandle_Read(fh, sizeof buf, buf, &got, 0) != 0 || got == 0)
                break;
            ls_parser_feed(&parser, buf, got);
        }
    }
    /* Always close to unregister `fh` from Apple's open-handle tree even when missing. */
    FileHandle_Close(fh);

    if (!opened_root) {
        struct rv_file *f = NULL;
        if (api->file_open(self, LOG_FILE, RV_FILE_READ, &f) == RV_OK) {
            uint32_t got = 0;
            while (api->file_read(self, f, buf, sizeof buf, &got) == RV_OK && got > 0)
                ls_parser_feed(&parser, buf, got);
            api->file_close(self, f);
        }
    }

    ls_parser_finish(&parser);
}

static void stats_retain(void)
{
    open_depth++;
    if (!ui_report)
        load_report(selected_year);
}

static void stats_release(void)
{
    if (open_depth > 0)
        open_depth--;
    if (open_depth == 0 && ui_report) {
        api->free(self, ui_report);
        ui_report = NULL;
    }
}

/* ---------------- Wrapped (Year in Review) Canvas ---------------- */

static void wrapped_opened(const struct rv_context *ctx)
{
    (void)ctx;
    stats_retain();
}

static void wrapped_closed(const struct rv_context *ctx)
{
    (void)ctx;
    stats_release();
}

static void cycle_year(int delta)
{
    if (!ui_report || ui_report->year_count == 0)
        return;
    /* Slot 0 = All Time (0), slots 1..year_count = ui_report->years[0..n-1]. */
    int total = (int)ui_report->year_count + 1;
    int cur = 0;
    for (uint32_t i = 0; i < ui_report->year_count; i++) {
        if (ui_report->years[i] == selected_year) {
            cur = (int)i + 1;
            break;
        }
    }
    int next = cur + delta;
    if (next < 0)
        next = 0;
    if (next >= total)
        next = total - 1;
    if (next == cur)
        return;
    selected_year = (next == 0) ? 0u : ui_report->years[next - 1];
    load_report(selected_year);
    api->ui_invalidate(self);
}

static void draw_stat_row(const struct rv_gfx *g, int x, int y, int w, int lh,
                          rv_color label_c, rv_color val_c, rv_color sub_c,
                          const char *label, const char *val, const char *right)
{
    struct rv_rect rl = {(int16_t)x, (int16_t)y, (int16_t)w, (int16_t)lh};
    g->text_in(&rl, RV_FONT_TEXT, label_c, label, RV_ALIGN_LEFT);
    if (right && right[0])
        g->text_in(&rl, RV_FONT_TEXT, sub_c, right, RV_ALIGN_RIGHT);
    struct rv_rect rv = {(int16_t)x, (int16_t)(y + lh - 1), (int16_t)w, (int16_t)lh};
    g->text_in(&rv, RV_FONT_TEXT, val_c, val && val[0] ? val : "-", RV_ALIGN_LEFT);
}

static void wrapped_draw(const struct rv_context *ctx, const struct rv_gfx *g,
                         int width, int height)
{
    (void)ctx;
    rv_color bg = g->color(RV_COLOR_BACKGROUND);
    rv_color fg = g->color(RV_COLOR_TEXT);
    rv_color dim = g->color(RV_COLOR_DIM);
    rv_color accent = g->color(RV_COLOR_HIGHLIGHT);
    rv_color on_acc = g->color(RV_COLOR_HIGHLIGHT_TEXT);

    struct rv_rect full = {0, 0, (int16_t)width, (int16_t)height};
    g->fill(&full, bg);

    int lh = g->line_height(RV_FONT_TEXT);
    /* Top accent banner with year selector. */
    struct rv_rect banner = {12, 8, (int16_t)(width - 24), (int16_t)(lh + 10)};
    g->fill(&banner, accent);

    char title_buf[32];
    if (selected_year == 0) {
        memcpy(title_buf, "All Time Wrapped", 17);
    } else {
        title_buf[0] = (char)('0' + (selected_year / 1000u) % 10u);
        title_buf[1] = (char)('0' + (selected_year / 100u) % 10u);
        title_buf[2] = (char)('0' + (selected_year / 10u) % 10u);
        title_buf[3] = (char)('0' + selected_year % 10u);
        memcpy(title_buf + 4, " Wrapped", 9);
    }
    struct rv_rect btxt = {20, 13, (int16_t)(width - 40), (int16_t)lh};
    g->text_in(&btxt, RV_FONT_TEXT, on_acc, title_buf, RV_ALIGN_CENTER);

    if (!ui_report || ui_report->total_plays == 0) {
        struct rv_rect empty = {16, (int16_t)(height / 2 - lh), (int16_t)(width - 32),
                                (int16_t)(lh * 2)};
        g->text_in(&empty, RV_FONT_TEXT, dim, "No scrobbled plays yet", RV_ALIGN_CENTER);
        struct rv_rect hint = {16, (int16_t)(height / 2 + lh), (int16_t)(width - 32), (int16_t)lh};
        g->text_in(&hint, RV_FONT_TEXT, dim, "Listen to music to build stats", RV_ALIGN_CENTER);
        return;
    }

    char plays_s[24], time_s[24];
    ls_format_plays(ui_report->total_plays, plays_s, sizeof plays_s);
    ls_format_duration(ui_report->total_seconds, time_s, sizeof time_s);

    int y = banner.y + banner.height + 10;
    struct rv_rect sum = {14, (int16_t)y, (int16_t)(width - 28), (int16_t)lh};
    g->text_in(&sum, RV_FONT_TEXT, fg, plays_s, RV_ALIGN_LEFT);
    g->text_in(&sum, RV_FONT_TEXT, accent, time_s, RV_ALIGN_RIGHT);
    y += lh + 6;

    struct rv_rect sep = {14, (int16_t)y, (int16_t)(width - 28), 1};
    g->fill(&sep, g->mix(bg, fg, 48));
    y += 8;

    char pbuf[24];
    if (ui_report->artist_count > 0) {
        ls_format_plays(ui_report->artists[0].plays, pbuf, sizeof pbuf);
        draw_stat_row(g, 14, y, width - 28, lh, dim, fg, accent, "Top Artist",
                      ui_report->artists[0].name, pbuf);
    }
    y += lh * 2 + 4;

    if (ui_report->album_count > 0) {
        ls_format_plays(ui_report->albums[0].plays, pbuf, sizeof pbuf);
        draw_stat_row(g, 14, y, width - 28, lh, dim, fg, accent, "Top Album",
                      ui_report->albums[0].name, pbuf);
    }
    y += lh * 2 + 4;

    if (ui_report->song_count > 0) {
        ls_format_plays(ui_report->songs[0].plays, pbuf, sizeof pbuf);
        draw_stat_row(g, 14, y, width - 28, lh, dim, fg, accent, "Top Song",
                      ui_report->songs[0].name, pbuf);
    }

    if (ui_report->year_count > 0) {
        struct rv_rect foot = {12, (int16_t)(height - lh - 6), (int16_t)(width - 24), (int16_t)lh};
        g->text_in(&foot, RV_FONT_TEXT, dim, "Scroll to switch year", RV_ALIGN_CENTER);
    }
}

static int wrapped_input(const struct rv_context *ctx, const struct rv_input *in)
{
    (void)ctx;
    if (in->kind == RV_INPUT_WHEEL) {
        cycle_year(in->delta > 0 ? 1 : -1);
        return 1;
    }
    if (in->kind == RV_INPUT_PRESS) {
        if (in->button == RV_BUTTON_PREVIOUS) {
            cycle_year(-1);
            return 1;
        }
        if (in->button == RV_BUTTON_NEXT) {
            cycle_year(1);
            return 1;
        }
    }
    return 0;
}

/* ---------------- Dynamic list screens ---------------- */

static uint32_t top_songs_rows(const struct rv_context *ctx)
{
    (void)ctx;
    if (!ui_report || ui_report->song_count == 0)
        return 1;
    return ui_report->song_count < LS_TOP_CAP ? ui_report->song_count : LS_TOP_CAP;
}

static const char *top_songs_row(const struct rv_context *ctx, uint32_t idx, const char **detail)
{
    (void)ctx;
    if (!ui_report || ui_report->song_count == 0) {
        *detail = "";
        return "No plays recorded yet";
    }
    char *b = next_detail_buf();
    ls_format_plays(ui_report->songs[idx].plays, b, 32);
    *detail = b;
    return ui_report->songs[idx].name;
}

static uint32_t top_artists_rows(const struct rv_context *ctx)
{
    (void)ctx;
    if (!ui_report || ui_report->artist_count == 0)
        return 1;
    return ui_report->artist_count < LS_TOP_CAP ? ui_report->artist_count : LS_TOP_CAP;
}

static const char *top_artists_row(const struct rv_context *ctx, uint32_t idx, const char **detail)
{
    (void)ctx;
    if (!ui_report || ui_report->artist_count == 0) {
        *detail = "";
        return "No plays recorded yet";
    }
    char *b = next_detail_buf();
    ls_format_plays(ui_report->artists[idx].plays, b, 32);
    *detail = b;
    return ui_report->artists[idx].name;
}

static uint32_t top_albums_rows(const struct rv_context *ctx)
{
    (void)ctx;
    if (!ui_report || ui_report->album_count == 0)
        return 1;
    return ui_report->album_count < LS_TOP_CAP ? ui_report->album_count : LS_TOP_CAP;
}

static const char *top_albums_row(const struct rv_context *ctx, uint32_t idx, const char **detail)
{
    (void)ctx;
    if (!ui_report || ui_report->album_count == 0) {
        *detail = "";
        return "No plays recorded yet";
    }
    char *b = next_detail_buf();
    ls_format_plays(ui_report->albums[idx].plays, b, 32);
    *detail = b;
    return ui_report->albums[idx].name;
}

static uint32_t recent_rows(const struct rv_context *ctx)
{
    (void)ctx;
    return (!ui_report || ui_report->recent_count == 0) ? 1u : ui_report->recent_count;
}

static const char *recent_row(const struct rv_context *ctx, uint32_t idx, const char **detail)
{
    (void)ctx;
    if (!ui_report || ui_report->recent_count == 0) {
        *detail = "";
        return "No recent plays";
    }
    uint32_t ring_idx = (ui_report->recent_head - 1u - idx) % LS_RECENT_CAP;
    *detail = ui_report->recent[ring_idx].artist;
    return ui_report->recent[ring_idx].title;
}

static int noop_select(const struct rv_context *ctx, uint32_t idx)
{
    (void)ctx;
    (void)idx;
    return 0;
}

static void list_opened(const struct rv_context *ctx)
{
    (void)ctx;
    stats_retain();
}

static void list_closed(const struct rv_context *ctx)
{
    (void)ctx;
    stats_release();
}

static void flush_now_action(const struct rv_context *ctx)
{
    (void)ctx;
    flush_pending(1);
}

/* ---------------- Extension descriptor ---------------- */

static const struct rv_setting settings[] = {
    RV_SETTING_BOOL(KEY_ENABLED, "Scrobbling", 1),
    RV_SETTING_CHOICE(KEY_THRESHOLD, "Count Play At", LS_THRESH_50_PCT, threshold_labels),
};

static const struct rv_row main_rows[] = {
    RV_ROW_PUSH("Year in Review", "wrapped"),
    RV_ROW_PUSH("Top Songs", "top-songs"),
    RV_ROW_PUSH("Top Artists", "top-artists"),
    RV_ROW_PUSH("Top Albums", "top-albums"),
    RV_ROW_PUSH("Recent Plays", "recent"),
};

static const struct rv_row settings_rows[] = {
    RV_ROW_SETTING("Scrobbling", KEY_ENABLED),
    RV_ROW_SETTING("Count Play At", KEY_THRESHOLD),
    RV_ROW_ACTION("Flush .scrobbler.log", flush_now_action),
};

static const struct rv_pane settings_panes[] = {
    {.caption = "Log played songs to .scrobbler.log", .bitmap = RV_BITMAP("settings-stats")},
    {.caption = "How much of a song must play to count", .bitmap = RV_BITMAP("settings-stats")},
    {.caption = "Save buffered plays to disk now", .bitmap = RV_BITMAP("settings-stats")},
};

static const struct rv_screen screens[] = {
    RV_SCREEN_LIST("stats-hub", "Listening Stats", main_rows, .opened = list_opened,
                   .closed = list_closed),
    RV_SCREEN_LIST("stats-settings", "Listening Stats", settings_rows, .list.panes = settings_panes,
                   .caption = "Stats and Last.fm scrobbler",
                   .bitmap = RV_BITMAP("settings-stats")),
    RV_SCREEN_CANVAS("wrapped", "Year in Review", wrapped_draw, wrapped_input,
                     .opened = wrapped_opened, .closed = wrapped_closed),
    RV_SCREEN_DYNAMIC_LIST("top-songs", "Top Songs", top_songs_rows, top_songs_row, noop_select,
                           .opened = list_opened, .closed = list_closed),
    RV_SCREEN_DYNAMIC_LIST("top-artists", "Top Artists", top_artists_rows, top_artists_row,
                           noop_select, .opened = list_opened, .closed = list_closed),
    RV_SCREEN_DYNAMIC_LIST("top-albums", "Top Albums", top_albums_rows, top_albums_row, noop_select,
                           .opened = list_opened, .closed = list_closed),
    RV_SCREEN_DYNAMIC_LIST("recent", "Recent Plays", recent_rows, recent_row, noop_select,
                           .opened = list_opened, .closed = list_closed),
};

static const struct rv_menu_entry entries[] = {
    RV_MENU_ENTRY(RV_MENU_MUSIC, 0, RV_ROW_PUSH("Listening Stats", "stats-hub")),
    RV_MENU_ENTRY(RV_MENU_SETTINGS, RV_SETTINGS_SOUND_CHECK,
                  RV_ROW_PUSH("Listening Stats", "stats-settings"),
                  .caption = "Stats and Last.fm scrobbler",
                  .bitmap = RV_BITMAP("settings-stats")),
};

static void on_unload(void)
{
    if (poll_timer) {
        api->timer_stop(self, poll_timer);
        poll_timer = NULL;
    }
    flush_pending(1);
    for (uint32_t i = 0; i < sizeof sleep_hooks / sizeof sleep_hooks[0]; i++)
        api->hook_unbind(self, &sleep_hooks[i]);
    if (ui_report) {
        api->free(self, ui_report);
        ui_report = NULL;
    }
}

static const struct rv_descriptor extension = {
    .size = sizeof extension,
    .unload = on_unload,
    RV_SETTINGS(settings),
    RV_SCREENS(screens),
    RV_ENTRIES(entries),
};

const struct rv_descriptor *rv_module_entry(const struct rv_api *rv_api, rv_extension_handle handle)
{
    api = rv_api;
    self = handle;
    ls_tracker_reset(&tracker);
    pending_count = 0;
    ui_report = NULL;
    selected_year = 0;
    open_depth = 0;

    for (uint32_t i = 0; i < sizeof sleep_hooks / sizeof sleep_hooks[0]; i++)
        api->hook_bind(self, &sleep_hooks[i]);
    poll_timer = api->timer_start(self, 2000, 1, on_tick, NULL);
    return &extension;
}
