#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="${M5_SDL_BUILD_DIR:-$HOME/build/m5unified-sdl-harness}"
TARGET="${1:-all}"

if [ ! -f "$BUILD_DIR/build.ninja" ]; then
    cmake -S "$ROOT_DIR" -B "$BUILD_DIR" -G Ninja \
        -DCMAKE_BUILD_TYPE="${CMAKE_BUILD_TYPE:-Debug}" \
        -DM5_SDL_SANITIZERS="${M5_SDL_SANITIZERS:-OFF}"
fi

if [ "$TARGET" = "all" ]; then
    cmake --build "$BUILD_DIR" --parallel
else
    cmake --build "$BUILD_DIR" --target "$TARGET" --parallel
fi
