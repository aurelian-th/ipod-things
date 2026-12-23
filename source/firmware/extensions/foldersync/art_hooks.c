/* SPDX-License-Identifier: GPL-3.0-only */
/* Lazy album art synthesis, virtual RGB565 cover stream serving, and RAM cache
 * backed by /Revola/Data/Extensions/foldersync/covers.db + rbjpeg / TJpgDec. */

#include "foldersync.h"
#include "rbjpeg.h"
#include "dither565.h"
#include "rv_libc.h"
#ifndef FOLDERSYNC_HOST_TEST
#include "rv_media.h"
#endif

#define ARTMAGIC   0x54524146u /* 'FART': {magic, cover file path} */
#define ARTMAGIC2  0x45524146u /* 'FARE': {magic, offset, length, FLAC path} */
#define ARTMAGIC3  0x44524146u /* 'FARD': {magic, jpeg blk ptr, key lo, key hi, covers.db path} */
#define ART_ID0    0x7f000000u
#define ART_ALIAS  0x01000000u
#define AMARK      0x70000000u
#define NGEO       16u
#define NBIND      32u
#define JRBUF      65536
#define JPG_MAX    (2 << 20)
#define CACHE_MAX  (1024u * 1024u)
#define MASTER     320u
#define MASTER_MIN 100u

static const struct {
    int16_t fmt;
    int16_t side;
    int32_t size;
} afmt[4] = {
    { 1055, 128, 128 * 256 },
    { 1060, 320, 320 * 640 },
    { 1061,  55,  55 * 112 },
    { 1068, 128, 128 * 256 },
};

static int afmt_index(int fmt)
{
    int i;
    for (i = 0; i < 4; i++)
        if (afmt[i].fmt == fmt) return i;
    return -1;
}

static uint32_t afmt_off(int i)
{
    uint32_t o = 0;
    int k;
    for (k = 0; k < i; k++) o += (uint32_t)afmt[k].size;
    return o;
}

static void dcache_clean_range(const void *addr, uint32_t bytes)
{
#ifdef __arm__
    uintptr_t p = (uintptr_t)addr & ~31u;
    uintptr_t end = (uintptr_t)addr + bytes;
    while (p < end) {
        __asm__ volatile("mcr p15, 0, %0, c7, c10, 1" :: "r"(p) : "memory");
        p += 32u;
    }
    __asm__ volatile("mcr p15, 0, %0, c7, c10, 4" :: "r"(0) : "memory");
#else
    (void)addr;
    (void)bytes;
#endif
}

static void dcache_inv_range(void *addr, uint32_t bytes)
{
#ifdef __arm__
    uintptr_t p = (uintptr_t)addr & ~31u;
    uintptr_t end = (uintptr_t)addr + bytes;
    while (p < end) {
        __asm__ volatile("mcr p15, 0, %0, c7, c6, 1" :: "r"(p) : "memory");
        p += 32u;
    }
#else
    (void)addr;
    (void)bytes;
#endif
}

static int is_art_blk(const uint32_t *blk)
{
    return blk[0] == ARTMAGIC || blk[0] == ARTMAGIC2 || blk[0] == ARTMAGIC3;
}

static const char *blk_cov(const uint32_t *blk)
{
    return (const char *)(blk + (blk[0] == ARTMAGIC ? 1 : blk[0] == ARTMAGIC3 ? 4 : 3));
}

static uint64_t blk_key(const uint32_t *blk)
{
    return (uint64_t)blk[2] | ((uint64_t)blk[3] << 32);
}

static const uint32_t *blk_jpeg(const uint32_t *blk)
{
    return blk[0] == ARTMAGIC3 ? (const uint32_t *)(uintptr_t)blk[1] : blk;
}

static void cov_span(const char *cov, uint32_t *off, uint32_t *len)
{
    const uint32_t *b = (const uint32_t *)cov;
    if (b[-1] == ARTMAGIC) {
        *off = 0;
        *len = 0;
    } else {
        *off = b[-2];
        *len = b[-1];
    }
}

static uint32_t be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static int file_rd(fs_file_t *f, void *buf, int n)
{
    int got = 0;
    while (got < n) {
        int k = f->vt->read(f, (uint8_t *)buf + got, n - got, 2);
        if (k <= 0) break;
        got += k;
    }
    return got;
}

static int flac_picture(const char *path, uint32_t *off, uint32_t *len)
{
    uint32_t hb[12];
    uint8_t *h = (uint8_t *)hb;
    uint32_t pos = 4, bl, p, ml, dl, ptype;
    int last = 0, ok = 0;
    fs_file_t *f = fs_file_open(path);
    if (!f) return 0;
    if (file_rd(f, h, 4) != 4 || h[0] != 'f' || h[1] != 'L' || h[2] != 'a' || h[3] != 'C')
        goto out;
    while (!last) {
        if (f->vt->seek(f, (int64_t)pos, 0) || file_rd(f, h, 4) != 4) break;
        last = h[0] & 0x80;
        bl = ((uint32_t)h[1] << 16) | ((uint32_t)h[2] << 8) | h[3];
        if ((h[0] & 0x7f) == 6 && bl > 32) {
            if (file_rd(f, h, 8) != 8) break;
            ptype = be32(h);
            ml = be32(h + 4);
            if (ml >= 9 && ml <= 32 && file_rd(f, h, (int)ml) == (int)ml &&
                (h[0] | 32) == 'i' && (h[6] | 32) == 'j' &&
                (h[7] | 32) == 'p' && ((h[8] | 32) == 'e' || (h[8] | 32) == 'g')) {
                p = pos + 4 + 8 + ml;
                if (file_rd(f, h, 4) != 4) break;
                dl = be32(h);
                p += 4 + dl + 16;
                if (f->vt->seek(f, (int64_t)p, 0) || file_rd(f, h, 4) != 4) break;
                if (be32(h) > 0 && p + 4 + be32(h) <= pos + 4 + bl && (!ok || ptype == 3)) {
                    *off = p + 4;
                    *len = be32(h);
                    ok = 1;
                    if (ptype == 3) break;
                }
            }
        }
        pos += 4 + bl;
    }
out:
    f->vt->close(f);
    f->vt->del(f);
    return ok;
}

static uint64_t be64(const uint8_t *p)
{
    return ((uint64_t)be32(p) << 32) | be32(p + 4);
}

