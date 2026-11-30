/* SPDX-License-Identifier: GPL-3.0-only */

/* Host ASan/UBSan test suite for flac.rvx reader, decoder, FIR decimator,
 * noise-shaped dither, SEEKTABLE/bisection seeking, truncation guard, and hooks. */

#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fir.h"
#include "flac_ext.h"
#include "nsdither.h"
#include "rbfir.h"
#include "rbflac.h"

/* ---- Host test hooks into flac_reader.c & flac_decoder.c ---- */
int host_fr_setup(void *obj);
int host_fr_getfmt(void *obj, uint8_t *info);
int host_fr_seek(void *obj, uint32_t ms);
int host_fr_read(void *obj, uint8_t *buf, int size, int flag, volatile uint8_t *abortp);
int host_fr_close(void *obj);
int host_fd_init(const uint8_t *desc);
int host_fd_next(void);
int host_fd_pending(void);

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

struct host_file {
    const struct rv_native_file_vt *vt;
    FILE *fp;
    int size;
    char path[256];
};

static void *hf_dtor(rv_native_file *f)
{
    struct host_file *hf = (struct host_file *)f;
    if (hf->fp) {
        fclose(hf->fp);
        hf->fp = NULL;
    }
    return f;
}
static void hf_del(rv_native_file *f)
{
    hf_dtor(f);
    free(f);
}
static int hf_open(rv_native_file *f)
{
    struct host_file *hf = (struct host_file *)f;
    hf->fp = fopen(hf->path, "rb");
    if (!hf->fp)
        return -1;
    fseek(hf->fp, 0, SEEK_END);
    hf->size = (int)ftell(hf->fp);
    fseek(hf->fp, 0, SEEK_SET);
    return 0;
}
static int hf_close(rv_native_file *f)
{
    struct host_file *hf = (struct host_file *)f;
    if (hf->fp) {
        fclose(hf->fp);
        hf->fp = NULL;
    }
    return 0;
}
static int hf_read(rv_native_file *f, void *buf, int len, int mode)
{
    (void)mode;
    struct host_file *hf = (struct host_file *)f;
    if (!hf->fp)
        return -1;
    return (int)fread(buf, 1, (size_t)len, hf->fp);
}
static int hf_seek(rv_native_file *f, int64_t off, int whence)
{
    struct host_file *hf = (struct host_file *)f;
    if (!hf->fp)
        return -1;
    return fseek(hf->fp, (long)off, whence) == 0 ? 0 : -1;
}
static int hf_size(rv_native_file *f) { return ((struct host_file *)f)->size; }
static int hf_nop(rv_native_file *f)
{
    (void)f;
    return 0;
}

static const struct rv_native_file_vt hf_vt = {
    hf_dtor, hf_del, hf_open, hf_close, hf_read, hf_seek, hf_size, hf_size, hf_nop,
};

rv_native_file *host_file_ctor(void *mem, const char *path, int buf_bytes, int mode)
{
    (void)buf_bytes;
    (void)mode;
    struct host_file *hf = (struct host_file *)mem;
    memset(hf, 0, sizeof(*hf));
    hf->vt = &hf_vt;
    snprintf(hf->path, sizeof hf->path, "%s", path);
    return (rv_native_file *)hf;
}

/* Mock WAVReader matching flac_reader.c FLAC_HOST_TEST offsets:
 * OBJ_FILE = 0x08, OBJ_PATH = 0x14, OBJ_MAGIC_OFF = 0x414, OBJ_STATE_OFF = 0x418 */
struct host_wav_reader {
    void *const *vt;
    rv_native_file *file;
    char path[1024];
    uint32_t magic;
    void *state;
    uint8_t pad[16];
};

/* Mock rv_api & extension hold tracking */
static int hold_count;
static int hook_next_calls;
static uint32_t hook_next_ret = 0x12345678u;

static int test_ext_hold(rv_extension_handle h)
{
    (void)h;
    hold_count++;
    return RV_OK;
}
static int test_ext_release(rv_extension_handle h)
{
    (void)h;
    assert(hold_count > 0);
    hold_count--;
    return RV_OK;
}
static uint32_t test_hook_next(const void *next, uint32_t a, uint32_t b, uint32_t c, uint32_t d,
                               uint32_t e, uint32_t f)
{
    (void)next;
    (void)a;
    (void)b;
    (void)c;
    (void)d;
    (void)e;
    (void)f;
    hook_next_calls++;
    return hook_next_ret;
}
static uint32_t test_irq_save(void) { return 0x13u; }
static void test_irq_restore(uint32_t s) { assert(s == 0x13u); }

