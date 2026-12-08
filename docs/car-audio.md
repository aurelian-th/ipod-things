# Car Audio (`iap2.rvx`)

Car Audio adds native wired USB iAP2 car integration alongside a Settings toggle so you can switch between older iAP1 accessories and modern iAP2 head units on the fly.

## Compatibility

The extension implements standard wired USB iAP2 media playback, 44.1 kHz UAC1 digital audio, Now Playing metadata, embedded JPEG album artwork (up to 512 KiB), library/playlist browsing, and HID transport controls.

Because it follows standard Apple iAP2 over USB, it should work with most cars and head units that support wired iPhone or iPod USB media playback. CarPlay screen projection is a separate protocol and is not part of this extension.

- Tested and working on MIB3, UConnect 4, and 2023 Honda CR-V Hybrid head units. See [CarModeCompatibility.md](../CarModeCompatibility.md) for the full list of verified vehicles and systems currently in testing.
- If your car fails to connect, refuses digital audio, or shows a USB accessory error, enable **Settings > Audio & Playback > Car Audio > Diagnostics**, plug into the car for 15 to 20 seconds, and open an issue with `/Revision/Data/Extensions/iap2/diag.txt` attached.

## How to use

1. Copy `Extensions/iap2.rvx` into `/Revision/Extensions/` on your iPod.
2. Disconnect safely and open **Settings > Utilities > Extensions > Car Audio**, then turn **Enabled** to **On**.
3. Open **Settings > Audio & Playback > Car Audio** (below Sound Check) to configure the mode:

| Option | Behavior |
|---|---|
| Protocol (`iAP2` / `iAP1`) | Choose **iAP2** for modern car stereos with USB digital audio and artwork, or **iAP1** for older 30-pin stereos, docks, and analog accessories |
| Status | Shows the active link state (`Ready (iAP2)`, `Classic (iAP1)`, `Connecting...`, `Connected (44k)`, or `Replug USB` after switching mid-connection) |
| About Modes | On-device summary explaining when to pick iAP1 or iAP2 |

Keep `iap-auth-bypass.rvx` turned off while using Car Audio in iAP2 mode, since Car Audio handles iAP2 session authentication itself.

