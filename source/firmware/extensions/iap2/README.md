# Car Audio (iAP1 / iAP2 Switch)

Native USB car audio and iAP1/iAP2 protocol switcher for Apple RetailOS 2.0.5, built as a RevisionOS extension (`/Revision/Extensions/iap2.rvx`).

## Features

- **iAP2 mode (newer cars, default):** Implements native DWC2 EP3 IN transmit, iAP2 link-layer session management, MFi authentication/identification, USB 2.10 + BOS descriptors, USB digital audio (`44.1 kHz` UAC1), Now Playing metadata and live progress/scrubbing, embedded JPEG cover artwork transfer (`<= 512 KiB`), full media library/playlist/queue sync, and steering-wheel / head-unit HID controls. Tested and working on MIB3, UConnect 4, and 2023 Honda CR-V; includes USB 2.10 + BOS for Mercedes-Benz NTG5 and selectable USB Identity (`iPod`, `iPhone` `0x12a8`, `Car Only` Audio+HID on Config 1) for head units such as Ford Sync 4.
- **iAP1 mode (older cars and docks):** Cleanly passes all USB HID and control traffic straight through to stock Apple RetailOS for older 30-pin stereos and speaker docks.

## Settings

Adds **Car Audio** under **Settings** (after Sound Check) with an Apple-style car icon preview:

- **Protocol (`iAP1` / `iAP2`):** Switches between classic iAP1 and modern iAP2.
- **USB Identity (`iPod` / `iPhone` / `Car Only`):** Active in iAP2 mode. Keep `iPod` (`0x1261`, dual config) for PC/Mac sync and most cars; use `iPhone` (`0x12a8`, `"iPhone"`, dual config) or `Car Only` (`0x12a8`, Audio+HID on Config 1 with no disk) for head units that ignore iPod Classic.
- **Status:** Shows live connection/audio rate (`Ready (iAP2)`, `Classic (iAP1)`, `Connecting...`, `Connected (44k)`, or `Replug USB` when switched mid-connection).
- **Diagnostics (`Off` / `On`):** Writes `/Revision/Data/Extensions/iap2/diag.txt` with USB enumeration, descriptor, vendor, EP3 IN TX, link, and session counters.
- **About Modes:** Explains older vs. newer car compatibility and USB Identity modes.

## Requirements and build

Requires RevisionOS core and SDK API `1.77` or newer.

```sh
make SDK=/path/to/revola-sdk
make check SDK=/path/to/revola-sdk
```

Build uses Rockbox ARM GCC 9.5.0 (`CROSS_COMPILE=...`) and enforces Thumb-only module code (`tests/check_veneers.py`) so no unrelocated ARM/Thumb veneers are emitted.
