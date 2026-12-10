/* SPDX-License-Identifier: GPL-3.0-only */

/* Two-stage UTF-16LE multi-artist splitter with built-in and user-supplied
 * band allowlists and zero heap allocations during track parsing. */

#include "parser.h"
#include <stddef.h>

static const char *const builtin_exceptions[] = {
    "Crosby, Stills, Nash & Young",
    "Bruce Springsteen & The E Street Band",
    "Smokey Robinson & The Miracles",
    "Tom Petty & The Heartbreakers",
    "Daryl Hall & John Oates",
    "Sly & The Family Stone",
    "Bob Marley & The Wailers",
    "Nick Cave & The Bad Seeds",
    "Siouxsie & The Banshees",
    "Crosby, Stills & Nash",
    "Emerson, Lake & Palmer",
    "The Mamas & The Papas",
    "Gladys Knight & The Pips",
    "KC & The Sunshine Band",
    "Booker T. & The M.G.'s",
    "Huey Lewis & The News",
    "Macklemore & Ryan Lewis",
    "Echo & The Bunnymen",
    "Katrina & The Waves",
    "Earth, Wind & Fire",
    "Martha & The Vandellas",
    "Hootie & The Blowfish",
    "Derek & The Dominos",
    "Blood, Sweat & Tears",
    "Angus & Julia Stone",
    "Tyler, The Creator",
    "Peter, Paul & Mary",
    "Simon & Garfunkel",
    "Ike & Tina Turner",
    "Kool & The Gang",
    "Belle & Sebastian",
    "Man With A Mission",
    "Above & Beyond",
    "Mumford & Sons",
    "Chase & Status",
    "Brooks & Dunn",
    "Tegan & Sara",
    "Hall & Oates",
    "Sonny & Cher",
    "Iron & Wine",
    "Of Mice & Men",
    "Sam & Dave",
    "She & Him",
    "The xx",
    "AC/DC",
    "R&B",
    "N/A",
};

static int is_ws(uint16_t ch)
{
    return ch <= 0x0020u || ch == 0x00a0u;
}

static uint16_t fold_unit(uint16_t ch)
{
    if (ch >= 'A' && ch <= 'Z')
        return (uint16_t)(ch + 32u);
    if ((ch >= 0x00c0u && ch <= 0x00d6u) || (ch >= 0x00d8u && ch <= 0x00deu))
        return (uint16_t)(ch + 32u);
    return ch;
}

static void trim_bounds(const uint16_t *text, uint32_t *start, uint32_t *end)
{
    uint32_t s = *start, e = *end;
    while (s < e && is_ws(text[s]))
        s++;
    while (e > s && is_ws(text[e - 1u]))
        e--;
    *start = s;
    *end = e;
}

static int eq_utf16_ascii_ci(const uint16_t *text, uint32_t len, const char *asc)
{
    uint32_t i = 0;
    for (; i < len && asc[i]; i++) {
        uint8_t c = (uint8_t)asc[i];
        uint16_t fc = (c >= 'A' && c <= 'Z') ? (uint16_t)(c + 32u) : (uint16_t)c;
        if (fold_unit(text[i]) != fc)
            return 0;
    }
    return i == len && asc[i] == '\0';
}

static uint32_t ascii_len(const char *s)
{
    uint32_t n = 0;
    while (s[n])
        n++;
    return n;
}

static int eq_utf16_ci(const uint16_t *a, uint32_t alen, const uint16_t *b, uint32_t blen)
{
    if (alen != blen)
        return 0;
    for (uint32_t i = 0; i < alen; i++)
        if (fold_unit(a[i]) != fold_unit(b[i]))
            return 0;
    return 1;
}

static int is_delim_or_ws(uint16_t ch)
{
    return is_ws(ch) || ch == ',' || ch == '/' || ch == '&' || ch == ';';
}