static int mp4_picture(const char *path, uint32_t *off, uint32_t *len)
{
    static const char *const tags[6] = { "moov", "udta", "meta", "ilst", "covr", "data" };
    struct { uint64_t pos, end; uint8_t lvl; } st[8];
    int sp = 1, atoms = 0, ok = 0;
    fs_file_t *f = fs_file_open(path);
    if (!f) return 0;
    st[0].pos = 0;
    st[0].end = (uint64_t)fs_file_size(f);
    st[0].lvl = 0;
    while (sp > 0 && atoms < 512) {
        uint64_t cur = st[sp - 1].pos, end = st[sp - 1].end;
        uint8_t lvl = st[sp - 1].lvl, hdr[8];
        uint32_t s32;
        uint64_t hlen = 8, bend;
        if (cur >= end || end - cur < 8) { sp--; continue; }
        if (f->vt->seek(f, (int64_t)cur, 0) || file_rd(f, hdr, 8) != 8) { sp--; continue; }
        atoms++;
        s32 = be32(hdr);
        if (s32 == 1) {
            uint8_t ext[8];
            if (end - cur < 16 || file_rd(f, ext, 8) != 8) break;
            hlen = 16;
            bend = cur + be64(ext);
        } else if (s32 == 0) {
            bend = end;
        } else if (s32 < 8) {
            break;
        } else {
            bend = cur + s32;
        }
        if (bend > end || bend < cur + hlen) { st[sp - 1].pos = end; continue; }
        st[sp - 1].pos = bend;
        if (bend == cur + hlen || memcmp(hdr + 4, tags[lvl], 4) != 0) continue;
        {
            uint64_t pay = cur + hlen;
            if (lvl == 5) {
                uint8_t dh[10];
                if (bend > pay + 10 && f->vt->seek(f, (int64_t)pay, 0) == 0 &&
                    file_rd(f, dh, 10) == 10) {
                    uint32_t tind = be32(dh);
                    if ((tind == 13u || tind == 0u) && dh[8] == 0xffu && dh[9] == 0xd8u) {
                        *off = (uint32_t)(pay + 8);
                        *len = (uint32_t)(bend - (pay + 8));
                        ok = 1;
                        break;
                    }
                }
                continue;
            }
            if (lvl == 2) {
                uint8_t probe[8];
                if (bend > pay + 8 && f->vt->seek(f, (int64_t)pay, 0) == 0 &&
                    file_rd(f, probe, 8) == 8 &&
                    memcmp(probe + 4, "hdlr", 4) != 0 && memcmp(probe + 4, "ilst", 4) != 0)
                    pay += 4;
            }
            if (sp < 8 && pay < bend) {
                st[sp].pos = pay;
                st[sp].end = bend;
                st[sp].lvl = (uint8_t)(lvl + 1);
                sp++;
            }
        }
    }
    f->vt->close(f);
    f->vt->del(f);
    return ok;
}

static uint32_t syncsafe32(const uint8_t *p)
{
    return ((uint32_t)(p[0] & 0x7fu) << 21) | ((uint32_t)(p[1] & 0x7fu) << 14) |
           ((uint32_t)(p[2] & 0x7fu) << 7) | (uint32_t)(p[3] & 0x7fu);
}

static int mp3_picture(const char *path, uint32_t *off, uint32_t *len)
{
    uint8_t h10[10];
    uint32_t pos = 10, end, ver, flags, frames = 0;
    int ok = 0;
    fs_file_t *f = fs_file_open(path);
    if (!f) return 0;
    if (file_rd(f, h10, 10) != 10 || memcmp(h10, "ID3", 3) != 0 ||
        h10[3] < 2 || h10[3] > 4)
        goto out;
    ver = h10[3];
    flags = h10[5];
    end = 10u + syncsafe32(h10 + 6);
    if ((flags & 0x40u) && pos + 4 <= end) {
        uint8_t eb[4];
        if (f->vt->seek(f, (int64_t)pos, 0) || file_rd(f, eb, 4) != 4) goto out;
        pos += (ver == 4) ? syncsafe32(eb) : (4u + be32(eb));
    }
    while (pos + (ver == 2 ? 6u : 10u) <= end && frames++ < 256) {
        uint8_t fh[10];
        uint32_t hsz = (ver == 2) ? 6u : 10u, fsz, fstart;
        if (f->vt->seek(f, (int64_t)pos, 0) || file_rd(f, fh, (int)hsz) != (int)hsz) break;
        if (fh[0] == 0) break;
        if (ver == 2) fsz = ((uint32_t)fh[3] << 16) | ((uint32_t)fh[4] << 8) | fh[5];
        else if (ver == 4) { fsz = syncsafe32(fh + 4); if (pos + 10u + fsz > end) fsz = be32(fh + 4); }
        else fsz = be32(fh + 4);
        fstart = pos + hsz;
        pos = fstart + fsz;
        if (!fsz || pos > end) break;
        if ((ver == 2 && memcmp(fh, "PIC", 3) == 0) ||
            (ver != 2 && memcmp(fh, "APIC", 4) == 0)) {
            uint8_t tmp[256];
            uint32_t rn = fsz < sizeof tmp ? fsz : (uint32_t)sizeof tmp;
            uint32_t p = 0, ptype;
            uint8_t enc;
            if (ver == 4 && (fh[9] & 0x01u) && fsz > 4) { fstart += 4; fsz -= 4; }
            if (f->vt->seek(f, (int64_t)fstart, 0) || file_rd(f, tmp, (int)rn) != (int)rn)
                continue;
            enc = tmp[p++];
            if (ver == 2) {
                if (p + 3 >= rn) continue;
                p += 3;
            } else {
                while (p < rn && tmp[p] != 0) p++;
                if (p >= rn) continue;
                p++;
            }
            if (p >= rn) continue;
            ptype = tmp[p++];
            if (enc == 1 || enc == 2) {
                while (p + 1 < rn && (tmp[p] != 0 || tmp[p + 1] != 0)) p += 2;
                if (p + 1 >= rn) continue;
                p += 2;
            } else {
                while (p < rn && tmp[p] != 0) p++;
                if (p >= rn) continue;
                p++;
            }
            if (p + 2 <= fsz) {
                uint8_t soi[2];
                if (f->vt->seek(f, (int64_t)(fstart + p), 0) == 0 && file_rd(f, soi, 2) == 2 &&
                    soi[0] == 0xffu && soi[1] == 0xd8u) {
                    if (!ok || ptype == 3) {
                        *off = fstart + p;
                        *len = fsz - p;
                        ok = 1;
                        if (ptype == 3) break;
                    }
                }
            }
        }
    }
out:
    f->vt->close(f);
    f->vt->del(f);
    return ok;
}

