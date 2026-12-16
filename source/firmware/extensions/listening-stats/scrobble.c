/* SPDX-License-Identifier: GPL-3.0-only */

#include "scrobble.h"

#ifdef LISTENING_STATS_HOST_TEST
#include <string.h>
#else
#include "rv_libc.h"
#endif

static void copy_clean(char *dst, uint32_t cap, const char *src, uint32_t len)
{
    if (!cap)
        return;
    uint32_t j = 0;
    for (uint32_t i = 0; i < len && src[i] && j + 1 < cap; i++) {
        char c = src[i];
        if (c == '\t' || c == '\r' || c == '\n')
            c = ' ';
        dst[j++] = c;
    }
    dst[j] = 0;
}

static uint32_t append_str(char *dst, uint32_t pos, uint32_t cap, const char *s)
{
    while (*s && pos + 1 < cap) {
        char c = *s++;
        if (c == '\t' || c == '\r' || c == '\n')
            c = ' ';
        dst[pos++] = c;
    }
    return pos;
}

static uint32_t append_u32(char *dst, uint32_t pos, uint32_t cap, uint32_t v)
{
    char tmp[12];
    uint32_t n = 0;
    do {
        tmp[n++] = (char)('0' + (v % 10u));
        v /= 10u;
    } while (v);
    while (n && pos + 1 < cap)
        dst[pos++] = tmp[--n];
    return pos;
}

static uint32_t append_ch(char *dst, uint32_t pos, uint32_t cap, char c)
{
    if (pos + 1 < cap)
        dst[pos++] = c;
    return pos;
}

/* Howard Hinnant's civil-from-days / days-from-civil algorithms (public domain). */
uint32_t ls_datetime_to_unix(uint16_t year, uint8_t month, uint8_t day,
                             uint8_t hour, uint8_t minute, uint8_t second,
                             int32_t tz_offset_minutes)
{
    if (year < 1970 || month < 1 || month > 12 || day < 1 || day > 31)
        return 0;
    int32_t y = (int32_t)year - (month <= 2 ? 1 : 0);
    int32_t era = (y >= 0 ? y : y - 399) / 400;
    uint32_t yoe = (uint32_t)(y - era * 400);
    uint32_t m = month;
    uint32_t doy = (153u * (m + (m > 2 ? (uint32_t)-3 : 9u)) + 2u) / 5u + (uint32_t)day - 1u;
    uint32_t doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
    int64_t days = (int64_t)era * 146097 + (int64_t)doe - 719468;
    int64_t sec = days * 86400 + (int64_t)hour * 3600 + (int64_t)minute * 60 + (int64_t)second;
    sec -= (int64_t)tz_offset_minutes * 60;
    return sec > 0 ? (uint32_t)sec : 0u;
}

uint16_t ls_unix_to_year(uint32_t ts)
{
    int64_t z = (int64_t)(ts / 86400u) + 719468;
    int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    uint32_t doe = (uint32_t)(z - era * 146097);
    uint32_t yoe = (doe - doe / 1460u + doe / 36524u - doe / 146096u) / 365u;
    int64_t y = (int64_t)yoe + era * 400;
    uint32_t doy = doe - (365u * yoe + yoe / 4u - yoe / 100u);
    uint32_t mp = (5u * doy + 2u) / 153u;
    uint32_t m = mp + (mp < 10u ? 3u : (uint32_t)-9);
    y += (m <= 2u ? 1 : 0);
    return (y >= 1970 && y <= 9999) ? (uint16_t)y : 0u;
}

void ls_tracker_reset(struct ls_tracker *tr)
{
    memset(tr, 0, sizeof *tr);
}

static int same_track(const struct ls_track *a, const struct ls_track *b)
{
    if (a->id != 0 && b->id != 0)
        return a->id == b->id;
    return strcmp(a->title, b->title) == 0 && strcmp(a->artist, b->artist) == 0;
}

int ls_tracker_poll(struct ls_tracker *tr, int playing, const struct ls_track *track,
                    uint32_t pos_ms, uint32_t now_ts, enum ls_threshold_mode mode,
                    struct ls_play *out)
{
    if (!track || !track->title[0]) {
        if (!playing)
            tr->active = 0;
        return 0;
    }

    /* New track or restarted same track from near the beginning after commit. */
    if (!tr->active || !same_track(&tr->cur, track) ||
        (tr->committed && pos_ms < 5000u && tr->last_pos_ms > 15000u)) {
        tr->cur = *track;
        tr->active = 1;
        tr->committed = 0;
        tr->last_pos_ms = pos_ms;
        tr->accum_ms = 0;
        tr->start_ts = now_ts;
        return 0;
    }

