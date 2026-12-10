/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef SPLIT_ARTISTS_EXT_H
#define SPLIT_ARTISTS_EXT_H

#include "rv_api.h"

extern const struct rv_api *api;
extern rv_extension_handle self;

enum {
    KEY_SPLIT_AMP = 1,
    KEY_SPLIT_SLASH = 2,
    KEY_SPLIT_COMMA = 3,
    KEY_SPLIT_X = 4,
    KEY_SPLIT_SEMI = 5,
    KEY_SPLIT_FEAT = 6,
};

#endif
