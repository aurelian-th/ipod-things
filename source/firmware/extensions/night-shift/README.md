# Night Shift

Adapted from RepriseOS [night-shift](https://github.com/RepriseOS/extensions/tree/main/extensions/night-shift).

Adds Night Shift to Settings after Brightness with three modes: Off, On, and Auto. Night Shift warms the screen through the S5L8702 display pipe gamma tables (`DisplayPipe_SetGammaTables`, 256 10-bit entries per channel at `0x38900400`, `0x38900800`, and `0x38900c00`) so the hardware applies the color curve with zero per-frame CPU overhead.

In Auto mode, Night Shift reads the iPod clock and Settings time zone once per minute, calculates solar sunrise and sunset using fixed-point NOAA formulas, and ramps warmth smoothly over the first 60 minutes after sunset and last 60 minutes before sunrise.

When display initialization reloads the identity ramp after sleep, a hook on `DisplayPipe_Init_SetGammaTables_call` re-applies the active gamma tables. Turning Night Shift off or unloading the extension restores the stock identity ramp and frees the gamma table buffer.

| | |
|---|---|
| Default | Off |
| Memory | Extension binary when off; 3 KB heap table while warm (`On` or active `Auto`) |
| Settings | `Mode` (`Auto`, `On`, `Off`) |
| Minimum SDK | 1.74 |
