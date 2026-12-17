// Horizon Return: открывает Horizon после закрытия игры, запущенной из него, и ведет меню
// поверх такой игры. Работает в системной оболочке, поэтому не ставит перехватов, а только
// опрашивает список запущенных приложений. SELECT при включении приставки отключает плагин до перезагрузки.
#include <psp2/appmgr.h>
#include <psp2/ctrl.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/modulemgr.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/net/netctl.h>
#include <psp2/power.h>
#include <psp2/registrymgr.h>
#include <psp2/rtc.h>
#include <psp2/shellutil.h>
#include <psp2/vshbridge.h>
#include <taihen.h>

#include "../cover/cover.h"
#include "../cover/menu.h"
#include "logic.h"
#include "../download/status.h"

#define FOLDER "ux0:data/Horizon"
#define MARK FOLDER "/return.txt"           // Title ID игры, пишет Horizon.
#define MENU FOLDER "/menu.bin"             // Картинки меню, пишет Horizon.
#define BOOT FOLDER "/start_at_boot"        // Файл создает Horizon: запуск вместе с приставкой.
#define TRYING FOLDER "/start_at_boot.trying" // Есть, пока система открывает Horizon при включении.
#define FAILED FOLDER "/start_at_boot.failed" // Прошлая попытка оборвалась. Horizon выключит настройку.
#define OFF FOLDER "/return.off"            // Файл отключает плагин.
#define STARTING FOLDER "/return.starting"  // Есть, пока запуск не признан удачным.
#define LOG FOLDER "/return.log"
#define HORIZON "VLCH00001"

enum { skipButton = SCE_CTRL_SELECT, skipWindow = 5000, stableAfter = 30000, coverLimit = 10000 };

static volatile int running = 1;
static SceUID worker = -1;

static unsigned ticks(void) {
    return (unsigned)(sceKernelGetProcessTimeWide() / 1000);
}

static int exists(const char *path) {
    SceIoStat stat;
    return sceIoGetstat(path, &stat) >= 0;
}

static void writeFile(const char *path, const char *text, int flags) {
    SceUID fd = sceIoOpen(path, SCE_O_WRONLY | SCE_O_CREAT | flags, 0666);
    if (fd < 0)
        return;
    sceIoWrite(fd, text, sceClibStrnlen(text, 256));
    sceIoSyncByFd(fd, 0);
    sceIoClose(fd);
}

static void note(const char *text, int value) {
    char line[128];
    sceClibSnprintf(line, sizeof line, "%u %s 0x%08X\n", ticks(), text, value);
    writeFile(LOG, line, SCE_O_APPEND);
}

static int skipHeld(void) {
    SceCtrlData pad;
    sceClibMemset(&pad, 0, sizeof pad);
    return sceCtrlPeekBufferPositive(0, &pad, 1) > 0 && (pad.buttons & skipButton);
}

static int readMark(char *game) {
    SceUID fd = sceIoOpen(MARK, SCE_O_RDONLY, 0);
    if (fd < 0)
        return 0;
    int size = sceIoRead(fd, game, 9);
    sceIoClose(fd);
    sceIoRemove(MARK);
    game[9] = 0;
    if (size != 9)
        return 0;
    for (int i = 0; i < 9; i++)
        if (!((game[i] >= 'A' && game[i] <= 'Z') || (game[i] >= '0' && game[i] <= '9')))
            return 0;
    return sceClibStrncmp(game, HORIZON, 9) != 0;
}

// Возвращает 0, если система не отдала список: тогда решений не принимаем.
static int look(const char *game, ReturnInput *in, SceUID *gamePid, int *gameApp,
                SceUID *horizonPid) {
    SceInt32 ids[16];
    sceClibMemset(in, 0, sizeof *in);
    *gamePid = *horizonPid = 0;
    int count = sceAppMgrGetRunningAppIdListForShell(ids, 16);
    if (count < 0)
        return 0;
    if (count > 16)
        count = 16;
    for (int i = 0; i < count; i++) {
        char name[64];
        SceUID pid = sceAppMgrGetProcessIdByAppIdForShell(ids[i]);
        if (pid <= 0)
            continue;
        sceClibMemset(name, 0, sizeof name);
        if (sceAppMgrGetNameById(pid, name) < 0)
            continue;
        if (!sceClibStrncmp(name, "NPXS10079", 10))
            in->ready = 1;
        if (!sceClibStrncmp(name, HORIZON, 10)) {
            in->horizon = 1;
            *horizonPid = pid;
        } else if (game[0] && !sceClibStrncmp(name, game, 10)) {
            in->game = 1;
            *gamePid = pid;
            *gameApp = ids[i];
        } else if (sceClibStrncmp(name, "NPXS", 4))
            in->other = 1;
    }
    return 1;
}

