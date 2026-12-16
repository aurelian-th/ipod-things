/* SPDX-License-Identifier: GPL-3.0-only */

/* FLAC frame decoder: hijacks Apple's PCMDecoder via PCMDecoder_Get_veneer
 * when the stream description carries the FLAC format marker (codec 2,
 * magic 0xf1ac, bitrate low bits == 5). Handles 1x pass-through, 2x/4x FIR
 * decimation, and 9-tap noise-shaped TPDF requantization. */

#include "flac_ext.h"
#include "nsdither.h"
#include "rbfir.h"
#include "rbflac.h"
#include <stddef.h>
#include <stdint.h>

#define MAXCH 8
#define FIRMAX 128
#define CHUNK 4096
#define FD_MAGIC 0x44434c46u /* 'FLCD' */

#ifdef FLAC_HOST_TEST

#include <stdlib.h>
#include <string.h>

#define VTABLE_SLOTS 16u

int host_src_get(void *trk, int *len, uint8_t **ptr, uint32_t *ms, uint32_t *fl);
void host_src_rel(void *trk, int len, uint8_t *ptr, uint32_t ms);
int host_out_get(void **buf, int keep);
void host_out_post(void *buf, int frames, uint32_t ms, int flags, void *trk);
void *host_cur_track(void);

static void *new_mem(uint32_t bytes) { return calloc(1, bytes); }
static void del_mem(void *ptr) { free(ptr); }
static int src_get(void *trk, int *len, uint8_t **ptr, uint32_t *ms, uint32_t *fl)
{
    return host_src_get(trk, len, ptr, ms, fl);
}
static void src_rel(void *trk, int len, uint8_t *ptr, uint32_t ms)
{
    host_src_rel(trk, len, ptr, ms);
}
static int out_get(void **buf, int keep) { return host_out_get(buf, keep); }
static void out_post(void *buf, int frames, uint32_t ms, int flags, void *trk)
{
    host_out_post(buf, frames, ms, flags, trk);
}
static void *cur_track(void) { return host_cur_track(); }
static void os_kick(void) {}
static void os_end_signal(void) {}
static void *os_pcm_dec(void) { return NULL; }

#else /* target ARM build */

#include "osos-2.0.5.h"
#include "rv_libc.h"

#define VTABLE_SLOTS PCMDecoder_vtable_slots

typedef int (*src_get_fn)(void *, void *, int, int, int *, uint8_t **, uint32_t *, uint32_t *);
typedef void (*src_rel_fn)(void *, void *, int, int, uint8_t *, uint32_t);

static void *new_mem(uint32_t bytes) { return Runtime_OperatorNew(bytes); }
static void del_mem(void *ptr) { Runtime_OperatorDelete(ptr); }

static int src_get(void *trk, int *len, uint8_t **ptr, uint32_t *ms, uint32_t *fl)
{
    void *s = AudioPacketSource_Get();
    return ((src_get_fn)(*(void ***)s)[7])(s, trk, 0, 0, len, ptr, ms, fl);
}
static void src_rel(void *trk, int len, uint8_t *ptr, uint32_t ms)
{
    void *s = AudioPacketSource_Get();
    ((src_rel_fn)(*(void ***)s)[8])(s, trk, 0, len, ptr, ms);
}
static int out_get(void **buf, int keep)
{
    return AudioOutputMgr_GetBuffer(AudioOutputMgr_Get(), 0, buf, keep);
}
static void out_post(void *buf, int frames, uint32_t ms, int flags, void *trk)
{
    AudioOutputMgr_PostBuffer(AudioOutputMgr_Get(), 0, 0, buf, frames, 0, ms, flags, trk);
}
static void *cur_track(void) { return AudioDecoder_CurrentTrack; }
static void os_kick(void)
{
    AudioDecode_WorkCount++;
    AudioDecode_GiveSem((uint32_t)(uintptr_t)AudioDecode_Semaphore, 0);
}
static void os_end_signal(void)
{
    AudioDecode_EndSignal((uint32_t)(uintptr_t)AudioDecode_EndEvent, 0);
}
static void *os_pcm_dec(void) { return PCMDecoder_Get(); }