    if (playing && !tr->committed) {
        /* Scrub-proof delta: ignore backward seeks and forward jumps > 6 s. */
        if (pos_ms > tr->last_pos_ms) {
            uint32_t delta = pos_ms - tr->last_pos_ms;
            if (delta <= 6000u)
                tr->accum_ms += delta;
        }
        uint32_t dur_ms = tr->cur.duration_s * 1000u;
        if (dur_ms >= 10000u) {
            uint32_t target_ms;
            if (mode == LS_THRESH_30_SEC) {
                target_ms = dur_ms < 30000u ? dur_ms / 2u : 30000u;
            } else {
                uint32_t pct = (mode == LS_THRESH_25_PCT)   ? 25u
                               : (mode == LS_THRESH_75_PCT) ? 75u
                               : (mode == LS_THRESH_90_PCT) ? 90u
                                                            : 50u;
                target_ms = (dur_ms / 100u) * pct;
                if (target_ms > 240000u)
                    target_ms = 240000u;
            }
            if (target_ms < 5000u)
                target_ms = 5000u;
            if (tr->accum_ms >= target_ms) {
                tr->committed = 1;
                if (out) {
                    memset(out, 0, sizeof *out);
                    out->timestamp = tr->start_ts ? tr->start_ts : now_ts;
                    out->duration_s = tr->cur.duration_s;
                    out->track_num = tr->cur.track_num;
                    copy_clean(out->artist, LS_TEXT_MAX, tr->cur.artist, LS_TEXT_MAX);
                    copy_clean(out->album, LS_TEXT_MAX, tr->cur.album, LS_TEXT_MAX);
                    copy_clean(out->title, LS_TEXT_MAX, tr->cur.title, LS_TEXT_MAX);
                }
                tr->last_pos_ms = pos_ms;
                return 1;
            }
        }
    }

    tr->last_pos_ms = pos_ms;
    return 0;
}

uint32_t ls_format_scrobble_line(const struct ls_play *play, char *out, uint32_t cap)
{
    if (!play || !out || !cap)
        return 0;
    uint32_t p = 0;
    p = append_str(out, p, cap, play->artist[0] ? play->artist : "Unknown Artist");
    p = append_ch(out, p, cap, '\t');
    p = append_str(out, p, cap, play->album[0] ? play->album : "Unknown Album");
    p = append_ch(out, p, cap, '\t');
    p = append_str(out, p, cap, play->title[0] ? play->title : "Unknown Title");
    p = append_ch(out, p, cap, '\t');
    p = append_u32(out, p, cap, play->track_num);
    p = append_ch(out, p, cap, '\t');
    p = append_u32(out, p, cap, play->duration_s);
    p = append_ch(out, p, cap, '\t');
    p = append_ch(out, p, cap, 'L');
    p = append_ch(out, p, cap, '\t');
    p = append_u32(out, p, cap, play->timestamp);
    p = append_ch(out, p, cap, '\n');
    out[p] = 0;
    return p;
}

static uint32_t parse_u32(const char *s, uint32_t len)
{
    uint32_t v = 0;
    for (uint32_t i = 0; i < len; i++) {
        if (s[i] < '0' || s[i] > '9')
            break;
        v = v * 10u + (uint32_t)(s[i] - '0');
    }
    return v;
}

static void record_year(struct ls_report *r, uint16_t year)
{
    if (!year)
        return;
    for (uint32_t i = 0; i < r->year_count; i++) {
        if (r->years[i] == year)
            return;
    }
    if (r->year_count < LS_YEARS_MAX)
        r->years[r->year_count++] = year;
}

static void add_rank(struct ls_rank_entry *tab, uint32_t *count, uint32_t *unique,
                     const char *name, const char *sub, uint32_t dur_s)
{
    if (!name[0])
        return;
    for (uint32_t i = 0; i < *count; i++) {
        if (strcmp(tab[i].name, name) == 0 &&
            (!sub || !sub[0] || strcmp(tab[i].sub, sub) == 0)) {
            tab[i].plays++;
            tab[i].seconds += dur_s;
            return;
        }
    }
    (*unique)++;
    if (*count < LS_TABLE_CAP) {
        struct ls_rank_entry *e = &tab[(*count)++];
        copy_clean(e->name, LS_TEXT_MAX, name, LS_TEXT_MAX);
        copy_clean(e->sub, LS_TEXT_MAX, sub ? sub : "", LS_TEXT_MAX);
        e->plays = 1;
        e->seconds = dur_s;
    }
}

