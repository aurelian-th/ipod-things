/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef FOLDERSYNC_H
#define FOLDERSYNC_H

#include <stddef.h>
#include <stdint.h>

#ifndef FOLDERSYNC_HOST_TEST
#include "osos-2.0.5.h"
#include "rv_api.h"
#include "rv_menus.h"
#include "rv_sites.h"
#endif

#include "libsync.h"

/* Extension data paths on the iPod FAT32 volume. */
#define FS_DATA_DIR_UNIX  "/Revision/Data/Extensions/foldersync"
#define FS_ARTDB_FILE     "Revision\\Data\\Extensions\\foldersync\\covers.db"
#define FS_ARTDB_TMP      "Revision\\Data\\Extensions\\foldersync\\covers.tmp"
#define FS_ARTDB_NEW      "Revision\\Data\\Extensions\\foldersync\\covers.db.new"
#define FS_ARTDB_OLD      "Revision\\Data\\Extensions\\foldersync\\covers.db.old"

/* Four stock RGB565 cover formats stored per album block in covers.db:
 * 1055 (128x128), 1060 (320x320), 1061 (55x55), 1068 (128x128). */
#define FS_ARTDB_BLOCK    (128u * 256u + 320u * 640u + 55u * 112u + 128u * 256u)

/* S5L8702 SDRAM region [0x08000000, 0x0c000000) (64 MiB). */
#define FS_DRAM_BASE      0x08000000u
#define FS_IS_DRAM(ptr)   ((((uintptr_t)(ptr)) >> 26) == 2u)

/* Setting keys. */
#define FS_KEY_DITHER     1u

/* Apple File class vtable (verified at 0x08997e94 on OSOS 2.0.5). */
typedef struct fs_file fs_file_t;
struct fs_file_vt {
    void *(*dtor)(fs_file_t *);
    void  (*del)(fs_file_t *);
    int   (*open)(fs_file_t *);
    int   (*close)(fs_file_t *);
    int   (*read)(fs_file_t *, void *, int, int);
    int   (*seek)(fs_file_t *, int64_t, int);
    int   (*size_a)(fs_file_t *);
    int   (*size_b)(fs_file_t *);
    int   (*flush)(fs_file_t *);
};
struct fs_file {
    const struct fs_file_vt *vt;
};

/* Apple PathString {vtable, char *}. */
struct fs_os_str {
    uint32_t w[2];
};

/* Apple FAT volume vtable slots (verified on OSOS 2.0.5). */
#define FS_VOL_DELETE     0x5cu
#define FS_VOL_RMDIR      0x60u
#define FS_VOL_RENAME     0x64u

/* Apple FAT find record layout (verified on OSOS 2.0.5). */
#define FS_FIND_SIZE      0x300u
#define FS_FIND_NAME      0x0du
#define FS_FIND_ATTR      0x11cu
#define FS_FIND_TIME      0x11eu
#define FS_FIND_DATE      0x120u
#define FS_FIND_FSIZE     0x124u

/* Track location FLPT marker and OS FileRef path cap. */
#define FS_LPMAGIC        0x54504c46u /* 'FLPT' */
#define FS_PATH_MAX_OS    255

struct fs_sync_album {
    char *dir;
    char *first;
    uint8_t kind;     /* 1..5 cover file, 6 first FLAC, 0 none */
    char src[96];
    uint32_t srcsize;
    uint32_t srcmtime;
};

/* Library load trigger kinds for timing diagnostics. */
#define FS_LOAD_NONE      0u
#define FS_LOAD_BOOT      1u
#define FS_LOAD_USB       2u

static inline uint32_t fs_elapsed_ms(uint32_t start_us, uint32_t end_us)
{
    return (uint32_t)(end_us - start_us) / 1000u;
}

static inline const char *fs_load_kind_label(uint8_t kind)
{
    if (kind == FS_LOAD_BOOT) return "Boot";
    if (kind == FS_LOAD_USB) return "USB";
    return "Not run";
}

