/* SPDX-License-Identifier: GPL-3.0-only */
/* OS file/volume/FAT/RTC bridge for libsync and Library_LoadDatabases hooks. */

#include "foldersync.h"
#include "rv_libc.h"
#include <stdarg.h>

static int fs_snprintf(char *buf, size_t size, const char *fmt, ...)
{
    va_list ap;
    size_t n = 0;
    char tmp[12];
    va_start(ap, fmt);
#define PUT(c) do { if (n + 1 < size) buf[n] = (c); n++; } while (0)
    for (; *fmt; fmt++) {
        if (*fmt != '%') { PUT(*fmt); continue; }
        fmt++;
        if (*fmt == 's') {
            const char *s = va_arg(ap, const char *);
            if (!s) s = "(null)";
            while (*s) PUT(*s++);
        } else if (*fmt == 'd' || *fmt == 'u' || *fmt == 'x') {
            int v = va_arg(ap, int), i = 0;
            uint32_t u = (*fmt == 'd' && v < 0) ? -(uint32_t)v : (uint32_t)v;
            uint32_t base = (*fmt == 'x') ? 16u : 10u;
            if (*fmt == 'd' && v < 0) PUT('-');
            do { tmp[i++] = "0123456789abcdef"[u % base]; u /= base; } while (u);
            while (i) PUT(tmp[--i]);
        } else if (*fmt == 'c') {
            PUT((char)va_arg(ap, int));
        } else if (*fmt == '%') {
            PUT('%');
        } else {
            PUT('%');
            if (*fmt) PUT(*fmt);
        }
        if (!*fmt) break;
    }
#undef PUT
    if (size) buf[n < size ? n : size - 1] = 0;
    va_end(ap);
    return (int)n;
}

#define LS_MEMCPY   memcpy
#define LS_MEMSET   memset
#define LS_MEMCMP   memcmp
#define LS_STRLEN   strlen
#define LS_SNPRINTF fs_snprintf
#include "libsync.c"

void *fs_malloc(uint32_t bytes)
{
    return Runtime_OperatorNew(bytes);
}

void fs_free(void *ptr)
{
    if (ptr)
        Runtime_OperatorDelete(ptr);
}

/* "/Music/a/b.flac" -> "Music\a\b.flac". Returns 0 if truncated. */
static int ospath(char *d, const char *s, int cap)
{
    int i = 0;
    while (*s == '/') s++;
    while (*s && i < cap - 1) {
        d[i++] = (*s == '/') ? '\\' : *s;
        s++;
    }
    d[i] = 0;
    return *s ? 0 : 1;
}

fs_file_t *fs_file_open(const char *path)
{
    void *m = fs_malloc(FileObject_Bytes);
    fs_file_t *f;
    if (!m) return NULL;
    f = (fs_file_t *)File_Construct(m, path, 1024, 1);
    if (!f) { fs_free(m); return NULL; }
    if (f->vt->open(f)) {
        f->vt->del(f);
        return NULL;
    }
    return f;
}

int fs_file_size(fs_file_t *f)
{
    int a = f->vt->size_a(f);
    int b = f->vt->size_b(f);
    return a > b ? a : b;
}

typedef int (*vol_slot1_fn)(void *, struct fs_os_str *);
typedef int (*vol_slot2_fn)(void *, struct fs_os_str *, struct fs_os_str *);

static int vol_call(uint32_t slot, const char *path, const char *name2)
{
    uint32_t lk[8];
    struct fs_os_str s, s2;
    void **vol;
    int rc;
    FsVolume_Lock(lk, 0);
    vol = FsVolume_Get(lk, 1);
    NativePath_InitUtf8(&s, path);
    if (name2) {
        NativePath_InitUtf8(&s2, name2);
        rc = ((vol_slot2_fn)((void **)*vol)[slot / 4u])(vol, &s, &s2);
        NativePath_Destroy((struct NativePath *)&s2);
    } else {
        rc = ((vol_slot1_fn)((void **)*vol)[slot / 4u])(vol, &s);
    }
    NativePath_Destroy((struct NativePath *)&s);
    FsVolume_Unlock(lk);
    return rc;
}