static const struct rv_api mock_api = {
    .size = sizeof mock_api,
    .version = RV_API_VERSION,
    .hook_next = test_hook_next,
    .irq_save = test_irq_save,
    .irq_restore = test_irq_restore,
    .extension_hold = test_ext_hold,
    .extension_release = test_ext_release,
};

const struct rv_api *flac_api = &mock_api;
rv_extension_handle flac_self = (rv_extension_handle)0x1;
volatile uint8_t flac_dither_shaped = 1;
struct flac_stats flac_diag;

/* Packet/output buffer simulation */
#define PKT_BUF_SIZE (256 * 1024)
struct pkt_state {
    struct host_wav_reader *reader;
    uint8_t buf[PKT_BUF_SIZE];
    int pkt_count;
    int pkt_idx;
    int eof;
};
static struct pkt_state g_pkt;
static int16_t g_out_pcm[2 * 48000 * 5];
static int g_out_frames;
static int g_out_ch;
static int g_first_seen;
static int g_end_seen;
static int16_t g_scratch_out[8192];
static void *const dummy_trk = (void *)0xdeadbeefu;

void *host_cur_track(void) { return dummy_trk; }

int host_src_get(void *trk, int *len, uint8_t **ptr, uint32_t *ms, uint32_t *fl)
{
    (void)trk;
    *fl = 0;
    while (g_pkt.pkt_idx >= g_pkt.pkt_count) {
        if (g_pkt.eof)
            return -1;
        volatile uint8_t abort_flag = 0;
        int rc = host_fr_read(g_pkt.reader, g_pkt.buf, PKT_BUF_SIZE, 0, &abort_flag);
        uint32_t *trail = (uint32_t *)(g_pkt.buf + (PKT_BUF_SIZE & ~3));
        g_pkt.pkt_count = (int)trail[-2];
        g_pkt.pkt_idx = 0;
        if (rc == 1)
            g_pkt.eof = 1;
        else if (rc != 0)
            return -1;
    }
    uint32_t *ent = (uint32_t *)(g_pkt.buf + (PKT_BUF_SIZE & ~3) - 28) - 3 * g_pkt.pkt_idx;
    *ptr = g_pkt.buf + ent[0];
    *len = (int)ent[1];
    *ms = ent[2];
    g_pkt.pkt_idx++;
    return 0;
}

void host_src_rel(void *trk, int len, uint8_t *ptr, uint32_t ms)
{
    (void)trk;
    (void)len;
    (void)ptr;
    (void)ms;
}

int host_out_get(void **buf, int keep)
{
    (void)keep;
    *buf = g_scratch_out;
    return 0;
}

void host_out_post(void *buf, int frames, uint32_t ms, int flags, void *trk)
{
    (void)ms;
    assert(trk == dummy_trk);
    if (flags & 1)
        g_first_seen++;
    if (flags & 2) {
        g_end_seen++;
        return;
    }
    assert(buf != NULL);
    assert(g_out_frames + frames <= (int)(sizeof(g_out_pcm) / (sizeof(int16_t) * (size_t)g_out_ch)));
    memcpy(g_out_pcm + g_out_frames * g_out_ch, buf, (size_t)(frames * g_out_ch * 2));
    g_out_frames += frames;
}

static void test_rbfir_bit_exact(void)
{
    int32_t x[128];
    for (int i = 0; i < 128; i++)
        x[i] = ((i * 7919) & 0x7fffff) - 0x400000;

    const rbfir *f2 = rbfir_get(2, 1);
    assert(f2 != NULL);
    assert(rbfir_dot(f2, x) == rbfir_dot_ref(fir2, 64, x));

    const rbfir *f4 = rbfir_get(4, 1);
    assert(f4 != NULL);
    assert(rbfir_dot(f4, x) == rbfir_dot_ref(fir4, 128, x));

    /* All-zero and impulse checks */
    memset(x, 0, sizeof x);
    assert(rbfir_dot(f2, x) == 0);
    assert(rbfir_dot(f4, x) == 0);
    x[31] = 1 << 23;
    assert(rbfir_dot(f2, x) == rbfir_dot_ref(fir2, 64, x));
    x[63] = -(1 << 23);
    assert(rbfir_dot(f4, x) == rbfir_dot_ref(fir4, 128, x));
}