static uint32_t exception_prefix_len(const uint16_t *text, uint32_t s, uint32_t e,
                                     const struct split_user_exceptions *user)
{
    uint32_t avail = e - s;
    uint32_t best = 0;

    uint32_t builtin_count = (uint32_t)(sizeof builtin_exceptions / sizeof builtin_exceptions[0]);
    for (uint32_t i = 0; i < builtin_count; i++) {
        uint32_t len = ascii_len(builtin_exceptions[i]);
        if (len <= best || len > avail)
            continue;
        if (len < avail && !is_delim_or_ws(text[s + len]))
            continue;
        if (eq_utf16_ascii_ci(text + s, len, builtin_exceptions[i]))
            best = len;
    }

    if (user && user->pool && user->offsets) {
        for (uint32_t i = 0; i < user->count; i++) {
            uint32_t off = user->offsets[i];
            uint32_t len = user->offsets[i + 1u] - off;
            if (!len || len <= best || len > avail)
                continue;
            if (len < avail && !is_delim_or_ws(text[s + len]))
                continue;
            if (eq_utf16_ci(text + s, len, user->pool + off, len))
                best = len;
        }
    }

    return best;
}

static void push_trimmed_span(const uint16_t *text, uint32_t s, uint32_t e,
                              struct split_span *dst, uint32_t *dst_count, uint32_t cap)
{
    trim_bounds(text, &s, &e);
    if (s < e && *dst_count < cap)
        dst[(*dst_count)++] = (struct split_span){(uint16_t)s, (uint16_t)(e - s)};
}

/* Matches feature keyword at text[pos..end) and returns end of keyword+separator,
 * or 0 when absent. Skips "with" when allow_with is 0 (start of segment) so
 * artist names like "With You" stay intact. */
static uint32_t match_feature_kw(const uint16_t *text, uint32_t pos, uint32_t end, int allow_with)
{
    static const char *const kws[] = {"featuring", "feat.", "feat", "ft.", "ft", "with"};
    unsigned limit = allow_with ? 6u : 5u;
    for (unsigned k = 0; k < limit; k++) {
        uint32_t len = ascii_len(kws[k]);
        if (pos + len > end)
            continue;
        if (!eq_utf16_ascii_ci(text + pos, len, kws[k]))
            continue;
        uint32_t after = pos + len;
        if (after < end && text[after] == ':')
            after++;
        if (after < end && is_ws(text[after]))
            return after + 1u;
    }
    return 0;
}

/* Pass 1a: split "(feat. ...)" and "[ft. ...]" clauses cleanly without leaving stray ')' / ']'. */
static void split_bracketed_features(const uint16_t *text, uint32_t ts, uint32_t te,
                                     struct split_span *dst, uint32_t *dst_count, uint32_t cap)
{
    uint32_t cur = ts;
    while (cur < te) {
        uint32_t hit = cur;
        uint32_t kw_end = 0;
        uint16_t open_ch = 0, close_ch = 0;
        while (hit < te) {
            if (text[hit] == '(' || text[hit] == '[') {
                uint32_t inside = hit + 1u;
                while (inside < te && is_ws(text[inside]))
                    inside++;
                kw_end = match_feature_kw(text, inside, te, 1);
                if (kw_end) {
                    open_ch = text[hit];
                    close_ch = (open_ch == '(') ? ')' : ']';
                    break;
                }
            }
            hit++;
        }
        if (!kw_end) {
            push_trimmed_span(text, cur, te, dst, dst_count, cap);
            break;
        }
        push_trimmed_span(text, cur, hit, dst, dst_count, cap);
        uint32_t depth = 1u;
        uint32_t p = kw_end;
        while (p < te && depth > 0u) {
            if (text[p] == open_ch)
                depth++;
            else if (text[p] == close_ch)
                depth--;
            if (depth == 0u)
                break;
            p++;
        }
        push_trimmed_span(text, kw_end, p, dst, dst_count, cap);
        cur = (p < te && depth == 0u) ? (p + 1u) : te;
    }
}

/* Pass 1b: split inline word-bounded feature keywords (feat., feat, ft., ft, featuring, with). */
static void split_inline_features(const uint16_t *text, const struct split_span *src,
                                  uint32_t src_count, struct split_span *dst, uint32_t *dst_count,
                                  uint32_t cap)
{
    *dst_count = 0;
    for (uint32_t idx = 0; idx < src_count; idx++) {
        uint32_t cur = src[idx].start;
        uint32_t end = cur + src[idx].len;
        while (cur < end) {
            uint32_t hit = cur;
            uint32_t kw_end = 0;
            while (hit < end) {
                if (hit == cur) {
                    kw_end = match_feature_kw(text, hit, end, 0);
                    if (kw_end)
                        break;
                } else if (is_ws(text[hit - 1u])) {
                    kw_end = match_feature_kw(text, hit, end, 1);
                    if (kw_end)
                        break;
                }
                hit++;
            }
            if (!kw_end) {
                push_trimmed_span(text, cur, end, dst, dst_count, cap);
                break;
            }
            push_trimmed_span(text, cur, hit, dst, dst_count, cap);
            cur = kw_end;
        }
    }
}

