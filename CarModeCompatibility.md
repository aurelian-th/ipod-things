# Car mode compatibility

Compatibility status for the Car Audio (`iap2.rvx`) extension on RevisionOS. See [docs/car-audio.md](docs/car-audio.md) for setup steps and mode descriptions.

## Verified working systems

| Infotainment system | Tested vehicles | Extension version | Cable / setup | Working features |
| :--- | :--- | :--- | :--- | :--- |
| VW Group MIB3 | 2023 Škoda Kodiaq | `v0.3.1` / `v1.0.0+` | USB-C to 30-pin | 44.1 kHz USB digital audio, library and playlist sync (5,070 tracks tested), album artwork up to 512 KiB, live progress and scrubbing, steering-wheel controls |
| Stellantis UConnect 4 (Panasonic hardware) | Dodge Ram | `v1.2.0+` | USB-A to 30-pin (`USB 2`) | 44.1 kHz USB digital audio, metadata, album artwork, shuffle and transport controls (689 tracks tested) |
| Honda Display Audio | 2023 Honda CR-V Hybrid | `v1.2.0+` | USB to 30-pin | Verified working via live vehicle testing |
| Mazda Connect 2 | 2021 Mazda MX-30 | `v1.3.3+` | USB to 30-pin (`iPod` identity) | USB digital audio, album artwork, playlists, library browsing, and steering-wheel controls (`48 kHz` sample-rate signaling fixed in `v1.3.4`; `#27`) |
| Subaru STARLINK | 2026 Subaru Crosstrek | `v1.3.3+` | USB to 30-pin, iAP2, iPod identity | Audio and song information work. Cover art does not display. |
| Subaru STARLINK S (Harman) | 2022 Subaru Forester Wilderness | `v1.3.3` | USB to 30-pin, iAP2, iPod identity | Connection confirmed on firmware `Rel_UK.25.38.70`. |
| Toyota / Subaru BRZ Multimedia | 2023 Toyota GR86 | `v1.3.3+` | USB to 30-pin, iAP2, iPod identity | Audio and song information work. Cover art does not display. |

### Notes on verified systems

- **VW Group MIB3** (tested on 2023 Škoda Kodiaq): Verified end-to-end with USB audio streaming (`Route:USB(1)`, `44100 Hz`), full library browsing, embedded JPEG cover artwork (`160,482 B` tested), and steering-wheel controls.
- **Stellantis UConnect 4** (Panasonic hardware, tested on Dodge Ram): Verified working in `iap2.rvx` `v1.2.0+` after adding EP0 vendor `0x53` request handling, unpadded/short HID Output reports, and `wValue` low byte `0x00` matching.

## Systems currently in testing

These infotainment systems and aftermarket head units are actively being tested or awaiting live diagnostic captures.

| Infotainment system / head unit | Tested vehicles / brand | Status | Notes |
| :--- | :--- | :--- | :--- |
| Mercedes-Benz NTG5 | Mercedes-Benz GLC 300 (2019) | Ready for `v1.3.0+` re-test | `v1.3.0` added USB 2.10 + BOS descriptor support for NTG5; awaiting `diag.txt` capture |
| Ford SYNC 4 | Ford vehicles | No connection on `v1.3.3` | All three USB identities failed. With iPhone identity, SYNC 4 selected configuration 2 but sent no HID reports. Car Only capture needed (#4). |
| Toyota Audio Multimedia | Toyota Tacoma (2020) | iAP1 works with iPod identity | On `v1.3.3`, iAP2 completes the link handshake but receives no reply to the certificate request (#15). |
| Toyota Audio Multimedia (CarPlay) | Toyota Highlander (2023) | In testing | Charges only on pre-`v1.3.0`; awaiting `v1.3.0+` USB Identity test and `diag.txt` |
| Kenwood DMX907S | Kenwood aftermarket | Awaiting retest on `v1.3.3` or later | On `v1.3.2`, USB resets after the certificate request (#17). |
| Honda Display Audio (2026) | Honda Civic (2026) | In testing | Awaiting `diag.txt` capture |
| Suzuki factory USB audio | Suzuki Jimny (2026) | In testing | Awaiting `diag.txt` capture |
| Alpine aftermarket head units | Alpine | In testing | Awaiting `diag.txt` capture |
| Kenwood aftermarket head units | Kenwood | In testing | Awaiting `diag.txt` capture |
| Stellantis UConnect 5 | Stellantis vehicles | In testing | Awaiting live hardware verification |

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
