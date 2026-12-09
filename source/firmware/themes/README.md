# Themes

First-party themes for RevisionOS, and the compiler that builds a theme folder into one `/Revision/Themes/<id>.rvt` file read by the Appearance extension. A theme sets colors, accents, and rendering options and replaces or derives Apple's bitmaps; authoring needs Python and nothing from the iPod, never the firmware.

| Directory | Theme | What it looks like | Appearances |
|---|---|---|---|
| `themes/classic` | Classic | Classic's dark look: the stock art relit, recolored, and inverted on the iPod. Shipped inside the Appearance extension, not installed as a file | dark |
| `themes/flat` | Flat | Flat light and dark appearances with flat selection bars, flat Now Playing bars, and flat icons | light, dark |

## Build

```sh
python3 -m rvt compile themes/classic --allow-reserved   # into dist/classic/classic.rvt
python3 -m rvt compile themes/flat                       # into dist/flat/flat.rvt
python3 -m rvt inspect dist/flat/flat.rvt
```

`<id>.rvt` goes into `/Revision/Themes/<id>.rvt`. Classic's generated recolor rule files come from `themes/classic/recolor.py --firmware osos.bin`, which reads the stock colors out of a decrypted 2.0.5 firmware; `--check` confirms the committed files match the script's table. The other commands, tests, and the layout of the compiler are in [The compiler](docs/toolchain.md).

## Documentation

| Page | Contents |
|---|---|
| [docs/](docs/README.md) | Authoring, the compiler, the file format, the catalogs, the bitmaps |
| [STYLE.md](STYLE.md) | Principles and rules for every file |

## License

GPL-3.0-only. See COPYING and NOTICE.
