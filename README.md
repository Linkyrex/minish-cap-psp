# The Minish Cap for PSP

*The Legend of Zelda: The Minish Cap*, running natively on the Sony PSP. Not an emulator: the decompiled
game is compiled for the PSP's own processor, and its graphics chip draws the picture.

| | |
|---|---|
| ![Title screen](docs/images/title.png) | ![Mount Crenel](docs/images/crenel.png) |
| ![In the cave](docs/images/cave.png) | ![Settings menu](docs/images/menu.png) |

- **Full screen at 60 pictures per second**, measured on a PSP-3000 with the sharp and raw filters
- **xBRZ filter** for smooth edges, or sharp, smooth and raw pixels
- **Settings menu** on the music-note button: colours, screen size, filters, scanlines, volume, fast-forward
- **Your saves**: takes over saves from mGBA, RetroArch and other emulators, and they work there again
- **Five languages** with the European version: English, French, German, Spanish, Italian

> [!IMPORTANT]
> **You need your own copy of the game.** No ROM is included and none will be provided. Please do not ask for one.

> [!NOTE]
> This is an early version. The title, menus, saving and normal play work on a real PSP, and automated tests visit all
> 578 rooms, but nobody has played it from start to end yet. Keep backups of your save and
> [report](../../issues) what you find.

## Install

You need a **PSP-2000, 3000 or Go** with custom firmware. The PSP-1000 does not have enough memory.

1. Download the zip from [Releases](../../releases) and copy the folder `MINISH_CAP` to `PSP/GAME/` on the memory card.
2. Put your `.gba` file into that folder. Its name does not matter.
3. Optional: put an emulator save next to it with the same name (`game.gba` and `game.sav` or `game.srm`). It is taken
   over on the first start. Save states cannot be used.
4. Start it from *Game → Memory Stick*.

| Version | Code | SHA-1 | |
|---|---|---|---|
| Europe | BZMP | `cff199b36ff173fb6faf152653d1bccf87c26fb7` | tested |
| USA | BZME | `b4bd50e4131b027c334547b4524e2dbbd4227130` | should work, not tested on PSP |

## Controls

| PSP | Game |
|---|---|
| D-pad, analog stick | move |
| Cross / Circle | A / B |
| L / R / Start / Select | the same |
| ♪ (music note, short press), or L + R + Select | settings menu |
| HOME | quit |

## Settings

The game pauses while the menu is open, and the picture behind it shows every change at once.

| Setting | Choices |
|---|---|
| Colour correction | on or off; saturation, contrast and brightness apply when it is on |
| Screen size | full screen, original 3:2 shape, original size |
| Filter | xBRZ, sharp, smooth, raw pixels |
| Motion blend | mixes in the previous picture |
| Overlay | scanlines or LCD grid, with adjustable strength |
| Autosave | off, every minute, every 5 minutes (default), every 10 minutes; the file is also saved when this menu opens (it then says "Game saved") and when you quit with HOME. A loaded file, from an autosave or the game's own Save, starts where you were, in dungeons at the entrance of the room |
| Volume, fast-forward, speed display | |

Square resets a number, Circle closes the menu. `settings.ini` has a few more: language of new saves (follows the PSP by
default), hold-to-advance text, hidden HUD, and a speed log.

The save file is `tmc_eu.sav` (USA: `tmc.sav`), a normal 8 KB EEPROM image.

## Something wrong?

- **The music note does nothing:** `buttons.prx` must be next to `EBOOT.PBP`. L + R + Select always works.
- **Not full speed:** choose another filter; xBRZ needs the most time, *Raw pixels* the least.
- **Anything else:** set `log=1` in `settings.ini`, make it happen again, and attach `minish.log` (after a
  restart: `minish_old.log`) to an [issue](../../issues) with your PSP model and firmware.

## Build it yourself

```sh
./build.sh      # -> build/pbp/EBOOT.PBP and buttons.prx
```

Uses the [PSP toolchain](https://pspdev.github.io) if installed, else Docker. No ROM is needed to build.

[Building](docs/BUILDING.md) · [How it works](docs/HOW_IT_WORKS.md) · [Testing](docs/TESTING.md) ·
[Contributing](CONTRIBUTING.md) · [Changes](CHANGELOG.md)

## Credits and license

This port stands on [zeldaret/tmc](https://github.com/zeldaret/tmc) (the decompilation),
[Project Picori](https://github.com/999sian/tmc) (the native port) and
[zelda-tmc-3ds](https://github.com/EstebanPdN/zelda-tmc-3ds) (the 32-bit console port it is based on). Everyone and
everything else: [CREDITS.md](CREDITS.md).

The port's own code is licensed under the GPL-3.0-or-later, see [LICENSE](LICENSE); components keep their own licenses.

An unofficial fan project, not affiliated with or endorsed by Nintendo or Sony. The Legend of Zelda and The Minish Cap
are trademarks of Nintendo, which owns the game.