#endif

/* Fields up to +0x48 match Apple's PCMDecoder layout identically. */
typedef struct {
    void *const *vt;
    uint8_t b4, b5, b6, b7;
    uint32_t total;
    uint32_t ms;
    uint32_t r10;
    uint32_t ch;
    void *trk;
    uint32_t end;
    uint32_t r20, r24, r28, r2c, r30, r34, r38;
    uint32_t shift;
    uint8_t f40, f41, f42, f43, b44, b45, b46, b47;
    uint32_t state;

    uint32_t magic;
    int cfg;
    int sr_desc;
    int hint_sr, hint_bps, hint_dec;
    int sr, nch, bps, maxbs, och, dec, firlen;
    rbflac_stream st;
    int32_t *dec_buf[MAXCH];
    int buf_bs, buf_ch;
    int16_t *pcm;
    int pcm_cap;
    int pend_n, pend_pos, chunk;
    uint64_t pend_out;
    int32_t *hist[2];
    int hpos;
    const rbfir *rfir;
    NSQ ns;
    uint64_t next_sample;
} FD;

static FD fd;
static void *fd_vt[VTABLE_SLOTS];
static void *volatile last_codec_mgr;
static volatile uint8_t decoder_used;

/* Small ring of recent STREAMINFO parameters keyed by (osr, och, dur_ms) so
 * frame headers with src==0 or bpc==0 ("get from STREAMINFO") resolve cleanly
 * on 24-bit and 88.2/96/192 kHz streams. */
struct flac_stream_hint {
    int osr, och;
    uint32_t dur_ms;
    int sr, bps, dec;
};
static struct flac_stream_hint stream_hints[8];
static uint32_t stream_hint_wr;

void flac_stream_hint_record(int osr, int och, uint32_t dur_ms, int sr, int bps, int dec)
{
    uint32_t slot = stream_hint_wr++ & 7u;
    stream_hints[slot] = (struct flac_stream_hint){osr, och, dur_ms, sr, bps, dec};
}

int flac_stream_hint_lookup(int osr, int och, uint32_t dur_ms, int *sr, int *bps, int *dec)
{
    for (uint32_t k = 0; k < 8u; k++) {
        uint32_t idx = (stream_hint_wr - 1u - k) & 7u;
        const struct flac_stream_hint *h = &stream_hints[idx];
        if (h->sr && h->osr == osr && h->och == och && h->dur_ms == dur_ms) {
            *sr = h->sr;
            *bps = h->bps;
            *dec = h->dec;
            return 1;
        }
    }
    return 0;
}

static uint32_t ms_of(uint64_t sample, uint32_t sr)
{
    return (uint32_t)((sample * 1000u) / sr);
}

static void fd_free_bufs(FD *d)
{
    for (int c = 0; c < d->buf_ch; c++) {
        if (d->dec_buf[c])
            del_mem(d->dec_buf[c]);
    }
    for (int c = 0; c < MAXCH; c++)
        d->dec_buf[c] = NULL;
    if (d->pcm)
        del_mem(d->pcm);
    d->pcm = NULL;
    d->buf_bs = 0;
    d->buf_ch = 0;
    d->pcm_cap = 0;
}

static int fd_alloc(FD *d, int bs, int ch, int och)
{
    int n = ch > 2 ? 3 : ch;
    if (d->buf_bs >= bs && d->buf_ch >= n && d->pcm_cap >= bs * och)
        return 1;
    fd_free_bufs(d);
    for (int c = 0; c < n; c++) {
        d->dec_buf[c] = (int32_t *)new_mem((uint32_t)(bs * 4 + 16));
        if (!d->dec_buf[c]) {
            fd_free_bufs(d);
            return 0;
        }
    }
    for (int c = n; c < ch; c++)
        d->dec_buf[c] = d->dec_buf[2];
    d->pcm = (int16_t *)new_mem((uint32_t)(bs * och * 2 + 16));
    if (!d->pcm) {
        fd_free_bufs(d);
        return 0;
    }
    d->buf_bs = bs;
    d->buf_ch = n;
    d->pcm_cap = bs * och;
    return 1;
}

