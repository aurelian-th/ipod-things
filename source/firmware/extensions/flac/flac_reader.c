/* SPDX-License-Identifier: GPL-3.0-only */

/* FLAC stream reader: intercepts Apple's WAVReader for .flac files and feeds
 * whole validated FLAC frames into Apple's packet source buffer.
 * Compiled as ARM (main_ARM_SOURCES) for direct Apple File->vt calls and
 * CP15 D-cache clean+invalidate around DMA reads. */

#include "flac_ext.h"
#include "rbflac.h"
#include <stddef.h>
#include <stdint.h>

#define MAXCH 8
#define CHUNK 4096
#define SCR_SIZE (128 * 1024)
#define SEEK_MAX 2048
#define OBJ_MAGIC 0x434c4652u /* 'RFLC' */

typedef struct rv_native_file rv_native_file;
struct rv_native_file_vt {
    void *(*dtor)(rv_native_file *);
    void (*del)(rv_native_file *);
    int (*open)(rv_native_file *);
    int (*close)(rv_native_file *);
    int (*read)(rv_native_file *, void *, int, int);
    int (*seek)(rv_native_file *, int64_t, int);
    int (*s6)(rv_native_file *);
    int (*s7)(rv_native_file *);
    int (*s8)(rv_native_file *);
};
struct rv_native_file {
    const struct rv_native_file_vt *vt;
};

#ifdef FLAC_HOST_TEST

#include <stdlib.h>
#include <string.h>

#define OBJ_FILE 0x08u
#define OBJ_PATH 0x14u
#define OBJ_MAGIC_OFF 0x414u
#define OBJ_STATE_OFF 0x418u
#define FILE_BYTES 256u
#define VTABLE_SLOTS 20u

rv_native_file *host_file_ctor(void *mem, const char *path, int buf_bytes, int mode);
static void *new_mem(uint32_t bytes) { return calloc(1, bytes); }
static void del_mem(void *ptr) { free(ptr); }
static rv_native_file *file_ctor(void *mem, const char *path, int buf_bytes, int mode)
{
    return host_file_ctor(mem, path, buf_bytes, mode);
}
static void dcache_clean_inv(const void *p, int n)
{
    (void)p;
    (void)n;
}
static void os_strncpy(void *dst, const char *src, uint32_t n)
{
    strncpy((char *)dst, src, n);
}
static int os_wav_close(void *obj)
{
    rv_native_file **fp = (rv_native_file **)((uint8_t *)obj + OBJ_FILE);
    if (*fp) {
        (*fp)->vt->close(*fp);
        (*fp)->vt->del(*fp);
        *fp = NULL;
    }
    return 0;
}
static void *os_wav_dtor(void *obj)
{
    os_wav_close(obj);
    return obj;
}
static void os_wav_del(void *obj)
{
    os_wav_dtor(obj);
    free(obj);
}

#else /* target ARM build */

#include "osos-2.0.5.h"
#include "rv_libc.h"

#define OBJ_FILE WAVReader_file
#define OBJ_PATH WAVReader_path
#define OBJ_MAGIC_OFF WAVReader_magic
#define OBJ_STATE_OFF WAVReader_state
#define FILE_BYTES FileObject_Bytes
#define VTABLE_SLOTS WAVReader_vtable_slots

static void *new_mem(uint32_t bytes) { return Runtime_OperatorNew(bytes); }
static void del_mem(void *ptr) { Runtime_OperatorDelete(ptr); }
static rv_native_file *file_ctor(void *mem, const char *path, int buf_bytes, int mode)
{
    return (rv_native_file *)File_Construct(mem, path, buf_bytes, mode);
}
static void dcache_clean_inv(const void *p, int n)
{
    uintptr_t a = (uintptr_t)p & ~31u;
    uintptr_t e = (uintptr_t)p + (uintptr_t)n;
    for (; a < e; a += 32u)
        __asm__ volatile("mcr p15, 0, %0, c7, c14, 1" : : "r"(a) : "memory");
    __asm__ volatile("mcr p15, 0, %0, c7, c10, 4" : : "r"(0) : "memory");
}
static void os_strncpy(void *dst, const char *src, uint32_t n) { C_strncpy((char *)dst, src, n); }
static int os_wav_close(void *obj) { return WAVReader_Close(obj); }
static void *os_wav_dtor(void *obj) { return WAVReader_Destroy(obj); }
static void os_wav_del(void *obj) { WAVReader_Delete(obj); }

