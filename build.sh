#!/bin/bash
# Builds build/pbp/EBOOT.PBP. Uses an installed PSP toolchain ($PSPDEV), else Docker.
#   ./build.sh            release build
#   ./build.sh --test     test build in build-test/ (button scripts, room tour)
set -e
cd "$(dirname "$0")"
DIR=build; ARGS=()
[ "$1" = "--test" ] && { DIR=build-test; ARGS=(-DMINISH_TEST=ON); shift; }
ARGS+=("$@")
if command -v psp-cmake >/dev/null; then
    psp-cmake -S . -B $DIR -DCMAKE_BUILD_TYPE=None "${ARGS[@]}"
    cmake --build $DIR -j"${JOBS:-4}"
    echo "Done: $DIR/pbp/EBOOT.PBP"
elif command -v docker >/dev/null; then
    docker build -q -t minish-cap-psp-toolchain tools/toolchain >/dev/null
    exec docker run --rm -u "$(id -u):$(id -g)" -e JOBS -v "$PWD:/src" -w /src minish-cap-psp-toolchain \
        ./build.sh $([ $DIR = build-test ] && echo --test) "${@}"
else
    echo "Needs the PSP toolchain (https://pspdev.github.io) or Docker." >&2; exit 1
fi
