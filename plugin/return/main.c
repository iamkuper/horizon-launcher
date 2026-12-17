// Horizon Return: открывает Horizon после закрытия игры, запущенной из него.
// Работает в системной оболочке, поэтому не ставит перехватов, а только опрашивает
// список запущенных приложений. SELECT при включении приставки отключает плагин до перезагрузки.
#include <psp2/appmgr.h>
#include <psp2/ctrl.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/modulemgr.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/vshbridge.h>

#include "../cover/cover.h"
#include "logic.h"

#define FOLDER "ux0:data/Horizon"
#define MARK FOLDER "/return.txt"           // Title ID игры, пишет Horizon.
#define OFF FOLDER "/return.off"            // Файл отключает плагин.
#define STARTING FOLDER "/return.starting"  // Есть, пока запуск не признан удачным.
#define LOG FOLDER "/return.log"
#define HORIZON "VLCH00001"

enum { skipButton = SCE_CTRL_SELECT, skipWindow = 5000, stableAfter = 30000, coverLimit = 8000 };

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
static int look(const char *game, ReturnInput *in, SceUID *gamePid) {
    SceInt32 ids[16];
    sceClibMemset(in, 0, sizeof *in);
    *gamePid = 0;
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
        if (!sceClibStrncmp(name, HORIZON, 10))
            in->horizon = 1;
        else if (game[0] && !sceClibStrncmp(name, game, 10)) {
            in->game = 1;
            *gamePid = pid;
        }
        else if (sceClibStrncmp(name, "NPXS", 4))
            in->other = 1;
    }
    return 1;
}

// Модуль ядра необязателен: без него возврат работает, но LiveArea видна.
static int coverLoaded(void) {
    int buffer[2] = {0, 0};
    return _vshKernelSearchModuleByName("HorizonCover", buffer) >= 0;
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
    const int cover = coverLoaded();
    note("cover module", cover);
    SceUID armed = 0;
    while (running) {
        const unsigned now = ticks();
        if (!stable && now - started >= stableAfter) {
            stable = 1;
            sceIoRemove(STARTING);
        }
        ReturnInput in;
        SceUID gamePid;
        if (look(game, &in, &gamePid)) {
            const int closing = logic.state >= returnPlaying && !in.game;
            in.cancel = closing && skipHeld();
            const ReturnAction action = returnStep(&logic, &in, now);
            if (cover && gamePid && gamePid != armed) {
                note("cover", horizonCoverArm(gamePid, coverLimit));
                armed = gamePid;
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
                if (result >= 0) {
                    returnReset(&logic, 0);
                    armed = 0;
                }
            }
            // Возврата не будет: отмена, другое приложение или отказ системы.
            if (armed && logic.state == returnIdle) {
                if (!in.horizon)
                    horizonCoverOff();
                armed = 0;
            }
        }
        sceKernelDelayThread(logic.state >= returnPlaying ? 100 * 1000 : 500 * 1000);
    }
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
    // Прошлый запуск оборвался раньше 30 секунд: одно включение пропускаем.
    if (exists(STARTING)) {
        sceIoRemove(STARTING);
        writeFile(LOG, "skipped after an unfinished start\n", SCE_O_APPEND);
        return SCE_KERNEL_START_NO_RESIDENT;
    }
    sceIoMkdir(FOLDER, 0777);
    writeFile(LOG, "Horizon Return 1\n", SCE_O_TRUNC);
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
