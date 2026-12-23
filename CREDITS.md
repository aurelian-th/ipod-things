# Credits

RevisionOS is distributed under GPL-3.0-only. See [COPYING](COPYING) and [NOTICE](NOTICE) for full license terms and corresponding source details.

## Upstream projects and libraries

- **[RevolaOS](https://github.com/RevolaOS):** Core firmware, hook framework, extension loader, SDK, theme engine, `eapp-sdk`, QEMU emulator updates, and first-party extensions (GPL-3.0-only).
- **[RepriseOS](https://github.com/lgreitis/osos-lab)** and **[RepriseOS Installer](https://github.com/lgreitis/repriseos-installer):** 2.0.5 boot chain, reverse engineering, installer architecture, original game SDK, and Classic dark palette/artwork (GPL-3.0-only).
- **[PodBox](https://github.com/anthonyfletcher/podbox):** iAP2 packet framing and HID reassembly reference used in Car Audio (GPL-2.0-or-later; adapted implementation is GPL-3.0-only).
- **[Rockbox](https://github.com/Rockbox/rockbox):** Bootloader, dual-boot installer, hardware drivers, USB helper, `libffmpegFLAC`, `libopus`, `libtremor`, `libwavpack`, Crossfeed, Channels, Compressor, 2048, and Dice (GPL-2.0-or-later / BSD / LGPL).
- **[FFmpeg](https://ffmpeg.org/):** Upstream FLAC decoder (`libffmpegFLAC`) and MDCT foundations.
- **[Xiph.Org Foundation](https://xiph.org/):** Upstream Opus and Ogg Vorbis (`libopus`, `libtremor`) decoders (BSD).
- **[WavPack](https://www.wavpack.com/):** Upstream WavPack (`libwavpack`) decoder by David Bryant (BSD-3-Clause).
- **[ChaN TJpgDec](http://elm-chan.org/fsw/tjpgd/00index.html):** JPEG cover decoding in Folder Sync.
- **[x17](https://github.com/manz/x17):** SM1 MeCCA assembler and instruction reference used by the Codec library (MIT).
- **[IpodOS-Research](https://github.com/BlackAndBlue95/IpodOS-Research):** Native FLAC playback integration reference (`rbflac`, `rbfir` decimator, and noise-shaped dithering) and Folder Sync reference.
- **[wInd3x](https://github.com/freemyipod/wInd3x):** BootROM DFU exploit and tooling (GPL-2.0-or-later).
- **[giek2000](https://github.com/giek2000/ipod-classic-firmware-research):** iPod Classic firmware research.
- **[Cupertino Icons](https://github.com/flutter/packages):** Settings and Appearance menu glyphs (MIT; see `LICENSE.cupertino-icons`).
- **[Khronos OpenGL ES 1.1 and EGL headers](https://github.com/KhronosGroup/OpenGL-Registry):** Bundled inside `.eapp` binaries (MIT / Apache-2.0).

## Notice

Apple copyrighted firmware bytes are never distributed in this repository. Complete corresponding source code is included under [`source/`](source/).