static void parse_line(struct ls_report *r, const char *line, uint32_t len)
{
    if (len == 0 || line[0] == '#')
        return;

    /* Split 7 TSV fields: artist, album, title, track, duration, rating, ts */
    const char *f[7];
    uint32_t fl[7];
    uint32_t pos = 0;
    for (int i = 0; i < 7; i++) {
        f[i] = line + pos;
        uint32_t start = pos;
        while (pos < len && line[pos] != '\t')
            pos++;
        fl[i] = pos - start;
        if (pos < len && line[pos] == '\t')
            pos++;
        else if (i < 6)
            return; /* malformed line */
    }

    /* Ignore skipped tracks ('S'); count listened ('L'). */
    if (fl[5] == 0 || (f[5][0] != 'L' && f[5][0] != 'l'))
        return;

    uint32_t dur_s = parse_u32(f[4], fl[4]);
    uint32_t ts = parse_u32(f[6], fl[6]);
    uint16_t year = ts ? ls_unix_to_year(ts) : 0;
    record_year(r, year);

    if (r->filter_year != 0 && year != r->filter_year)
        return;

    char artist[LS_TEXT_MAX], album[LS_TEXT_MAX], title[LS_TEXT_MAX];
    copy_clean(artist, LS_TEXT_MAX, f[0], fl[0]);
    copy_clean(album, LS_TEXT_MAX, f[1], fl[1]);
    copy_clean(title, LS_TEXT_MAX, f[2], fl[2]);
    if (!title[0])
        return;

    r->total_plays++;
    r->total_seconds += dur_s;
    add_rank(r->songs, &r->song_count, &r->unique_songs, title, artist, dur_s);
    add_rank(r->artists, &r->artist_count, &r->unique_artists, artist, "", dur_s);
    add_rank(r->albums, &r->album_count, &r->unique_albums, album, artist, dur_s);

    struct ls_recent_entry *rec = &r->recent[r->recent_head % LS_RECENT_CAP];
    copy_clean(rec->title, LS_TEXT_MAX, title, LS_TEXT_MAX);
    copy_clean(rec->artist, LS_TEXT_MAX, artist, LS_TEXT_MAX);
    rec->timestamp = ts;
    r->recent_head++;
    if (r->recent_count < LS_RECENT_CAP)
        r->recent_count++;
}

static void sort_ranks(struct ls_rank_entry *tab, uint32_t n)
{
    for (uint32_t i = 1; i < n; i++) {
        struct ls_rank_entry key = tab[i];
        uint32_t j = i;
        while (j > 0 && (tab[j - 1].plays < key.plays ||
                         (tab[j - 1].plays == key.plays && tab[j - 1].seconds < key.seconds))) {
            tab[j] = tab[j - 1];
            j--;
        }
        tab[j] = key;
    }
}

void ls_parser_init(struct ls_parser *p, struct ls_report *report, uint16_t filter_year)
{
    memset(report, 0, sizeof *report);
    report->filter_year = filter_year;
    memset(p, 0, sizeof *p);
    p->report = report;
}

void ls_parser_feed(struct ls_parser *p, const uint8_t *data, uint32_t len)
{
    for (uint32_t i = 0; i < len; i++) {
        char c = (char)data[i];
        if (c == '\r')
            continue;
        if (c == '\n') {
            if (!p->overflow) {
                p->line[p->line_len] = 0;
                parse_line(p->report, p->line, p->line_len);
            }
            p->line_len = 0;
            p->overflow = 0;
        } else if (p->line_len + 1 < sizeof p->line) {
            p->line[p->line_len++] = c;
        } else {
            p->overflow = 1;
        }
    }
}

void ls_parser_finish(struct ls_parser *p)
{
    if (p->line_len > 0 && !p->overflow) {
        p->line[p->line_len] = 0;
        parse_line(p->report, p->line, p->line_len);
    }
    p->line_len = 0;
    p->overflow = 0;

    struct ls_report *r = p->report;
    sort_ranks(r->songs, r->song_count);
    sort_ranks(r->artists, r->artist_count);
    sort_ranks(r->albums, r->album_count);

    /* Sort discovered years descending (most recent year first). */
    for (uint32_t i = 1; i < r->year_count; i++) {
        uint16_t y = r->years[i];
        uint32_t j = i;
        while (j > 0 && r->years[j - 1] < y) {
            r->years[j] = r->years[j - 1];
            j--;
        }
        r->years[j] = y;
    }
}

void ls_format_plays(uint32_t plays, char *dst, uint32_t cap)
{
    uint32_t p = append_u32(dst, 0, cap, plays);
    p = append_str(dst, p, cap, plays == 1u ? " play" : " plays");
    dst[p] = 0;
}

void ls_format_duration(uint32_t seconds, char *dst, uint32_t cap)
{
    uint32_t hrs = seconds / 3600u;
    uint32_t mins = (seconds % 3600u) / 60u;
    uint32_t p = 0;
    if (hrs > 0) {
        p = append_u32(dst, p, cap, hrs);
        p = append_str(dst, p, cap, "h ");
        p = append_u32(dst, p, cap, mins);
        p = append_ch(dst, p, cap, 'm');
    } else if (mins > 0) {
        p = append_u32(dst, p, cap, mins);
        p = append_str(dst, p, cap, " min");
    } else {
        p = append_u32(dst, p, cap, seconds);
        p = append_str(dst, p, cap, " sec");
    }
    dst[p] = 0;
}
