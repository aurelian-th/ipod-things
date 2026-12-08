# Folder sync (`foldersync.rvx`)

On-device drag-and-drop music sync and lazy album art caching for RevisionOS on the iPod Classic 7th Generation (RetailOS 2.0.5).

## What it does

- Scans `/Music/` for `.flac`, `.m4a` (AAC and ALAC), `.m4b`, `.mp4`, `.mp3`, `.wav`, and `.aiff`/`.aif`/`.aifc` files plus `/Playlists/` for `.m3u`/`.m3u8` playlists on every boot and after every USB Disk Mode disconnect.
- Incrementally updates `/iPod_Control/iTunes/iTunesDB` while preserving existing iTunes/Finder tracks, play counts, ratings, and database IDs. Uses a 3-pass streaming writer and streaming HMAC-SHA1 `hash58` signer (no second full `iTunesDB` copy in RAM) so 5,000+ track libraries fit within the iPod Classic 7G boot heap.
- Writes standard `mhod` type 4 (`ARTIST`) and type 22 (`ALBUMARTIST`) tags compatible with stock menus and `album-artists.rvx`.
- Extends Apple's 35-byte inline track locations to 255-byte heap `FLPT` records and fixes Apple's UTF-16-to-UTF-8 truncation and FAT32 LFN sector-straddle bugs for non-ASCII filenames.
- Decodes `cover.jpg` / `folder.jpg` / `front.jpg` / `cover.jpeg` / `albumart.jpg` or embedded FLAC `PICTURE`, MP4/M4A `covr`, and MP3 ID3v2 `APIC`/`PIC` cover art into RGB565 thumbnails cached in `/Revision/Data/Extensions/foldersync/covers.db` before Apple loads the library, with optional 16x16 blue-noise dithering.

## Building and testing

```bash
ASAN_OPTIONS=detect_leaks=0 make -C firmware/extensions/foldersync check \
  SDK=/home/phantom/Desktop/iPod/firmware/core/.build/sdk

make -C firmware/extensions/foldersync \
  SDK=/home/phantom/Desktop/iPod/firmware/core/.build/sdk \
  CROSS_COMPILE=/home/phantom/Desktop/iPod/toolchain/arm-elf-eabi-9.5.0/bin/arm-elf-eabi-
```