static int fd_once(FD *d)
{
    if (d->magic == FD_MAGIC)
        return d->hist[0] != NULL && d->hist[1] != NULL;
    memset(d, 0, sizeof(*d));
    d->magic = FD_MAGIC;
    d->b5 = 1;
    for (int c = 0; c < 2; c++) {
        d->hist[c] = (int32_t *)new_mem(2u * FIRMAX * 4u);
        if (!d->hist[c]) {
            if (c == 1 && d->hist[0]) {
                del_mem(d->hist[0]);
                d->hist[0] = NULL;
            }
            d->magic = 0;
            return 0;
        }
    }
    return 1;
}

static inline int16_t sat16(int32_t v)
{
    if (v > 32767)
        return 32767;
    if (v < -32768)
        return -32768;
    return (int16_t)v;
}

static int fd_decode(FD *d, const uint8_t *ptr, int len)
{
    rbflac_frame h;
    int och = d->och;
    int n = 0;

    {
        int sr = 0, nch = 0, bps = 0, fbs = 0, fixed = 0;
        int r = rbflac_peek_header(ptr, len, &sr, &nch, &bps, &fbs, &fixed);
        (void)fixed;
        if (r <= 0) {
            flac_diag.decode_errors++;
            return 0;
        }
        if (!sr)
            sr = d->cfg ? d->sr : (d->hint_sr ? d->hint_sr : d->sr_desc * d->dec);
        if (!bps)
            bps = d->cfg ? d->bps : (d->hint_bps ? d->hint_bps : 16);
        if (!d->cfg || sr != d->sr || nch != d->nch || bps != d->bps) {
            d->sr = sr;
            d->nch = nch;
            d->bps = bps;
            d->dec = 1;
            while (sr / d->dec > 48000 && d->dec < 4)
                d->dec *= 2;
            d->firlen = d->dec == 2 ? 64 : 128;
            d->rfir = rbfir_get(d->dec, 1);
            d->st.sr = sr;
            d->st.ch = nch;
            d->st.bps = bps;
            for (int c = 0; c < 2; c++)
                memset(d->hist[c], 0, 2u * FIRMAX * 4u);
            d->hpos = 0;
            d->cfg = 1;
        }
        if (fbs > d->st.maxbs)
            d->st.maxbs = fbs;
        if (!fd_alloc(d, d->st.maxbs, nch, och)) {
            flac_diag.decode_errors++;
            return 0;
        }
    }

    if (rbflac_decode_frame(&d->st, ptr, len, d->dec_buf, &h) <= 0) {
        flac_diag.decode_errors++;
        return 0;
    }

    int16_t *o = d->pcm;
    int bs = h.blocksize;
    nsq_rate(&d->ns, d->sr / d->dec, flac_dither_shaped);

    if (h.sample != d->next_sample) {
        for (int c = 0; c < 2; c++)
            memset(d->hist[c], 0, 2u * FIRMAX * 4u);
        d->hpos = 0;
        nsq_reset(&d->ns);
    }

    if (d->dec == 1) {
        int sh = d->bps - 16;
        for (int i = 0; i < bs; i++) {
            for (int c = 0; c < och; c++) {
                int32_t v = d->dec_buf[c][i];
                if (sh > 0)
                    o[n++] = nsq_run(&d->ns, c, (int32_t)((uint32_t)v << (8 - sh)));
                else
                    o[n++] = sat16(sh < 0 ? (int32_t)((uint32_t)v << -sh) : v);
            }
        }
        d->pend_out = h.sample;
        d->pend_n = bs;
    } else {
        int D = d->dec;
        int L = d->firlen;
        int sh24 = 24 - d->bps;
        uint64_t s0 = h.sample;
        for (int i = 0; i < bs; i++) {
            int hp = d->hpos;
            for (int c = 0; c < och; c++) {
                int32_t v = d->dec_buf[c][i];
                v = sh24 >= 0 ? (int32_t)((uint32_t)v << sh24) : v >> -sh24;
                d->hist[c][hp] = d->hist[c][hp + L] = v;
            }
            d->hpos = hp = (hp + 1 == L) ? 0 : hp + 1;
            if (((uint32_t)(s0 + (uint64_t)i) % (uint32_t)D) == 0u) {
                for (int c = 0; c < och; c++) {
                    const int32_t *x = d->hist[c] + hp;
                    int64_t acc = rbfir_dot(d->rfir, x);
                    int32_t v = (int32_t)((acc + (1 << 14)) >> 15);
                    o[n++] = nsq_run(&d->ns, c, v);
                }
            }
        }
        d->pend_out = (s0 + (uint64_t)D - 1u) / (uint64_t)D;
        d->pend_n = n / och;
    }

    d->pend_pos = 0;
    d->next_sample = h.sample + (uint64_t)bs;
    flac_diag.frames_decoded++;
    flac_diag.last_sr = (uint32_t)d->sr;
    flac_diag.last_bps = (uint32_t)d->bps;
    flac_diag.last_ch = (uint32_t)d->nch;
    flac_diag.last_dec = (uint32_t)d->dec;
    return 1;
}