int fs_art_embedded_picture(const char *path, uint32_t *off, uint32_t *len)
{
    int n = (int)strlen(path);
    if (n > 5 && path[n - 5] == '.' && (path[n - 4] | 32) == 'f' &&
        (path[n - 3] | 32) == 'l' && (path[n - 2] | 32) == 'a' && (path[n - 1] | 32) == 'c')
        return flac_picture(path, off, len);
    if (n > 4 && path[n - 4] == '.' && (path[n - 3] | 32) == 'm' &&
        (((path[n - 2] | 32) == '4' && ((path[n - 1] | 32) == 'a' || (path[n - 1] | 32) == 'b')) ||
         ((path[n - 2] | 32) == 'p' && (path[n - 1] | 32) == '4')))
        return mp4_picture(path, off, len);
    if (n > 4 && path[n - 4] == '.' && (path[n - 3] | 32) == 'm' &&
        (path[n - 2] | 32) == 'p' && (path[n - 1] | 32) == '3')
        return mp3_picture(path, off, len);
    return 0;
}

/* ---- album folder registry ---- */
typedef struct fs_cov {
    struct fs_cov *next;
    uint32_t *blk;
    uint32_t *nat;
    uint64_t key;
    uint32_t gen;
    uint32_t id;
    char dir[1];
} fs_cov_t;

static fs_cov_t *covs;
static uint32_t ncovs;
static uint32_t covs_gen = 1u;
static int art_gen;

static void resolve_cover(fs_cov_t *c, const char *path, int dlen)
{
    static const char *const names[] = {
        "cover.jpg", "folder.jpg", "front.jpg", "cover.jpeg", "albumart.jpg", NULL
    };
    static const char dbpath[] = FS_ARTDB_FILE;
    uint32_t pixoff, soff, slen;
    char src[100], buf[300];
    int i, j, k, rc;

    c->blk = NULL;
    c->nat = NULL;
    c->gen = covs_gen;

    rc = fs_artdb_lookup(c->key, &pixoff, &soff, &slen, src, (int)sizeof src);
    if (rc < 0) return;
    if (rc > 0) {
        memcpy(buf, path, (size_t)dlen);
        for (j = 0, i = dlen; src[j] && i < (int)sizeof(buf) - 1; j++)
            buf[i++] = src[j];
        buf[i] = 0;
        if (slen) {
            c->blk = fs_malloc((uint32_t)(16 + i + 1));
            if (c->blk) {
                c->blk[0] = ARTMAGIC2;
                c->blk[1] = soff;
                c->blk[2] = slen;
                memcpy(c->blk + 3, buf, (size_t)(i + 1));
            }
        } else {
            c->blk = fs_malloc((uint32_t)(8 + i + 1));
            if (c->blk) {
                c->blk[0] = ARTMAGIC;
                memcpy(c->blk + 1, buf, (size_t)(i + 1));
            }
        }
        if (c->blk) {
            c->nat = fs_malloc((uint32_t)(16 + sizeof dbpath));
            if (c->nat) {
                c->nat[0] = ARTMAGIC3;
                c->nat[1] = (uint32_t)(uintptr_t)c->blk;
                c->nat[2] = (uint32_t)c->key;
                c->nat[3] = (uint32_t)(c->key >> 32);
                memcpy(c->nat + 4, dbpath, sizeof dbpath);
            }
        }
        return;
    }

    for (k = 0; names[k]; k++) {
        fs_file_t *f;
        memcpy(buf, path, (size_t)dlen);
        for (j = 0, i = dlen; names[k][j] && i < (int)sizeof(buf) - 1; j++)
            buf[i++] = names[k][j];
        buf[i] = 0;
        f = fs_file_open(buf);
        if (f) {
            f->vt->close(f);
            f->vt->del(f);
            c->blk = fs_malloc((uint32_t)(8 + i + 1));
            if (c->blk) {
                c->blk[0] = ARTMAGIC;
                memcpy(c->blk + 1, buf, (size_t)(i + 1));
            }
            break;
        }
    }
}

static fs_cov_t *cov_of(const char *path, int dlen)
{
    static fs_cov_t *last;
    fs_cov_t *c;
    if (last && !memcmp(last->dir, path, (size_t)dlen) && !last->dir[dlen])
        return last;
    for (c = covs; c; c = c->next)
        if (!memcmp(c->dir, path, (size_t)dlen) && !c->dir[dlen])
            return (last = c);
    if (ncovs >= 0xffffffu) return NULL;
    c = fs_malloc((uint32_t)(sizeof(*c) + (size_t)dlen + 1));
    if (!c) return NULL;
    memcpy(c->dir, path, (size_t)dlen);
    c->dir[dlen] = 0;
    c->key = fs_artdb_key(c->dir);
    c->blk = NULL;
    c->nat = NULL;
    c->gen = covs_gen - 1u;
    c->id = ART_ID0 + ncovs++;
    c->next = covs;
    covs = c;
    return (last = c);
}

static void cov_fresh(fs_cov_t *c)
{
    int n = 0;
    if (c->gen == covs_gen) return;
    while (c->dir[n]) n++;
    resolve_cover(c, c->dir, n);
}

static fs_cov_t *find_cover(const char *path, int dlen)
{
    fs_cov_t *c = cov_of(path, dlen);
    if (c) cov_fresh(c);
    return c;
}

static fs_cov_t *cov_by_id(uint32_t id)
{
    fs_cov_t *c;
    for (c = covs; c; c = c->next)
        if (c->id == id) return c;
    return NULL;
}

void fs_art_note(const uint8_t *track)
{
    char path[300];
    int n = fs_track_path(track + 0xc0, path, (int)sizeof path), d;
    fs_cov_t *c;
    uint32_t id;
    if (n <= 0) return;
    for (d = n; d > 0 && path[d - 1] != '\\'; d--);
    c = cov_of(path, d);
    if (!c) return;
    id = *(const uint32_t *)(track + TrackData_artwork_id);
    if ((id & 0xff000000u) == ART_ID0)
        c->id = id;
}

/* ---- JPEG decode (rbjpeg + TJpgDec fallback) ---- */
typedef struct {
    fs_file_t *f;
    uint8_t *b;
    int pos, len;
} jr_t;

static int jr_fill(jr_t *r)
{
    int n = r->f->vt->read(r->f, r->b, JRBUF, 2);
    if (n > 0) dcache_inv_range(r->b, (uint32_t)n);
    r->pos = 0;
    r->len = n > 0 ? n : 0;
    return r->len;
}

static int jr_read(void *ctx, void *buf, int n)
{
    jr_t *r = ctx;
    int done = 0;
    while (done < n) {
        int k;
        if (r->pos >= r->len && !jr_fill(r)) break;
        k = r->len - r->pos;
        if (k > n - done) k = n - done;
        if (buf) memcpy((uint8_t *)buf + done, r->b + r->pos, (size_t)k);
        r->pos += k;
        done += k;
    }
    return done;
}