#endif

typedef struct {
    uint64_t sample;
    uint32_t off;
} SeekPt;

typedef struct {
    rv_native_file *f;
    int sr;
    int ch;
    int bps;
    int minbs;
    int maxbs;
    int maxfs;
    uint64_t total;
    uint32_t first_off;
    uint32_t fsize;
    uint32_t dur_ms;
    uint32_t bitrate;
    int och;
    int dec;
    int osr;
    rbflac_stream st;
    uint8_t *scr_raw;
    uint8_t *scr;
    SeekPt *seek;
    int nseek;
    uint32_t pos;
    uint64_t pos_sample;
    int pos_ok;
    int eof;
} FR;

static void *fr_vt[VTABLE_SLOTS];

static uint32_t ms_of(uint64_t sample, uint32_t sr)
{
    return (uint32_t)((sample * 1000u) / sr);
}

static FR *fr_of(void *obj)
{
    uint8_t *o = (uint8_t *)obj;
    if (!o || *(uint32_t *)(o + OBJ_MAGIC_OFF) != OBJ_MAGIC)
        return NULL;
    return *(FR **)(o + OBJ_STATE_OFF);
}

static int rd(rv_native_file *f, void *b, int n)
{
    int got = 0;
    while (got < n) {
        int k = f->vt->read(f, (uint8_t *)b + got, n - got, 2);
        if (k <= 0)
            break;
        got += k;
    }
    return got;
}

static int rd_at(FR *w, uint32_t off, uint8_t *dst, int n)
{
    if (w->f->vt->seek(w->f, (int64_t)off, 0))
        return 0;
    dcache_clean_inv(dst, (n + 31) & ~31);
    int r = rd(w->f, dst, n);
    if (r <= 0)
        return 0;
    dcache_clean_inv(dst, (r + 31) & ~31);
    return r;
}

static int find_frame(FR *w, const uint8_t *b, int n, int at_eof, rbflac_frame *h)
{
    rbflac_frame h2;
    for (int q = 0; q + 2 <= n; q++) {
        if (b[q] != 0xff || (b[q + 1] & 0xfe) != 0xf8)
            continue;
        if (rbflac_parse_header(&w->st, b + q, n - q, h) <= 0)
            continue;
        for (int q2 = q + h->hdrlen; q2 + 2 <= n; q2++) {
            if (b[q2] != 0xff || (b[q2 + 1] & 0xfe) != 0xf8)
                continue;
            if (rbflac_parse_header(&w->st, b + q2, n - q2, &h2) <= 0)
                continue;
            if (h2.sample == h->sample + (uint64_t)h->blocksize)
                return q;
            if (w->maxfs && q2 - q > w->maxfs + 64)
                break;
        }
        if (at_eof)
            return q;
    }
    return -1;
}

static int fr_locate(FR *w)
{
    rbflac_frame h;
    uint32_t off = w->pos;
    while (off < w->fsize) {
        int n = rd_at(w, off, w->scr, SCR_SIZE);
        if (n <= 0)
            break;
        int q = find_frame(w, w->scr, n, off + (uint32_t)n >= w->fsize || n < SCR_SIZE, &h);
        if (q >= 0) {
            w->pos = off + (uint32_t)q;
            w->pos_sample = h.sample;
            w->pos_ok = 1;
            return 1;
        }
        if (n < 64)
            break;
        off += (uint32_t)(n - 32);
    }
    w->eof = 1;
    return 0;
}

