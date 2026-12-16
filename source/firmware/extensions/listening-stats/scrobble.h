/* SPDX-License-Identifier: GPL-3.0-only */
/* On-device Listening Stats, Year in Review (Wrapped), and Audioscrobbler v1.1
 * (.scrobbler.log) engine for RevisionOS. */

#ifndef LISTENING_STATS_SCROBBLE_H
#define LISTENING_STATS_SCROBBLE_H

#include <stddef.h>
#include <stdint.h>

#define LS_TEXT_MAX 64
#define LS_TOP_CAP 50
#define LS_RECENT_CAP 50
#define LS_YEARS_MAX 16
#define LS_TABLE_CAP 256 /* distinct songs/artists/albums aggregated per view */

enum ls_threshold_mode {
    LS_THRESH_25_PCT = 0, /* min(25%, 4 min) */
    LS_THRESH_50_PCT = 1, /* standard Last.fm: min(50%, 4 min) */
    LS_THRESH_75_PCT = 2, /* min(75%, 4 min) */
    LS_THRESH_90_PCT = 3, /* min(90%, 4 min) */
    LS_THRESH_30_SEC = 4, /* 30 seconds (or half track if shorter) */
};

struct ls_track {
    uint64_t id;
    uint32_t duration_s;
    uint16_t track_num;
    char artist[LS_TEXT_MAX];
    char album[LS_TEXT_MAX];
    char title[LS_TEXT_MAX];
};

struct ls_play {
    uint32_t timestamp; /* UTC Unix seconds */
    uint32_t duration_s;
    uint16_t track_num;
    char artist[LS_TEXT_MAX];
    char album[LS_TEXT_MAX];
    char title[LS_TEXT_MAX];
};

struct ls_tracker {
    struct ls_track cur;
    uint8_t active;
    uint8_t committed;
    uint32_t last_pos_ms;
    uint32_t accum_ms;
    uint32_t start_ts;
};

struct ls_rank_entry {
    char name[LS_TEXT_MAX];
    char sub[LS_TEXT_MAX];
    uint32_t plays;
    uint32_t seconds;
};

struct ls_recent_entry {
    char title[LS_TEXT_MAX];
    char artist[LS_TEXT_MAX];
    uint32_t timestamp;
};

struct ls_report {
    uint16_t filter_year; /* 0 = All Time */
    uint16_t years[LS_YEARS_MAX];
    uint32_t year_count;

    uint32_t total_plays;
    uint32_t total_seconds;
    uint32_t unique_songs;
    uint32_t unique_artists;
    uint32_t unique_albums;

    uint32_t song_count;
    struct ls_rank_entry songs[LS_TABLE_CAP];

    uint32_t artist_count;
    struct ls_rank_entry artists[LS_TABLE_CAP];

    uint32_t album_count;
    struct ls_rank_entry albums[LS_TABLE_CAP];

    uint32_t recent_count;
    uint32_t recent_head; /* ring write index */
    struct ls_recent_entry recent[LS_RECENT_CAP];
};

struct ls_parser {
    struct ls_report *report;
    char line[320];
    uint32_t line_len;
    uint8_t overflow;
};

/* Civil UTC date/time -> Unix timestamp (seconds since 1970-01-01 00:00:00). */
uint32_t ls_datetime_to_unix(uint16_t year, uint8_t month, uint8_t day,
                             uint8_t hour, uint8_t minute, uint8_t second,
                             int32_t tz_offset_minutes);

/* Unix timestamp -> UTC calendar year (e.g. 2026). */
uint16_t ls_unix_to_year(uint32_t ts);

/* Resets the live playback scrobble tracker. */
void ls_tracker_reset(struct ls_tracker *tr);

/* Feeds a playback poll sample. Returns 1 and fills *out when a play crosses
 * the scrobble threshold for the first time (scrub-proof). */
int ls_tracker_poll(struct ls_tracker *tr, int playing, const struct ls_track *track,
                    uint32_t pos_ms, uint32_t now_ts, enum ls_threshold_mode mode,
                    struct ls_play *out);

/* Formats a single play as an Audioscrobbler v1.1 TSV line (sanitizing tabs/CR/LF).
 * Returns bytes written (excluding NUL). */
uint32_t ls_format_scrobble_line(const struct ls_play *play, char *out, uint32_t cap);

/* Streaming .scrobbler.log parser into a caller-allocated struct ls_report. */
void ls_parser_init(struct ls_parser *p, struct ls_report *report, uint16_t filter_year);
void ls_parser_feed(struct ls_parser *p, const uint8_t *data, uint32_t len);
void ls_parser_finish(struct ls_parser *p);

/* Formats "42 plays" / "1 play" or "12h 34m" into dst. */
void ls_format_plays(uint32_t plays, char *dst, uint32_t cap);
void ls_format_duration(uint32_t seconds, char *dst, uint32_t cap);

#endif
