/* SPDX-License-Identifier: GPL-3.0-only */
/* Fix Apple's FAT32 long-filename sector-straddle bug: when non-ASCII LFN entries
 * span two sectors, Apple advances dst by 13 * count (1 byte/char) and overwrites
 * trailing UTF-8 bytes from the first sector. Continue at the exact pointer
 * returned by FAT_LfnConv instead. */

#include "foldersync.h"

char *fs_hook_lfn_batch(void *ctx, const uint32_t *st, char *dst, const void *next)
{
    uint32_t n = st[0], idx = st[1], n1;
    uint8_t *sec;
    char *p;
    (void)next;
    dst[0] = 0;
    if (!n) return dst;
    sec = FAT_SectorGet(ctx, st[3]);
    if (!sec) return dst;
    n1 = (n > idx + 1u) ? (idx + 1u) : n;
    p = FAT_LfnConv(dst, 256, sec + 24u + (idx << 5), (int)n1);
    FAT_SectorPut(sec, 0);
    if (n1 < n && st[4]) {
        sec = FAT_SectorGet(ctx, st[4]);
        if (sec) {
            FAT_LfnConv(p, 256 - (int)(p - dst), sec + 0x1f8u, (int)(n - n1));
            FAT_SectorPut(sec, 0);
            fs_stats.lfn_rebuilt++;
        }
    }
    return dst;
}