static void trunc_check(FR *w)
{
    uint32_t win = w->maxfs ? (uint32_t)w->maxfs * 2u + 4096u : 65536u;
    uint64_t s = 0, keep = 0;
    int bs = 0, have = 0, conf = 0;
    rbflac_frame h;

    if (!w->total || w->fsize == 0x7fffffffu)
        return;
    if (w->fsize <= w->first_off + 16u) {
        w->total = (uint32_t)w->maxbs;
        return;
    }
    if (win > SCR_SIZE)
        win = SCR_SIZE;
    uint32_t from = w->fsize > w->first_off + win ? w->fsize - win : w->first_off;
    int n = rd_at(w, from, w->scr, (int)win);
    if (n < 16)
        return;
    const uint8_t *p = w->scr;
    const uint8_t *e = w->scr + n - 16;
    for (; p < e; p++) {
        if (p[0] != 0xff || (p[1] & 0xfe) != 0xf8)
            continue;
        if (rbflac_parse_header(&w->st, p, 16, &h) <= 0)
            continue;
        if (!have) {
            if (h.sample + 2u * (uint64_t)w->maxbs >= w->total)
                return;
            if (from + (uint32_t)(p - w->scr) == w->first_off && h.sample == 0)
                conf = 1;
        } else if (h.sample == s + (uint64_t)bs) {
            conf = 1;
            keep = h.sample;
        }
        have = 1;
        s = h.sample;
        bs = h.blocksize;
    }
    if (!conf || keep + 2u * (uint64_t)w->maxbs >= w->total)
        return;
    w->total = keep ? keep : (uint32_t)w->maxbs;
}

static void fr_free(FR *w)
{
    if (!w)
        return;
    if (w->scr_raw)
        del_mem(w->scr_raw);
    if (w->seek)
        del_mem(w->seek);
    del_mem(w);
}

static uint32_t be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) |
           (uint32_t)p[3];
}

static uint64_t be64(const uint8_t *p)
{
    return ((uint64_t)be32(p) << 32) | be32(p + 4);
}

