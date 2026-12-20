# Building

`./build.sh` uses `psp-cmake` if it is in the `PATH`, else it creates a Docker image with the toolchain
(`tools/toolchain/Dockerfile`) and builds in there. No ROM is needed to build.

Options are passed on to CMake:

```sh
./build.sh -DMINISH_ICON=/path/ICON0.PNG -DMINISH_BACKGROUND=/path/PIC1.PNG   # own menu art, 144x80 and 480x272
JOBS=8 ./build.sh                                                            # parallel jobs, default 4
./build.sh --test                                                            # see TESTING.md
```

With Docker, paths must be inside this folder and start with `/src/`.
