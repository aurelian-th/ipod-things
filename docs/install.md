# Installing RevisionOS

RevisionOS runs on the iPod Classic 6G, 6.5G, and 7G with FAT32 storage and Apple firmware 2.0.5. Stock Apple firmware remains untouched on the iPod and can always be booted by holding **Menu** at startup.

## Requirements

- iPod Classic 6G, 6.5G, or 7G formatted as **FAT32** (Windows-formatted iPod is supported; Mac-formatted HFS+ is not supported)
- Direct USB-A 30-pin cable (avoid USB-C hubs and third-party USB-C-to-30-pin cables during DFU flashing, as they can fail BootROM preflight with `os error 31`)
- Your own copy of Apple's `iPod_38.2.0.5.ipsw`
- A backup of your music library and iPod data

RevisionOS uses the `/Revision/` folder layout on the iPod FAT32 volume (`/Revision/Firmware/revision.bin`, `/Revision/Firmware/loader.bin`, `/Revision/Extensions/`, `/Revision/Games/`, `/Revision/Apps/`, `/Revision/Themes/`, `/Revision/Data/`). The dual-path bootloader checks `/Revision/Firmware/` first and falls back to `/Revola/Firmware/` when migrating older installs.

## Hardware limitations

The 2007 iPod Classic 6th Generation (80 GB and thick 160 GB) logic board physically lacks the Mikey accessory controller chip introduced on the 2008 6.5G (120 GB) and 2009 7G (thin 160 GB). That chip powers headset microphones and reads resistance and ultrasonic signals from wired inline headphone remotes.

Flashing Apple firmware 2.0.2 to 2.0.5 or RevisionOS onto a 6G will not enable inline headphone controls or microphone input, and replacing the 3.5 mm headphone jack cannot add them because the hardware is missing from the motherboard (sources: Olsro iPod Modding Guide on GitHub and Retro Refresh).

---

## Option 1: fresh install with Revision Manager (recommended)

1. Download **Revision Manager** for macOS (Universal), Windows, or Linux from [Releases](https://github.com/aurelian-th/ipod-things/releases).
2. Open **Revision Manager** and choose your `iPod_38.2.0.5.ipsw` file.
3. Select the extensions, games, and apps you want to bundle (or start with the recommended preset).
4. Put your iPod into **DFU mode**: unlock the Hold switch, then hold **Menu + Select (Center)** for about 12 seconds through the Apple logo until the screen goes completely black with the backlight off.
5. Follow the on-screen DFU steps. Revision Manager backs up your NOR flash first, assembles `revision.bin` and `loader.bin` locally from your IPSW, and installs RevisionOS onto your iPod.
6. Safely eject and reboot normally.

---

## Option 2: migrating from RepriseOS or RevolaOS

1. Connect your iPod in **USB Disk Mode** and open **Revision Manager**.
2. Open **Migrate**. Revision Manager detects:
   - RepriseOS (`/osos-cfw.bin`, `/iPod_Control/Games_RO/`)
   - Legacy root RevolaOS (`/revola.bin`, `/loader.bin`)
   - Existing `/Revola/` installations
3. Choose what to migrate (move `/Revola/` content into `/Revision/`, copy RepriseOS homebrew games into `/Revision/Games/`, update extensions, write RevisionOS `revision.bin`, and clean up legacy root files), then run the migration or import your selection into the DFU installer.

---

## Option 3: updating extensions, music, games, and firmware later

- **Using the Store:** Connect your iPod in USB Disk Mode, open **Revision Manager -> Store and updates**, and install, update, or remove extensions, games, apps, or `revision.bin` in place.
- **Syncing music directly on the iPod (`foldersync.rvx`):** Enable **Folder Sync** (plus **FLAC Playback** for `.flac` files, or **Codec Library** and the format plugin for `.opus`, `.ogg`/`.oga`, `.wv`, and hi-res `.wav`/`.aiff` files) under **Settings > Utilities > Extensions** on your iPod (requires core API 1.76+ `revision.bin`, or API 1.80 for Codec Library). Connect in USB Disk Mode, copy `.flac`, `.opus`, `.ogg`/`.oga`, `.wv`, `.m4a`/`.m4b`/`.mp4` (ALAC and AAC), `.mp3`, `.wav`, or `.aiff` files or album folders into `/Music/` and `.m3u`/`.m3u8` playlists into `/Playlists/`, then safely eject. RevisionOS scans `/Music/` and `/Playlists/`, streams the updated `iTunesDB` directly to disk (supporting 5,000+ track libraries), and caches RGB565 album art from folder covers (`cover.jpg`, `folder.jpg`, `front.jpg`, `cover.jpeg`, `albumart.jpg`) or embedded tags.
- **Syncing music from your computer (Revision Manager -> Music sync):** Connect your iPod in USB Disk Mode, open **Revision Manager -> Music sync**, drag and drop `.flac`, `.m4a`, `.mp3`, `.wav`, or `.aiff` files or album folders with cover art, and click **Sync to iPod** (enable **FLAC Playback** under **Settings > Utilities > Extensions** to play `.flac` tracks).
- **Manual copy:** Copy `.rvx` files from `Extensions/` into `/Revision/Extensions/`, `.eapp` folders from `Games/` and `Apps/` into `/Revision/Games/` and `/Revision/Apps/`, and `.lrc` lyrics files into `/Lyrics/` on the drive root, then safely eject.

## Troubleshooting macOS DFU detection (Finder error 1675)

On macOS, Finder's background `AMPDevicesAgent` daemon can grab an iPod within 2 seconds of entering BootROM DFU (`05ac:1223`) and push Apple's WTF recovery stage (`05ac:1245`), causing Finder to prompt for a restore (error `1675`) and Revision Manager to report that the iPod disconnected or left DFU mode.

To prevent Finder from hijacking DFU mode while installing:

1. Open **Terminal** and run:
   ```bash
   while true; do killall AMPDevicesAgent 2>/dev/null; sleep 0.2; done
   ```
2. Leave that Terminal window running, enter DFU mode on the iPod (`Menu + Select` until it reboots to a black screen), and click **Continue** in Revision Manager.
3. Once **Device Checks** start, press `Ctrl+C` in Terminal.

## Advanced: manual CLI assembly

If you prefer building and assembling `revision.bin` or `loader.bin` from the command line without the desktop installer, see [Firmware/README.md](../Firmware/README.md) and [source/README.md](../source/README.md).