static int fr_setup(uint8_t *obj)
{
    rv_native_file *f = *(rv_native_file **)(obj + OBJ_FILE);
    uint8_t h[38];
    uint32_t off;
    int last = 0;

    if (!f)
        return 3;
    FR *w = (FR *)new_mem(sizeof(FR));
    if (!w)
        return 3;
    memset(w, 0, sizeof(*w));
    w->f = f;
    /* Skip any leading ID3v2 tags (e.g., EAC-ripped FLAC files) before "fLaC". */
    off = 0;
    for (int id3_hops = 0; id3_hops < 4; id3_hops++) {
        if (f->vt->seek(f, (int64_t)off, 0) || rd(f, h, 4) != 4) {
            fr_free(w);
            return 3;
        }
        if (h[0] == 'f' && h[1] == 'L' && h[2] == 'a' && h[3] == 'C') {
            off += 4u;
            break;
        }
        if (h[0] == 'I' && h[1] == 'D' && h[2] == '3') {
            if (rd(f, h + 4, 6) != 6 || (h[6] | h[7] | h[8] | h[9]) & 0x80u) {
                fr_free(w);
                return 3;
            }
            uint32_t tag_len = ((uint32_t)h[6] << 21) | ((uint32_t)h[7] << 14) |
                               ((uint32_t)h[8] << 7) | (uint32_t)h[9];
            uint32_t footer = (h[5] & 0x10u) ? 10u : 0u;
            off += 10u + tag_len + footer;
            continue;
        }
        fr_free(w);
        return 3;
    }
    if (off < 4u || h[0] != 'f' || h[1] != 'L' || h[2] != 'a' || h[3] != 'C') {
        fr_free(w);
        return 3;
    }
    while (!last) {
        if (rd(f, h, 4) != 4) {
            fr_free(w);
            return 3;
        }
        last = h[0] & 0x80;
        uint32_t len = ((uint32_t)h[1] << 16) | ((uint32_t)h[2] << 8) | (uint32_t)h[3];
        off += 4;
        if ((h[0] & 0x7f) == 0) {
            if (len < 34 || rd(f, h, 34) != 34) {
                fr_free(w);
                return 3;
            }
            w->minbs = (h[0] << 8) | h[1];
            w->maxbs = (h[2] << 8) | h[3];
            w->maxfs = (h[7] << 16) | (h[8] << 8) | h[9];
            w->sr = (h[10] << 12) | (h[11] << 4) | (h[12] >> 4);
            w->ch = ((h[12] >> 1) & 7) + 1;
            w->bps = (((h[12] & 1) << 4) | (h[13] >> 4)) + 1;
            w->total = ((uint64_t)(h[13] & 15) << 32) | ((uint64_t)h[14] << 24) |
                       ((uint64_t)h[15] << 16) | ((uint64_t)h[16] << 8) | (uint64_t)h[17];
        } else if ((h[0] & 0x7f) == 3 && len >= 18 && !w->seek) {
            uint32_t np = len / 18;
            int k = 0;
            uint8_t e[18];
            if (np > SEEK_MAX)
                np = SEEK_MAX;
            w->seek = (SeekPt *)new_mem(np * (uint32_t)sizeof(SeekPt));
            for (uint32_t i = 0; w->seek && i < np; i++) {
                if (rd(f, e, 18) != 18)
                    break;
                uint64_t sp = be64(e);
                if (sp == ~(uint64_t)0)
                    continue;
                if (k && sp <= w->seek[k - 1].sample)
                    continue;
                w->seek[k].sample = sp;
                w->seek[k].off = (uint32_t)be64(e + 8);
                k++;
            }
            w->nseek = k;
        }
        off += len;
        if (f->vt->seek(f, (int64_t)off, 0)) {
            fr_free(w);
            return 3;
        }
    }
    if (!w->sr || w->bps < 4 || w->bps > 24 || w->maxbs < 16 || w->ch < 1 || w->ch > MAXCH) {
        fr_free(w);
        return 3;
    }
    w->first_off = off;
    {
        int a = f->vt->s6(f);
        int b = f->vt->s7(f);
        uint32_t m = (uint32_t)(a > b ? a : b);
        w->fsize = m > off ? m : (m ? off : 0x7fffffffu);
    }
    w->och = w->ch >= 2 ? 2 : 1;
    w->dec = 1;
    w->osr = w->sr;
    while (w->osr > 48000 && w->dec < 4) {
        w->dec *= 2;
        w->osr /= 2;
    }
    if (w->osr > 48000 || w->osr < 8000) {
        fr_free(w);
        return 3;
    }
    w->st.sr = w->sr;
    w->st.ch = w->ch;
    w->st.bps = w->bps;
    w->st.maxbs = w->maxbs;
    w->st.flags = RBFLAC_F_CRC16;
    w->scr_raw = (uint8_t *)new_mem(SCR_SIZE + 64u);
    if (!w->scr_raw) {
        fr_free(w);
        return 3;
    }
    w->scr = (uint8_t *)(((uintptr_t)w->scr_raw + 31u) & ~(uintptr_t)31u);
    trunc_check(w);
    w->dur_ms = w->total ? (uint32_t)((w->total * 1000u) / (uint32_t)w->sr) : 86400000u;
    {
        uint32_t secs = w->dur_ms / 1000u;
        if (!secs)
            secs = 1;
        uint32_t br = w->fsize == 0x7fffffffu ? 0u : (uint32_t)(((uint64_t)w->fsize * 8u) / secs);
        w->bitrate = (br & ~7u) | FLAC_BITRATE_MARKER;
    }
    w->pos = w->first_off;
    w->pos_sample = 0;
    w->pos_ok = 1;
    w->eof = 0;

    if (flac_api && RV_HAS(flac_api, extension_hold) && flac_api->extension_hold) {
        if (flac_api->extension_hold(flac_self) != RV_OK) {
            fr_free(w);
            return 3;
        }
    }

    *(uint32_t *)(obj + OBJ_MAGIC_OFF) = OBJ_MAGIC;
    *(FR **)(obj + OBJ_STATE_OFF) = w;

    /* fd_decode() updates last_* for the active decoding stream so Apple's
     * background next-track prefetch reader cannot overwrite its format. */
    flac_diag.opens++;
    return 0;
}

