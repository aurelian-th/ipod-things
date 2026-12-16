/* SPDX-License-Identifier: GPL-3.0-only */
/* RevisionOS API 1.x compatibility wrappers for RepriseOS API 2.x codec sources. */
#ifndef CODEC_RV_COMPAT_H
#define CODEC_RV_COMPAT_H
#ifndef __ASSEMBLER__

#include "rv_api.h"
#include <stddef.h>

extern const struct rv_api *codec_rv;
extern rv_extension_handle codec_self;

#define codec_log(msg) (codec_rv->log(codec_self, (msg)))

#define rv_alloc(h, n) (codec_rv->alloc((h), (n)))
#define rv_free(h, p) (codec_rv->free((h), (p)))
#define rv_irq_save() (codec_rv->irq_save())
#define rv_irq_restore(s) (codec_rv->irq_restore((s)))
#define rv_hook_next(n, a, b, c, d, e, f) (codec_rv->hook_next((n), (a), (b), (c), (d), (e), (f)))
typedef void (*rv_trace_probe)(uint32_t kind, uint32_t value);
#define rv_debug_trace_slot() ((rv_trace_probe volatile *)NULL)

#endif
#endif