static int jr_skip(void *ctx, int n)
{
    return jr_read(ctx, NULL, n) == n ? 0 : 1;
}

static int decode_tj(const char *path, int w, int h, int stride, uint8_t *dst)
{
    jr_t r;
    void *work, *braw;
    uint32_t *acc;
    uint16_t *pix;
    int rc = 9, y;
    uint32_t off, len;

    cov_span(path, &off, &len);
    r.f = fs_file_open(path);
    if (!r.f) return 8;
    if (off && r.f->vt->seek(r.f, (int64_t)off, 0)) {
        r.f->vt->close(r.f);
        r.f->vt->del(r.f);
        return 8;
    }
    braw = fs_malloc(JRBUF + 32u);
    work = fs_malloc(9800u);
    acc = fs_malloc((uint32_t)(w * h * 16));
    pix = fs_malloc((uint32_t)(w * h * 2));
    if (braw && work && acc && pix) {
        r.b = (uint8_t *)(((uintptr_t)braw + 31u) & ~(uintptr_t)31u);
        r.pos = r.len = 0;
        memset(acc, 0, (size_t)(w * h * 16));
        rc = cover_decode(jr_read, jr_skip, &r, w, h, pix, work, acc);
        if (!rc) {
            for (y = 0; y < h; y++) {
                memcpy(dst + y * stride, pix + y * w, (size_t)(w * 2));
                if (stride > w * 2)
                    memset(dst + y * stride + w * 2, 0, (size_t)(stride - w * 2));
            }
        }
    }
    if (braw) fs_free(braw);
    if (work) fs_free(work);
    if (acc) fs_free(acc);
    if (pix) fs_free(pix);
    r.f->vt->close(r.f);
    r.f->vt->del(r.f);
    return rc;
}

static int decode_file(const char *path, int w, int h, int stride, uint8_t *dst, int tj_ok)
{
    fs_file_t *f;
    uint8_t *raw = NULL, *buf;
    void *work = NULL;
    int rc = 8, n, len = 0, sz;
    uint32_t off, plen;

    cov_span(path, &off, &plen);
    f = fs_file_open(path);
    if (!f) return 8;
    sz = fs_file_size(f);
    if (plen) {
        sz = (int)plen;
        if (f->vt->seek(f, (int64_t)off, 0)) { rc = 0x23; goto out; }
    }
    if (sz <= 0 || sz > JPG_MAX) { rc = 0x20; goto out; }
    raw = fs_malloc((uint32_t)(((sz + 31) & ~31) + 64));
    if (!raw) { rc = 0x21; goto out; }
    buf = (uint8_t *)(((uintptr_t)raw + 31u) & ~(uintptr_t)31u);
    while (len < sz) {
        int want = sz - len;
        if (want > 0x40000) want = 0x40000;
        n = f->vt->read(f, buf + len, (want + 31) & ~31, 2);
        if (n <= 0) break;
        len += n;
    }
    if (len > sz) len = sz;
    dcache_inv_range(buf, (uint32_t)((len + 31) & ~31));
    work = fs_malloc(RBJPEG_WORK_SIZE_FOR(w, 8192));
    if (!work) { rc = 0x22; goto out; }
    rc = rbjpeg_decode(buf, (uint32_t)len, w, h, stride, dst, work,
                       RBJPEG_WORK_SIZE_FOR(w, 8192));
    if (rc) rc = 0x40 | (-rc & 0x3f);
out:
    if (work) fs_free(work);
    if (raw) fs_free(raw);
    f->vt->close(f);
    f->vt->del(f);
    if (rc && tj_ok)
        rc = decode_tj(path, w, h, stride, dst);
    if (!rc) fs_stats.art_decodes++;
    return rc;
}

/* ---- RAM pixel cache ---- */
typedef struct fs_ce {
    struct fs_ce *next;
    const char *cov;
    uint32_t w, h, stride, size, used, refs;
    uint8_t bmap[BMap_payload];
    uint8_t px[];
} fs_ce_t;

static fs_ce_t *cache;
static uint32_t cache_bytes;
static uint32_t cache_tick;
static const char *nomaster[8];
static uint32_t nomaster_n;

static void box_scale(const fs_ce_t *src, uint32_t w, uint32_t h,
                      uint32_t stride, uint8_t *dst)
{
    uint32_t x, y, sx, sy, x0, x1, y0, y1, r, g, b, n;
    for (y = 0; y < h; y++) {
        uint16_t *o = (uint16_t *)(dst + y * stride);
        y0 = y * src->h / h;
        y1 = (y + 1u) * src->h / h;
        if (y1 <= y0) y1 = y0 + 1u;
        for (x = 0; x < w; x++) {
            x0 = x * src->w / w;
            x1 = (x + 1u) * src->w / w;
            if (x1 <= x0) x1 = x0 + 1u;
            r = g = b = n = 0;
            for (sy = y0; sy < y1; sy++) {
                const uint16_t *p = (const uint16_t *)(src->px + sy * src->stride);
                for (sx = x0; sx < x1; sx++) {
                    uint16_t c = p[sx];
                    r += c >> 11;
                    g += (c >> 5) & 63u;
                    b += c & 31u;
                    n++;
                }
            }
            if (dither565) {
                uint32_t t = dith_t(x, y);
                o[x] = (uint16_t)((((r << 8) / n + t) >> 8) << 11 |
                                  (((g << 8) / n + t) >> 8) << 5 |
                                  (((b << 8) / n + t) >> 8));
            } else {
                o[x] = (uint16_t)(((r + n / 2u) / n) << 11 |
                                  ((g + n / 2u) / n) << 5 |
                                  ((b + n / 2u) / n));
            }
        }
        if (stride > w * 2u)
            memset(dst + y * stride + w * 2u, 0, stride - w * 2u);
    }
}

static void cache_trim(void)
{
    while (cache_bytes > CACHE_MAX) {
        fs_ce_t **pp, **lru = NULL;
        for (pp = &cache; *pp; pp = &(*pp)->next)
            if (!(*pp)->refs && (!lru || (*pp)->used < (*lru)->used))
                lru = pp;
        if (!lru) return;
        {
            fs_ce_t *e = *lru;
            *lru = e->next;
            cache_bytes -= e->size;
            fs_free(e);
        }
    }
}

static void cache_flush(void)
{
    fs_ce_t **pp = &cache;
    while (*pp) {
        fs_ce_t *e = *pp;
        if (e->refs) { pp = &e->next; continue; }
        *pp = e->next;
        cache_bytes -= e->size;
        fs_free(e);
    }
    nomaster_n = 0;
    memset(nomaster, 0, sizeof nomaster);
}