static void fr_detach(uint8_t *obj)
{
    FR *w = fr_of(obj);
    if (!w)
        return;
    *(uint32_t *)(obj + OBJ_MAGIC_OFF) = 0;
    *(FR **)(obj + OBJ_STATE_OFF) = NULL;
    fr_free(w);
    flac_diag.closes++;
    if (flac_api && RV_HAS(flac_api, extension_release) && flac_api->extension_release)
        flac_api->extension_release(flac_self);
}

static int fr_read(void *obj, uint8_t *buf, int size, int flag, volatile uint8_t *abortp)
{
    FR *w = fr_of(obj);
    uint8_t *E = buf + (size & ~3);
    uint32_t *trail = (uint32_t *)E;
    uint32_t *ent;
    int limit, got = 0, file_end = 0, p = 0, q = 0, count = 0, have = 0;
    rbflac_frame h, hq;
    uint64_t ms0 = 0;

    if (!w)
        return 3;
    if (flag) {
        typedef int (*close_fn)(void *);
        ((close_fn)(*(void ***)obj)[9])(obj);
        return 3;
    }
    trail[-1] = 0;
    trail[-2] = 0;
    trail[-3] = 0;
    trail[-4] = 0;
    if (abortp && *abortp == 1)
        return 2;
    if (w->eof)
        return 1;
    if (!w->pos_ok && !fr_locate(w))
        return 1;
    trail[-3] = ms_of(w->pos_sample, (uint32_t)w->sr);
    limit = (int)(E - buf) - 16 - 12 * 16;
    limit &= ~31;
    while (got < limit) {
        int want = limit - got;
        if (want > 65536)
            want = 65536;
        if (w->pos + (uint32_t)got >= w->fsize) {
            file_end = 1;
            break;
        }
        if (w->f->vt->seek(w->f, (int64_t)(w->pos + (uint32_t)got), 0)) {
            file_end = 1;
            break;
        }
        dcache_clean_inv(buf + got, want);
        int r = rd(w->f, buf + got, want);
        if (r <= 0) {
            file_end = 1;
            break;
        }
        dcache_clean_inv(buf + got, (r + 31) & ~31);
        got += r;
        if (r < want) {
            file_end = 1;
            break;
        }
        if (abortp && *abortp == 1)
            return 2;
    }
    if (got < 16) {
        w->eof = 1;
        return 1;
    }
    if (rbflac_parse_header(&w->st, buf, got, &h) <= 0 || h.sample != w->pos_sample) {
        p = find_frame(w, buf, got, file_end, &h);
        if (p < 0) {
            if (file_end) {
                w->eof = 1;
                return 1;
            }
            w->pos += (uint32_t)(got - 64);
            w->pos_ok = 0;
            return 0;
        }
    }
    ent = (uint32_t *)(E - 28);
    for (;;) {
        for (q = p + h.hdrlen; q + 2 <= got; q++) {
            if (buf[q] != 0xff || (buf[q + 1] & 0xfe) != 0xf8)
                continue;
            if (rbflac_parse_header(&w->st, buf + q, got - q, &hq) <= 0)
                continue;
            if (hq.sample == h.sample + (uint64_t)h.blocksize)
                break;
        }
        if (q + 2 > got) {
            if (!file_end)
                break;
            q = got;
        }
        if ((uint8_t *)(ent - 1) < buf + q)
            break;
#ifdef FLAC_HOST_TEST
        ent[0] = (uint32_t)p;
#else
        ent[0] = (uint32_t)(uintptr_t)(buf + p);
#endif
        ent[1] = (uint32_t)(q - p);
        ent[2] = ms_of(h.sample, (uint32_t)w->sr);
        ent -= 3;
        count++;
        if (!have) {
            ms0 = h.sample;
            have = 1;
        }
        if (q >= got) {
            w->eof = 1;
            p = q;
            break;
        }
        p = q;
        h = hq;
        if (w->total && h.sample >= w->total) {
            w->eof = 1;
            break;
        }
    }
    trail[-2] = (uint32_t)count;
    if (count) {
        trail[-3] = ms_of(ms0, (uint32_t)w->sr);
        uint64_t end_sample = w->eof && p >= got ? h.sample + (uint64_t)h.blocksize : h.sample;
        trail[-4] = ms_of(end_sample, (uint32_t)w->sr) - ms_of(ms0, (uint32_t)w->sr);
    }
    if (w->eof)
        return 1;
    if (!count) {
        w->eof = 1;
        return 1;
    }
    w->pos += (uint32_t)p;
    w->pos_sample = h.sample;
    return 0;
}