/* Pass 2: always split on ';'. */
static void split_semicolons(const uint16_t *text, const struct split_span *src, uint32_t src_count,
                             struct split_span *dst, uint32_t *dst_count, uint32_t cap)
{
    *dst_count = 0;
    for (uint32_t idx = 0; idx < src_count; idx++) {
        uint32_t cur = src[idx].start;
        uint32_t end = cur + src[idx].len;
        uint32_t p = cur;
        while (p < end) {
            if (text[p] == ';') {
                push_trimmed_span(text, cur, p, dst, dst_count, cap);
                cur = p + 1u;
            }
            p++;
        }
        push_trimmed_span(text, cur, end, dst, dst_count, cap);
    }
}

enum stage2_delim { DELIM_COMMA, DELIM_SLASH, DELIM_AMP, DELIM_X };

static int match_delim(const uint16_t *text, uint32_t s, uint32_t i, uint32_t e,
                       enum stage2_delim kind)
{
    uint16_t ch = text[i];
    switch (kind) {
    case DELIM_COMMA:
        return ch == ',';
    case DELIM_SLASH:
        return ch == '/';
    case DELIM_AMP:
        return ch == '&' && ((i > s && is_ws(text[i - 1u])) || (i + 1u < e && is_ws(text[i + 1u])));
    case DELIM_X:
        return (ch == 'x' || ch == 'X' || ch == 0x00d7u) && i > s && is_ws(text[i - 1u]) &&
               i + 1u < e && is_ws(text[i + 1u]);
    }
    return 0;
}

static int span_has_delim(const uint16_t *text, uint32_t s, uint32_t e, enum stage2_delim kind)
{
    for (uint32_t i = s; i < e; i++)
        if (match_delim(text, s, i, e, kind))
            return 1;
    return 0;
}

static void split_stage2_pass(const uint16_t *text, const struct split_span *src,
                              uint32_t src_count, struct split_span *dst, uint32_t *dst_count,
                              uint32_t cap, enum stage2_delim kind,
                              const struct split_user_exceptions *user)
{
    *dst_count = 0;
    for (uint32_t idx = 0; idx < src_count; idx++) {
        uint32_t s = src[idx].start;
        uint32_t e = s + src[idx].len;
        if (!span_has_delim(text, s, e, kind)) {
            push_trimmed_span(text, s, e, dst, dst_count, cap);
            continue;
        }
        while (s < e) {
            trim_bounds(text, &s, &e);
            if (s >= e)
                break;
            uint32_t exc = exception_prefix_len(text, s, e, user);
            if (exc && s + exc >= e) {
                if (*dst_count < cap)
                    dst[(*dst_count)++] = (struct split_span){(uint16_t)s, (uint16_t)(e - s)};
                break;
            }
            uint32_t i = s + exc;
            while (i < e && !match_delim(text, s, i, e, kind))
                i++;
            if (i >= e) {
                push_trimmed_span(text, s, e, dst, dst_count, cap);
                break;
            }
            push_trimmed_span(text, s, i, dst, dst_count, cap);
            s = i + 1u;
        }
    }
}

uint32_t split_artist_utf16(const uint16_t *text, uint32_t units, const struct split_config *cfg,
                            struct split_span *out, uint32_t max_spans)
{
    if (!text || !units || !out || !max_spans)
        return 0;
    uint32_t ts = 0, te = units;
    trim_bounds(text, &ts, &te);
    if (ts >= te)
        return 0;

    uint32_t cap = max_spans > SPLIT_MAX_SPANS ? SPLIT_MAX_SPANS : max_spans;
    struct split_span buf_a[SPLIT_MAX_SPANS];
    struct split_span buf_b[SPLIT_MAX_SPANS];
    uint32_t cnt_a = 1u, cnt_b = 0;
    buf_a[0] = (struct split_span){(uint16_t)ts, (uint16_t)(te - ts)};

