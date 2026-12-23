/* SPDX-License-Identifier: GPL-3.0-only */

/* Phase 2 artwork acceleration: dynamic RAM LRU cover cache.
 *
 * RetailOS 2.0.5 loads album covers through two paths:
 *   1. Primary path (Now Playing, Cover Flow, Albums/Lists): ImagePresentation
 *      constructs a ThumbReader (vtable 0x0898c850) and calls its ReadRaw
 *      vtable slot (ThumbReader_ReadRaw, 0x0812cb28) to read the RGB565
 *      thumbnail from the .ithmb file. On a RAM LRU cache hit, we copy the
 *      cached pixels directly into dst, advance ThumbReader.cur_offset, and
 *      return byte_count with zero disk I/O (~40 us vs ~15 ms on Flash).
 *   2. Legacy/fallback path (Main Menu previews and synchronous views):
 *      ArtworkThumb_Load (0x080f33a4) loads a BMap header plus RGB565 pixels.
 *      On a hit we allocate the Apple pixel block identically to stock and
 *      copy the cached BMap directly; on a miss we release the lock before
 *      calling stock Apple I/O and populate the cache afterward.
 *
 * Concurrency & RAM discipline:
 *   - Lock is held only for short RAM lookups/copies/inserts, NEVER across
 *     blocking disk I/O (core_next_call). An eviction generation counter
 *     prevents stale in-flight misses from inserting after an eviction.
 *   - Zero bytes allocated until artwork is loaded.
 *   - Dynamic budget scales from MainHeap free bytes (up to 3.5 MiB when
 *     >= 12 MiB free; 1.5 MiB for 8..12 MiB; 512 KiB for 5..8 MiB; 0 below
 *     5 MiB) and never allocates if MainHeap free would drop below 4 MiB.
 *   - Automatically evicts all cached covers before .eapp game launch
 *     (EAppBlocks_Acquire_call) and USB Disk Mode. */

#include "artwork_cache.h"
#include "hooks/sites.h"
#include "osos-2.0.5.h"
#include "patch.h"
#include "power_gov.h"
#include "rv_api.h"
#include "settings.h"
#include "storage.h"
#include <stddef.h>

#define CACHE_SLOTS 160u
#define BMAP_HDR_BYTES 28u
#define MAX_THUMB_BYTES (256u * 1024u) /* covers up to 320x320 RGB565 (200 KiB) */
#define MIN_FREE_HEAP_FLOOR (4u * 1024u * 1024u)

/* Tag bits separating ThumbReader and ArtworkThumb_Load keys in the shared LRU. */
#define TAG_THUMB_READER 0x5452u
#define TAG_ARTWORK_LOAD 0x4154u

struct cache_entry {
    uint32_t key_a;      /* artwork_id (ThumbReader) or file_id (ArtworkThumb_Load) */
    uint32_t key_b;      /* (format_slot/id << 16) | TAG_* */
    uint32_t offset;     /* .ithmb file byte offset */
    uint32_t data_bytes; /* exact byte count stored in `data` */
    uint32_t lru;
    uint8_t *data;
};

static struct cache_entry cache[CACHE_SLOTS];

static uint8_t cache_enabled;
static uint8_t hooks_bound;
static volatile uint8_t lock_busy;
static volatile uint8_t pending_evict;
static volatile uint32_t evict_gen;

static uint32_t lru_clock;
static uint32_t used_bytes;
static uint32_t used_slots;
static uint32_t stat_hits;
static uint32_t stat_misses;
static uint32_t stat_evictions;

/* ARM-mode CPSR IRQ mask helper for single-core RTOS non-blocking try-lock. */
PATCH_ARM __attribute__((noinline)) static uint32_t irq_save(void)
{
    uint32_t cpsr;
    __asm__ volatile("mrs %0, cpsr\n"
                     "orr r1, %0, #0x80\n"
                     "msr cpsr_c, r1\n"
                     : "=r"(cpsr)
                     :
                     : "r1", "memory");
    return cpsr;
}

PATCH_ARM __attribute__((noinline)) static void irq_restore(uint32_t cpsr)
{
    __asm__ volatile("msr cpsr_c, %0\n" : : "r"(cpsr) : "memory");
}

static int try_acquire(void)
{
    uint32_t cpsr = irq_save();
    int got = !lock_busy;
    if (got)
        lock_busy = 1;
    irq_restore(cpsr);
    return got;
}

