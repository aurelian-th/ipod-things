# Extensions

Compiled `.rvx` modules for RevisionOS (API 1.78). Copy any extension file into `/Revision/Extensions/` on your iPod, safely eject, and toggle it on or off under **Settings > Utilities > Extensions**. Disabled extensions are not loaded and use zero RAM.

Current release versions are tracked in [catalog.json](../catalog.json) and shown directly in Revision Manager and **Settings > Utilities > Extensions**. Verify all extension checksums with `sha256sum -c SHA256SUMS.txt`.

## Bundled extensions

| File | Name | Type | Author | Default | Description |
|---|---|---|---|---|---|
| `iap2.rvx` | Car Audio | Connectivity | 0xAu | On | Wired USB iAP1/iAP2 switch with 44.1 kHz digital audio, album artwork up to 512 KiB, library sync, steering-wheel controls, and built-in diagnostics logging. Tested and working on MIB3 and UConnect 4; see [CarModeCompatibility.md](../CarModeCompatibility.md) |
| `lyrics.rvx` | Lyrics | Media | 0xAu | On | Embedded MP4/ID3v2 (`SYLT`/`USLT`) and `.lrc` lyrics viewer in Song and Now Playing context menus with Click Wheel scrub, snap-back, and Light/Dark Mode support |
| `playback-queue.rvx` | Playback Queue | Media | 0xAu | On | Adds Play Next, Play Last, and an editable Queue screen |
| `iap-auth-bypass.rvx` | iAP Auth Bypass | Connectivity | 0xAu | On | Allows iAP1 accessories to run auth-gated commands without an auth chip (leave off when using `iap2.rvx` in iAP2 mode) |
| `album-artists.rvx` | Album Artists | Media | 0xAu | Off | Browse music grouped by Album Artist (`TPE2`) with Track Artist fallback and sort-tag ordering |
| `ambient-art.rvx` | Ambient Art | Customization | 0xAu | Off | Dynamic album-art ambient glow behind Cover Flow and Now Playing in Light and Dark mode |
| `appearance.rvx` | Appearance | Customization | 0xAu | Off | Dark Mode, scrollable Accent Color picker, Menu Covers, and `.rvt` themes from `/Revision/Themes/` |
| `battery-percentage.rvx` | Battery Percentage | Customization | 0xAu | Off | Shows battery percentage in the status bar (`Near Battery`, `Inside Battery`, `Only Percentage`, or `Off`) |
| `channels.rvx` | Channels | Audio | RevolaOS | Off | Stereo width control (0% to 250%), mono, karaoke, and channel swap modes |
| `chapter-marks.rvx` | Chapter Marks | Media | RevolaOS | On | Hides chapter marks on the Now Playing bar when tracks have too many to distinguish |
| `chapter-menu.rvx` | Chapter Menu | Media | RevolaOS | On | Opens a browsable chapter list from podcast, iTunes U, or playing track context menus |
| `clicker-modes.rvx` | Clicker Modes | Audio | RevolaOS | On | Routes click wheel sound to speaker, headphones, both, or off |
| `compressor.rvx` | Compressor | Audio | RevolaOS | Off | Dynamic range compressor with an interactive editor |
| `cover-grid.rvx` | Cover Grid | Customization | 0xAu (ported from RevolaOS) | Off | Browses albums as a scaled grid (`3x2`, `4x3`, `5x4`) with a Cover Flow-style album track popup modal |
| `crossfeed.rvx` | Crossfeed | Audio | RevolaOS | Off | Blends left and right channels for more natural headphone listening |
| `equalizer.rvx` | Equalizer | Audio | RevolaOS | On | Distortion-free Apple EQ presets plus a 5-band Custom EQ editor |
| `eu-volume-limit.rvx` | EU Volume Limit | Audio | RevolaOS | On | Removes the EU volume cap and warning when the volume limit is off |
| `fast-seek.rvx` | Fast Seek | Media | RevolaOS | On | Jumps directly to seek targets in long AAC and ALAC files instead of stepping frame by frame |
| `file-info.rvx` | File Info | Media | RevolaOS | On | Shows tags, codec details, and file properties from a track context menu |
| `flac.rvx` | FLAC Playback | Audio | 0xAu | Off | Native lossless `.flac` playback up to 24-bit/192 kHz with 2x/4x FIR decimation and selectable noise-shaped or flat TPDF dithering (requires core API 1.75 `revision.bin`) |
| `flat-cover.rvx` | Flat Album Cover | Customization | 0xAu | Off | Displays Now Playing album artwork flat and straight without 3D tilt or reflection |
| `foldersync.rvx` | Folder Sync | Media | 0xAu | Off | On-device drag-and-drop sync for FLAC, ALAC/AAC (`.m4a`/`.m4b`/`.mp4`), MP3, WAV, and AIFF under `/Music/` plus `/Playlists/*.m3u` with cached RGB565 album art (requires core API 1.76 `revision.bin`) |
| `hold-standby-clock.rvx` | Hold Standby Clock | Customization | 0xAu | Off | Jumps straight to Apple's standby clock when Hold is locked while keeping the Backlight Timer; requires this custom RevisionOS `revision.bin` build |
| `homebrew.rvx` | Homebrew | Utility | RevolaOS | On | Lists and launches unsigned `.eapp` apps and games from `/Revision/Apps/` and `/Revision/Games/` under Extras |
| `long-audio-fix.rvx` | Long Audio Fix | Media | RevolaOS | On | Fixes playback stopping early on AAC and ALAC files longer than 13.5 hours |
| `night-shift.rvx` | Night Shift | Customization | 0xAu | Off | Warmer display colors manually or on a sunset-to-sunrise schedule |
| `progress-indicator.rvx` | Progress Indicator | Media | RevolaOS | On | Draws half-filled circles on partially played podcasts and iTunes U episodes |
| `silent-remote-volume.rvx` | Silent Remote Volume | Utility | 0xAu | Off | Stops wired headphone inline and dock remote volume presses from waking the screen or resetting the backlight timer; requires this custom RevisionOS `revision.bin` build |
| `usb-debug.rvx` | USB Debug | Developer | RevolaOS | Off | Developer tool for inspecting the iPod over USB while playing (blocks disk sync while enabled) |

See [the extensions guide](../docs/extensions.md) for installation, memory usage, and state troubleshooting.

