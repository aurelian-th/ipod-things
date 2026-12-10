# SPDX-License-Identifier: GPL-3.0-only
ID := split-artists
MODULES := main
main_SOURCES := main.c parser.c split_artists.c
OUT ?= build
ifndef SDK
$(error set SDK to an unpacked RevisionOS SDK)
endif
include $(SDK)/rv.mk

.PHONY: check
check:
	mkdir -p $(OUT)
	cc -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined -I. -I$(SDK) tests/test_split_artists.c -o $(OUT)/test
	$(OUT)/test