static int fr_seek(void *obj, uint32_t ms)
{
    FR *w = fr_of(obj);
    rbflac_frame h;

    if (!w || ms >= w->dur_ms)
        return 3;
    uint64_t T = ((uint64_t)ms * (uint32_t)w->sr) / 1000u;
    w->eof = 0;
    uint32_t lo = w->first_off;
    uint32_t hi = w->fsize;
    if (w->nseek) {
        int a = 0, b = w->nseek - 1;
        while (a < b) {
            int m = (a + b + 1) / 2;
            if (w->seek[m].sample <= T)
                a = m;
            else
                b = m - 1;
        }
        if (w->seek[a].sample <= T && w->first_off + w->seek[a].off < w->fsize)
            lo = w->first_off + w->seek[a].off;
    } else if (T >= (uint64_t)w->maxbs) {
        while (hi > lo + 65536u) {
            uint32_t mid = lo + (hi - lo) / 2u;
            int n = rd_at(w, mid, w->scr, SCR_SIZE);
            if (n <= 0) {
                hi = mid;
                continue;
            }
            int q = find_frame(w, w->scr, n, mid + (uint32_t)n >= w->fsize, &h);
            if (q < 0 || h.sample > T)
                hi = mid;
            else
                lo = mid + (uint32_t)q;
        }
    }
    {
        uint32_t off = lo;
        int tries = 0;
        while (tries++ < 64) {
            rbflac_frame h2;
            int n = rd_at(w, off, w->scr, SCR_SIZE);
            if (n <= 0)
                break;
            int at_eof = off + (uint32_t)n >= w->fsize;
            int q = find_frame(w, w->scr, n, at_eof, &h);
            if (q < 0) {
                off += (uint32_t)(n - 64);
                continue;
            }
            for (;;) {
                int q2;
                if (h.sample + (uint64_t)h.blocksize > T) {
                    w->pos = off + (uint32_t)q;
                    w->pos_sample = h.sample;
                    w->pos_ok = 1;
                    return 0;
                }
                for (q2 = q + h.hdrlen; q2 + 2 <= n; q2++) {
                    if (w->scr[q2] != 0xff || (w->scr[q2 + 1] & 0xfe) != 0xf8)
                        continue;
                    if (rbflac_parse_header(&w->st, w->scr + q2, n - q2, &h2) <= 0)
                        continue;
                    if (h2.sample == h.sample + (uint64_t)h.blocksize)
                        break;
                }
                if (q2 + 2 > n)
                    break;
                q = q2;
                h = h2;
            }
            if (at_eof) {
                w->pos = off + (uint32_t)q;
                w->pos_sample = h.sample;
                w->pos_ok = 1;
                return 0;
            }
            off += (uint32_t)q;
        }
    }
    w->pos = lo;
    w->pos_ok = 0;
    return 0;
}

static int fr_getfmt(void *obj, uint8_t *info)
{
    FR *w = fr_of(obj);
    if (!w)
        return 3;
    int fpp = w->maxbs / w->dec;
    if (fpp > CHUNK)
        fpp = CHUNK;
    *(uint32_t *)(info + 0) = 1u;
    *(uint32_t *)(info + 4) = w->dur_ms;
    info[8] = 0;
    info[9] = FLAC_CODEC_PCM;
    *(uint32_t *)(info + 0x0c) = w->bitrate;
    *(uint32_t *)(info + 0x10) = 16u;
    info[0x14] = FLAC_FMT_MAGIC_0;
    info[0x15] = FLAC_FMT_MAGIC_1;
    *(uint32_t *)(info + 0x2c) = (uint32_t)w->och;
    *(uint32_t *)(info + 0x30) = (uint32_t)w->osr;
    *(uint32_t *)(info + 0x34) = (uint32_t)fpp;
    info[0x38] = 0;
    flac_stream_hint_record(w->osr, w->och, w->dur_ms, w->sr, w->bps, w->dec);
    return 0;
}

