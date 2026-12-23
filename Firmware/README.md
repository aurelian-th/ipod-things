# Firmware

Non-distributive patch recipes and data for **RevisionOS** (Apple RetailOS 2.0.5, core API 1.81).

Apple copyrighted firmware bytes are never distributed in this repository. You assemble the bootable firmware locally on your computer from your own copy of `iPod_38.2.0.5.ipsw`.

> **Why you need this RevisionOS `revision.bin` build:** RevisionOS adds custom hook sites in the core firmware (for features including Car Audio iAP2, synced Lyrics, FLAC Playback (`flac.rvx`), Codec Library (`codec.rvx`, Opus, Ogg Vorbis, WavPack, Hi-Res WAV/AIFF), Folder Sync (`foldersync.rvx`), Listening Stats (`listening-stats.rvx`), Playback Queue, `hold-standby-clock.rvx`, and `silent-remote-volume.rvx`), along with categorized Settings, 60 Hz dynamic UI frame pacing, and cover artwork caching. `.rvx` modules bind to hook sites compiled into `revision.bin`, so upstream RevolaOS or RepriseOS binaries lack those sites. Assemble and install this build instead of upstream RevolaOS or RepriseOS binaries.

## Files in this folder

| File | Purpose |
|---|---|
| `firmware.json` | Non-distributive RevisionOS core patch recipe |
| `firmware.data` | Compiled RevisionOS core payload and patch bytes |
| `companion.json` | Non-distributive companion loader patch recipe |
| `companion.data` | Compiled companion loader bytes |
| `SHA256SUMS.txt` | SHA-256 verification checksums for all four files |

Verify checksums before assembling:

```sh
sha256sum -c SHA256SUMS.txt
```

## Assembling the firmware locally

1. Use [Revision Manager](https://github.com/aurelian-th/ipod-things/releases) (recommended), or build the `reprise` CLI from `source/host/` (`cargo build --release -p reprise-cli`, see [source/README.md](../source/README.md)).
2. Unpack your own copy of Apple's `iPod_38.2.0.5.ipsw` into an `inputs/` directory (`osos.bin`, `apple_loader.bin`, and EFI modules).
3. Assemble the RevisionOS core firmware (`revision.bin`) and, if installing fresh or updating the companion, your device-personalized `loader.bin` using your NOR dump:

```sh
reprise bundle apply-recipe \
  --recipe firmware.json \
  --data firmware.data \
  --inputs /path/to/inputs \
  --out revision.bin

reprise bundle apply-recipe \
  --recipe companion.json \
  --data companion.data \
  --inputs /path/to/inputs \
  --nor /path/to/nor.bin \
  --out loader.bin
```

Note on disk paths: RevisionOS uses `/Revision/Firmware/revision.bin` and `/Revision/Firmware/loader.bin`. The dual-path bootloader checks `/Revision/Firmware/` first and falls back to `/Revola/Firmware/` when migrating older installs.

For fresh installation, upgrading from RevolaOS, or switching from RepriseOS without modifying NOR flash, see [the installation guide](../docs/install.md).