static void test_nsdither_bounds(void)
{
    NSQ q;
    memset(&q, 0, sizeof q);
    nsq_rate(&q, 44100, 1);
    for (int i = 0; i < 2000; i++) {
        int32_t v = (i & 1) ? (32767 * 256) : (-32768 * 256);
        int16_t y = nsq_run(&q, i & 1, v);
        assert((i & 1) ? (y >= 32764) : (y <= -32765));
    }
    nsq_rate(&q, 48000, 1);
    for (int i = 0; i < 1000; i++) {
        int16_t y = nsq_run(&q, 0, 0);
        assert(y >= -10 && y <= 10);
    }
    nsq_rate(&q, 44100, 0);
    for (int i = 0; i < 1000; i++) {
        int16_t y = nsq_run(&q, 1, 1234 << 8);
        assert(y >= 1230 && y <= 1238);
    }
}

static void run_ffmpeg(const char *cmd)
{
    int rc = system(cmd);
    assert(rc == 0);
}

static void decode_flac_file(const char *path, int expected_sr, int expected_ch, int expected_osr,
                             int expected_dec, uint32_t seek_ms, int *out_frames, int *out_ch)
{
    struct host_wav_reader wr;
    memset(&wr, 0, sizeof wr);
    snprintf(wr.path, sizeof wr.path, "%s", path);
    void *fmem = malloc(sizeof(struct host_file));
    assert(fmem != NULL);
    wr.file = host_file_ctor(fmem, path, 0x400, 1);
    assert(wr.file->vt->open(wr.file) == 0);

    int prev_holds = hold_count;
    assert(host_fr_setup(&wr) == 0);
    assert(hold_count == prev_holds + 1);

    uint8_t fmt[64];
    memset(fmt, 0, sizeof fmt);
    assert(host_fr_getfmt(&wr, fmt) == 0);
    assert(fmt[9] == FLAC_CODEC_PCM);
    assert(fmt[0x14] == FLAC_FMT_MAGIC_0 && fmt[0x15] == FLAC_FMT_MAGIC_1);
    assert((*(uint32_t *)(fmt + 0x0c) & 7u) == FLAC_BITRATE_MARKER);
    assert((int)*(uint32_t *)(fmt + 0x30) == expected_osr);
    int och = (int)*(uint32_t *)(fmt + 0x2c);

    if (seek_ms > 0)
        assert(host_fr_seek(&wr, seek_ms) == 0);

    uint8_t desc[0x30];
    memset(desc, 0, sizeof desc);
    *(uint32_t *)(desc + 4) = (uint32_t)expected_osr;
    *(uint32_t *)(desc + 0x0c) = (uint32_t)och;
    *(uint32_t *)(desc + 0x24) = *(uint32_t *)(fmt + 4);

    memset(&g_pkt, 0, sizeof g_pkt);
    g_pkt.reader = &wr;
    g_out_frames = 0;
    g_out_ch = och;
    g_first_seen = 0;
    g_end_seen = 0;

    assert(host_fd_init(desc) == 0);
    while (host_fd_next() == 0) {
        if (g_end_seen)
            break;
    }
    assert(g_first_seen == 1);
    assert(g_end_seen == 1);
    assert(g_out_frames > 0);
    assert((int)flac_diag.last_sr == expected_sr);
    assert((int)flac_diag.last_ch == expected_ch);
    assert((int)flac_diag.last_dec == expected_dec);

    assert(host_fr_close(&wr) == 0);
    assert(hold_count == prev_holds);

    *out_frames = g_out_frames;
    *out_ch = och;
}

