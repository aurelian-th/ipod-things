# Car mode compatibility

Compatibility status for the Car Audio (`iap2.rvx`) extension on RevisionOS. See [docs/car-audio.md](docs/car-audio.md) for setup steps and mode descriptions.

## Verified working systems

| Vehicle | Infotainment system | Extension version | Cable / setup | Library tested | Working features |
| :--- | :--- | :--- | :--- | :--- | :--- |
| 2023 Škoda Kodiaq | VW Group MIB3 | `v0.3.1` / `v1.0.0+` | USB-C to 30-pin | 5,070 tracks | 44.1 kHz USB digital audio, library and playlist sync, album artwork up to 512 KiB, live progress and scrubbing, steering-wheel controls |
| Dodge Ram | Stellantis UConnect 4 (Panasonic hardware) | `v1.2.0` | USB-A to 30-pin (`USB 2`) | 689 tracks | 44.1 kHz USB digital audio, metadata, album artwork, shuffle and transport controls |
| 2023 Honda CR-V Hybrid | Factory USB audio | `v1.2.0+` | USB to 30-pin | Community library | Verified working via live vehicle testing |
| 2026 Subaru Crosstrek | Factory USB audio | `v1.3.3` | USB to 30-pin | Community library | Audio playback and song metadata working (cover art not displaying yet; tracked in `#9`) |
| 2023 Toyota GR86 | Factory USB audio (BRZ platform) | `v1.3.3` | USB to 30-pin | Community library | Audio playback and song metadata working (cover art not displaying yet; tracked in `#8`) |
| 2021 Mazda MX-30 | Mazda Connect 2 | `v1.3.3+` | USB to 30-pin (`iPod` identity) | Community library | USB digital audio, album artwork, playlists, library browsing, and steering-wheel controls (`48 kHz` sample-rate signaling fixed in `v1.3.4`; `#27`) |

### Notes on verified systems

- **VW Group MIB3 (`2023 Škoda Kodiaq`):** Verified end-to-end with USB audio streaming (`Route:USB(1)`, `44100 Hz`), full library browsing, embedded JPEG cover artwork (`160,482 B` tested), and steering-wheel controls.
- **Stellantis UConnect 4 (`Dodge Ram`, Panasonic hardware):** Verified working in `iap2.rvx` `v1.2.0` after adding EP0 vendor `0x53` request handling, unpadded/short HID Output reports, and `wValue` low byte `0x00` matching.

## Systems currently in testing

These vehicles and head units are actively being tested or awaiting live diagnostic captures.

| Vehicle / brand | System / head unit | Status | Notes |
| :--- | :--- | :--- | :--- |
| Mercedes-Benz GLC 300 (2019) | Mercedes-Benz NTG5 | Ready for `v1.3.0` re-test | `v1.3.0` added USB 2.10 + BOS descriptor support for NTG5; awaiting `diag.txt` capture |
| Ford vehicles | Ford Sync 4 | Ready for `v1.3.0` re-test | `v1.3.0` added selectable USB Identity (`iPhone 0x12a8` and `Car Only`); awaiting `diag.txt` capture |
| Subaru Forester (2022) | Factory 8" head unit (CarPlay) | Ready for `v1.3.3` re-test | `v1.2.1` added multi-EA `SYN` + `RST\|ACK` support; awaiting `diag.txt` capture |
| Toyota Tacoma (2020) | Factory USB audio | Ready for `v1.3.3` re-test | `v1.3.2` added 31-byte report `0x11` iAP2 `SYN` handling; awaiting re-test (`#15`) |
| Kenwood DMX907S | Aftermarket USB head unit | In testing | Tracked in `#17`; awaiting `diag.txt` capture |
| Toyota Highlander (2023) | Factory head unit (CarPlay) | In testing | Charges only on pre-`v1.3.0`; awaiting `v1.3.0` USB Identity test and `diag.txt` |
| Honda Civic (2026) | Factory USB audio | In testing | Awaiting `diag.txt` capture |
| Suzuki Jimny (2026) | Factory USB audio | In testing | Awaiting `diag.txt` capture |
| Alpine | Aftermarket USB head units | In testing | Awaiting `diag.txt` capture |
| Kenwood | Aftermarket USB head units | In testing | Awaiting `diag.txt` capture |
| Stellantis vehicles | UConnect 5 | In testing | Awaiting live hardware verification |

## Choosing between iAP2 and iAP1

- **iAP2 mode (default):** For modern head units that expect wired USB iAP2 iPhone or iPod media playback (44.1 kHz digital audio, metadata, artwork, and library sync). CarPlay screen projection is a separate protocol and is not part of this extension.
- **iAP1 mode:** Passes USB HID and control traffic straight through to stock RetailOS for older 30-pin car stereos, speaker docks, and analog 30-pin interface cables.
- Unplug and reconnect the USB cable after changing modes.

## Reporting results and submitting logs

Follow the full step-by-step [Car Audio diagnostics guide](docs/car-audio-diagnostics.md) before opening an issue. Summary:

1. On the iPod, open **Settings > Audio & Playback > Car Audio > Diagnostics** and set it to **On** (keep **Protocol** set to **iAP2**).
2. Test with **USB Identity: iPod** first, then try **iPhone**, and finally **Car Only** if the head unit refuses to leave Config 1. Plug in for 15 to 20 seconds per test.
3. If you tested **Car Only**, switch **USB Identity** back to **iPod** on the iPod screen before connecting to a computer (do not change **Protocol** to **iAP1** before copying the log).
4. Connect the iPod to a computer and attach `/Revision/Data/Extensions/iap2/diag.txt` to a new Car Audio compatibility issue.
