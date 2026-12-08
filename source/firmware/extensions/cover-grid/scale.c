/* SPDX-License-Identifier: GPL-3.0-only */

#include "scale.h"

/* The CPU has no divider. Each output pixel covers 1, 2 or 3 source pixels per
 * axis, so the filter divides by 1..9; this 16.16 reciprocal rounds
 * exactly for every channel sum it can see (at most 9 * 63). */
static inline uint32_t divide_rounded(uint32_t sum, uint32_t n)
{
    if (n <= 1u)
        return sum;
    static const uint16_t reciprocal[10] = {0,     0,     32768, 21846, 16384,
                                            13108, 10923, 9363,  8192,  7282};
    return (sum + n / 2) * reciprocal[n] >> 16;
}

/* RGB565 spread so that nine pixels sum without carries: blue in bits 0-10,
 * red in 11-20 and green from 21. */
static inline uint32_t spread(uint32_t pixel)
{
    return (pixel | pixel << 16) & 0x07e0f81fu;
}

void scale_init(struct scale *scale, int size)
{
    if (size > SCALE_MAX)
        size = SCALE_MAX;
    for (int i = 0; i < size; i++) {
        uint32_t first = (uint32_t)(i * SCALE_SOURCE / size);
        uint32_t end = (uint32_t)(((i + 1) * SCALE_SOURCE + size - 1) / size);
        if (end > SCALE_SOURCE)
            end = SCALE_SOURCE;
        uint32_t span = end > first ? end - first : 1u;
        if (span > 3u)
            span = 3u;
        scale->first[i] = (uint8_t)first;
        scale->span[i] = (uint8_t)span;
    }
}

void scale_row(uint16_t *out, const struct scale *scale, const uint8_t *pixels,
               uint32_t row_bytes, int y, int x0, int x1)
{
    const uint8_t *first = scale->first, *span = scale->span;
    uint32_t sy = span[y];
    const uint16_t *row0 = (const uint16_t *)(pixels + first[y] * row_bytes);
    const uint16_t *row1 = sy >= 2u ? (const uint16_t *)((const uint8_t *)row0 + row_bytes) : row0;
    const uint16_t *row2 = sy >= 3u ? (const uint16_t *)((const uint8_t *)row1 + row_bytes) : row1;
    for (int x = x0; x < x1; x++) {
        int c = first[x];
        uint32_t sx = span[x];
        uint32_t sum = spread(row0[c]);
        if (sx >= 2u)
            sum += spread(row0[c + 1]);
        if (sx >= 3u)
            sum += spread(row0[c + 2]);
        if (sy >= 2u) {
            sum += spread(row1[c]);
            if (sx >= 2u)
                sum += spread(row1[c + 1]);
            if (sx >= 3u)
                sum += spread(row1[c + 2]);
        }
        if (sy >= 3u) {
            sum += spread(row2[c]);
            if (sx >= 2u)
                sum += spread(row2[c + 1]);
            if (sx >= 3u)
                sum += spread(row2[c + 2]);
        }
        uint32_t n = sy * sx;
        *out++ = (uint16_t)(divide_rounded(sum >> 11 & 0x3ff, n) << 11 |
                            divide_rounded(sum >> 21, n) << 5 | divide_rounded(sum & 0x7ff, n));
    }
}
