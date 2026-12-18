#!/bin/sh
set -eu
cd "$(dirname "$0")"
export VITASDK="$PWD/../prototype/third_party/vita/vitasdk"
export PATH="$VITASDK/bin:$PATH"
# 0.9.0 -> 00.90
APP_VER=$(sed -n 's/^#define HORIZON_VERSION "\([0-9]\)\.\([0-9]\)\.\([0-9]\)"$/0\1.\2\3/p' src/modules/common.h)
# Сборка с другой версией для проверки обновления: HORIZON_TEST_VERSION=0.8.5 ./build_vita.sh
if [ -n "${HORIZON_TEST_VERSION:-}" ]; then
    APP_VER=$(printf '%s' "$HORIZON_TEST_VERSION" | sed -n 's/^\([0-9]\)\.\([0-9]\)\.\([0-9]\)$/0\1.\2\3/p')
fi
test -n "$APP_VER"
mkdir -p build_gxm build_vita
# Плагины нужны раньше: из них берется библиотека для кнопки PS.
./build_return_plugin.sh
./build_download_plugin.sh
# SDL2 upstream contains the native Vita GXM renderer. Keep it separate from the SDK SDL.
SDL_REV=98d1f3a45aae568ccd6ed5fec179330f47d4d356
if [ ! -d build_gxm/sdl-src/.git ]; then
    git clone --depth 1 --branch release-2.32.8 https://github.com/libsdl-org/SDL.git build_gxm/sdl-src
fi
test "$(git -C build_gxm/sdl-src rev-parse HEAD)" = "$SDL_REV"
cmake -S build_gxm/sdl-src -B build_gxm/sdl-build \
    -DCMAKE_TOOLCHAIN_FILE="$VITASDK/share/vita.toolchain.cmake" -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX="$PWD/build_gxm/sdl-install" -DSDL_SHARED=OFF -DSDL_STATIC=ON \
    -DSDL_TEST=OFF -DSDL_TESTS=OFF -DVIDEO_VITA_PVR=OFF -DVIDEO_VITA_PIB=OFF
cmake --build build_gxm/sdl-build -j 8
cmake --install build_gxm/sdl-build
# Vita's VPK installer expects an 8-bit indexed PNG for the LiveArea icon.
python3 - <<'PYCHECK'
import struct
from pathlib import Path
p=Path('assets/icon0.png')
b=p.read_bytes()
if len(b)<33 or b[:8]!=b'\x89PNG\r\n\x1a\n' or b[12:16]!=b'IHDR':
    raise SystemExit('Invalid Vita icon PNG')
w,h,depth,kind=struct.unpack('>IIBB',b[16:26])
if (w,h,depth,kind)!=(128,128,8,3):
    raise SystemExit(f'Vita icon must be 128x128 indexed 8-bit PNG, got {(w,h,depth,kind)}')
PYCHECK
arm-vita-eabi-gcc -std=gnu11 -O2 -mfloat-abi=hard -c third_party/libftpvita/ftpvita.c -o build_vita/ftpvita.o
arm-vita-eabi-gcc -std=gnu11 -O2 -mfloat-abi=hard -c src/sha1.c -o build_vita/sha1.o
arm-vita-eabi-g++ -std=c++17 -O2 -mfloat-abi=hard -fno-lto -Wl,-q,-z,max-page-size=0x10000 -Wl,-T,src/vita_sce_room.ld -I"$PWD/build_gxm/sdl-install/include/SDL2" -DHORIZON_GXM ${HORIZON_TEST_VERSION:+"-DHORIZON_VERSION=\"$HORIZON_TEST_VERSION\""} src/main.cpp build_vita/ftpvita.o build_vita/sha1.o -o build_vita/launcher.elf $("$PWD/build_gxm/sdl-install/bin/sdl2-config" --static-libs) -Lbuild_vita/cover-stubs -lHorizonCover_stub_weak -lcurl -lmbedtls -lmbedx509 -lmbedcrypto -lz -lzstd -lpthread -lSceHttp_stub -lSceSsl_stub -lSceNet_stub -lSceNetCtl_stub -lSceRegistryMgr_stub -lSceSysmodule_stub -lSceSqlite_stub -lScePromoterUtil_stub
vita-elf-create build_vita/launcher.elf build_vita/launcher.velf
vita-make-fself build_vita/launcher.velf build_vita/eboot.bin
vita-mksfoex -s TITLE_ID=VLCH00001 -s APP_VER="$APP_VER" "Horizon" build_vita/param.sfo
rm -f build_vita/launcher.vpk
vita-pack-vpk -s build_vita/param.sfo -b build_vita/eboot.bin -a assets/font.png=assets/font.png -a data/cacert.pem=data/cacert.pem -a data/licenses/curl-COPYING.txt=data/licenses/curl-COPYING.txt -a data/licenses/mbedtls-LICENSE.txt=data/licenses/mbedtls-LICENSE.txt -a data/licenses/zlib-LICENSE.txt=data/licenses/zlib-LICENSE.txt -a data/licenses/zstd-LICENSE.txt=data/licenses/zstd-LICENSE.txt -a assets/profile-icon.png=assets/profile-icon.png -a assets/fonts/OpenSans.ttf=assets/fonts/OpenSans.ttf -a third_party/libftpvita/LICENSE=data/libftpvita-LICENSE.txt -a assets/fonts/OpenSans-OFL.txt=assets/fonts/OpenSans-OFL.txt -a assets/horizon-store-icon.png=assets/horizon-store-icon.png -a assets/icon0.png=sce_sys/icon0.png -a assets/livearea/bg0.png=sce_sys/livearea/contents/bg0.png -a assets/livearea/startup.png=sce_sys/livearea/contents/startup.png -a assets/livearea/template.xml=sce_sys/livearea/contents/template.xml -a data/psvitaalive_metadata.tsv=data/psvitaalive_metadata.tsv -a data/PSVitaAlive-NOTICE.txt=data/PSVitaAlive-NOTICE.txt -a data/PSVitaAlive-CATALOG-LICENSE.txt=data/PSVitaAlive-CATALOG-LICENSE.txt -a data/VitaDB-LICENSE.txt=data/VitaDB-LICENSE.txt -a src/VitaDB-Downloader-LICENSE.txt=data/VitaDB-Downloader-LICENSE.txt -a src/VitaDB-Downloader-NOTICE.txt=data/VitaDB-Downloader-NOTICE.txt -a build_vita/horizon-cover.skprx=plugins/horizon-cover.skprx -a build_vita/horizon-return.suprx=plugins/horizon-return.suprx -a build_vita/horizon-download.suprx=plugins/horizon-download.suprx build_vita/launcher.vpk

