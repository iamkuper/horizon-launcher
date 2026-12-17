#!/bin/sh
set -eu
cd "$(dirname "$0")"
SDL="$PWD/../prototype/third_party/sdl2"
mkdir -p build
clang++ -std=c++17 -O2 ${HORIZON_TEST_VERSION:+"-DHORIZON_VERSION=\"$HORIZON_TEST_VERSION\""} -I"$SDL/include/SDL2" src/main.cpp -o build/vita_launcher $("$SDL/bin/sdl2-config" --static-libs) -framework OpenGL -lz
