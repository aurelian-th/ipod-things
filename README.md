<div align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="assets/logo/revisionos-banner-dark.svg">
    <source media="(prefers-color-scheme: light)" srcset="assets/logo/revisionos-banner-light.svg">
    <img alt="RevisionOS" src="assets/logo/revisionos-banner-light.svg" width="540">
  </picture>
</div>

<p align="center">
  Plug-and-play custom firmware distribution, extensions, and native games for the Apple iPod Classic (6G, 6.5G, and 7G on firmware 2.0.5, FAT32 storage).
</p>

<p align="center">
  <a href="https://ko-fi.com/aurelianth"><img src="https://img.shields.io/badge/Support%20on-Ko--fi-ff5e5b?logo=ko-fi&logoColor=white" alt="Support on Ko-fi"></a>
  <a href="https://github.com/aurelian-th/ipod-things/releases"><img src="https://img.shields.io/github/v/release/aurelian-th/ipod-things?label=Catalog" alt="Releases"></a>
  <a href="COPYING"><img src="https://img.shields.io/badge/License-GPL--3.0-blue" alt="GPL-3.0 license"></a>
</p>

---

RevisionOS is a modular firmware distribution for the iPod Classic (6G, 6.5G, and 7G). It adds loadable `.rvx` extensions, native `.flac` playback, synced lyrics, Dark Mode and `.rvt` themes, native `.eapp` games, and wired USB car integration while keeping Apple's stock 2.0.5 firmware intact. Disabled extensions stay unloaded and use zero RAM, and holding **Menu** at startup boots straight into stock Apple firmware.

## Screenshots

<p align="center">
  <img src="assets/screenshots/now-playing-dark.png" width="220" alt="Now Playing in Dark Mode">
  <img src="assets/screenshots/flac-96khz.png" width="220" alt="Native 24-bit 96 kHz FLAC Playback">
  <img src="assets/screenshots/lyrics-now-playing.png" width="220" alt="Synced lyrics viewer">
  <img src="assets/screenshots/car-audio-iap2.png" width="220" alt="Car Audio iAP1/iAP2 switch">
  <img src="assets/screenshots/dark-mode.png" width="220" alt="Appearance Dark Mode">
  <img src="assets/screenshots/accent-color-picker.png" width="220" alt="Accent Color picker">
  <img src="assets/screenshots/album-artists.png" width="220" alt="Album Artists browser">
  <img src="assets/screenshots/game-2048.png" width="220" alt="Native 2048 game">
</p>

## What is included

- **FLAC Playback (`flac.rvx`):** Native lossless `.flac` playback up to 24-bit/192 kHz with 2x/4x FIR decimation above 48 kHz and selectable noise-shaped or flat TPDF 24-bit dithering.
- **Folder Sync (`foldersync.rvx`):** On-device drag-and-drop sync for FLAC, ALAC/AAC (`.m4a`/`.m4b`/`.mp4`), MP3, WAV, and AIFF under `/Music/` plus `/Playlists/*.m3u`, with streaming `iTunesDB` writes for 5,000+ track libraries, 255-byte paths, and cached RGB565 album art.
- **Car Audio (`iap2.rvx`):** Wired USB `iAP1 / iAP2` switch under **Settings > Audio & Playback > Car Audio** with 44.1 kHz UAC1 digital audio, library sync, album artwork up to 512 KiB, steering-wheel controls, connect auto-play guard, and opt-in diagnostics logging. See [CarModeCompatibility.md](CarModeCompatibility.md) for tested vehicles and logging instructions.
- **Synced and embedded lyrics (`lyrics.rvx`):** Embedded MP4/ID3v2 (`SYLT`/`USLT`) and `.lrc` lyrics viewer in Song and Now Playing context menus with auto-scrolling, multi-line word wrapping, Click Wheel scrub and snap-back, and Light/Dark Mode support.
- **Twenty-nine modular `.rvx` extensions:** Dark Mode, scrollable 5-circle Accent Color picker, and `.rvt` themes (`appearance.rvx`), Ambient Art glow behind Cover Flow and Now Playing (`ambient-art.rvx`), Battery Percentage in the status bar (`battery-percentage.rvx`), Flat Album Cover (`flat-cover.rvx`), Cover Grid with scaling and album track popup modal (`cover-grid.rvx`), Night Shift, Album Artists (`TPE2`), FLAC Playback, Folder Sync, Hold Standby Clock, Silent Remote Volume, Playback Queue, Equalizer, Crossfeed, Compressor, Channels, Clicker Modes, Chapter Menu, File Info, Fast Seek, Long Audio Fix, and Homebrew loading.
- **Native `.eapp` games and apps:** Prebuilt games (`Doodle Jump`, `Plants vs. Zombies`, `2048`) and apps (`Dice`) ready to copy onto the iPod under `/Revision/Games/` and `/Revision/Apps/`.
- **Archive and desktop management:** Previous package builds are archived under `Archive/` for downgrades via **Revision Manager**, which also provides DFU setup, Store updates, and drag-and-drop Music sync (FLAC/ALAC/MP3/WAV/AIFF, `ArtworkDB` thumbnails, `iTunesDB`, and `hash58` signing without iTunes).

