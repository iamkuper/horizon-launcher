#!/bin/sh
# Собирает плагин фоновой загрузки: build_vita/horizon-download.suprx
set -eu
cd "$(dirname "$0")"
export VITASDK="$PWD/../prototype/third_party/vita/vitasdk"
export PATH="$VITASDK/bin:$PATH"
mkdir -p build_vita
python3 plugin/download/roots.py data/cacert.pem build_vita/roots.h
FLAGS="-Os -Wall -Wextra -Wno-implicit-fallthrough -fno-builtin -ffunction-sections -fdata-sections"
arm-vita-eabi-gcc $FLAGS -std=gnu11 -c plugin/download/main.c -o build_vita/download-main.o
# Заглушки намеренно объявлены проще, чем в заголовках.
arm-vita-eabi-gcc $FLAGS -std=gnu11 -w -c plugin/download/libc.c -o build_vita/download-libc.o
arm-vita-eabi-gcc $FLAGS -std=gnu11 -w -c plugin/download/unused.c -o build_vita/download-unused.o
arm-vita-eabi-gcc -nostdlib -Wl,-q -Wl,--gc-sections -Wl,-e,module_start -Wl,-u,module_stop -Wl,-u,horizonDownloadStatus \
    -Wl,-Map,build_vita/horizon-download.map \
    build_vita/download-main.o build_vita/download-libc.o build_vita/download-unused.o -o build_vita/horizon-download.elf \
    -lmbedtls -lmbedx509 -lmbedcrypto -lc -lgcc \
    -ltaihen_stub -lSceAppMgr_stub -lSceCtrl_stub -lSceLibKernel_stub -lSceIofilemgr_stub \
    -lSceKernelThreadMgr_stub -lSceProcessmgr_stub -lSceSysmem_stub \
    -lScePower_stub -lSceSysmodule_stub_weak -lSceNet_stub_weak
# Номер функции записан в status.h, по нему ее ищет Horizon Return.
vita-elf-export u build_vita/horizon-download.elf plugin/download/exports.yml build_vita/horizon-download.yml
grep -qi "horizonDownloadStatus: $(sed -n 's/.*DOWNLOAD_STATUS_NID //p' plugin/download/status.h)" build_vita/horizon-download.yml
vita-elf-create -e plugin/download/exports.yml build_vita/horizon-download.elf build_vita/horizon-download.velf
vita-make-fself -c build_vita/horizon-download.velf build_vita/horizon-download.suprx
