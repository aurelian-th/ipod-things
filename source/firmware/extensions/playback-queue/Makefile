# SPDX-License-Identifier: GPL-3.0-only
# make SDK=/path/to/revision-sdk
ID := playback-queue
MODULES := main
main_SOURCES := main.c queue.c
ifndef SDK
$(error set SDK to an unpacked RevisionOS SDK)
endif
include $(SDK)/rv.mk