/* ARM926EJ-S write-back D-cache clean so MBX GPU and LCD DMA read updated
 * RGB565 cover pixels from SDRAM rather than stale cache lines. */
PATCH_ARM __attribute__((noinline)) static void dcache_clean_range(const void *addr, uint32_t bytes)
{
#ifdef __arm__
    uintptr_t p = (uintptr_t)addr & ~31u;
    uintptr_t end = (uintptr_t)addr + bytes;
    while (p < end) {
        __asm__ volatile("mcr p15, 0, %0, c7, c10, 1" : : "r"(p) : "memory");
        p += 32u;
    }
    __asm__ volatile("mcr p15, 0, %0, c7, c10, 4" : : "r"(0) : "memory");
#else
    (void)addr;
    (void)bytes;
#endif
}

/* ARM-mode 32-byte burst copy for RAM LRU artwork hits (~2x faster than Thumb). */
PATCH_ARM static void fast_copy(void *dst, const void *src, uint32_t bytes)
{
    if (((uintptr_t)dst & 3u) == 0 && ((uintptr_t)src & 3u) == 0) {
        uint32_t *d = (uint32_t *)dst;
        const uint32_t *s = (const uint32_t *)src;
        uint32_t words = bytes >> 2;
        while (words >= 8) {
            uint32_t w0 = s[0], w1 = s[1], w2 = s[2], w3 = s[3];
            uint32_t w4 = s[4], w5 = s[5], w6 = s[6], w7 = s[7];
            d[0] = w0;
            d[1] = w1;
            d[2] = w2;
            d[3] = w3;
            d[4] = w4;
            d[5] = w5;
            d[6] = w6;
            d[7] = w7;
            d += 8;
            s += 8;
            words -= 8;
        }
        while (words--)
            *d++ = *s++;
        bytes &= 3u;
        dst = d;
        src = s;
    }
    uint8_t *db = (uint8_t *)dst;
    const uint8_t *sb = (const uint8_t *)src;
    while (bytes--)
        *db++ = *sb++;
}

static uint32_t compute_budget_bytes(void)
{
    if (!MainHeap)
        return 0;
    uint32_t free_now = RV_FIELD(MainHeap, MainHeap_free_bytes, uint32_t);
    uint32_t total_avail = free_now + used_bytes;
    int flash = core_storage_effective_is_flash(ATA_Identify);
    if (total_avail >= 12u * 1024u * 1024u)
        return flash ? (4096u * 1024u) : (3584u * 1024u); /* 4 MiB Flash (~128 covers) / 3.5 MiB HDD */
    if (total_avail >= 8u * 1024u * 1024u)
        return 1536u * 1024u; /* 1.5 MiB (~48 covers) */
    if (total_avail >= 5u * 1024u * 1024u)
        return 512u * 1024u; /* 512 KiB (~16 covers) */
    return 0;
}

static void evict_all_locked(void)
{
    evict_gen++;
    for (uint32_t i = 0; i < CACHE_SLOTS; i++) {
        if (!cache[i].data)
            continue;
        Runtime_OperatorDelete(cache[i].data);
        cache[i].data = NULL;
        cache[i].key_a = 0;
        cache[i].key_b = 0;
        cache[i].offset = 0;
        cache[i].data_bytes = 0;
        cache[i].lru = 0;
    }
    used_bytes = 0;
    used_slots = 0;
}

static void release_lock(void)
{
    for (;;) {
        uint32_t cpsr = irq_save();
        if (pending_evict) {
            pending_evict = 0;
            irq_restore(cpsr);
            evict_all_locked();
            continue;
        }
        lock_busy = 0;
        irq_restore(cpsr);
        return;
    }
}

void core_artwork_cache_close_handles(void)
{
    /* No persistent .ithmb FileHandles are held open. */
}

void core_artwork_cache_evict_all(void)
{
    uint32_t cpsr = irq_save();
    if (lock_busy) {
        pending_evict = 1;
        evict_gen++;
        irq_restore(cpsr);
        return;
    }
    lock_busy = 1;
    irq_restore(cpsr);
    evict_all_locked();
    release_lock();
}

/* Allocates the Apple thumbnail pixel block identically to ArtworkThumb_Load
 * (0x080f3424..0x080f34a4) so ArtworkThumb_Destroy frees it cleanly. */