static int has_flac_ext(const char *p)
{
    int n = 0;
    if (!p)
        return 0;
    while (p[n])
        n++;
    return n > 5 && p[n - 5] == '.' && (p[n - 4] | 32) == 'f' && (p[n - 3] | 32) == 'l' &&
           (p[n - 2] | 32) == 'a' && (p[n - 1] | 32) == 'c';
}

static int fr_close(void *obj)
{
    fr_detach((uint8_t *)obj);
#ifndef FLAC_HOST_TEST
    *(void *const **)obj = WAVReader_vtable;
#endif
    return os_wav_close(obj);
}

static void *fr_dtor(void *obj)
{
    fr_detach((uint8_t *)obj);
    return os_wav_dtor(obj);
}

static void fr_del(void *obj)
{
    fr_detach((uint8_t *)obj);
    os_wav_del(obj);
}

static int fr_open(uint8_t *obj, const char *path)
{
#ifndef FLAC_HOST_TEST
    if (!has_flac_ext(path)) {
        fr_detach(obj);
        *(void *const **)obj = WAVReader_vtable;
        return WAVReader_Open(obj, path);
    }
#endif
    rv_native_file *f = *(rv_native_file **)(obj + OBJ_FILE);
    fr_detach(obj);
    if (f) {
        f->vt->del(f);
        *(rv_native_file **)(obj + OBJ_FILE) = NULL;
    }
    void *mem = new_mem(FILE_BYTES);
    if (!mem)
        return 3;
    f = file_ctor(mem, path, 0x400, 1);
    *(rv_native_file **)(obj + OBJ_FILE) = f;
    if (!f)
        return 3;
    if (f->vt->open(f))
        goto fail;
    os_strncpy(obj + OBJ_PATH, path, 0x400);
    if (!fr_setup(obj))
        return 0;
fail:
#ifndef FLAC_HOST_TEST
    *(void *const **)obj = WAVReader_vtable;
#endif
    os_wav_close(obj);
    return 3;
}

void flac_reader_init(void)
{
#ifndef FLAC_HOST_TEST
    for (uint32_t i = 0; i < VTABLE_SLOTS; i++)
        fr_vt[i] = WAVReader_vtable[i];
#endif
    fr_vt[0] = (void *)fr_dtor;
    fr_vt[1] = (void *)fr_del;
    fr_vt[2] = (void *)fr_open;
    fr_vt[4] = (void *)fr_seek;
    fr_vt[5] = (void *)fr_read;
    fr_vt[6] = (void *)fr_getfmt;
    fr_vt[9] = (void *)fr_close;
}

flac_arg_t flac_on_wav_parse(flac_arg_t obj_addr, const void *next)
{
    uint8_t *obj = (uint8_t *)(uintptr_t)obj_addr;
    if (!obj || !has_flac_ext((const char *)(obj + OBJ_PATH)))
        return (flac_arg_t)flac_api->hook_next(next, (uint32_t)obj_addr, 0, 0, 0, 0, 0);
    int rc = fr_setup(obj);
    if (rc == 0)
        *(void *const **)obj = fr_vt;
    return (flac_arg_t)rc;
}

#ifdef FLAC_HOST_TEST
int host_fr_setup(void *obj) { return fr_setup((uint8_t *)obj); }
int host_fr_getfmt(void *obj, uint8_t *info) { return fr_getfmt(obj, info); }
int host_fr_seek(void *obj, uint32_t ms) { return fr_seek(obj, ms); }
int host_fr_read(void *obj, uint8_t *buf, int size, int flag, volatile uint8_t *abortp)
{
    return fr_read(obj, buf, size, flag, abortp);
}
int host_fr_close(void *obj) { return fr_close(obj); }
#endif