// Модуль ядра необязателен: без него возврат работает, но LiveArea видна.
static int coverLoaded(void) {
    int buffer[2] = {0, 0};
    return _vshKernelSearchModuleByName("HorizonCover", buffer) >= 0;
}

// Меню поверх игры. Пока оно доступно, короткое нажатие PS не открывает LiveArea.
static struct {
    int ready, locked, flags;
    unsigned startedAt, statusAt;
    int (*lock)(SceShellUtilLockType), (*unlock)(SceShellUtilLockType);
    int (*netState)(int *), (*netInfo)(int, SceNetCtlInfo *);
    void (*download)(DownloadStatus *);
} menu;

static void menuUnlock(void) {
    if (!menu.locked)
        return;
    horizonMenuPoll(0);
    const int result = menu.unlock(SCE_SHELL_UTIL_LOCK_TYPE_PS_BTN_2);
    if (result < 0)
        note("PS unlock", result);
    menu.locked = 0;
}

// Внутри Horizon короткое нажатие PS открывает его главную страницу. Кнопка занята, только пока
// Horizon отвечает: если он завис или свернут, PS работает как обычно.
static void homeStep(SceUID pid) {
    static int locked;
    static SceUID refused;
    if (!menu.lock || !menu.unlock || (pid && pid == refused))
        return;
    if (!pid && !locked)
        return;
    const int alive = horizonHomeListen(pid, locked) == 1;
    if (alive && !locked) {
        const int result = menu.lock(SCE_SHELL_UTIL_LOCK_TYPE_PS_BTN_2);
        note("home PS lock", result);
        if (result < 0) {
            refused = pid;
            return;
        }
        locked = 1;
        horizonHomeListen(pid, 1);
    } else if (!alive && locked) {
        note("home PS unlock", menu.unlock(SCE_SHELL_UTIL_LOCK_TYPE_PS_BTN_2));
        locked = 0;
    }
}

static void menuSendStatus(unsigned now) {
    MenuStatus status;
    SceDateTime clock;
    sceClibMemset(&status, 0, sizeof status);
    sceClibMemset(&clock, 0, sizeof clock);
    if (sceRtcGetCurrentClockLocalTime(&clock) >= 0) {
        status.hour = clock.hour;
        status.minute = clock.minute;
    }
    status.battery = scePowerGetBatteryLifePercent();
    status.played = (now - menu.startedAt) / 60000;
    int plane = 0, state = 0;
    if (sceRegMgrGetKeyInt("/CONFIG/SYSTEM", "flight_mode", &plane) >= 0)
        status.plane = plane != 0;
    if (menu.netState && menu.netInfo && menu.netState(&state) >= 0 &&
        state == SCE_NETCTL_STATE_CONNECTED) {
        SceNetCtlInfo info;
        sceClibMemset(&info, 0, sizeof info);
        if (menu.netInfo(SCE_NETCTL_INFO_GET_RSSI_PERCENTAGE, &info) >= 0 &&
            info.rssi_percentage <= 100)
            status.wifi = info.rssi_percentage ? (info.rssi_percentage + 24) / 25 : 1;
    }
    // Плагин загрузки необязателен и мог запуститься позже этого.
    DownloadStatus download = {-1, -1, -1};
    if (!menu.download)
        taiGetModuleExportFunc("HorizonDownload", TAI_ANY_LIBRARY, DOWNLOAD_STATUS_NID,
                               (uintptr_t *)&menu.download);
    if (menu.download)
        menu.download(&download);
    status.load = download.load;
    status.percent = download.percent;
    status.left = download.left;
    horizonMenuStatus(&status);
    menu.statusAt = now;
}

// Передает картинки ядру. Без файла, для чужой игры или при отказе меню просто не будет.
static int menuLoad(const char *game) {
    void *memory = NULL;
    int result = -1;
    if (!menu.lock || !menu.unlock)
        return -1;
    SceUID fd = sceIoOpen(MENU, SCE_O_RDONLY, 0);
    if (fd < 0)
        return fd;
    SceUID block = sceKernelAllocMemBlock("horizon_menu", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW,
                                          menuArtLimit, NULL);
    if (block >= 0 && sceKernelGetMemBlockBase(block, &memory) >= 0) {
        int size = 0, part;
        while (size < menuArtLimit &&
               (part = sceIoRead(fd, (char *)memory + size, menuArtLimit - size)) > 0)
            size += part;
        const MenuArt *art = memory;
        if (menuArtValid(art, size) && !sceClibStrncmp(art->game, game, 10))
            result = horizonMenuLoad(memory, size);
    } else if (block < 0) {
        result = block;
    }
    if (block >= 0)
        sceKernelFreeMemBlock(block);
    sceIoClose(fd);
    return result;
}