static fs_ce_t *ce_new(const char *cov, uint32_t w, uint32_t h, uint32_t stride,
                       const fs_ce_t *big, int *rc)
{
    fs_ce_t *e = fs_malloc((uint32_t)(sizeof(*e) + h * stride));
    if (!e) { *rc = 9; return NULL; }
    e->cov = cov;
    e->w = w;
    e->h = h;
    e->stride = stride;
    e->size = (uint32_t)(sizeof(*e) + h * stride);
    e->refs = 0;
    if (big) {
        box_scale(big, w, h, stride, e->px);
        *rc = 0;
    } else {
        *rc = decode_file(cov, (int)w, (int)h, (int)stride, e->px,
                          art_gen || w != MASTER || h != MASTER || stride != MASTER * 2u);
    }
    if (*rc) {
        fs_free(e);
        return NULL;
    }
    e->used = ++cache_tick;
    e->next = cache;
    cache = e;
    cache_bytes += e->size;
    return e;
}

static fs_ce_t *ce_from_ithmb(const char *cov, uint32_t w, uint32_t h, uint32_t stride)
{
    fs_cov_t *c;
    fs_ce_t *e;
    fs_file_t *f;
    int k, got = 0;
    uint32_t pixoff;

    for (c = covs; c && (!c->blk || blk_cov(c->blk) != cov); c = c->next);
    if (!c || !c->nat || fs_artdb_lookup(c->key, &pixoff, NULL, NULL, NULL, 0) <= 0)
        return NULL;
    for (k = 0; k < 4; k++) {
        if (w == (uint32_t)afmt[k].side && h == (uint32_t)afmt[k].side &&
            stride * h == (uint32_t)afmt[k].size)
            break;
    }
    if (k == 4) return NULL;
    f = fs_file_open(blk_cov(c->nat));
    if (!f) return NULL;
    e = fs_malloc((uint32_t)(sizeof(*e) + h * stride));
    if (e && !f->vt->seek(f, (int64_t)(pixoff + afmt_off(k)), 0)) {
        while (got < afmt[k].size) {
            int n = f->vt->read(f, e->px + got, afmt[k].size - got, 2);
            if (n <= 0) break;
            got += n;
        }
    }
    f->vt->close(f);
    f->vt->del(f);
    if (!e) return NULL;
    if (got != afmt[k].size) { fs_free(e); return NULL; }
    e->cov = cov;
    e->w = w;
    e->h = h;
    e->stride = stride;
    e->size = (uint32_t)(sizeof(*e) + h * stride);
    e->refs = 0;
    e->used = ++cache_tick;
    e->next = cache;
    cache = e;
    cache_bytes += e->size;
    return e;
}

static fs_ce_t *cache_get(const char *cov, uint32_t w, uint32_t h, uint32_t stride, int *rc)
{
    fs_ce_t *e, *big = NULL;
    for (e = cache; e; e = e->next) {
        if (e->cov != cov) continue;
        if (e->w == w && e->h == h && e->stride == stride) {
            e->used = ++cache_tick;
            *rc = 0;
            return e;
        }
        if (e->w >= w && e->h >= h && (!big || e->w < big->w))
            big = e;
    }
    e = ce_from_ithmb(cov, w, h, stride);
    if (e) {
        *rc = 0;
        e->refs++;
        cache_trim();
        e->refs--;
        return e;
    }
    if (!big && w >= MASTER_MIN && h >= MASTER_MIN && w <= MASTER && h <= MASTER &&
        (w < MASTER || h < MASTER)) {
        uint32_t i;
        for (i = 0; i < 8u && nomaster[i] != cov; i++);
        if (i == 8u && !(big = ce_new(cov, MASTER, MASTER, MASTER * 2u, NULL, rc)))
            nomaster[nomaster_n++ & 7u] = cov;
    }
    e = ce_new(cov, w, h, stride, big, rc);
    if (e) {
        e->refs++;
        cache_trim();
        e->refs--;
    }
    return e;
}

static int decode_cover(const char *path, int w, int h, int stride, uint8_t *dst)
{
    int rc = 0;
    fs_ce_t *e = cache_get(path, (uint32_t)w, (uint32_t)h, (uint32_t)stride, &rc);
    if (e) memcpy(dst, e->px, (size_t)(h * stride));
    return rc;
}

int fs_art_decode_set(const char *src, uint32_t srcoff, uint32_t srclen, uint8_t *out)
{
    uint32_t *blk;
    int i, n = (int)strlen(src), rc = 0;
    blk = fs_malloc((uint32_t)(16 + n + 1));
    if (!blk) return -2;
    if (srclen) {
        blk[0] = ARTMAGIC2;
        blk[1] = srcoff;
        blk[2] = srclen;
        memcpy(blk + 3, src, (size_t)(n + 1));
    } else {
        blk[0] = ARTMAGIC;
        memcpy(blk + 1, src, (size_t)(n + 1));
    }
    art_gen = 1;
    for (i = 0; i < 4 && !rc; i++) {
        rc = decode_cover(blk_cov(blk), afmt[i].side, afmt[i].side,
                          afmt[i].size / afmt[i].side, out + afmt_off(i));
    }
    art_gen = 0;
    cache_flush();
    fs_free(blk);
    return rc;
}

void fs_art_new_library(void)
{
    covs_gen++;
    cache_flush();
}

/* ---- virtual stream bindings for GetThumbLocation / Seek / Read ---- */
struct fs_geo {
    uint16_t w, h, stride;
};

struct fs_bind {
    void *stream;
    const char *cov;
    const char *db;
    fs_ce_t *ce;
    uint32_t w, h, stride, size, pos, seq, dboff, t;
};

static struct fs_geo geos[NGEO];
static uint32_t ngeo;
static struct fs_bind binds[NBIND];
static uint32_t bind_seq;

static void bind_free(struct fs_bind *s)
{
    if (s->ce && s->ce->refs) s->ce->refs--;
    s->ce = NULL;
    s->db = NULL;
    s->stream = NULL;
}

static void bind_sweep(void)
{
    uint32_t now = Clock_GetMicroseconds(), i;
    for (i = 0; i < NBIND; i++) {
        if (binds[i].stream && binds[i].ce && now - binds[i].t > 5000000u) {
            if (binds[i].ce->refs) binds[i].ce->refs--;
            binds[i].ce = NULL;
        }
    }
}

void fs_art_unload(void)
{
    uint32_t i;
    for (i = 0; i < NBIND; i++)
        if (binds[i].stream) bind_free(&binds[i]);
    cache_flush();
}

