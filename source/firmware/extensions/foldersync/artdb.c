/* SPDX-License-Identifier: GPL-3.0-only */
/* Persistent RGB565 cover cache stored at /Revola/Data/Extensions/foldersync/covers.db.
 * Stores one 4-format thumbnail block per album folder so subsequent boots and scrolls
 * serve artwork directly without re-decoding JPEG files. */

#include "foldersync.h"
#include "rv_libc.h"

#define ADB_MAGIC 0x42444346u /* 'FCDB' */
#define ADB_VER   1u
#define ADB_ESIZE 128u
#define ADB_TAB   64u

struct adb_ent {
    uint64_t key;
    uint32_t pixoff;
    uint8_t state;   /* 0 = ok, 1 = decode failed, 3 = no source */
    uint8_t kind;    /* 1..5 cover file, 6 embedded FLAC picture */
    uint16_t pad;
    uint32_t srcsize;
    uint32_t srcmtime;
    uint32_t picoff;
    uint32_t piclen;
    char src[96];
};

_Static_assert(sizeof(struct adb_ent) == ADB_ESIZE, "adb_ent must be 128 bytes");

static struct adb_ent *tab;
static int ntab;

static void adopt(struct adb_ent *t, int n)
{
    int i;
    for (i = 0; i < n; i++) t[i].pad = 0;
    if (tab) fs_free(tab);
    tab = t;
    ntab = n;
}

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

static void scpy(char *d, const char *s, int cap)
{
    int i = 0;
    while (s[i] && i < cap - 1) { d[i] = s[i]; i++; }
    d[i] = 0;
}

static int path_join(char *d, int cap, const char *dir, const char *name)
{
    size_t n = strlen(dir), m = strlen(name);
    if ((int)(n + 1 + m) >= cap) return 0;
    memcpy(d, dir, n);
    d[n] = '\\';
    memcpy(d + n + 1, name, m + 1);
    return 1;
}

uint64_t fs_artdb_key(const char *dir)
{
    uint64_t h = 14695981039346656037ULL;
    int i, start = 0, end;
    if ((dir[0] | 32) == 'm' && (dir[1] | 32) == 'u' &&
        (dir[2] | 32) == 's' && (dir[3] | 32) == 'i' &&
        (dir[4] | 32) == 'c' && (dir[5] == '\\' || dir[5] == '/'))
        start = 6;
    end = (int)strlen(dir);
    while (end > start && (dir[end - 1] == '\\' || dir[end - 1] == '/')) end--;
    for (i = start; i < end; i++) {
        uint8_t c = (dir[i] == '\\') ? '/' : (uint8_t)dir[i];
        h ^= c;
        h *= 1099511628211ULL;
    }
    return h;
}

static struct adb_ent *find_ent(uint64_t key)
{
    int lo = 0, hi = ntab;
    while (lo < hi) {
        int m = (lo + hi) / 2;
        if (tab[m].key < key) lo = m + 1;
        else hi = m;
    }
    return (lo < ntab && tab[lo].key == key) ? &tab[lo] : NULL;
}

int fs_artdb_lookup(uint64_t key, uint32_t *pixoff, uint32_t *srcoff,
                    uint32_t *srclen, char *src, int srccap)
{
    struct adb_ent *e = find_ent(key);
    if (!e) return 0;
    if (e->state || !e->pixoff) return -1;
    if (pixoff) *pixoff = e->pixoff;
    if (srcoff) *srcoff = (e->kind == 6) ? e->picoff : 0u;
    if (srclen) *srclen = (e->kind == 6) ? e->piclen : 0u;
    if (src && srccap > 0) scpy(src, e->src, srccap);
    return 1;
}

static int read_table(const char *path, struct adb_ent **out, int *n, uint32_t *pixbase)
{
    fs_file_t *f = fs_file_open(path);
    uint32_t h[16];
    int sz, got;
    struct adb_ent *t = NULL;
    *out = NULL;
    *n = 0;
    if (!f) return -1;
    sz = fs_file_size(f);
    if (sz < 64 || f->vt->read(f, h, 64, 2) != 64 ||
        h[0] != ADB_MAGIC || h[1] != ADB_VER || h[3] != ADB_ESIZE || h[4] != ADB_TAB ||
        h[2] > 4096u || (int)(ADB_TAB + h[2] * ADB_ESIZE) > sz) {
        f->vt->close(f);
        f->vt->del(f);
        return -2;
    }
    if (h[2]) {
        t = fs_malloc(h[2] * ADB_ESIZE);
        if (!t) {
            f->vt->close(f);
            f->vt->del(f);
            return -3;
        }
        got = f->vt->read(f, t, (int)(h[2] * ADB_ESIZE), 2);
    } else {
        got = 0;
    }
    f->vt->close(f);
    f->vt->del(f);
    if (got != (int)(h[2] * ADB_ESIZE)) {
        if (t) fs_free(t);
        return -4;
    }
    *out = t;
    *n = (int)h[2];
    if (pixbase) *pixbase = h[5];
    return 0;
}

