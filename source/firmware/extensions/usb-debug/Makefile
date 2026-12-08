# SPDX-License-Identifier: GPL-3.0-only
# make SDK=/path/to/revision-sdk            the extension
# make SDK=/path/to/revision-sdk MAILBOX=1  emulator test build; never install it on a device
ID := usb-debug
MODULES := main
main_SOURCES := main.c
ifeq ($(MAILBOX),1)
EXTRA_CFLAGS += -DUSB_DEBUG_MAILBOX
endif
ifndef SDK
$(error set SDK to an unpacked RevisionOS SDK)
endif
include $(SDK)/rv.mk
