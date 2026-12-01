#!/bin/sh
# Package installation also runs in containers without a running udev daemon.
if command -v udevadm >/dev/null 2>&1; then
    udevadm control --reload-rules || true
    udevadm trigger --subsystem-match=usb --attr-match=idVendor=05ac --attr-match=idProduct=1223 || true
    udevadm trigger --subsystem-match=usb --attr-match=idVendor=f055 --attr-match=idProduct=180d || true
    udevadm settle --timeout=3 || true
fi
exit 0