void fs_artdb_load(void)
{
    struct adb_ent *t = NULL;
    int n = 0;
    if (read_table(FS_ARTDB_FILE, &t, &n, NULL) < 0) {
        t = NULL;
        n = 0;
    }
    adopt(t, n);
}

void fs_artdb_unload(void)
{
    adopt(NULL, 0);
}

static int source_of(const struct fs_sync_album *a, struct adb_ent *e,
                     const struct adb_ent *old)
{
    char p[300];
    e->state = 3;
    e->kind = a->kind;
    e->srcsize = a->srcsize;
    e->srcmtime = a->srcmtime;
    e->picoff = 0;
    e->piclen = 0;
    e->pixoff = 0;
    scpy(e->src, a->src, (int)sizeof(e->src));
    if (e->kind >= 1 && e->kind <= 5) e->state = 0;
    if (old && old->kind == e->kind && old->srcsize == e->srcsize &&
        old->srcmtime == e->srcmtime && streq_ci(old->src, e->src)) {
        *e = *old;
        return 1;
    }
    if (e->kind == 6) {
        if (path_join(p, (int)sizeof p, a->dir, e->src) &&
            fs_art_embedded_picture(p, &e->picoff, &e->piclen))
            e->state = 0;
        else {
            e->state = 3;
            e->piclen = 0;
        }
    }
    return 0;
}

static void sort_ents(struct adb_ent *e, int n)
{
    int i, j;
    for (i = 1; i < n; i++) {
        struct adb_ent t = e[i];
        for (j = i; j > 0 && e[j - 1].key > t.key; j--)
            e[j] = e[j - 1];
        e[j] = t;
    }
}

static int copy_block(fs_file_t *dst, fs_file_t *src, uint32_t off,
                      uint8_t *buf, uint32_t n)
{
    uint32_t done = 0;
    if (src->vt->seek(src, (int64_t)off, 0)) return -1;
    while (done < n) {
        uint32_t want = (n - done > 0x40000u) ? 0x40000u : (n - done), w;
        int got = src->vt->read(src, buf, (int)want, 2);
        if (got <= 0) return -2;
        w = (uint32_t)got;
        if (File_Write(dst, buf, &w)) return -3;
        done += (uint32_t)got;
    }
    return 0;
}

static fs_file_t *create_file(const char *path)
{
    void *m = fs_malloc(FileObject_Bytes);
    fs_file_t *f;
    if (!m) return NULL;
    f = (fs_file_t *)File_Construct(m, path, 1024, 1);
    if (!f) { fs_free(m); return NULL; }
    if (File_Create(f)) {
        f->vt->del(f);
        return NULL;
    }
    return f;
}