static int fd_decode_next(FD *d)
{
    int first = 0;
    void *buf = NULL;

    if (d->state == 2) {
        os_end_signal();
        return -1;
    }
    if (d->state == 0) {
        d->state = 1;
        first = 1;
    }
    if (d->b44)
        return -1;

    if (!d->pend_n) {
        int tries = 0;
        for (;;) {
            int len = 0;
            uint8_t *ptr = NULL;
            uint32_t ms = 0, fl = 0;
            int rc = src_get(d->trk, &len, &ptr, &ms, &fl);
            if (!(rc == 0 && d->ms < d->end && len > 0)) {
                d->b4 = d->b5 = 1;
                d->state = 2;
                if (out_get(&buf, 0))
                    return -1;
                out_post(NULL, 0, d->ms, first | 2, d->trk);
                if (rc == 0)
                    src_rel(d->trk, len, ptr, ms);
                return 0;
            }
            d->ms = ms;
            int ok = fd_decode(d, ptr, len);
            src_rel(d->trk, len, ptr, ms);
            if (ok)
                break;
            if (++tries >= 32) {
                int n = (d->st.maxbs ? d->st.maxbs : 4096) / d->dec;
                if (n > CHUNK)
                    n = CHUNK;
                if (!fd_alloc(d, n, 2, d->och))
                    return -1;
                memset(d->pcm, 0, (size_t)(n * d->och * 2));
                d->pend_n = n;
                d->pend_pos = 0;
                d->pend_out = d->next_sample / (uint64_t)d->dec;
                break;
            }
        }
        int k = (d->pend_n + CHUNK - 1) / CHUNK;
        d->chunk = (d->pend_n + k - 1) / k;
    }

    int n = d->pend_n - d->pend_pos;
    if (n > d->chunk)
        n = d->chunk;
    if (out_get(&buf, 1) || !buf)
        return -1;
    memcpy(buf, d->pcm + d->pend_pos * d->och, (size_t)(n * d->och * 2));
    out_post(buf, n, ms_of(d->pend_out + (uint64_t)d->pend_pos, (uint32_t)d->sr / (uint32_t)d->dec),
             first, d->trk);
    d->total += (uint32_t)n;
    d->pend_pos += n;
    if (d->pend_pos >= d->pend_n)
        d->pend_n = d->pend_pos = 0;
    flac_diag.posts++;
    return 0;
}

