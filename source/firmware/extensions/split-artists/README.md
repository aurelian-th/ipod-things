# Split Artists

Replaces **Music > Artists** with a split view so collaborative tracks appear under every credited artist without duplicating files or changing `iTunesDB`. Coexists cleanly with **Album Artists**.

## Splitting rules

Configurable in **Settings > General > Split Artists**:
- **Split on ;** (default: On)
- **Split on feat.** (default: On; covers `feat.`, `feat`, `ft.`, `ft`, `featuring`, `with`, including parenthesized or bracketed forms such as `(feat. Artist B & Artist C)` and `[ft. Artist B]`)
- **Split on &** (default: On; requires whitespace adjacent to `&` so `R&B` and `AT&T` stay intact)
- **Split on /** (default: On)
- **Split on ,** (default: Off)
- **Split on x** (default: Off; requires whitespace on both sides so `The xx` and `Lil Nas X` stay intact)

## Band exceptions

Built-in exceptions preserve classic names such as `AC/DC`, `Simon & Garfunkel`, `Earth, Wind & Fire`, and `Tyler, The Creator`. You can add custom exceptions (one exact artist name per UTF-8 line, with `#` comments) at:

`/Revision/Data/Extensions/split-artists/exceptions.txt`

| | |
|---|---|
| Default | Split on `;`, `feat.`, `&`, and `/` On; Split on `,` and `x` Off |
| Memory | Extension binary plus compact unique-artist UTF-16 pool; temporary scan tables freed immediately after build |
| Settings | `Split on ;`, `Split on feat.`, `Split on &`, `Split on /`, `Split on ,`, `Split on x` |
| Minimum SDK | 1.74 |
