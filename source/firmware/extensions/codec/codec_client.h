/* SPDX-License-Identifier: GPL-3.0-only */
/* RevisionOS API 1.x client shims for format extensions calling codec.rvx via
 * api->extension_service("codec"). */
#ifndef CODEC_CLIENT_H
#define CODEC_CLIENT_H
#ifndef __ASSEMBLER__

#include "codec.h"
#include "rv_api.h"
#include <stddef.h>

extern const struct rv_api *ext_rv;
extern const struct codec_service *ext_codec;

#define rv_alloc(h, n) (ext_rv->alloc((h), (n)))
#define rv_free(h, p) (ext_rv->free((h), (p)))
#define rv_irq_save() (ext_rv->irq_save())
#define rv_irq_restore(s) (ext_rv->irq_restore((s)))
#define rv_hook_next(n, a, b, c, d, e, f) (ext_rv->hook_next((n), (a), (b), (c), (d), (e), (f)))
#define rv_extension_service(id) (ext_rv->extension_service((id)))
#define rv_heap_free_bytes() (MainHeap ? RV_FIELD(MainHeap, MainHeap_free_bytes, uint32_t) : 0u)

#define codec_bind(c) (ext_codec ? ext_codec->bind((c)) : (void)0)
#define codec_bind_sm1(c, d) (ext_codec ? ext_codec->bind_sm1((c), (d)) : (void)0)
#define codec_unbind(c) (ext_codec ? ext_codec->unbind((c)) : (void)0)
#define codec_read(s, o, b, n) (ext_codec ? ext_codec->read((s), (o), (b), (n)) : 0u)
#define codec_probe(p, o) (ext_codec ? ext_codec->probe((p), (o)) : 0)
#define codec_file_size(s) (ext_codec ? ext_codec->file_size((s)) : 0ull)
#define codec_sm1_pcm24(s, be) (ext_codec ? ext_codec->sm1_pcm24((s), (be)) : (void)0)

#endif
#endif