int fs_vol_delete(const char *path)
{
    return vol_call(FS_VOL_DELETE, path, NULL);
}

int fs_vol_rename(const char *path, const char *new_name)
{
    return vol_call(FS_VOL_RENAME, path, new_name);
}

int fs_vol_sync(void)
{
    static const char *const probes[2] = {
        "iPod_Control\\iTunes\\iTunesDB",
        FS_ARTDB_FILE,
    };
    int k, rc = -1;
    for (k = 0; k < 2 && rc; k++) {
        void *m = fs_malloc(FileObject_Bytes);
        fs_file_t *f;
        if (!m) return -1000;
        f = (fs_file_t *)File_Construct(m, probes[k], 1024, 1);
        if (!f) { fs_free(m); return -1001; }
        if (!(rc = f->vt->open(f))) {
            f->vt->flush(f);
            f->vt->close(f);
        }
        f->vt->del(f);
    }
    return rc;
}

int fs_dir_list(const char *dir,
                int (*cb)(void *ctx, const char *name, int is_dir,
                          uint32_t size, uint16_t date, uint16_t time),
                void *ctx)
{
    uint32_t lk[8];
    struct fs_os_str s;
    void **vol;
    uint8_t *rec;
    char pat[300];
    int i = 0, n = 0, ok, stopped = 0;
    while (dir[i] && i < 290) { pat[i] = dir[i]; i++; }
    pat[i++] = '\\'; pat[i++] = '*'; pat[i++] = '.'; pat[i++] = '*'; pat[i] = 0;
    rec = fs_malloc(FS_FIND_SIZE);
    if (!rec) return -1;
    memset(rec, 0, FS_FIND_SIZE);
    FsVolume_Lock(lk, 0);
    vol = FsVolume_Get(lk, 1);
    NativePath_InitUtf8(&s, pat);
    FsVolume_FatPath(vol, &s);
    ok = FAT_FindFirst(rec, NativeString_GetUtf8((struct NativeString *)&s));
    if (ok) {
        while (ok) {
            const char *nm = (const char *)(rec + FS_FIND_NAME);
            uint8_t attr = rec[FS_FIND_ATTR];
            if (!(attr & 0x08u) &&
                !(nm[0] == '.' && (!nm[1] || (nm[1] == '.' && !nm[2])))) {
                uint32_t fsize;
                uint16_t fdate, ftime;
                memcpy(&fsize, rec + FS_FIND_FSIZE, 4);
                memcpy(&fdate, rec + FS_FIND_DATE, 2);
                memcpy(&ftime, rec + FS_FIND_TIME, 2);
                n++;
                if (cb(ctx, nm, (attr & 0x10u) != 0, fsize, fdate, ftime)) {
                    stopped = 1;
                    break;
                }
            }
            ok = FAT_FindNext(rec);
        }
        FAT_FindClose(rec);
    } else {
        n = -2;
    }
    NativePath_Destroy((struct NativePath *)&s);
    FsVolume_Unlock(lk);
    fs_free(rec);
    return stopped ? -3 : n;
}

uint32_t fs_dos_mktime(uint16_t date, uint16_t time)
{
    static const uint16_t cum[12] = {
        0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334
    };
    uint32_t y = 1980u + (date >> 9);
    uint32_t m = (date >> 5) & 15u;
    uint32_t d = date & 31u;
    uint32_t days;
    if (m < 1u) m = 1u;
    if (m > 12u) m = 12u;
    days = (y - 1970u) * 365u + (y - 1969u) / 4u - (y - 1901u) / 100u +
           (y - 1601u) / 400u + cum[m - 1u] + (d ? d - 1u : 0u);
    if (m > 2u && ((y % 4u == 0u && y % 100u != 0u) || y % 400u == 0u))
        days++;
    return days * 86400u + (time >> 11) * 3600u + ((time >> 5) & 63u) * 60u +
           (time & 31u) * 2u;
}

