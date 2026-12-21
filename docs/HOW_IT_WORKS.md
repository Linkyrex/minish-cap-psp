# How the port works

| Folder | Content |
|---|---|
| `src/engine` | decompiled game code |
| `src/port` | native port layer: ROM access, saves, sound engine glue, software renderer |
| `src/third_party` | agbplay sound synthesis |
| `psp/source` | the PSP part: start-up, timing, input, renderer, sound output, settings |
| `psp/compat` | interface of the 3DS port that the shared code calls |
| `psp/test` | code of the test build only |

## Memory addresses

The engine tells GBA addresses from native pointers by their value. A GBA cartridge lies at
`0x08000000-0x08FFFFFF`, and PSP programs normally start at `0x08804000`, so the two would be confused. The
program is therefore linked at `0x09000000`, with heap and stacks above it. The 8 MB below may only hold data that
no engine pointer refers to; the renderer keeps its vertices there.

## Picture (`ppu_ge_psp.c`)

GBA 4-bit tiles fit the graphics engine's 4-bit textures with 16-colour palettes: converting a tile only rearranges
its rows. Backgrounds and objects are drawn back to front, 240x160, then scaled to 480x272. The frame buffer's alpha
byte is used as stencil: "2nd blend target", "object window" and a scratch bit, which is what GBA blending and
windows need. Effects that change registers per line split the picture into bands.

A few rare effects fall back to the software renderer (`src/port/ppu`), which also serves as the reference in tests.
The fallback is too slow for full speed; `minish.log` names the reason when it is used.

## Scaling (`ppu_psp.c`, `xbrz_psp.c`)

*Sharp* averages exactly the area each screen row covers, so moving details keep their size. *xBRZ* runs on the CPU: the
picture goes to main memory, is filtered to twice its size and scaled down by the graphics engine. Most of a picture
is the last one, shifted by the scrolling. So pictures and results lie in buffers that wrap around, at the place
background 1 has in the world: scrolling moves the window over them, not the pixels, and only 8x8 blocks that changed
or came into view are filtered. A time limit keeps the speed when everything changes; blocks past it show plain pixels
for a picture or two.

## Tables from the ROM (`src/port/rom_tables*`)

The engine expects about 1.2 MB of constant tables of the US ROM. They are not in this repository. At the start they are
copied from the player's ROM; for the European one, copy instructions, a map of moved addresses and the remaining
differences turn its data into the same bytes, checked with a CRC. `tools/scripts/make_rom_tables.py` made them.

## Timing

One game tick per display refresh (59.94 Hz; the GBA runs at 59.73). If a tick is late, up to two pictures in a row
are skipped so the game itself keeps its speed.

## What a real PSP does not forgive

- Threads start with floating-point traps on. A single `0.0f / 0.0f` ends the program, so every thread must call
  `Psp_InitThreadFloat()` first.
- Unaligned 16- and 32-bit accesses end the program.
- The graphics engine does not see the CPU cache. Lists are recorded with `GU_SEND` and sent after
  `sceKernelDcacheWritebackAll()`.

Emulators usually hide all three. See [TESTING.md](TESTING.md).