    if (!cfg || cfg->split_feat) {
        cnt_a = 0;
        split_bracketed_features(text, ts, te, buf_a, &cnt_a, cap);
        split_inline_features(text, buf_a, cnt_a, buf_b, &cnt_b, cap);
        cnt_a = cnt_b;
        for (uint32_t i = 0; i < cnt_a; i++)
            buf_a[i] = buf_b[i];
    }
    if (!cfg || cfg->split_semi) {
        split_semicolons(text, buf_a, cnt_a, buf_b, &cnt_b, cap);
        cnt_a = cnt_b;
        for (uint32_t i = 0; i < cnt_a; i++)
            buf_a[i] = buf_b[i];
    }

    const struct split_user_exceptions *user = cfg ? cfg->user_exceptions : NULL;
    if (cfg && cfg->split_comma) {
        split_stage2_pass(text, buf_a, cnt_a, buf_b, &cnt_b, cap, DELIM_COMMA, user);
        cnt_a = cnt_b;
        for (uint32_t i = 0; i < cnt_a; i++)
            buf_a[i] = buf_b[i];
    }
    if (cfg && cfg->split_slash) {
        split_stage2_pass(text, buf_a, cnt_a, buf_b, &cnt_b, cap, DELIM_SLASH, user);
        cnt_a = cnt_b;
        for (uint32_t i = 0; i < cnt_a; i++)
            buf_a[i] = buf_b[i];
    }
    if (cfg && cfg->split_amp) {
        split_stage2_pass(text, buf_a, cnt_a, buf_b, &cnt_b, cap, DELIM_AMP, user);
        cnt_a = cnt_b;
        for (uint32_t i = 0; i < cnt_a; i++)
            buf_a[i] = buf_b[i];
    }
    if (cfg && cfg->split_x) {
        split_stage2_pass(text, buf_a, cnt_a, buf_b, &cnt_b, cap, DELIM_X, user);
        cnt_a = cnt_b;
        for (uint32_t i = 0; i < cnt_a; i++)
            buf_a[i] = buf_b[i];
    }

    uint32_t kept = 0;
    for (uint32_t i = 0; i < cnt_a; i++) {
        struct split_span cur = buf_a[i];
        if (!cur.len)
            continue;
        int dup = 0;
        for (uint32_t j = 0; j < kept; j++) {
            if (eq_utf16_ci(text + cur.start, cur.len, text + out[j].start, out[j].len)) {
                dup = 1;
                break;
            }
        }
        if (!dup && kept < cap)
            out[kept++] = cur;
    }

    if (!kept) {
        out[0] = (struct split_span){(uint16_t)ts, (uint16_t)(te - ts)};
        kept = 1;
    }
    return kept;
}

void split_sort_view(const uint16_t *text, uint32_t units, const uint16_t **out_text,
                     uint32_t *out_units)
{
    static const char *const articles[] = {"the ", "an ", "a "};
    if (text) {
        for (unsigned i = 0; i < (unsigned)(sizeof articles / sizeof articles[0]); i++) {
            uint32_t alen = ascii_len(articles[i]);
            if (units > alen && eq_utf16_ascii_ci(text, alen, articles[i])) {
                uint32_t skip = alen;
                while (skip < units && is_ws(text[skip]))
                    skip++;
                if (skip < units) {
                    *out_text = text + skip;
                    *out_units = units - skip;
                    return;
                }
            }
        }
    }
    *out_text = text;
    *out_units = units;
}