/* ---- libsync OS port ---- */
#define FS_NFD 8
static fs_file_t *fds[FS_NFD];
static uint8_t fd_rd[FS_NFD];

static int fd_new(const char *path, int write)
{
    char p[300];
    void *m;
    fs_file_t *f;
    int i, rc;
    for (i = 0; i < FS_NFD && fds[i]; i++);
    if (i == FS_NFD) return -1;
    if (!ospath(p, path, sizeof p)) return -1;
    m = fs_malloc(FileObject_Bytes);
    if (!m) return -1;
    f = (fs_file_t *)File_Construct(m, p, 1024, 1);
    if (!f) { fs_free(m); return -1; }
    rc = write ? File_Create(f) : f->vt->open(f);
    if (rc) {
        f->vt->del(f);
        return -1;
    }
    fds[i] = f;
    fd_rd[i] = (uint8_t)(!write);
    return i;
}

int ls_open_r(const char *path) { return fd_new(path, 0); }
int ls_open_w(const char *path) { return fd_new(path, 1); }

long ls_read(int fd, void *buf, long n)
{
    long got = 0;
    if (fd < 0 || fd >= FS_NFD || !fds[fd]) return -1;
    while (got < n) {
        int k = fds[fd]->vt->read(fds[fd], (char *)buf + got, (int)(n - got), 2);
        if (k <= 0) break;
        got += k;
    }
    return got;
}

long ls_write(int fd, const void *buf, long n)
{
    uint32_t len = (uint32_t)n;
    if (fd < 0 || fd >= FS_NFD || !fds[fd]) return -1;
    return File_Write(fds[fd], buf, &len) ? -1 : n;
}

long ls_seek(int fd, long off)
{
    if (fd < 0 || fd >= FS_NFD || !fds[fd]) return -1;
    return fds[fd]->vt->seek(fds[fd], (int64_t)off, 0) ? -1 : off;
}

long ls_fsize(int fd)
{
    if (fd < 0 || fd >= FS_NFD || !fds[fd]) return -1;
    return fs_file_size(fds[fd]);
}

int ls_close(int fd)
{
    if (fd < 0 || fd >= FS_NFD || !fds[fd]) return -1;
    if (fd_rd[fd]) fds[fd]->vt->close(fds[fd]);
    fds[fd]->vt->del(fds[fd]);
    fds[fd] = NULL;
    return 0;
}

int ls_remove(const char *path)
{
    char p[300];
    if (!ospath(p, path, sizeof p)) return -1;
    return fs_vol_delete(p) ? -1 : 0;
}

int ls_rename(const char *from, const char *to)
{
    char p[300];
    const char *nm = to, *s;
    for (s = to; *s; s++)
        if (*s == '/' || *s == '\\') nm = s + 1;
    if (!ospath(p, from, sizeof p)) return -1;
    return fs_vol_rename(p, nm) ? -1 : 0;
}

struct fs_dent {
    char *name;
    uint32_t size;
    uint32_t mtime;
    uint8_t dir;
};

struct fs_edir {
    struct fs_dent *e;
    int n, cap, i, err;
};

static int collect_cb(void *ctx, const char *name, int is_dir,
                      uint32_t size, uint16_t date, uint16_t time)
{
    struct fs_edir *d = ctx;
    size_t len = strlen(name);
    char *nm;
    if (d->n == d->cap) {
        int ncap = d->cap * 2 + 64;
        struct fs_dent *ne = fs_malloc((uint32_t)sizeof(*ne) * (uint32_t)ncap);
        if (!ne) { d->err = 1; return 1; }
        if (d->e) {
            memcpy(ne, d->e, sizeof(*ne) * (size_t)d->n);
            fs_free(d->e);
        }
        d->e = ne;
        d->cap = ncap;
    }
    nm = fs_malloc((uint32_t)(len + 1));
    if (!nm) { d->err = 1; return 1; }
    memcpy(nm, name, len + 1);
    d->e[d->n].name = nm;
    d->e[d->n].size = size;
    d->e[d->n].mtime = fs_dos_mktime(date, time);
    d->e[d->n].dir = (uint8_t)(is_dir != 0);
    d->n++;
    return 0;
}