static uint8_t *alloc_thumb_bmap(uint8_t *view, void *alloc, uint32_t pixel_bytes)
{
    void *raw = NULL;
    uint8_t used_custom = 0;
    if (alloc) {
        raw = ArtworkAlloc_A(alloc, (int)(pixel_bytes + 44u), 0, 1);
        if (raw) {
            used_custom = 1;
            RV_FIELD(view, ArtworkThumbView_alloc, void *) = alloc;
        }
    }
    if (!raw) {
        raw = RV_FIELD(view, ArtworkThumbView_raw_buf, void *);
        if (!raw) {
            raw = ArtworkAlloc_B((int)(pixel_bytes + 44u), 1);
            if (!raw)
                return NULL;
        }
    }
    RV_FIELD(view, ArtworkThumbView_raw_buf, void *) = raw;
    RV_FIELD(view, ArtworkThumbView_custom_alloc, uint8_t) = used_custom;
    uint32_t aligned = (((uint32_t)(uintptr_t)raw + 43u) & ~15u) - BMAP_HDR_BYTES;
    return (uint8_t *)(uintptr_t)aligned;
}

static struct cache_entry *cache_lookup(uint32_t key_a, uint32_t key_b, uint32_t offset,
                                        uint32_t max_bytes)
{
    for (uint32_t i = 0; i < CACHE_SLOTS; i++) {
        if (cache[i].data && cache[i].key_a == key_a && cache[i].key_b == key_b &&
            cache[i].offset == offset && cache[i].data_bytes <= max_bytes) {
            cache[i].lru = ++lru_clock;
            return &cache[i];
        }
    }
    return NULL;
}

static int evict_one_lru(void)
{
    int victim = -1;
    uint32_t oldest = 0xffffffffu;
    for (uint32_t i = 0; i < CACHE_SLOTS; i++) {
        if (cache[i].data && cache[i].lru <= oldest) {
            oldest = cache[i].lru;
            victim = (int)i;
        }
    }
    if (victim < 0)
        return 0;
    used_bytes -= cache[victim].data_bytes;
    used_slots--;
    stat_evictions++;
    Runtime_OperatorDelete(cache[victim].data);
    cache[victim].data = NULL;
    return 1;
}

static void cache_insert(uint32_t key_a, uint32_t key_b, uint32_t offset, uint32_t data_bytes,
                         const uint8_t *src)
{
    uint32_t budget = compute_budget_bytes();
    if (!budget || !data_bytes || data_bytes > budget)
        return;

    /* Avoid duplicate entries for the same key. */
    for (uint32_t i = 0; i < CACHE_SLOTS; i++) {
        if (cache[i].data && cache[i].key_a == key_a && cache[i].key_b == key_b &&
            cache[i].offset == offset) {
            cache[i].lru = ++lru_clock;
            return;
        }
    }

    while (used_bytes + data_bytes > budget || used_slots >= CACHE_SLOTS) {
        if (!evict_one_lru())
            return;
    }

    uint32_t free_now = MainHeap ? RV_FIELD(MainHeap, MainHeap_free_bytes, uint32_t) : 0;
    while (free_now < MIN_FREE_HEAP_FLOOR + data_bytes) {
        if (!evict_one_lru())
            return;
        free_now = RV_FIELD(MainHeap, MainHeap_free_bytes, uint32_t);
    }

    int slot = -1;
    for (uint32_t i = 0; i < CACHE_SLOTS; i++) {
        if (!cache[i].data) {
            slot = (int)i;
            break;
        }
    }
    if (slot < 0)
        return;

    uint8_t *copy = Runtime_OperatorNew(data_bytes);
    if (!copy)
        return;
    fast_copy(copy, src, data_bytes);
    cache[slot].key_a = key_a;
    cache[slot].key_b = key_b;
    cache[slot].offset = offset;
    cache[slot].data_bytes = data_bytes;
    cache[slot].lru = ++lru_clock;
    cache[slot].data = copy;
    used_bytes += data_bytes;
    used_slots++;
}