static uint32_t decode_utf8_to_utf16(const uint8_t *src, uint32_t len, uint16_t *dst)
{
    uint32_t i = 0, out = 0;
    while (i < len) {
        uint8_t b0 = src[i];
        uint32_t cp = 0xfffdu;
        if (b0 < 0x80u) {
            cp = b0;
            i += 1u;
        } else if ((b0 & 0xe0u) == 0xc0u && i + 1u < len && (src[i + 1u] & 0xc0u) == 0x80u) {
            cp = ((uint32_t)(b0 & 0x1fu) << 6) | (uint32_t)(src[i + 1u] & 0x3fu);
            if (cp < 0x80u)
                cp = 0xfffdu;
            i += 2u;
        } else if ((b0 & 0xf0u) == 0xe0u && i + 2u < len && (src[i + 1u] & 0xc0u) == 0x80u &&
                   (src[i + 2u] & 0xc0u) == 0x80u) {
            cp = ((uint32_t)(b0 & 0x0fu) << 12) | ((uint32_t)(src[i + 1u] & 0x3fu) << 6) |
                 (uint32_t)(src[i + 2u] & 0x3fu);
            if (cp < 0x800u || (cp >= 0xd800u && cp <= 0xdfffu))
                cp = 0xfffdu;
            i += 3u;
        } else if ((b0 & 0xf8u) == 0xf0u && i + 3u < len && (src[i + 1u] & 0xc0u) == 0x80u &&
                   (src[i + 2u] & 0xc0u) == 0x80u && (src[i + 3u] & 0xc0u) == 0x80u) {
            cp = ((uint32_t)(b0 & 0x07u) << 18) | ((uint32_t)(src[i + 1u] & 0x3fu) << 12) |
                 ((uint32_t)(src[i + 2u] & 0x3fu) << 6) | (uint32_t)(src[i + 3u] & 0x3fu);
            if (cp < 0x10000u || cp > 0x10ffffu)
                cp = 0xfffdu;
            i += 4u;
        } else {
            i++;
        }
        if (cp <= 0xffffu) {
            if (dst)
                dst[out] = (uint16_t)cp;
            out++;
        } else {
            cp -= 0x10000u;
            if (dst) {
                dst[out] = (uint16_t)(0xd800u + (cp >> 10));
                dst[out + 1u] = (uint16_t)(0xdc00u + (cp & 0x3ffu));
            }
            out += 2u;
        }
    }
    return out;
}

static uint32_t scan_exception_lines(const uint8_t *bytes, uint32_t len, uint16_t *pool,
                                     uint32_t *offsets)
{
    uint32_t pos = 0, count = 0, total_units = 0;
    if (len >= 3u && bytes[0] == 0xefu && bytes[1] == 0xbbu && bytes[2] == 0xbfu)
        pos = 3u;
    if (offsets)
        offsets[0] = 0;

    while (pos < len && count < SPLIT_MAX_USER_EXCEPTIONS) {
        uint32_t line_end = pos;
        while (line_end < len && bytes[line_end] != '\n' && bytes[line_end] != '\r')
            line_end++;
        uint32_t s = pos, e = line_end;
        while (s < e && bytes[s] <= 0x20u)
            s++;
        while (e > s && bytes[e - 1u] <= 0x20u)
            e--;
        if (s < e && bytes[s] != '#') {
            uint32_t units = decode_utf8_to_utf16(bytes + s, e - s, pool ? pool + total_units : NULL);
            if (units) {
                total_units += units;
                count++;
                if (offsets)
                    offsets[count] = total_units;
            }
        }
        pos = line_end;
        if (pos < len && bytes[pos] == '\r')
            pos++;
        if (pos < len && bytes[pos] == '\n')
            pos++;
    }
    return count;
}

int split_exceptions_parse_utf8(const uint8_t *bytes, uint32_t len,
                                struct split_user_exceptions *out, split_alloc_fn alloc_fn,
                                split_free_fn free_fn, void *alloc_ctx)
{
    if (!out)
        return 0;
    *out = (struct split_user_exceptions){0};
    if (!bytes || !len || !alloc_fn)
        return 1;
    if (len > SPLIT_EXCEPTIONS_FILE_CAP)
        len = SPLIT_EXCEPTIONS_FILE_CAP;

    uint32_t count = scan_exception_lines(bytes, len, NULL, NULL);
    if (!count)
        return 1;

    uint32_t *offsets = alloc_fn(alloc_ctx, (count + 1u) * (uint32_t)sizeof(*offsets));
    if (!offsets)
        return 0;
    scan_exception_lines(bytes, len, NULL, offsets);
    uint32_t total_units = offsets[count];
    uint16_t *pool = alloc_fn(alloc_ctx, total_units * (uint32_t)sizeof(*pool));
    if (!pool) {
        if (free_fn)
            free_fn(alloc_ctx, offsets);
        return 0;
    }
    scan_exception_lines(bytes, len, pool, offsets);
    out->pool = pool;
    out->offsets = offsets;
    out->count = count;
    return 1;
}

void split_exceptions_free(struct split_user_exceptions *exc, split_free_fn free_fn,
                           void *alloc_ctx)
{
    if (!exc || !free_fn)
        return;
    free_fn(alloc_ctx, exc->pool);
    free_fn(alloc_ctx, exc->offsets);
    *exc = (struct split_user_exceptions){0};
}
