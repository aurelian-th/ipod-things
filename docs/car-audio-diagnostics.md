# Car Audio diagnostics and troubleshooting guide

Use this guide when testing a new vehicle or reporting a Car Audio (`iap2.rvx`) connection issue. Following these steps produces a clean `diag.txt` capture that shows the exact USB enumeration and iAP2 link handshake between your car and the iPod.

## Before you test

1. Make sure you are running the latest `iap2.rvx` (`v1.3.1` or newer) and RevisionOS core (`API 1.77` or newer).
2. Open **Settings > Utilities > Extensions** and verify:
   - **Car Audio** is **On**.
   - **iAP Auth Bypass** (`iap-auth-bypass.rvx`) is **Off** (Car Audio handles iAP2 session authentication itself).
3. Use a known data-capable 30-pin cable plugged directly into the car's **USB media port** (the port labeled for CarPlay, smartphone, or USB audio, not a charge-only port).

## Step 1: enable diagnostics logging

1. On the iPod, open **Settings > Audio & Playback > Car Audio**.
2. Set **Protocol** to **iAP2**.
3. Set **USB Identity** to **iPod** (the default).
4. Set **Diagnostics** to **On**.

## Step 2: test in order

Always unplug the USB cable from the car before changing **Protocol** or **USB Identity**, then reconnect.

### Test A: default `USB Identity: iPod`

1. Plug the iPod into the car's USB media port.
2. Wait **15 to 20 seconds** (or start playback if the car connects).
3. Check **Settings > Audio & Playback > Car Audio > Status** and **View Diagnostics** on the iPod screen.
4. If the car connects and plays digital audio, you are done. You can still share `diag.txt` so we can add your vehicle to [CarModeCompatibility.md](../CarModeCompatibility.md).

### Test B: `USB Identity: iPhone` (if Test A fails or stays on iAP1)

Use this if the head unit reports a USB accessory error, ignores the iPod, or falls back to iAP1 (common on Mercedes-Benz NTG5, Ford Sync 4, and some newer Toyota/Suzuki head units).

1. Unplug the iPod from the car.
2. Open **Settings > Audio & Playback > Car Audio > USB Identity** and choose **iPhone**.
3. Plug back into the car and wait **15 to 20 seconds**.

### Test C: `USB Identity: Car Only` (if Test B still refuses USB audio)

Some head units (such as Ford Sync 4 and Suzuki Jimny) refuse to switch past USB Configuration 1 (Mass Storage) and never activate Configuration 2 (Audio + HID). **Car Only** exposes Audio + HID directly on Configuration 1 with no USB disk interface.

1. Unplug the iPod from the car.
2. Open **Settings > Audio & Playback > Car Audio > USB Identity** and choose **Car Only**.
3. Plug back into the car and wait **15 to 20 seconds**.

## Step 3: copy `diag.txt` cleanly

> **Important before plugging into a computer:**
>
> - If you used **USB Identity: Car Only**, switch **USB Identity** back to **iPod** on the iPod screen first. In **Car Only** mode, the USB disk is hidden so a computer will not mount the iPod.
> - **Do not switch Protocol to iAP1** before copying `diag.txt`. Switching protocol overwrites the reported mode line in the diagnostic summary.

1. Unplug the iPod from the car.
2. If **USB Identity** is set to **Car Only**, change it back to **iPod** on the iPod screen.
3. Connect the iPod to your computer in Disk Mode.
4. Copy `/Revision/Data/Extensions/iap2/diag.txt`.

## Step 4: open an issue

Open a **Car Audio compatibility / diagnostics** issue in this repository and include:

- **Vehicle make, model, and year** (for example, `2023 Toyota GR86` or `2023 Ford F-150`)
- **Infotainment system / head unit** (for example, `Ford Sync 4`, `Mercedes-Benz NTG5`, `VW MIB3`)
- **Car Audio (`iap2.rvx`) version** (shown on line 1 of `diag.txt`)
- **Cable and port used** (for example, `USB-C to 30-pin in front CarPlay port`)
- **Modes tested** (`iPod`, `iPhone`, `Car Only`) and what the car screen displayed for each
- **`diag.txt` attached** (attach one file per mode if you tested multiple `USB Identity` settings, named e.g. `diag-ipod.txt` and `diag-iphone.txt`)

## Quick reference: what `diag.txt` shows

| Line | Meaning |
| :--- | :--- |
| `Mode` / `Id` | Active protocol (`iAP2`/`iAP1`) and USB identity (`0` = iPod, `1` = iPhone, `2` = Car Only) |
| `USB Setup: Cfg=[...]` | USB configurations selected by the car (`1` = Mass Storage, `2` = Audio + HID; in `Car Only`, `1` is Audio + HID) |
| `GetDesc: Dev/Cfg/Bos/Str` | USB descriptor requests made by the car (`Bos` indicates USB 2.10 BOS probing) |
| `RX Reports` / `Probe` / `Pkt` / `Mal` | iAP2 probes, link packets, and any rejected packets |
| `TX Ep: Sub/Ok/Err` | Outbound HID IN interrupt reports submitted to the car |
| `LastMal` | Raw hex of the last rejected link packet, used to fix head-unit handshake quirks |
