// Horizon Cover: прячет LiveArea, пока Horizon открывается после игры.
// При загрузке ничего не делает. Перехват экрана ставится по первому запросу Horizon Return,
// который к этому времени уже прошел свои проверки запуска.
#include <psp2kern/display.h>
#include <psp2kern/kernel/cpu.h>
#include <psp2kern/kernel/modulemgr.h>
#include <psp2kern/kernel/proc_event.h>
#include <psp2kern/kernel/sysmem.h>
#include <psp2kern/kernel/threadmgr.h>
#include <taihen.h>

#include "cover.h"

enum { maxLimitMs = 10000, appSettleUs = 500000 };

static tai_hook_ref_t frameRef;
static SceUID frameHook = -1, eventHandler = -1;
static volatile SceUID shell, game, gameGuid;
static volatile int hidden;
static volatile SceInt64 limitUs, until, appSince;

static int hookFrame(int head, int index, const SceDisplayFrameBuf *frame, int sync) {
    if (hidden) {
        const SceUID pid = ksceKernelGetProcessId();
        const SceInt64 now = ksceKernelGetSystemTimeWide();
        if (now >= until) {
            hidden = 0;
        } else if (pid == shell) {
            // Слой 1 принадлежит оболочке. Без кадра он не показывается.
            if (index == 1) {
                if (!frame && appSince)
                    hidden = 0;
                frame = NULL;
            }
        } else if (index == 0 && frame && pid != game && pid != gameGuid) {
            // Новое приложение уже рисует: даем оболочке закончить переход и убираем черный экран.
            if (!appSince)
                appSince = now;
            else if (now - appSince > appSettleUs)
                hidden = 0;
        }
    }
    return TAI_CONTINUE(int, frameRef, head, index, frame, sync);
}

static int gameClosed(SceUID pid, SceProcEventInvokeParam1 *event, int unknown) {
    (void)event;
    (void)unknown;
    if (pid > 0 && (pid == game || pid == gameGuid)) {
        appSince = 0;
        until = ksceKernelGetSystemTimeWide() + limitUs;
        hidden = 1;
    }
    return 0;
}

static const SceProcEventHandler events = {
    .size = sizeof(SceProcEventHandler), .exit = gameClosed, .kill = gameClosed};

static int install(SceSize size, void *data) {
    (void)size;
    (void)data;
    frameHook = taiHookFunctionExportForKernel(KERNEL_PID, &frameRef, "SceDisplay", 0x9FED47AC,
                                               0x16466675, hookFrame);
    if (frameHook >= 0)
        eventHandler = ksceKernelRegisterProcEventHandler("horizon_cover", &events, 0);
    return 0;
}

static void clear(void) {
    game = gameGuid = 0;
    hidden = 0;
}

int horizonCoverArm(int pid, int limitMs) {
    int state, result = -1;
    ENTER_SYSCALL(state);
    const SceUID caller = ksceKernelGetProcessId();
    if (!shell)
        shell = caller;
    if (caller == shell && pid > 0 && limitMs > 0) {
        if (frameHook < 0) {
            // Стек системного вызова мал, поэтому перехват ставит отдельный поток.
            SceUID thread = ksceKernelCreateThread("horizon_cover", install, 0x40, 0x2000, 0, 0, NULL);
            if (thread >= 0) {
                if (ksceKernelStartThread(thread, 0, NULL) >= 0)
                    ksceKernelWaitThreadEnd(thread, NULL, NULL);
                ksceKernelDeleteThread(thread);
            }
        }
        if (frameHook >= 0 && eventHandler >= 0) {
            clear();
            limitUs = (SceInt64)(limitMs < maxLimitMs ? limitMs : maxLimitMs) * 1000;
            const SceUID guid = kscePUIDtoGUID(caller, pid);
            gameGuid = guid > 0 ? guid : 0;
            game = pid;
            result = 0;
        }
    }
    EXIT_SYSCALL(state);
    return result;
}

int horizonCoverOff(void) {
    int state, result = -1;
    ENTER_SYSCALL(state);
    if (shell && ksceKernelGetProcessId() == shell) {
        clear();
        result = 0;
    }
    EXIT_SYSCALL(state);
    return result;
}

void _start() __attribute__((weak, alias("module_start")));
int module_start(SceSize size, const void *data) {
    (void)size;
    (void)data;
    return SCE_KERNEL_START_SUCCESS;
}

int module_stop(SceSize size, const void *data) {
    (void)size;
    (void)data;
    clear();
    if (eventHandler >= 0)
        ksceKernelUnregisterProcEventHandler(eventHandler);
    if (frameHook >= 0)
        taiHookReleaseForKernel(frameHook, frameRef);
    return SCE_KERNEL_STOP_SUCCESS;
}