## Repository contents

| Folder | Contents | Guide |
|---|---|---|
| [`Firmware/`](Firmware/) | Non-distributive RevisionOS core and companion recipes (no Apple firmware bytes) | [Installation guide](docs/install.md) |
| [`Extensions/`](Extensions/) | 29 precompiled `.rvx` modules ready to copy to `/Revision/Extensions/` | [Extensions guide](docs/extensions.md) |
| [`Games/`](Games/) | Prebuilt `.eapp` games (`doodlejump/`, `pvz/`, `2048/`) and game credits | [Games README](Games/README.md) |
| [`Apps/`](Apps/) | Prebuilt `.eapp` apps (`dice/`) and app credits | [Apps README](Apps/README.md) |
| [`Archive/`](Archive/) | Previous versions of extensions and games indexed in `catalog.json` | [Catalog](catalog.json) |
| [`Themes/`](Themes/) | Bundled `.rvt` themes (`flat.rvt`) and theme installation instructions | [Themes README](Themes/README.md) |
| [`source/`](source/) | Complete GPL-3.0 corresponding source for firmware, extensions, games, host tools, and installer | [Source build guide](source/README.md) |
| [`docs/`](docs/) | Guides for installation, extensions, Car Audio, lyrics, and recovery | [Recovery guide](docs/recovery.md) |

## Quick start

1. Install RevisionOS with **Revision Manager** (recommended) or the non-distributive recipes in [`Firmware/`](Firmware/) using your own copy of `iPod_38.2.0.5.ipsw`. See [docs/install.md](docs/install.md).
2. Copy `.rvx` files from [`Extensions/`](Extensions/) into `/Revision/Extensions/` on your iPod, or install them directly from **Revision Manager -> Store**.
3. Add `.flac`, `.m4a`, `.mp3`, `.wav`, or `.aiff` music either by copying files directly into `/Music/` (and `.m3u` playlists into `/Playlists/`) with **Folder Sync (`foldersync.rvx`)** enabled, or through **Revision Manager -> Music sync**. Place any external `.lrc` files under `/Lyrics/` (see [docs/lyrics.md](docs/lyrics.md)).
4. Copy game and app folders from [`Games/`](Games/) and [`Apps/`](Apps/) into `/Revision/Games/` and `/Revision/Apps/` (with `homebrew.rvx` enabled).
5. Safely eject, unplug, and configure features under **Settings > Utilities > Extensions**.

## Support

If RevisionOS is useful on your iPod Classic, you can support ongoing development on [Ko-fi](https://ko-fi.com/aurelianth).

## License and open-source credits

Distributed under GPL-3.0-only; see [COPYING](COPYING) and [NOTICE](NOTICE) for full license terms, attribution, and corresponding source details. Complete corresponding source code is included under [`source/`](source/). Apple copyrighted firmware is never distributed here.

RevisionOS builds on [RevolaOS](https://github.com/RevolaOS) (core firmware, extension loader, SDK, theme engine, `eapp-sdk`, QEMU emulator updates, and first-party extensions, GPL-3.0-only), [RepriseOS](https://github.com/lgreitis/osos-lab) and [RepriseOS Installer](https://github.com/lgreitis/repriseos-installer) by lgreitis and contributors (2.0.5 boot chain, reverse engineering, dark palette/artwork, and original game SDK, GPL-3.0-only), [PodBox](https://github.com/anthonyfletcher/podbox) by Anthony Fletcher (iAP2 packet framing and HID reassembly reference, GPL-2.0-or-later), [Rockbox](https://github.com/Rockbox/rockbox) (bootloader, dual-boot installer, hardware drivers, USB helper, `libffmpegFLAC`, and Crossfeed/Channels/Compressor DSP, GPL-2.0-or-later), [IpodOS-Research](https://github.com/BlackAndBlue95/IpodOS-Research) by BlackAndBlue95 (`rbflac`/`rbfir` FLAC integration, noise-shaped dithering, and `libsync`/`rbjpeg` Folder Sync reference), [wInd3x](https://github.com/freemyipod/wInd3x) by Serge "q3k" Bazanski (BootROM DFU exploit and tooling, GPL-2.0-or-later), [giek2000](https://github.com/giek2000/ipod-classic-firmware-research) (iPod Classic firmware research), [Cupertino Icons](https://github.com/flutter/packages) (MIT), and Khronos OpenGL ES 1.1 / EGL headers (MIT / Apache-2.0).