static void menuPrepare(void) {
    int (*init)(int) = NULL;
    taiGetModuleExportFunc("SceShellSvc", 0xD2B1C8AE, 0xE8AD11EC, (uintptr_t *)&init);
    taiGetModuleExportFunc("SceShellSvc", 0xD2B1C8AE, 0xA9537233, (uintptr_t *)&menu.lock);
    taiGetModuleExportFunc("SceShellSvc", 0xD2B1C8AE, 0x21A6CF54, (uintptr_t *)&menu.unlock);
    taiGetModuleExportFunc("SceLibNetCtl", 0xC6083AE1, 0x6D26AC68, (uintptr_t *)&menu.netState);
    taiGetModuleExportFunc("SceLibNetCtl", 0xC6083AE1, 0xB26D07F3, (uintptr_t *)&menu.netInfo);
    if (init)
        init(0); // Повторный вызов возвращает ошибку, это нормально.
    note("PS lock found", menu.lock && menu.unlock);
}

static void menuStep(unsigned now, int app) {
    if (now - menu.statusAt >= 2000)
        menuSendStatus(now);
    const int before = menu.flags;
    menu.flags = horizonMenuPoll(menu.locked);
    if ((menu.flags ^ before) & horizonMenuOpen)
        note("menu open", (menu.flags & horizonMenuOpen) != 0);
    if (menu.flags & horizonMenuFailed) {
        // Для этой игры PS снова открывает LiveArea.
        note("menu failed", horizonMenuError());
        menuUnlock();
        menu.ready = 0;
        return;
    }
    if (menu.flags & horizonMenuClose)
        note("close game", sceAppMgrDestroyAppByAppId(app));
    const int wanted = menu.flags & (horizonMenuFront | horizonMenuOpen);
    if (wanted && !menu.locked) {
        const int result = menu.lock(SCE_SHELL_UTIL_LOCK_TYPE_PS_BTN_2);
        note("PS lock", result);
        if (result >= 0)
            menu.locked = 1;
        else
            menu.ready = 0;
    } else if (!wanted) {
        menuUnlock();
    }
}

