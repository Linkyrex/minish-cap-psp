# Credits

| Project | What this port takes from it | License |
|---|---|---|
| [zeldaret/tmc](https://github.com/zeldaret/tmc) | the decompilation: the game code in `src/engine` | none stated |
| [Project Picori](https://github.com/999sian/tmc) by 999sian and contributors | the native port layer in `src/port` | GPL-3.0 |
| [zelda-tmc-3ds](https://github.com/EstebanPdN/zelda-tmc-3ds) by Esteban PDN | direct base (v2.2, commit `3ef0209`): 32-bit fixes, ROM-resident data, save safety | GPL-3.0 |
| [tmc-android](https://github.com/samyost1/tmc-android) by samyost1 | source base of the 3DS port | see project |
| [VirtuaPPU](https://github.com/MatheoVignaud/VirtuaPPU) by Mathéo Vignaud | software renderer in `src/port/ppu`, here fallback and reference | GPL-3.0-or-later in this tree |
| [agbplay](https://github.com/ipatix/agbplay) by ipatix and contributors | music and sound synthesis in `src/third_party/agbplay_core` | LGPL-3.0 |
| [The Minish Cap Reborn](https://github.com/Admentus64/The-Minish-Cap-Reborn) by Admentus64 | features the port layer derives from | GPL-3.0 |
| [Minish Cap EU Backport](https://github.com/Prof9/Minish-Cap-EU-Backport) by Prof9 | reference for European gameplay fixes | Unlicense |
| [xBRZ](https://sourceforge.net/projects/xbrz/) by Zenju | the algorithm of the xBRZ filter in `psp/source/xbrz_psp.c` | GPL-3.0 |
| [PSPDEV / PSPSDK](https://github.com/pspdev) | toolchain and system libraries; `psp/psp.ld` is its linker script, adapted | see project |

New in this repository: everything in `psp/` except `psp/compat/`, which holds files of the 3DS port that the
shared code still expects. Changes to the shared code are marked `TMC_PSP`; `src/port/rom_tables*` is new.
