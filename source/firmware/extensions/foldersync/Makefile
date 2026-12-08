# SPDX-License-Identifier: GPL-3.0-only
ID := foldersync
MODULES := main
main_SOURCES := main.c
main_ARM_SOURCES := sync_bridge.c path_hooks.c lfn_fix.c art_hooks.c artdb.c cover.c rbjpeg.c tjpgd.c dither565.c
OUT ?= build

ifndef SDK
$(error set SDK to an unpacked RevisionOS SDK)
endif

include $(SDK)/rv.mk

.PHONY: check
check:
	mkdir -p $(OUT)
	cc -std=c11 -O1 -g -Wall -Wextra -Werror -Wno-missing-field-initializers -Wno-format-truncation \
		-fsanitize=address,undefined -DFOLDERSYNC_HOST_TEST \
		-I. -I$(SDK) tests/test_foldersync.c libsync.c rbjpeg.c tjpgd.c cover.c dither565.c \
		-lm -o $(OUT)/test
	$(OUT)/test