/* Primary ImagePresentation artwork read hook (Now Playing, Cover Flow, Lists). */
static uint32_t on_thumb_reader_read_raw(uint32_t reader_addr, uint32_t byte_count,
                                         uint32_t dst_addr, const struct core_next *next)
{
    uint8_t *reader = (uint8_t *)(uintptr_t)reader_addr;
    uint8_t *dst = (uint8_t *)(uintptr_t)dst_addr;
    if (!cache_enabled || !reader || !dst || !byte_count)
        return core_next_call(next, reader_addr, byte_count, dst_addr, 0);

    uint32_t cur_off = RV_FIELD(reader, ThumbReader_cur_offset, uint32_t);
    uint32_t chunk_count = RV_FIELD(reader, ThumbReader_chunk_count, uint32_t);
    if (cur_off != 0 || chunk_count != 1u)
        return core_next_call(next, reader_addr, byte_count, dst_addr, 0);

    uint32_t artwork_id = RV_FIELD(reader, ThumbReader_artwork_id, uint32_t);
    if (!artwork_id)
        return core_next_call(next, reader_addr, byte_count, dst_addr, 0);

    void *chunks = reader + ThumbReader_chunks;
    uint32_t chunk_size = ChunkList_GetSize(chunks, 0);
    if (!chunk_size || chunk_size > MAX_THUMB_BYTES || byte_count < chunk_size)
        return core_next_call(next, reader_addr, byte_count, dst_addr, 0);

    uint32_t file_off = ChunkList_GetOffset(chunks, 0);
    /* Bypass foldersync virtual AMARK streams (0x7xxxxxxx): foldersync has its
     * own cache and reassigns synthetic artwork IDs / DRAM blocks on rescan. */
    if ((file_off & 0xf0000000u) == 0x70000000u)
        return core_next_call(next, reader_addr, byte_count, dst_addr, 0);
    /* Key by (artwork_id, file_off, chunk_size) instead of format_slot so covers
     * cached by Cover Flow are instant RAM hits in Now Playing too. */
    uint32_t key_b = (((chunk_size >> 4) & 0xffffu) << 16) | TAG_THUMB_READER;

    uint32_t gen = 0;
    if (try_acquire()) {
        struct cache_entry *hit = cache_lookup(artwork_id, key_b, file_off, byte_count);
        if (hit && hit->data_bytes == chunk_size) {
            uint32_t n = hit->data_bytes;
            fast_copy(dst, hit->data, n);
            dcache_clean_range(dst, n);
            RV_FIELD(reader, ThumbReader_cur_offset, uint32_t) = cur_off + n;
            stat_hits++;
            release_lock();
            return n;
        }
        stat_misses++;
        gen = evict_gen;
        release_lock();
    } else {
        return core_next_call(next, reader_addr, byte_count, dst_addr, 0);
    }

    /* Boost CPU to 216 MHz during blocking .ithmb read + Now Playing render. */
    core_power_gov_boost();
    /* Perform blocking disk I/O without holding lock_busy. */
    uint32_t got = core_next_call(next, reader_addr, byte_count, dst_addr, 0);
    if (got == chunk_size && got <= byte_count && got <= MAX_THUMB_BYTES && cache_enabled &&
        try_acquire()) {
        if (cache_enabled && evict_gen == gen && !pending_evict)
            cache_insert(artwork_id, key_b, file_off, got, dst);
        release_lock();
    }
    return got;
}

/* Legacy/fallback synchronous ArtworkThumb_Load hook (Main Menu previews, etc.). */
static uint32_t on_artwork_thumb_load(uint32_t view_addr, uint32_t alloc_addr,
                                      const struct core_next *next)
{
    uint8_t *view = (uint8_t *)(uintptr_t)view_addr;
    void *alloc = (void *)(uintptr_t)alloc_addr;

    if (!view || RV_FIELD(view, ArtworkThumbView_bmap, void *) != NULL)
        return core_next_call(next, view_addr, alloc_addr, 0, 0);

    uint8_t *meta = RV_FIELD(view, ArtworkThumbView_thumb, uint8_t *);
    if (!meta)
        return core_next_call(next, view_addr, alloc_addr, 0, 0);

    uint32_t offset = RV_FIELD(meta, ArtworkThumb_offset, uint32_t);
    uint32_t pixel_bytes = RV_FIELD(meta, ArtworkThumb_size, uint32_t);
    uint32_t file_id = RV_FIELD(meta, ArtworkThumb_file, uint32_t);
    int16_t format_id = RV_FIELD(view, ArtworkThumbView_format, int16_t);
    uint32_t total_bytes = BMAP_HDR_BYTES + pixel_bytes;

    if (!cache_enabled || !file_id || !pixel_bytes || pixel_bytes > MAX_THUMB_BYTES)
        return core_next_call(next, view_addr, alloc_addr, 0, 0);

    uint32_t key_b = (((uint32_t)(uint16_t)format_id) << 16) | TAG_ARTWORK_LOAD;

    uint32_t gen = 0;
    if (try_acquire()) {
        struct cache_entry *hit = cache_lookup(file_id, key_b, offset, total_bytes);
        if (hit && hit->data_bytes == total_bytes) {
            uint8_t *bmap = alloc_thumb_bmap(view, alloc, pixel_bytes);
            if (bmap) {
                fast_copy(bmap, hit->data, total_bytes);
                dcache_clean_range(bmap, total_bytes);
                RV_FIELD(view, ArtworkThumbView_bmap, void *) = bmap;
                stat_hits++;
                release_lock();
                return 0;
            }
        }
        stat_misses++;
        gen = evict_gen;
        release_lock();
    } else {
        return core_next_call(next, view_addr, alloc_addr, 0, 0);
    }

    /* Boost CPU to 216 MHz during blocking .ithmb load. */
    core_power_gov_boost();
    /* Stock Apple ArtworkThumb_Load without holding lock_busy during disk I/O. */
    uint32_t result = core_next_call(next, view_addr, alloc_addr, 0, 0);
    uint8_t *bmap = RV_FIELD(view, ArtworkThumbView_bmap, uint8_t *);
    if (bmap && ((const uint16_t *)bmap)[0] == 0x0565u &&
        ((const uint32_t *)bmap)[6] == pixel_bytes && cache_enabled && try_acquire()) {
        if (cache_enabled && evict_gen == gen && !pending_evict)
            cache_insert(file_id, key_b, offset, total_bytes, bmap);
        release_lock();
    }
    return result;
}

