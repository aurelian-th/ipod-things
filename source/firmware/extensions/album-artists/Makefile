# SPDX-License-Identifier: GPL-3.0-only
ID := album-artists
MODULES := main
main_SOURCES := main.c album_artist.c album_artists.c screen.c
OUT ?= build
ifndef SDK
$(error set SDK to an unpacked RevisionOS SDK)
endif
include $(SDK)/rv.mk

.PHONY: check
check:
	mkdir -p $(OUT)
	cc -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined -I. -I$(SDK) tests/test_album_artists.c -o $(OUT)/test
	$(OUT)/test