static int geo_index(uint32_t w, uint32_t h, uint32_t stride)
{
    uint32_t i;
    for (i = 0; i < ngeo; i++)
        if (geos[i].w == w && geos[i].h == h && geos[i].stride == stride)
            return (int)i;
    if (ngeo >= NGEO) return -1;
    geos[ngeo].w = (uint16_t)w;
    geos[ngeo].h = (uint16_t)h;
    geos[ngeo].stride = (uint16_t)stride;
    return (int)(ngeo++);
}

static struct fs_bind *bind_of(void *stream)
{
    uint32_t i;
    for (i = 0; i < NBIND; i++)
        if (binds[i].stream == stream) return &binds[i];
    return NULL;
}

static int is_ours_img(uint8_t *img)
{
    uint8_t *th;
    uint32_t *blk;
    if (!img || !FS_IS_DRAM(img)) return 0;
    th = *(uint8_t **)(img + 36);
    if (!th || !FS_IS_DRAM(th)) return 0;
    blk = *(uint32_t **)(th + 24);
    return !((uintptr_t)blk & 3u) && FS_IS_DRAM(blk) && is_art_blk(blk);
}

/* ---- synthetic ArtworkImage creation & Apple hooks ---- */
static int in_img_by_id;

static uint8_t *call_img_by_id_orig(void *lib, uint32_t id, const void *next)
{
    uint8_t *img;
    if (next)
        return (uint8_t *)(uintptr_t)fs_api->hook_next(next, (uint32_t)(uintptr_t)lib, id,
                                                       0, 0, 0, 0);
    in_img_by_id = 1;
    img = (uint8_t *)ArtworkDatabase_FindById(lib, id);
    in_img_by_id = 0;
    return img;
}

static uint8_t *cov_image(void *lib, fs_cov_t *c, const uint8_t *track, const void *next)
{
    uint32_t *blk = c->nat ? c->nat : c->blk;
    uint8_t *img, *th;
    int i;
    if (!blk) return NULL;
    img = call_img_by_id_orig(lib, c->id, next);
    if (img) {
        if (!is_ours_img(img)) return NULL;
        for (i = 0; i < 4; i++) {
            th = ArtworkThumb_Iter(img, NULL, afmt[i].fmt);
            if (th) *(uint32_t *)(th + 24) = (uint32_t)(uintptr_t)blk;
        }
        return img;
    }
    img = ArtworkImage_New(lib, c->id);
    if (!img) return NULL;
    if (track) {
        *(uint32_t *)(img + 16) = *(const uint32_t *)(track + 0x110);
        *(uint32_t *)(img + 20) = *(const uint32_t *)(track + 0x114);
    }
    for (i = 0; i < 4; i++) {
        th = ArtworkThumb_New(img, afmt[i].fmt, 0);
        if (!th) continue;
        *(uint32_t *)(th + 16) = 0;
        *(uint16_t *)(th + 20) = (uint16_t)afmt[i].side;
        *(uint16_t *)(th + 22) = (uint16_t)afmt[i].side;
        *(uint32_t *)(th + 24) = (uint32_t)(uintptr_t)blk;
        *(uint32_t *)(th + 28) = (uint32_t)afmt[i].size;
    }
    return img;
}

void *fs_hook_img_by_id(void *lib, uint32_t id, const void *next)
{
    fs_cov_t *c;
    uint32_t norm;
    if (in_img_by_id || !lib)
        return (void *)(uintptr_t)fs_api->hook_next(next, (uint32_t)(uintptr_t)lib, id,
                                                    0, 0, 0, 0);
    norm = ((id & 0xff000000u) == (ART_ID0 - ART_ALIAS)) ? (id + ART_ALIAS) : id;
    if ((norm & 0xff000000u) == ART_ID0 && (c = cov_by_id(norm))) {
        cov_fresh(c);
        return cov_image(lib, c, NULL, next);
    }
    return (void *)(uintptr_t)fs_api->hook_next(next, (uint32_t)(uintptr_t)lib, id,
                                                0, 0, 0, 0);
}

void *fs_hook_find_image(void *lib, uint8_t *track, const void *next)
{
    void *r = (void *)(uintptr_t)fs_api->hook_next(next, (uint32_t)(uintptr_t)lib,
                                                   (uint32_t)(uintptr_t)track, 0, 0, 0, 0);
    char path[300];
    uint32_t *blk;
    fs_cov_t *c;
    int n, d;
    if (r || !lib || !track || *(const uint32_t *)(track + TrackData_artwork_id))
        return r;
    n = fs_track_path(track + 0xc0, path, (int)sizeof path);
    if (n < 6 || !fs_is_audio_ext(path, n) ||
        (!fs_is_music_folder(path, n) &&
         !(path[n - 5] == '.' && (path[n - 4] | 32) == 'f' && (path[n - 1] | 32) == 'c')))
        return NULL;
    for (d = n; d > 0 && path[d - 1] != '\\'; d--);
    c = find_cover(path, d);
    blk = c ? (c->nat ? c->nat : c->blk) : NULL;
    if (!blk) return NULL;
    return cov_image(lib, c, track, NULL);
}

