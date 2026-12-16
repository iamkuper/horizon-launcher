#!/bin/sh
set -eu
cd "$(dirname "$0")"
export VITASDK="$PWD/../prototype/third_party/vita/vitasdk"
export PATH="$VITASDK/bin:$PATH"
mkdir -p build_suspend_probe
SDL_CONFIG="$PWD/build_gxm/sdl-install/bin/sdl2-config"
arm-vita-eabi-gcc -O2 -mfloat-abi=hard -I"$PWD/build_gxm/sdl-install/include/SDL2" \
    -Wl,-q,-z,max-page-size=0x10000 tests/suspend_probe.c -o build_suspend_probe/probe.elf \
    $("$SDL_CONFIG" --static-libs)
vita-elf-create build_suspend_probe/probe.elf build_suspend_probe/probe.velf
vita-make-fself build_suspend_probe/probe.velf build_suspend_probe/eboot.bin
vita-mksfoex -s TITLE_ID=HZSLP0001 -s APP_VER=00.01 "Horizon Sleep Test" build_suspend_probe/param.sfo
vita-pack-vpk -s build_suspend_probe/param.sfo -b build_suspend_probe/eboot.bin \
    -a assets/icon0.png=sce_sys/icon0.png \
    -a assets/livearea/bg0.png=sce_sys/livearea/contents/bg0.png \
    -a assets/livearea/startup.png=sce_sys/livearea/contents/startup.png \
    -a assets/livearea/template.xml=sce_sys/livearea/contents/template.xml \
    build_suspend_probe/Horizon-Sleep-Test.vpk
