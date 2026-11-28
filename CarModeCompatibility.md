# Car mode compatibility

Compatibility status for the Car Audio (`iap2.rvx`) extension on RevisionOS. See [docs/car-audio.md](docs/car-audio.md) for setup steps and mode descriptions.

## Verified working systems

| Vehicle | Infotainment system | Extension version | Cable / setup | Library tested | Working features |
| :--- | :--- | :--- | :--- | :--- | :--- |
| 2023 Škoda Kodiaq | VW Group MIB3 | `v0.3.1` / `v1.0.0+` | USB-C to 30-pin | 5,070 tracks | 44.1 kHz USB digital audio, library and playlist sync, album artwork up to 512 KiB, live progress and scrubbing, steering-wheel controls |
| Dodge Ram | Stellantis UConnect 4 (Panasonic hardware) | `v1.2.0` | USB-A to 30-pin (`USB 2`) | 689 tracks | 44.1 kHz USB digital audio, metadata, album artwork, shuffle and transport controls |

### Notes on verified systems

- **VW Group MIB3 (`2023 Škoda Kodiaq`):** Verified end-to-end with USB audio streaming (`Route:USB(1)`, `44100 Hz`), full library browsing, embedded JPEG cover artwork (`160,482 B` tested), and steering-wheel controls.
- **Stellantis UConnect 4 (`Dodge Ram`, Panasonic hardware):** Verified working in `iap2.rvx` `v1.2.0` after adding EP0 vendor `0x53` request handling, unpadded/short HID Output reports, and `wValue` low byte `0x00` matching.

## Systems currently in testing

These vehicles and head units are actively being tested or awaiting live diagnostic captures.

| Vehicle / brand | System / head unit | Status | Notes |
| :--- | :--- | :--- | :--- |
| Suzuki Jimny (2026) | Factory USB audio | In testing | Awaiting `diag.txt` capture |
| Mercedes-Benz GLC 300 (2019) | Factory USB audio | In testing | Awaiting `diag.txt` capture |
| Honda (including Civic) | Factory USB audio | In testing | Awaiting `diag.txt` capture |
| Alpine | Aftermarket USB head units | In testing | Awaiting `diag.txt` capture |
| Toyota | Factory USB audio | In testing | Awaiting `diag.txt` capture |
| Stellantis vehicles | UConnect 5 | In testing | Awaiting live hardware verification |

## Choosing between iAP2 and iAP1

- **iAP2 mode (default):** For modern head units that expect wired USB iAP2 iPhone or iPod media playback (44.1 kHz digital audio, metadata, artwork, and library sync). CarPlay screen projection is a separate protocol and is not part of this extension.
- **iAP1 mode:** Passes USB HID and control traffic straight through to stock RetailOS for older 30-pin car stereos, speaker docks, and analog 30-pin interface cables.
- Unplug and reconnect the USB cable after changing modes.

## Reporting results and submitting logs

If a head unit works or fails to connect, open an issue in this repository and include your vehicle model, year, infotainment system name, and `diag.txt` log:

1. On the iPod, open **Settings > Car Audio > Diagnostics** and set it to **On**.
2. Plug the iPod into the car's USB media port and wait 15 to 20 seconds (or start playback if it connects).
3. You can inspect live counters under **Settings > Car Audio > View Diagnostics**.
4. Connect the iPod to a computer and upload `/Revola/Data/Extensions/iap2/diag.txt`.
