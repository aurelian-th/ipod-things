# SPDX-License-Identifier: GPL-3.0-only
ID := codec
MODULES := main
main_SOURCES := main.c startup.c stream.c block.c sm1.c rate.c
OUT ?= build
EXTRA_CFLAGS := -DRV_LIBC_ARM -I$(OUT) -include rv_compat.h
main_ARM_SOURCES := halve.c decode.c
X17 ?= /home/phantom/Desktop/iPod/toolchain/bin/x17
PYTHON ?= python3
include $(or $(SDK),$(error set SDK to an unpacked RVX SDK))/rv.mk

$(OUT)/pcm24.x17i: sm1/pcm24.sm sm1/dither.sm | $(OUT)
	$(X17) image $< -o $@

$(OUT)/pcm24.inc: $(OUT)/pcm24.x17i sm1/image.py | $(OUT)
	$(PYTHON) sm1/image.py $< $@.new && mv $@.new $@

$(OUT)/main/sm1.c.o: EXTRA_CFLAGS += -I$(OUT)
$(OUT)/main/sm1.c.o: $(OUT)/pcm24.inc Makefile
$(OUT)/main-arm/halve.c.o: EXTRA_CFLAGS += -O3
$(OUT)/main-arm/decode.c.o: EXTRA_CFLAGS += -O3 -fno-section-anchors
$(OUT)/main-arm/decode.c.o: Makefile
