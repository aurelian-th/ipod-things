# Revision Manager

Desktop manager, installer, and music sync app for RevisionOS on the iPod Classic 7th Generation (`MC297LL/A`, RetailOS 2.0.5).

## Features

- **Install or update RevisionOS:** Guides users through Apple 2.0.5 IPSW verification, custom `revision.bin` and `loader.bin` assembly, NOR backup, extension/homebrew selection, and DFU installation.
- **Music sync:** Drag and drop or browse `.flac`, `.m4a`, `.mp3`, `.wav`, and `.aiff` files or folders to copy audio onto `/iPod_Control/Music/F00..F49`, generate Classic RGB565 cover thumbnails (`ArtworkDB`), update `iTunesDB` with sorted browse tables, and sign `hash58` without iTunes.
- **Migrate from RepriseOS or RevolaOS:** Automatically detects existing RepriseOS (`/osos-cfw.bin`, `/iPod_Control/Games_RO/`), `/Revola/`, or legacy root RevolaOS (`/revola.bin`, `/loader.bin`) layouts, moves files into `/Revision/`, copies games into `/Revision/Games/`, installs/updates extensions (including `homebrew.rvx`), and imports existing selections into the DFU installer.
- **Extension and homebrew selection:** Filter extensions by category (`Audio`, `Customization`, `Media`, `Utility`, `Connectivity`, `Developer`), choose presets (`Recommended`, `Minimal`, `Select all`), import from a connected iPod, and bundle games (`Doodle Jump`, `2048`) and apps (`Dice`) with automatic `homebrew.rvx` inclusion.
- **Store and updates:** Fetches `catalog.json` from `aurelian-th/ipod-things`, highlights what is new and version bumps on a connected Disk Mode iPod, and installs, updates, or removes extensions, games, apps, and `revision.bin` in place.
- **Uninstall or restore:** Removes RevisionOS files from a Disk Mode iPod while optionally keeping `/Revision/Data/`, lists saved NOR backups, and explains how to restore RetailOS.

RevisionOS uses native `/Revision/` paths (`/Revision/Firmware/revision.bin`, `/Revision/Extensions/`, `/Revision/Games/`, `/Revision/Apps/`, `/Revision/Themes/`) with a dual-path bootloader that falls back to `/Revola/` when migrating older installs.

## Click Wheel games

Open **Games** to browse installed titles or preview files on your computer. On the **Apple games** tab, drop local `.ipg` or `.zip` files, or choose a folder. For [Olsro's collection](https://github.com/Olsro/ipodclickwheelgamespreservationproject#how-to-use), extract the `.7z` first and choose `All iPods`. A single game folder or `iPod_Control/Games_RO` also works.

Connect the Classic in Disk Mode, select titles and choose **Review & install**. The importer checks the game ID against the 49 Classic packages in [iOpenPod's catalog](https://github.com/TheRealSavi/iOpenPod/blob/main/docs/ipod-games.md#authorization-preparation). It checks the Classic executable, declared file sizes, paths and available space. A package needs a nonempty `Manifest.plist.p7b`. The iPod verifies that signature. Existing games and conflicting copies stay untouched.

The manager stages each game outside `Games_RO`, reads the files back to verify the copy, then moves the complete folder to `iPod_Control/Games_RO/<GUID>`. If a transfer stops, reconnect the iPod, refresh and retry the missing games. A sudden disconnect can leave a hidden staging folder under `iPod_Control`. The next scan reports it and leaves its contents alone.

Apple games need authorization to launch. The manager checks for a nonempty `iPod_Control/iTunes/IC-Info.sidb` file. Its presence cannot confirm that a specific game will run. The importer leaves authorizations, saved games, statistics, homebrew and `iTunesDB` intact. No Apple game binaries or authorization files are included. Commercial game launch and saving still need testing on a physical Classic 7G.

The gallery uses `iTunesArtwork` as the cover. It reads up to six images named `Screenshot*.png`, `Screenshot*.jpg` or `Screenshot*.jpeg` from the game folder or its `Screenshots` subfolder. The previews for Cubis 2, Mini Golf, The Sims Bowling and Texas Hold'em come from [iPodClickWheelRecomps](https://github.com/DogParty/iPodClickWheelRecomps/tree/main/docs/screenshots). **Homebrew** shows RevisionOS captures and opens the Games section of the Store for installation.

## Project structure

- `crates/revisionos-core/`: Pure-Rust library for GitHub catalog fetching, `.rvx` (`RVMF` v3) parsing, `Manifest.plist` parsing, firmware recipe assembly, Disk Mode iPod scanning, and atomic sync/uninstall.
- `src-tauri/`: Tauri 2 desktop backend linking `revisionos-core` with `reprise-bundle` and `reprise-device` for DFU USB checks, IPSW decryption, NOR backups, and uploads.
- `src/`: React + TypeScript + Tailwind CSS UI and dev preview harness.
- `tests/`: Node test suite covering frontend store logic, installation state, firmware validation, and scenarios.

## Development and tests

Run the Rust domain crate tests natively on any OS:

```bash
cd crates/revisionos-core && cargo test
```

Run the frontend typecheck, Node tests, and production bundle build:

```bash
npm install
npm run check
```

To preview the UI and Store flows in a browser with simulated iPod state:

```bash
npm run dev
```

Building the full Tauri desktop binary (`npm run tauri build`) on Linux requires system WebKitGTK and GTK development packages (`libwebkit2gtk-4.1-dev`, `libgtk-3-dev`, `libayatana-appindicator3-dev`, `librsvg2-dev`, `libusb-1.0-0-dev`).
