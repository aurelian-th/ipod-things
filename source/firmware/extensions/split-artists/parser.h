/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef SPLIT_ARTISTS_PARSER_H
#define SPLIT_ARTISTS_PARSER_H

#include <stdint.h>

enum {
    SPLIT_MAX_SPANS = 16,
    SPLIT_MAX_USER_EXCEPTIONS = 128,
    SPLIT_EXCEPTIONS_FILE_CAP = 4096,
};

struct split_span {
    uint16_t start;
    uint16_t len;
};

struct split_user_exceptions {
    uint16_t *pool;
    uint32_t *offsets; /* count + 1 elements */
    uint32_t count;
};

struct split_config {
    uint8_t split_semi;
    uint8_t split_feat;
    uint8_t split_amp;
    uint8_t split_slash;
    uint8_t split_comma;
    uint8_t split_x;
    const struct split_user_exceptions *user_exceptions;
};

typedef void *(*split_alloc_fn)(void *ctx, uint32_t bytes);
typedef void (*split_free_fn)(void *ctx, void *ptr);

/* Splits UTF-16LE artist text into unique non-empty spans using two-stage
 * delimiter matching and built-in/user band allowlists. Zero heap allocations.
 * Returns the number of spans written (at most max_spans). */
uint32_t split_artist_utf16(const uint16_t *text, uint32_t units, const struct split_config *cfg,
                            struct split_span *out, uint32_t max_spans);

/* Skips leading articles ("The ", "A ", "An ") when non-empty text follows. */
void split_sort_view(const uint16_t *text, uint32_t units, const uint16_t **out_text,
                     uint32_t *out_units);

/* Parses UTF-8 exceptions.txt bytes (one entry per line, # comments allowed).
 * Returns 1 on success (including empty list), 0 on allocation failure. */
int split_exceptions_parse_utf8(const uint8_t *bytes, uint32_t len,
                                struct split_user_exceptions *out, split_alloc_fn alloc_fn,
                                split_free_fn free_fn, void *alloc_ctx);

void split_exceptions_free(struct split_user_exceptions *exc, split_free_fn free_fn,
                           void *alloc_ctx);

#endif