void fs_hook_thumb_load(uint8_t *view, void *alloc, const void *next)
{
    uint8_t *th = view ? *(uint8_t **)(view + 20) : NULL;
    uint8_t *buf, *hdr;
    uint32_t *blk = NULL, size, geo[8], tmp[24];
    int rc;

    if (th) {
        blk = *(uint32_t **)(th + 24);
        if (((uintptr_t)blk & 3u) || !FS_IS_DRAM(blk) || !is_art_blk(blk))
            th = NULL;
    }
    if (!th) {
        fs_api->hook_next(next, (uint32_t)(uintptr_t)view, (uint32_t)(uintptr_t)alloc,
                          0, 0, 0, 0);
        return;
    }
    if (*(void **)(view + 4)) return;
    size = *(uint32_t *)(th + 28);
    buf = NULL;
    if (alloc && (buf = ArtworkAlloc_A(alloc, (int)(size + 44u), 0, 1))) {
        *(uint8_t **)(view + 8) = buf;
        *(void **)(view + 16) = alloc;
        view[12] = 1;
    } else if (!(buf = *(uint8_t **)(view + 8))) {
        buf = ArtworkAlloc_B((int)(size + 44u), 1);
        *(uint8_t **)(view + 8) = buf;
        view[12] = 0;
        if (!buf) return;
    }
    hdr = (uint8_t *)((((uintptr_t)buf + 43u) & ~(uintptr_t)15u) - 28u);
    ArtworkGeo_Init(tmp, 0, 0);
    ArtworkGeo_Get(geo, tmp, *(const int16_t *)(view + 24));
    ArtworkGeo_Free(tmp);
    if (!geo[0] || !geo[1] || geo[2] * geo[0] > size || geo[2] < geo[1] * 2u)
        return;

    rc = 1;
    if (blk[0] == ARTMAGIC3) {
        int k = afmt_index(*(const int16_t *)(view + 24));
        uint32_t pixoff = 0;
        fs_file_t *f = NULL;
        if (k >= 0 && geo[1] == (uint32_t)afmt[k].side && geo[0] == (uint32_t)afmt[k].side &&
            geo[2] * geo[0] == (uint32_t)afmt[k].size &&
            fs_artdb_lookup(blk_key(blk), &pixoff, NULL, NULL, NULL, 0) > 0 &&
            (f = fs_file_open(blk_cov(blk)))) {
            int got = 0;
            if (!f->vt->seek(f, (int64_t)(pixoff + afmt_off(k)), 0)) {
                while (got < afmt[k].size) {
                    int n = f->vt->read(f, hdr + 28 + got, afmt[k].size - got, 2);
                    if (n <= 0) break;
                    got += n;
                }
                rc = (got == afmt[k].size) ? 0 : 2;
            }
            f->vt->close(f);
            f->vt->del(f);
        }
        if (rc)
            rc = decode_cover(blk_cov(blk_jpeg(blk)), (int)geo[1], (int)geo[0],
                              (int)geo[2], hdr + 28);
    } else {
        rc = decode_cover(blk_cov(blk), (int)geo[1], (int)geo[0], (int)geo[2], hdr + 28);
    }
    if (rc) return;

    ((uint32_t *)hdr)[2] = 0;
    ((uint32_t *)hdr)[3] = 0;
    ((uint32_t *)hdr)[4] = geo[0];
    ((uint32_t *)hdr)[5] = geo[1];
    ((uint16_t *)hdr)[2] = (uint16_t)geo[2];
    ((uint16_t *)hdr)[3] = (uint16_t)geo[6];
    ((uint16_t *)hdr)[0] = 0x565u;
    ((uint32_t *)hdr)[6] = size;
    dcache_clean_range(hdr, size + 28u);
    *(uint8_t **)(view + 4) = hdr;
}

uint32_t fs_hook_gtl(void *db, uint32_t id, uint32_t fmt, void *out_path,
                     const void *next, uint32_t *out_off, uint32_t *out_size)
{
    uint8_t *img, *th;
    uint32_t *blk, geo[8], tmp[24], h, w, stride;
    int g;
    const char *cov;

    if (!db)
        return fs_api->hook_next(next, (uint32_t)(uintptr_t)db, id, fmt,
                                 (uint32_t)(uintptr_t)out_path,
                                 (uint32_t)(uintptr_t)out_off,
                                 (uint32_t)(uintptr_t)out_size);
    img = (uint8_t *)ArtworkDatabase_FindById(*(void **)((uint8_t *)db + 64), id);
    if (!is_ours_img(img))
        return fs_api->hook_next(next, (uint32_t)(uintptr_t)db, id, fmt,
                                 (uint32_t)(uintptr_t)out_path,
                                 (uint32_t)(uintptr_t)out_off,
                                 (uint32_t)(uintptr_t)out_size);

    th = *(uint8_t **)(img + 36);
    blk = *(uint32_t **)(th + 24);
    ArtworkGeo_Init(tmp, 0, 0);
    ArtworkGeo_Get(geo, tmp, (int16_t)fmt);
    ArtworkGeo_Free(tmp);
    h = geo[0];
    w = geo[1];
    stride = geo[2];
    if (!h || !w || w > 640u || h > 640u || stride < w * 2u)
        return 0;

    g = geo_index(w, h, stride);
    if (g < 0) return 0;

    /* Pass an existing on-disk file path so Apple's stream open succeeds, while
     * encoding blk (which may be ARTMAGIC3 for covers.db) in the marker offset. */
    cov = blk_cov(blk_jpeg(blk));
    NativeString_AssignUtf8Len(out_path, cov, (int)strlen(cov));
    *out_off = AMARK | ((uint32_t)g << 24) |
               (((uint32_t)(uintptr_t)blk - FS_DRAM_BASE) >> 2);
    *out_size = h * stride;
    return 1;
}

int fs_hook_seek(void *stream, uint32_t pad, uint32_t off_lo, uint32_t off_hi,
                 const void *next, int whence)
{
    struct fs_bind *s;
    uint32_t *blk, g, i;

    bind_sweep();
    s = bind_of(stream);
    if (s) bind_free(s);

    if ((off_lo & 0xf0000000u) != AMARK || off_hi != 0u)
        return (int)fs_api->hook_next(next, (uint32_t)(uintptr_t)stream, pad,
                                      off_lo, off_hi, (uint32_t)whence, 0);

    g = (off_lo >> 24) & 15u;
    blk = (uint32_t *)(uintptr_t)(FS_DRAM_BASE + ((off_lo & 0xffffffu) << 2));
    if (g >= ngeo || !FS_IS_DRAM(blk) || !is_art_blk(blk))
        return (int)fs_api->hook_next(next, (uint32_t)(uintptr_t)stream, pad,
                                      off_lo, off_hi, (uint32_t)whence, 0);

    if (!s) {
        for (i = 0; i < NBIND && binds[i].stream; i++);
        if (i == NBIND) {
            s = &binds[0];
            for (i = 1; i < NBIND; i++)
                if (binds[i].seq < s->seq) s = &binds[i];
            bind_free(s);
        } else {
            s = &binds[i];
        }
    }
    s->stream = stream;
    s->cov = blk_cov(blk_jpeg(blk));
    s->db = NULL;
    s->ce = NULL;
    s->w = geos[g].w;
    s->h = geos[g].h;
    s->stride = geos[g].stride;
    s->size = s->h * s->stride;
    s->pos = 0;
    s->seq = ++bind_seq;
    s->t = Clock_GetMicroseconds();
    if (blk[0] == ARTMAGIC3 && s->w == 320u && s->h == 320u &&
        s->size == (uint32_t)afmt[1].size &&
        fs_artdb_lookup(blk_key(blk), &s->dboff, NULL, NULL, NULL, 0) > 0) {
        s->db = blk_cov(blk);
        s->dboff += afmt_off(1);
    }
    return 0;
}

