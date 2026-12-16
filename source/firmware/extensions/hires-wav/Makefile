# SPDX-License-Identifier: GPL-3.0-only
ID := hires-wav
MODULES := main
main_SOURCES := main.c
main_ARM_SOURCES := wav.c
EXTRA_CFLAGS := -I../codec -include codec_client.h
include $(or $(SDK),$(error set SDK to an unpacked RVX SDK))/rv.mk

$(OUT)/main-arm/wav.c.o: ARM_CFLAGS += -O2
$(OUT)/main-arm/wav.c.o: Makefile