static uint32_t on_eapp_acquire(uint32_t manager, const struct core_next *next)
{
    core_artwork_cache_evict_all();
    return core_next_call(next, manager, 0, 0, 0);
}

static uint32_t on_disk_mode(uint32_t app, const struct core_next *next)
{
    /* DiskClient_Yield runs on the SCSI task under StorageArbiter's mutex.
     * Never call Runtime_OperatorDelete (MainHeap mutex) here — that risks a
     * lock-order inversion stalling USB handoff before HardwareEvent_Post.
     * Flag pending_evict under irq_save; on_disk_mode_exit / next lock release
     * frees the cached buffers safely on the UI task. */
    uint32_t cpsr = irq_save();
    pending_evict = 1;
    evict_gen++;
    irq_restore(cpsr);
    return core_next_call(next, app, 0, 0, 0);
}

static uint32_t on_disk_mode_exit(const struct core_next *next)
{
    core_artwork_cache_evict_all();
    return core_next_call(next, 0, 0, 0, 0);
}

static const struct core_hook cache_hooks[] = {
    {CORE_SITE_ThumbReader_ReadRaw_slot, CORE_HOOK_FILTER, 0, on_thumb_reader_read_raw},
    {CORE_SITE_ArtworkThumb_Load_entry, CORE_HOOK_FILTER, 0, on_artwork_thumb_load},
    {CORE_SITE_EAppBlocks_Acquire_call, CORE_HOOK_FILTER, 0, on_eapp_acquire},
    {CORE_SITE_DiskClient_Yield_slot, CORE_HOOK_FILTER, 0, on_disk_mode},
    {CORE_SITE_DiskModeExit_PopToMainScreen_call, CORE_HOOK_FILTER, 0, on_disk_mode_exit},
};

void core_artwork_cache_set_enabled(int enabled)
{
    cache_enabled = enabled ? 1 : 0;
    if (!cache_enabled) {
        core_artwork_cache_evict_all();
        return;
    }
    if (!hooks_bound) {
        for (uint32_t i = 0; i < sizeof cache_hooks / sizeof cache_hooks[0]; i++)
            core_hook_bind(&cache_hooks[i]);
        hooks_bound = 1;
    }
}

int core_artwork_cache_enabled(void)
{
    return cache_enabled;
}

void core_artwork_cache_get_stats(struct core_artwork_cache_stats *out)
{
    if (!out)
        return;
    out->hits = stat_hits;
    out->misses = stat_misses;
    out->handle_hits = 0;
    out->evictions = stat_evictions;
    out->slots_used = used_slots;
    out->bytes_used = used_bytes;
    out->budget_bytes = cache_enabled ? compute_budget_bytes() : 0;
    out->handles_open = 0;
}

void core_artwork_cache_init(void)
{
    int enabled = core_settings_get_int(CORE_SETTINGS_OWNER_CORE, CORE_KEY_ARTWORK_CACHE, 1) != 0;
    core_artwork_cache_set_enabled(enabled);
}
