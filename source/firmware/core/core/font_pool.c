/* SPDX-License-Identifier: GPL-3.0-only */

/* Leak-free 12-slot FreeType FontFilePool (install-time patches).
 *
 * RetailOS 2.0.5's FontFilePool (0x08adfeb8) has only 3 slots, two of which
 * stay permanently occupied by ROM Helvetica.ttf and HelveticaBold.ttf.
 * When a custom font family has both Regular and Bold TTFs on FAT32, the
 * second file finds all 3 slots full. Apple's FontFilePool_Open (0x08193244)
 * opens the TTF via FT_New_Face BEFORE checking for a free slot and returns
 * -1 without calling FT_Done_Face, leaking one EBS RTFS file descriptor on
 * every draw until all 64 descriptors are exhausted (error 0x34 / EMFILE).
 *
 * Install-time PATCH_POINTER redirects FontFilePool_Get (+0x10) and
 * FontFilePool_Close (+0x3c) to our 12-slot table from boot, and PATCH_CALL
 * redirects both FontFilePool_Open call sites to core_font_pool_open, which
 * checks for a free slot before opening and guards Volume 0 opens during USB
 * disk mode. */

#include "osos-2.0.5.h"
#include "patch.h"
#include "rv_api.h"
#include <stddef.h>
#include <stdint.h>

#define FONT_POOL_SLOTS 12u

struct font_pool_entry {
    void *vtable;
    const char *path;
    void *ft_face;
    uint32_t refcount;
};

struct font_pool_entry *core_font_pool_slots[FONT_POOL_SLOTS];

static int paths_equal(const char *a, const char *b)
{
    if (!a || !b)
        return 0;
    while (*a && *a == *b) {
        a++;
        b++;
    }
    return *a == *b;
}

static int disk_mode_pending_or_active(void)
{
    return App && (RV_FIELD(App, App_disk_mode_requested, uint8_t) ||
                   RV_FIELD(App, App_in_disk_mode, uint8_t));
}

PATCH_ARM int core_font_pool_open(const char *path)
{
    if (!path || !path[0])
        return -1;

    uint32_t free_idx = FONT_POOL_SLOTS;
    for (uint32_t i = 0; i < FONT_POOL_SLOTS; i++) {
        struct font_pool_entry *e = core_font_pool_slots[i];
        if (!e) {
            if (free_idx == FONT_POOL_SLOTS)
                free_idx = i;
            continue;
        }
        if (paths_equal(e->path, path)) {
            e->refcount++;
            return (int)i;
        }
    }

    if (free_idx == FONT_POOL_SLOTS)
        return -1;

    /* Never open new Volume 0 (FAT32) font files while USB disk mode is pending/active. */
    if (path[0] == '0' && path[1] == ':' && disk_mode_pending_or_active())
        return -1;

    struct font_pool_entry *raw = (struct font_pool_entry *)Runtime_OperatorNew(sizeof(*raw));
    if (!raw)
        return -1;

    struct font_pool_entry *entry =
        (struct font_pool_entry *)FontFilePoolEntry_Create(raw, path);
    if (!entry || entry->refcount == 0) {
        if (entry) {
            FontFilePoolEntry_Destroy(entry);
            Runtime_OperatorDelete(entry);
        }
        return -1;
    }

    core_font_pool_slots[free_idx] = entry;
    return (int)free_idx;
}

PATCH_POINTER(SITE_FontFilePool_Get_Slots_word, ADDR_FontFilePool_Slots, core_font_pool_slots);
PATCH_POINTER(SITE_FontFilePool_Close_Slots_word, ADDR_FontFilePool_Slots, core_font_pool_slots);
PATCH_CALL(SITE_FontFilePool_Open_ensure_call, ADDR_FontFilePool_Open, core_font_pool_open);
PATCH_CALL(SITE_FontFilePool_Open_init_call, ADDR_FontFilePool_Open, core_font_pool_open);