static void strip_seektable_to(const char *src_path, const char *dst_path)
{
    FILE *in = fopen(src_path, "rb");
    FILE *out = fopen(dst_path, "wb");
    assert(in && out);
    fseek(in, 0, SEEK_END);
    long sz = ftell(in);
    fseek(in, 0, SEEK_SET);
    uint8_t *buf = malloc((size_t)sz);
    assert(buf && fread(buf, 1, (size_t)sz, in) == (size_t)sz);
    fclose(in);
    /* Walk metadata blocks and change SEEKTABLE (type 3) to PADDING (type 1). */
    long off = 4;
    int last = 0;
    while (!last && off + 4 <= sz) {
        last = buf[off] & 0x80;
        uint32_t blen = ((uint32_t)buf[off + 1] << 16) | ((uint32_t)buf[off + 2] << 8) | buf[off + 3];
        if ((buf[off] & 0x7f) == 3)
            buf[off] = (uint8_t)((buf[off] & 0x80) | 1);
        off += 4 + (long)blen;
    }
    assert(fwrite(buf, 1, (size_t)sz, out) == (size_t)sz);
    fclose(out);
    free(buf);
}

static void test_16bit_bit_exact_and_seek(void)
{
    run_ffmpeg("ffmpeg -y -loglevel error -f lavfi -i \"sine=frequency=440:sample_rate=44100:duration=2\" "
               "-ac 2 -c:a flac -sample_fmt s16 /tmp/flac_test_16_44.flac");
    run_ffmpeg("ffmpeg -y -loglevel error -i /tmp/flac_test_16_44.flac -f s16le -ac 2 -ar 44100 "
               "/tmp/flac_test_16_44.pcm");

    int frames = 0, ch = 0;
    decode_flac_file("/tmp/flac_test_16_44.flac", 44100, 2, 44100, 1, 0, &frames, &ch);
    assert(frames == 88200);
    assert(ch == 2);

    FILE *ref_f = fopen("/tmp/flac_test_16_44.pcm", "rb");
    assert(ref_f != NULL);
    int16_t *ref = malloc((size_t)(frames * ch * 2));
    assert(ref && fread(ref, 2, (size_t)(frames * ch), ref_f) == (size_t)(frames * ch));
    fclose(ref_f);
    assert(memcmp(g_out_pcm, ref, (size_t)(frames * ch * 2)) == 0);
    free(ref);

    /* Seek with SEEKTABLE */
    int sframes = 0, sch = 0;
    decode_flac_file("/tmp/flac_test_16_44.flac", 44100, 2, 44100, 1, 1000, &sframes, &sch);
    assert(sframes > 35000 && sframes < 50000);

    /* Seek without SEEKTABLE (bisection path) */
    strip_seektable_to("/tmp/flac_test_16_44.flac", "/tmp/flac_test_16_44_noseek.flac");
    int bframes = 0, bch = 0;
    decode_flac_file("/tmp/flac_test_16_44_noseek.flac", 44100, 2, 44100, 1, 1000, &bframes, &bch);
    assert(bframes > 35000 && bframes < 50000);
}

static void test_hires_decimation_and_mono(void)
{
    /* 24-bit 96 kHz -> 2x decimation to 48 kHz */
    run_ffmpeg("ffmpeg -y -loglevel error -f lavfi -i \"sine=frequency=880:sample_rate=96000:duration=1\" "
               "-ac 2 -c:a flac -sample_fmt s32 -bits_per_raw_sample 24 /tmp/flac_test_24_96.flac");
    int frames96 = 0, ch96 = 0;
    decode_flac_file("/tmp/flac_test_24_96.flac", 96000, 2, 48000, 2, 0, &frames96, &ch96);
    assert(frames96 == 48000 && ch96 == 2);
    double peak = 0.0;
    for (int i = 0; i < frames96 * ch96; i++) {
        double a = fabs((double)g_out_pcm[i]);
        if (a > peak)
            peak = a;
    }
    assert(peak > 1000.0 && peak <= 32767.0);

    /* Opening another track via lookahead prefetch must not overwrite active stream stats. */
    struct host_wav_reader prefetch;
    memset(&prefetch, 0, sizeof prefetch);
    snprintf(prefetch.path, sizeof prefetch.path, "/tmp/flac_test_16_44.flac");
    void *pf_mem = malloc(sizeof(struct host_file));
    assert(pf_mem != NULL);
    prefetch.file = host_file_ctor(pf_mem, prefetch.path, 0x400, 1);
    assert(prefetch.file->vt->open(prefetch.file) == 0);
    assert(host_fr_setup(&prefetch) == 0);
    assert(host_fr_close(&prefetch) == 0);
    assert(flac_diag.last_sr == 96000u && flac_diag.last_bps == 24u && flac_diag.last_dec == 2u);

    /* 24-bit 192 kHz -> 4x decimation to 48 kHz */
    run_ffmpeg("ffmpeg -y -loglevel error -f lavfi -i \"sine=frequency=1000:sample_rate=192000:duration=1\" "
               "-ac 2 -c:a flac -sample_fmt s32 -bits_per_raw_sample 24 /tmp/flac_test_24_192.flac");
    int frames192 = 0, ch192 = 0;
    decode_flac_file("/tmp/flac_test_24_192.flac", 192000, 2, 48000, 4, 0, &frames192, &ch192);
    assert(frames192 == 48000 && ch192 == 2);

    /* Mono 16-bit 44.1 kHz */
    run_ffmpeg("ffmpeg -y -loglevel error -f lavfi -i \"sine=frequency=523:sample_rate=44100:duration=1\" "
               "-ac 1 -c:a flac -sample_fmt s16 /tmp/flac_test_mono.flac");
    int mframes = 0, mch = 0;
    decode_flac_file("/tmp/flac_test_mono.flac", 44100, 1, 44100, 1, 0, &mframes, &mch);
    assert(mframes == 44100 && mch == 1);
}