/* Shared extension diagnostics for Settings > Folder Sync. */
struct fs_stats {
    struct ls_result sync_last;
    int sync_rc;       /* 1 = not run yet, 0 = ok, < 0 = error */
    int loads;
    int albums;
    int art_made;
    int art_kept;
    int art_failed;
    int art_decodes;
    int path_fixed;
    int lfn_rebuilt;
    uint32_t last_sync_ms;
    uint32_t last_art_ms;
    uint32_t last_db_ms;
    uint8_t last_load_kind;
    char summary[64];
};

extern struct fs_stats fs_stats;
#ifndef FOLDERSYNC_HOST_TEST
extern const struct rv_api *fs_api;
#endif

/* OS file/volume helpers (sync_bridge.c). */
void *fs_malloc(uint32_t bytes);
void  fs_free(void *ptr);
fs_file_t *fs_file_open(const char *path);
int   fs_file_size(fs_file_t *f);
int   fs_vol_delete(const char *path);
int   fs_vol_rename(const char *path, const char *new_name);
int   fs_vol_sync(void);
int   fs_dir_list(const char *dir,
                  int (*cb)(void *ctx, const char *name, int is_dir,
                            uint32_t size, uint16_t date, uint16_t time),
                  void *ctx);
uint32_t fs_dos_mktime(uint16_t date, uint16_t time);
const struct fs_sync_album *fs_sync_albums(int *n);
void  fs_sync_unload(void);

/* Library load hooks (sync_bridge.c). */
uint32_t fs_hook_libload_boot(uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3,
                              const void *next);
uint32_t fs_hook_libload_task(uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3,
                              const void *next);

/* Long-path and UTF-8 location hooks (path_hooks.c). */
int  fs_loc_len(const char *s, int n);
int  fs_is_audio_ext(const char *p, int n);
int  fs_is_music_folder(const char *p, int n);
int  fs_track_path(const uint8_t *loc, char *dst, int cap);
int  fs_track_is_flac(const uint8_t *track);
void fs_path_new_library(void);
int  fs_hook_loc_db(char *track, const char *s, int n, const void *next);
int  fs_hook_loc_set(void *file_ref, char *loc, int flag, const void *next);
int  fs_hook_loc_path(const char *loc, void *dst, const void *next);

/* FAT32 LFN sector-straddle fix (lfn_fix.c). */
char *fs_hook_lfn_batch(void *ctx, const uint32_t *st, char *dst, const void *next);

/* Art database (artdb.c). */
uint64_t fs_artdb_key(const char *dir);
int  fs_artdb_lookup(uint64_t key, uint32_t *pixoff, uint32_t *srcoff,
                     uint32_t *srclen, char *src, int srccap);
void fs_artdb_load(void);
void fs_artdb_update(void);
void fs_artdb_unload(void);

/* Lazy album art hooks (art_hooks.c). */
void fs_art_note(const uint8_t *track);
void fs_art_new_library(void);
void fs_art_unload(void);
int  fs_art_embedded_picture(const char *path, uint32_t *off, uint32_t *len);
int  fs_art_decode_set(const char *src, uint32_t srcoff, uint32_t srclen, uint8_t *out);
void *fs_hook_img_by_id(void *lib, uint32_t id, const void *next);
void *fs_hook_find_image(void *lib, uint8_t *track, const void *next);
void  fs_hook_thumb_load(uint8_t *view, void *alloc, const void *next);
uint32_t fs_hook_gtl(void *db, uint32_t id, uint32_t fmt, void *out_path,
                     const void *next, uint32_t *out_off, uint32_t *out_size);
int   fs_hook_seek(void *stream, uint32_t pad, uint32_t off_lo, uint32_t off_hi,
                   const void *next, int whence);
int   fs_hook_read(void *stream, uint32_t len, void *buf, uint32_t *got,
                   const void *next, uint32_t flags);
uint32_t fs_hook_bitmap_blit(uint32_t context, uint32_t source, uint32_t source_rect,
                             uint32_t rect_addr, const void *next, uint32_t alpha,
                             uint32_t flags, uint32_t view);

/* TJpgDec cover helper (cover.c). */
int cover_decode(int (*rd)(void *, void *, int), int (*skip)(void *, int), void *ctx,
                 int tw, int th, uint16_t *out, void *work, uint32_t *acc);

#endif