int fs_hook_read(void *stream, uint32_t len, void *buf, uint32_t *got,
                 const void *next, uint32_t flags)
{
    struct fs_bind *s = bind_of(stream);
    uint32_t n;
    int rc;

    if (!s)
        return (int)fs_api->hook_next(next, (uint32_t)(uintptr_t)stream, len,
                                      (uint32_t)(uintptr_t)buf, (uint32_t)(uintptr_t)got,
                                      flags, 0);

    s->t = Clock_GetMicroseconds();
    if (s->db && !s->ce) {
        fs_file_t *f = fs_file_open(s->db);
        int rgot = 0, k;
        n = len;
        if (n > s->size - s->pos) n = s->size - s->pos;
        if (f && !f->vt->seek(f, (int64_t)(s->dboff + s->pos), 0)) {
            while (rgot < (int)n &&
                   (k = f->vt->read(f, (uint8_t *)buf + rgot, (int)n - rgot, 2)) > 0)
                rgot += k;
        }
        if (f) {
            f->vt->close(f);
            f->vt->del(f);
        }
        if (rgot == (int)n) {
            dcache_clean_range(buf, n);
            s->pos += n;
            if (got) *got = n;
            if (s->pos >= s->size) bind_free(s);
            return 0;
        }
        s->db = NULL;
    }

    if (!s->ce) {
        s->ce = cache_get(s->cov, s->w, s->h, s->stride, &rc);
        if (!s->ce) {
            bind_free(s);
            if (got) *got = 0;
            return 5;
        }
        s->ce->refs++;
    }
    n = len;
    if (n > s->size - s->pos) n = s->size - s->pos;
    if (!s->ce) {
        if (got) *got = 0;
        return 5;
    }
    memcpy(buf, s->ce->px + s->pos, n);
    dcache_clean_range(buf, n);
    s->pos += n;
    if (got) *got = n;
    if (s->pos >= s->size) bind_free(s);
    return 0;
}

uint32_t fs_hook_bitmap_blit(uint32_t context, uint32_t source, uint32_t source_rect,
                             uint32_t rect_addr, const void *next, uint32_t alpha,
                             uint32_t flags, uint32_t view)
{
    if (!view || !rect_addr || !context)
        return fs_api->hook_next7(next, context, source, source_rect, rect_addr, alpha, flags,
                                  view);

    uint32_t view_id = RV_FIELD(view, View_id, uint32_t) & 0x7fffffffu;
    if (view_id != RES_MediaMenuPreview_Image_View)
        return fs_api->hook_next7(next, context, source, source_rect, rect_addr, alpha, flags,
                                  view);

    void *nav = Navigator_Get();
    void *top = nav ? RV_FIELD(nav, Navigator_top_controller, void *) : NULL;
    if (!top || !FS_IS_DRAM(top))
        return fs_api->hook_next7(next, context, source, source_rect, rect_addr, alpha, flags,
                                  view);

    uint8_t *def = (uint8_t *)top + MainMediaMenuController_screen_definition;
    if (RV_FIELD(def, ScreenDefinition_screen, uint32_t) != RES_MainMenus_Main_Screen ||
        RV_FIELD(def, ScreenDefinition_layout, uint32_t) != RES_MainMenus_NowPlaying_Layout)
        return fs_api->hook_next7(next, context, source, source_rect, rect_addr, alpha, flags,
                                  view);

    uint32_t art_id = 0;
    void *player = rv_player_lock();
    if (player) {
        uint32_t item_buf[(MediaItem_bytes + 3u) / 4u];
        struct MediaItem *item = rv_media_item(item_buf);
        rv_player_current(player, item);
        if (rv_item_valid(item)) {
            void *record = RV_FIELD(item, MediaItem_record, void *);
            if (record && FS_IS_DRAM(record))
                art_id = RV_FIELD(record, TrackData_artwork_id, uint32_t);
        }
        MediaItem_Destroy(item);
        rv_player_unlock(player);
    }

    uint32_t norm = ((art_id & 0xff000000u) == (ART_ID0 - ART_ALIAS))
                        ? (art_id + ART_ALIAS)
                        : art_id;
    if ((norm & 0xff000000u) != ART_ID0)
        return fs_api->hook_next7(next, context, source, source_rect, rect_addr, alpha, flags,
                                  view);

    fs_cov_t *c = cov_by_id(norm);
    if (!c)
        return fs_api->hook_next7(next, context, source, source_rect, rect_addr, alpha, flags,
                                  view);
    cov_fresh(c);
    if (!c->blk)
        return fs_api->hook_next7(next, context, source, source_rect, rect_addr, alpha, flags,
                                  view);

    const int32_t *dr = (const int32_t *)(uintptr_t)rect_addr;
    int32_t dst_h = dr[2] - dr[0];
    int32_t dst_w = dr[3] - dr[1];
    if (dst_w <= 0 || dst_h <= 0 || dst_w > 128 || dst_h > 128)
        return fs_api->hook_next7(next, context, source, source_rect, rect_addr, alpha, flags,
                                  view);

    int rc = 0;
    uint32_t stride = (uint32_t)dst_w * 2u;
    fs_ce_t *e = cache_get(blk_cov(c->blk), (uint32_t)dst_w, (uint32_t)dst_h, stride, &rc);
    if (!e)
        return fs_api->hook_next7(next, context, source, source_rect, rect_addr, alpha, flags,
                                  view);

    uint32_t storage[Bitmap_bytes / 4];
    uint32_t src_ctx[GraphicsContext_bytes / 4];
    int32_t src_r[4] = {0, 0, dst_h, dst_w};
    e->refs++;
    memset(e->bmap, 0, BMap_payload);
    RV_FIELD(e->bmap, BMap_format, uint16_t) = BMapFormat_RGB565;
    RV_FIELD(e->bmap, BMap_stride, uint16_t) = (uint16_t)stride;
    RV_FIELD(e->bmap, BMap_depth, uint16_t) = 16;
    RV_FIELD(e->bmap, BMap_bounds + 8, int32_t) = dst_h;
    RV_FIELD(e->bmap, BMap_bounds + 12, int32_t) = dst_w;
    RV_FIELD(e->bmap, BMap_payload_bytes, uint32_t) = (uint32_t)dst_h * stride;

    Bitmap_Construct(storage);
    GraphicsContext_InitFromBitmapResource(src_ctx, storage, e->bmap);
    uint8_t old_mode = RV_FIELD((void *)(uintptr_t)context, GraphicsContext_mode, uint8_t);
    GraphicsContext_SetDrawMode((void *)(uintptr_t)context, GraphicsDrawMode_Copy);
    GraphicsContext_CopyRect((void *)(uintptr_t)context, src_ctx, src_r, dr, 255, 0);
    GraphicsContext_SetDrawMode((void *)(uintptr_t)context, old_mode);
    GraphicsContext_Destroy(src_ctx);
    Bitmap_Destroy(storage);
    e->refs--;
    return 0;
}