static int fd_init(FD *d, const uint8_t *desc)
{
    void *trk = cur_track();
    int ch = (int)*(const uint32_t *)(desc + 0x0c);

    d->och = ch >= 2 ? 2 : 1;
    d->sr_desc = (int)*(const uint32_t *)(desc + 4);
    d->hint_sr = 0;
    d->hint_bps = 0;
    d->hint_dec = 1;
    flac_stream_hint_lookup(d->sr_desc, d->och, *(const uint32_t *)(desc + 0x24), &d->hint_sr,
                            &d->hint_bps, &d->hint_dec);
    d->cfg = 0;
    d->sr = 0;
    d->nch = 0;
    d->bps = 0;
    d->maxbs = 0;
    d->dec = 1;
    d->firlen = 128;
    d->rfir = NULL;
    memset(&d->st, 0, sizeof(d->st));
    d->st.flags = RBFLAC_F_CRC16;
    for (int c = 0; c < 2; c++) {
        if (d->hist[c])
            memset(d->hist[c], 0, 2u * FIRMAX * 4u);
    }
    d->hpos = 0;
    nsq_reset(&d->ns);
    d->next_sample = ~(uint64_t)0;
    d->pend_n = d->pend_pos = 0;

    d->trk = trk;
    d->end = *(const uint32_t *)(desc + 0x24);
    d->shift = 1u + (uint32_t)(d->och == 2);
    d->b44 = 0;
    d->f40 = 0;
    d->f41 = (uint8_t)(d->och == 1);
    d->f42 = d->f43 = 0;
    d->ch = (uint32_t)d->och;
    d->total = 0;
    d->ms = 0;
    d->b5 = 0;
    d->b4 = 0;
    d->state = 0;
    d->b45 = 1;
    d->b46 = 0;
    os_kick();
    return 0;
}

void flac_decoder_init(void)
{
#ifndef FLAC_HOST_TEST
    for (uint32_t i = 0; i < VTABLE_SLOTS; i++)
        fd_vt[i] = PCMDecoder_vtable[i];
#endif
    fd_vt[4] = (void *)fd_init;
    fd_vt[8] = (void *)fd_decode_next;
}

static int is_flac_desc(const uint8_t *desc)
{
    return desc && desc[0] == FLAC_CODEC_PCM && desc[0x10] == FLAC_FMT_MAGIC_0 &&
           desc[0x11] == FLAC_FMT_MAGIC_1 &&
           (*(const uint32_t *)(desc + 0x14) & 7u) == FLAC_BITRATE_MARKER;
}

flac_arg_t flac_on_pcm_decoder_get(flac_arg_t desc_addr, flac_arg_t codec_mgr_addr, const void *next)
{
    const uint8_t *desc = (const uint8_t *)(uintptr_t)desc_addr;
    if (codec_mgr_addr)
        last_codec_mgr = (void *)(uintptr_t)codec_mgr_addr;
    if (is_flac_desc(desc)) {
        if (fd_once(&fd)) {
            fd.vt = fd_vt;
            decoder_used = 1;
            return (flac_arg_t)(uintptr_t)&fd;
        }
    }
    if (flac_api && flac_api->hook_next)
        return (flac_arg_t)flac_api->hook_next(next, 0, 0, 0, 0, 0, 0);
    return (flac_arg_t)(uintptr_t)os_pcm_dec();
}

int flac_decoder_was_used(void) { return decoder_used; }

void flac_decoder_detach_for_unload(void)
{
    uint32_t state = 0;
    if (flac_api && flac_api->irq_save)
        state = flac_api->irq_save();
    void *mgr = last_codec_mgr;
    if (mgr && *(void **)mgr == &fd) {
        *(void **)mgr = os_pcm_dec();
        ((uint8_t *)mgr)[4] = 0;
    }
    if (flac_api && flac_api->irq_restore)
        flac_api->irq_restore(state);

    fd_free_bufs(&fd);
    for (int c = 0; c < 2; c++) {
        if (fd.hist[c]) {
            del_mem(fd.hist[c]);
            fd.hist[c] = NULL;
        }
    }
    fd.magic = 0;
    decoder_used = 0;
}

#ifdef FLAC_HOST_TEST
int host_fd_init(const uint8_t *desc)
{
    if (!fd_once(&fd))
        return -1;
    fd.vt = fd_vt;
    return fd_init(&fd, desc);
}
int host_fd_next(void) { return fd_decode_next(&fd); }
int host_fd_pending(void) { return fd.pend_n; }
#endif