void fs_artdb_update(void)
{
    const struct fs_sync_album *al;
    int n = 0, i, made = 0, kept = 0, failed = 0, changed = 0, rc = 0;
    struct adb_ent *old = NULL, *ne = NULL, *newtab = NULL;
    int nold = 0;
    uint32_t oldbase = 0, t0 = Clock_GetMicroseconds(), tmpoff = 0, pixbase;
    uint32_t blocks = 0, ntmp = 0;
    uint8_t *buf = NULL;
    fs_file_t *tmp = NULL, *out = NULL, *oldf = NULL;
    char p[300];

    al = fs_sync_albums(&n);
    if (n <= 0) {
        fs_artdb_load();
        return;
    }

    Directory_CreateWithParents(FS_DATA_DIR_UNIX, FileVolume_Disk);
    read_table(FS_ARTDB_FILE, &old, &nold, &oldbase);
    ne = fs_malloc((uint32_t)(n + 1) * (uint32_t)sizeof(*ne));
    if (!ne) {
        if (old) fs_free(old);
        return;
    }

    for (i = 0; i < n; i++) {
        struct adb_ent *o = NULL, *e = &ne[i];
        uint64_t key = fs_artdb_key(al[i].dir);
        int lo = 0, hi = nold;
        while (lo < hi) {
            int mid = (lo + hi) / 2;
            if (old[mid].key < key) lo = mid + 1;
            else hi = mid;
        }
        if (lo < nold && old[lo].key == key) {
            o = &old[lo];
            o->pad = 1;
        }
        e->key = key;
        e->pad = 0;
        if (source_of(&al[i], e, o)) {
            e->pad = 1;
            if (e->state == 0 && e->pixoff) kept++;
            continue;
        }
        changed = 1;
        if (e->state == 3) continue;
        if (!buf) buf = fs_malloc(FS_ARTDB_BLOCK);
        if (!buf) { failed++; e->state = 1; continue; }
        if (!tmp) {
            fs_vol_delete(FS_ARTDB_TMP);
            tmp = create_file(FS_ARTDB_TMP);
            if (!tmp) { failed++; e->state = 1; continue; }
        }
        if (!path_join(p, (int)sizeof p, al[i].dir, e->src)) {
            e->state = 1;
            failed++;
            continue;
        }
        if (fs_art_decode_set(p, (e->kind == 6) ? e->picoff : 0u,
                              (e->kind == 6) ? e->piclen : 0u, buf)) {
            e->state = 1;
            failed++;
            continue;
        }
        {
            uint32_t w = FS_ARTDB_BLOCK;
            if (File_Write(tmp, buf, &w)) {
                e->state = 1;
                failed++;
                continue;
            }
        }
        e->state = 0;
        e->pixoff = tmpoff;
        e->pad = 2;
        tmpoff += FS_ARTDB_BLOCK;
        ntmp++;
        made++;
    }
    for (i = 0; i < nold; i++)
        if (!old[i].pad) changed = 1;

    if (tmp) {
        tmp->vt->del(tmp);
        tmp = NULL;
    }

    fs_stats.art_made = made;
    fs_stats.art_kept = kept;
    fs_stats.art_failed = failed;

    if (!changed) {
        sort_ents(ne, n);
        adopt(ne, n);
        ne = NULL;
        if (old) fs_free(old);
        if (buf) fs_free(buf);
        return;
    }

    sort_ents(ne, n);
    for (i = 0; i < n; i++)
        if (ne[i].state == 0 && (ne[i].pad == 2 || ne[i].pixoff)) blocks++;
    pixbase = (ADB_TAB + (uint32_t)n * ADB_ESIZE + 4095u) & ~4095u;
    if (!buf) buf = fs_malloc(FS_ARTDB_BLOCK);
    if (!buf) { rc = -1; goto out; }

    fs_vol_delete(FS_ARTDB_NEW);
    out = create_file(FS_ARTDB_NEW);
    if (!out) { rc = -2; goto out; }

    {
        uint32_t h[16], w, b = 0;
        struct adb_ent *table = fs_malloc((uint32_t)n * ADB_ESIZE + 4096u);
        if (!table) { rc = -3; goto out; }
        memset(h, 0, sizeof h);
        h[0] = ADB_MAGIC;
        h[1] = ADB_VER;
        h[2] = (uint32_t)n;
        h[3] = ADB_ESIZE;
        h[4] = ADB_TAB;
        h[5] = pixbase;
        h[6] = FS_ARTDB_BLOCK;
        h[7] = t0;
        memcpy(table, ne, (size_t)n * ADB_ESIZE);
        for (i = 0; i < n; i++) {
            struct adb_ent *e = &table[i];
            uint32_t src_off = e->pixoff;
            e->pad = ne[i].pad;
            e->picoff = ne[i].picoff;
            if (e->state == 0 && (e->pad == 2 || src_off)) {
                e->pixoff = pixbase + b * FS_ARTDB_BLOCK;
                b++;
            } else {
                e->pixoff = 0;
            }
        }
        w = 64u;
        if (File_Write(out, h, &w)) { rc = -4; fs_free(table); goto out; }
        for (i = 0; i < n; i++) {
            struct adb_ent e2 = table[i];
            e2.pad = 0;
            w = ADB_ESIZE;
            if (File_Write(out, &e2, &w)) { rc = -5; fs_free(table); goto out; }
        }
        memset(buf, 0, 4096u);
        w = pixbase - ADB_TAB - (uint32_t)n * ADB_ESIZE;
        if (w && File_Write(out, buf, &w)) { rc = -6; fs_free(table); goto out; }
        if (ntmp) tmp = fs_file_open(FS_ARTDB_TMP);
        if (nold && blocks) oldf = fs_file_open(FS_ARTDB_FILE);
        for (i = 0; i < n && !rc; i++) {
            struct adb_ent *e = &table[i];
            if (!e->pixoff) continue;
            if (e->pad == 2)
                rc = tmp ? copy_block(out, tmp, ne[i].pixoff, buf, FS_ARTDB_BLOCK) : -7;
            else
                rc = oldf ? copy_block(out, oldf, ne[i].pixoff, buf, FS_ARTDB_BLOCK) : -8;
        }
        if (rc) fs_free(table);
        else newtab = table;
    }

out:
    if (tmp) { tmp->vt->close(tmp); tmp->vt->del(tmp); }
    if (oldf) { oldf->vt->close(oldf); oldf->vt->del(oldf); }
    if (out) {
        out->vt->del(out);
        if (!rc) {
            fs_vol_delete(FS_ARTDB_OLD);
            fs_vol_rename(FS_ARTDB_FILE, "covers.db.old");
            if (fs_vol_rename(FS_ARTDB_NEW, "covers.db")) rc = -9;
        }
        if (rc) fs_vol_delete(FS_ARTDB_NEW);
    }
    if (ntmp) fs_vol_delete(FS_ARTDB_TMP);
    fs_vol_sync();
    if (newtab && !rc) {
        adopt(newtab, n);
    } else {
        if (newtab) fs_free(newtab);
        fs_artdb_load();
    }
    if (buf) fs_free(buf);
    if (old) fs_free(old);
    if (ne) fs_free(ne);
}