void *ls_opendir(const char *path)
{
    char p[300];
    struct fs_edir *d = fs_malloc(sizeof(*d));
    if (!d) return NULL;
    memset(d, 0, sizeof(*d));
    if (!ospath(p, path, sizeof p)) { fs_free(d); return NULL; }
    if (fs_dir_list(p, collect_cb, d) < 0 || d->err) {
        ls_closedir(d);
        return NULL;
    }
    return d;
}

int ls_readdir(void *v, struct ls_dirent *e)
{
    struct fs_edir *d = v;
    if (d->i >= d->n) return 0;
    e->name = d->e[d->i].name;
    e->is_dir = d->e[d->i].dir;
    e->size = d->e[d->i].size;
    e->mtime = d->e[d->i].mtime;
    d->i++;
    return 1;
}

void ls_closedir(void *v)
{
    struct fs_edir *d = v;
    int i;
    for (i = 0; i < d->n; i++) fs_free(d->e[i].name);
    if (d->e) fs_free(d->e);
    fs_free(d);
}

void ls_qsort(void *base, size_t n, size_t size,
              int (*cmp)(const void *, const void *))
{
    uint8_t *b = base, tmp[64];
    size_t start, end, root, child;
    if (n < 2 || size > sizeof tmp) return;
#define SWAP(x, y) do {                                      \
    memcpy(tmp, b + (x) * size, size);                       \
    memcpy(b + (x) * size, b + (y) * size, size);            \
    memcpy(b + (y) * size, tmp, size);                       \
} while (0)
    for (start = n / 2; start > 0; ) {
        start--;
        for (root = start; ; ) {
            child = 2 * root + 1;
            if (child >= n) break;
            if (child + 1 < n && cmp(b + child * size, b + (child + 1) * size) < 0)
                child++;
            if (cmp(b + root * size, b + child * size) >= 0) break;
            SWAP(root, child);
            root = child;
        }
    }
    for (end = n - 1; end > 0; end--) {
        SWAP(0, end);
        for (root = 0; ; ) {
            child = 2 * root + 1;
            if (child >= end) break;
            if (child + 1 < end && cmp(b + child * size, b + (child + 1) * size) < 0)
                child++;
            if (cmp(b + root * size, b + child * size) >= 0) break;
            SWAP(root, child);
            root = child;
        }
    }
#undef SWAP
}

void ls_status(const char *msg)
{
    (void)msg;
}

/* RTC DateTime layout: [0]=sec, [1]=min, [2]=hour, [3]=day, [4]=month, [6..7]=year LE. */
static uint32_t now_unix(void)
{
    uint8_t dt[16];
    int y, m, d;
    long days;
    memset(dt, 0, sizeof dt);
    RTC_ReadDateTime((struct DateTime *)dt);
    y = dt[6] | (dt[7] << 8);
    m = dt[4];
    d = dt[3];
    if (y < 1970) y = 2009;
    if (m < 1 || m > 12) m = 1;
    if (d < 1 || d > 31) d = 1;
    if (m <= 2) { y--; m += 12; }
    days = 365L * y + y / 4 - y / 100 + y / 400 + (153L * (m - 3) + 2) / 5 + d - 719469;
    return (uint32_t)(days * 86400L + dt[2] * 3600L + dt[1] * 60L + dt[0]);
}

