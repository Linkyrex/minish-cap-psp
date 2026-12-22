# Changelog

## 0.13 - 2026-12-22
- Fixed: holding the music note to mute the PSP also opened the settings menu, or closed it. Only a short press does now

## 0.12 - 2026-12-22
- Changed: Save in the game's menu and every autosave now write the same place: where the player stands. In a dungeon,
  and in a house or cave where something was moved or opened, it is the entrance of the current room. The game's own
  Save used to go back to the way into the last area with a name
- Fixed: an autosave made while the game's menu was open, or before the player had stood still in a new room, still
  started at the old place in 0.11

## 0.11 - 2026-12-22
- Fixed: an autosave made in a house, a cave or a room deep in a dungeon started somewhere else, at the last place the
  game itself had noted. It now starts at the entrance of the room the player was in. In the Deepwood Shrine, the Cave
  of Flames, Dark Hyrule Castle, on beanstalks and in some boss fights it still starts at the game's own place

## 0.10 - 2026-12-21
- Added: the settings menu says "Game saved" when it saved the file as it opened; an autosave during play shows
  "Saved" at the bottom of the screen for two seconds

## 0.09 - 2026-12-21
- Added: autosave in the settings menu: off, every minute, every 5 minutes (default) or every 10 minutes. With it on,
  the current file is also saved when the menu opens and when the game is quit with HOME. It writes the same save as
  the game's own Save, during normal play only

## 0.08 - 2026-12-21
- Changed: xBRZ no longer copies the picture: pictures and results stay where they are while the screen scrolls, and
  only blocks that changed or came into view are filtered (taken over from the Pokémon Mystery Dungeon port)
- Changed: the build on GitHub releases each version from its tag; its download has the whole `MINISH_CAP` folder

## 0.07 - 2026-12-21
- Fixed: closing the settings menu with the music note opened it again when the button was let go

## 0.06 - 2026-12-20
- First public version
- Changed: the engine's constant tables come from the player's ROM; none of its data is in the program any more
- Added: the log of the previous start is kept as `minish_old.log`
- Changed: new defaults (xBRZ, light scanlines, tuned colours); colour correction is a simple on/off, and 100 in the
  menu means the recommended value

## 0.05 - 2026-12-20
- Added: xBRZ filter, smooths the edges of the pixel art; only blocks that changed are calculated
- Added: motion test in the menu, shows whether a moving picture is disturbed by the display or by the game's steps

## 0.04 - 2026-12-20
- Changed: the sharp filter scales exactly, so details keep their size and brightness when they move
- Added: motion blend, mixes in the previous picture

## 0.03 - 2026-12-20
- Added: settings menu on the music-note button (or L + R + Select): colour correction, saturation, contrast,
  brightness, screen size, filter, scanlines or LCD grid, volume, fast-forward, speed display
- Fixed: crash in the third room of Vaati's Arms (final battle) and in an unused room: their room functions were
  missing from the table. A missing entry no longer crashes

## 0.02 - 2026-12-20
- Fixed: the PSP froze on the title screen, and would have in dialogues (floating-point traps)
- Fixed: display lists are sent after the CPU cache is written back
- Added: test build that visits every room

## 0.01 - 2026-12-20
- First PSP version: graphics-chip renderer, sound, input, settings, save import