# Horizon Updater собирается из тех же исходников. Для релиза нужен файл HorizonUpdater.zip.
arm-vita-eabi-g++ -std=c++17 -O2 -mfloat-abi=hard -fno-lto -Wl,-q,-z,max-page-size=0x10000 -Wl,-T,src/vita_sce_room.ld -I"$PWD/build_gxm/sdl-install/include/SDL2" -DHORIZON_GXM -DHORIZON_UPDATER ${HORIZON_TEST_VERSION:+"-DHORIZON_VERSION=\"$HORIZON_TEST_VERSION\""} src/main.cpp build_vita/ftpvita.o build_vita/sha1.o -o build_vita/updater.elf $("$PWD/build_gxm/sdl-install/bin/sdl2-config" --static-libs) -lcurl -lmbedtls -lmbedx509 -lmbedcrypto -lz -lzstd -lpthread -lSceHttp_stub -lSceSsl_stub -lSceNet_stub -lSceNetCtl_stub -lSceRegistryMgr_stub -lSceSysmodule_stub -lSceSqlite_stub -lScePromoterUtil_stub -lSceShellSvc_stub
vita-elf-create build_vita/updater.elf build_vita/updater.velf
vita-make-fself build_vita/updater.velf build_vita/updater.bin
vita-mksfoex -s TITLE_ID=HZNUPDT01 -s APP_VER="$APP_VER" "Horizon Updater" build_vita/updater.sfo
rm -f build_vita/HorizonUpdater.vpk build_vita/HorizonUpdater.zip
vita-pack-vpk -s build_vita/updater.sfo -b build_vita/updater.bin -a assets/font.png=assets/font.png -a assets/icon0.png=assets/icon.png -a data/cacert.pem=data/cacert.pem -a data/licenses/curl-COPYING.txt=data/licenses/curl-COPYING.txt -a data/licenses/mbedtls-LICENSE.txt=data/licenses/mbedtls-LICENSE.txt -a data/licenses/zlib-LICENSE.txt=data/licenses/zlib-LICENSE.txt -a data/licenses/zstd-LICENSE.txt=data/licenses/zstd-LICENSE.txt -a assets/fonts/OpenSans-OFL.txt=assets/fonts/OpenSans-OFL.txt -a assets/icon0.png=sce_sys/icon0.png -a assets/livearea/bg0.png=sce_sys/livearea/contents/bg0.png -a assets/livearea/startup.png=sce_sys/livearea/contents/startup.png -a assets/livearea/template.xml=sce_sys/livearea/contents/template.xml -a build_vita/horizon-cover.skprx=plugins/horizon-cover.skprx -a build_vita/horizon-return.suprx=plugins/horizon-return.suprx -a build_vita/horizon-download.suprx=plugins/horizon-download.suprx build_vita/HorizonUpdater.vpk
cp build_vita/HorizonUpdater.vpk build_vita/HorizonUpdater.zip
