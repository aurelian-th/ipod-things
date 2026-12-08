# SPDX-License-Identifier: GPL-3.0-only
ID := progress-indicator
MODULES := main
main_SOURCES := main.c bitmap.c
ifndef SDK
$(error set SDK to an unpacked RevisionOS SDK)
endif
include $(SDK)/rv.mk

.PHONY: check
check:
	python3 tests/run.py $(SDK)
