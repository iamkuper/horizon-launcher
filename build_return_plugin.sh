#!/bin/sh
# Собирает плагины возврата в Horizon: build_vita/horizon-return.suprx и horizon-cover.skprx
set -eu
cd "$(dirname "$0")"
export VITASDK="$PWD/../prototype/third_party/vita/vitasdk"
export PATH="$VITASDK/bin:$PATH"
mkdir -p build_vita
FLAGS="-std=gnu11 -Os -Wall -Wextra -Wno-implicit-fallthrough -ffreestanding -fno-builtin -nostdlib -Wl,-q"

arm-vita-eabi-gcc $FLAGS -D__VITA_KERNEL__ plugin/cover/main.c -o build_vita/horizon-cover.elf \
    -ltaihenForKernel_stub -ltaihenModuleUtils_stub -lSceCtrlForDriver_stub -lSceDisplayForDriver_stub -lSceKernelSuspendForDriver_stub -lSceSysclibForDriver_stub -lSceThreadmgrForDriver_stub -lSceProcEventForDriver_stub -lSceSysmemForDriver_stub -lgcc
vita-elf-create -e plugin/cover/exports.yml build_vita/horizon-cover.elf build_vita/horizon-cover.velf
vita-make-fself -c build_vita/horizon-cover.velf build_vita/horizon-cover.skprx
rm -rf build_vita/cover-stubs
vita-elf-export k build_vita/horizon-cover.elf plugin/cover/exports.yml build_vita/horizon-cover.yml
vita-libs-gen build_vita/horizon-cover.yml build_vita/cover-stubs
make -s -C build_vita/cover-stubs

arm-vita-eabi-gcc $FLAGS \
    plugin/return/main.c -o build_vita/horizon-return.elf \
    -Lbuild_vita/cover-stubs -lHorizonCover_stub_weak -lSceVshBridge_stub -lSceWlanBt_stub_weak -lSceBt_stub_weak \
    -lSceSysmem_stub -lScePower_stub -lSceRtc_stub -lSceRegistryMgr_stub -ltaihen_stub -lSceAppMgr_stub -lSceCtrl_stub -lSceLibKernel_stub -lSceIofilemgr_stub -lSceKernelThreadMgr_stub -lgcc
vita-elf-create -e plugin/return/exports.yml build_vita/horizon-return.elf build_vita/horizon-return.velf
vita-make-fself -c build_vita/horizon-return.velf build_vita/horizon-return.suprx
