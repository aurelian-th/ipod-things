/* SPDX-License-Identifier: GPL-3.0-only */

#ifndef FLAC_EXT_H
#define FLAC_EXT_H

#include "rv_api.h"
#include <stdint.h>

#define FLAC_BITRATE_MARKER 5u /* low 3 bits = 5 marks FLAC (stock WAV bitrates are multiples of 8) */
#define FLAC_FMT_MAGIC_0 0xf1u
#define FLAC_FMT_MAGIC_1 0xacu
#define FLAC_CODEC_PCM 2u

struct flac_stats {
    uint32_t opens;
    uint32_t closes;
    uint32_t frames_decoded;
    uint32_t decode_errors;
    uint32_t posts;
    uint32_t last_sr;
    uint32_t last_bps;
    uint32_t last_ch;
    uint32_t last_dec;
};

extern const struct rv_api *flac_api;
extern rv_extension_handle flac_self;
extern volatile uint8_t flac_dither_shaped;
extern struct flac_stats flac_diag;

#ifdef FLAC_HOST_TEST
typedef uintptr_t flac_arg_t;
#else
typedef uint32_t flac_arg_t;
#endif

void flac_reader_init(void);
flac_arg_t flac_on_wav_parse(flac_arg_t obj, const void *next);
void flac_stream_hint_record(int osr, int och, uint32_t dur_ms, int sr, int bps, int dec);
int flac_stream_hint_lookup(int osr, int och, uint32_t dur_ms, int *sr, int *bps, int *dec);

void flac_decoder_init(void);
flac_arg_t flac_on_pcm_decoder_get(flac_arg_t desc, flac_arg_t codec_mgr, const void *next);
void flac_decoder_detach_for_unload(void);
int flac_decoder_was_used(void);

#endif
