# Games

Prebuilt `.eapp` games ready to install onto an iPod Classic running RevisionOS, RevolaOS, or RepriseOS with FAT32 storage.

## Available games

| Folder | Title | Author | Notes |
|---|---|---|---|
| `doodlejump/` | Doodle Jump | 0xAu | Full-screen 320x240 port with sound effects, saved settings, and Classic / Full high scores |
| `pvz/` | Plants vs. Zombies | 0xAu | 50-level Adventure mode (Day, Night, Pool, Fog, Roof), Suburban Almanac, background music, and sound settings |
| `angrybirds/` | Angry Birds (Beta) | 0xAu | Beta: all 10 classic episodes (431 levels), 8 bird types, music and 24 SFX, and Click Wheel slingshot controls. Some levels may still have physics or balance quirks since not all 431 levels have been played through |
| `2048/` | 2048 | Rockbox / RevolaOS | 4x4 sliding tile puzzle with touch-quadrant controls, one-move undo, and saved board state |

## Installation

### Revision Manager (recommended)

1. Connect your iPod to your computer and open **Revision Manager**.
2. Open the **Extensions** tab and make sure **Homebrew** (`homebrew.rvx`) is installed and enabled.
3. Open the **Games** tab and click **Install** on the game you want.
4. Safely eject the iPod, then launch the game from **Extras > Games**.

### Manual install

1. Connect the iPod to your computer and open its storage root.
2. Copy the game folder (`doodlejump/`, `pvz/`, `angrybirds/`, or `2048/`) into the games directory for your firmware:
   - **RevisionOS:** `/Revision/Games/<game>/`
   - **RevolaOS:** `/Revola/Games/<game>/`
   - **RepriseOS:** `/iPod_Control/Games_RO/<game>/`
3. Safely eject and unplug the iPod.
4. On RevisionOS, make sure `homebrew.rvx` (`v0.2.0` or newer) is enabled under **Settings > Utilities > Extensions**.
5. Open **Extras > Games** and select the game.

Copy the game folder directly so `*.eapp`, `Manifest.plist`, and the asset files sit inside `<game>/` rather than nested inside an extra folder. To update a game, replace its folder with the new copy (or update through Revision Manager).

## Controls

### Doodle Jump

- **Menus:** Click Wheel or **Previous / Next** to move, **Center** to select, **Menu** to go back.
- **In game:** **Previous** moves left, **Next** moves right, **Center** shoots, **Menu** or **Play/Pause** pauses.

### Plants vs. Zombies

- **Menus and modals:** Click Wheel or **Previous / Next** to move, **Center** to select, **Menu** to go back. In **Sounds**, **Previous / Next** (or **Center** + Wheel) adjusts volume sliders.
- **On the lawn:** Click Wheel moves across tiles, **Previous / Next** moves up or down a lane, **Center** plants an armed seed, digs with the Shovel, collects nearby sun, or opens the Seed Bar, **Play/Pause** collects all visible sun orbs, and **Menu** cancels an armed tool or opens Pause.
- **In the Seed Bar:** Click Wheel or **Previous / Next** picks a seed packet or Shovel, **Center** arms it and returns to the lawn, and **Menu** returns to the lawn.

### Angry Birds (Beta)

> **Beta notice:** Angry Birds includes all 10 classic episodes (431 levels). Because of the large number of levels, not every single level has been played through yet, so some levels may have minor physics, scoring, or layout quirks. Bug reports with the episode and level number are welcome.

- **Menus:** Click Wheel or **Previous / Next** to move, **Center** to select, **Menu** to go back. Adjust **WHEEL SENS.** in Settings to tune slingshot aiming speed.
- **In game:** Click Wheel aims the slingshot, **Previous / Next** adjusts launch power or pans the camera, **Center** launches the bird and triggers mid-air bird abilities, **Play/Pause** pans between slingshot and pigs, and **Menu** opens Pause.

### 2048

- **Move tiles:** Touch the top, right, bottom, or left edge of the Click Wheel without clicking.
- **Undo:** Press **Center** to take back the last move.
- **Pause:** Press **Menu** to resume, start a new game, view high scores, or quit.

## Credits

- **Lima Sky** and **Mr. Goodliving Ltd.**: Original creators of Doodle Jump. The Doodle Jump port included here is an unofficial hobby project and is not affiliated with or endorsed by Lima Sky.
- **PopCap Games** and **EA Mobile**: Original creators of Plants vs. Zombies. This port is an unofficial hobby project and is not affiliated with or endorsed by PopCap Games or Electronic Arts.
- **Rovio Entertainment**: Original creators of Angry Birds. This port is an unofficial hobby project and is not affiliated with or endorsed by Rovio Entertainment.
- **Franklin Wei** and **Linus Nielsen Feltzing** ([Rockbox](https://github.com/Rockbox/rockbox)): Original 2048 plugin, tile artwork, and high score table (`GPL-2.0-or-later`).
- **RevolaOS** ([`eapp-sdk`](https://github.com/RevolaOS/eapp-sdk), [`homebrew`](https://github.com/RevolaOS/homebrew)) and **RepriseOS** ([`osos-lab`](https://github.com/lgreitis/osos-lab)): `.eapp` runtime, SDK, toolchain, and signature bypass.
