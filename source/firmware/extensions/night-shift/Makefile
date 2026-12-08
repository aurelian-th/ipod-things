# SPDX-License-Identifier: GPL-3.0-only
ID := night-shift
MODULES := main
main_SOURCES := main.c night_shift.c schedule.c sun.c
ASSETS := assets/settings-night-shift.png
OUT ?= build
ifndef SDK
$(error set SDK to an unpacked RevisionOS SDK)
endif
include $(SDK)/rv.mk

.PHONY: check
check:
	mkdir -p $(OUT)
	cc -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined -I. -I$(SDK) test.c -o $(OUT)/test
	$(OUT)/test
