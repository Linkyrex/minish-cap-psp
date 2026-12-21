# Contributing

- Bug reports: PSP model, firmware, ROM region, steps, `minish.log` (`log=1` in `settings.ini`).
- Never attach or commit ROMs, saves with personal names, or graphics and music taken from the game.
- PSP-only changes belong in `psp/`. Changes in `src/` go behind `TMC_PSP` unless they fix something for every platform.
- Before a pull request: `./build.sh` and `./build.sh --test` must pass; for renderer changes also run the picture
  comparison in [docs/TESTING.md](docs/TESTING.md).
- Releases: raise `VERSION`, add its section to `CHANGELOG.md`, push a tag `v<VERSION>`: the workflow builds and releases
  the zip.