/* ---- album folders collected during sync ---- */
static struct fs_sync_album *albums;
static int nalbums, capalbums, albums_bad;

static const char *const cover_names[5] = {
    "cover.jpg", "folder.jpg", "front.jpg", "cover.jpeg", "albumart.jpg"
};

static int streq_ci(const char *a, const char *b)
{
    while (*a && *b) {
        char x = *a++, y = *b++;
        if (x >= 'A' && x <= 'Z') x += 32;
        if (y >= 'A' && y <= 'Z') y += 32;
        if (x != y) return 0;
    }
    return !*a && !*b;
}

static void album_cb(void *ctx, const char *dir, const char *first,
                     const struct ls_dirent *e, int n)
{
    size_t dl = strlen(dir), fl = strlen(first);
    char *d, *f;
    struct fs_sync_album *a;
    int i, k, pick = -1;
    (void)ctx;
    if (albums_bad) return;
    if (nalbums == capalbums) {
        int ncap = capalbums * 2 + 64;
        struct fs_sync_album *na = fs_malloc((uint32_t)sizeof(*na) * (uint32_t)ncap);
        if (!na) { albums_bad = 1; return; }
        if (albums) {
            memcpy(na, albums, sizeof(*na) * (size_t)nalbums);
            fs_free(albums);
        }
        albums = na;
        capalbums = ncap;
    }
    d = fs_malloc((uint32_t)(dl + 1));
    f = fs_malloc((uint32_t)(fl + 1));
    if (!d || !f) {
        if (d) fs_free(d);
        if (f) fs_free(f);
        albums_bad = 1;
        return;
    }
    ospath(d, dir, (int)dl + 1);
    ospath(f, first, (int)fl + 1);
    a = &albums[nalbums];
    a->dir = d;
    a->first = f;
    a->kind = 0;
    a->src[0] = 0;
    a->srcsize = 0;
    a->srcmtime = 0;
    for (k = 0; k < 5 && pick < 0; k++) {
        for (i = 0; i < n; i++) {
            if (!e[i].is_dir && streq_ci(e[i].name, cover_names[k])) {
                pick = i;
                a->kind = (uint8_t)(k + 1);
                break;
            }
        }
    }
    if (pick < 0) {
        const char *fn = first + dl + 1;
        for (i = 0; i < n; i++) {
            if (!e[i].is_dir && streq_ci(e[i].name, fn)) {
                pick = i;
                a->kind = 6;
                break;
            }
        }
    }
    if (pick >= 0) {
        for (i = 0; e[pick].name[i] && i < (int)sizeof(a->src) - 1; i++)
            a->src[i] = e[pick].name[i];
        a->src[i] = 0;
        a->srcsize = e[pick].size;
        a->srcmtime = e[pick].mtime;
    }
    nalbums++;
}

static void albums_free(void)
{
    int i;
    for (i = 0; i < nalbums; i++) {
        fs_free(albums[i].dir);
        fs_free(albums[i].first);
    }
    if (albums) fs_free(albums);
    albums = NULL;
    nalbums = capalbums = albums_bad = 0;
}

const struct fs_sync_album *fs_sync_albums(int *n)
{
    *n = albums_bad ? -1 : nalbums;
    return albums_bad ? NULL : albums;
}

void fs_sync_unload(void)
{
    albums_free();
}

static void summarize(int rc, const struct ls_result *r)
{
    char *dst = fs_stats.summary;
    if (rc < 0) {
        fs_snprintf(dst, sizeof(fs_stats.summary), "Error: %s",
                    r->msg[0] ? r->msg : "sync failed");
    } else if (!r->wrote) {
        fs_snprintf(dst, sizeof(fs_stats.summary), "%d tracks, up to date", r->tracks);
    } else if (r->added || r->removed || r->updated || r->renamed) {
        fs_snprintf(dst, sizeof(fs_stats.summary), "+%d -%d (%d total)",
                    r->added, r->removed, r->tracks);
    } else {
        fs_snprintf(dst, sizeof(fs_stats.summary), "%d tracks synced", r->tracks);
    }
}

