# Album Artists

Adapted from [RepriseOS](https://github.com/RepriseOS/repriseos).

Adds an Album Artists view to Music after Artists, with an optional toggle in Settings to show the row on the Main Menu as well. Groups tracks by `TPE2` (Album Artist), falls back to `TPE1` (Track Artist) when absent, and sorts using `TSO2` (Sort Album Artist) and `TSOP` (Sort Artist) tags.

During `iTunesDB` import, Album Artist metadata is stored in a compact 256-bucket delta-packed side table referencing OSOS string cache tokens. Opening Album Artists builds an owned `LibraryBrowser` child model and presents a cloned Artists screen with album subtitles, album artwork providers, jump-letter scrubbing, and long-press artist context menu support.

| | |
|---|---|
| Default | On in Music, Off in Main Menu |
| Memory | Extension binary plus compact string-token side table per imported track; owned browser freed when closed |
| Settings | `Album Artists in Music`, `Album Artists in Main Menu` |
| Minimum SDK | 1.74 |
