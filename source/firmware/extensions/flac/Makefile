# SPDX-License-Identifier: GPL-3.0-only
ID := flac
MODULES := main
main_SOURCES := main.c
main_ARM_SOURCES := flac_reader.c flac_decoder.c rbflac.c rbflac_arm.S rbfir.c rbfir_arm.S
OUT ?= build

ifndef SDK
$(error set SDK to an unpacked RevisionOS SDK)
endif

include $(SDK)/rv.mk

.PHONY: check
check:
	mkdir -p $(OUT)
	cc -std=c11 -O1 -g -Wall -Wextra -Werror -Wno-missing-field-initializers \
		-fsanitize=address,undefined -DFLAC_HOST_TEST -DRBFLAC_NO_ASM -DRBFIR_NO_ASM \
		-I. -I$(SDK) tests/test_flac.c flac_reader.c flac_decoder.c rbflac.c rbfir.c \
		-lm -o $(OUT)/test
	$(OUT)/test