static void sync_library(void)
{
    static struct ls_opts o;
    static struct ls_result r;
    static const uint32_t sizes[13] = {
        16u << 20, 15u << 20, 14u << 20, 13u << 20, 12u << 20, 11u << 20,
        10u << 20,  9u << 20,  8u << 20,  7u << 20,  6u << 20,  5u << 20,
         4u << 20
    };
    uint32_t memsz = 0;
    void *mem = NULL;
    const uint8_t *si = Platform_GetImportedSysInfo();
    uint32_t t0 = Clock_GetMicroseconds(), seed;
    int i, rc;

    Directory_CreateWithParents(FS_DATA_DIR_UNIX, FileVolume_Disk);

    for (i = 0; i < 13 && !mem; i++) {
        memsz = sizes[i];
        mem = fs_malloc(memsz);
    }
    albums_free();
    if (!mem) {
        memset(&r, 0, sizeof r);
        fs_snprintf(r.msg, sizeof r.msg, "out of memory");
        fs_stats.sync_rc = -1;
        fs_stats.sync_last = r;
        summarize(-1, &r);
        return;
    }

    memset(&o, 0, sizeof o);
    o.root = "";
    o.album_cb = album_cb;
    if (si) {
        /* SysInfo stores the 8-byte FireWire GUID at +0x38 in reverse byte order. */
        for (i = 0; i < 8; i++) o.fwid[i] = si[0x38 + 7 - i];
    }
    o.now = now_unix();
    seed = t0 ^ o.now;
    for (i = 0; i < 8; i++)
        o.seed[i] = (uint8_t)(seed >> (8 * (i & 3))) ^ o.fwid[i] ^ (uint8_t)(i * 0x5b);

    rc = ls_sync(&o, mem, memsz, &r);
    if (rc < 0 && r.badsig && si) {
        for (i = 0; i < 8; i++) o.fwid[i] = si[0x38 + i];
        albums_free();
        rc = ls_sync(&o, mem, memsz, &r);
    }
    fs_free(mem);

    if (rc >= 0 && r.wrote)
        fs_vol_sync();

    fs_stats.sync_rc = rc;
    fs_stats.sync_last = r;
    fs_stats.albums = albums_bad ? 0 : nalbums;
    summarize(rc, &r);
}

static uint32_t run_libload(uint8_t load_kind, uint32_t a0, uint32_t a1, uint32_t a2,
                            uint32_t a3, const void *next)
{
    uint32_t t0, t1, t2, t3, rc;
    fs_stats.loads++;
    fs_path_new_library();
    fs_art_new_library();
    /* Ensure the FAT32 music volume (0) is mounted (no-op at boot; required after USB). */
    FsVolume_Mount(0);
    t0 = Clock_GetMicroseconds();
    sync_library();
    t1 = Clock_GetMicroseconds();
    /* Build/load covers.db before Apple's Library_LoadDatabases allocates the library heap. */
    fs_artdb_update();
    t2 = Clock_GetMicroseconds();
    rc = fs_api->hook_next(next, a0, a1, a2, a3, 0, 0);
    t3 = Clock_GetMicroseconds();
    fs_stats.last_sync_ms = fs_elapsed_ms(t0, t1);
    fs_stats.last_art_ms = fs_elapsed_ms(t1, t2);
    fs_stats.last_db_ms = fs_elapsed_ms(t2, t3);
    fs_stats.last_load_kind = load_kind;
    return rc;
}

uint32_t fs_hook_libload_boot(uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3,
                              const void *next)
{
    return run_libload(FS_LOAD_BOOT, a0, a1, a2, a3, next);
}

uint32_t fs_hook_libload_task(uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3,
                              const void *next)
{
    return run_libload(FS_LOAD_USB, a0, a1, a2, a3, next);
}