static void test_truncated_file(void)
{
    FILE *in = fopen("/tmp/flac_test_16_44.flac", "rb");
    FILE *out = fopen("/tmp/flac_test_trunc.flac", "wb");
    assert(in && out);
    fseek(in, 0, SEEK_END);
    long sz = ftell(in);
    fseek(in, 0, SEEK_SET);
    long half = sz / 2;
    uint8_t *buf = malloc((size_t)half);
    assert(buf && fread(buf, 1, (size_t)half, in) == (size_t)half);
    assert(fwrite(buf, 1, (size_t)half, out) == (size_t)half);
    free(buf);
    fclose(in);
    fclose(out);

    int tframes = 0, tch = 0;
    decode_flac_file("/tmp/flac_test_trunc.flac", 44100, 2, 44100, 1, 0, &tframes, &tch);
    assert(tframes > 0 && tframes < 88200);
}

static void test_hooks_and_unload(void)
{
    flac_reader_init();
    flac_decoder_init();

    /* WAV pass-through on wav_parse hook */
    struct host_wav_reader wr;
    memset(&wr, 0, sizeof wr);
    snprintf(wr.path, sizeof wr.path, "iPod_Control\\Music\\F00\\TEST.WAV");
    int prev_next = hook_next_calls;
    flac_arg_t rc = flac_on_wav_parse((flac_arg_t)(uintptr_t)&wr, (const void *)0x1);
    assert(rc == hook_next_ret);
    assert(hook_next_calls == prev_next + 1);

    /* PCM decoder selector: stock desc delegates, FLAC desc returns &fd */
    uint8_t stock_desc[0x28] = {0};
    stock_desc[0] = 2;
    void *mgr[2] = {NULL, NULL};
    rc = flac_on_pcm_decoder_get((flac_arg_t)(uintptr_t)stock_desc, (flac_arg_t)(uintptr_t)mgr,
                                 (const void *)0x1);
    assert(rc == hook_next_ret);
    assert(hook_next_calls == prev_next + 2);

    uint8_t flac_desc[0x28] = {0};
    flac_desc[0] = FLAC_CODEC_PCM;
    flac_desc[0x10] = FLAC_FMT_MAGIC_0;
    flac_desc[0x11] = FLAC_FMT_MAGIC_1;
    *(uint32_t *)(flac_desc + 0x14) = 1000u | FLAC_BITRATE_MARKER;
    flac_arg_t dec_ptr = flac_on_pcm_decoder_get((flac_arg_t)(uintptr_t)flac_desc,
                                                 (flac_arg_t)(uintptr_t)mgr, (const void *)0x1);
    assert(dec_ptr != 0 && dec_ptr != hook_next_ret);
    assert(flac_decoder_was_used() == 1);
    mgr[0] = (void *)(uintptr_t)dec_ptr;

    flac_decoder_detach_for_unload();
    assert(mgr[0] == NULL); /* restored to os_pcm_dec() (NULL in host mock) */
    assert(flac_decoder_was_used() == 0);
}

int main(void)
{
    test_rbfir_bit_exact();
    test_nsdither_bounds();
    test_16bit_bit_exact_and_seek();
    test_hires_decimation_and_mono();
    test_truncated_file();
    test_hooks_and_unload();
    printf("flac host tests passed\n");
    return 0;
}