static int work(SceSize size, void *data) {
    (void)size;
    (void)data;
    const unsigned started = ticks();
    // Пока приставка загружается, кнопку ловим здесь: в module_start она может еще не читаться.
    while (running && ticks() - started < skipWindow) {
        if (skipHeld()) {
            sceIoRemove(STARTING);
            note("skipped by button", 0);
            return 0;
        }
        sceKernelDelayThread(50 * 1000);
    }
    sceIoRemove(MARK); // Метка прошлого включения.

    char game[16];
    sceClibMemset(game, 0, sizeof game);
    ReturnLogic logic;
    sceClibMemset(&logic, 0, sizeof logic);
    int stable = 0;
    BootLogic boot = {0, !exists(BOOT) || exists(FAILED), 0, 0, 0};
    int bootCover = 0;
    const int cover = coverLoaded();
    note("cover module", cover);
    const int home = cover && horizonLinked((const void *)horizonHomeListen);
    note("home module", home);
    if (cover)
        menuPrepare();
    SceUID armed = 0;
    while (running) {
        const unsigned now = ticks();
        if (!stable && now - started >= stableAfter) {
            stable = 1;
            sceIoRemove(STARTING);
        }
        ReturnInput in;
        SceUID gamePid, horizonPid;
        int gameApp = 0;
        if (look(game, &in, &gamePid, &gameApp, &horizonPid)) {
            if (home)
                homeStep(in.game ? 0 : horizonPid); // Замок PS общий, меню игры важнее.
            if (!boot.done) {
                in.cancel = skipHeld();
                if (bootStep(&boot, &in, now, now - started)) {
                    if (boot.asks == 1) {
                        note("shell is ready", now - started);
                        writeFile(TRYING, "1", SCE_O_TRUNC);
                        if (cover && horizonLinked((const void *)horizonBootCover)) {
                            bootCover = horizonBootCover(coverLimit) >= 0;
                            note("boot cover", bootCover);
                        }
                    }
                    const int result = sceAppMgrLaunchAppByUri(0xFFFFF, "psgm:play?titleid=" HORIZON);
                    if (result >= 0)
                        bootAccepted(&boot, now);
                    if (result >= 0 || boot.asks == 1)
                        note("start at boot", result);
                } else if (boot.done) {
                    note("start at boot done", boot.ready | in.horizon << 1);
                    sceIoRemove(TRYING);
                    if (bootCover && !in.horizon)
                        horizonCoverOff();
                }
            }
            const int closing = logic.state >= returnPlaying && !in.game;
            in.cancel = closing && skipHeld();
            if (closing && in.horizon)
                note("Horizon is back", logic.asks);
            const ReturnAction action = returnStep(&logic, &in, now);
            if (cover && logic.state == returnPlaying && gamePid && gamePid != armed) {
                note("cover", horizonCoverArm(gamePid, coverLimit));
                // Перезапуск той же игры время не обнуляет.
                if (!armed)
                    menu.startedAt = now;
                armed = gamePid;
                menuUnlock();
                menuSendStatus(now);
                const int loaded = menuLoad(game);
                note("menu art", loaded);
                menu.ready = loaded >= 0;
            }
            if (menu.ready && gamePid && gamePid == armed) {
                menuStep(now, gameApp);
            } else {
                menuUnlock();
                menu.flags = 0;
            }
            if (action == returnReadMark) {
                if (readMark(game))
                    returnBegin(&logic, now);
                else
                    game[0] = 0;
            } else if (action == returnOpen) {
                const int result = sceAppMgrLaunchAppByUri(0x20000, "psgm:play?titleid=" HORIZON);
                if (logic.tries == 1 || result >= 0)
                    note("open Horizon", result);
                // Черный экран уберет первый кадр Horizon.
                if (result >= 0)
                    returnAccepted(&logic, now);
            }
            // Возврата не будет: отмена, другое приложение или отказ системы.
            if (armed && logic.state == returnIdle) {
                if (!in.horizon)
                    horizonCoverOff();
                armed = 0;
            }
        }
        sceKernelDelayThread(menu.flags & horizonMenuOpen   ? 40 * 1000
                             : logic.state >= returnPlaying || !boot.done ? 100 * 1000
                                                            : 500 * 1000);
    }
    menuUnlock();
    if (home)
        homeStep(0);
    if (armed)
        horizonCoverOff();
    // Штатная выгрузка не считается неудачным запуском.
    sceIoRemove(STARTING);
    return 0;
}

void _start() __attribute__((weak, alias("module_start")));
int module_start(SceSize size, const void *data) {
    (void)size;
    (void)data;
    if (skipHeld() || exists(OFF)) {
        sceIoRemove(STARTING);
        return SCE_KERNEL_START_NO_RESIDENT;
    }
    // Система зависла, открывая Horizon: больше не пробуем, пока настройку не включат снова.
    if (exists(TRYING)) {
        sceIoRemove(FAILED);
        sceIoRename(TRYING, FAILED);
    }
    // Прошлый запуск оборвался раньше 30 секунд: одно включение пропускаем.
    if (exists(STARTING)) {
        sceIoRemove(STARTING);
        writeFile(LOG, "skipped after an unfinished start\n", SCE_O_APPEND);
        return SCE_KERNEL_START_NO_RESIDENT;
    }
    sceIoMkdir(FOLDER, 0777);
    writeFile(LOG, "Horizon Return 14\n", SCE_O_TRUNC);
    writeFile(STARTING, "1", SCE_O_TRUNC);
    // Без защитного файла не работаем.
    if (!exists(STARTING))
        return SCE_KERNEL_START_NO_RESIDENT;
    worker = sceKernelCreateThread("horizon_return", work, 0x10000100, 0x4000, 0, 0, NULL);
    if (worker < 0 || sceKernelStartThread(worker, 0, NULL) < 0) {
        if (worker >= 0)
            sceKernelDeleteThread(worker);
        sceIoRemove(STARTING);
        return SCE_KERNEL_START_NO_RESIDENT;
    }
    return SCE_KERNEL_START_SUCCESS;
}

int module_stop(SceSize size, const void *data) {
    (void)size;
    (void)data;
    running = 0;
    if (worker >= 0) {
        sceKernelWaitThreadEnd(worker, NULL, NULL);
        sceKernelDeleteThread(worker);
    }
    return SCE_KERNEL_STOP_SUCCESS;
}
